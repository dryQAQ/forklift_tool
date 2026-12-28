#include "ant_ui/tool/map_property_panel.h"

#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLayout>
#include <QPushButton>
#include <QScrollArea>
#include <QSizePolicy>
#include <QStyle>
#include <QVariant>
#include <QVBoxLayout>

#include <cmath>

#include "ant_ui/tool/map_properties.h"

namespace ant_ui
{
namespace tool
{
namespace
{

const QString kDash = QStringLiteral("—");

QString formatMeters(double value)
{
  const double normalized = std::abs(value) < 5e-4 ? 0.0 : value;
  return QString::number(normalized, 'f', 3) + QStringLiteral(" m");
}

QString formatArea(double value)
{
  const double normalized = std::abs(value) < 5e-4 ? 0.0 : value;
  return QString::number(normalized, 'f', 3) + QStringLiteral(" m²");
}

}  // namespace

MapPropertyPanel::MapPropertyPanel(QWidget* parent) : QWidget(parent)
{
  setObjectName(QStringLiteral("mapPropertyPanel"));
  setFocusPolicy(Qt::NoFocus);
  setMinimumWidth(280);
  setMaximumWidth(420);
  setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Expanding);
  setStyleSheet(QStringLiteral(
      "#mapPropertyPanel { background:#2b2f33; border-left:1px solid #4b5054; }"
      "QLabel#mapPropertyTitle { background:#3a4045; color:#ffffff; font-size:13px;"
      "  font-weight:600; padding-left:12px; border-bottom:1px solid #4b5054; }"
      "QWidget#mapPropertyContent { background:#2b2f33; }"
      "QWidget#mapPropertyBottomHost { background:#2b2f33;"
      "  border-top:1px solid #4b5054; }"
      "QWidget#mapPropertyActionBar { background:#2b2f33;"
      "  border-bottom:1px solid #4b5054; }"
      "QWidget#mapPropertyActionBar QPushButton { color:#f0f0f0; background:#404040;"
      "  border:1px solid #666666; border-radius:3px; padding:4px 10px;"
      "  min-height:24px; font-size:12px; }"
      "QWidget#mapPropertyActionBar QPushButton:hover { background:#505050; }"
      "QWidget#mapPropertyActionBar QPushButton:pressed { background:#303030; }"
      "QWidget#mapPropertyActionBar QPushButton:disabled { color:#888888;"
      "  background:#333333; border-color:#4a4a4a; }"
      "QFrame#mapPropertySection { background:#303438; border:1px solid #41474c;"
      "  border-radius:3px; }"
      "QLabel#mapPropertySectionTitle { background:#3a4045; color:#e8edf2; font-size:12px;"
      "  font-weight:600; padding-left:8px; border-top-left-radius:3px;"
      "  border-top-right-radius:3px; }"
      "QWidget#mapPropertySectionBody { background:transparent; }"
      "QLabel[role=\"key\"] { color:#9fb0bf; font-size:12px; }"
      "QLabel[role=\"value\"] { color:#f1f5f8; font-size:12px; }"
      "QLabel[role=\"warn\"] { color:#ffb454; font-size:12px; }"
      "QLabel[role=\"hint\"] { color:#8fa0ae; font-size:11px; }"
      "QLabel#mapNameValue { color:#f1f5f8; background:#353a3e;"
      "  border:1px solid #555b60; border-radius:3px; padding:4px 8px; font-size:12px; }"
      "QScrollBar:vertical { background:#2b2f33; width:10px; margin:0; }"
      "QScrollBar::handle:vertical { background:#4b5054; min-height:24px;"
      "  border-radius:5px; }"
      "QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical { height:0; }"
      "QScrollBar::add-page:vertical, QScrollBar::sub-page:vertical {"
      "  background:transparent; }"));

  auto* root = new QVBoxLayout(this);
  root->setContentsMargins(0, 0, 0, 0);
  root->setSpacing(0);

  auto* title = new QLabel(tr("属性"), this);
  title->setObjectName(QStringLiteral("mapPropertyTitle"));
  title->setFixedHeight(32);
  title->setAlignment(Qt::AlignLeft | Qt::AlignVCenter);
  title->setFocusPolicy(Qt::NoFocus);
  title_ = title;
  root->addWidget(title);

  auto* scroll = new QScrollArea(this);
  scroll->setObjectName(QStringLiteral("mapPropertyScroll"));
  scroll->setWidgetResizable(true);
  scroll->setFrameShape(QFrame::NoFrame);
  scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
  scroll->setFocusPolicy(Qt::NoFocus);
  scroll->setStyleSheet(QStringLiteral("QScrollArea { background:transparent; border:0; }"));
  scroll->viewport()->setAutoFillBackground(false);

  auto* content = new QWidget(scroll);
  content->setObjectName(QStringLiteral("mapPropertyContent"));
  auto* contentLayout = new QVBoxLayout(content);
  contentLayout->setContentsMargins(8, 8, 8, 8);
  contentLayout->setSpacing(8);

  // 通用的「分区标题 + 内容」构造器：返回值是分区正文的竖向布局。
  // outFrame 非空时回传分区外框，供调用方整体隐藏（控件与刷新逻辑均可保留）。
  const auto makeSection = [content, contentLayout](const QString& text,
                                                    QFrame** outFrame = nullptr) {
    auto* frame = new QFrame(content);
    frame->setObjectName(QStringLiteral("mapPropertySection"));
    if (outFrame != nullptr)
    {
      *outFrame = frame;
    }
    auto* frameLayout = new QVBoxLayout(frame);
    frameLayout->setContentsMargins(0, 0, 0, 0);
    frameLayout->setSpacing(0);

    auto* sectionTitle = new QLabel(text, frame);
    sectionTitle->setObjectName(QStringLiteral("mapPropertySectionTitle"));
    // 字体配置可以放大字号：标题允许换行，避免长标题被固定高度裁掉。
    sectionTitle->setWordWrap(true);
    sectionTitle->setMinimumHeight(24);
    sectionTitle->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Minimum);
    sectionTitle->setAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    sectionTitle->setFocusPolicy(Qt::NoFocus);
    frameLayout->addWidget(sectionTitle);

    auto* body = new QWidget(frame);
    body->setObjectName(QStringLiteral("mapPropertySectionBody"));
    auto* bodyLayout = new QVBoxLayout(body);
    bodyLayout->setContentsMargins(8, 6, 8, 8);
    bodyLayout->setSpacing(3);
    frameLayout->addWidget(body);

    contentLayout->addWidget(frame);
    return bodyLayout;
  };

  // ---- 地图名称 ----
  auto* nameLayout = makeSection(tr("地图名称"));
  auto* mapNameValue = new QLabel(tr("未打开地图"), content);
  mapNameValue->setObjectName(QStringLiteral("mapNameValue"));
  mapNameValue->setWordWrap(true);
  mapNameValue->setFocusPolicy(Qt::NoFocus);
  mapNameValue->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Minimum);
  nameLayout->addWidget(mapNameValue);
  values_.insert(QStringLiteral("mapName"), mapNameValue);

  // ---- 地图基本信息 ----
  {
    auto* bodyLayout = makeSection(tr("地图基本信息"));
    auto* grid = new QGridLayout();
    grid->setContentsMargins(0, 0, 0, 0);
    grid->setHorizontalSpacing(8);
    grid->setVerticalSpacing(4);
    grid->setColumnMinimumWidth(0, 76);
    grid->setColumnStretch(1, 1);
    addValueRow(content, grid, 0, QStringLiteral("unit"), tr("坐标单位"));
    addValueRow(content, grid, 1, QStringLiteral("floors"), tr("楼层数"));
    bodyLayout->addLayout(grid);
  }

  // ---- 地图范围 ----
  {
    auto* bodyLayout = makeSection(tr("地图范围（全部楼层包围盒）"));
    auto* grid = new QGridLayout();
    grid->setContentsMargins(0, 0, 0, 0);
    grid->setHorizontalSpacing(8);
    grid->setVerticalSpacing(4);
    grid->setColumnMinimumWidth(0, 76);
    grid->setColumnStretch(1, 1);
    addValueRow(content, grid, 0, QStringLiteral("width"), tr("宽"));
    addValueRow(content, grid, 1, QStringLiteral("height"), tr("高"));
    addValueRow(content, grid, 2, QStringLiteral("min"), tr("最小坐标"));
    addValueRow(content, grid, 3, QStringLiteral("max"), tr("最大坐标"));
    addValueRow(content, grid, 4, QStringLiteral("area"), tr("面积"));
    bodyLayout->addLayout(grid);
  }

  // ---- 图元数量 ----
  {
    auto* bodyLayout = makeSection(tr("图元数量（全部楼层）"));
    auto* grid = new QGridLayout();
    grid->setContentsMargins(0, 0, 0, 0);
    grid->setHorizontalSpacing(8);
    grid->setVerticalSpacing(4);
    grid->setColumnMinimumWidth(0, 76);
    grid->setColumnStretch(1, 1);
    addValueRow(content, grid, 0, QStringLiteral("nodes"), tr("站点"));
    addValueRow(content, grid, 1, QStringLiteral("edges"), tr("路径"));
    addValueRow(content, grid, 2, QStringLiteral("stock"), tr("库位"));
    addValueRow(content, grid, 3, QStringLiteral("bindings"), tr("绑定"));
    bodyLayout->addLayout(grid);
  }

  // ---- 光标坐标 ----
  {
    auto* bodyLayout = makeSection(tr("光标坐标"));
    auto* grid = new QGridLayout();
    grid->setContentsMargins(0, 0, 0, 0);
    grid->setHorizontalSpacing(8);
    grid->setVerticalSpacing(4);
    grid->setColumnMinimumWidth(0, 76);
    grid->setColumnStretch(1, 1);
    addValueRow(content, grid, 0, QStringLiteral("cursorX"), QStringLiteral("X"));
    addValueRow(content, grid, 1, QStringLiteral("cursorY"), QStringLiteral("Y"));
    bodyLayout->addLayout(grid);
  }

  // ---- 点云坐标系 ----
  {
    QFrame* section = nullptr;
    auto* bodyLayout = makeSection(tr("点云坐标系"), &section);
    auto* grid = new QGridLayout();
    grid->setContentsMargins(0, 0, 0, 0);
    grid->setHorizontalSpacing(8);
    grid->setVerticalSpacing(4);
    grid->setColumnMinimumWidth(0, 76);
    grid->setColumnStretch(1, 1);
    addValueRow(content, grid, 0, QStringLiteral("cloudImported"), tr("导入点云"));
    addValueRow(content, grid, 1, QStringLiteral("cloudExternal"), tr("外部点云"));
    addValueRow(content, grid, 2, QStringLiteral("cloudFloor"), tr("本层地图"));
    addValueRow(content, grid, 3, QStringLiteral("cloudTransform"), tr("显示变换"));
    addValueRow(content, grid, 4, QStringLiteral("cloudVerdict"), tr("判定"));
    // 范围/判定都是长文本（两个坐标区间 + 距离），属性栏窄，必须换行显示。
    for (const QString& key : {QStringLiteral("cloudImported"), QStringLiteral("cloudExternal"),
                               QStringLiteral("cloudFloor"), QStringLiteral("cloudTransform"),
                               QStringLiteral("cloudVerdict")})
    {
      if (QLabel* value = values_.value(key, nullptr))
      {
        value->setWordWrap(true);
        value->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Minimum);
      }
    }
    bodyLayout->addLayout(grid);

    auto* hint = new QLabel(
        tr("点云偏移来自 map_transforms.yaml（仅作用于显示；不写入 PCD，也不改地图 JSON）；"
           "每个楼层各自独立坐标系。"),
        content);
    hint->setObjectName(QStringLiteral("pointCloudFrameHint"));
    hint->setWordWrap(true);
    hint->setFocusPolicy(Qt::NoFocus);
    hint->setProperty("role", QStringLiteral("hint"));
    bodyLayout->addWidget(hint);

    // 按需求隐藏属性页中的「点云坐标系」分区；分区的读数、日志与判定逻辑均保留，
    // 需要恢复时删掉这一行即可（隐藏后不影响 setPointCloudFrame 继续更新）。
    section->hide();
  }

  contentLayout->addStretch(1);
  scroll->setWidget(content);
  root->addWidget(scroll, 1);

  // 滚动区下方的常驻插槽：默认隐藏，部署工具页用它嵌操作日志。
  bottomHost_ = new QWidget(this);
  bottomHost_->setObjectName(QStringLiteral("mapPropertyBottomHost"));
  // 普通 QWidget 默认不绘制样式表背景/边框；顶部分隔线需要这个属性。
  bottomHost_->setAttribute(Qt::WA_StyledBackground, true);
  bottomLayout_ = new QVBoxLayout(bottomHost_);
  bottomLayout_->setContentsMargins(0, 0, 0, 0);
  bottomLayout_->setSpacing(0);
  bottomHost_->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Maximum);
  bottomHost_->hide();
  root->addWidget(bottomHost_, 0);

  MapProperties empty;
  setProperties(empty);
  setCursorPosition(QPointF(), false);

  PointCloudFrameDisplay emptyFrame;
  emptyFrame.imported = kDash;
  emptyFrame.external = kDash;
  emptyFrame.floor = kDash;
  emptyFrame.transform = kDash;
  emptyFrame.verdict = tr("未打开地图");
  setPointCloudFrame(emptyFrame);
}

void MapPropertyPanel::setTitleVisible(bool visible)
{
  if (title_ != nullptr)
  {
    title_->setVisible(visible);
  }
}

void MapPropertyPanel::setBottomWidget(QWidget* widget)
{
  if (widget == nullptr || bottomHost_ == nullptr || bottomLayout_ == nullptr)
  {
    return;
  }
  if (widget->parentWidget() == bottomHost_ && bottomLayout_->indexOf(widget) >= 0)
  {
    bottomHost_->show();
    widget->show();
    return;
  }

  // 先脱离原布局（工具的画布浮层），再由 addWidget 完成 Qt 父子转移。
  if (QWidget* oldParent = widget->parentWidget())
  {
    if (QLayout* oldLayout = oldParent->layout())
    {
      oldLayout->removeWidget(widget);
    }
  }
  bottomLayout_->addWidget(widget);
  bottomHost_->show();
  widget->show();
}

QPushButton* MapPropertyPanel::addBottomButton(const QString& text, const QString& objectName)
{
  if (bottomHost_ == nullptr || bottomLayout_ == nullptr)
  {
    return nullptr;
  }

  // 动作按钮条始终位于常驻区最上方：即使操作日志先嵌入，也把按钮条插到索引 0，
  // 保证「统计区 → 车体实时信息按钮 → 操作日志」的顺序。
  if (bottomActionBar_ == nullptr)
  {
    bottomActionBar_ = new QWidget(bottomHost_);
    bottomActionBar_->setObjectName(QStringLiteral("mapPropertyActionBar"));
    bottomActionBar_->setAttribute(Qt::WA_StyledBackground, true);
    bottomActionBar_->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
    bottomActionLayout_ = new QHBoxLayout(bottomActionBar_);
    bottomActionLayout_->setContentsMargins(8, 6, 8, 6);
    bottomActionLayout_->setSpacing(6);
    bottomLayout_->insertWidget(0, bottomActionBar_);
  }

  auto* button = new QPushButton(text, bottomActionBar_);
  button->setObjectName(objectName);
  button->setFocusPolicy(Qt::NoFocus);
  button->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
  button->setMinimumHeight(28);
  bottomActionLayout_->addWidget(button);
  bottomActionBar_->show();
  bottomHost_->show();
  return button;
}

QLabel* MapPropertyPanel::addValueRow(QWidget* parent, QGridLayout* grid, int row,
                                      const QString& key, const QString& label)
{
  auto* keyLabel = new QLabel(label, parent);
  keyLabel->setProperty("role", QStringLiteral("key"));
  keyLabel->setFocusPolicy(Qt::NoFocus);

  auto* valueLabel = new QLabel(kDash, parent);
  valueLabel->setObjectName(QStringLiteral("value_") + key);
  valueLabel->setProperty("role", QStringLiteral("value"));
  valueLabel->setFocusPolicy(Qt::NoFocus);
  valueLabel->setWordWrap(false);
  valueLabel->setTextInteractionFlags(Qt::NoTextInteraction);

  grid->addWidget(keyLabel, row, 0);
  grid->addWidget(valueLabel, row, 1);
  values_.insert(key, valueLabel);
  return valueLabel;
}

void MapPropertyPanel::setValue(const QString& key, const QString& text)
{
  if (QLabel* label = values_.value(key, nullptr))
  {
    label->setText(text);
  }
}

void MapPropertyPanel::setProperties(const MapProperties& properties)
{
  const bool hasDocument = properties.hasDocument;
  const bool hasBounds = hasDocument && properties.hasBounds;

  const QString name = hasDocument ? properties.name : tr("未打开地图");
  setValue(QStringLiteral("mapName"), name);
  if (QLabel* mapNameLabel = values_.value(QStringLiteral("mapName"), nullptr))
  {
    mapNameLabel->setToolTip(name);
  }

  setValue(QStringLiteral("unit"),
           hasDocument && !properties.unit.isEmpty() ? properties.unit : kDash);
  setValue(QStringLiteral("floors"),
           hasDocument ? QString::number(properties.floorCount) : kDash);

  setValue(QStringLiteral("width"), hasBounds ? formatMeters(properties.width()) : kDash);
  setValue(QStringLiteral("height"), hasBounds ? formatMeters(properties.height()) : kDash);
  setValue(QStringLiteral("min"),
           hasBounds ? QStringLiteral("x %1  y %2")
                           .arg(formatMeters(properties.minX), formatMeters(properties.minY))
                     : kDash);
  setValue(QStringLiteral("max"),
           hasBounds ? QStringLiteral("x %1  y %2")
                           .arg(formatMeters(properties.maxX), formatMeters(properties.maxY))
                     : kDash);
  setValue(QStringLiteral("area"), hasBounds ? formatArea(properties.area()) : kDash);

  const auto countText = [hasDocument](int value) {
    return hasDocument ? QString::number(value) : kDash;
  };
  setValue(QStringLiteral("nodes"), countText(properties.nodeCount));
  setValue(QStringLiteral("edges"), countText(properties.edgeCount));
  setValue(QStringLiteral("stock"), countText(properties.stockCount));
  setValue(QStringLiteral("bindings"), countText(properties.bindingCount));
}

void MapPropertyPanel::setCursorPosition(const QPointF& world, bool valid)
{
  setValue(QStringLiteral("cursorX"), valid ? formatMeters(world.x()) : kDash);
  setValue(QStringLiteral("cursorY"), valid ? formatMeters(world.y()) : kDash);
}

void MapPropertyPanel::setPointCloudFrame(const PointCloudFrameDisplay& display)
{
  setValue(QStringLiteral("cloudImported"), display.imported.isEmpty() ? kDash : display.imported);
  setValue(QStringLiteral("cloudExternal"), display.external.isEmpty() ? kDash : display.external);
  setValue(QStringLiteral("cloudFloor"), display.floor.isEmpty() ? kDash : display.floor);
  setValue(QStringLiteral("cloudTransform"),
           display.transform.isEmpty() ? kDash : display.transform);

  QLabel* verdict = values_.value(QStringLiteral("cloudVerdict"), nullptr);
  if (verdict == nullptr)
  {
    return;
  }
  verdict->setText(display.verdict.isEmpty() ? kDash : display.verdict);

  // role 变化不会自动重绘：unpolish/polish 让新样式立刻生效（与工具其余
  // 动态属性用法一致）。
  const QString role = display.warning ? QStringLiteral("warn") : QStringLiteral("value");
  if (verdict->property("role").toString() != role)
  {
    verdict->setProperty("role", role);
    verdict->style()->unpolish(verdict);
    verdict->style()->polish(verdict);
  }
}

QSize MapPropertyPanel::sizeHint() const
{
  return QSize(300, 620);
}

}  // namespace tool
}  // namespace ant_ui
