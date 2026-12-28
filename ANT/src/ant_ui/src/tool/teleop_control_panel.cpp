#include "ant_ui/tool/teleop_control_panel.h"

#include <QButtonGroup>
#include <QDebug>
#include <QDoubleSpinBox>
#include <QEvent>
#include <QFormLayout>
#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QResizeEvent>
#include <QScrollArea>
#include <QSignalBlocker>
#include <QSizePolicy>
#include <QSpinBox>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>

#include "ant_ui/storage/config_store.h"
#include "ant_ui/teleop/teleop_types.h"
#include "ant_ui/ui/app_theme.h"

namespace ant_ui
{
namespace tool
{
namespace
{

// 配置缺失时的默认值，与 ant_ui.json 模板保持一致。
constexpr double kDefaultMaxLinearKmh = 1.8;  // 0.5 m/s
// 配置允许范围：低于/高于此范围会夹取，而不是让界面出现不可用的 0 上限。
constexpr double kMinMaxLinearKmh = 0.1;
// 内部硬上限的配置范围：默认与绝对上限都是 6.5 km/h，只允许往下调。
constexpr double kMinHardMaxLinearKmh = 0.1;
// 窄面板换行时的最小字段宽度上限：280px 侧栏去掉页边距后约 236px，
// 200px 既能让 QFormLayout 持续按“放不下”折行，又能被窄侧栏完整容下。
constexpr int kNarrowFieldMinWidth = 200;

/**
 * @brief 从 ConfigStore 读一个正数配置并按范围夹取。
 *
 * 非数字/负数/0 → 回退默认（表示配置没写或写坏）；过小/过大 → 夹到边界并告警。
 */
double readConfiguredLimit(const QString& key, double fallback, double minimum, double maximum)
{
  const QString text = view::ConfigStore::value(key, QString::number(fallback));
  bool ok = false;
  const double value = text.toDouble(&ok);
  if (!ok || !std::isfinite(value) || value <= 0.0)
  {
    qWarning().noquote()
        << QStringLiteral("点动配置 %1=%2 无效（应为正数），使用默认值 %3")
               .arg(key, text, QString::number(fallback));
    return fallback;
  }
  if (value < minimum)
  {
    qWarning().noquote()
        << QStringLiteral("点动配置 %1=%2 小于下限 %3，按 %3 使用")
               .arg(key, text, QString::number(minimum));
    return minimum;
  }
  if (value > maximum)
  {
    qWarning().noquote()
        << QStringLiteral("点动配置 %1=%2 超过上限 %3，按 %3 使用")
               .arg(key, text, QString::number(maximum));
    return maximum;
  }
  return value;
}

/** @brief 读取 0–100 的百分比配置；非法/越界回退默认并告警。 */
int readConfiguredPercent(const QString& key, int fallback)
{
  const QString text = view::ConfigStore::value(key, QString::number(fallback));
  bool ok = false;
  const int value = text.toInt(&ok);
  if (!ok || value < 0 || value > 100)
  {
    qWarning().noquote()
        << QStringLiteral("点动配置 %1=%2 无效（应为 0–100 的整数），使用默认值 %3")
               .arg(key, text, QString::number(fallback));
    return fallback;
  }
  return value;
}

/**
 * @brief 「移动速度」控件行：数值框 + km/h / m/s 单位按钮。
 *
 * 宽面板时三个控件排成一行；这一行宽度不足（280px 侧栏、字号放大）时，
 * 单位按钮自动换到数值框下一行并靠右，数值框独占整行。这样外层
 * QFormLayout::WrapLongRows 把标签换行后，数值框里的「3.00 km/h」和两个
 * 单位按钮都能完整显示，不会被侧栏右边缘裁掉。
 */
class LinearSpeedField final : public QWidget
{
public:
  explicit LinearSpeedField(QWidget* parent = nullptr) : QWidget(parent)
  {
    grid_ = new QGridLayout(this);
    grid_->setContentsMargins(0, 0, 0, 0);
    grid_->setHorizontalSpacing(6);
    grid_->setVerticalSpacing(6);
    grid_->setColumnStretch(0, 1);
  }

  void setControls(QDoubleSpinBox* spin, QPushButton* kmh, QPushButton* mps)
  {
    spin_ = spin;
    kmh_ = kmh;
    mps_ = mps;
    applyArrangement(false);
    // 固定一个最小宽度，让外层 WrapLongRows 在窄面板下始终把这一行当作
    // “放不下、需要换行”的长行：否则折行后 minimumSize 变小，表单会把标签
    // 挪回左侧、可用宽度又变窄，排列来回抖动。上限 kNarrowFieldMinWidth（200）
    // 保证字号放大时也能在 280px 侧栏（去掉页边距后约 236px）内放下——此时
    // 单位按钮已独占第二行。
    const int spacing = grid_->horizontalSpacing();
    const int wideMin = std::max(spin_->minimumWidth(), spin_->minimumSizeHint().width()) +
                        spacing + kmh_->sizeHint().width() + spacing + mps_->sizeHint().width();
    setMinimumWidth(std::min(wideMin, kNarrowFieldMinWidth));
  }

protected:
  void changeEvent(QEvent* event) override
  {
    QWidget::changeEvent(event);
    // 字号/样式在设置窗口里改变后，即使这一行的宽度没变也要按新的 sizeHint
    // 重新判断是否需要把单位按钮折到下一行。
    if (event != nullptr &&
        (event->type() == QEvent::FontChange || event->type() == QEvent::StyleChange))
    {
      updateArrangement();
    }
  }

  void resizeEvent(QResizeEvent* event) override
  {
    QWidget::resizeEvent(event);
    updateArrangement();
  }

private:
  int wideRowWidth() const
  {
    if (spin_ == nullptr || kmh_ == nullptr || mps_ == nullptr)
    {
      return 0;
    }
    const int spacing = grid_->horizontalSpacing();
    return spin_->sizeHint().width() + spacing + kmh_->sizeHint().width() + spacing +
           mps_->sizeHint().width();
  }

  void updateArrangement()
  {
    if (spin_ == nullptr)
    {
      return;
    }
    const bool stacked = width() < wideRowWidth();
    if (stacked != stacked_)
    {
      applyArrangement(stacked);
    }
  }

  void applyArrangement(bool stacked)
  {
    stacked_ = stacked;
    if (spin_ == nullptr)
    {
      return;
    }
    grid_->removeWidget(spin_);
    grid_->removeWidget(kmh_);
    grid_->removeWidget(mps_);
    if (stacked)
    {
      // 数值框占满整行；两个单位按钮在下一行靠右（第 0 列留空拉伸）。
      grid_->addWidget(spin_, 0, 0, 1, 3);
      grid_->addWidget(kmh_, 1, 1);
      grid_->addWidget(mps_, 1, 2);
    }
    else
    {
      grid_->addWidget(spin_, 0, 0);
      grid_->addWidget(kmh_, 0, 1);
      grid_->addWidget(mps_, 0, 2);
    }
    grid_->invalidate();
    updateGeometry();
  }

  QGridLayout* grid_{nullptr};
  QDoubleSpinBox* spin_{nullptr};
  QPushButton* kmh_{nullptr};
  QPushButton* mps_{nullptr};
  bool stacked_{false};
};

}  // namespace

TeleopControlPanel::TeleopControlPanel(QWidget* parent) : QWidget(parent)
{
  // 内部硬上限：默认 6.5 km/h；配置只能往下调，超过 6.5 会被夹取并告警。
  const double hardMaxKmh =
      readConfiguredLimit(QStringLiteral("hard_max_linear_speed_kmh"),
                          teleop::kHardMaxKmh, kMinHardMaxLinearKmh, teleop::kHardMaxKmh);
  hardMaxMps_ = std::clamp(hardMaxKmh / teleop::kKmhPerMps, 0.0, teleop::kHardMaxVx);
  // 控制页可选速度（默认 1.8 km/h）不能超过内部硬上限。
  const double maxLinearKmh =
      readConfiguredLimit(QStringLiteral("max_linear_speed_kmh"), kDefaultMaxLinearKmh,
                          kMinMaxLinearKmh, hardMaxKmh);
  maxLinearMps_ = std::clamp(maxLinearKmh / teleop::kKmhPerMps, 0.0, hardMaxMps_);
  linearMps_ = maxLinearMps_;
  liftSpeedPercent_ =
      readConfiguredPercent(QStringLiteral("lift_speed_percent"),
                            teleop::kDefaultLiftSpeedPercent);
  tiltSpeedPercent_ =
      readConfiguredPercent(QStringLiteral("tilt_speed_percent"),
                            teleop::kDefaultTiltSpeedPercent);

  buildUi();
  applyThemeStyle();
  refreshUnitUi();
  setControlActive(false);
}

double TeleopControlPanel::steeringAngleDegrees() const
{
  return teleop::kSteeringAngleDegrees;
}

double TeleopControlPanel::tiltAngleDegrees() const
{
  return tiltAngleSpin_ != nullptr ? tiltAngleSpin_->value() : 0.0;
}

void TeleopControlPanel::setTiltAngleRowVisible(bool visible)
{
  // 只切可见性，控件和已填数值都保留；当前默认隐藏，按下 0/5 仍照常发 tilt 命令。
  if (tiltAngleLabel_ != nullptr)
  {
    tiltAngleLabel_->setVisible(visible);
  }
  if (tiltAngleSpin_ != nullptr)
  {
    tiltAngleSpin_->setVisible(visible);
  }
}

void TeleopControlPanel::buildUi()
{
  setObjectName(QStringLiteral("teleopControlPanel"));
  setFocusPolicy(Qt::NoFocus);
  setMinimumWidth(280);
  setMaximumWidth(420);
  setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Expanding);
  setStyleSheet(QStringLiteral(
      "#teleopControlPanel { background:#2b2f33; border-left:1px solid #4b5054; }"
      "QWidget#teleopControlContent { background:#2b2f33; }"
      "QFrame#teleopSection { background:#303438; border:1px solid #41474c;"
      "  border-radius:3px; }"
      "QLabel#teleopSectionTitle { background:#3a4045; color:#e8edf2; font-size:12px;"
      "  font-weight:600; padding-left:8px; border-top-left-radius:3px;"
      "  border-top-right-radius:3px; }"
      "QWidget#teleopSectionBody { background:transparent; }"
      // QFormLayout 自动创建的字段标签没有 objectName/role，默认调色板是深色字，
      // 必须给所有 QLabel 一个兜底颜色；更具体的标题/字段规则会覆盖它。
      "QLabel { color:#c3ccd4; }"
      "QLabel[role=\"fieldLabel\"] { color:#9fb0bf; font-size:12px; }"
      "QLabel#teleopStateLabel { font-size:12px; font-weight:600; }"
      "QLabel#teleopHintLabel { color:#9aa6b2; font-size:11px; }"
      "QLabel[role=\"teleopValue\"] { color:#7fd1ff; font-size:13px;"
      "  font-family:'Consolas','Monaco',monospace; }"
      "QLineEdit, QSpinBox, QDoubleSpinBox { color:#f1f5f8; background:#353a3e;"
      "  border:1px solid #555b60; border-radius:3px; padding:3px 6px;"
      "  font-size:12px; min-height:22px; selection-background-color:#4a90d9; }"
      "QSpinBox:disabled, QDoubleSpinBox:disabled { color:#8a949c; background:#2c3033;"
      "  border-color:#3f4549; }"
      "QPushButton { color:#f0f0f0; background:#404040;"
      "  border:1px solid #666666; border-radius:3px; padding:4px 10px;"
      "  min-height:24px; font-size:12px; }"
      "QPushButton:hover { background:#505050; }"
      "QPushButton:pressed { background:#303030; }"
      "QPushButton:disabled { color:#8a949c; background:#33373a;"
      "  border-color:#454b50; }"
      "QPushButton[role=\"teleopUnit\"] { min-height:22px; padding:2px 10px; }"
      "QPushButton[role=\"teleopUnit\"]:checked { background:#4a90d9;"
      "  border-color:#3a7bc8; color:#ffffff; }"
      "QPushButton[role=\"teleopUnit\"]:checked:hover { background:#5a9ee8; }"
      "QPushButton[role=\"teleopUnit\"]:checked:disabled { background:#35506b;"
      "  border-color:#3a4a5a; color:#aab4bd; }"
      // 禁用态统一压成深色（含仍处于 checked 的单位按钮），避免看起来还能点。
      "QPushButton[role=\"teleopUnit\"]:disabled { background:#2f3337;"
      "  border-color:#454b50; color:#8a949c; }"
      // 单位按钮同时处于 checked + disabled：用 objectName 规则压过 :checked 的蓝色。
      "QPushButton#teleopUnitKmhButton:disabled,"
      "QPushButton#teleopUnitMpsButton:disabled { background:#2f3337;"
      "  border-color:#454b50; color:#8a949c; }"
      "QScrollBar:vertical { background:#2b2f33; width:10px; margin:0; }"
      "QScrollBar::handle:vertical { background:#4b5054; min-height:24px;"
      "  border-radius:5px; }"
      "QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical { height:0; }"
      "QScrollBar::add-page:vertical, QScrollBar::sub-page:vertical {"
      "  background:transparent; }"));
  baseStyleSheet_ = styleSheet();

  auto* root = new QVBoxLayout(this);
  root->setContentsMargins(0, 0, 0, 0);
  root->setSpacing(0);

  auto* scroll = new QScrollArea(this);
  scroll->setObjectName(QStringLiteral("teleopControlScroll"));
  scroll->setWidgetResizable(true);
  scroll->setFrameShape(QFrame::NoFrame);
  scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
  scroll->setFocusPolicy(Qt::NoFocus);
  scroll->setStyleSheet(
      QStringLiteral("QScrollArea { background:transparent; border:0; }"));
  scroll->viewport()->setAutoFillBackground(false);
  root->addWidget(scroll);

  auto* content = new QWidget(scroll);
  content->setObjectName(QStringLiteral("teleopControlContent"));
  auto* contentLayout = new QVBoxLayout(content);
  contentLayout->setContentsMargins(8, 8, 8, 8);
  contentLayout->setSpacing(8);
  scroll->setWidget(content);

  const auto makeSection = [content, contentLayout](const QString& text) {
    auto* frame = new QFrame(content);
    frame->setObjectName(QStringLiteral("teleopSection"));
    auto* frameLayout = new QVBoxLayout(frame);
    frameLayout->setContentsMargins(0, 0, 0, 0);
    frameLayout->setSpacing(0);

    auto* title = new QLabel(text, frame);
    title->setObjectName(QStringLiteral("teleopSectionTitle"));
    title->setWordWrap(true);
    title->setMinimumHeight(24);
    title->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Minimum);
    title->setAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    title->setFocusPolicy(Qt::NoFocus);
    frameLayout->addWidget(title);

    auto* body = new QWidget(frame);
    body->setObjectName(QStringLiteral("teleopSectionBody"));
    auto* bodyLayout = new QVBoxLayout(body);
    bodyLayout->setContentsMargins(8, 6, 8, 8);
    bodyLayout->setSpacing(6);
    frameLayout->addWidget(body);

    contentLayout->addWidget(frame);
    return bodyLayout;
  };

  // ---- 速度 ----
  QVBoxLayout* speedLayout = makeSection(QStringLiteral("速度"));

  auto* stateIntro = new QLabel(QStringLiteral("控制状态"), content);
  stateIntro->setProperty("role", QStringLiteral("fieldLabel"));
  stateIntro->setFocusPolicy(Qt::NoFocus);
  stateLabel_ = new QLabel(QStringLiteral("未控制"), content);
  stateLabel_->setObjectName(QStringLiteral("teleopControlStateLabel"));
  stateLabel_->setFocusPolicy(Qt::NoFocus);
  // 编辑态的「编辑中（已暂停发送）」较长：字号放大时允许在字段列内折行，
  // 不再把整张表单的最小宽度撑得比侧栏还宽。
  stateLabel_->setWordWrap(true);

  auto* hint = new QLabel(
      QStringLiteral("W/S 前进/后退；A/D 转向 ±%1°；1/2 起升、3/4 倾斜、0/5 门架回零；"
                     "松开后起升保持、倾斜停止。移动速度按设定值固定发送（km/h），"
                     "按住不递增。速度/泵速默认锁定：点击「编辑」暂停发送点动帧"
                     "（等同失去控制）并解锁，改完点击「保存设置」保存并恢复控制车辆；"
                     "编辑期间 W/A/S/D 不发送点动命令。")
          .arg(QString::number(teleop::kSteeringAngleDegrees, 'f', 0)),
      content);
  hint->setObjectName(QStringLiteral("teleopHintLabel"));
  hint->setWordWrap(true);
  hint->setFocusPolicy(Qt::NoFocus);
  speedLayout->addWidget(hint);
  // 控制页不展示操作说明，仅保留控件与文案，后续需要时可直接恢复显示。
  hint->setVisible(false);

  auto* form = new QFormLayout();
  form->setContentsMargins(0, 0, 0, 0);
  form->setHorizontalSpacing(8);
  form->setVerticalSpacing(6);
  // 与「路线」页一致的窄面板策略：字段放不下时自动换到标签下一行，
  // 而不是把内容撑得比侧栏还宽（横向滚动条关闭时会被裁掉）。
  form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
  form->setRowWrapPolicy(QFormLayout::WrapLongRows);
  form->setLabelAlignment(Qt::AlignLeft | Qt::AlignVCenter);
  form->setFormAlignment(Qt::AlignLeft | Qt::AlignTop);
  // 「控制状态」和下面的输入项共用同一张表单：窄面板时同样按 WrapLongRows
  // 换行（编辑态的「编辑中（已暂停发送）」较长，单独用 QHBoxLayout 会把内容
  // 撑宽，出现滚动条后被裁掉）。
  form->addRow(stateIntro, stateLabel_);

  auto* linearRow = new LinearSpeedField(content);

  linearSpin_ = new QDoubleSpinBox(linearRow);
  linearSpin_->setObjectName(QStringLiteral("teleopLinearSpeedSpin"));
  linearSpin_->setDecimals(2);
  linearSpin_->setKeyboardTracking(false);
  linearSpin_->setAlignment(Qt::AlignRight);
  // 控制中允许点击输入数值；获得焦点不会退出控制，只是暂时收不到驾驶键。
  linearSpin_->setFocusPolicy(Qt::ClickFocus);
  linearSpin_->setMinimumWidth(90);
  linearSpin_->setToolTip(
      QStringLiteral("按住 W/S 时发送的固定目标速度（内部换算 km/h）；默认锁定，"
                     "点击「编辑」暂停发送后解锁；按 Enter 或点击画布恢复键盘焦点"));

  QButtonGroup* unitGroup = new QButtonGroup(this);
  unitGroup->setObjectName(QStringLiteral("teleopUnitButtonGroup"));
  unitGroup->setExclusive(true);

  kmhButton_ = new QPushButton(QStringLiteral("km/h"), linearRow);
  kmhButton_->setObjectName(QStringLiteral("teleopUnitKmhButton"));
  kmhButton_->setProperty("role", QStringLiteral("teleopUnit"));
  kmhButton_->setCheckable(true);
  kmhButton_->setFocusPolicy(Qt::NoFocus);
  kmhButton_->setToolTip(
      QStringLiteral("以 km/h 显示和输入移动速度；发送给车体时也用 km/h"));
  unitGroup->addButton(kmhButton_);

  mpsButton_ = new QPushButton(QStringLiteral("m/s"), linearRow);
  mpsButton_->setObjectName(QStringLiteral("teleopUnitMpsButton"));
  mpsButton_->setProperty("role", QStringLiteral("teleopUnit"));
  mpsButton_->setCheckable(true);
  mpsButton_->setFocusPolicy(Qt::NoFocus);
  mpsButton_->setToolTip(
      QStringLiteral("以 m/s 显示和输入移动速度；发送前自动 ×3.6 换算为 km/h"));
  unitGroup->addButton(mpsButton_);

  linearRow->setControls(linearSpin_, kmhButton_, mpsButton_);
  form->addRow(QStringLiteral("移动速度"), linearRow);

  liftSpeedSpin_ = new QSpinBox(content);
  liftSpeedSpin_->setObjectName(QStringLiteral("teleopLiftSpeedPercent"));
  liftSpeedSpin_->setRange(0, 100);
  liftSpeedSpin_->setSuffix(QStringLiteral(" %"));
  liftSpeedSpin_->setKeyboardTracking(false);
  liftSpeedSpin_->setAlignment(Qt::AlignRight);
  liftSpeedSpin_->setFocusPolicy(Qt::ClickFocus);
  liftSpeedSpin_->setToolTip(
      QStringLiteral("起升泵速请求值（KeyboardControl.lift_speed_percent），0–100%；"
                     "0 = 不动作，实际由车体执行；默认锁定，点击「编辑」暂停发送后"
                     "解锁；按 Enter 或点击画布恢复键盘焦点"));
  form->addRow(QStringLiteral("起升泵速"), liftSpeedSpin_);

  tiltSpeedSpin_ = new QSpinBox(content);
  tiltSpeedSpin_->setObjectName(QStringLiteral("teleopTiltSpeedPercent"));
  tiltSpeedSpin_->setRange(0, 100);
  tiltSpeedSpin_->setSuffix(QStringLiteral(" %"));
  tiltSpeedSpin_->setKeyboardTracking(false);
  tiltSpeedSpin_->setAlignment(Qt::AlignRight);
  tiltSpeedSpin_->setFocusPolicy(Qt::ClickFocus);
  tiltSpeedSpin_->setToolTip(
      QStringLiteral("倾斜泵速请求值（KeyboardControl.tilt_speed_percent），0–100%；"
                     "0 = 不动作，实际由车体执行；默认锁定，点击「编辑」暂停发送后"
                     "解锁；按 Enter 或点击画布恢复键盘焦点"));
  form->addRow(QStringLiteral("倾斜泵速"), tiltSpeedSpin_);

  // 「门架角度」保留为可填具体角度值的输入框；当前默认隐藏整行（不删除控件）。
  // 具体角度只在回零/固定角度状态切换时读取：按住 0/5 发 TILT_ZERO=2，
  // 松开发 TILT_STOP=3（保持当前角度）；空按 3/4 等其它状态不读取该值。
  tiltAngleSpin_ = new QDoubleSpinBox(content);
  tiltAngleSpin_->setObjectName(QStringLiteral("teleopTiltAngleSpin"));
  tiltAngleSpin_->setDecimals(1);
  tiltAngleSpin_->setRange(0.0, 90.0);
  tiltAngleSpin_->setSingleStep(1.0);
  tiltAngleSpin_->setSuffix(QStringLiteral(" °"));
  tiltAngleSpin_->setKeyboardTracking(false);
  tiltAngleSpin_->setAlignment(Qt::AlignRight);
  tiltAngleSpin_->setFocusPolicy(Qt::ClickFocus);
  tiltAngleSpin_->setToolTip(
      QStringLiteral("门架角度（度）：填写具体角度值；仅在按住回零(0/5)或固定角度状态"
                     "切换时读取。默认锁定，点击「编辑」暂停发送后解锁；当前行暂时隐藏，"
                     "回零/固定角度键位仍有效；KeyboardControl 无角度字段，本值只缓存在"
                     "界面层"));
  form->addRow(QStringLiteral("门架角度"), tiltAngleSpin_);
  tiltAngleLabel_ = form->labelForField(tiltAngleSpin_);
  if (tiltAngleLabel_ != nullptr)
  {
    tiltAngleLabel_->setObjectName(QStringLiteral("teleopTiltAngleLabel"));
  }
  // 按需求暂时隐藏整行；控件、数值和读取逻辑都保留，以后可直接恢复显示。
  setTiltAngleRowVisible(false);

  auto* formHost = new QWidget(content);
  formHost->setLayout(form);
  speedLayout->addWidget(formHost);

  // 「编辑」在「保存设置」左侧：点击后才解锁速度/泵速；宿主会先暂停发送
  // （补一帧 mode=0，等同失去控制），保存时内部重启一次控制恢复发送。
  auto* settingsButtonRow = new QHBoxLayout();
  settingsButtonRow->setContentsMargins(0, 0, 0, 0);
  settingsButtonRow->setSpacing(6);

  editSettingsButton_ = new QPushButton(QStringLiteral("编辑"), content);
  editSettingsButton_->setObjectName(QStringLiteral("teleopEditSettingsButton"));
  editSettingsButton_->setFocusPolicy(Qt::NoFocus);
  editSettingsButton_->setAutoDefault(false);
  editSettingsButton_->setMinimumWidth(72);
  editSettingsButton_->setToolTip(
      QStringLiteral("解锁速度/泵速设置。点击后立即暂停发送点动帧（先补一帧 mode=0 "
                     "零速，等同失去控制），改完点击「保存设置」恢复控制车辆；仅在"
                     "控制中可用"));
  settingsButtonRow->addWidget(editSettingsButton_);

  saveSettingsButton_ = new QPushButton(QStringLiteral("保存设置"), content);
  saveSettingsButton_->setObjectName(QStringLiteral("teleopSaveSettingsButton"));
  saveSettingsButton_->setFocusPolicy(Qt::NoFocus);
  saveSettingsButton_->setAutoDefault(false);
  saveSettingsButton_->setToolTip(
      QStringLiteral("保存当前移动速度与起升/倾斜泵速，并在控制中内部重启一次"
                     "（mode=0 → mode=1）后恢复发送；仅在点击「编辑」解锁后可用"));
  settingsButtonRow->addWidget(saveSettingsButton_, 1);
  speedLayout->addLayout(settingsButtonRow);

  saveStatusLabel_ = new QLabel(content);
  saveStatusLabel_->setObjectName(QStringLiteral("teleopSaveStatusLabel"));
  saveStatusLabel_->setProperty("role", QStringLiteral("fieldLabel"));
  saveStatusLabel_->setWordWrap(true);
  saveStatusLabel_->setFocusPolicy(Qt::NoFocus);
  speedLayout->addWidget(saveStatusLabel_);

  maxHintLabel_ = new QLabel(content);
  maxHintLabel_->setObjectName(QStringLiteral("teleopMaxHintLabel"));
  maxHintLabel_->setProperty("role", QStringLiteral("fieldLabel"));
  maxHintLabel_->setWordWrap(true);
  maxHintLabel_->setFocusPolicy(Qt::NoFocus);
  speedLayout->addWidget(maxHintLabel_);
  // 速度上限/泵速说明不占用控制页空间；refreshMaxHint() 仍继续同步隐藏文案。
  maxHintLabel_->setVisible(false);

  {
    const QSignalBlocker liftBlocker(liftSpeedSpin_);
    const QSignalBlocker tiltBlocker(tiltSpeedSpin_);
    liftSpeedSpin_->setValue(liftSpeedPercent_);
    tiltSpeedSpin_->setValue(tiltSpeedPercent_);
  }

  connect(linearSpin_, QOverload<double>::of(&QDoubleSpinBox::valueChanged), this,
          &TeleopControlPanel::onLinearEdited);
  connect(liftSpeedSpin_, QOverload<int>::of(&QSpinBox::valueChanged), this,
          &TeleopControlPanel::onLiftSpeedEdited);
  connect(tiltSpeedSpin_, QOverload<int>::of(&QSpinBox::valueChanged), this,
          &TeleopControlPanel::onTiltSpeedEdited);

  // 数值框按 Enter 提交后把焦点交还画布，WASD 立即恢复为驾驶键。
  const auto connectReturnToCanvas = [this](QWidget* spin) {
    if (auto* edit = spin->findChild<QLineEdit*>())
    {
      connect(edit, &QLineEdit::returnPressed, this,
              [this]() { emit keyboardFocusRequested(); });
    }
  };
  connectReturnToCanvas(linearSpin_);
  connectReturnToCanvas(liftSpeedSpin_);
  connectReturnToCanvas(tiltSpeedSpin_);

  connect(kmhButton_, &QPushButton::clicked, this, [this]() {
    setLinearUnit(LinearUnit::KilometersPerHour);
    emit keyboardFocusRequested();
  });
  connect(mpsButton_, &QPushButton::clicked, this, [this]() {
    setLinearUnit(LinearUnit::MetersPerSecond);
    emit keyboardFocusRequested();
  });
  connect(editSettingsButton_, &QPushButton::clicked, this,
          [this]() { emit settingsEditRequested(); });
  connect(saveSettingsButton_, &QPushButton::clicked, this, [this]() {
    emit saveSettingsRequested();
    emit keyboardFocusRequested();
  });

  // ---- 运行数据 ----
  QVBoxLayout* dataLayout = makeSection(QStringLiteral("运行数据"));
  QFormLayout* dataForm = new QFormLayout();
  dataForm->setContentsMargins(0, 0, 0, 0);
  dataForm->setHorizontalSpacing(8);
  dataForm->setVerticalSpacing(6);

  directionLabel_ = new QLabel(QStringLiteral("静止"), content);
  directionLabel_->setObjectName(QStringLiteral("teleopDirectionLabel"));
  directionLabel_->setProperty("role", QStringLiteral("teleopValue"));
  directionLabel_->setFocusPolicy(Qt::NoFocus);
  dataForm->addRow(QStringLiteral("行进方向"), directionLabel_);

  steeringLabel_ = new QLabel(QStringLiteral("直行"), content);
  steeringLabel_->setObjectName(QStringLiteral("teleopSteeringLabel"));
  steeringLabel_->setProperty("role", QStringLiteral("teleopValue"));
  steeringLabel_->setFocusPolicy(Qt::NoFocus);
  dataForm->addRow(QStringLiteral("当前转向"), steeringLabel_);

  currentLiftLabel_ = new QLabel(QStringLiteral("保持"), content);
  currentLiftLabel_->setObjectName(QStringLiteral("teleopCurrentLiftLabel"));
  currentLiftLabel_->setProperty("role", QStringLiteral("teleopValue"));
  currentLiftLabel_->setFocusPolicy(Qt::NoFocus);
  dataForm->addRow(QStringLiteral("起升状态"), currentLiftLabel_);

  currentTiltLabel_ = new QLabel(QStringLiteral("停止"), content);
  currentTiltLabel_->setObjectName(QStringLiteral("teleopCurrentTiltLabel"));
  currentTiltLabel_->setProperty("role", QStringLiteral("teleopValue"));
  currentTiltLabel_->setFocusPolicy(Qt::NoFocus);
  dataForm->addRow(QStringLiteral("倾斜状态"), currentTiltLabel_);

  motionLabel_ = new QLabel(QStringLiteral("静止"), content);
  motionLabel_->setObjectName(QStringLiteral("teleopMotionLabel"));
  motionLabel_->setProperty("role", QStringLiteral("teleopValue"));
  motionLabel_->setFocusPolicy(Qt::NoFocus);
  dataForm->addRow(QStringLiteral("当前动作"), motionLabel_);

  auto* dataHost = new QWidget(content);
  dataHost->setLayout(dataForm);
  dataLayout->addWidget(dataHost);

  auto* dataHint = new QLabel(
      QStringLiteral("以上为发送给车体的请求值，不是底盘实测反馈"), content);
  dataHint->setObjectName(QStringLiteral("teleopDataHintLabel"));
  dataHint->setProperty("role", QStringLiteral("fieldLabel"));
  dataHint->setWordWrap(true);
  dataHint->setFocusPolicy(Qt::NoFocus);
  dataLayout->addWidget(dataHint);

  contentLayout->addStretch();
}

void TeleopControlPanel::refreshTheme()
{
  applyThemeStyle();
}

void TeleopControlPanel::applyThemeStyle()
{
  if (baseStyleSheet_.isEmpty())
  {
    return;
  }
  if (!ant_ui::ui::uiStyleIsOne())
  {
    setStyleSheet(baseStyleSheet_);
    return;
  }

  // 风格 1：控制车体页与站点页/路线页共用右侧页背景色，并把分区、输入框、按钮和
  // 滚动条从原有硬编码灰色派生到同一套调色板；文字/单位按钮强调色保持原设置。
  const ant_ui::ui::RegionPalette p = ant_ui::ui::stationRoutePalette();
  const auto c = [](const QColor& color) { return ant_ui::ui::cssColor(color); };
  QString themeStyle;
  themeStyle +=
      QStringLiteral("#teleopControlPanel { background:%1; border-left:1px solid %2; }")
          .arg(c(p.background), c(p.border));
  themeStyle +=
      QStringLiteral("QWidget#teleopControlContent { background:%1; }").arg(c(p.background));
  themeStyle +=
      QStringLiteral("QFrame#teleopSection { background:%1; border:1px solid %2; }")
          .arg(c(p.surface), c(p.border));
  themeStyle +=
      QStringLiteral("QLabel#teleopSectionTitle { background:%1; }").arg(c(p.raised));
  themeStyle +=
      QStringLiteral("QLineEdit, QSpinBox, QDoubleSpinBox { background:%1;"
                     " border:1px solid %2; }")
          .arg(c(p.inputBackground), c(p.border));
  themeStyle +=
      QStringLiteral("QSpinBox:disabled, QDoubleSpinBox:disabled { background:%1;"
                     " border-color:%2; }")
          .arg(c(p.surface), c(p.border));
  themeStyle +=
      QStringLiteral("QPushButton { background:%1; border:1px solid %2; }")
          .arg(c(p.raised), c(p.border));
  themeStyle += QStringLiteral("QPushButton:hover { background:%1; }").arg(c(p.hover));
  themeStyle += QStringLiteral("QPushButton:pressed { background:%1; }").arg(c(p.pressed));
  themeStyle +=
      QStringLiteral("QPushButton:disabled { background:%1; border-color:%2; }")
          .arg(c(p.surface), c(p.border));
  themeStyle +=
      QStringLiteral("QPushButton[role=\"teleopUnit\"]:disabled,"
                     "QPushButton#teleopUnitKmhButton:disabled,"
                     "QPushButton#teleopUnitMpsButton:disabled {"
                     " background:%1; border-color:%2; }")
          .arg(c(p.surface), c(p.border));
  themeStyle +=
      QStringLiteral("QPushButton[role=\"teleopUnit\"]:checked:disabled {"
                     " background:%1; border-color:%2; }")
          .arg(c(p.surface), c(p.border));
  themeStyle +=
      QStringLiteral("QScrollBar:vertical { background:%1; }").arg(c(p.background));
  themeStyle +=
      QStringLiteral("QScrollBar::handle:vertical { background:%1; }").arg(c(p.border));
  setStyleSheet(baseStyleSheet_ + themeStyle);
}

double TeleopControlPanel::linearDisplayValue(double mps) const
{
  return unit_ == LinearUnit::KilometersPerHour ? mps * teleop::kKmhPerMps : mps;
}

void TeleopControlPanel::refreshUnitUi()
{
  if (linearSpin_ == nullptr)
  {
    return;
  }

  const bool kmh = unit_ == LinearUnit::KilometersPerHour;
  {
    const QSignalBlocker blocker(linearSpin_);
    const double displayMax = linearDisplayValue(maxLinearMps_);
    linearSpin_->setDecimals(2);
    linearSpin_->setSingleStep(kmh ? 0.1 : 0.05);
    linearSpin_->setSuffix(kmh ? QStringLiteral(" km/h") : QStringLiteral(" m/s"));
    linearSpin_->setRange(0.0, std::max(0.0, displayMax));
    linearSpin_->setValue(std::clamp(linearDisplayValue(linearMps_), 0.0, displayMax));
  }

  if (kmhButton_ != nullptr && mpsButton_ != nullptr)
  {
    const QSignalBlocker kmhBlocker(kmhButton_);
    const QSignalBlocker mpsBlocker(mpsButton_);
    kmhButton_->setChecked(kmh);
    mpsButton_->setChecked(!kmh);
  }

  refreshMaxHint();
  refreshTelemetryUi();
}

void TeleopControlPanel::refreshMaxHint()
{
  if (maxHintLabel_ == nullptr)
  {
    return;
  }
  const QString text =
      QStringLiteral("移动速度：%1 km/h（%2 m/s），W/S 按该值固定发送，按住不递增\n"
                     "内部硬上限：%3 km/h"
                     "（hard_max_linear_speed_kmh，默认 6.5、只能调低）\n"
                     "起升/倾斜泵速请求值：%4% / %5%（0–100%，0 = 不动作，实际由车体执行）\n"
                     "默认值来自 ant_ui.json 的 teleop 段；「保存设置」只对本次运行生效。")
          .arg(QString::number(maxLinearMps_ * teleop::kKmhPerMps, 'f', 2),
               QString::number(maxLinearMps_, 'f', 2))
          .arg(QString::number(hardMaxMps_ * teleop::kKmhPerMps, 'f', 2))
          .arg(liftSpeedPercent_)
          .arg(tiltSpeedPercent_);
  maxHintLabel_->setText(text);
}

void TeleopControlPanel::refreshTelemetryUi()
{
  if (directionLabel_ != nullptr)
  {
    directionLabel_->setText(directionText(telemetryLinearMps_));
  }
  if (steeringLabel_ != nullptr)
  {
    steeringLabel_->setText(steeringText(telemetrySteeringAngleRad_));
  }
  if (currentLiftLabel_ != nullptr)
  {
    currentLiftLabel_->setText(liftStateText(telemetryLift_));
  }
  if (currentTiltLabel_ != nullptr)
  {
    currentTiltLabel_->setText(tiltStateText(telemetryTilt_));
  }
  refreshMotionLabel();
}

QString TeleopControlPanel::directionText(double mps) const
{
  if (mps > 0.01)
  {
    return QStringLiteral("前进");
  }
  if (mps < -0.01)
  {
    return QStringLiteral("后退");
  }
  return QStringLiteral("静止");
}

QString TeleopControlPanel::steeringText(double steeringAngleRad) const
{
  if (steeringAngleRad > 0.01)
  {
    return QStringLiteral("左转");
  }
  if (steeringAngleRad < -0.01)
  {
    return QStringLiteral("右转");
  }
  return QStringLiteral("直行");
}

void TeleopControlPanel::refreshMotionLabel()
{
  if (motionLabel_ == nullptr)
  {
    return;
  }

  const bool movingLinear = std::abs(telemetryLinearMps_) >= 0.01;
  const bool movingSteering = std::abs(telemetrySteeringAngleRad_) >= 0.01;
  QString motion;
  if (!movingLinear && !movingSteering)
  {
    motion = QStringLiteral("静止");
  }
  else
  {
    motion = movingLinear ? (telemetryLinearMps_ > 0.0 ? QStringLiteral("前进")
                                                       : QStringLiteral("后退"))
                          : QStringLiteral("静止");
    if (movingSteering)
    {
      motion += telemetrySteeringAngleRad_ > 0.0 ? QStringLiteral(" · 左转")
                                                 : QStringLiteral(" · 右转");
    }
    else if (movingLinear)
    {
      motion += QStringLiteral(" · 直行");
    }
  }
  motionLabel_->setText(motion);
}

void TeleopControlPanel::onLinearEdited(double displayValue)
{
  const double rawMps = unit_ == LinearUnit::KilometersPerHour ? displayValue / teleop::kKmhPerMps
                                                               : displayValue;
  const double mps = std::clamp(rawMps, 0.0, maxLinearMps_);
  if (std::abs(mps - linearMps_) <= 1e-9)
  {
    if (std::abs(rawMps - mps) > 1e-9)
    {
      const QSignalBlocker blocker(linearSpin_);
      linearSpin_->setValue(linearDisplayValue(mps));
    }
    return;
  }
  linearMps_ = mps;
  {
    const QSignalBlocker blocker(linearSpin_);
    linearSpin_->setValue(linearDisplayValue(linearMps_));
  }
  markSettingsDirty();
  emit linearSpeedChanged(linearMps_);
}

void TeleopControlPanel::onLiftSpeedEdited(int percent)
{
  const int value = std::clamp(percent, 0, 100);
  if (value == liftSpeedPercent_)
  {
    return;
  }
  liftSpeedPercent_ = value;
  refreshMaxHint();
  markSettingsDirty();
  emit liftSpeedPercentChanged(liftSpeedPercent_);
}

void TeleopControlPanel::onTiltSpeedEdited(int percent)
{
  const int value = std::clamp(percent, 0, 100);
  if (value == tiltSpeedPercent_)
  {
    return;
  }
  tiltSpeedPercent_ = value;
  refreshMaxHint();
  markSettingsDirty();
  emit tiltSpeedPercentChanged(tiltSpeedPercent_);
}

QString TeleopControlPanel::liftStateText(int lift) const
{
  switch (lift)
  {
    case teleop::kLiftRaise: return QStringLiteral("上升");
    case teleop::kLiftLower: return QStringLiteral("下降");
    default: return QStringLiteral("保持");
  }
}

QString TeleopControlPanel::tiltStateText(int tilt) const
{
  switch (tilt)
  {
    case teleop::kTiltBackward: return QStringLiteral("后倾");
    case teleop::kTiltForward: return QStringLiteral("前倾");
    case teleop::kTiltZero: return QStringLiteral("回零");
    default: return QStringLiteral("停止");
  }
}

void TeleopControlPanel::readTiltAngle()
{
  if (tiltAngleSpin_ == nullptr)
  {
    return;
  }
  lastReadTiltAngleDegrees_ = tiltAngleSpin_->value();
  emit tiltAngleRead(lastReadTiltAngleDegrees_);
}

void TeleopControlPanel::setLinearUnit(LinearUnit unit)
{
  if (unit_ == unit)
  {
    return;
  }
  unit_ = unit;
  refreshUnitUi();
}

void TeleopControlPanel::setSaveStatus(const QString& text, const QString& color)
{
  if (saveStatusLabel_ == nullptr)
  {
    return;
  }
  saveStatusLabel_->setText(text);
  saveStatusLabel_->setStyleSheet(QStringLiteral("color:%1;").arg(color));
}

void TeleopControlPanel::markSettingsDirty()
{
  setSaveStatus(QStringLiteral("设置已修改，点击「保存设置」保存并恢复控制"),
                QStringLiteral("#e0b060"));
}

void TeleopControlPanel::setSaveResult(bool ok, const QString& message)
{
  if (ok)
  {
    setSaveStatus(message.isEmpty() ? QStringLiteral("设置已保存并生效") : message,
                  QStringLiteral("#70c070"));
    return;
  }
  const QString detail = message.isEmpty() ? QStringLiteral("未知原因") : message;
  setSaveStatus(QStringLiteral("保存失败：%1").arg(detail), QStringLiteral("#e07070"));
}

void TeleopControlPanel::refreshControlUi()
{
  const bool editable = controlActive_ && settingsEditing_;
  const auto setEditable = [editable](QWidget* widget) {
    if (widget != nullptr)
    {
      widget->setEnabled(editable);
    }
  };
  setEditable(linearSpin_);
  setEditable(liftSpeedSpin_);
  setEditable(tiltSpeedSpin_);
  setEditable(tiltAngleSpin_);
  setEditable(kmhButton_);
  setEditable(mpsButton_);

  if (editSettingsButton_ != nullptr)
  {
    editSettingsButton_->setEnabled(controlActive_ && !settingsEditing_);
  }
  if (saveSettingsButton_ != nullptr)
  {
    saveSettingsButton_->setEnabled(editable);
  }
  if (stateLabel_ == nullptr)
  {
    return;
  }
  // 状态文案变化后，按单行文字宽度重设最小宽度（上限 200）：窄面板下让
  // WrapLongRows 把整行换到「控制状态」标签下方，而字号放大到单行都放不下时
  // 仍允许 wordWrap 在字段列内折行，不会把内容撑得比侧栏还宽。
  const auto applyStateText = [this](const QString& text, const QString& color) {
    stateLabel_->setText(text);
    stateLabel_->setStyleSheet(QStringLiteral("color:%1;").arg(color));
    const int textWidth = stateLabel_->fontMetrics().horizontalAdvance(text);
    stateLabel_->setMinimumWidth(std::min(textWidth, kNarrowFieldMinWidth));
  };
  if (editable)
  {
    applyStateText(QStringLiteral("编辑中（已暂停发送）"), QStringLiteral("#e0b060"));
    return;
  }
  if (controlActive_)
  {
    applyStateText(QStringLiteral("控制中"), QStringLiteral("#4caf50"));
    return;
  }
  applyStateText(QStringLiteral("未控制"), QStringLiteral("#9fb0bf"));
}

void TeleopControlPanel::setControlActive(bool active)
{
  controlActive_ = active;
  settingsEditing_ = false;
  refreshControlUi();
  if (active)
  {
    setSaveStatus(QStringLiteral("设置已生效"), QStringLiteral("#9aa6b2"));
    return;
  }

  setSaveStatus(QString(), QStringLiteral("#9aa6b2"));
  setTelemetry(0.0, 0.0, teleop::kLiftHold, teleop::kTiltStop);
}

void TeleopControlPanel::setSettingsEditing(bool editing)
{
  const bool next = editing && controlActive_;
  if (settingsEditing_ == next)
  {
    refreshControlUi();
    return;
  }
  settingsEditing_ = next;
  refreshControlUi();
  if (next)
  {
    setSaveStatus(
        QStringLiteral("已暂停发送（失去控制）：修改后点击「保存设置」恢复控制"),
        QStringLiteral("#e0b060"));
    return;
  }
  if (controlActive_)
  {
    setSaveStatus(QStringLiteral("设置已生效"), QStringLiteral("#9aa6b2"));
  }
}

void TeleopControlPanel::setTelemetry(double linearMps, double steeringAngleRad, int lift,
                                      int tilt)
{
  const int previousTilt = telemetryTilt_;
  telemetryLinearMps_ = std::isfinite(linearMps) ? linearMps : 0.0;
  telemetrySteeringAngleRad_ =
      std::isfinite(steeringAngleRad) ? steeringAngleRad : 0.0;
  telemetryLift_ = lift;
  telemetryTilt_ = tilt;
  // 只在回零/固定角度状态发生切换时读取一次具体角度值；按住期间不重复读，
  // 这样编辑隐藏输入框不会实时生效，按下/松开 0、5 键时才取值。
  if (controlActive_ && tilt != previousTilt &&
      (tilt == teleop::kTiltZero || tilt == teleop::kTiltStop))
  {
    readTiltAngle();
  }
  refreshTelemetryUi();
}

}  // namespace tool
}  // namespace ant_ui
