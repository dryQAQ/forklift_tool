#include "ant_ui/perception/perception_page.h"

#include "ant_ui/perception/perception_box_editor.h"
#include "ant_ui/perception/perception_scene_widget.h"

#include <QCheckBox>
#include <QDir>
#include <QDoubleValidator>
#include <QGridLayout>
#include <QLocale>
#include <QPointer>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QFrame>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QSignalBlocker>
#include <QSizePolicy>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QStackedWidget>
#include <QToolButton>
#include <QVBoxLayout>

#include <yaml-cpp/yaml.h>

#include <algorithm>
#include <cmath>
#include <limits>

namespace ant_ui
{
namespace perception
{

void PerceptionPage::clearVehicleSuites()
{
  previewRequest_.reset();
  preview_ = {};
  previewSuites_.clear();
  previewDirectory_.clear();
  previewStatus_.clear();
  previewWarning_.clear();
}

namespace
{
QString weatherFilePath(const QString& root)
{
  return root.isEmpty() ? QStringLiteral("weather.yaml") : root + QStringLiteral("/weather.yaml");
}

struct WeatherThreshold
{
  QString text;
  QString label;
  int offset{-1};
  int length{0};
};

bool readWeatherThresholds(const QByteArray& data, QVector<WeatherThreshold>* values, QString* error)
{
  values->clear();
  try
  {
    const int bomSize = data.startsWith(QByteArray::fromHex("efbbbf")) ? 3 : 0;
    const auto docs = YAML::LoadAll(data.mid(bomSize).toStdString());
    if (docs.size() != 1 || !docs.front().IsMap() || !docs.front()["weather"].IsMap())
    {
      *error = QStringLiteral("weather.yaml 缺少有效的 weather 配置对象。");
      return false;
    }
    const YAML::Node& root = docs.front();
    const YAML::Node weather = root["weather"];
    const YAML::Node levels = weather["rain_levels"];
    if (!levels || levels.IsNull()) return true;
    if (!levels.IsSequence())
    {
      *error = QStringLiteral("weather.yaml 的雨量分级须为列表。");
      return false;
    }

    auto direct = [&data, bomSize](const YAML::Node& node) {
      const int position = node.Mark().pos;
      if (position < 0 || position + bomSize >= data.size()) return false;
      const char first = data.at(position + bomSize);
      return first != '&' && first != '*' && first != '!';
    };
    const bool directLevels = direct(root) && direct(weather) && direct(levels);
    for (const auto& level : levels)
    {
      std::string id;
      if (level.IsMap())
      {
        const YAML::Node name = level["name"];
        const YAML::Node key = name && name.IsScalar() ? name : level["id"];
        if (key && key.IsScalar()) id = key.Scalar();
      }
      WeatherThreshold value;
      if (id == "light") value.label = QStringLiteral("小雨量");
      else if (id == "moderate") value.label = QStringLiteral("中雨量");
      else if (id == "heavy") value.label = QStringLiteral("大雨量");
      else value.label = QStringLiteral("雨量下限 %1").arg(values->size() + 1);

      const YAML::Node amount = level.IsMap() ? level["min_amount_mm"] : YAML::Node();
      if (!amount || !amount.IsScalar())
      {
        *error = QStringLiteral("「%1」缺少有效的下限值。").arg(value.label);
        return false;
      }
      const QByteArray scalar = QByteArray::fromStdString(amount.Scalar());
      const int position = amount.Mark().pos;
      value.text = QString::fromUtf8(scalar);
      // 只替换数字的字节，保留 YAML 格式和引号。拒绝改写锚点、标签及多行值。
      const int start = position + bomSize;
      if (directLevels && direct(level) && direct(amount) && !scalar.isEmpty())
      {
        const char quote = data.at(start);
        if ((quote == '\'' || quote == '"') &&
            data.mid(start, scalar.size() + 2) == quote + scalar + quote)
        {
          value.offset = start + 1;
        }
        else if (data.mid(start, scalar.size()) == scalar)
        {
          value.offset = start;
        }
        value.length = scalar.size();
      }
      values->append(value);
    }
    return true;
  }
  catch (const std::exception&)
  {
    *error = QStringLiteral("weather.yaml 格式错误，无法读取雨量下限。");
    return false;
  }
}
}  // namespace

void PerceptionPage::populateWeatherThresholds(const QStringList& values, const QStringList& labels)
{
  while (auto* item = weatherThresholdsLayout_->takeAt(0))
  {
    delete item->widget();
    delete item;
  }
  weatherThresholds_.clear();
  weatherOriginalThresholds_ = values;
  for (int i = 0; i < values.size(); ++i)
  {
    const QString field = QStringLiteral("weather.rain_levels[%1].min_amount_mm").arg(i);
    auto* label = new QLabel(labels.at(i));
    label->setObjectName(QStringLiteral("percFieldLabel"));
    auto* input = new QLineEdit(values.at(i));
    input->setObjectName(QStringLiteral("weatherMinimumAmount%1").arg(i));
    input->setAlignment(Qt::AlignRight);
    input->setAccessibleName(QStringLiteral("%1（mm）").arg(label->text()));
    input->setToolTip(field);
    input->setReadOnly(true);
    auto* validator = new QDoubleValidator(0.0, std::numeric_limits<double>::max(), -1, input);
    auto locale = QLocale::c();
    locale.setNumberOptions(QLocale::RejectGroupSeparator);
    validator->setLocale(locale);
    input->setValidator(validator);
    auto* unit = new QLabel(QStringLiteral("mm"));
    unit->setObjectName(QStringLiteral("percFieldLabel"));
    label->setBuddy(input);
    weatherThresholdsLayout_->addWidget(label, i, 0);
    weatherThresholdsLayout_->addWidget(input, i, 1);
    weatherThresholdsLayout_->addWidget(unit, i, 2);
    weatherThresholds_.append(input);
    connect(input, &QLineEdit::textChanged, this, [this]() { syncWeatherActions(); });
  }
}

bool PerceptionPage::weatherThresholdsChanged() const
{
  for (int i = 0; i < weatherThresholds_.size(); ++i)
    if (weatherThresholds_.at(i)->text().trimmed() != weatherOriginalThresholds_.at(i)) return true;
  return false;
}

PerceptionPage::WeatherFile PerceptionPage::weatherFile() const
{
  const FileScope scope = controller_->isTraining() ? trainingScope_
      : vehicleLinked_ ? FileScope::Vehicle : FileScope::Local;
  if (scope == FileScope::Vehicle)
  {
    return {scope, vehicleLinked_ && fileReady_ ? vehicleFs_ : nullptr,
            weatherFilePath(bundleVehicleRequestRoot())};
  }
  return {scope, &localProfileFs_, QDir(localPerceptionRoot()).filePath(QStringLiteral("weather.yaml"))};
}

bool PerceptionPage::weatherFileMatches(const WeatherFile& target) const
{
  return loadedWeatherFile_.scope == target.scope && loadedWeatherFile_.fs == target.fs &&
         loadedWeatherFile_.path == target.path;
}

void PerceptionPage::syncWeatherFileScope()
{
  if ((weatherEditing_ || weatherSaving_ || propertyPages_->currentWidget() == weatherPage_) &&
      !weatherFileMatches(weatherFile()))
  {
    refreshWeatherFile();
  }
}

void PerceptionPage::refreshWeatherFile()
{
  if (!weatherEditing_ && !weatherSaving_ && propertyPages_->currentWidget() != weatherPage_) return;

  const WeatherFile target = weatherFile();
  if (weatherEditing_ || weatherSaving_)
  {
    weatherStale_ = weatherStale_ || !weatherFileMatches(target);
    if (weatherStale_)
      weatherError_ = QStringLiteral("天气文件来源已变化。请取消编辑后重新读取。");
    syncWeatherActions();
    return;
  }

  weatherRequest_.reset();
  weatherLoaded_ = false;
  weatherStale_ = false;
  weatherBytes_.clear();
  weatherHash_.clear();
  loadedWeatherFile_ = target;
  populateWeatherThresholds({}, {});
  if (!target.fs)
  {
    weatherError_ = QStringLiteral("连接车体文件服务后自动读取天气配置。");
    syncWeatherActions();
    return;
  }

  weatherError_ = QStringLiteral("正在读取天气配置…");
  syncWeatherActions();
  weatherRequest_.reset(new QObject());
  const QPointer<QObject> request(weatherRequest_.get());
  const QPointer<PerceptionPage> guard(this);
  target.fs->readAsync(target.path, [guard, request](bool ok, const QByteArray& data,
                                                       const QString& error) {
    if (!guard || !request || guard->weatherRequest_.get() != request.data()) return;

    QString parseError;
    QVector<WeatherThreshold> values;
    if (!ok)
      guard->weatherError_ = error.isEmpty() ? QStringLiteral("读取 weather.yaml 失败。") : error;
    else if (!readWeatherThresholds(data, &values, &parseError))
      guard->weatherError_ = parseError;
    else
    {
      QStringList texts;
      QStringList labels;
      for (const auto& value : values)
      {
        texts.append(value.text);
        labels.append(value.label);
      }
      guard->weatherLoaded_ = true;
      guard->weatherBytes_ = data;
      guard->weatherHash_ = view::LocalFs::sha256Of(data);
      guard->weatherError_ = values.isEmpty() ? QStringLiteral("未配置雨量分级下限。") : QString();
      guard->populateWeatherThresholds(texts, labels);
    }
    guard->syncWeatherActions();
  });
}

void PerceptionPage::setWeatherEditing(bool editing)
{
  if (weatherSaving_ || weatherEditing_ == editing) return;
  if (editing && (!weatherLoaded_ || weatherThresholds_.isEmpty() ||
                  !loadedWeatherFile_.fs || !weatherFileMatches(weatherFile()))) return;
  weatherEditing_ = editing;
  if (!editing)
  {
    refreshWeatherFile();
    return;
  }
  weatherError_.clear();
  syncWeatherActions();
  weatherThresholds_.first()->setFocus();
  weatherThresholds_.first()->selectAll();
}

void PerceptionPage::saveWeatherFile()
{
  const WeatherFile target = weatherFile();
  if (!weatherEditing_ || weatherSaving_ || weatherStale_ || !weatherLoaded_ || !target.fs ||
      !weatherFileMatches(target) || !weatherThresholdsChanged())
  {
    return;
  }

  auto fail = [this](const QString& error) {
    weatherError_ = error;
    syncWeatherActions();
  };
  QVector<WeatherThreshold> values;
  QString error;
  if (!readWeatherThresholds(weatherBytes_, &values, &error))
  {
    fail(error);
    return;
  }

  struct Replacement { int offset; int length; QByteArray data; };
  QVector<Replacement> replacements;
  QStringList requested;
  double previous = 0.0;
  for (int i = 0; i < weatherThresholds_.size(); ++i)
  {
    auto* input = weatherThresholds_.at(i);
    const auto& original = values.at(i);
    const QString text = input->text().trimmed();
    bool numeric = false;
    const double amount = text.toDouble(&numeric);
    if (!input->hasAcceptableInput() || !numeric || !std::isfinite(amount) || amount <= 0.0)
    {
      fail(QStringLiteral("「%1」须为大于零的数值。").arg(original.label));
      input->setFocus();
      return;
    }
    if (amount <= previous)
    {
      fail(QStringLiteral("「%1」须大于「%2」。").arg(original.label, values.at(i - 1).label));
      input->setFocus();
      return;
    }
    requested.append(text);
    previous = amount;
    if (text == original.text) continue;
    if (original.offset < 0)
    {
      fail(QStringLiteral("无法保留「%1」的 YAML 格式。文件未写入。").arg(original.label));
      return;
    }
    replacements.append({original.offset, original.length, text.toLatin1()});
  }

  std::sort(replacements.begin(), replacements.end(), [](const Replacement& a, const Replacement& b) {
    return a.offset > b.offset;
  });
  QByteArray data = weatherBytes_;
  int nextOffset = data.size();
  for (const auto& replacement : replacements)
  {
    if (replacement.offset + replacement.length > nextOffset)
    {
      fail(QStringLiteral("雨量下限共用同一段 YAML，无法单独保存。"));
      return;
    }
    data.replace(replacement.offset, replacement.length, replacement.data);
    nextOffset = replacement.offset;
  }
  QVector<WeatherThreshold> savedValues;
  if (!readWeatherThresholds(data, &savedValues, &error) || savedValues.size() != requested.size())
  {
    fail(QStringLiteral("修改后的雨量分级格式无效。文件未写入。"));
    return;
  }
  for (int i = 0; i < savedValues.size(); ++i)
  {
    if (savedValues.at(i).text != requested.at(i))
    {
      fail(QStringLiteral("无法准确更新「%1」。文件未写入。").arg(values.at(i).label));
      return;
    }
  }

  weatherSaving_ = true;
  weatherError_ = QStringLiteral("正在保存雨量下限…");
  syncWeatherActions();
  const QPointer<QObject> request(weatherRequest_.get());
  const QPointer<PerceptionPage> guard(this);
  target.fs->writeAtomicallyAsync(target.path, data, weatherHash_,
      [guard, request, data, requested](bool ok, const QString& writeError) {
    if (!guard || !request || guard->weatherRequest_.get() != request.data()) return;
    guard->weatherSaving_ = false;
    if (guard->weatherStale_)
    {
      guard->weatherEditing_ = false;
      guard->refreshWeatherFile();
      return;
    }
    if (!ok)
    {
      guard->weatherError_ = writeError.isEmpty() ? QStringLiteral("保存 weather.yaml 失败。")
                                                  : writeError;
    }
    else
    {
      guard->weatherBytes_ = data;
      guard->weatherHash_ = view::LocalFs::sha256Of(data);
      guard->weatherEditing_ = false;
      guard->weatherError_ = QStringLiteral("雨量下限已保存。");
      guard->weatherOriginalThresholds_ = requested;
    }
    guard->syncWeatherActions();
  });
}

void PerceptionPage::syncWeatherActions()
{
  const bool available = loadedWeatherFile_.fs && !weatherStale_ && !weatherSaving_;
  const bool editable = weatherEditing_ && available;
  const bool vehicle = loadedWeatherFile_.scope == FileScope::Vehicle;
  weatherPathLabel_->setText(vehicle ? QStringLiteral("车体文件") : QStringLiteral("本机文件"));
  weatherPathLabel_->setToolTip(loadedWeatherFile_.path);
  weatherPanel_->setVisible(weatherLoaded_ && !weatherThresholds_.isEmpty());
  for (auto* input : weatherThresholds_) input->setReadOnly(!editable);
  weatherRefreshButton_->setVisible(!weatherEditing_);
  weatherRefreshButton_->setEnabled(available);
  weatherEditButton_->setVisible(!weatherEditing_);
  weatherEditButton_->setEnabled(available && weatherLoaded_ && !weatherThresholds_.isEmpty());
  weatherSaveButton_->setVisible(weatherEditing_);
  weatherSaveButton_->setEnabled(editable && weatherThresholdsChanged());
  weatherCancelButton_->setVisible(weatherEditing_);
  weatherCancelButton_->setEnabled(weatherEditing_ && !weatherSaving_);
  weatherStatusLabel_->setText(weatherError_.isEmpty() && weatherEditing_
      ? QStringLiteral("各档下限须为正数，并依次递增。") : weatherError_);
  weatherStatusLabel_->setVisible(!weatherStatusLabel_->text().isEmpty());
}

void PerceptionPage::setVehicleFileServiceReady(bool ready)
{
  if (fileReady_ == ready) return;
  fileReady_ = ready;
  syncWeatherFileScope();
  if (showsVehicleSuites()) refreshVehicleSuites();
}

void PerceptionPage::enterPreview()
{
  if (isPreviewing() || !vehicleLinked_ || controller_->isWaitingForApply() ||
      controller_->isWaitingForSave() || controller_->isWaitingForDelete() || !confirmAbandon())
  {
    syncModeButtons();
    return;
  }
  if (controller_->isTraining()) controller_->leaveTraining();
  if (controller_->mode() == ConsoleMode::Edit) controller_->leaveEdit();
  previewMode_ = true;
  const SuiteInfo suite = selectedSuite();
  if (suite.sourceName.isEmpty())
  {
    // 车体目录请求可能仍在进行，完成后会自动载入索引中的套件。
    syncAll();
    return;
  }
  loadPreview(suite);
}

void PerceptionPage::refreshVehicleSuites()
{
  const QString previous = previewDirectory_;
  clearVehicleSuites();
  if (!vehicleLinked_ || !fileReady_ || !vehicleFs_)
  {
    previewStatus_ = QStringLiteral("车体文件服务尚未就绪，连接后自动读取，也可点刷新重试。");
    syncAll();
    return;
  }
  previewStatus_ = QStringLiteral("正在读取车体套件库…");
  syncAll();
  previewRequest_.reset(new QObject());
  profileStoreFor(FileScope::Vehicle).listPreviewAsync(previewRequest_.get(),
      [this, previous](const QVector<SuiteInfo>& suites, int initial, const QString& error) {
    previewSuites_ = suites;
    if (initial < 0)
    {
      previewStatus_ = error + QStringLiteral("，请点刷新重试。");
      syncAll();
      return;
    }
    previewWarning_ = error;
    for (int i = 0; i < suites.size(); ++i)
      if (suites[i].sourceName == previous) initial = i;
    const auto& suite = suites.at(initial);
    previewDirectory_ = suite.sourceName;
    if (isPreviewing())
    {
      loadPreview(suite);
    }
    else
    {
      previewStatus_.clear();
      syncAll();
    }
  });
}

void PerceptionPage::loadPreview(SuiteInfo suite)
{
  if (!showsVehicleSuites() || !fileReady_ || !vehicleFs_ || suite.sourceName.isEmpty())
  {
    syncModeButtons();
    return;
  }
  previewMode_ = true;
  previewRequest_.reset(new QObject());
  preview_ = {};
  previewDirectory_ = suite.sourceName;
  previewStatus_ = QStringLiteral("正在加载 %1…").arg(previewDirectory_);
  syncAll();
  profileStoreFor(FileScope::Vehicle).loadPreviewAsync(previewRequest_.get(), suite,
      [this](const ProfilePreview& result, const QString& error) {
    preview_ = result;
    previewStatus_ = error.isEmpty() ? QString() : error + QStringLiteral("，请点刷新重试。");
    if (error.isEmpty())
    {
      for (auto& suite : previewSuites_)
        if (suite.sourceName == previewDirectory_) suite = preview_.config.suite;
    }
    syncAll();
  });
}

namespace
{
using Fields = ProfilePreview::Fields;

struct Field
{
  const char* key;
  const char* label;
  const char* unit = "";
  bool writable = false;
};

QString formatted(const QString& raw, const char* unit)
{
  if (raw.compare("true", Qt::CaseInsensitive) == 0) return QStringLiteral("开启");
  if (raw.compare("false", Qt::CaseInsensitive) == 0) return QStringLiteral("关闭");
  if (raw.isEmpty()) return QStringLiteral("未配置");
  if (!*unit) return raw;
  bool ok = false;
  const double value = raw.toDouble(&ok);
  return (ok ? QString::number(value, 'g', 12) : raw) + ' ' + QString::fromUtf8(unit);
}

// Build rows only for keys present in the current document. No editable defaults are used here.
class Rows
{
public:
  Rows(QWidget* host, const Fields& fields) : host_(host), fields_(fields)
  {
    if (auto* old = host->layout())
    {
      while (auto* item = old->takeAt(0))
      {
        delete item->widget();
        delete item;
      }
      delete old;
    }
    layout_ = new QVBoxLayout(host);
    layout_->setContentsMargins(0, 2, 0, 4);
    layout_->setSpacing(0);
  }

  void add(const QString& prefix, std::initializer_list<Field> specs, const QString& title = {})
  {
    bool first = true;
    for (const auto& field : specs)
    {
      const QString path = prefix + QString::fromLatin1(field.key);
      const auto it = fields_.constFind(path);
      if (it == fields_.constEnd()) continue;
      if (first && !title.isEmpty())
      {
        auto* section = label(title, "percPropertyGroup");
        layout_->addWidget(section);
      }
      first = false;
      const QString caption = QString::fromUtf8(field.label);
      auto* row = new QFrame(host_);
      row->setObjectName(QStringLiteral("percPropertyRow"));
      row->setMinimumHeight(34);
      auto* columns = new QHBoxLayout(row);
      columns->setContentsMargins(7, 3, 7, 3);
      columns->setSpacing(6);
      auto* dot = new QLabel(QStringLiteral("•"), row);
      dot->setObjectName(QStringLiteral("percPropertyValueDot"));
      dot->setProperty("writable", field.writable);
      dot->setAttribute(Qt::WA_TransparentForMouseEvents);
      columns->addWidget(dot);
      auto* name = label(caption, "percFieldLabel");
      name->setAttribute(Qt::WA_TransparentForMouseEvents);
      columns->addWidget(name, 5);
      auto* value = label(formatted(it.value(), field.unit), "percValue");
      value->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
      const bool switchOn = it.value() == QLatin1String("true");
      const bool boolean = switchOn || it.value() == QLatin1String("false");
      if (boolean) value->setProperty("switchState", switchOn ? "on" : "off");
      value->setProperty("yamlKey", path);
      value->setAttribute(Qt::WA_TransparentForMouseEvents);
      columns->addWidget(value, 6);
      if (boolean)
      {
        auto* indicator = new QLabel(QStringLiteral("●"), row);
        indicator->setObjectName(QStringLiteral("percSwitch"));
        indicator->setProperty("switchState", switchOn ? "on" : "off");
        indicator->setAttribute(Qt::WA_TransparentForMouseEvents);
        indicator->setFixedSize(25, 15);
        indicator->setAlignment(Qt::AlignVCenter | (switchOn ? Qt::AlignRight : Qt::AlignLeft));
        columns->addWidget(indicator);
      }
      row->setAccessibleName(caption + QStringLiteral("，") + value->text());
      layout_->addWidget(row);
      ++count_;
    }
  }

  void finish(QWidget* section = nullptr)
  {
    (section ? section : host_)->setVisible(count_ > 0);
  }

private:
  QLabel* label(const QString& text, const char* style)
  {
    // 长话题和枚举值在窄属性栏内换行。
    auto* item = new QLabel(host_);
    item->setObjectName(QString::fromLatin1(style));
    item->setTextFormat(Qt::PlainText);
    item->setText(text);
    item->setWordWrap(true);
    item->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    return item;
  }
  QWidget* host_;
  const Fields& fields_;
  QVBoxLayout* layout_;
  int count_{0};
};
}  // namespace

void PerceptionPage::buildPreviewSection(int index, const QString& title, QVBoxLayout* parent)
{
  QWidget* section = previewSections_[index] = new QWidget();
  section->setObjectName(QStringLiteral("previewSection%1").arg(index + 1));
  auto* layout = new QVBoxLayout(section);
  layout->setContentsMargins(0, 0, 0, 0);
  layout->setSpacing(5);
  auto* toggle = new QToolButton();
  toggle->setText(title);
  toggle->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
  toggle->setCheckable(true);
  toggle->setCursor(Qt::PointingHandCursor);
  toggle->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
  toggle->setObjectName(QStringLiteral("percPropertySection"));
  auto* content = previewGroups_[index] = new QWidget();
  layout->addWidget(toggle);
  layout->addWidget(content);
  connect(toggle, &QToolButton::toggled, content, [toggle, content](bool open) {
    content->setVisible(open);
    toggle->setArrowType(open ? Qt::DownArrow : Qt::RightArrow);
  });
  toggle->setChecked(true);
  section->hide();
  parent->addWidget(section);
}

void PerceptionPage::syncPreviewFields()
{
  for (auto* section : previewSections_) section->hide();
  previewBanner_->setVisible(isPreviewing());
  if (!isPreviewing()) return;
  previewBanner_->setText(hasCurrentConfig()
      ? QStringLiteral("只读预览  ·  %1    |    框体来自套件，点云与状态来自运行服务").arg(previewDirectory_)
      : previewStatus_);
  previewBanner_->setToolTip(bundleVehicleDisplayRoot() + "/profiles/" + previewDirectory_);
  if (!hasCurrentConfig()) return;
  const auto& profile = preview_.metadata;
  const auto& filter = preview_.filter;
  const auto& protection = preview_.protection;
  Rows overview(previewGroups_[0], profile);
  overview.add("", {{"schema_version", "格式版本"}, {"calibration_version", "标定版本"},
                    {"status", "审批状态"}, {"example_only", "仅供示例"}, {"suite_kind", "工况类型"},
                    {"condition.enabled", "工况启用"}, {"condition.affected_directions", "影响方向"},
                    {"condition.pickup_distance_threshold_m", "取货距离阈值", "m"}});
  overview.finish(previewSections_[0]);

  Rows receive(previewGroups_[1], filter);
  receive.add("", {{"base_frame", "坐标系"}, {"common.receive_timeout_ms", "接收超时", "ms"},
                   {"common.preserve_source_stamp", "保留源时间戳"}, {"fusion.topic", "融合话题"},
                   {"fusion.rate_hz", "融合频率", "Hz"}, {"fusion.freshness_timeout_ms", "有效时限", "ms"}});
  receive.finish(previewSections_[1]);
  Rows clip(previewGroups_[2], filter);
  clip.add("multiline.height_clip.", {{"enabled", "高度裁剪"}, {"min_m", "最低高度", "m"},
                                      {"max_m", "最高高度", "m"}});
  clip.add("multiline.range_clip.", {{"enabled", "范围裁剪"}, {"min_x", "X 下限", "m"},
                                     {"max_x", "X 上限", "m"}, {"min_y", "Y 下限", "m"},
                                     {"max_y", "Y 上限", "m"}});
  Rows ground(previewGroups_[3], filter);
  ground.add("multiline.ground_filter.", {
      {"enabled", "地面过滤"}, {"fallback", "失败处理"}, {"seed_roi.min_x", "种子 X 下限", "m"},
      {"seed_roi.max_x", "种子 X 上限", "m"}, {"seed_roi.min_y", "种子 Y 下限", "m"},
      {"seed_roi.max_y", "种子 Y 上限", "m"}, {"seed_roi.seed_max_z_m", "种子最高 Z", "m"},
      {"min_seed_points", "最少种子点", "点"}, {"max_tilt_deg", "最大倾角", "°"},
      {"distance_threshold_m", "拟合距离阈值", "m"}, {"removal_distance_m", "剔除距离", "m"},
      {"max_iterations", "最大迭代次数", "次"}});
  ground.finish(previewSections_[3]);
  Rows weather(previewGroups_[4], filter);
  for (const auto& sensor : preview_.config.sensors)
  {
    for (const auto& kind : {QStringLiteral("multiline."), QStringLiteral("single_line.")})
    {
      const QString prefix = kind + sensor.id + '.';
      clip.add(prefix, {{"voxel_leaf_m", "体素边长", "m"},
                        {"minimum_points_per_voxel", "体素最少点数", "点"}}, sensor.id);
      for (const auto& type : {QStringLiteral("rain"), QStringLiteral("snow")})
      {
        weather.add(prefix + "pipeline." + type + '.', {
            {"enabled", "启用"}, {"require_intensity", "要求强度数据"},
            {"weak_intensity_threshold", "弱强度阈值"}, {"min_filter_range_m", "最近距离", "m"},
            {"max_filter_range_m", "最远距离", "m"}, {"neighbor_radius_m", "邻域半径", "m"},
            {"min_spatial_neighbors", "最少邻点数", "点"}, {"temporal_tolerance_m", "时序容差", "m"},
            {"max_removed_ratio", "最大剔除比例"}, {"max_input_points", "最大输入点数", "点"}},
            sensor.id + (type == "rain" ? QStringLiteral(" · 雨滤") : QStringLiteral(" · 雪滤")));
      }
    }
  }
  clip.finish(previewSections_[2]);
  weather.finish(previewSections_[4]);

  Rows body(previewGroups_[5], protection);
  body.add("", {{"base_frame", "坐标系"}, {"body_3d.enabled", "三维防护总开关"},
                {"body_3d.layout", "布局"}, {"route_work.enabled", "防护文件路线开关"}});
  body.add("body_3d.detection.", {
      {"hit_policy", "命中规则"}, {"boundary", "边界判定"},
      {"sensor_receive_timeout_ms", "传感器超时", "ms"},
      {"source_timestamp_future_tolerance_ms", "时间戳超前容差", "ms"}, {"clear_ms", "清除延时", "ms"}});
  body.add("body_3d.sensor_fault.", {{"requested_action", "故障请求动作"},
                                     {"report_failed_topics", "上报故障话题"}});
  body.finish(previewSections_[5]);
  Rows route(previewGroups_[7], preview_.evaluator);
  route.add("", {{"enabled", "路线评估启用"}, {"base_frame", "坐标系"}});
  route.add("route_work.", {{"input_timeout_ms", "输入超时", "ms"},
                            {"vehicle_status_timeout_ms", "车辆状态超时", "ms"},
                            {"source_timestamp_future_tolerance_ms", "时间戳超前容差", "ms"},
                            {"clear_ms", "清除延时", "ms"}});
  route.finish(previewSections_[7]);
}

void PerceptionPage::syncPreviewDirection()
{
  const bool preview = isPreviewing();
  const auto& data = preview_.protection;
  const QString direction = directionCombo_->currentData().toString();
  const QString group = groupCombo_->currentData().toString();
  const QString prefix = "body_3d.directions." + direction + '.';
  const QString region = prefix + "groups." + group + '.';
  protectionHint_->setVisible(preview && data.isEmpty());
  groupEnabledCheck_->setVisible(!preview);
  sourceTitle_->setVisible(!preview);
  sourceCombo_->setVisible(!preview);
  boxEditor_->setVisible(!preview);
  previewBoxes_->hide();
  previewGroupFields_->hide();
  previewSections_[6]->hide();
  if (!preview) return;
  Rows details(previewGroups_[6], data);
  details.add(prefix, {{"enabled", "方向启用"}, {"reference_point.mode", "参考点模式"},
                       {"reference_point.x", "参考点 X", "m"}, {"reference_point.y", "参考点 Y", "m"},
                       {"reference_point.z", "参考点 Z", "m"}});
  const QString sensors = prefix + "sensors.";
  for (auto it = data.lowerBound(sensors); it != data.end() && it.key().startsWith(sensors);)
  {
    const QString id = it.key().mid(sensors.size()).section('.', 0, 0);
    const QString sensor = sensors + id + '.';
    details.add(sensor, {{"enabled", "启用"}, {"required", "必需"}}, id);
    do { ++it; } while (it != data.end() && it.key().startsWith(sensor));
  }
  details.finish(previewSections_[6]);
  Rows groupRows(previewGroupFields_, data);
  groupRows.add(region, {{"enabled", "启用这个区域组", "", true},
                         {"cloud_source", "点云来源", "", true}});
  groupRows.finish();
  if (!previewBoxes_->layout())
  {
    auto* layout = new QVBoxLayout(previewBoxes_);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(7);
  }
  auto* list = previewBoxes_->layout();
  while (auto* item = list->takeAt(0))
  {
    delete item->widget();
    delete item;
  }
  const auto addBoxes = [&](const QString& kind, const QString& title) {
    const QString single = region + kind + "_box";
    const QString many = single + "es[";
    auto append = [&](const QString& key, const QString& name) {
      auto it = data.lowerBound(key);
      if (it == data.end() || !it.key().startsWith(key)) return;
      const QString id = data.value(key + "id");
      const QString sectionKey = previewDirectory_ + '/' + key;
      const bool expanded = previewBoxExpanded_.value(sectionKey, true);
      auto* section = new QWidget(previewBoxes_);
      section->setProperty("boxId", id);
      auto* layout = new QVBoxLayout(section);
      layout->setContentsMargins(0, 0, 0, 0);
      layout->setSpacing(0);
      auto* content = new QWidget(section);
      auto* toggle = new QToolButton(section);
      toggle->setObjectName(QStringLiteral("percPropertySection"));
      toggle->setText(id.isEmpty() ? name : name + "  ·  " + id);
      toggle->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
      toggle->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
      toggle->setCheckable(true);
      toggle->setChecked(expanded);
      toggle->setArrowType(expanded ? Qt::DownArrow : Qt::RightArrow);
      toggle->setCursor(Qt::PointingHandCursor);
      layout->addWidget(toggle);
      layout->addWidget(content);
      Rows box(content, data);
      box.add(key, {{"id", "框 ID", "", true}, {"enabled", "启用这个框", "", true},
                    {"center.x", "中心 X", "m", true}, {"center.y", "中心 Y", "m", true},
                    {"center.z", "中心 Z", "m", true}, {"length", "长度", "m", true},
                    {"width", "宽度", "m", true}, {"height", "高度", "m", true},
                    {"recommended_speed_kmh", "建议速度", "km/h", kind == "decel"}});
      content->setVisible(expanded);
      connect(toggle, &QToolButton::toggled, content, [this, sectionKey, content, toggle](bool open) {
        previewBoxExpanded_[sectionKey] = open;
        content->setVisible(open);
        toggle->setArrowType(open ? Qt::DownArrow : Qt::RightArrow);
      });
      list->addWidget(section);
    };
    append(single + '.', title);
    for (int i = 0; ; ++i)
    {
      const QString key = many + QString::number(i) + "].";
      const auto it = data.lowerBound(key);
      if (it == data.end() || !it.key().startsWith(key)) break;
      append(key, title + QString::number(i + 1));
    }
  };
  addBoxes("decel", QStringLiteral("减速框"));
  addBoxes("stop", QStringLiteral("停车框"));
  previewBoxes_->setVisible(list->count() > 0);
}

void PerceptionPage::syncPreviewRoute()
{
  const bool preview = isPreviewing();
  const auto& data = preview_.evaluator;
  const bool hasOffset = data.contains("route_work.start_offset_m");
  routeHint_->setText(data.isEmpty() ? QStringLiteral("未配置路线评估")
      : QStringLiteral("路线框沿车体 X 轴示意，从起点依次显示停车区和减速区。"));
  routeHint_->setVisible(preview);
  routeEnabledCheck_->setVisible(!preview);
  routeStartSpin_->setReadOnly(preview);
  routeStartSpin_->setButtonSymbols(preview ? QAbstractSpinBox::NoButtons : QAbstractSpinBox::UpDownArrows);
  if (preview && hasOffset) routeStartSpin_->setEnabled(true);
  offsetLabel_->setVisible(!preview || hasOffset);
  routeStartSpin_->setVisible(!preview || hasOffset);
  routeZoneLabel_->setText(preview ? QStringLiteral("查看区域") : QStringLiteral("编辑区域"));
  routeZoneLabel_->setVisible(!preview || !data.isEmpty());
  routeZonesBar_->setVisible(!preview || !data.isEmpty());
  routeZoneEnabledCheck_->setVisible(!preview);
  routeSourceTitle_->setVisible(!preview);
  routeSourceCombo_->setVisible(!preview);
  routeBoxEditor_->setVisible(!preview);
  previewZones_->hide();
  if (!preview) return;
  Rows zone(previewZones_, data);
  const QString prefix = routeZoneCombo_->currentIndex() == 1 ? "route_work.decel_zone."
                                                              : "route_work.stop_zone.";
  zone.add(prefix, {{"length", "长度", "m", true}, {"width", "宽度", "m", true},
                    {"height", "高度", "m", true}, {"offset.y", "Y 偏移", "m", true},
                    {"offset.z", "Z 偏移", "m", true}});
  zone.finish();
}

}  // namespace perception
}  // namespace ant_ui
