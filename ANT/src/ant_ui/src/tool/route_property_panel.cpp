#include "ant_ui/tool/route_property_panel.h"

#include <QAbstractItemView>
#include <QComboBox>
#include <QFormLayout>
#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonValue>
#include <QLabel>
#include <QLineEdit>
#include <QList>
#include <QListWidget>
#include <QListWidgetItem>
#include <QMessageBox>
#include <QPushButton>
#include <QScrollArea>
#include <QSet>
#include <QSignalBlocker>
#include <QSizePolicy>
#include <QVariant>
#include <QVBoxLayout>

#include "ant_ui/storage/config_store.h"
#include "ant_ui/ui/app_theme.h"
#include "forklift_nav_deploy/json/json_edge_types.h"

#include <algorithm>
#include <cmath>

namespace ant_ui
{
namespace tool
{
namespace
{

QString displayDirection(const QString& direction)
{
  if (direction == QStringLiteral("ONE"))
  {
    return QStringLiteral("单向");
  }
  if (direction == QStringLiteral("BOTH"))
  {
    return QStringLiteral("双向");
  }
  return direction.isEmpty() ? QStringLiteral("—") : direction;
}

QString routeFloorText(const forklift_nav::JsonEditorWidget::RouteInfo& info)
{
  if (!info.endpointsValid)
  {
    return QStringLiteral("—");
  }
  if (info.fromFloor == info.toFloor)
  {
    return QString::number(info.fromFloor);
  }
  return QStringLiteral("%1 → %2").arg(info.fromFloor).arg(info.toFloor);
}

QString formatPropertyNumber(double value)
{
  QString text = QString::number(value, 'f', 6);
  if (text.contains(QLatin1Char('.')))
  {
    while (text.endsWith(QLatin1Char('0')))
    {
      text.chop(1);
    }
    if (text.endsWith(QLatin1Char('.')))
    {
      text.chop(1);
    }
  }
  if (text == QStringLiteral("-0"))
  {
    text = QStringLiteral("0");
  }
  return text;
}

bool isPropertyValueSet(const QJsonValue& value)
{
  if (value.isUndefined() || value.isNull())
  {
    return false;
  }
  if (value.isString())
  {
    return !value.toString().trimmed().isEmpty();
  }
  if (value.isArray())
  {
    return !value.toArray().isEmpty();
  }
  if (value.isObject())
  {
    return !value.toObject().isEmpty();
  }
  return true;
}

QString formatPropertyValue(const QJsonValue& value)
{
  if (value.isString())
  {
    return value.toString();
  }
  if (value.isBool())
  {
    return value.toBool() ? QStringLiteral("是") : QStringLiteral("否");
  }
  if (value.isDouble())
  {
    return formatPropertyNumber(value.toDouble());
  }
  if (value.isArray() || value.isObject())
  {
    const QJsonDocument document = value.isArray()
        ? QJsonDocument(value.toArray())
        : QJsonDocument(value.toObject());
    return QString::fromUtf8(document.toJson(QJsonDocument::Compact));
  }
  return QString();
}

QString propertyIdText(const QJsonValue& value)
{
  if (value.isString())
  {
    return value.toString();
  }
  if (value.isDouble())
  {
    const double number = value.toDouble();
    if (std::floor(number) == number)
    {
      return QString::number(static_cast<qlonglong>(number));
    }
    return formatPropertyNumber(number);
  }
  return QString();
}

QStringList propertyTypeItems(const QJsonValue& value)
{
  QStringList parts;
  for (const QJsonValue& item : value.toArray())
  {
    const QString key = item.toString().trimmed();
    if (key.isEmpty())
    {
      continue;
    }
    // 路线属性文本只展示中文名；映射不到的类型回退为原 key，避免丢失数据。
    QString label = key;
    for (const auto& descriptor : forklift_nav::jsonv2::jsonEdgeTypeDescriptors())
    {
      if (descriptor.key == key && !descriptor.displayName.isEmpty())
      {
        label = descriptor.displayName;
        break;
      }
    }
    parts.push_back(label);
  }
  return parts;
}

QStringList propertyStringArrayItems(const QJsonValue& value)
{
  QStringList parts;
  for (const QJsonValue& item : value.toArray())
  {
    const QString text = item.toString().trimmed();
    if (!text.isEmpty())
    {
      parts.push_back(text);
    }
  }
  return parts;
}

/**
 * 选中路线的属性文本。
 *
 * 字段按「基本信息（ID → 名称 → 起点 → 终点）→ 通行属性 → 运动参数 →
 * 避障配置 → 感知配置 → 曲线配置 → 扩展属性」的顺序输出，分组不显示标题、
 * 不插入空行。一级字段行顶格；
 * 同一字段的子项达到 3 项及以上时逐项缩进分行（行首空两个全角字符），
 * 1-2 项保持同行。
 * 只输出有值的字段：空字符串、空数组/对象、缺失的键和 null 都不生成行；
 * schema 未列出的扩展字段保留原键名，避免文本视图丢数据。
 * 视图显示时再按 buildRoutePropertyHtml() 加上 0.3 倍行距（line-height 130%）。
 */
QString buildRoutePropertyText(const QJsonObject& record)
{
  if (record.isEmpty())
  {
    return QString();
  }

  // 一级字段顶格；只有多值字段分行后的子项在行首空两个全角字符。
  const QString subIndent = QStringLiteral("\u3000\u3000");
  const int subItemBreakThreshold = 3;
  QStringList lines;

  const auto addValueLine = [&lines](const QString& label, const QString& value) {
    const QString trimmed = value.trimmed();
    if (!trimmed.isEmpty())
    {
      lines.push_back(label + QStringLiteral("：") + trimmed);
    }
  };
  const auto addText = [&record, &addValueLine](const QString& label, const QString& key) {
    const QJsonValue value = record.value(key);
    if (value.isString())
    {
      addValueLine(label, value.toString());
    }
  };
  const auto addNumber = [&record, &addValueLine](const QString& label, const QString& key,
                                                  const QString& unit) {
    const QJsonValue value = record.value(key);
    if (!value.isDouble())
    {
      return;
    }
    QString text = formatPropertyNumber(value.toDouble());
    if (!unit.isEmpty())
    {
      text += QLatin1Char(' ');
      text += unit;
    }
    addValueLine(label, text);
  };
  const auto addBool = [&record, &addValueLine](const QString& label, const QString& key) {
    const QJsonValue value = record.value(key);
    if (value.isBool())
    {
      addValueLine(label, value.toBool() ? QStringLiteral("是") : QStringLiteral("否"));
    }
  };
  const auto addSubItems = [&lines, &subIndent, subItemBreakThreshold](
                               const QString& label, const QStringList& rawItems) {
    QStringList items;
    for (const QString& raw : rawItems)
    {
      const QString item = raw.trimmed();
      if (!item.isEmpty())
      {
        items.push_back(item);
      }
    }
    if (items.isEmpty())
    {
      return;
    }
    if (items.size() >= subItemBreakThreshold)
    {
      lines.push_back(label + QStringLiteral("："));
      for (const QString& item : items)
      {
        lines.push_back(subIndent + item);
      }
    }
    else
    {
      lines.push_back(label + QStringLiteral("：") +
                      items.join(QStringLiteral("、")));
    }
  };
  const auto addUnknownFields = [&lines, &addSubItems](
                                    const QJsonObject& object,
                                    const QSet<QString>& known) {
    for (auto it = object.constBegin(); it != object.constEnd(); ++it)
    {
      if (known.contains(it.key()) || !isPropertyValueSet(it.value()))
      {
        continue;
      }
      if (it.value().isArray())
      {
        QStringList items;
        for (const QJsonValue& item : it.value().toArray())
        {
          const QString text = formatPropertyValue(item).trimmed();
          if (!text.isEmpty())
          {
            items.push_back(text);
          }
        }
        addSubItems(it.key(), items);
      }
      else
      {
        const QString text = formatPropertyValue(it.value()).trimmed();
        if (!text.isEmpty())
        {
          lines.push_back(it.key() + QStringLiteral("：") + text);
        }
      }
    }
  };

  // 基本信息：名称紧跟 ID。
  addValueLine(QStringLiteral("ID"), propertyIdText(record.value(QStringLiteral("id"))));
  addText(QStringLiteral("名称"), QStringLiteral("name"));
  addText(QStringLiteral("起点"), QStringLiteral("from"));
  addText(QStringLiteral("终点"), QStringLiteral("to"));

  // 通行属性
  addSubItems(QStringLiteral("边类型"), propertyTypeItems(record.value(QStringLiteral("type"))));
  addNumber(QStringLiteral("最大速度"), QStringLiteral("maxSpeed"), QStringLiteral("km/h"));
  const QString direction = record.value(QStringLiteral("direction")).toString().trimmed();
  if (!direction.isEmpty())
  {
    const QString label = displayDirection(direction);
    addValueLine(QStringLiteral("方向"),
                 label == direction ? direction
                                    : QStringLiteral("%1（%2）").arg(label, direction));
  }
  addBool(QStringLiteral("允许旋转"), QStringLiteral("rotationAllowed"));
  addSubItems(QStringLiteral("允许车辆"),
              propertyStringArrayItems(record.value(QStringLiteral("allowedVehicles"))));

  // 运动参数
  addNumber(QStringLiteral("最大加速度"), QStringLiteral("maxAcceleration"),
            QStringLiteral("m/s²"));
  addNumber(QStringLiteral("最大减速度"), QStringLiteral("maxDeceleration"),
            QStringLiteral("m/s²"));
  addNumber(QStringLiteral("最大负载"), QStringLiteral("maxLoad"), QStringLiteral("kg"));

  // 避障配置：方向距离是「启用避障」的子项。
  const QJsonObject avoidance = record.value(QStringLiteral("avoidance")).toObject();
  if (!avoidance.isEmpty())
  {
    const QStringList directionKeys{QStringLiteral("left"), QStringLiteral("right"),
                                    QStringLiteral("front"), QStringLiteral("rear")};
    const QStringList directionLabels{QStringLiteral("左避障"), QStringLiteral("右避障"),
                                      QStringLiteral("前避障"), QStringLiteral("后避障")};
    QStringList directionLines;
    QStringList directionInline;
    for (int i = 0; i < directionKeys.size(); ++i)
    {
      const QJsonValue value = avoidance.value(directionKeys.at(i));
      if (!value.isDouble())
      {
        continue;
      }
      const QString number = formatPropertyNumber(value.toDouble()) + QStringLiteral(" m");
      directionLines.push_back(directionLabels.at(i) + QStringLiteral("：") + number);
      directionInline.push_back(directionLabels.at(i) + QLatin1Char(' ') + number);
    }
    const QJsonValue enabled = avoidance.value(QStringLiteral("enabled"));
    if (enabled.isBool())
    {
      const QString enabledText = enabled.toBool() ? QStringLiteral("是") : QStringLiteral("否");
      if (directionLines.isEmpty())
      {
        addValueLine(QStringLiteral("启用避障"), enabledText);
      }
      else if (directionLines.size() >= subItemBreakThreshold)
      {
        lines.push_back(QStringLiteral("启用避障：") + enabledText);
        for (const QString& text : directionLines)
        {
          lines.push_back(subIndent + text);
        }
      }
      else
      {
        lines.push_back(QStringLiteral("启用避障：") + enabledText +
                        QStringLiteral("（") + directionInline.join(QStringLiteral("、")) +
                        QStringLiteral("）"));
      }
    }
    else
    {
      // 缺少 enabled 时仍保留显式设置的方向距离，不补造开关值。
      for (const QString& text : directionLines)
      {
        lines.push_back(text);
      }
    }
    addUnknownFields(avoidance,
                     QSet<QString>{QStringLiteral("enabled"), QStringLiteral("left"),
                                   QStringLiteral("right"), QStringLiteral("front"),
                                   QStringLiteral("rear")});
  }

  // 感知配置
  const QJsonObject perception = record.value(QStringLiteral("perception")).toObject();
  if (!perception.isEmpty())
  {
    const QJsonValue name = perception.value(QStringLiteral("name"));
    if (name.isString())
    {
      addValueLine(QStringLiteral("感知配置"), name.toString());
    }
    addSubItems(QStringLiteral("禁用传感器"),
                propertyStringArrayItems(perception.value(QStringLiteral("disabledSensors"))));
    addUnknownFields(perception,
                     QSet<QString>{QStringLiteral("name"), QStringLiteral("disabledSensors")});
  }

  // 曲线配置
  const QJsonObject curve = record.value(QStringLiteral("curve")).toObject();
  if (!curve.isEmpty())
  {
    const QJsonValue sampleDistance = curve.value(QStringLiteral("sampleDistance"));
    if (sampleDistance.isDouble())
    {
      addValueLine(QStringLiteral("曲线采样间距"),
                   formatPropertyNumber(sampleDistance.toDouble()) + QStringLiteral(" m"));
    }
    const QJsonArray points = curve.value(QStringLiteral("points")).toArray();
    if (!points.isEmpty())
    {
      QStringList pointLines;
      for (int i = 0; i < points.size(); ++i)
      {
        const QJsonObject point = points.at(i).toObject();
        pointLines.push_back(
            QStringLiteral("控制点 %1：x=%2，y=%3，z=%4")
                .arg(i + 1)
                .arg(formatPropertyValue(point.value(QStringLiteral("x"))).trimmed())
                .arg(formatPropertyValue(point.value(QStringLiteral("y"))).trimmed())
                .arg(formatPropertyValue(point.value(QStringLiteral("z"))).trimmed()));
      }
      const QString countText = QStringLiteral("%1 个").arg(points.size());
      if (pointLines.size() >= subItemBreakThreshold)
      {
        lines.push_back(QStringLiteral("曲线控制点：") + countText);
        for (const QString& text : pointLines)
        {
          lines.push_back(subIndent + text);
        }
      }
      else
      {
        lines.push_back(QStringLiteral("曲线控制点：") + countText +
                        QStringLiteral("（") + pointLines.join(QStringLiteral("；")) +
                        QStringLiteral("）"));
      }
    }
    addUnknownFields(curve,
                     QSet<QString>{QStringLiteral("sampleDistance"), QStringLiteral("points")});
  }

  // 顶层未知扩展字段排在最后。
  addUnknownFields(record,
                   QSet<QString>{QStringLiteral("id"), QStringLiteral("from"), QStringLiteral("to"),
                                 QStringLiteral("name"), QStringLiteral("type"),
                                 QStringLiteral("maxSpeed"), QStringLiteral("direction"),
                                 QStringLiteral("rotationAllowed"), QStringLiteral("maxAcceleration"),
                                 QStringLiteral("maxDeceleration"), QStringLiteral("maxLoad"),
                                 QStringLiteral("allowedVehicles"), QStringLiteral("avoidance"),
                                 QStringLiteral("perception"), QStringLiteral("curve")});

  return lines.join(QLatin1Char('\n'));
}

/**
 * 路线属性视图的富文本：在每行（含自动换行后的行）之间额外空出 0.3 倍行高。
 *
 * 内容仍是 buildRoutePropertyText() 生成的纯文本，逐行做 HTML 转义后交给
 * QLabel 富文本渲染；white-space:pre-wrap 保证子项行首的两个全角空格不被
 * HTML 折叠，同时保留窄面板自动换行。行距只影响显示，不产生空行。
 */
QString buildRoutePropertyHtml(const QString& text)
{
  if (text.isEmpty())
  {
    return QString();
  }
  QStringList escapedLines;
  for (const QString& line : text.split(QLatin1Char('\n')))
  {
    escapedLines.push_back(line.toHtmlEscaped());
  }
  return QStringLiteral(
             "<div style=\"line-height:130%; white-space:pre-wrap;\">%1</div>")
      .arg(escapedLines.join(QStringLiteral("<br>")));
}

}  // namespace

RoutePropertyPanel::RoutePropertyPanel(forklift_nav::JsonEditorWidget* editor,
                                       QWidget* parent)
    : QWidget(parent), editor_(editor)
{
  setObjectName(QStringLiteral("routePropertyPanel"));
  setFocusPolicy(Qt::NoFocus);
  setMinimumWidth(280);
  setMaximumWidth(420);
  setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Expanding);
  setStyleSheet(QStringLiteral(
      "#routePropertyPanel { background:#2b2f33; border-left:1px solid #4b5054; }"
      "QWidget#routePropertyContent { background:#2b2f33; }"
      "QFrame#routeSection { background:#303438; border:1px solid #41474c;"
      "  border-radius:3px; }"
      "QLabel#routeSectionTitle { background:#3a4045; color:#e8edf2; font-size:12px;"
      "  font-weight:600; padding-left:8px; border-top-left-radius:3px;"
      "  border-top-right-radius:3px; }"
      "QWidget#routeSectionBody { background:transparent; }"
      "QLabel[role=\"fieldLabel\"] { color:#9fb0bf; font-size:12px; }"
      "QLineEdit, QComboBox { color:#f1f5f8; background:#353a3e;"
      "  border:1px solid #555b60; border-radius:3px; padding:3px 6px;"
      "  font-size:12px; min-height:22px; selection-background-color:#4a90d9; }"
      "QComboBox::drop-down { border:0; width:18px; }"
      "QComboBox QAbstractItemView { color:#f0f0f0; background:#2f2f2f;"
      "  border:1px solid #666666; outline:0;"
      "  selection-background-color:#505050; selection-color:#ffffff; }"
      "QLineEdit:disabled, QComboBox:disabled { color:#8a949c; background:#2c3033;"
      "  border-color:#3f4549; }"
      "QListWidget#routeList { background:#272b2f; color:#d6dde4;"
      "  border:1px solid #41474c; border-radius:3px; font-size:12px; }"
      "QListWidget#routeList::item { padding:5px 6px;"
      "  border-bottom:1px solid #34393d; }"
      "QListWidget#routeList::item:selected { background:#3d5a75; color:#ffffff; }"
      "QListWidget#routeList::item:hover:!selected { background:#30353a; }"
      "QPushButton { color:#f0f0f0; background:#404040;"
      "  border:1px solid #666666; border-radius:3px; padding:4px 10px;"
      "  min-height:24px; font-size:12px; }"
      "QPushButton:hover { background:#505050; }"
      "QPushButton:pressed { background:#303030; }"
      "QPushButton:disabled { color:#888888; background:#333333;"
      "  border-color:#4a4a4a; }"
      "QPushButton#routeModifyBtn { background:#4a90d9; border-color:#3a7bc8; }"
      "QPushButton#routeModifyBtn:hover { background:#5a9ee8; }"
      "QPushButton#routeDeleteBtn:hover { background:#7a3f3f; }"
      "QLabel#routeStateLabel { font-size:12px; }"
      "QLabel#routeListCountLabel { color:#9fb0bf; font-size:11px; }"
      "QLabel[role=\"routeValue\"] { color:#e3e9ee; font-size:12px; }"
      "QScrollBar:vertical { background:#2b2f33; width:10px; margin:0; }"
      "QScrollBar::handle:vertical { background:#4b5054; min-height:24px;"
      "  border-radius:5px; }"
      "QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical { height:0; }"
      "QScrollBar::add-page:vertical, QScrollBar::sub-page:vertical {"
      "  background:transparent; }"));
  baseStyleSheet_ = styleSheet();

  // 需求 13：路线页与站点页共用 display.theme_station_route_* 配色；追加在既有
  // 规则之后覆盖整个页面（页签在 JsonEditorPage 中统一生成）。
  applyThemeStyle();

  buildUi();

  if (editor_ != nullptr)
  {
    connect(editor_, &forklift_nav::JsonEditorWidget::selectionChanged, this,
            [this](const QStringList&) {
              // 站点选区变化后默认回到「选中站点关联」，与站点页自动切页一致。
              refreshScopeForSelection();
              refresh();
            });
    connect(editor_, &forklift_nav::JsonEditorWidget::documentChanged, this,
            &RoutePropertyPanel::refresh);
    connect(editor_, &forklift_nav::JsonEditorWidget::mapDirectoryChanged, this,
            [this](const QString&) {
              refreshScopeForSelection();
              refresh();
            });
  }

  refreshScopeForSelection();
  refresh();
}

void RoutePropertyPanel::refreshTheme()
{
  applyThemeStyle();
}

void RoutePropertyPanel::applyThemeStyle()
{
  if (baseStyleSheet_.isEmpty())
  {
    return;
  }
  const ant_ui::ui::RegionPalette p = ant_ui::ui::stationRoutePalette();
  QString themeStyle =
      QStringLiteral(
          "#routePropertyPanel { background:%1; border-left:1px solid %2; }"
          "QWidget#routePropertyContent { background:%1; }"
          "QFrame#routeSection { background:%3; border:1px solid %2; }"
          "QLabel#routeSectionTitle { background:%4; color:%5; }"
          "QLabel[role=\"fieldLabel\"] { color:%6; }"
          "QLineEdit, QComboBox { color:%5; background:%7; border:1px solid %2;"
          "  selection-background-color:%8; selection-color:%13; }"
          "QComboBox QAbstractItemView { color:%5; background:%4;"
          "  border:1px solid %2; selection-background-color:%8;"
          "  selection-color:%13; }"
          "QLineEdit:disabled, QComboBox:disabled { color:%9; background:%3;"
          "  border-color:%2; }"
          "QListWidget#routeList { background:%7; color:%5;"
          "  border:1px solid %2; }"
          "QListWidget#routeList::item { border-bottom:1px solid %2; }"
          "QListWidget#routeList::item:selected { background:%10; color:%5; }"
          "QListWidget#routeList::item:hover:!selected { background:%11; }"
          "QPushButton { color:%5; background:%4; border:1px solid %2; }"
          "QPushButton:hover { background:%11; }"
          "QPushButton:pressed { background:%15; }"
          "QPushButton:disabled { color:%9; background:%3; border-color:%2; }"
          "QPushButton#routeModifyBtn {"
          "  background:%8; border-color:%12; color:%13; }"
          "QPushButton#routeModifyBtn:hover {"
          "  background:%14; }"
          "QLabel#routeListCountLabel { color:%6; }"
          "QLabel[role=\"routeValue\"] { color:%5; }"
          "QScrollBar:vertical { background:%1; }"
          "QScrollBar::handle:vertical { background:%2; }");
  const QStringList themeValues{
      ant_ui::ui::cssColor(p.background), ant_ui::ui::cssColor(p.border),
      ant_ui::ui::cssColor(p.surface), ant_ui::ui::cssColor(p.raised),
      ant_ui::ui::cssColor(p.foreground), ant_ui::ui::cssColor(p.muted),
      ant_ui::ui::cssColor(p.inputBackground), ant_ui::ui::cssColor(p.accent),
      ant_ui::ui::cssColor(p.disabled), ant_ui::ui::cssColor(p.selected),
      ant_ui::ui::cssColor(p.hover), ant_ui::ui::cssColor(p.accentPressed),
      ant_ui::ui::cssColor(p.onAccent), ant_ui::ui::cssColor(p.accentHover),
      ant_ui::ui::cssColor(p.pressed)};
  for (const QString& value : themeValues)
  {
    themeStyle = themeStyle.arg(value);
  }
  setStyleSheet(baseStyleSheet_ + themeStyle);
}

void RoutePropertyPanel::buildUi()
{
  auto* root = new QVBoxLayout(this);
  root->setContentsMargins(0, 0, 0, 0);
  root->setSpacing(0);

  auto* scroll = new QScrollArea(this);
  scroll->setObjectName(QStringLiteral("routePropertyScroll"));
  scroll->setWidgetResizable(true);
  scroll->setFrameShape(QFrame::NoFrame);
  scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
  scroll->setFocusPolicy(Qt::NoFocus);
  scroll->setStyleSheet(QStringLiteral("QScrollArea { background:transparent; border:0; }"));
  scroll->viewport()->setAutoFillBackground(false);

  auto* content = new QWidget(scroll);
  content->setObjectName(QStringLiteral("routePropertyContent"));
  auto* contentLayout = new QVBoxLayout(content);
  contentLayout->setContentsMargins(8, 8, 8, 8);
  contentLayout->setSpacing(8);

  const auto makeSection = [content, contentLayout](const QString& text,
                                                     QFrame** outFrame = nullptr) {
    auto* frame = new QFrame(content);
    if (outFrame != nullptr) *outFrame = frame;
    frame->setObjectName(QStringLiteral("routeSection"));
    auto* frameLayout = new QVBoxLayout(frame);
    frameLayout->setContentsMargins(0, 0, 0, 0);
    frameLayout->setSpacing(0);

    auto* sectionTitle = new QLabel(text, frame);
    sectionTitle->setObjectName(QStringLiteral("routeSectionTitle"));
    sectionTitle->setWordWrap(true);
    sectionTitle->setMinimumHeight(24);
    sectionTitle->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Minimum);
    sectionTitle->setAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    sectionTitle->setFocusPolicy(Qt::NoFocus);
    frameLayout->addWidget(sectionTitle);

    auto* body = new QWidget(frame);
    body->setObjectName(QStringLiteral("routeSectionBody"));
    auto* bodyLayout = new QVBoxLayout(body);
    bodyLayout->setContentsMargins(8, 6, 8, 8);
    bodyLayout->setSpacing(6);
    frameLayout->addWidget(body);

    contentLayout->addWidget(frame);
    return bodyLayout;
  };

  // ---- 路线列表 ----
  QVBoxLayout* listLayout = makeSection(QStringLiteral("路线列表"));

  // 需求 16：隐藏范围/筛选/楼层筛选。三个控件继续创建并保留筛选逻辑（兼容旧逻辑
  // 与程序化状态），但不加入任何布局且隐藏；范围由站点选区自动决定（有选区=关联
  // 路线，无选区=全部路线），关键字始终为空，楼层筛选不启用。
  scopeCombo_ = new QComboBox(content);
  scopeCombo_->setObjectName(QStringLiteral("routeScopeCombo"));
  scopeCombo_->addItem(QStringLiteral("选中站点关联路线"), true);
  scopeCombo_->addItem(QStringLiteral("全部路线"), false);
  scopeCombo_->setVisible(false);

  floorCombo_ = new QComboBox(content);
  floorCombo_->setObjectName(QStringLiteral("routeFloorFilter"));
  floorCombo_->setVisible(false);

  searchEdit_ = new QLineEdit(content);
  searchEdit_->setObjectName(QStringLiteral("routeSearchEdit"));
  searchEdit_->setClearButtonEnabled(true);
  searchEdit_->setVisible(false);

  stateLabel_ = new QLabel(content);
  stateLabel_->setObjectName(QStringLiteral("routeStateLabel"));
  stateLabel_->setWordWrap(true);
  stateLabel_->setFocusPolicy(Qt::NoFocus);
  listLayout->addWidget(stateLabel_);

  auto* listHeader = new QHBoxLayout();
  listHeader->setContentsMargins(0, 0, 0, 0);
  listHeader->setSpacing(6);
  auto* listTitle = new QLabel(QStringLiteral("路线"), content);
  listTitle->setProperty("role", QStringLiteral("fieldLabel"));
  listTitle->setFocusPolicy(Qt::NoFocus);
  listHeader->addWidget(listTitle);
  listHeader->addStretch(1);
  listCountLabel_ = new QLabel(QStringLiteral("0 条"), content);
  listCountLabel_->setObjectName(QStringLiteral("routeListCountLabel"));
  listCountLabel_->setFocusPolicy(Qt::NoFocus);
  listHeader->addWidget(listCountLabel_);
  listLayout->addLayout(listHeader);

  list_ = new QListWidget(content);
  list_->setObjectName(QStringLiteral("routeList"));
  list_->setSelectionMode(QAbstractItemView::SingleSelection);
  list_->setWordWrap(true);
  list_->setUniformItemSizes(false);
  // 路线列表高度：默认由旧 180px 缩小一半为 90px，可在 display.route_list_height 调整。
  const int routeListHeight =
      view::ConfigStore::intValue(QStringLiteral("route_list_height"), 90, 40, 300);
  list_->setFixedHeight(routeListHeight);
  list_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
  listLayout->addWidget(list_);

  connect(scopeCombo_, QOverload<int>::of(&QComboBox::currentIndexChanged), this,
          [this](int) {
            // 用户切换范围后只需重算筛选/列表；选区本身没有变化。
            refresh();
          });
  connect(floorCombo_, QOverload<int>::of(&QComboBox::currentIndexChanged), this,
          [this](int) {
            const QVector<forklift_nav::JsonEditorWidget::RouteInfo> scoped = scopedRoutes();
            rebuildRouteList(scoped);
          });
  connect(searchEdit_, &QLineEdit::textChanged, this, [this](const QString&) {
    const QVector<forklift_nav::JsonEditorWidget::RouteInfo> scoped = scopedRoutes();
    rebuildRouteList(scoped);
  });
  connect(list_, &QListWidget::currentItemChanged, this,
          [this](QListWidgetItem* current, QListWidgetItem*) {
            currentRouteKey_ =
                current != nullptr ? current->data(Qt::UserRole).toString() : QString();
            updateDetails();
            updateButtons();
          });

  // ---- 路线信息（需求 16：整块隐藏，标签仍继续更新）----
  QFrame* infoFrame = nullptr;
  QVBoxLayout* infoLayout = makeSection(QStringLiteral("路线信息"), &infoFrame);
  auto* form = new QFormLayout();
  form->setContentsMargins(0, 0, 0, 0);
  form->setHorizontalSpacing(8);
  form->setVerticalSpacing(4);
  form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
  form->setLabelAlignment(Qt::AlignLeft | Qt::AlignTop);
  form->setFormAlignment(Qt::AlignLeft | Qt::AlignTop);

  const auto addValueRow = [content, form](const QString& label, QLabel** value,
                                           const QString& objectName) {
    auto* keyLabel = new QLabel(label, content);
    keyLabel->setProperty("role", QStringLiteral("fieldLabel"));
    keyLabel->setFocusPolicy(Qt::NoFocus);
    auto* valueLabel = new QLabel(QStringLiteral("—"), content);
    valueLabel->setObjectName(objectName);
    valueLabel->setProperty("role", QStringLiteral("routeValue"));
    valueLabel->setWordWrap(true);
    valueLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    valueLabel->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    form->addRow(keyLabel, valueLabel);
    *value = valueLabel;
  };

  addValueRow(QStringLiteral("路线 ID"), &idValue_, QStringLiteral("routeIdValue"));
  addValueRow(QStringLiteral("起点"), &fromValue_, QStringLiteral("routeFromValue"));
  addValueRow(QStringLiteral("终点"), &toValue_, QStringLiteral("routeToValue"));
  addValueRow(QStringLiteral("名称"), &nameValue_, QStringLiteral("routeNameValue"));
  addValueRow(QStringLiteral("限速"), &speedValue_, QStringLiteral("routeSpeedValue"));
  addValueRow(QStringLiteral("楼层"), &floorValue_, QStringLiteral("routeFloorValue"));
  addValueRow(QStringLiteral("长度"), &lengthValue_, QStringLiteral("routeLengthValue"));
  infoLayout->addLayout(form);
  if (infoFrame != nullptr)
  {
    infoFrame->hide();
  }

  // 路线属性只做单一显示视图：文本列出选中路线已设置的字段；未设置的字段不显示。
  // 需要修改时走下方「修改路线属性」对话框，页内不再提供编辑/保存控件。
  QVBoxLayout* detailLayout = makeSection(QStringLiteral("路线属性"));
  propertyTextLabel_ = new QLabel(content);
  propertyTextLabel_->setObjectName(QStringLiteral("routePropertyText"));
  propertyTextLabel_->setProperty("role", QStringLiteral("routeValue"));
  // 富文本仅用于设置 line-height（每行间空出 0.3 倍行）；内容由 buildRoutePropertyHtml() 从纯文本转义生成。
  propertyTextLabel_->setTextFormat(Qt::RichText);
  propertyTextLabel_->setWordWrap(true);
  propertyTextLabel_->setTextInteractionFlags(Qt::TextSelectableByMouse);
  propertyTextLabel_->setAlignment(Qt::AlignLeft | Qt::AlignTop);
  propertyTextLabel_->setFocusPolicy(Qt::NoFocus);
  propertyTextLabel_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
  detailLayout->addWidget(propertyTextLabel_);

  // ---- 路线操作 ----
  QVBoxLayout* operationsLayout = makeSection(QStringLiteral("路线操作"));
  auto* operationGrid = new QGridLayout();
  operationGrid->setContentsMargins(0, 0, 0, 0);
  operationGrid->setHorizontalSpacing(6);
  operationGrid->setVerticalSpacing(6);
  const auto makeOperationButton = [content](const QString& text, const QString& objectName) {
    auto* button = new QPushButton(text, content);
    button->setObjectName(objectName);
    button->setFocusPolicy(Qt::NoFocus);
    button->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    return button;
  };

  modifyBtn_ = makeOperationButton(QStringLiteral("修改路线属性"),
                                   QStringLiteral("routeModifyBtn"));
  modifyBtn_->setToolTip(QStringLiteral("打开路由属性对话框，修改类型/速度/避障/曲线等字段"));
  curveBtn_ = makeOperationButton(QStringLiteral("编辑曲线路径"),
                                  QStringLiteral("routeCurveBtn"));
  curveBtn_->setToolTip(QStringLiteral("在画布上打开曲线编辑面板并定位到当前路线"));
  deleteBtn_ = makeOperationButton(QStringLiteral("删除路线"),
                                   QStringLiteral("routeDeleteBtn"));
  deleteBtn_->setToolTip(QStringLiteral("删除当前选中的路线（操作前会确认）"));

  operationGrid->addWidget(modifyBtn_, 0, 0, 1, 2);
  operationGrid->addWidget(curveBtn_, 1, 0);
  operationGrid->addWidget(deleteBtn_, 1, 1);
  operationsLayout->addLayout(operationGrid);

  connect(modifyBtn_, &QPushButton::clicked, this, [this]() {
    if (editor_ != nullptr && !currentRouteKey_.isEmpty())
    {
      editor_->showRouteProperties(currentRouteKey_);
    }
  });
  connect(curveBtn_, &QPushButton::clicked, this, [this]() {
    if (editor_ != nullptr && !currentRouteKey_.isEmpty())
    {
      editor_->editRouteCurve(currentRouteKey_);
    }
  });
  connect(deleteBtn_, &QPushButton::clicked, this, [this]() {
    if (editor_ == nullptr || currentRouteKey_.isEmpty())
    {
      return;
    }
    const forklift_nav::JsonEditorWidget::RouteInfo* info = currentRouteInfo();
    const QString label = info != nullptr
        ? QStringLiteral("%1 → %2（ID %3）").arg(info->from, info->to, info->idText)
        : QStringLiteral("当前路线");
    if (QMessageBox::question(this, QStringLiteral("删除路线"),
                              QStringLiteral("确认删除路线 %1？").arg(label),
                              QMessageBox::Yes | QMessageBox::Cancel,
                              QMessageBox::Cancel) != QMessageBox::Yes)
    {
      return;
    }
    QString error;
    if (!editor_->deleteRoute(currentRouteKey_, &error))
    {
      QMessageBox::warning(this, QStringLiteral("删除路线"),
                           error.isEmpty() ? QStringLiteral("无法删除路线。") : error);
      return;
    }
    refresh();
  });

  contentLayout->addStretch(1);
  scroll->setWidget(content);
  root->addWidget(scroll, 1);
}

QSize RoutePropertyPanel::sizeHint() const
{
  return QSize(300, 620);
}

void RoutePropertyPanel::refreshScopeForSelection()
{
  if (scopeCombo_ == nullptr)
  {
    return;
  }
  const bool hasSelection = editor_ != nullptr && !editor_->selectedNodeIds().isEmpty();
  const QSignalBlocker blocker(scopeCombo_);
  scopeCombo_->setEnabled(hasSelection);
  scopeCombo_->setCurrentIndex(hasSelection ? 0 : 1);
}

QVector<forklift_nav::JsonEditorWidget::RouteInfo> RoutePropertyPanel::scopedRoutes() const
{
  if (editor_ == nullptr || !editor_->isDocumentWritable())
  {
    return {};
  }
  QVector<forklift_nav::JsonEditorWidget::RouteInfo> routes = editor_->routeInfos();
  const QStringList selected = editor_->selectedNodeIds();
  const bool associatedOnly = scopeCombo_ != nullptr &&
                              scopeCombo_->currentData().toBool() && !selected.isEmpty();
  if (!associatedOnly)
  {
    return routes;
  }

  QSet<QString> selectedSet;
  for (const QString& id : selected)
  {
    selectedSet.insert(id);
  }
  QVector<forklift_nav::JsonEditorWidget::RouteInfo> associated;
  associated.reserve(routes.size());
  for (const auto& route : routes)
  {
    if (selectedSet.contains(route.from) || selectedSet.contains(route.to))
    {
      associated.push_back(route);
    }
  }
  return associated;
}

void RoutePropertyPanel::refresh()
{
  if (editor_ == nullptr || !editor_->isDocumentWritable())
  {
    currentRouteKey_.clear();
    visibleRoutes_.clear();
    if (list_ != nullptr)
    {
      const QSignalBlocker blocker(list_);
      list_->clear();
    }
    if (listCountLabel_ != nullptr)
    {
      listCountLabel_->setText(QStringLiteral("0 条"));
    }
    if (scopeCombo_ != nullptr)
    {
      scopeCombo_->setEnabled(false);
      const QSignalBlocker blocker(scopeCombo_);
      scopeCombo_->setCurrentIndex(1);
    }
    if (floorCombo_ != nullptr)
    {
      const QSignalBlocker blocker(floorCombo_);
      floorCombo_->clear();
      floorCombo_->addItem(QStringLiteral("全部楼层"), QVariant());
      floorCombo_->setEnabled(false);
    }
    if (searchEdit_ != nullptr)
    {
      searchEdit_->setEnabled(false);
    }
    if (stateLabel_ != nullptr)
    {
      stateLabel_->setText(QStringLiteral("未打开地图"));
      stateLabel_->setStyleSheet(QStringLiteral("color:#9aa6b2;"));
    }
    clearDetails();
    updateButtons();
    return;
  }

  if (searchEdit_ != nullptr)
  {
    searchEdit_->setEnabled(true);
  }
  const QVector<forklift_nav::JsonEditorWidget::RouteInfo> scoped = scopedRoutes();
  rebuildFloorFilter(scoped);
  rebuildRouteList(scoped);

  const QStringList selected = editor_->selectedNodeIds();
  const bool allScope = scopeCombo_ != nullptr && !scopeCombo_->currentData().toBool();
  if (stateLabel_ != nullptr)
  {
    if (selected.isEmpty())
    {
      // 需求 16：未选中站点时不再显示「未选中站点：全部路线 x 条」。
      stateLabel_->clear();
      stateLabel_->hide();
    }
    else if (scoped.isEmpty())
    {
      stateLabel_->setText(
          QStringLiteral("已选中 %1 个站点：没有关联路线").arg(selected.size()));
      stateLabel_->setStyleSheet(QStringLiteral("color:#e0b060;"));
      stateLabel_->show();
    }
    else if (allScope)
    {
      stateLabel_->setText(
          QStringLiteral("已选中 %1 个站点：当前显示全部路线 %2 条")
              .arg(selected.size())
              .arg(scoped.size()));
      stateLabel_->setStyleSheet(QStringLiteral("color:#9aa6b2;"));
      stateLabel_->show();
    }
    else
    {
      stateLabel_->setText(
          QStringLiteral("已选中 %1 个站点的关联路线 %2 条")
              .arg(selected.size())
              .arg(scoped.size()));
      stateLabel_->setStyleSheet(QStringLiteral("color:#9aa6b2;"));
      stateLabel_->show();
    }
  }
}

void RoutePropertyPanel::rebuildFloorFilter(
    const QVector<forklift_nav::JsonEditorWidget::RouteInfo>& routes)
{
  if (floorCombo_ == nullptr)
  {
    return;
  }
  const QVariant previous = floorCombo_->currentData();
  const QSignalBlocker blocker(floorCombo_);
  floorCombo_->clear();
  floorCombo_->addItem(QStringLiteral("全部楼层"), QVariant());

  QSet<int> floors;
  for (const auto& route : routes)
  {
    if (!route.endpointsValid)
    {
      continue;
    }
    floors.insert(route.fromFloor);
    floors.insert(route.toFloor);
  }
  QList<int> sorted = floors.values();
  std::sort(sorted.begin(), sorted.end());
  for (int floor : sorted)
  {
    floorCombo_->addItem(QStringLiteral("楼层 %1").arg(floor), floor);
  }

  if (previous.isValid())
  {
    const int index = floorCombo_->findData(previous);
    floorCombo_->setCurrentIndex(index >= 0 ? index : 0);
  }
  else
  {
    floorCombo_->setCurrentIndex(0);
  }
  floorCombo_->setEnabled(!sorted.isEmpty());
}

void RoutePropertyPanel::rebuildRouteList(
    const QVector<forklift_nav::JsonEditorWidget::RouteInfo>& routes)
{
  if (list_ == nullptr)
  {
    return;
  }
  const QString previousKey = currentRouteKey_;
  const QString keyword = searchEdit_ != nullptr ? searchEdit_->text().trimmed() : QString();
  const bool floorFiltered = floorCombo_ != nullptr && floorCombo_->currentData().isValid();
  const int floor = floorFiltered ? floorCombo_->currentData().toInt() : 0;

  visibleRoutes_.clear();
  visibleRoutes_.reserve(routes.size());
  for (const auto& route : routes)
  {
    if (floorFiltered)
    {
      if (!route.endpointsValid ||
          (route.fromFloor != floor && route.toFloor != floor))
      {
        continue;
      }
    }
    if (!keyword.isEmpty())
    {
      const QString haystack = QStringLiteral("%1 %2 %3 %4 %5 %6")
                                   .arg(route.idText, route.from, route.to, route.name,
                                        route.types.join(QStringLiteral(" ")),
                                        route.direction);
      if (!haystack.contains(keyword, Qt::CaseInsensitive))
      {
        continue;
      }
    }
    visibleRoutes_.push_back(route);
  }

  {
    const QSignalBlocker blocker(list_);
    list_->clear();
    for (const auto& route : visibleRoutes_)
    {
      // 需求 16：每行只保留「起点 → 终点 · 方向」；ID/类型/曲线/楼层/限速不再显示。
      const QString text = QStringLiteral("%1 → %2 · %3")
                               .arg(route.from)
                               .arg(route.to)
                               .arg(displayDirection(route.direction));
      auto* item = new QListWidgetItem(text, list_);
      item->setData(Qt::UserRole, route.key);
      item->setToolTip(text);
    }

    int row = -1;
    if (!previousKey.isEmpty())
    {
      for (int index = 0; index < list_->count(); ++index)
      {
        if (list_->item(index)->data(Qt::UserRole).toString() == previousKey)
        {
          row = index;
          break;
        }
      }
    }
    if (row < 0 && list_->count() > 0)
    {
      row = 0;
    }
    if (row >= 0)
    {
      list_->setCurrentRow(row);
      currentRouteKey_ = list_->item(row)->data(Qt::UserRole).toString();
    }
    else
    {
      currentRouteKey_.clear();
    }
  }

  if (listCountLabel_ != nullptr)
  {
    listCountLabel_->setText(QStringLiteral("%1 条").arg(visibleRoutes_.size()));
  }
  updateDetails();
  updateButtons();
}

const forklift_nav::JsonEditorWidget::RouteInfo* RoutePropertyPanel::currentRouteInfo() const
{
  if (currentRouteKey_.isEmpty())
  {
    return nullptr;
  }
  for (const auto& route : visibleRoutes_)
  {
    if (route.key == currentRouteKey_)
    {
      return &route;
    }
  }
  return nullptr;
}

void RoutePropertyPanel::updateDetails()
{
  if (editor_ == nullptr)
  {
    clearDetails();
    return;
  }
  const forklift_nav::JsonEditorWidget::RouteInfo* info = currentRouteInfo();
  if (info == nullptr)
  {
    clearDetails();
    return;
  }
  const QJsonObject record = editor_->routeRecord(currentRouteKey_);
  if (record.isEmpty())
  {
    clearDetails();
    return;
  }

  setDetailValue(idValue_, info->idText);
  setDetailValue(fromValue_, info->from.isEmpty() ? QStringLiteral("—") : info->from);
  setDetailValue(toValue_, info->to.isEmpty() ? QStringLiteral("—") : info->to);
  const QString name = record.value(QStringLiteral("name")).toString();
  setDetailValue(nameValue_, name.isEmpty() ? QStringLiteral("—") : name);
  setDetailValue(speedValue_, QStringLiteral("%1 km/h").arg(info->maxSpeed, 0, 'f', 2));
  setDetailValue(floorValue_, routeFloorText(*info));
  setDetailValue(lengthValue_, QStringLiteral("%1 m").arg(info->length, 0, 'f', 3));
  if (propertyTextLabel_ != nullptr)
  {
    propertyTextLabel_->setText(buildRoutePropertyHtml(buildRoutePropertyText(record)));
  }
}

void RoutePropertyPanel::updateButtons()
{
  const bool writable = editor_ != nullptr && editor_->isDocumentWritable();
  const forklift_nav::JsonEditorWidget::RouteInfo* info = currentRouteInfo();
  const bool hasRoute = writable && info != nullptr;
  if (modifyBtn_ != nullptr)
  {
    modifyBtn_->setEnabled(hasRoute);
  }
  if (deleteBtn_ != nullptr)
  {
    deleteBtn_->setEnabled(hasRoute);
  }
  if (curveBtn_ != nullptr)
  {
    const bool editableCurve = hasRoute && info->endpointsValid &&
                               info->fromFloor == info->toFloor;
    curveBtn_->setEnabled(editableCurve);
    curveBtn_->setToolTip(
        editableCurve
            ? QStringLiteral("在画布上打开曲线编辑面板并定位到当前路线")
            : QStringLiteral("路线端点缺失或不在同一楼层，无法编辑曲线"));
  }
}

void RoutePropertyPanel::clearDetails()
{
  const QList<QLabel*> labels{idValue_, fromValue_, toValue_, nameValue_,
                              speedValue_, floorValue_, lengthValue_};
  for (QLabel* label : labels)
  {
    if (label != nullptr)
    {
      label->setText(QStringLiteral("—"));
    }
  }
  if (propertyTextLabel_ != nullptr)
  {
    propertyTextLabel_->setText(QStringLiteral("未选择路线"));
  }
}

void RoutePropertyPanel::setDetailValue(QLabel* label, const QString& text)
{
  if (label != nullptr)
  {
    label->setText(text.isEmpty() ? QStringLiteral("—") : text);
  }
}

} // namespace tool
} // namespace ant_ui
