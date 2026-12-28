#include "ant_ui/tool/station_property_panel.h"

#include <QAbstractSpinBox>
#include <QAction>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QJsonObject>
#include <QJsonValue>
#include <QKeySequence>
#include <QLabel>
#include <QLineEdit>
#include <QList>
#include <QMenu>
#include <QMessageBox>
#include <QPushButton>
#include <QResizeEvent>
#include <QScrollArea>
#include <QShortcut>
#include <QSizePolicy>
#include <QSpinBox>
#include <QStyle>
#include <QToolButton>
#include <QVBoxLayout>

#include <algorithm>

#include "forklift_nav_deploy/ui/json_editor_widget.h"
#include "ant_ui/ui/app_theme.h"

namespace ant_ui
{
namespace tool
{
namespace
{

QDoubleSpinBox* makeNumberEditor(QWidget* parent, const QString& objectName)
{
  auto* spin = new QDoubleSpinBox(parent);
  spin->setObjectName(objectName);
  spin->setDecimals(6);
  spin->setRange(-1000000.0, 1000000.0);
  spin->setKeyboardTracking(false);
  spin->setFocusPolicy(Qt::NoFocus);
  return spin;
}

}  // namespace

StationPropertyPanel::StationPropertyPanel(forklift_nav::JsonEditorWidget* editor,
                                           QWidget* parent)
    : QWidget(parent), editor_(editor)
{
  setObjectName(QStringLiteral("stationPropertyPanel"));
  setFocusPolicy(Qt::NoFocus);
  setMinimumWidth(280);
  setMaximumWidth(420);
  setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Expanding);
  setStyleSheet(QStringLiteral(
      "#stationPropertyPanel { background:#2b2f33; border-left:1px solid #4b5054; }"
      "QWidget#stationPropertyContent { background:#2b2f33; }"
      "QFrame#stationSection { background:#303438; border:1px solid #41474c;"
      "  border-radius:3px; }"
      "QLabel#stationSectionTitle { background:#3a4045; color:#e8edf2; font-size:12px;"
      "  font-weight:600; padding-left:8px; border-top-left-radius:3px;"
      "  border-top-right-radius:3px; }"
      "QWidget#stationSectionBody { background:transparent; }"
      "QLabel[role=\"fieldLabel\"] { color:#9fb0bf; font-size:12px; }"
      "QLineEdit, QSpinBox, QDoubleSpinBox { color:#f1f5f8; background:#353a3e;"
      "  border:1px solid #555b60; border-radius:3px; padding:3px 6px;"
      "  font-size:12px; min-height:22px; selection-background-color:#4a90d9; }"
      "QLineEdit[locked=\"true\"], QSpinBox[locked=\"true\"],"
      "QDoubleSpinBox[locked=\"true\"] { background:#2f3438; color:#d7dee5;"
      "  border-color:#474d51; }"
      "QLineEdit:disabled, QSpinBox:disabled, QDoubleSpinBox:disabled {"
      "  color:#8a949c; background:#2c3033; border-color:#3f4549; }"
      "QPushButton, QToolButton { color:#f0f0f0; background:#404040;"
      "  border:1px solid #666666; border-radius:3px; padding:4px 10px;"
      "  min-height:24px; font-size:12px; }"
      "QPushButton:hover, QToolButton:hover { background:#505050; }"
      "QPushButton:pressed, QToolButton:pressed { background:#303030; }"
      "QPushButton:disabled, QToolButton:disabled { color:#888888;"
      "  background:#333333; border-color:#4a4a4a; }"
      "QPushButton#stationSaveBtn { background:#4a90d9; border-color:#3a7bc8; }"
      "QPushButton#stationSaveBtn:hover { background:#5a9ee8; }"
      "QToolButton::menu-indicator { image:none; }"
      "QLabel#stationStateLabel { font-size:12px; }"
      "QLabel#stationAttributeList { color:#c9d3db; font-size:11px; }"
      // 「已配置属性」逐条列出的属性点名称统一用红色显示。
      "QLabel#stationAttributeName { color:#ff4d4f; }"
      "QScrollBar:vertical { background:#2b2f33; width:10px; margin:0; }"
      "QScrollBar::handle:vertical { background:#4b5054; min-height:24px;"
      "  border-radius:5px; }"
      "QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical { height:0; }"
      "QScrollBar::add-page:vertical, QScrollBar::sub-page:vertical {"
      "  background:transparent; }"));
  baseStyleSheet_ = styleSheet();

  // 需求 13：站点页整体使用 display.theme_station_route_* 派生配色；追加在既有
  // 规则之后，覆盖主要表面、文字、输入框、按钮和滚动条，保持控件结构不变。
  applyThemeStyle();

  buildUi();

  // 站点页是地图编辑器的兄弟控件：工具自带的 Ctrl+S 挂在编辑器上
  //（WidgetWithChildren），焦点在本页时收不到，所以这里补一条同键快捷键，
  // 交给宿主走页面统一的保存链路。上下文限定本页，不会和工具那条冲突。
  auto* saveShortcut = new QShortcut(QKeySequence(QKeySequence::Save), this);
  saveShortcut->setObjectName(QStringLiteral("stationSaveShortcut"));
  saveShortcut->setContext(Qt::WidgetWithChildrenShortcut);
  connect(saveShortcut, &QShortcut::activated, this,
          &StationPropertyPanel::saveRequested);

  if (editor_ != nullptr)
  {
    connect(editor_, &forklift_nav::JsonEditorWidget::selectionChanged, this,
            &StationPropertyPanel::refresh);
    connect(editor_, &forklift_nav::JsonEditorWidget::documentChanged, this,
            &StationPropertyPanel::refresh);
    connect(editor_, &forklift_nav::JsonEditorWidget::mapDirectoryChanged, this,
            [this](const QString&) {
              // 换图时丢弃未保存草稿，按新地图选区重新显示。
              if (mode_ == Mode::Editing)
              {
                mode_ = Mode::Locked;
              }
              refresh();
            });
  }
  refresh();
}

void StationPropertyPanel::refreshTheme()
{
  applyThemeStyle();
}

void StationPropertyPanel::applyThemeStyle()
{
  if (baseStyleSheet_.isEmpty())
  {
    return;
  }
  const ant_ui::ui::RegionPalette p = ant_ui::ui::stationRoutePalette();
  QString themeStyle =
      QStringLiteral(
          "#stationPropertyPanel { background:%1; border-left:1px solid %2; }"
          "QWidget#stationPropertyContent { background:%1; }"
          "QFrame#stationSection { background:%3; border:1px solid %2; }"
          "QLabel#stationSectionTitle { background:%4; color:%5; }"
          "QLabel[role=\"fieldLabel\"] { color:%6; }"
          "QLineEdit, QSpinBox, QDoubleSpinBox { color:%5; background:%7;"
          "  border:1px solid %2; selection-background-color:%8; }"
          "QLineEdit[locked=\"true\"], QSpinBox[locked=\"true\"],"
          "  QDoubleSpinBox[locked=\"true\"] { background:%3; color:%6;"
          "  border-color:%2; }"
          "QLineEdit:disabled, QSpinBox:disabled, QDoubleSpinBox:disabled {"
          "  color:%9; background:%3; border-color:%2; }"
          "QPushButton, QToolButton { color:%5; background:%4;"
          "  border:1px solid %2; }"
          "QPushButton:hover, QToolButton:hover { background:%10; }"
          "QPushButton:pressed, QToolButton:pressed { background:%11; }"
          "QPushButton:disabled, QToolButton:disabled { color:%9;"
          "  background:%3; border-color:%2; }"
          "QPushButton#stationSaveBtn { background:%8; border-color:%12;"
          "  color:%13; }"
          "QPushButton#stationSaveBtn:hover { background:%14; }"
          "QLabel#stationAttributeList { color:%6; }"
          "QScrollBar:vertical { background:%1; }"
          "QScrollBar::handle:vertical { background:%2; }");
  if (ant_ui::ui::uiStyleIsOne())
  {
    // 风格 1：站点页「站点操作」「属性操作」按钮在可点击态用 #1F8996，禁用态用
    // #24505E；可点击态鼠标悬停时变为 #DBA45B（悬停底色较浅，文字用深色）。
    // 只作用于这两组操作按钮，不影响保存按钮和普通输入控件。
    const QString enabledColor =
        ant_ui::ui::cssColor(ant_ui::ui::styleOneStationActionBackground(true));
    const QString disabledColor =
        ant_ui::ui::cssColor(ant_ui::ui::styleOneStationActionBackground(false));
    const QColor hoverBackground = ant_ui::ui::styleOneStationActionHoverBackground();
    const QString hoverColor = ant_ui::ui::cssColor(hoverBackground);
    const QString hoverTextColor = ant_ui::ui::cssColor(
        ant_ui::ui::readableForegroundOn(hoverBackground, QColor(QStringLiteral("#ffffff"))));
    themeStyle += QStringLiteral(
                      "QPushButton[stationActionButton=\"true\"],"
                      "QToolButton[stationActionButton=\"true\"] {"
                      "  color:#ffffff; background:%1; border:1px solid %1; }"
                      "QPushButton[stationActionButton=\"true\"]:hover,"
                      "QToolButton[stationActionButton=\"true\"]:hover {"
                      "  color:%3; background:%4; border-color:%4; }"
                      "QPushButton[stationActionButton=\"true\"]:pressed,"
                      "QToolButton[stationActionButton=\"true\"]:pressed {"
                      "  color:%3; background:%4; border-color:%4; }"
                      "QPushButton[stationActionButton=\"true\"]:disabled,"
                      "QToolButton[stationActionButton=\"true\"]:disabled {"
                      "  color:#9bbcc1; background:%2; border:1px solid %2; }")
                      .arg(enabledColor, disabledColor, hoverTextColor, hoverColor);
  }
  const QStringList themeValues{
      ant_ui::ui::cssColor(p.background), ant_ui::ui::cssColor(p.border),
      ant_ui::ui::cssColor(p.surface), ant_ui::ui::cssColor(p.raised),
      ant_ui::ui::cssColor(p.foreground), ant_ui::ui::cssColor(p.muted),
      ant_ui::ui::cssColor(p.inputBackground), ant_ui::ui::cssColor(p.accent),
      ant_ui::ui::cssColor(p.disabled), ant_ui::ui::cssColor(p.hover),
      ant_ui::ui::cssColor(p.pressed), ant_ui::ui::cssColor(p.accentPressed),
      ant_ui::ui::cssColor(p.onAccent), ant_ui::ui::cssColor(p.accentHover)};
  for (const QString& value : themeValues)
  {
    themeStyle = themeStyle.arg(value);
  }
  setStyleSheet(baseStyleSheet_ + themeStyle);
}

void StationPropertyPanel::buildUi()
{
  auto* root = new QVBoxLayout(this);
  root->setContentsMargins(0, 0, 0, 0);
  root->setSpacing(0);

  auto* scroll = new QScrollArea(this);
  scroll->setObjectName(QStringLiteral("stationPropertyScroll"));
  scroll->setWidgetResizable(true);
  scroll->setFrameShape(QFrame::NoFrame);
  scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
  scroll->setFocusPolicy(Qt::NoFocus);
  scroll->setStyleSheet(QStringLiteral("QScrollArea { background:transparent; border:0; }"));
  scroll->viewport()->setAutoFillBackground(false);

  auto* content = new QWidget(scroll);
  content->setObjectName(QStringLiteral("stationPropertyContent"));
  auto* contentLayout = new QVBoxLayout(content);
  contentLayout->setContentsMargins(8, 8, 8, 8);
  contentLayout->setSpacing(8);

  const auto makeSection = [content, contentLayout](const QString& text) {
    auto* frame = new QFrame(content);
    frame->setObjectName(QStringLiteral("stationSection"));
    auto* frameLayout = new QVBoxLayout(frame);
    frameLayout->setContentsMargins(0, 0, 0, 0);
    frameLayout->setSpacing(0);

    auto* sectionTitle = new QLabel(text, frame);
    sectionTitle->setObjectName(QStringLiteral("stationSectionTitle"));
    // 字体配置可以放大字号：标题允许换行，避免长标题被固定高度裁掉。
    sectionTitle->setWordWrap(true);
    sectionTitle->setMinimumHeight(24);
    sectionTitle->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Minimum);
    sectionTitle->setAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    sectionTitle->setFocusPolicy(Qt::NoFocus);
    frameLayout->addWidget(sectionTitle);

    auto* body = new QWidget(frame);
    body->setObjectName(QStringLiteral("stationSectionBody"));
    auto* bodyLayout = new QVBoxLayout(body);
    bodyLayout->setContentsMargins(8, 6, 8, 8);
    bodyLayout->setSpacing(6);
    frameLayout->addWidget(body);

    contentLayout->addWidget(frame);
    return bodyLayout;
  };

  // ---- 站点信息 ----
  QVBoxLayout* infoLayout = makeSection(QStringLiteral("站点信息"));
  auto* form = new QFormLayout();
  form->setContentsMargins(0, 0, 0, 0);
  form->setHorizontalSpacing(8);
  form->setVerticalSpacing(4);
  form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
  form->setLabelAlignment(Qt::AlignLeft | Qt::AlignVCenter);
  form->setFormAlignment(Qt::AlignLeft | Qt::AlignTop);

  const auto addField = [content, form](const QString& label, QWidget* field) {
    auto* keyLabel = new QLabel(label, content);
    keyLabel->setProperty("role", QStringLiteral("fieldLabel"));
    keyLabel->setFocusPolicy(Qt::NoFocus);
    form->addRow(keyLabel, field);
    return keyLabel;
  };

  idEdit_ = new QLineEdit(content);
  idEdit_->setObjectName(QStringLiteral("stationIdEdit"));
  idEdit_->setReadOnly(true);
  idEdit_->setFocusPolicy(Qt::NoFocus);
  addField(QStringLiteral("ID"), idEdit_);

  nameEdit_ = new QLineEdit(content);
  nameEdit_->setObjectName(QStringLiteral("stationNameEdit"));
  addField(QStringLiteral("名称"), nameEdit_);

  xSpin_ = makeNumberEditor(content, QStringLiteral("stationX"));
  ySpin_ = makeNumberEditor(content, QStringLiteral("stationY"));
  zSpin_ = makeNumberEditor(content, QStringLiteral("stationZ"));
  qxSpin_ = makeNumberEditor(content, QStringLiteral("stationQx"));
  qySpin_ = makeNumberEditor(content, QStringLiteral("stationQy"));
  qzSpin_ = makeNumberEditor(content, QStringLiteral("stationQz"));
  qwSpin_ = makeNumberEditor(content, QStringLiteral("stationQw"));
  addField(QStringLiteral("X"), xSpin_);
  addField(QStringLiteral("Y"), ySpin_);
  addField(QStringLiteral("Z"), zSpin_);
  // 需求 15：站点页隐藏四元数输入行，但控件和数据同步/写回逻辑保留。
  QLabel* qxLabel = addField(QStringLiteral("Qx"), qxSpin_);
  QLabel* qyLabel = addField(QStringLiteral("Qy"), qySpin_);
  QLabel* qzLabel = addField(QStringLiteral("Qz"), qzSpin_);
  QLabel* qwLabel = addField(QStringLiteral("Qw"), qwSpin_);
  qxSpin_->hide();
  qySpin_->hide();
  qzSpin_->hide();
  qwSpin_->hide();
  qxLabel->hide();
  qyLabel->hide();
  qzLabel->hide();
  qwLabel->hide();

  floorSpin_ = new QSpinBox(content);
  floorSpin_->setObjectName(QStringLiteral("stationFloor"));
  floorSpin_->setRange(-1000000, 1000000);
  floorSpin_->setKeyboardTracking(false);
  floorSpin_->setFocusPolicy(Qt::NoFocus);
  addField(QStringLiteral("楼层"), floorSpin_);

  infoLayout->addLayout(form);

  // 只读状态行：「只读」文字右侧紧跟「修改」入口；进入编辑态后同一位置
  // 换成「保存 / 取消」，避免按钮到处跳。
  statusLabel_ = new QLabel(QStringLiteral("未选中站点"), content);
  statusLabel_->setObjectName(QStringLiteral("stationStateLabel"));
  statusLabel_->setFocusPolicy(Qt::NoFocus);

  auto* statusRow = new QHBoxLayout();
  statusRow->setContentsMargins(0, 0, 0, 0);
  statusRow->setSpacing(6);
  statusRow->addWidget(statusLabel_, 0, Qt::AlignVCenter);

  editBtn_ = new QPushButton(QStringLiteral("修改"), content);
  editBtn_->setObjectName(QStringLiteral("stationEditBtn"));
  editBtn_->setFocusPolicy(Qt::NoFocus);
  statusRow->addWidget(editBtn_, 0, Qt::AlignVCenter);

  saveBtn_ = new QPushButton(QStringLiteral("保存"), content);
  saveBtn_->setObjectName(QStringLiteral("stationSaveBtn"));
  saveBtn_->setFocusPolicy(Qt::NoFocus);
  saveBtn_->setToolTip(
      QStringLiteral("把属性写回当前地图（Ctrl+S 同时把整张地图保存到磁盘）"));
  statusRow->addWidget(saveBtn_, 0, Qt::AlignVCenter);

  cancelBtn_ = new QPushButton(QStringLiteral("取消"), content);
  cancelBtn_->setObjectName(QStringLiteral("stationCancelBtn"));
  cancelBtn_->setFocusPolicy(Qt::NoFocus);
  statusRow->addWidget(cancelBtn_, 0, Qt::AlignVCenter);
  statusRow->addStretch(1);
  infoLayout->addLayout(statusRow);

  // 已配置属性并入「站点信息」，放在只读状态行下方逐条展示。
  auto* configuredTitle = new QLabel(QStringLiteral("已配置属性"), content);
  configuredTitle->setProperty("role", QStringLiteral("fieldLabel"));
  configuredTitle->setFocusPolicy(Qt::NoFocus);
  infoLayout->addWidget(configuredTitle);

  auto* attributeListHost = new QWidget(content);
  attributeListHost->setObjectName(QStringLiteral("stationAttributeList"));
  attributeListLayout_ = new QVBoxLayout(attributeListHost);
  attributeListLayout_->setContentsMargins(0, 0, 0, 0);
  attributeListLayout_->setSpacing(4);
  infoLayout->addWidget(attributeListHost);

  connect(editBtn_, &QPushButton::clicked, this, &StationPropertyPanel::beginEdit);
  connect(saveBtn_, &QPushButton::clicked, this, &StationPropertyPanel::finishEdit);
  connect(cancelBtn_, &QPushButton::clicked, this, &StationPropertyPanel::cancelEdit);

  // ---- 站点操作（全部功能按钮，不再收进「更多操作」菜单）----
  QVBoxLayout* operationsLayout = makeSection(QStringLiteral("站点操作"));
  auto* operationGrid = new QGridLayout();
  operationGrid_ = operationGrid;
  operationGrid->setContentsMargins(0, 0, 0, 0);
  operationGrid->setHorizontalSpacing(6);
  operationGrid->setVerticalSpacing(6);
  const auto makeOperationButton = [content](const QString& text, const QString& objectName) {
    auto* button = new QPushButton(text, content);
    button->setObjectName(objectName);
    button->setProperty("stationActionButton", true);
    button->setFocusPolicy(Qt::NoFocus);
    // 垂直方向用 Minimum：字号放大（FontSettings 会剥离样式表里的 font-size）
    // 时按钮按自身 sizeHint 撑开，两行文案不会被固定行高压掉；内容变高时由外层
    // QScrollArea 滚动，而不是把字裁掉。
    button->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Minimum);
    return button;
  };

  deleteBtn_ = makeOperationButton(QStringLiteral("删除站点"),
                                   QStringLiteral("stationDeleteBtn"));
  modifyStationBtn_ = makeOperationButton(QStringLiteral("修改站点属性"),
                                          QStringLiteral("stationModifyBtn"));
  // 隐藏「修改站点属性」入口；控件与信号保留，便于后续恢复。
  modifyStationBtn_->setVisible(false);
  deletePathsBtn_ = makeOperationButton(QStringLiteral("删除关联路径"),
                                        QStringLiteral("stationDeletePathsBtn"));
  modifyPathsBtn_ = makeOperationButton(QStringLiteral("修改关联路径"),
                                        QStringLiteral("stationModifyPathsBtn"));
  floorBtn_ = makeOperationButton(QStringLiteral("修改楼层"),
                                  QStringLiteral("stationFloorBtn"));
  straightPathBtn_ = makeOperationButton(QStringLiteral("创建直线路径"),
                                         QStringLiteral("stationStraightPathBtn"));
  curvePathBtn_ = makeOperationButton(QStringLiteral("创建/编辑\n曲线路径"),
                                      QStringLiteral("stationCurvePathBtn"));
  alignPrePointBtn_ = makeOperationButton(QStringLiteral("按库位 yaw\n调整前点"),
                                          QStringLiteral("stationAlignPrePointBtn"));

  regionBtn_ = new QToolButton(content);
  regionBtn_->setObjectName(QStringLiteral("stationRegionBtn"));
  regionBtn_->setProperty("stationActionButton", true);
  regionBtn_->setText(QStringLiteral("关联区域"));
  regionBtn_->setPopupMode(QToolButton::InstantPopup);
  regionBtn_->setFocusPolicy(Qt::NoFocus);
  regionBtn_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Minimum);
  regionMenu_ = new QMenu(regionBtn_);
  regionBtn_->setMenu(regionMenu_);
  connect(regionMenu_, &QMenu::aboutToShow, this, [this]() {
    if (editor_ != nullptr)
    {
      editor_->populateStationRegionMenu(regionMenu_);
    }
  });
  // 需求 12：站点操作全部按统一的两列网格排布，所有按钮等宽、行内等高、间距一致。
  // 含换行的按钮按字体实际高度撑开所在行，不能为了统一行高裁掉第二行文字。
  operationGrid->setColumnStretch(0, 1);
  operationGrid->setColumnStretch(1, 1);
  operationGridButtons_ = {deleteBtn_,      deletePathsBtn_,  modifyPathsBtn_,
                           floorBtn_,       straightPathBtn_, curvePathBtn_,
                           alignPrePointBtn_, regionBtn_};
  operationsLayout->addLayout(operationGrid);

  connect(deleteBtn_, &QPushButton::clicked, this, [this]() {
    if (editor_ != nullptr)
    {
      editor_->deleteSelectedStations();
    }
  });
  connect(modifyStationBtn_, &QPushButton::clicked, this, [this]() {
    if (editor_ != nullptr)
    {
      editor_->showSelectedStationProperties();
    }
  });
  connect(deletePathsBtn_, &QPushButton::clicked, this, [this]() {
    if (editor_ != nullptr)
    {
      editor_->deleteSelectedStationPaths();
    }
  });
  connect(modifyPathsBtn_, &QPushButton::clicked, this, [this]() {
    if (editor_ != nullptr)
    {
      editor_->showModifyStationPathsMenu(
          modifyPathsBtn_->mapToGlobal(QPoint(0, modifyPathsBtn_->height())));
    }
  });
  connect(floorBtn_, &QPushButton::clicked, this, [this]() {
    if (editor_ != nullptr)
    {
      editor_->modifySelectedStationFloor();
    }
  });
  connect(straightPathBtn_, &QPushButton::clicked, this, [this]() {
    if (editor_ != nullptr)
    {
      editor_->createPathFromSelection(false);
    }
  });
  connect(curvePathBtn_, &QPushButton::clicked, this, [this]() {
    if (editor_ != nullptr)
    {
      editor_->createPathFromSelection(true);
    }
  });
  connect(alignPrePointBtn_, &QPushButton::clicked, this, [this]() {
    if (editor_ != nullptr)
    {
      editor_->alignSelectedPrePointFromPanel();
    }
  });

  // ---- 属性操作（类型全部平铺成添加按钮；已配置属性在上方「站点信息」中展示）----
  QVBoxLayout* attributeLayout = makeSection(QStringLiteral("属性操作"));
  auto* addAttributeTitle = new QLabel(QStringLiteral("添加属性"), content);
  addAttributeTitle->setProperty("role", QStringLiteral("fieldLabel"));
  addAttributeTitle->setFocusPolicy(Qt::NoFocus);
  attributeLayout->addWidget(addAttributeTitle);

  auto* addAttributeGrid = new QGridLayout();
  attributeGrid_ = addAttributeGrid;
  addAttributeGrid->setContentsMargins(0, 0, 0, 0);
  addAttributeGrid->setHorizontalSpacing(6);
  addAttributeGrid->setVerticalSpacing(6);
  const QStringList attributeTypes{
      QStringLiteral("ACTION"), QStringLiteral("PRE_POINT"), QStringLiteral("CHARGE"),
      QStringLiteral("STOP"), QStringLiteral("DETECT"), QStringLiteral("CONNECT"),
      QStringLiteral("WAIT"), QStringLiteral("STOCK")};
  int attributeIndex = 0;
  for (const QString& type : attributeTypes)
  {
    QString label = forklift_nav::JsonEditorWidget::stationAttributeActionText(type);
    label.remove(QStringLiteral("属性"));
    label.remove(QStringLiteral("..."));
    auto* button = new QPushButton(label, content);
    button->setObjectName(QStringLiteral("stationAddAttribute_") + type);
    button->setProperty("attributeType", type);
    button->setProperty("stationActionButton", true);
    button->setFocusPolicy(Qt::NoFocus);
    button->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Minimum);
    connect(button, &QPushButton::clicked, this, [this, type]() {
      if (editor_ == nullptr)
      {
        return;
      }
      if (currentStationId_.isEmpty())
      {
        emit noticeRequested(QStringLiteral("请先选择一个站点"));
        return;
      }
      editor_->showAddStationAttributeDialog(currentStationId_, type);
    });
    addAttributeButtons_.append(button);
    ++attributeIndex;
  }
  attributeLayout->addLayout(addAttributeGrid);

  contentLayout->addStretch(1);
  scroll->setWidget(content);
  root->addWidget(scroll, 1);
  updateResponsiveGrids();
}

void StationPropertyPanel::resizeEvent(QResizeEvent* event)
{
  QWidget::resizeEvent(event);
  updateResponsiveGrids();
}

void StationPropertyPanel::updateResponsiveGrids()
{
  if (operationGrid_ == nullptr || attributeGrid_ == nullptr)
  {
    return;
  }
  // 站点操作按钮固定两列等宽显示；长文案在按钮内分两行，避免窄面板时被裁切。
  const auto applyColumns = [](QGridLayout* grid, const QVector<QWidget*>& widgets,
                               int columns, int* appliedColumns) {
    if (*appliedColumns == columns)
    {
      return;
    }
    for (QWidget* widget : widgets)
    {
      if (widget != nullptr)
      {
        grid->removeWidget(widget);
      }
    }
    for (int index = 0; index < widgets.size(); ++index)
    {
      grid->addWidget(widgets.at(index), index / columns, index % columns);
    }
    grid->setColumnStretch(0, 1);
    grid->setColumnStretch(1, columns > 1 ? 1 : 0);
    *appliedColumns = columns;
  };

  applyColumns(operationGrid_, operationGridButtons_, 2, &operationGridColumns_);
  QVector<QWidget*> attributeWidgets;
  attributeWidgets.reserve(addAttributeButtons_.size());
  for (QPushButton* button : addAttributeButtons_)
  {
    attributeWidgets.append(button);
  }
  applyColumns(attributeGrid_, attributeWidgets, 2, &attributeGridColumns_);
}

QSize StationPropertyPanel::sizeHint() const
{
  return QSize(300, 620);
}

void StationPropertyPanel::refresh()
{
  if (editor_ == nullptr || !editor_->isDocumentWritable())
  {
    currentStationId_.clear();
    setMode(Mode::Empty);
    clearFields();
    setStatus(QStringLiteral("未打开地图"), QStringLiteral("#9aa6b2"));
    refreshAttributeList();
    return;
  }

  const QStringList ids = editor_->selectedNodeIds();
  if (ids.isEmpty())
  {
    currentStationId_.clear();
    setMode(Mode::Empty);
    clearFields();
    setStatus(QStringLiteral("未选中站点"), QStringLiteral("#9aa6b2"));
    refreshAttributeList();
    return;
  }

  if (ids.size() > 1)
  {
    currentStationId_.clear();
    setMode(Mode::Multi);
    clearFields();
    setStatus(QStringLiteral("已选中 %1 个站点（单站点属性不可编辑）").arg(ids.size()),
              QStringLiteral("#e0b060"));
    refreshAttributeList();
    return;
  }

  const QString id = ids.front();
  const QJsonObject record = editor_->nodeRecord(id);
  if (record.isEmpty())
  {
    currentStationId_.clear();
    setMode(Mode::Empty);
    clearFields();
    setStatus(QStringLiteral("站点已不存在"), QStringLiteral("#e07070"));
    refreshAttributeList();
    return;
  }

  if (mode_ == Mode::Editing && id != currentStationId_)
  {
    // 编辑中切换了站点：丢弃未保存草稿，按新站点重新加载。
    mode_ = Mode::Locked;
  }
  currentStationId_ = id;

  if (mode_ == Mode::Editing)
  {
    // 文档在编辑期间发生变化（拖拽/撤销/其他对话框）时不覆盖用户草稿。
    setMode(Mode::Editing);
  }
  else
  {
    loadRecord(record);
    setMode(Mode::Locked);
    setStatus(QStringLiteral("只读"), QStringLiteral("#9aa6b2"));
  }
  refreshAttributeList();
}

void StationPropertyPanel::setMode(Mode mode)
{
  mode_ = mode;
  const bool writable = editor_ != nullptr && editor_->isDocumentWritable();
  const bool single = mode == Mode::Locked || mode == Mode::Editing;
  const bool editing = mode == Mode::Editing;

  setFieldsEditable(editing);
  setFieldsEnabled(single && writable);

  // 站点信息按只读展示：状态文字与修改/保存/取消入口全部隐藏，编辑态及
  // 写回能力保留在代码路径中（选区/文档变化仍按原逻辑处理）。
  statusLabel_->setVisible(false);
  editBtn_->setVisible(false);
  editBtn_->setEnabled(mode == Mode::Locked && writable);
  saveBtn_->setVisible(false);
  cancelBtn_->setVisible(false);

  refreshOperationButtons();
}

void StationPropertyPanel::setFieldsEditable(bool editable)
{
  const auto applyLineEdit = [editable](QLineEdit* edit) {
    if (edit == nullptr)
    {
      return;
    }
    edit->setReadOnly(!editable);
    edit->setFocusPolicy(editable ? Qt::StrongFocus : Qt::NoFocus);
    edit->setProperty("locked", !editable);
    edit->style()->unpolish(edit);
    edit->style()->polish(edit);
  };
  const auto applySpinBox = [editable](QAbstractSpinBox* spin) {
    if (spin == nullptr)
    {
      return;
    }
    spin->setReadOnly(!editable);
    spin->setButtonSymbols(editable ? QAbstractSpinBox::UpDownArrows
                                    : QAbstractSpinBox::NoButtons);
    spin->setFocusPolicy(editable ? Qt::StrongFocus : Qt::NoFocus);
    spin->setProperty("locked", !editable);
    spin->style()->unpolish(spin);
    spin->style()->polish(spin);
  };

  applyLineEdit(nameEdit_);
  applySpinBox(xSpin_);
  applySpinBox(ySpin_);
  applySpinBox(zSpin_);
  applySpinBox(qxSpin_);
  applySpinBox(qySpin_);
  applySpinBox(qzSpin_);
  applySpinBox(qwSpin_);
  applySpinBox(floorSpin_);

  // ID 永远只读，不随编辑态切换。
  if (idEdit_ != nullptr)
  {
    idEdit_->setReadOnly(true);
    idEdit_->setFocusPolicy(Qt::NoFocus);
    idEdit_->setProperty("locked", true);
    idEdit_->style()->unpolish(idEdit_);
    idEdit_->style()->polish(idEdit_);
  }
}

void StationPropertyPanel::setFieldsEnabled(bool enabled)
{
  const QList<QWidget*> fields{idEdit_, nameEdit_, xSpin_, ySpin_, zSpin_, qxSpin_,
                               qySpin_, qzSpin_, qwSpin_, floorSpin_};
  for (QWidget* field : fields)
  {
    if (field != nullptr)
    {
      field->setEnabled(enabled);
    }
  }
}

void StationPropertyPanel::setStatus(const QString& text, const QString& color)
{
  if (statusLabel_ == nullptr)
  {
    return;
  }
  statusLabel_->setText(text);
  statusLabel_->setStyleSheet(QStringLiteral("color:%1;").arg(color));
}

void StationPropertyPanel::loadRecord(const QJsonObject& record)
{
  idEdit_->setText(record.value(QStringLiteral("id")).toString());
  nameEdit_->setText(record.value(QStringLiteral("name")).toString());
  const QJsonObject position = record.value(QStringLiteral("position")).toObject();
  xSpin_->setValue(position.value(QStringLiteral("x")).toDouble());
  ySpin_->setValue(position.value(QStringLiteral("y")).toDouble());
  zSpin_->setValue(position.value(QStringLiteral("z")).toDouble());
  const QJsonObject quaternion = record.value(QStringLiteral("quaternion")).toObject();
  qxSpin_->setValue(quaternion.value(QStringLiteral("x")).toDouble());
  qySpin_->setValue(quaternion.value(QStringLiteral("y")).toDouble());
  qzSpin_->setValue(quaternion.value(QStringLiteral("z")).toDouble());
  qwSpin_->setValue(quaternion.value(QStringLiteral("w")).toDouble(1.0));
  floorSpin_->setValue(record.value(QStringLiteral("floor")).toInt(1));
}

QJsonObject StationPropertyPanel::buildRecord() const
{
  if (editor_ == nullptr || currentStationId_.isEmpty())
  {
    return QJsonObject();
  }
  QJsonObject record = editor_->nodeRecord(currentStationId_);
  if (record.isEmpty())
  {
    return record;
  }
  record[QStringLiteral("name")] = nameEdit_->text();
  QJsonObject position = record.value(QStringLiteral("position")).toObject();
  position[QStringLiteral("x")] = xSpin_->value();
  position[QStringLiteral("y")] = ySpin_->value();
  position[QStringLiteral("z")] = zSpin_->value();
  record[QStringLiteral("position")] = position;
  QJsonObject quaternion = record.value(QStringLiteral("quaternion")).toObject();
  quaternion[QStringLiteral("x")] = qxSpin_->value();
  quaternion[QStringLiteral("y")] = qySpin_->value();
  quaternion[QStringLiteral("z")] = qzSpin_->value();
  quaternion[QStringLiteral("w")] = qwSpin_->value();
  record[QStringLiteral("quaternion")] = quaternion;
  record[QStringLiteral("floor")] = floorSpin_->value();
  return record;
}

void StationPropertyPanel::commitFieldText()
{
  // 数字框都关了键盘跟踪（setKeyboardTracking(false)）：只有回车或失焦才把
  // 输入框里的文字写回 value()。本页按钮一律 NoFocus，点「保存」不会让输入框
  // 失焦，不显式解析就会读到旧值，保存看起来像「变回原值」。
  const QList<QAbstractSpinBox*> spins{floorSpin_, xSpin_, ySpin_, zSpin_, qxSpin_,
                                       qySpin_, qzSpin_, qwSpin_};
  for (QAbstractSpinBox* spin : spins)
  {
    if (spin != nullptr && !spin->isReadOnly())
    {
      spin->interpretText();
    }
  }
}

void StationPropertyPanel::clearFields()
{
  idEdit_->clear();
  nameEdit_->clear();
  xSpin_->setValue(0.0);
  ySpin_->setValue(0.0);
  zSpin_->setValue(0.0);
  qxSpin_->setValue(0.0);
  qySpin_->setValue(0.0);
  qzSpin_->setValue(0.0);
  qwSpin_->setValue(1.0);
  floorSpin_->setValue(1);
}

void StationPropertyPanel::beginEdit()
{
  if (editor_ == nullptr || mode_ != Mode::Locked || !editor_->isDocumentWritable())
  {
    return;
  }
  const QJsonObject record = editor_->nodeRecord(currentStationId_);
  if (record.isEmpty())
  {
    refresh();
    return;
  }
  loadRecord(record);
  setMode(Mode::Editing);
  setStatus(QStringLiteral("编辑中（未保存）"), QStringLiteral("#e0b060"));
  nameEdit_->setFocus(Qt::OtherFocusReason);
  nameEdit_->selectAll();
}

void StationPropertyPanel::finishEdit()
{
  if (editor_ == nullptr || mode_ != Mode::Editing)
  {
    return;
  }
  if (!commitPendingEdit())
  {
    return;
  }
  editor_->focusCanvas();
}

bool StationPropertyPanel::commitPendingEdit()
{
  if (editor_ == nullptr || mode_ != Mode::Editing)
  {
    return true;  // 没有草稿：保存链路继续。
  }
  // 先提交输入框文字，再与文档比较；否则用户「输入完直接点保存」时空改动
  // 会被判成「无修改」，楼层等字段只会退回原值。
  commitFieldText();
  const QString nodeId = currentStationId_;
  const QJsonObject next = buildRecord();
  if (next.isEmpty())
  {
    // 编辑期间站点被删掉了：丢掉草稿按新文档刷新即可，不挡住整图保存。
    refresh();
    return true;
  }
  const QJsonObject current = editor_->nodeRecord(nodeId);
  if (next == current)
  {
    // 没有实际修改：不写撤销栈、不置脏。
    setMode(Mode::Locked);
    setStatus(QStringLiteral("无修改"), QStringLiteral("#9aa6b2"));
    return true;
  }

  QString error;
  if (!editor_->applyStationRecord(nodeId, next, &error))
  {
    QMessageBox::warning(this, QStringLiteral("保存失败"),
                         error.isEmpty() ? QStringLiteral("无法保存站点属性。") : error);
    return false;
  }
  setMode(Mode::Locked);
  loadRecord(editor_->nodeRecord(nodeId));
  setStatus(QStringLiteral("已保存"), QStringLiteral("#70c070"));
  return true;
}

void StationPropertyPanel::cancelEdit()
{
  if (editor_ == nullptr)
  {
    return;
  }
  const QJsonObject record = editor_->nodeRecord(currentStationId_);
  if (record.isEmpty())
  {
    refresh();
    return;
  }
  loadRecord(record);
  setMode(Mode::Locked);
  setStatus(QStringLiteral("只读"), QStringLiteral("#9aa6b2"));
  editor_->focusCanvas();
}

void StationPropertyPanel::refreshOperationButtons()
{
  const bool writable = editor_ != nullptr && editor_->isDocumentWritable();
  const int selectedCount =
      editor_ != nullptr ? editor_->selectedNodeIds().size() : 0;
  const bool active =
      writable && selectedCount > 0 && (mode_ == Mode::Locked || mode_ == Mode::Multi);
  const bool singleLocked =
      writable && mode_ == Mode::Locked && !currentStationId_.isEmpty();
  const int pathCount = editor_ != nullptr ? editor_->selectedAssociatedPathCount() : 0;

  deleteBtn_->setEnabled(active);
  modifyStationBtn_->setEnabled(singleLocked);
  deletePathsBtn_->setEnabled(active && pathCount > 0);
  modifyPathsBtn_->setEnabled(active && pathCount > 0);
  floorBtn_->setEnabled(active && selectedCount >= 2);
  straightPathBtn_->setEnabled(active && selectedCount >= 2);
  curvePathBtn_->setEnabled(active && selectedCount >= 2);
  alignPrePointBtn_->setEnabled(singleLocked && editor_ != nullptr &&
                                editor_->selectedStationHasStockBinding());
  regionBtn_->setEnabled(active);

  for (QPushButton* button : addAttributeButtons_)
  {
    if (button != nullptr)
    {
      // 需求 12：属性操作按钮始终可点击；没有唯一选中站点时点击给出提示。
      button->setEnabled(writable);
    }
  }
  if (attributeListLayout_ != nullptr && attributeListLayout_->parentWidget() != nullptr)
  {
    for (QPushButton* button :
         attributeListLayout_->parentWidget()->findChildren<QPushButton*>(
             QStringLiteral("stationAttributeModify")))
    {
      button->setEnabled(writable);
    }
    for (QPushButton* button :
         attributeListLayout_->parentWidget()->findChildren<QPushButton*>(
             QStringLiteral("stationAttributeRemove")))
    {
      button->setEnabled(writable);
    }
  }
}

void StationPropertyPanel::refreshAttributeList()
{
  if (attributeListLayout_ == nullptr)
  {
    return;
  }
  while (QLayoutItem* item = attributeListLayout_->takeAt(0))
  {
    if (QWidget* widget = item->widget())
    {
      widget->hide();
      widget->deleteLater();
    }
    delete item;
  }

  QVector<forklift_nav::JsonEditorWidget::StationAttributeInfo> attributes;
  if (editor_ != nullptr && !currentStationId_.isEmpty())
  {
    attributes = editor_->stationAttributes(currentStationId_);
  }
  const bool editable = editor_ != nullptr && editor_->isDocumentWritable();
  if (attributes.isEmpty())
  {
    auto* empty = new QLabel(QStringLiteral("无"), attributeListLayout_->parentWidget());
    empty->setObjectName(QStringLiteral("stationAttributeEmpty"));
    empty->setFocusPolicy(Qt::NoFocus);
    attributeListLayout_->addWidget(empty);
    return;
  }

  const QString nodeId = currentStationId_;
  for (const forklift_nav::JsonEditorWidget::StationAttributeInfo& info : attributes)
  {
    auto* row = new QWidget(attributeListLayout_->parentWidget());
    row->setObjectName(QStringLiteral("stationAttributeRow"));
    auto* rowLayout = new QHBoxLayout(row);
    rowLayout->setContentsMargins(0, 0, 0, 0);
    rowLayout->setSpacing(4);

    auto* label = new QLabel(info.label, row);
    label->setObjectName(QStringLiteral("stationAttributeName"));
    label->setWordWrap(true);
    label->setFocusPolicy(Qt::NoFocus);
    label->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    rowLayout->addWidget(label, 1);

    auto* modify = new QPushButton(QStringLiteral("修改"), row);
    modify->setObjectName(QStringLiteral("stationAttributeModify"));
    modify->setProperty("stationActionButton", true);
    modify->setFocusPolicy(Qt::NoFocus);
    modify->setEnabled(editable);
    connect(modify, &QPushButton::clicked, this, [this, nodeId, info]() {
      if (editor_ != nullptr)
      {
        editor_->showModifyStationAttributeDialog(nodeId, info.bindingIndex, info.type);
      }
    });
    rowLayout->addWidget(modify);

    auto* remove = new QPushButton(QStringLiteral("删除"), row);
    remove->setObjectName(QStringLiteral("stationAttributeRemove"));
    remove->setProperty("stationActionButton", true);
    remove->setFocusPolicy(Qt::NoFocus);
    remove->setEnabled(editable);
    connect(remove, &QPushButton::clicked, this, [this, nodeId, info]() {
      if (editor_ == nullptr)
      {
        return;
      }
      if (QMessageBox::question(this, QStringLiteral("删除属性"),
                                QStringLiteral("确认删除 %1？").arg(info.label),
                                QMessageBox::Yes | QMessageBox::Cancel,
                                QMessageBox::Cancel) != QMessageBox::Yes)
      {
        return;
      }
      QString error;
      if (!editor_->removeStationAttribute(info.bindingIndex, nodeId, info.type, &error))
      {
        if (!error.isEmpty())
        {
          QMessageBox::warning(this, QStringLiteral("删除属性"), error);
        }
      }
    });
    rowLayout->addWidget(remove);

    attributeListLayout_->addWidget(row);
  }
}

} // namespace tool
} // namespace ant_ui
