#include "forklift_perception_console/main_window.h"

#include <algorithm>
#include <functional>
#include <utility>

#include <QCheckBox>
#include <ros/package.h>
#include <QButtonGroup>
#include <QCloseEvent>
#include <QComboBox>
#include <QDir>
#include <QAbstractSpinBox>
#include <QDoubleSpinBox>
#include <QFileInfo>
#include <QFile>
#include <QFormLayout>
#include <QFrame>
#include <QGridLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QInputDialog>
#include <QLineEdit>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPushButton>
#include <QScrollArea>
#include <QShortcut>
#include <QSignalBlocker>
#include <QSplitter>
#include <QRegularExpression>
#include <QTabWidget>
#include <QVBoxLayout>
#include <QWheelEvent>
#include <QStringList>
#include <QTimer>
#include <QTextEdit>
#include <yaml-cpp/yaml.h>

#include "forklift_perception_console/ros_topic_adapter.h"
#include "forklift_perception_console/admin_access.h"
#include "forklift_perception_console/console_messages.h"
#include "forklift_perception_console/console_indicator_ui.h"
#include "forklift_perception_console/responsive_layout.h"
#include "forklift_perception_console/region_editor_utils.h"
#include "forklift_perception_console/rviz_view_panel.h"
#include "forklift_perception_console/snapshot_conversion.h"
#include <forklift_perception_business/protection_validation.hpp>

namespace forklift_perception_console {
namespace {
bool immutableSuiteId(const QString& id) {
  return id == QStringLiteral("default") ||
      id == QStringLiteral("outdoor_high_speed") ||
      id == QStringLiteral("outdoor_low_speed") ||
      id == QStringLiteral("warehouse_high_speed") ||
      id == QStringLiteral("warehouse_low_speed");
}

class NoWheelDoubleSpinBox final : public QDoubleSpinBox {
public:
  using QDoubleSpinBox::QDoubleSpinBox;
protected:
  void wheelEvent(QWheelEvent* event) override { event->ignore(); }
};

class DrawerResizeHandle final : public QWidget {
public:
  using ResizeCallback = std::function<void(int)>;

  explicit DrawerResizeHandle(ResizeCallback callback, QWidget* parent = nullptr)
      : QWidget(parent), callback_(std::move(callback)) {
    setObjectName("drawerResizeHandle");
    setFixedWidth(8);
    setCursor(Qt::SizeHorCursor);
    setMouseTracking(true);
  }

  void setLeftEdge(bool leftEdge) { leftEdge_ = leftEdge; }

protected:
  void mousePressEvent(QMouseEvent* event) override {
    if (event->button() != Qt::LeftButton) {
      QWidget::mousePressEvent(event);
      return;
    }
    dragging_ = true;
    lastGlobalX_ = event->globalX();
    event->accept();
  }

  void mouseMoveEvent(QMouseEvent* event) override {
    if (!dragging_) {
      QWidget::mouseMoveEvent(event);
      return;
    }
    const int currentGlobalX = event->globalX();
    const int delta = leftEdge_ ? lastGlobalX_ - currentGlobalX
                               : currentGlobalX - lastGlobalX_;
    lastGlobalX_ = currentGlobalX;
    if (delta != 0 && callback_) callback_(delta);
    event->accept();
  }

  void mouseReleaseEvent(QMouseEvent* event) override {
    if (event->button() == Qt::LeftButton) {
      dragging_ = false;
      event->accept();
      return;
    }
    QWidget::mouseReleaseEvent(event);
  }

private:
  ResizeCallback callback_;
  bool leftEdge_{false};
  bool dragging_{false};
  int lastGlobalX_{0};
};

constexpr int L = 0, W = 1, H = 2, X = 3, Y = 4, Z = 5;

forklift_perception_business::SensorConfig* sensorConfig(
    forklift_perception_business::ForkliftPerceptionFilterConfigSnapshot* snapshot,
    const QString& id) {
  if (!snapshot) return nullptr;
  for (auto& sensor : snapshot->sensors)
    if (sensor.sensor_id == id.toStdString()) return &sensor;
  return nullptr;
}

forklift_perception_business::MultilineSensorConfig* multilineConfig(
    forklift_perception_business::ForkliftPerceptionFilterConfigSnapshot* snapshot,
    const QString& id) {
  if (!snapshot) return nullptr;
  for (auto& sensor : snapshot->multiline.sensors)
    if (sensor.sensor_id == id.toStdString()) return &sensor;
  return nullptr;
}

forklift_perception_business::SingleLineConfig* singleLineConfig(
    forklift_perception_business::ForkliftPerceptionFilterConfigSnapshot* snapshot,
    const QString& id) {
  if (!snapshot) return nullptr;
  for (auto& sensor : snapshot->single_line)
    if (sensor.sensor_id == id.toStdString()) return &sensor;
  return nullptr;
}

#if 0  // Legacy in-window snapshot conversion helpers retained for reference.
forklift_perception_business::DirectionConfig* directionConfig(
    forklift_perception_business::Forklift3DProtectionConfigSnapshot* snapshot,
    const QString& direction) {
  if (!snapshot) return nullptr;
  for (auto& item : snapshot->directions)
    if (item.direction == direction.toStdString()) return &item;
  return nullptr;
}

NamedBox relativeBox(const forklift_perception_business::SafetyBox& source,
                     const VehiclePoint& reference, const QString& key) {
  NamedBox result;
  result.key = key;
  result.enabled = source.enabled;
  result.box.length = source.length;
  result.box.width = source.width;
  result.box.height = source.height;
  result.box.x = source.center_x - reference.x;
  result.box.y = source.center_y - reference.y;
  result.box.z = source.center_z - reference.z;
  return result;
}

forklift_perception_business::SafetyBox absoluteBox(
    const NamedBox& source, const VehiclePoint& reference,
    const QString& direction) {
  forklift_perception_business::SafetyBox result;
  result.id = (direction + "_" + source.key).toStdString();
  result.enabled = source.enabled;
  result.center_x = source.box.x + reference.x;
  result.center_y = source.box.y + reference.y;
  result.center_z = source.box.z + reference.z;
  result.length = source.box.length;
  result.width = source.box.width;
  result.height = source.box.height;
  return result;
}
#endif
QString nextBoxKey(const QVector<NamedBox>& boxes, const QString& base) {
  int highest = 0;
  for (const auto& item : boxes) {
    if (item.key == base) {
      highest = qMax(highest, 1);
    } else if (item.key.startsWith(base)) {
      bool ok = false;
      const int number = item.key.mid(base.size()).toInt(&ok);
      if (ok && number >= 2) highest = qMax(highest, number);
    }
  }
  return highest == 0 ? base : base + QString::number(highest + 1);
}

bool hasNumericBoxSuffix(const QString& key) {
  int split = key.size();
  while (split > 0 && key.at(split - 1).isDigit()) --split;
  if (split == key.size()) return false;
  bool ok = false;
  return key.mid(split).toInt(&ok) >= 2 && ok;
}

#if 0  // Legacy local YAML archive helpers retained for reference.
bool isProfileDirectoryName(const QString& name) {
  static const QRegularExpression pattern(QStringLiteral("^[A-Za-z0-9][A-Za-z0-9_-]*$"));
  return pattern.match(name).hasMatch();
}

bool copyDirectoryContents(const QString& sourcePath, const QString& destinationPath,
                           QString& error) {
  QDir source(sourcePath);
  if (!source.exists()) return true;
  if (!QDir().mkpath(destinationPath)) {
    error = QStringLiteral("无法创建目录: %1").arg(destinationPath);
    return false;
  }
  const QFileInfoList entries = source.entryInfoList(
      QDir::NoDotAndDotDot | QDir::AllEntries, QDir::DirsFirst);
  for (const QFileInfo& entry : entries) {
    const QString target = QDir(destinationPath).filePath(entry.fileName());
    if (entry.isDir()) {
      if (!copyDirectoryContents(entry.filePath(), target, error)) return false;
      continue;
    }
    if (!entry.isFile() || entry.fileName() == QStringLiteral("perception.yaml")) continue;
    QFile::remove(target);
    if (!QFile::copy(entry.filePath(), target)) {
      error = QStringLiteral("无法复制 %1").arg(entry.filePath());
      return false;
    }
  }
  return true;
}
#endif

QGroupBox* boxGroup(const QString& title, QDoubleSpinBox* fields[6],
                    bool relativeToVehicleReference = false) {
  const QStringList labels = relativeToVehicleReference
      ? QStringList{"长度 (m)", "宽度 (m)", "高度 (m)", "相对基准点 X (m)", "相对基准点 Y (m)", "相对基准点 Z (m)"}
      : QStringList{"长度 (m)", "宽度 (m)", "高度 (m)", "中心 X (m)", "中心 Y (m)", "中心 Z (m)"};
  auto* group = new QGroupBox(title); auto* form = new QFormLayout(group);
  for (int i = 0; i < 6; ++i) form->addRow(labels.at(i), fields[i]);
  return group;
}

QGroupBox* routeBoxGroup(const QString& title, QDoubleSpinBox* fields[6]) {
  const QStringList labels{
      "沿路径长度 (m)", "横向宽度 (m)", "高度 (m)",
      "沿路径偏移 X（兼容字段）(m)", "横向偏移 Y (m)", "垂向偏移 Z (m)"};
  auto* group = new QGroupBox(title);
  auto* form = new QFormLayout(group);
  for (int i = 0; i < 6; ++i) form->addRow(labels.at(i), fields[i]);
  return group;
}

QLabel* headerField(const QString& caption, const QString& value) {
  auto* label = new QLabel(caption + "\n" + value);
  label->setObjectName("headerField");
  return label;
}

QLabel* statusPill(const QString& text) {
  auto* label = new QLabel(QString("●  %1").arg(text));
  label->setObjectName("statusPill");
  return label;
}

QFrame* diagnosticCard(const QString& caption, QLabel** value) {
  auto* card = new QFrame;
  card->setObjectName("diagnosticCard");
  auto* layout = new QVBoxLayout(card);
  layout->setContentsMargins(12, 8, 12, 8);
  layout->setSpacing(3);
  auto* title = new QLabel(caption);
  title->setObjectName("diagnosticCaption");
  *value = new QLabel;
  (*value)->setWordWrap(true);
  layout->addWidget(title);
  layout->addWidget(*value);
  return card;
}
}

MainWindow::MainWindow(const QString& configDirectory,
                       const VehicleModel& vehicleModel,
                       const QString& vehicleModelError,
                       const QString& routeWaypointsTopic,
                       const QString& adminPassword,
                       QWidget* parent)
    : QMainWindow(parent),
      configDirectory_(configDirectory),
      routeWaypointsTopic_(routeWaypointsTopic),
      adminPassword_(adminPassword),
      vehicleModel_(vehicleModel),
      vehicleModelError_(vehicleModelError),
      vehicleModelWarning_(vehicleModelError.isEmpty() ? vehicleModel.geometryWarning() : QString()) {
  localSuiteStore_.setRoot(QDir(QString::fromStdString(
      ros::package::getPath("forklift_perception_console"))).filePath(
          QStringLiteral("config/perception")));
  buildUi();
  setAdministratorMode(false);
  preview_->setVehicleModel(vehicleModel_, vehicleModelError_);
  vehicle_->setText("车辆 ID\n" +
      (vehicleModel_.vehicleId.isEmpty() ? QStringLiteral("未加载")
                                         : vehicleModel_.vehicleId));
  ros_ = new RosTopicAdapter(this);
  connect(ros_, &RosTopicAdapter::operatingConditionChanged, this, [this](const QString& summary, bool fault) {
    conditionStatusLabel_->setText(summary);
    conditionStatusLabel_->setStyleSheet(fault ? QStringLiteral("color:#f25f5c;") : QString());
  });
  connect(ros_, &RosTopicAdapter::taskStateChanged, this,
          &MainWindow::handleTaskStateChanged);
  connect(ros_, &RosTopicAdapter::profileChanged, this, [this](const QString& value) {
    if (mode_ != Training && active_) {
      active_->setText(QStringLiteral("当前参数\n%1").arg(value));
      active_->setToolTip(value);
    }
  });
  connect(ros_, &RosTopicAdapter::indicatorChanged, this, &MainWindow::updateIndicator);
  connect(ros_, &RosTopicAdapter::routeAttributeChanged, this,
          [this](const QString& received, const QString& accepted,
                 const QString& state, bool fault) {
            if (routeAttributeReceived_)
              routeAttributeReceived_->setText(received);
            if (routeAttributeAccepted_)
              routeAttributeAccepted_->setText(accepted);
            if (routeAttributeState_) {
              routeAttributeState_->setText(state);
              routeAttributeState_->setStyleSheet(
                  fault ? QStringLiteral("color:#f25f5c;") : QString());
            }
          });
  connect(ros_, &RosTopicAdapter::effectiveConfigChanged,
          this, &MainWindow::loadEffectiveConfiguration);
  connect(ros_, &RosTopicAdapter::suiteListFinished, this,
          &MainWindow::handleSuiteListFinished);
  connect(ros_, &RosTopicAdapter::suiteLoadFinished, this,
          &MainWindow::handleSuiteLoadFinished);
  connect(ros_, &RosTopicAdapter::applyFinished, this,
          &MainWindow::handleApplyFinished);
  connect(ros_, &RosTopicAdapter::profileCreateFinished, this,
          &MainWindow::handleProfileCreateFinished);
  connect(ros_, &RosTopicAdapter::suiteSaveFinished, this,
          &MainWindow::handleSuiteSaveFinished);
  connect(ros_, &RosTopicAdapter::profileDeleteFinished, this,
          &MainWindow::handleProfileDeleteFinished);
  applyTimeout_ = new QTimer(this);
  applyTimeout_->setSingleShot(true);
  connect(applyTimeout_, &QTimer::timeout, this, [this] {
    if (pendingApplyRequest_ != 0) {
      pendingApplyRequest_ = 0;
      updateEditorPermissions();
      operationResult(QStringLiteral("Business 服务调用超时，草稿已保留"), true);
      return;
    }
    if (pendingRevision_ == 0) return;
    const uint64_t timed_out_revision = pendingRevision_;
    pendingRevision_ = 0;
    updateEditorPermissions();
    operationResult(QStringLiteral("配置回显超时：%1。草稿已保留，不能确认配置已生效")
                .arg(ros_->appliedRevisionSummary(timed_out_revision)), true);
  });
  previewUpdateTimer_ = new QTimer(this);
  previewUpdateTimer_->setSingleShot(true);
  previewUpdateTimer_->setInterval(80);
  connect(previewUpdateTimer_, &QTimer::timeout, this,
          &MainWindow::applyPreviewUpdate);
  resizeUpdateTimer_ = new QTimer(this);
  resizeUpdateTimer_->setSingleShot(true);
  resizeUpdateTimer_->setInterval(40);
  connect(resizeUpdateTimer_, &QTimer::timeout, this,
          &MainWindow::updateResponsiveLayout);
  ros_->start();
  setEditorMode(FollowRuntime);
}

QDoubleSpinBox* MainWindow::makeSpin(double min, double max) {
  auto* spin = new NoWheelDoubleSpinBox;
  spin->setRange(min, max);
  spin->setDecimals(2);
  spin->setSingleStep(0.01);
  spin->setButtonSymbols(QAbstractSpinBox::PlusMinus);
  spin->setSuffix(" m");
  return spin;
}

void MainWindow::buildUi() {
  setWindowTitle("叉车感知控制台");
  setMinimumSize(kMinimumConsoleWidth, kMinimumConsoleHeight);
  setStyleSheet(
      "QMainWindow{background:#10151b;color:#c5d0d8;}"
      "QWidget{font-family:'Microsoft YaHei','Noto Sans CJK SC',sans-serif;font-size:13px;color:#c5d0d8;}"
      // 弹窗显式定义背景与文字，避免系统浅色背景继承浅色字体。
      // Define dialog colors together so inherited text never blends into the system background.
      "QMessageBox,QInputDialog{background-color:#171e26;color:#eef4f7;}"
      "QMessageBox QLabel,QInputDialog QLabel{background-color:transparent;color:#eef4f7;}"
      "QMessageBox QDialogButtonBox,QInputDialog QDialogButtonBox{background-color:#171e26;}"
      "QMessageBox QPushButton,QInputDialog QPushButton{background-color:#304452;color:#ffffff;border:1px solid #8295a5;border-radius:4px;padding:8px 16px;min-height:22px;}"
      "QMessageBox QPushButton:hover,QInputDialog QPushButton:hover{background-color:#3c596a;border-color:#8cffff;}"
      "QMessageBox QPushButton:pressed,QInputDialog QPushButton:pressed{background-color:#1e4c4c;color:#ffffff;border-color:#49d8d4;}"
      "QMessageBox QPushButton:default,QInputDialog QPushButton:default{border:2px solid #49d8d4;}"
      "QMessageBox QPushButton:focus,QInputDialog QPushButton:focus{border-color:#8cffff;}"
      "QMessageBox QPushButton:disabled,QInputDialog QPushButton:disabled{background-color:#252f39;color:#a4b0ba;border-color:#52616e;}"
      "QInputDialog QLineEdit,QInputDialog QPlainTextEdit,QInputDialog QTextEdit,QMessageBox QTextEdit{background-color:#101820;color:#eef4f7;border:1px solid #8295a5;padding:6px;selection-background-color:#286a78;selection-color:#ffffff;}"
      "QInputDialog QLineEdit:focus,QInputDialog QPlainTextEdit:focus,QInputDialog QTextEdit:focus{border-color:#49d8d4;}"
      "QMessageBox QTextEdit QWidget,QInputDialog QPlainTextEdit QWidget,QInputDialog QTextEdit QWidget{background-color:#101820;color:#eef4f7;}"
      "QFrame#panel,QFrame#diagnosticCard,QFrame#drawer{background:#171e26;border:1px solid #303b48;border-radius:5px;}"
      "QLabel#pageTitle{font-size:18px;font-weight:600;color:#eef4f7;}"
      "QLabel#headerField{font-size:12px;color:#91a1ae;border-left:1px solid #354453;padding-left:16px;}"
      "QLabel#statusPill{font-size:12px;color:#9ae6ba;background:#15372e;border-radius:13px;padding:5px 11px;}"
      "QLabel#sectionTitle{font-size:18px;font-weight:600;color:#eef4f7;}"
      "QLabel#muted,QLabel#diagnosticCaption{font-size:12px;color:#91a1ae;}"
      "QFrame#diagnosticCard{background:#1d2630;border-color:#3a4654;}"
      "QGroupBox{border:1px solid #303b48;border-radius:4px;margin-top:10px;padding-top:9px;color:#c5d0d8;}"
      "QGroupBox::title{left:9px;padding:0 4px;color:#91a1ae;}"
      "QPushButton{background:#1d2630;border:1px solid #3a4654;border-radius:4px;padding:8px;color:#c5d0d8;min-height:18px;}"
      "QPushButton:hover{border-color:#49d8d4;background:#243440;}"
      "QPushButton#primary{background:#1e4c4c;border-color:#49d8d4;color:#d9ffff;}"
      "QTabWidget{background:#171e26;}"
      "QTabWidget::pane{border:1px solid #303b48;background:#171e26;border-radius:4px;}"
      "QTabBar{background:#171e26;}"
      "QTabBar::tab{background:#252f39;color:#91a1ae;padding:9px 16px;border:1px solid transparent;border-radius:4px;margin-right:4px;}"
      "QTabBar::tab:hover{background:#21343b;color:#dce8ed;border-color:#303b48;}"
      "QTabBar::tab:selected{background:#24424a;color:#d9ffff;border:1px solid #49d8d4;}"
      "QTabBar::tab:disabled{background:#171e26;color:#657887;border-color:transparent;}"
      "QDoubleSpinBox{background:#101820;border:1px solid #3a4654;color:#dce8ed;border-radius:3px;padding:5px;min-height:19px;}"
      "QDoubleSpinBox:focus{border-color:#49d8d4;}"
      "QDoubleSpinBox#readOnlyTiming{background:#252f39;color:#91a1ae;border-color:#52616e;}"
      "QComboBox{background:#101820;border:1px solid #303b48;color:#dce8ed;border-radius:3px;padding:5px;min-height:19px;}"
      "QComboBox:hover,QComboBox:focus{border-color:#49d8d4;background:#101820;}"
      "QComboBox:disabled{background:#171e26;color:#657887;border-color:#303b48;}"
      "QComboBox::editable{background:#101820;border:0;color:#dce8ed;}"
      "QComboBox::drop-down{background:#101820;border:0;border-left:1px solid #303b48;width:22px;}"
      "QComboBox::down-arrow{image:none;border-left:4px solid transparent;border-right:4px solid transparent;border-top:5px solid #91a1ae;width:0;height:0;}"
      "QComboBox QAbstractItemView,QAbstractItemView{background:#1d2630;color:#c5d0d8;border:1px solid #303b48;selection-background-color:#24424a;selection-color:#d9ffff;outline:0;padding:2px;}"
      "QComboBox QAbstractItemView:focus,QAbstractItemView:focus{background:#1d2630;border:1px solid #303b48;outline:0;}"
      "QComboBox QAbstractItemView::item,QAbstractItemView::item{min-height:24px;padding:4px 8px;background:#1d2630;}"
      "QComboBox QAbstractItemView::item:hover,QAbstractItemView::item:hover{background:#21343b;color:#d9ffff;}"
      "QDoubleSpinBox::up-button,QDoubleSpinBox::down-button{subcontrol-origin:border;width:20px;background:#344554;border-left:1px solid #657887;}"
      "QDoubleSpinBox::up-button{subcontrol-position:top right;}"
      "QDoubleSpinBox::down-button{subcontrol-position:bottom right;}"
      "QDoubleSpinBox::up-button:hover,QDoubleSpinBox::down-button:hover{background:#1e6f78;border-left-color:#8cffff;}"
      "QDoubleSpinBox::up-button:pressed,QDoubleSpinBox::down-button:pressed{background:#49d8d4;}"
      "QCheckBox{color:#c5d0d8;spacing:6px;background:transparent;}"
      "QCheckBox:hover{color:#dce8ed;}"
      "QCheckBox:disabled{color:#657887;}"
      "QCheckBox::indicator{width:15px;height:15px;border:1px solid #303b48;border-radius:2px;background:#101820;}"
      "QCheckBox::indicator:hover{border-color:#49d8d4;background:#101820;}"
      "QCheckBox::indicator:checked{background:#49d8d4;border-color:#49d8d4;}"
      "QCheckBox::indicator:checked:hover{background:#5de4df;border-color:#5de4df;}"
      "QCheckBox::indicator:disabled{background:#171e26;border-color:#303b48;}"
      "QScrollArea,QScrollArea::viewport{border:0;background:#171e26;}"
      "QWidget#operationContent{background:#171e26;}"
      "QScrollArea#operationScroll{background:#171e26;}"
      "QScrollArea#operationScroll QWidget{background:#171e26;}"
      "QWidget#drawerResizeHandle{background:#303b48;}"
      "QWidget#drawerResizeHandle:hover{background:#49d8d4;}");
  root_ = new QWidget;
  auto* rootLayout = new QVBoxLayout(root_);
  rootLayout->setContentsMargins(18, 16, 18, 18);
  rootLayout->setSpacing(12);
  header_ = new QFrame;
  header_->setObjectName("panel");
  headerLayout_ = new QGridLayout(header_);
  headerLayout_->setContentsMargins(22, 7, 22, 7);
  headerLayout_->setHorizontalSpacing(18);
  headerLayout_->setVerticalSpacing(6);
  pageTitle_ = new QLabel("叉车感知控制台");
  pageTitle_->setObjectName("pageTitle");
  vehicle_ = headerField("车辆 ID", "未加载"); active_ = headerField("当前参数", "未加载");
  version_ = headerField("软件版本", readConsoleVersion(
      QString::fromStdString(ros::package::getPath("forklift_perception_console")) + "/VERSION"));
  const QStringList indicatorNames{"防护输入", "点云坐标", "路线", "安全状态", "前方", "后方", "左方", "右方"};
  for (int i = 0; i < 8; ++i) {
    indicators_[i] = statusPill(indicatorNames[i]);
    indicators_[i]->setFixedSize(104, 28);
    indicators_[i]->setProperty("lampName", indicatorNames[i]);
    updateIndicator(i, IndicatorState{});
  }
  rootLayout->addWidget(header_);
  compactNavigation_ = new QFrame;
  compactNavigation_->setObjectName("panel");
  auto* compactNavigationLayout = new QHBoxLayout(compactNavigation_);
  compactNavigationLayout->setContentsMargins(10, 6, 10, 6);
  compactNavigationLayout->setSpacing(8);
  operationDrawerButton_ = new QPushButton("操作");
  parameterDrawerButton_ = new QPushButton("参数");
  compactNavigationLayout->addWidget(operationDrawerButton_);
  compactNavigationLayout->addWidget(parameterDrawerButton_);
  compactNavigationLayout->addStretch();
  compactNavigation_->hide();
  rootLayout->addWidget(compactNavigation_);
  splitter_ = new QSplitter(Qt::Horizontal);
  splitter_->setHandleWidth(12);
  splitter_->setChildrenCollapsible(false);
  splitter_->setStretchFactor(0, 0);
  splitter_->setStretchFactor(1, 1);
  splitter_->setStretchFactor(2, 0);

  leftPanel_ = new QFrame;
  leftPanel_->setObjectName("panel");
  leftPanel_->setMinimumWidth(220);
  auto* leftPanelLayout = new QVBoxLayout(leftPanel_);
  leftPanelLayout->setContentsMargins(0, 0, 0, 0);
  auto* leftScroll = new QScrollArea;
  leftScroll->setObjectName("operationScroll");
  leftScroll->setWidgetResizable(true);
  leftScroll->setFrameShape(QFrame::NoFrame);
  auto* leftContent = new QWidget;
  leftContent->setObjectName("operationContent");
  auto* leftLayout = new QVBoxLayout(leftContent);
  leftLayout->setContentsMargins(18, 16, 18, 16);
  leftLayout->setSpacing(12);
  leftScroll->setWidget(leftContent);
  leftPanelLayout->addWidget(leftScroll);
  auto* currentTitle = new QLabel("当前感知参数"); currentTitle->setObjectName("sectionTitle"); leftLayout->addWidget(currentTitle);
  currentPath_ = new QLabel("参数来源：感知配置管理服务"); currentPath_->setObjectName("muted"); currentPath_->setWordWrap(true); leftLayout->addWidget(currentPath_);
  auto* currentHint = new QLabel("跟随运行模式自动显示三个运行节点已接受的同 revision 参数。编辑模式先选择模板基线，再统一提交。\n减速框为黄色，停车框为红色。"); currentHint->setObjectName("muted"); currentHint->setWordWrap(true); leftLayout->addWidget(currentHint);
  auto* routeAttributeGroup = new QGroupBox("当前路线属性");
  auto* routeAttributeForm = new QFormLayout(routeAttributeGroup);
  routeAttributeReceived_ = new QLabel("等待路线");
  routeAttributeAccepted_ = new QLabel("默认属性");
  routeAttributeState_ = new QLabel("等待路线");
  for (QLabel* label : {routeAttributeReceived_, routeAttributeAccepted_,
                        routeAttributeState_}) {
    label->setObjectName("muted");
    label->setWordWrap(true);
  }
  routeAttributeForm->addRow("读取属性", routeAttributeReceived_);
  routeAttributeForm->addRow("Business 采用", routeAttributeAccepted_);
  routeAttributeForm->addRow("状态", routeAttributeState_);
  taskStateLabel_ = new QLabel(QStringLiteral("未收到车辆状态，禁止编辑运行配置"));
  taskStateLabel_->setWordWrap(true);
  routeAttributeForm->addRow(QStringLiteral("车辆状态 / 编辑权限"), taskStateLabel_);
  leftLayout->addWidget(routeAttributeGroup);
  auto* modeLayout = new QHBoxLayout;
  followModeButton_ = new QPushButton("跟随运行");
  editModeButton_ = new QPushButton("编辑模板");
  trainingModeButton_ = new QPushButton("训练模式");
  followModeButton_->setCheckable(true);
  editModeButton_->setCheckable(true);
  trainingModeButton_->setCheckable(true);
  auto* modeGroup = new QButtonGroup(this);
  modeGroup->setExclusive(true);
  modeGroup->addButton(followModeButton_);
  modeGroup->addButton(editModeButton_);
  modeGroup->addButton(trainingModeButton_);
  modeLayout->addWidget(followModeButton_);
  modeLayout->addWidget(editModeButton_);
  modeLayout->addWidget(trainingModeButton_);
  administratorModeButton_ = new QPushButton("管理员模式");
  administratorModeButton_->setCheckable(true);
  modeLayout->addWidget(administratorModeButton_);
  leftLayout->addLayout(modeLayout);
  connect(followModeButton_, &QPushButton::clicked, this, &MainWindow::enterFollowMode);
  connect(editModeButton_, &QPushButton::clicked, this, &MainWindow::enterEditMode);
  connect(trainingModeButton_, &QPushButton::clicked, this, &MainWindow::enterTrainingMode);
  connect(administratorModeButton_, &QPushButton::clicked,
          this, &MainWindow::toggleAdministratorMode);

  auto* templateGroup = new QGroupBox("编辑基线模板");
  auto* templateLayout = new QVBoxLayout(templateGroup);
  runtimeTemplateSelector_ = new QComboBox;
  runtimeTemplateSelector_->setToolTip("从 Business 管理的正式 Profile 中选择编辑基线");
  loadTemplateButton_ = new QPushButton("载入选中模板");
  templateLayout->addWidget(runtimeTemplateSelector_);
  templateLayout->addWidget(loadTemplateButton_);
  leftLayout->addWidget(templateGroup);
  auto* descriptionGroup = new QGroupBox(QStringLiteral("套件备注"));
  auto* descriptionLayout = new QVBoxLayout(descriptionGroup);
  suiteDescriptionEdit_ = new QTextEdit;
  suiteDescriptionEdit_->setPlaceholderText(QStringLiteral("请输入当前套件备注"));
  suiteDescriptionEdit_->setMinimumHeight(80);
  suiteDescriptionEdit_->setAcceptRichText(false);
  descriptionLayout->addWidget(suiteDescriptionEdit_);
  auto* suiteForm = new QFormLayout;
  suiteNameEdit_ = new QLineEdit;
  suiteKindLabel_ = new QLabel;
  conditionEnabled_ = new QCheckBox(QStringLiteral("自动启用（框体完成并通过校验后）"));
  pickupThreshold_ = makeSpin(0.0, 100.0);
  suiteForm->addRow(QStringLiteral("中文名称"), suiteNameEdit_);
  suiteForm->addRow(QStringLiteral("套件分类"), suiteKindLabel_);
  suiteForm->addRow(conditionEnabled_);
  auto* directionRow = new QHBoxLayout;
  for (const auto& option : QList<QPair<QString, QString>>{{"front", "前"}, {"rear", "后"}, {"left", "左"}, {"right", "右"}}) {
    auto* check = new QCheckBox(option.second);
    conditionDirections_.insert(option.first, check);
    directionRow->addWidget(check);
    connect(check, &QCheckBox::toggled, this, [this] { if (editorReady_ && editorChangesAllowed()) { readConditionEditor(); markDraftDirty(); } });
  }
  suiteForm->addRow(QStringLiteral("实际参与合成方向"), directionRow);
  suiteForm->addRow(QStringLiteral("取货接近距离"), pickupThreshold_);
  descriptionLayout->addLayout(suiteForm);
  connect(suiteNameEdit_, &QLineEdit::textEdited, this, [this] { if (editorReady_ && editorChangesAllowed()) { readConditionEditor(); markDraftDirty(); } });
  connect(conditionEnabled_, &QCheckBox::toggled, this, [this] { if (editorReady_ && editorChangesAllowed()) { readConditionEditor(); markDraftDirty(); } });
  connect(pickupThreshold_, qOverload<double>(&QDoubleSpinBox::valueChanged), this, [this] { if (editorReady_ && editorChangesAllowed()) { readConditionEditor(); markDraftDirty(); } });
  conditionStatusLabel_ = new QLabel(QStringLiteral("工况：等待 Business 状态"));
  conditionStatusLabel_->setWordWrap(true);
  descriptionLayout->addWidget(conditionStatusLabel_);

  leftLayout->addWidget(descriptionGroup);
  connect(suiteDescriptionEdit_, &QTextEdit::textChanged, this, [this] {
    if (draftAvailable_ && editorChangesAllowed()) setDraftDirty(true);
  });
  connect(loadTemplateButton_, &QPushButton::clicked,
          this, &MainWindow::loadSelectedTemplate);

  auto* buttons = new QGridLayout;
  buttons->setHorizontalSpacing(10);
  buttons->setVerticalSpacing(10);
  auto* reload = new QPushButton("刷新生效参数");
  reloadButton_ = reload;
  auto* validate = new QPushButton("校验草稿");
  applyButton_ = new QPushButton("提交到 Business");
  applyButton_->setObjectName("primary");
  saveSuiteButton_ = new QPushButton("保存参数套件");
  saveSuiteButton_->setEnabled(false);
  deleteSuiteButton_ = new QPushButton("删除套件");
  deleteSuiteButton_->setEnabled(false);
  createProfileButton_ = new QPushButton("新建参数套件");
  createProfileButton_->setEnabled(false);
  buttons->addWidget(reload, 0, 0);
  buttons->addWidget(validate, 0, 1);
  buttons->addWidget(applyButton_, 1, 0, 1, 2);
  buttons->addWidget(saveSuiteButton_, 2, 0);
  buttons->addWidget(deleteSuiteButton_, 2, 1);
  buttons->addWidget(createProfileButton_, 3, 0, 1, 2);
  leftLayout->addLayout(buttons);
  draftStatus_ = new QLabel("已保存");
  draftStatus_->setObjectName("muted");
  leftLayout->addWidget(draftStatus_);
  message_ = new QLabel("状态: 等待操作"); message_->setObjectName("muted"); message_->setWordWrap(true); leftLayout->addWidget(message_);
#if 0  // Legacy local Profile archive UI retained for reference.
  auto* archive = new QGroupBox("参数集存档"); auto* archiveLayout = new QVBoxLayout(archive); archiveLayout->setSpacing(8);
  savedProfileSelector_ = new QComboBox; savedProfileSelector_->setToolTip("选择 profiles 中可覆盖的参数集"); archiveLayout->addWidget(savedProfileSelector_);
  auto* saveAs = new QPushButton("另存为新参数集"); replaceSavedProfile_ = new QPushButton("覆盖选中参数集"); archiveLayout->addWidget(saveAs); archiveLayout->addWidget(replaceSavedProfile_); leftLayout->addWidget(archive); leftLayout->addStretch();
  connect(saveAs, &QPushButton::clicked, this, &MainWindow::saveAsProfile); connect(replaceSavedProfile_, &QPushButton::clicked, this, &MainWindow::replaceProfile);
#endif
  leftLayout->addStretch();
  connect(reload,&QPushButton::clicked,this,[this] {
    if (mode_ == Training) {
      operationResult(QStringLiteral("训练模式禁止刷新运行参数；当前仅编辑本地套件"), true);
      return;
    }
    if (mode_ == EditTemplate && draftAvailable_) {
      if (!ensureEditorChangesAllowed()) return;
      const uint64_t editToken = ros_->runtimeEditToken();
      forklift_perception_business::ForkliftPerceptionFilterConfigSnapshot filter;
      forklift_perception_business::Forklift3DProtectionConfigSnapshot protection;
      forklift_perception_business::ForkliftTrajectoryEvaluatorConfigSnapshot evaluator;
      QString error;
      if (!ros_ || !ros_->currentConfig(&filter, &protection, &evaluator, &error)) {
        operationResult(QStringLiteral("读取当前共同生效参数失败：") + error, true);
        return;
      }
      runtimeRevision_ = filter.config_revision;
      runtimeProfileId_ = QString::fromStdString(filter.identity.profile_id);
      runtimeProfileVersion_ = filter.identity.profile_version;
      const auto answer = QMessageBox::question(
          this, QStringLiteral("更新提交基线"),
          QStringLiteral("当前运行 Profile %1 v%2，运行修订 rev %3。保留当前草稿，并将提交基线更新到该 rev？")
              .arg(runtimeProfileId_).arg(runtimeProfileVersion_)
              .arg(static_cast<qulonglong>(runtimeRevision_)),
          QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
      if (answer == QMessageBox::Yes) {
        if (!ensureEditorChangesAllowed(editToken)) return;
        forklift_perception_business::ForkliftPerceptionFilterConfigSnapshot latestFilter;
        forklift_perception_business::Forklift3DProtectionConfigSnapshot latestProtection;
        forklift_perception_business::ForkliftTrajectoryEvaluatorConfigSnapshot latestEvaluator;
        if (!ros_->currentConfig(&latestFilter, &latestProtection, &latestEvaluator, &error) ||
            latestFilter.config_revision != filter.config_revision) {
          operationResult(QStringLiteral("确认期间运行参数再次变化，请重新刷新；草稿和提交基线保持不变"), true);
          return;
        }
        draftBaseRevision_ = filter.config_revision;
        draftBaseStale_ = false;
        draftStatus_->setText(QStringLiteral("草稿基线 rev %1（当前运行 rev %2）")
            .arg(static_cast<qulonglong>(draftBaseRevision_))
            .arg(static_cast<qulonglong>(runtimeRevision_)));
        operationResult(QStringLiteral("已更新草稿提交基线；当前草稿保持不变"));
        updateEditorPermissions();
      } else {
        operationResult(QStringLiteral("已读取运行状态；草稿和提交基线保持不变"));
      }
      return;
    }
    loadEffectiveConfiguration();
    forklift_perception_business::ForkliftPerceptionFilterConfigSnapshot filter;
    forklift_perception_business::Forklift3DProtectionConfigSnapshot protection;
    forklift_perception_business::ForkliftTrajectoryEvaluatorConfigSnapshot evaluator;
    QString error;
    if (!ros_->currentConfig(&filter, &protection, &evaluator, &error)) operationResult(error, true);
    else operationResult(QStringLiteral("已读取当前共同生效参数"));
  }); connect(validate,&QPushButton::clicked,this,&MainWindow::validateProfile);
  connect(applyButton_, &QPushButton::clicked, this, &MainWindow::applyCurrentProfile);
  connect(saveSuiteButton_, &QPushButton::clicked, this, &MainWindow::saveSuite);
  connect(deleteSuiteButton_, &QPushButton::clicked, this, &MainWindow::deleteSuite);
  connect(createProfileButton_, &QPushButton::clicked,
          this, &MainWindow::saveAsNewProfile);
  auto* saveShortcut = new QShortcut(QKeySequence(QStringLiteral("Ctrl+Shift+S")), this);
  connect(saveShortcut, &QShortcut::activated, this, &MainWindow::saveAsNewProfile);
  centerPanel_ = new QFrame;
  centerPanel_->setObjectName("panel");
  centerPanel_->setMinimumWidth(320);
  auto* centerLayout = new QVBoxLayout(centerPanel_);
  centerLayout->setContentsMargins(16, 16, 16, 16);
  centerLayout->setSpacing(12);
  previewToolbarLayout_ = new QGridLayout;
  previewToolbarLayout_->setHorizontalSpacing(8);
  previewToolbarLayout_->setVerticalSpacing(6);
  previewTitle_ = new QLabel("标定点云与感知区域预览");
  previewTitle_->setObjectName("sectionTitle");
  viewModeLabel_ = new QLabel("视图");
  viewModeSelector_ = new QComboBox;
  viewModeSelector_->addItem("俯视 2.5D", "topdown");
  viewModeSelector_->addItem("三维", "3d");
  viewModeSelector_->setToolTip("选择 RViz 视图");
  zoomInButton_ = new QPushButton(QStringLiteral("放大＋"));
  zoomOutButton_ = new QPushButton(QStringLiteral("缩小－"));
  zoomInButton_->setToolTip(QStringLiteral("放大当前视图（1.2 倍）"));
  zoomOutButton_->setToolTip(QStringLiteral("缩小当前视图（受 ±5m 范围限制）"));
  pointSizeLabel_ = new QLabel(QStringLiteral("点云尺寸"));
  pointSizeSpin_ = new NoWheelDoubleSpinBox;
  pointSizeSpin_->setRange(1.0, 20.0);
  pointSizeSpin_->setDecimals(0);
  pointSizeSpin_->setSingleStep(1.0);
  pointSizeSpin_->setValue(2.0);
  pointSizeSpin_->setSuffix(QStringLiteral(" px"));
  pointSizeSpin_->setToolTip(QStringLiteral("设置侵入点云与全量标定点云的显示尺寸"));
  gridVisibleCheck_ = new QCheckBox("网格");
  gridVisibleCheck_->setChecked(true);
  gridVisibleCheck_->setToolTip("显示或隐藏 RViz 参考网格");
  gridResolutionLabel_ = new QLabel("网格分辨率");
  gridResolutionSpin_ = makeSpin(0.01, 10.0);
  gridResolutionSpin_->setDecimals(2);
  gridResolutionSpin_->setSingleStep(0.01);
  gridResolutionSpin_->setButtonSymbols(QAbstractSpinBox::PlusMinus);
  gridResolutionSpin_->setValue(1.0);
  gridResolutionSpin_->setSuffix(" m");
  gridResolutionSpin_->setToolTip("设置网格单元尺寸，步进 0.01 m");
  intrusionCloudCheck_ = new QCheckBox("侵入点云");
  intrusionCloudCheck_->setToolTip(QStringLiteral(
      "按每个区域配置的传感器来源，显示区域内的标定点云；共用显示体素和点数预算"));
  intrusionCloudCheck_->setChecked(true);
  fullCalibrationCloudCheck_ = new QCheckBox("全量标定点云");
  fullCalibrationCloudCheck_->setToolTip(QStringLiteral(
      "显示所有启用雷达的标定云；与侵入点云共用显示体素和点数预算，开启后解除 ±5m 视野限制，关闭后恢复原相机"));
  safetyRegionsCheck_ = new QCheckBox("安全区域");
  safetyRegionsCheck_->setChecked(true);
  routeRegionsCheck_ = new QCheckBox("路线区域");
  routeRegionsCheck_->setChecked(true);
  vehicleReferencesCheck_ = new QCheckBox("基准点");
  vehicleReferencesCheck_->setToolTip("显示车辆前、后、左、右方向基准点");
  const QStringList sensorIds{"main", "top", "left", "right", "bleft", "bright"};
  centerLayout->addLayout(previewToolbarLayout_);
  preview_ = new RvizViewPanel(routeWaypointsTopic_);
  preview_->setMinimumSize(320, 220);
  centerLayout->addWidget(preview_, 1);
  connect(preview_, &RvizViewPanel::routeStatusChanged, this, [this](const QString& status) {
    preview_->setToolTip(QStringLiteral("路线预览：") + status);
  });
  auto* legendLayout = new QHBoxLayout;
  auto* legend = new QLabel("当前参数预览：前、后、左、右感知区域    减速框 黄色    停车框 红色");
  legend->setObjectName("muted");
  legend->setWordWrap(true);
  legendLayout->addWidget(legend, 1);
  legendLayout->addWidget(vehicleReferencesCheck_);
  centerLayout->addLayout(legendLayout);
  connect(intrusionCloudCheck_, &QCheckBox::toggled, preview_,
          &RvizViewPanel::setIntrusionPointCloudVisible);
  connect(fullCalibrationCloudCheck_, &QCheckBox::toggled, preview_,
          &RvizViewPanel::setFullCalibrationPointCloudVisible);
  connect(fullCalibrationCloudCheck_, &QCheckBox::toggled, this, [this](bool enabled) {
    zoomOutButton_->setToolTip(enabled
        ? QStringLiteral("缩小当前视图（全量标定：无 ±5m 限制）")
        : QStringLiteral("缩小当前视图（受 ±5m 范围限制）"));
  });
  connect(preview_, &RvizViewPanel::viewModeChanged, this, [this](const QString& mode) {
    const QSignalBlocker blocker(viewModeSelector_);
    viewModeSelector_->setCurrentIndex(viewModeSelector_->findData(mode));
  });
  connect(safetyRegionsCheck_, &QCheckBox::toggled, preview_,
          &RvizViewPanel::setSafetyRegionsVisible);
  connect(routeRegionsCheck_, &QCheckBox::toggled, preview_,
          &RvizViewPanel::setRouteRegionsVisible);
  connect(gridVisibleCheck_, &QCheckBox::toggled, preview_, &RvizViewPanel::setGridVisible);
  connect(gridResolutionSpin_, qOverload<double>(&QDoubleSpinBox::valueChanged), preview_, &RvizViewPanel::setGridResolution);
  connect(vehicleReferencesCheck_, &QCheckBox::toggled, preview_, &RvizViewPanel::setVehicleReferenceVisible);
  connect(zoomInButton_, &QPushButton::clicked, preview_, &RvizViewPanel::zoomIn);
  connect(zoomOutButton_, &QPushButton::clicked, preview_, &RvizViewPanel::zoomOut);
  connect(pointSizeSpin_, qOverload<double>(&QDoubleSpinBox::valueChanged), preview_, &RvizViewPanel::setPointSize);
  preview_->setPointSize(pointSizeSpin_->value());
  connect(viewModeSelector_, qOverload<int>(&QComboBox::currentIndexChanged), this, [this](int) {
    preview_->setViewMode(viewModeSelector_->currentData().toString());
  });
  rightPanel_ = new QFrame;
  rightPanel_->setObjectName("panel");
  rightPanel_->setMinimumWidth(300);
  auto* rightLayout = new QVBoxLayout(rightPanel_);
  rightLayout->setContentsMargins(16,16,16,16);
  rightLayout->setSpacing(12);
  auto* editorTitle = new QLabel("当前/草稿参数");
  editorTitle->setObjectName("sectionTitle");
  rightLayout->addWidget(editorTitle);
  editorTabs_ = new QTabWidget;

  auto makeNumeric = [](double minimum, double maximum, int decimals,
                        double step, const QString& suffix) {
    auto* spin = new NoWheelDoubleSpinBox;
    spin->setRange(minimum, maximum);
    spin->setDecimals(decimals);
    spin->setSingleStep(step);
    spin->setButtonSymbols(QAbstractSpinBox::PlusMinus);
    spin->setSuffix(suffix);
    return spin;
  };

  auto* filter = new QWidget;
  auto* filterLayout = new QVBoxLayout(filter);
  auto* filterCommon = new QGroupBox("接收与融合");
  auto* filterCommonForm = new QFormLayout(filterCommon);
  filterReceiveTimeoutMs_ = makeNumeric(1, 10000, 0, 10, " ms");
  filterFutureToleranceMs_ = makeNumeric(0, 10000, 0, 10, " ms");
  preserveSourceStamp_ = new QCheckBox("保留输入时间戳");
  fusionRateHz_ = makeNumeric(0.1, 100.0, 1, 0.5, " Hz");
  fusionFreshnessMs_ = makeNumeric(1, 10000, 0, 10, " ms");
  filterCommonForm->addRow("雷达接收超时", filterReceiveTimeoutMs_);
  filterCommonForm->addRow("未来时间容差", filterFutureToleranceMs_);
  filterCommonForm->addRow(preserveSourceStamp_);
  filterCommonForm->addRow("融合频率", fusionRateHz_);
  filterCommonForm->addRow("融合新鲜度", fusionFreshnessMs_);
  filterLayout->addWidget(filterCommon);

  auto* ground = new QGroupBox("多线雷达地面过滤");
  auto* groundForm = new QFormLayout(ground);
  groundFilterEnabled_ = new QCheckBox("启用");
  groundSeedMinX_ = makeNumeric(-100, 100, 2, 0.05, " m");
  groundSeedMaxX_ = makeNumeric(-100, 100, 2, 0.05, " m");
  groundSeedMinY_ = makeNumeric(-100, 100, 2, 0.05, " m");
  groundSeedMaxY_ = makeNumeric(-100, 100, 2, 0.05, " m");
  groundSeedMaxZ_ = makeNumeric(-20, 20, 2, 0.02, " m");
  groundMinSeedPoints_ = makeNumeric(1, 100000, 0, 1, "");
  groundMaxTiltDeg_ = makeNumeric(0, 89, 1, 0.5, " deg");
  groundDistanceThreshold_ = makeNumeric(0.001, 10, 3, 0.005, " m");
  groundRemovalDistance_ = makeNumeric(0.001, 10, 3, 0.005, " m");
  groundMaxIterations_ = makeNumeric(1, 10000, 0, 1, "");
  groundForm->addRow(groundFilterEnabled_);
  groundForm->addRow("种子区 min X", groundSeedMinX_);
  groundForm->addRow("种子区 max X", groundSeedMaxX_);
  groundForm->addRow("种子区 min Y", groundSeedMinY_);
  groundForm->addRow("种子区 max Y", groundSeedMaxY_);
  groundForm->addRow("种子最大 Z", groundSeedMaxZ_);
  groundForm->addRow("最少种子点", groundMinSeedPoints_);
  groundForm->addRow("最大倾角", groundMaxTiltDeg_);
  groundForm->addRow("拟合距离", groundDistanceThreshold_);
  groundForm->addRow("去地距离", groundRemovalDistance_);
  groundForm->addRow("最大迭代", groundMaxIterations_);
  filterLayout->addWidget(ground);

  auto* sensorTabs = new QTabWidget;
  for (const QString& sensorId : sensorIds) {
    SensorEditor controls;
    auto* sensorPage = new QWidget;
    auto* sensorForm = new QFormLayout(sensorPage);
    controls.enabled = new QCheckBox("处理并发布独立点云");
    controls.fusionEnabled = new QCheckBox("参与融合");
    controls.wiring = new QLabel;
    controls.wiring->setWordWrap(true);
    controls.wiring->setObjectName("muted");
    controls.extrinsics = new QLabel;
    controls.extrinsics->setWordWrap(true);
    controls.extrinsics->setObjectName("muted");
    sensorForm->addRow(controls.enabled);
    sensorForm->addRow(controls.fusionEnabled);
    sensorForm->addRow("固定线路", controls.wiring);
    sensorForm->addRow("当前外参", controls.extrinsics);
    if (sensorId == "main" || sensorId == "top") {
      controls.voxelLeaf = makeNumeric(0.001, 2.0, 3, 0.01, " m");
      controls.minimumPoints = makeNumeric(1, 9999, 0, 1, "");
      controls.heightClipEnabled = new QCheckBox("启用高度裁剪");
      controls.heightMin = makeNumeric(-100, 100, 2, 0.05, " m");
      controls.heightMax = makeNumeric(-100, 100, 2, 0.05, " m");
      controls.rangeClipEnabled = new QCheckBox("启用平面范围裁剪");
      controls.rangeMinX = makeNumeric(-500, 500, 2, 0.1, " m");
      controls.rangeMaxX = makeNumeric(-500, 500, 2, 0.1, " m");
      controls.rangeMinY = makeNumeric(-500, 500, 2, 0.1, " m");
      controls.rangeMaxY = makeNumeric(-500, 500, 2, 0.1, " m");
      sensorForm->addRow("体素尺寸", controls.voxelLeaf);
      sensorForm->addRow("体素最少点数", controls.minimumPoints);
      sensorForm->addRow(controls.heightClipEnabled);
      sensorForm->addRow("高度 min", controls.heightMin);
      sensorForm->addRow("高度 max", controls.heightMax);
      sensorForm->addRow(controls.rangeClipEnabled);
      sensorForm->addRow("范围 min X", controls.rangeMinX);
      sensorForm->addRow("范围 max X", controls.rangeMaxX);
      sensorForm->addRow("范围 min Y", controls.rangeMinY);
      sensorForm->addRow("范围 max Y", controls.rangeMaxY);
    }
    sensorEditors_.insert(sensorId, controls);
    sensorTabs->addTab(sensorPage, sensorId);
  }
  filterLayout->addWidget(sensorTabs);
  filterLayout->addStretch();

  auto* body = new QWidget;
  auto* bodyLayout = new QVBoxLayout(body);
  bodyEnabled_ = new QCheckBox("启用 3D 立体感知");
  bodyLayout->addWidget(bodyEnabled_);
  auto* protectionTiming = new QGroupBox("防护时序");
  auto* protectionTimingForm = new QFormLayout(protectionTiming);
  protectionReceiveTimeoutMs_ = makeNumeric(1, 10000, 0, 10, " ms");
  protectionFutureToleranceMs_ = makeNumeric(0, 10000, 0, 10, " ms");
  protectionClearMs_ = makeNumeric(0, 10000, 0, 10, " ms");
  for (auto* field : {protectionReceiveTimeoutMs_, protectionFutureToleranceMs_, protectionClearMs_}) {
    field->setReadOnly(true);
    field->setButtonSymbols(QAbstractSpinBox::NoButtons);
    field->setToolTip(QStringLiteral("只读：由已加载配置提供"));
    field->setObjectName(QStringLiteral("readOnlyTiming"));
  }
  protectionTimingForm->addRow("点云接收超时", protectionReceiveTimeoutMs_);
  protectionTimingForm->addRow("未来时间容差", protectionFutureToleranceMs_);
  protectionTimingForm->addRow("清除保持时间", protectionClearMs_);
  bodyLayout->addWidget(protectionTiming);
  directionTabs_ = new QTabWidget;
  for(const auto& name: QStringList{"前方","后方","左方","右方"})
    directionTabs_->addTab(new QWidget,name);
  bodyLayout->addWidget(directionTabs_);
  rearForkTabs_ = new QTabWidget;
  rearForkTabs_->addTab(new QWidget, "左叉臂");
  rearForkTabs_->addTab(new QWidget, "右叉臂");
  rearForkTabs_->setVisible(false);
  bodyLayout->addWidget(rearForkTabs_);
  auto* groupForm = new QFormLayout;
  actualDirectionEnabled_ = new QCheckBox(QStringLiteral("启用当前方向"));
  regionGroupSelector_ = new QComboBox;
  regionGroupIdEdit_ = new QLineEdit;
  groupForm->addRow(actualDirectionEnabled_);
  groupForm->addRow(QStringLiteral("真实区域组"), regionGroupSelector_);
  groupForm->addRow(QStringLiteral("区域组 ID"), regionGroupIdEdit_);
  auto* groupActions = new QHBoxLayout;
  addGroupButton_ = new QPushButton(QStringLiteral("新增区域组"));
  removeGroupButton_ = new QPushButton(QStringLiteral("删除区域组"));
  groupActions->addWidget(addGroupButton_); groupActions->addWidget(removeGroupButton_);
  groupForm->addRow(groupActions);
  bodyLayout->addLayout(groupForm);
  connect(regionGroupSelector_, qOverload<int>(&QComboBox::currentIndexChanged), this, [this](int) {
    if (!editorReady_) return;
    readEditor();
    selectedGroupId_ = regionGroupSelector_->currentData().toString();
    editorReady_ = false; showCurrentDirection(); editorReady_ = true;
    updateEditorPermissions();
  });
  connect(regionGroupIdEdit_, &QLineEdit::editingFinished, this, [this] {
    if (!editorReady_ || !editorChangesAllowed()) return;
    auto* direction = currentDirectionGroups(); if (!direction) return;
    const QString id = regionGroupIdEdit_->text().trimmed();
    if (id.isEmpty() || id.startsWith("rotation__") || id.contains('/') || id.contains(' ')) { refreshGroupSelector(); return; }
    for (const auto& group : direction->groups) if (group.id == id && id != selectedGroupId_) { refreshGroupSelector(); return; }
    for (auto& group : direction->groups) if (group.id == selectedGroupId_) { group.id = id; break; }
    selectedGroupId_ = id; refreshGroupSelector(); markDraftDirty();
  });
  connect(addGroupButton_, &QPushButton::clicked, this, [this] {
    if (!editorChangesAllowed() || !draftAvailable_) return;
    readEditor(); auto* direction = currentDirectionGroups(); if (!direction) return;
    QString id; int index = 1;
    do { id = QStringLiteral("group_%1").arg(index++); } while (std::any_of(direction->groups.begin(), direction->groups.end(), [&id](const RegionGroup& g) { return g.id == id; }));
    RegionGroup group; group.id = id; direction->groups.append(group); selectedGroupId_ = id;
    editorReady_ = false; showCurrentDirection(); editorReady_ = true; markDraftDirty(); schedulePreviewUpdate();
  });
  connect(removeGroupButton_, &QPushButton::clicked, this, [this] {
    if (!editorChangesAllowed() || !draftAvailable_ || selectedGroupId_.startsWith("rotation__")) return;
    readEditor(); auto* direction = currentDirectionGroups(); if (!direction) return;
    for (int index = 0; index < direction->groups.size(); ++index) if (direction->groups[index].id == selectedGroupId_) { direction->groups.remove(index); break; }
    selectedGroupId_.clear(); editorReady_ = false; showCurrentDirection(); editorReady_ = true; markDraftDirty(); schedulePreviewUpdate();
  });
  auto* referenceGroup = new QGroupBox("当前方向基准点（base_link）");
  auto* referenceForm = new QFormLayout(referenceGroup);
  referencePoint_[0] = makeNumeric(-100.0, 100.0, 3, 0.01, " m");
  referencePoint_[1] = makeNumeric(-100.0, 100.0, 3, 0.01, " m");
  referencePoint_[2] = makeNumeric(-100.0, 100.0, 3, 0.01, " m");
  referenceForm->addRow("基准点偏移 X", referencePoint_[0]);
  referenceForm->addRow("基准点偏移 Y", referencePoint_[1]);
  referenceForm->addRow("基准点偏移 Z", referencePoint_[2]);
  effectiveReferencePointLabel_ = new QLabel;
  effectiveReferencePointLabel_->setObjectName("muted");
  referenceForm->addRow("生效基准点", effectiveReferencePointLabel_);
  bodyLayout->addWidget(referenceGroup);
  auto* safetyLayout = new QGroupBox("安全框布局");
  auto* safetyLayoutForm = new QFormLayout(safetyLayout);
  auto* safetyLayoutMode = new QComboBox;
  safetyLayoutMode->addItem("平行紧贴式", "parallel_touching");
  safetyLayoutMode->setToolTip("schema-2 安全框仅支持平行紧贴式布局");
  safetyLayoutForm->addRow("当前布局", safetyLayoutMode);
  bodyLayout->addWidget(safetyLayout);
  directionToggle_ = new QCheckBox("启用当前方向");
  bodyLayout->addWidget(directionToggle_);
  auto* sources = new QGroupBox("参与检测的点云");
  auto* sourcesLayout = new QGridLayout(sources);
  const QList<QPair<QString, QString>> sourceOptions{{"fused", "融合点云"},
      {"main", "主雷达"}, {"top", "顶部雷达"}, {"left", "左侧雷达"},
      {"right", "右侧雷达"}, {"bleft", "左后雷达"}, {"bright", "右后雷达"}};
  for (int index = 0; index < sourceOptions.size(); ++index) {
    auto* check = new QCheckBox(sourceOptions[index].second);
    cloudSourceChecks_.insert(sourceOptions[index].first, check);
    sourcesLayout->addWidget(check, index / 2, index % 2);
  }
  rearSourceGroup_ = new QButtonGroup(this);
  rearSourceGroup_->setExclusive(false);
  for (auto* check : cloudSourceChecks_) rearSourceGroup_->addButton(check);
  bodyLayout->addWidget(sources);
  for(int i=0;i<6;++i){decel_[i]=makeSpin(i<3?0.01:-20,i<3?100:20);stop_[i]=makeSpin(i<3?0.01:-20,i<3?100:20);}
  auto* decelControls = new QHBoxLayout; decelControls->addWidget(new QLabel("减速框")); decelBoxSelector_ = new QComboBox; decelControls->addWidget(decelBoxSelector_, 1); auto* addDecel = new QPushButton("新增"); removeDecelBox_ = new QPushButton("删除"); decelControls->addWidget(addDecel); decelControls->addWidget(removeDecelBox_); bodyLayout->addLayout(decelControls); decelBoxEnabled_ = new QCheckBox("启用当前减速框（黄色）"); bodyLayout->addWidget(decelBoxEnabled_); bodyLayout->addWidget(boxGroup("减速框参数",decel_,true)); decelSpeed_ = makeNumeric(0.0, 100.0, 2, 0.1, " km/h"); auto* speedForm = new QFormLayout; speedForm->addRow("建议速度", decelSpeed_); bodyLayout->addLayout(speedForm); auto* stopControls = new QHBoxLayout; stopControls->addWidget(new QLabel("停车框")); stopBoxSelector_ = new QComboBox; stopControls->addWidget(stopBoxSelector_, 1); auto* addStop = new QPushButton("新增"); removeStopBox_ = new QPushButton("删除"); stopControls->addWidget(addStop); stopControls->addWidget(removeStopBox_); bodyLayout->addLayout(stopControls); stopBoxEnabled_ = new QCheckBox("启用当前停车框（红色）"); bodyLayout->addWidget(stopBoxEnabled_); bodyLayout->addWidget(boxGroup("停车框参数",stop_,true)); bodyLayout->addStretch(); connect(directionTabs_,&QTabWidget::currentChanged,this,&MainWindow::changeDirection); connect(rearForkTabs_,&QTabWidget::currentChanged,this,&MainWindow::changeRearFork); connect(addDecel,&QPushButton::clicked,this,&MainWindow::addDecelBox); connect(addStop,&QPushButton::clicked,this,&MainWindow::addStopBox); connect(removeDecelBox_,&QPushButton::clicked,this,&MainWindow::removeDecelBox); connect(removeStopBox_,&QPushButton::clicked,this,&MainWindow::removeStopBox);
  addDecelBoxButton_ = addDecel;
  addStopBoxButton_ = addStop;
  const auto previewEditorChange = [this] {
    if (!editorReady_ || !editorChangesAllowed()) return;
    // 参数立即进入草稿，RViz 仍延迟刷新；任务锁不会吞掉最后一次输入。
    // Capture edits immediately; only rendering is debounced across task locks.
    readEditor();
    readFilterEditor();
    markDraftDirty();
    schedulePreviewUpdate();
  };
  connect(bodyEnabled_, &QCheckBox::toggled, this, previewEditorChange);
  connect(directionToggle_, &QCheckBox::toggled, this, previewEditorChange);
  connect(actualDirectionEnabled_, &QCheckBox::toggled, this, previewEditorChange);
  for (auto* field : referencePoint_) {
    connect(field, qOverload<double>(&QDoubleSpinBox::valueChanged), this,
            previewEditorChange);
  }
  for (auto* check : cloudSourceChecks_) {
    connect(check, &QCheckBox::toggled, this, previewEditorChange);
  }
  connect(decelBoxEnabled_, &QCheckBox::toggled, this, previewEditorChange);
  connect(stopBoxEnabled_, &QCheckBox::toggled, this, previewEditorChange);
  connect(decelBoxSelector_, qOverload<int>(&QComboBox::currentIndexChanged), this, [this](int) {
    if (!editorReady_) return;
    readEditor();
    selectedDecelKey_ = decelBoxSelector_->currentData().toString();
    selectCurrentBoxes();
  });
  connect(stopBoxSelector_, qOverload<int>(&QComboBox::currentIndexChanged), this, [this](int) {
    if (!editorReady_) return;
    readEditor();
    selectedStopKey_ = stopBoxSelector_->currentData().toString();
    selectCurrentBoxes();
  });
  for (auto* field : decel_) connect(field, qOverload<double>(&QDoubleSpinBox::valueChanged), this, previewEditorChange);
  connect(decelSpeed_, qOverload<double>(&QDoubleSpinBox::valueChanged), this, previewEditorChange);
  for (auto* field : stop_) connect(field, qOverload<double>(&QDoubleSpinBox::valueChanged), this, previewEditorChange);
  auto* route = new QWidget;
  auto* routeLayout = new QVBoxLayout(route);
  routeEnabled_ = new QCheckBox("启用路线工作感知");
  routeLayout->addWidget(routeEnabled_);
  auto* routeTiming = new QGroupBox("路线避障时序");
  auto* routeTimingForm = new QFormLayout(routeTiming);
  // 只读回显覆盖 uint32 快照范围，避免将配置值截断到 200ms。
  // Display the full uint32 snapshot range without clamping configuration values.
  routeInputTimeoutMs_ = makeNumeric(0, 4294967295.0, 0, 10, " ms");
  routeFutureToleranceMs_ = makeNumeric(0, 10000, 0, 10, " ms");
  routeClearMs_ = makeNumeric(0, 10000, 0, 10, " ms");
  for (auto* field : {routeInputTimeoutMs_, routeFutureToleranceMs_, routeClearMs_}) {
    field->setReadOnly(true);
    field->setButtonSymbols(QAbstractSpinBox::NoButtons);
    field->setToolTip(QStringLiteral("只读：由已加载配置提供"));
    field->setObjectName(QStringLiteral("readOnlyTiming"));
  }
  routeTimingForm->addRow("目标输入超时", routeInputTimeoutMs_);
  routeTimingForm->addRow("未来时间容差", routeFutureToleranceMs_);
  routeTimingForm->addRow("状态清除保持", routeClearMs_);
  routeLayout->addWidget(routeTiming);
  auto* routeForm = new QFormLayout;
  startOffset_ = makeSpin(0, 200);
  totalLength_ = makeSpin(0, 300);
  totalLength_->setReadOnly(true);
  totalLength_->setButtonSymbols(QAbstractSpinBox::NoButtons);
  routeForm->addRow("base_link 路线起始偏移", startOffset_);
  routeForm->addRow("总长度（自动计算）", totalLength_);
  routeLayout->addLayout(routeForm);
  for (int i = 0; i < 6; ++i) {
    routeDecel_[i] = makeSpin(i < 3 ? 0.01 : -20, i < 3 ? 200 : 20);
    routeStop_[i] = makeSpin(i < 3 ? 0.01 : -20, i < 3 ? 200 : 20);
    if (i == X) {
      routeDecel_[i]->setReadOnly(true);
      routeStop_[i]->setReadOnly(true);
      routeDecel_[i]->setButtonSymbols(QAbstractSpinBox::NoButtons);
      routeStop_[i]->setButtonSymbols(QAbstractSpinBox::NoButtons);
      routeDecel_[i]->setValue(0.0);
      routeStop_[i]->setValue(0.0);
    }
  }
  routeLayout->addWidget(routeBoxGroup("沿路线减速区（黄色）", routeDecel_));
  routeLayout->addWidget(routeBoxGroup("沿路线停车区（红色）", routeStop_));
  routeLayout->addStretch();
  connect(routeEnabled_, &QCheckBox::toggled, this, previewEditorChange);
  connect(startOffset_, qOverload<double>(&QDoubleSpinBox::valueChanged),
          this, previewEditorChange);
  for (auto* field : routeDecel_) {
    connect(field, qOverload<double>(&QDoubleSpinBox::valueChanged),
            this, &MainWindow::updateTotalLength);
    connect(field, qOverload<double>(&QDoubleSpinBox::valueChanged),
            this, previewEditorChange);
  }
  for (auto* field : routeStop_) {
    connect(field, qOverload<double>(&QDoubleSpinBox::valueChanged),
            this, &MainWindow::updateTotalLength);
    connect(field, qOverload<double>(&QDoubleSpinBox::valueChanged),
            this, previewEditorChange);
  }
  filterEditorPage_ = filter;
  filterEditorTabIndex_ = 0;
  editorTabs_->addTab(filterEditorPage_,"雷达过滤");
  editorTabs_->addTab(body,"3D 防护");
  editorTabs_->addTab(route,"路线工作感知");
  for (auto* check : editorTabs_->findChildren<QCheckBox*>())
    connect(check, &QCheckBox::toggled, this, previewEditorChange);
  for (auto* spin : editorTabs_->findChildren<QDoubleSpinBox*>())
    connect(spin, qOverload<double>(&QDoubleSpinBox::valueChanged),
            this, previewEditorChange);
  for (auto* combo : editorTabs_->findChildren<QComboBox*>())
    connect(combo, qOverload<int>(&QComboBox::currentIndexChanged),
            this, previewEditorChange);
  auto* editorScroll = new QScrollArea;
  editorScroll->setWidgetResizable(true);
  editorScroll->setWidget(editorTabs_);
  rightLayout->addWidget(editorScroll, 1);

  splitter_->addWidget(leftPanel_);
  splitter_->addWidget(centerPanel_);
  splitter_->addWidget(rightPanel_);
  connect(splitter_, &QSplitter::splitterMoved, this,
          [this](int, int) { updateSplitterRatios(); });
  rootLayout->addWidget(splitter_, 1);

  drawer_ = new QFrame(root_);
  drawer_->setObjectName("drawer");
  drawerLayout_ = new QGridLayout(drawer_);
  drawerLayout_->setContentsMargins(16, 12, 16, 16);
  drawerLayout_->setHorizontalSpacing(8);
  drawerLayout_->setVerticalSpacing(10);
  drawerTitle_ = new QLabel;
  drawerTitle_->setObjectName("sectionTitle");
  drawerCloseButton_ = new QPushButton("关闭");
  drawerLayout_->addWidget(drawerTitle_, 0, 0);
  drawerLayout_->addWidget(drawerCloseButton_, 0, 1, Qt::AlignRight);
  drawerResizeHandle_ = new DrawerResizeHandle(
      [this](int delta) { resizeActiveDrawerBy(delta); }, drawer_);
  drawerResizeHandle_->hide();
  drawer_->hide();

  connect(operationDrawerButton_, &QPushButton::clicked, this, [this] {
    showDrawer(leftPanel_, QStringLiteral("操作"), true);
  });
  connect(parameterDrawerButton_, &QPushButton::clicked, this, [this] {
    showDrawer(rightPanel_, QStringLiteral("当前/草稿参数"), false);
  });
  connect(drawerCloseButton_, &QPushButton::clicked, this, &MainWindow::closeDrawer);

  auto* fullScreenShortcut = new QShortcut(QKeySequence(Qt::Key_F11), this);
  fullScreenShortcut->setContext(Qt::WindowShortcut);
  connect(fullScreenShortcut, &QShortcut::activated, this, &MainWindow::toggleFullScreen);
  auto* exitFullScreenShortcut = new QShortcut(QKeySequence(Qt::Key_Escape), this);
  exitFullScreenShortcut->setContext(Qt::WindowShortcut);
  connect(exitFullScreenShortcut, &QShortcut::activated, this, [this] {
    if (isFullScreen()) showMaximized();
  });

  setCentralWidget(root_);
  updateResponsiveLayout();
}

void MainWindow::resizeEvent(QResizeEvent* event) {
  QMainWindow::resizeEvent(event);
  if (resizeUpdateTimer_) {
    resizeUpdateTimer_->start();
  } else {
    updateResponsiveLayout();
  }
}

void MainWindow::schedulePreviewUpdate() {
  if (!previewUpdateTimer_ || !editorReady_) return;
  previewUpdateTimer_->start();
}

void MainWindow::applyPreviewUpdate() {
  if (!editorReady_ || !draftAvailable_) return;
  readEditor();
  if (preview_) {
    preview_->setBodyZones(profile_);
    preview_->setRouteProfile(profile_);
  }
}

void MainWindow::updateResponsiveLayout() {
  if (!root_ || !splitter_) return;
  const bool compact = consoleLayoutModeForSize(width(), height()) ==
      ConsoleLayoutMode::Compact;
  setCompactLayout(compact);
  rebuildHeaderLayout(compact);
  rebuildPreviewToolbar(compact);

  if (!compact && (initialSplitterSizing_ ||
                   lastSplitterWidth_ != splitter_->width())) {
    resizeSplitterProportionally();
  }
  updateDrawerGeometry();
}

void MainWindow::setCompactLayout(bool compact) {
  if (compactLayout_ == compact) return;

  if (compact) {
    updateSplitterRatios();
    compactLayout_ = true;
    closeDrawer();
    leftPanel_->hide();
    rightPanel_->hide();
    compactNavigation_->show();
    splitter_->setSizes({0, qMax(1, splitter_->width()), 0});
    return;
  }

  closeDrawer();
  compactLayout_ = false;
  restorePanelToSplitter(leftPanel_);
  restorePanelToSplitter(rightPanel_);
  leftPanel_->show();
  rightPanel_->show();
  compactNavigation_->hide();
  lastSplitterWidth_ = 0;
}

void MainWindow::updateSplitterRatios() {
  if (compactLayout_ || updatingSplitterSizes_ || !splitter_) return;
  const QList<int> sizes = splitter_->sizes();
  const int total = sizes.value(0) + sizes.value(1) + sizes.value(2);
  if (total <= 0) return;
  leftPanelRatio_ = static_cast<double>(sizes.value(0)) / total;
  rightPanelRatio_ = static_cast<double>(sizes.value(2)) / total;
  lastSplitterWidth_ = splitter_->width();
  initialSplitterSizing_ = false;
}

void MainWindow::resizeSplitterProportionally() {
  if (compactLayout_ || updatingSplitterSizes_ || !splitter_) return;
  const int totalWidth = splitter_->width();
  if (totalWidth <= 0) return;
  const SplitterSizes sizes = proportionalSplitterSizes(
      totalWidth, leftPanelRatio_, rightPanelRatio_, 220, 320, 300);
  updatingSplitterSizes_ = true;
  splitter_->setSizes({sizes.left, sizes.center, sizes.right});
  updatingSplitterSizes_ = false;
  lastSplitterWidth_ = splitter_->width();
  initialSplitterSizing_ = false;
}

void MainWindow::rebuildHeaderLayout(bool compact) {
  while (QLayoutItem* item = headerLayout_->takeAt(0)) delete item;
  for (int column = 0; column < 8; ++column) headerLayout_->setColumnStretch(column, 0);
  headerLayout_->setContentsMargins(12, 7, 12, 7);
  headerLayout_->setHorizontalSpacing(6);
  headerLayout_->addWidget(pageTitle_, 0, 0, 1, 2);
  headerLayout_->addWidget(vehicle_, 0, 2, 1, 2);
  headerLayout_->addWidget(version_, 0, 4, 1, 1);
  headerLayout_->addWidget(active_, 0, 5, 1, 3);
  active_->setMinimumWidth(0);
  active_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
  for (int i = 0; i < 8; ++i) {
    headerLayout_->addWidget(indicators_[i], compact ? 1 + i / 4 : 1,
        compact ? (i % 4) * 2 : i, 1, compact ? 2 : 1);
  }
}

void MainWindow::rebuildPreviewToolbar(bool compact) {
  while (QLayoutItem* item = previewToolbarLayout_->takeAt(0)) delete item;
  for (int column = 0; column < 12; ++column)
    previewToolbarLayout_->setColumnStretch(column, 0);

  // 缩放按钮与视图选择保持同一行，显示开关单独排列。 / Keep zoom controls beside view selection.
  previewToolbarLayout_->addWidget(previewTitle_, 0, 0, 1, 5);
  previewToolbarLayout_->addWidget(viewModeLabel_, 1, 0);
  previewToolbarLayout_->addWidget(viewModeSelector_, 1, 1);
  previewToolbarLayout_->addWidget(zoomInButton_, 1, 2);
  previewToolbarLayout_->addWidget(zoomOutButton_, 1, 3);
  previewToolbarLayout_->addWidget(pointSizeLabel_, 1, 4);
  previewToolbarLayout_->addWidget(pointSizeSpin_, 1, 5);
  previewToolbarLayout_->setColumnStretch(6, 1);
  previewToolbarLayout_->addWidget(gridVisibleCheck_, 2, 0);
  previewToolbarLayout_->addWidget(gridResolutionLabel_, 2, 1);
  previewToolbarLayout_->addWidget(gridResolutionSpin_, 2, 2);
  if (!compact) {
    previewToolbarLayout_->addWidget(intrusionCloudCheck_, 2, 3);
    previewToolbarLayout_->addWidget(safetyRegionsCheck_, 2, 4);
    previewToolbarLayout_->addWidget(routeRegionsCheck_, 2, 5);
    previewToolbarLayout_->addWidget(fullCalibrationCloudCheck_, 3, 0, 1, 3);
  } else {
    previewToolbarLayout_->addWidget(intrusionCloudCheck_, 3, 0, 1, 2);
    previewToolbarLayout_->addWidget(safetyRegionsCheck_, 3, 2);
    previewToolbarLayout_->addWidget(routeRegionsCheck_, 3, 3, 1, 2);
    previewToolbarLayout_->addWidget(fullCalibrationCloudCheck_, 4, 0, 1, 3);
  }
}

void MainWindow::showDrawer(QWidget* panel, const QString& title, bool leftAligned) {
  if (!compactLayout_ || !panel) return;
  if (activeDrawerPanel_ == panel) {
    closeDrawer();
    return;
  }

  closeDrawer();
  activeDrawerPanel_ = panel;
  drawerLeftAligned_ = leftAligned;
  drawerWidth_ = 0;
  drawerMinimumWidth_ = leftAligned ? kOperationDrawerMinimumWidth
                                    : kParameterDrawerMinimumWidth;
  drawerMaximumWidth_ = 0;
  static_cast<DrawerResizeHandle*>(drawerResizeHandle_)->setLeftEdge(!leftAligned);
  panel->setParent(drawer_);
  drawerLayout_->addWidget(panel, 1, 0, 1, 2);
  drawerTitle_->setText(title);
  drawer_->show();
  panel->show();
  updateDrawerGeometry();
  drawerResizeHandle_->show();
  drawer_->raise();
  drawerResizeHandle_->raise();
}

void MainWindow::closeDrawer() {
  if (activeDrawerPanel_) {
    drawerLayout_->removeWidget(activeDrawerPanel_);
    restorePanelToSplitter(activeDrawerPanel_);
    if (compactLayout_) activeDrawerPanel_->hide();
    activeDrawerPanel_ = nullptr;
  }
  if (drawerResizeHandle_) drawerResizeHandle_->hide();
  if (drawer_) drawer_->hide();
  drawerWidth_ = 0;
  drawerMinimumWidth_ = 0;
  drawerMaximumWidth_ = 0;
}

void MainWindow::restorePanelToSplitter(QWidget* panel) {
  if (!panel || splitter_->indexOf(panel) >= 0) return;
  const int position = panel == leftPanel_ ? 0 : splitter_->count();
  splitter_->insertWidget(position, panel);
}

void MainWindow::updateDrawerGeometry() {
  if (!drawer_ || !drawer_->isVisible() || !root_) return;
  const int contentLeft = 18;
  const int availableWidth = qMax(1, root_->width() - contentLeft * 2);
  const int defaultWidth = defaultDrawerWidthForAvailableWidth(availableWidth);
  if (drawerMinimumWidth_ <= 0) {
    drawerMinimumWidth_ = drawerLeftAligned_ ? kOperationDrawerMinimumWidth
                                              : kParameterDrawerMinimumWidth;
  }
  drawerMaximumWidth_ = qMax(drawerMinimumWidth_, defaultWidth);
  if (drawerWidth_ <= 0) drawerWidth_ = drawerMaximumWidth_;
  drawerWidth_ = constrainDrawerWidth(
      drawerWidth_, drawerMaximumWidth_, drawerMinimumWidth_);
  const int top = qMax(0, compactNavigation_->geometry().bottom() + 1);
  const int height = qMax(1, root_->height() - top - 18);
  const int left = drawerLeftAligned_
      ? contentLeft
      : root_->width() - contentLeft - drawerWidth_;
  drawer_->setGeometry(left, top, drawerWidth_, height);
  if (drawerResizeHandle_) {
    drawerResizeHandle_->setGeometry(
        drawerLeftAligned_ ? drawer_->width() - drawerResizeHandle_->width() : 0,
        0, drawerResizeHandle_->width(), drawer_->height());
    drawerResizeHandle_->show();
    drawerResizeHandle_->raise();
  }
}

void MainWindow::resizeActiveDrawerBy(int delta) {
  if (!compactLayout_ || !activeDrawerPanel_ || delta == 0) return;
  if (drawerWidth_ <= 0) updateDrawerGeometry();
  drawerWidth_ = constrainDrawerWidth(
      drawerWidth_ + delta, drawerMaximumWidth_, drawerMinimumWidth_);
  updateDrawerGeometry();
}

void MainWindow::toggleFullScreen() {
  if (isFullScreen()) {
    showMaximized();
  } else {
    showFullScreen();
  }
}

#if 0  // Legacy local current/perception.yaml storage retained for reference.
void MainWindow::ensureConfigDirectories(){
  if(directory_.trimmed().isEmpty() || !QDir().mkpath(directory_)) { directoryError_="无法创建配置根目录: "+directory_; return; }
  if(!QDir().mkpath(currentDirectory_)) {
    directoryError_="无法创建当前参数目录: "+currentDirectory_;
    return;
  }
  if(!QDir().mkpath(profilesDirectory_)) directoryError_="无法创建参数集目录: "+profilesDirectory_;
}
#endif

#if 0  // Legacy in-window snapshot conversion helpers retained for reference.
VehiclePoint MainWindow::directionReference(const QString& direction) const {
  if (direction == "front")
    return vehicleModel_.referencePoint(VehicleReference::Front);
  if (direction == "rear")
    return vehicleModel_.referencePoint(VehicleReference::Rear);
  if (direction == "left")
    return vehicleModel_.referencePoint(VehicleReference::Left);
  return vehicleModel_.referencePoint(VehicleReference::Right);
}

ZoneConfig* MainWindow::zoneForName(const QString& direction) {
  if (direction == "front") return &profile_.front;
  if (direction == "rear") return &profile_.rearLeftFork;
  if (direction == "left") return &profile_.left;
  if (direction == "right") return &profile_.right;
  return nullptr;
}
#endif

void MainWindow::profileFromProtection(
    const forklift_perception_business::Forklift3DProtectionConfigSnapshot& protection) {
  QString warning;
  profile_ = protectionProfileFromSnapshot(protection, vehicleModel_, &warning);
  if (!warning.isEmpty()) {
    QTimer::singleShot(0, this, [this, warning] { message(warning); });
  }
}

void MainWindow::protectionFromProfile() {
  applyProfileToProtectionSnapshot(profile_, vehicleModel_, &draftProtection_);
}

void MainWindow::evaluatorFromProfile() {
  applyProfileToEvaluatorSnapshot(profile_, &draftEvaluator_);
}

void MainWindow::displaySnapshots(
    const forklift_perception_business::ForkliftPerceptionFilterConfigSnapshot& filter,
    const forklift_perception_business::Forklift3DProtectionConfigSnapshot& protection,
    const forklift_perception_business::ForkliftTrajectoryEvaluatorConfigSnapshot& evaluator,
    bool runtime) {
  // 实际标定话题来自运行快照；编辑草稿只改变区域预览。
  // Live snapshots select physical calibration topics; drafts only change preview regions.
  if (runtime && preview_)
    preview_->setRuntimePointCloudConfig(filter, protection, evaluator);
  editorReady_ = false;
  draftFilter_ = filter;
  draftProtection_ = protection;
  draftEvaluator_ = evaluator;
  draftAvailable_ = true;
  if (runtime) {
    runtimeRevision_ = filter.config_revision;
    draftBaseRevision_ = runtimeRevision_;
    draftBaseStale_ = false;
  }
  profileFromProtection(protection);
  applyEvaluatorSnapshotToProfile(evaluator, &profile_);
  selectedGroupId_.clear();
  refreshConditionEditor();
  refreshFilterEditor();
  refreshEditor();
  updateEditorPermissions();
  if (runtime) {
    active_->setText(QStringLiteral("当前参数\n%1 v%2 · rev %3")
        .arg(QString::fromStdString(filter.identity.profile_id))
        .arg(static_cast<uint>(filter.identity.profile_version))
        .arg(static_cast<qulonglong>(filter.config_revision)));
  }
}

void MainWindow::loadEffectiveConfiguration() {
  if (mode_ == Training) return;
  if (!ros_) return;
  forklift_perception_business::ForkliftPerceptionFilterConfigSnapshot filter;
  forklift_perception_business::Forklift3DProtectionConfigSnapshot protection;
  forklift_perception_business::ForkliftTrajectoryEvaluatorConfigSnapshot evaluator;
  QString error;
  if (!ros_->currentConfig(&filter, &protection, &evaluator, &error)) {
    message("读取当前生效参数失败: " + error, true);
    return;
  }
  // 编辑期间也刷新真实输入与超时，同时保留草稿几何和提交基线。
  // Refresh live inputs and timeouts during editing without replacing draft geometry or its baseline.
  if (preview_) preview_->setRuntimePointCloudConfig(filter, protection, evaluator);
  runtimeRevision_ = filter.config_revision;
  runtimeProfileId_ = QString::fromStdString(filter.identity.profile_id);
  runtimeProfileVersion_ = filter.identity.profile_version;
  if (mode_ == EditTemplate && active_) {
    active_->setText(QStringLiteral("运行参数\n%1 v%2 · rev %3")
        .arg(runtimeProfileId_).arg(runtimeProfileVersion_)
        .arg(static_cast<qulonglong>(runtimeRevision_)));
  }
  const bool applied = pendingRevision_ != 0 &&
      filter.config_revision == pendingRevision_;
  if (applied) {
    if (applyTimeout_) applyTimeout_->stop();
    draftBaseRevision_ = filter.config_revision;
    draftBaseStale_ = false;
    pendingRevision_ = 0;
    updateEditorPermissions();
  }
  if (applied) operationResult(QStringLiteral("提交成功，三个运行节点已共同应用运行修订 rev %1").arg(filter.config_revision));
  if (mode_ == FollowRuntime) {
    displaySnapshots(filter, protection, evaluator, true);
    message(QStringLiteral("%1三个运行节点共同生效的 %2 v%3 · rev %4")
        .arg(applied ? QStringLiteral("提交成功，已显示")
                     : QStringLiteral("已显示"))
        .arg(QString::fromStdString(filter.identity.profile_id))
        .arg(static_cast<uint>(filter.identity.profile_version))
        .arg(static_cast<qulonglong>(filter.config_revision)));
  } else if (applied) {
    message(QStringLiteral("Filter、Protection 与 Evaluator 已共同应用 revision %1")
        .arg(static_cast<qulonglong>(filter.config_revision)));
  } else {
    if (mode_ == EditTemplate && draftAvailable_ &&
        runtimeRevision_ != draftBaseRevision_) {
      draftBaseStale_ = true;
      draftStatus_->setText(QStringLiteral("草稿基线 rev %1 已过期；当前运行 rev %2")
          .arg(static_cast<qulonglong>(draftBaseRevision_))
          .arg(static_cast<qulonglong>(runtimeRevision_)));
    }
    message(QStringLiteral("运行参数已切换到 rev %1；编辑草稿保持不变，请刷新并确认新的提交基线")
        .arg(static_cast<qulonglong>(filter.config_revision)));
  }
}

void MainWindow::loadTemplateList() {
  if (!runtimeTemplateSelector_) return;
  if (mode_ == Training) {
    QString error;
    const QVector<LocalSuiteStore::Suite> suites = localSuiteStore_.list(&error);
    QSignalBlocker blocker(runtimeTemplateSelector_);
    runtimeTemplateSelector_->clear();
    for (const auto& suite : suites) {
      const QString key = QStringLiteral("%1:%2:%3").arg(suite.id).arg(suite.version)
          .arg(suite.isTemplate ? QStringLiteral("t") : QStringLiteral("p"));
      runtimeTemplateSelector_->addItem(
          QStringLiteral("%1 [%2] v%3").arg(suite.displayName, suite.isTemplate ? QStringLiteral("模板") : (isOperatingConditionSuite(suite.id) ? QStringLiteral("工况") : QStringLiteral("基础"))).arg(suite.version), key);
    }
    runtimeTemplateSelector_->setEnabled(true);
    if (!error.isEmpty()) message(QStringLiteral("训练套件列表告警：") + error, true);
    return;
  }
  if (!ros_) return;
  pendingSuiteListRequest_ = nextRequestId();
  ros_->requestListSuites(pendingSuiteListRequest_, false);
}

void MainWindow::handleSuiteListFinished(qulonglong requestId, bool success,
                                         const QString& error) {
  if (requestId != pendingSuiteListRequest_) return;
  pendingSuiteListRequest_ = 0;
  if (!success) {
    message("读取模板列表失败: " + error, true);
    return;
  }
  QVector<RosTopicAdapter::SuiteRef> suites;
  QString resultError;
  if (!ros_->takeSuiteList(requestId, &suites, &resultError)) {
    message("读取模板列表失败: " + resultError, true);
    return;
  }
  const QString previous = runtimeTemplateSelector_->currentData().toString();
  const QString runtimeKey = runtimeProfileId_.isEmpty()
      ? QString() : QStringLiteral("%1:%2")
          .arg(runtimeProfileId_).arg(runtimeProfileVersion_).append(":p");
  const QString defaultKey = QStringLiteral("default:2:p");
  QSignalBlocker blocker(runtimeTemplateSelector_);
  runtimeTemplateSelector_->clear();
  for (const auto& suite : suites) {
    if (suite.isTemplate) continue;
    const QString key = QStringLiteral("%1:%2:%3")
        .arg(suite.id).arg(suite.version).arg(suite.isTemplate ? "t" : "p");
    const QString label = suite.displayName.isEmpty()
        ? QStringLiteral("%1 v%2").arg(suite.id).arg(suite.version)
        : QStringLiteral("%1 (%2) v%3").arg(suite.id, suite.displayName)
            .arg(suite.version);
    runtimeTemplateSelector_->addItem(
        (isOperatingConditionSuite(suite.id) ? QStringLiteral("[工况] ") : QStringLiteral("[基础] ")) + label, key);
    runtimeTemplateSelector_->setItemData(runtimeTemplateSelector_->count() - 1, suite.displayName, Qt::UserRole + 1);
  }
  int selected = runtimeTemplateSelector_->findData(previous);
  if (selected < 0) selected = runtimeTemplateSelector_->findData(defaultKey);
  if (selected < 0) selected = runtimeTemplateSelector_->findData(runtimeKey);
  if (selected < 0 && runtimeTemplateSelector_->count() > 0) selected = 0;
  if (selected >= 0) runtimeTemplateSelector_->setCurrentIndex(selected);
  updateEditorPermissions();
}

void MainWindow::loadSelectedTemplate() {
  if (!ensureEditorChangesAllowed()) return;
  const uint64_t editToken = mode_ == Training ? 0 : ros_->runtimeEditToken();
  if (pendingProfileDeleteRequest_ != 0) return;
  if ((mode_ != EditTemplate && mode_ != Training) ||
      runtimeTemplateSelector_->currentIndex() < 0) return;
  const QStringList parts = runtimeTemplateSelector_->currentData().toString().split(':');
  if (parts.size() != 3) {
    operationResult("模板标识无效", true);
    return;
  }
  if (mode_ == EditTemplate && parts.at(2) != QStringLiteral("p")) {
    operationResult("编辑基线必须是正式参数集", true);
    return;
  }
  bool version_ok = false;
  const uint32_t version = parts.at(1).toUInt(&version_ok);
  if (!version_ok) {
    operationResult("模板版本无效", true);
    return;
  }
  if (draftDirty_ && !confirmPendingChanges()) {
    const QString oldKey = editingSuiteId_.isEmpty()
        ? QString()
        : QStringLiteral("%1:%2:%3")
            .arg(editingSuiteId_).arg(editingSuiteVersion_)
            .arg(editingSuiteIsTemplate_ ? "t" : "p");
    const int oldIndex = runtimeTemplateSelector_->findData(oldKey);
    if (oldIndex >= 0) runtimeTemplateSelector_->setCurrentIndex(oldIndex);
    return;
  }
  if (!ensureEditorChangesAllowed(editToken)) return;
  if (mode_ == Training) {
    LocalSuiteStore::Suite suite;
    suite.id = parts.at(0); suite.version = parts.at(1).toUInt();
    suite.isTemplate = parts.at(2) == QStringLiteral("t");
    QString error;
    if (!localSuiteStore_.load(suite, &draftFilter_, &draftProtection_,
                               &draftEvaluator_, &profile_, &error)) {
      operationResult(QStringLiteral("训练套件读取失败：") + error, true);
      return;
    }
    const Profile localMetadata = profile_;
    normalizeProfileReferences(&profile_, vehicleModel_);
    displaySnapshots(draftFilter_, draftProtection_, draftEvaluator_, false);
    // displaySnapshots rebuilds the editable geometry from the protection
    // snapshot. Restore local suite identity and direction offsets afterwards;
    // these fields are stored by the training format and are not part of the
    // Business snapshot compatibility payload.
    profile_.profileId = localMetadata.profileId;
    profile_.name = localMetadata.name;
    profile_.version = localMetadata.version;
    profile_.vehicleId = vehicleModel_.vehicleId;
    profile_.description = localMetadata.description;
    profile_.suiteMetadata = localMetadata.suiteMetadata;
    refreshConditionEditor();
    profile_.frontReferenceOffset = localMetadata.frontReferenceOffset;
    profile_.rearReferenceOffset = localMetadata.rearReferenceOffset;
    profile_.leftReferenceOffset = localMetadata.leftReferenceOffset;
    profile_.rightReferenceOffset = localMetadata.rightReferenceOffset;
    normalizeProfileReferences(&profile_, vehicleModel_);
    editingSuiteId_ = suite.id; editingSuiteVersion_ = suite.version;
    editingSuiteIsTemplate_ = suite.isTemplate;
    if (suiteDescriptionEdit_) { QSignalBlocker blocker(suiteDescriptionEdit_); suiteDescriptionEdit_->setPlainText(profile_.description); }
    setDraftDirty(false); setEditingEnabled(true); updateSaveSuiteUi();
    if (active_) active_->setText(QStringLiteral("训练套件\n%1 v%2 · 离线")
        .arg(suite.id).arg(suite.version));
    operationResult(QStringLiteral("已离线载入训练套件 %1 v%2").arg(suite.id).arg(suite.version));
    return;
  }
  RosTopicAdapter::SuiteRef suite;
  suite.id = parts.at(0);
  suite.version = version;
  suite.isTemplate = false;
  suite.displayName = runtimeTemplateSelector_->currentText();
  suite.useBaseConfig = suite.id == runtimeProfileId_ && suite.version == runtimeProfileVersion_ && !isOperatingConditionSuite(suite.id);
  pendingSuiteLoadRequest_ = nextRequestId();
  pendingSuiteLoadToken_ = editToken;
  // 请求序号隔离超时与迟到响应。 / Request token prevents duplicate late results.
  QTimer::singleShot(10000, this, [this, request = pendingSuiteLoadRequest_] {
    if (pendingSuiteLoadRequest_ != request) return;
    pendingSuiteLoadRequest_ = 0;
    updateEditorPermissions();
    updateSaveSuiteUi();
    operationResult(QStringLiteral("载入参数套件超时，请检查配置管理服务；草稿已保留"), true);
  });
  pendingSuiteLoadId_ = suite.id;
  pendingSuiteLoadVersion_ = suite.version;
  pendingSuiteLoadIsTemplate_ = suite.isTemplate;
  loadTemplateButton_->setEnabled(false);
  updateSaveSuiteUi();
  message(QStringLiteral("正在载入 %1 v%2…").arg(suite.id).arg(version));
  ros_->requestLoadSuite(pendingSuiteLoadRequest_, suite);
}

void MainWindow::handleSuiteLoadFinished(qulonglong requestId, bool success,
                                         const QString& error) {
  if (requestId != pendingSuiteLoadRequest_) return;
  pendingSuiteLoadRequest_ = 0;
  updateEditorPermissions();
  if (mode_ != EditTemplate || !ros_ ||
      !ros_->runtimeEditTokenValid(pendingSuiteLoadToken_)) {
    message(QStringLiteral("载入期间任务状态变化，保留原草稿；请重新载入"), true);
    return;
  }
  if (!success) {
    operationResult("载入模板失败: " + error, true);
    return;
  }
  forklift_perception_business::ForkliftPerceptionFilterConfigSnapshot filter;
  forklift_perception_business::Forklift3DProtectionConfigSnapshot protection;
  forklift_perception_business::ForkliftTrajectoryEvaluatorConfigSnapshot evaluator;
  QString resultError;
  forklift_perception_business::PerceptionSuiteMetadata metadata;
  if (!ros_->takeLoadedSuite(requestId, &filter, &protection, &evaluator,
                             &resultError, &metadata)) {
    operationResult("载入模板失败: " + resultError, true);
    return;
  }
  displaySnapshots(filter, protection, evaluator, false);
  profile_.suiteMetadata = metadata;
  const QString suiteKey = QStringLiteral("%1:%2:p").arg(pendingSuiteLoadId_).arg(pendingSuiteLoadVersion_);
  const int suiteIndex = runtimeTemplateSelector_->findData(suiteKey);
  if (suiteIndex >= 0) profile_.name = runtimeTemplateSelector_->itemData(suiteIndex, Qt::UserRole + 1).toString();
  if (profile_.name.isEmpty()) profile_.name = pendingSuiteLoadId_;
  refreshConditionEditor();
  QString description;
  if (!loadSuiteDescription(pendingSuiteLoadId_, pendingSuiteLoadVersion_, pendingSuiteLoadIsTemplate_, &description)) {
    message(QStringLiteral("套件备注读取失败，已显示为空"), true);
  }
  {
    QSignalBlocker blocker(suiteDescriptionEdit_);
    suiteDescriptionEdit_->setPlainText(description);
  }
  profile_.description = description;
  editingSuiteId_ = pendingSuiteLoadId_;
  editingSuiteVersion_ = pendingSuiteLoadVersion_;
  editingSuiteIsTemplate_ = pendingSuiteLoadIsTemplate_;
  setDraftDirty(false);
  draftBaseRevision_ = runtimeRevision_;
  draftBaseStale_ = false;
  updateEditorPermissions();
  message(QStringLiteral("已以 %1 v%2 为编辑基线；提交基于运行 revision %3")
      .arg(editingSuiteId_).arg(editingSuiteVersion_)
      .arg(static_cast<qulonglong>(draftBaseRevision_)));
  if (active_) active_->setText(QStringLiteral("编辑草稿\n%1 v%2 · 基线 rev %3")
      .arg(editingSuiteId_).arg(editingSuiteVersion_)
      .arg(static_cast<qulonglong>(draftBaseRevision_)));
}

void MainWindow::setEditorMode(Mode mode) {
  mode_ = mode;
  const bool editing = mode == EditTemplate || mode == Training;
  followModeButton_->setText(mode == Training ? QStringLiteral("退出训练")
                                              : QStringLiteral("跟随运行"));
  followModeButton_->setChecked(!editing);
  editModeButton_->setChecked(mode == EditTemplate);
  trainingModeButton_->setChecked(mode == Training);
  updateEditorPermissions();
  if (preview_) preview_->setRoutePreviewMode(editing);
  if (editing) loadTemplateList();
}

void MainWindow::toggleAdministratorMode() {
  if (administratorMode_) {
    if (setAdministratorMode(false)) message(QStringLiteral("已退出管理员模式"));
    return;
  }

  if (adminPassword_.isEmpty()) {
    administratorModeButton_->setChecked(false);
    operationResult(QStringLiteral("未配置管理员密码，无法进入管理员模式"), true);
    return;
  }

  bool accepted = false;
  const QString enteredPassword = QInputDialog::getText(
      this, QStringLiteral("管理员模式"), QStringLiteral("请输入管理员密码"),
      QLineEdit::Password, QString(), &accepted);
  if (!accepted) {
    administratorModeButton_->setChecked(false);
    return;
  }
  if (!adminPasswordMatches(adminPassword_, enteredPassword)) {
    administratorModeButton_->setChecked(false);
    operationResult(QStringLiteral("管理员密码错误"), true);
    return;
  }

  setAdministratorMode(true);
  message(QStringLiteral("已进入管理员模式"));
}

bool MainWindow::setAdministratorMode(bool enabled) {
  // 训练草稿先保存/放弃，再降权。 / Resolve offline draft before leaving admin.
  if (!enabled && mode_ == Training) {
    enterFollowMode();
    if (mode_ == Training) {
      if (administratorModeButton_) administratorModeButton_->setChecked(true);
      return false;
    }
  }
  administratorMode_ = enabled;
  if (administratorModeButton_) {
    administratorModeButton_->setChecked(enabled);
    administratorModeButton_->setText(
        enabled ? QStringLiteral("退出管理员模式")
                : QStringLiteral("管理员模式"));
  }
  updateFilterTabVisibility();
  updateEditorPermissions();
  return true;
}

void MainWindow::updateFilterTabVisibility() {
  if (!editorTabs_ || !filterEditorPage_) return;
  const int currentIndex = editorTabs_->currentIndex();
  const bool visible = editorTabs_->indexOf(filterEditorPage_) >= 0;
  if (administratorMode_ && !visible) {
    const int insertIndex = qBound(0, filterEditorTabIndex_, editorTabs_->count());
    editorTabs_->insertTab(insertIndex, filterEditorPage_, QStringLiteral("雷达过滤"));
    filterEditorTabVisible_ = true;
    editorTabs_->setCurrentIndex(currentIndex >= 0 ? currentIndex + (currentIndex >= insertIndex ? 1 : 0) : insertIndex);
    return;
  }
  if (!administratorMode_ && visible) {
    filterEditorTabIndex_ = editorTabs_->indexOf(filterEditorPage_);
    const int filterIndex = filterEditorTabIndex_;
    editorTabs_->removeTab(filterIndex);
    filterEditorTabVisible_ = false;
    if (currentIndex == filterIndex) {
      editorTabs_->setCurrentIndex(qMin(filterIndex, editorTabs_->count() - 1));
    } else if (currentIndex > filterIndex) {
      editorTabs_->setCurrentIndex(currentIndex - 1);
    }
    return;
  }
  filterEditorTabVisible_ = visible;
}

void MainWindow::enterFollowMode() {
  if (pendingProfileDeleteRequest_ != 0) {
    operationResult(QStringLiteral("删除参数套件正在执行，请等待完成"), true);
    return;
  }
  if ((mode_ == EditTemplate || mode_ == Training) && draftDirty_ && !confirmPendingChanges()) {
    if (mode_ == Training) trainingModeButton_->setChecked(true);
    else editModeButton_->setChecked(true);
    return;
  }
  if (mode_ == Training && ros_) ros_->start();
  if (mode_ == Training && preview_) preview_->setRuntimeTransportEnabled(true);
  if (mode_ == Training && taskStateLabel_)
    taskStateLabel_->setText(QStringLiteral("未收到车辆状态，禁止编辑运行配置"));
  if (currentPath_) currentPath_->setText(QStringLiteral("参数来源：感知配置管理服务"));
  setEditorMode(FollowRuntime);
  loadEffectiveConfiguration();
  // 用户点击时报告读取失败；自动回显保持静默。 / Report failure only for this user action.
  forklift_perception_business::ForkliftPerceptionFilterConfigSnapshot filter;
  forklift_perception_business::Forklift3DProtectionConfigSnapshot protection;
  forklift_perception_business::ForkliftTrajectoryEvaluatorConfigSnapshot evaluator;
  QString error;
  if (!ros_->currentConfig(&filter, &protection, &evaluator, &error))
    operationResult(QStringLiteral("进入跟随运行失败：") + error, true);
}

void MainWindow::enterEditMode() {
  QString taskReason;
  if (mode_ == Training || !ros_ || !ros_->runtimeEditsAllowed(&taskReason)) {
    followModeButton_->setChecked(mode_ == FollowRuntime);
    editModeButton_->setChecked(mode_ == EditTemplate);
    trainingModeButton_->setChecked(mode_ == Training);
    operationResult(taskReason.isEmpty() ? QStringLiteral("请先退出训练模式") : taskReason, true);
    updateEditorPermissions();
    return;
  }
  // 重复点击不能丢弃已有草稿。 / Re-entering Edit must preserve its draft.
  if (mode_ == EditTemplate) { updateEditorPermissions(); return; }
  if (pendingProfileDeleteRequest_ != 0) {
    operationResult(QStringLiteral("删除参数套件正在执行，请等待完成"), true);
    return;
  }
  if (currentPath_) currentPath_->setText(QStringLiteral("参数来源：感知配置管理服务"));
  draftAvailable_ = false;
  setDraftDirty(false);
  editingSuiteId_.clear();
  editingSuiteVersion_ = 0;
  editingSuiteIsTemplate_ = false;
  message("请选择正式 Profile 作为编辑基线");
  setEditorMode(EditTemplate);
}

void MainWindow::enterTrainingMode() {
  if (!administratorMode_) {
    trainingModeButton_->setChecked(false);
    followModeButton_->setChecked(mode_ == FollowRuntime);
    editModeButton_->setChecked(mode_ == EditTemplate);
    operationResult(QStringLiteral("训练模式仅管理员可用"), true);
    return;
  }
  if (mode_ == Training) return;
  if (pendingApplyRequest_ != 0 || pendingRevision_ != 0 ||
      pendingSuiteListRequest_ != 0 ||
      pendingSuiteLoadRequest_ != 0 || pendingSuiteSaveRequest_ != 0 ||
      pendingProfileCreateRequest_ != 0 || pendingProfileDeleteRequest_ != 0) {
    operationResult(QStringLiteral("当前有运行操作正在执行，完成后才能进入训练模式"), true);
    trainingModeButton_->setChecked(false);
    return;
  }
  if (draftDirty_ && !confirmPendingChanges()) {
    trainingModeButton_->setChecked(false);
    return;
  }
  if (!administratorMode_) return;
  if (ros_) ros_->stop();
  if (preview_) preview_->setRuntimeTransportEnabled(false);
  if (currentPath_) currentPath_->setText(QStringLiteral("参数来源：包内 config/perception（离线训练）"));
  if (routeAttributeReceived_) routeAttributeReceived_->setText(QStringLiteral("离线训练"));
  if (routeAttributeAccepted_) routeAttributeAccepted_->setText(QStringLiteral("不连接 Business"));
  if (routeAttributeState_) routeAttributeState_->setText(QStringLiteral("离线"));
  if (taskStateLabel_) taskStateLabel_->setText(QStringLiteral("离线训练，不参与运行车辆状态门控"));
  draftAvailable_ = false;
  editingSuiteId_.clear(); editingSuiteVersion_ = 0; editingSuiteIsTemplate_ = false;
  setEditorMode(Training);
  active_->setText(QStringLiteral("离线训练模式\n不连接运行服务"));
  message(QStringLiteral("已进入离线训练模式：只读写包内 config/perception 套件，不发送 ROS 请求"));
}

void MainWindow::refreshFilterEditor() {
  if (!draftAvailable_) return;
  filterReceiveTimeoutMs_->setValue(draftFilter_.sensor_receive_timeout_ms);
  filterFutureToleranceMs_->setValue(
      draftFilter_.source_timestamp_future_tolerance_ms);
  preserveSourceStamp_->setChecked(draftFilter_.preserve_source_stamp);
  fusionRateHz_->setValue(draftFilter_.fusion_rate_hz);
  fusionFreshnessMs_->setValue(draftFilter_.fusion_freshness_timeout_ms);
  groundFilterEnabled_->setChecked(
      draftFilter_.multiline.ground_filter_enabled);
  groundSeedMinX_->setValue(draftFilter_.multiline.ground_seed_min_x);
  groundSeedMaxX_->setValue(draftFilter_.multiline.ground_seed_max_x);
  groundSeedMinY_->setValue(draftFilter_.multiline.ground_seed_min_y);
  groundSeedMaxY_->setValue(draftFilter_.multiline.ground_seed_max_y);
  groundSeedMaxZ_->setValue(draftFilter_.multiline.ground_seed_max_z_m);
  groundMinSeedPoints_->setValue(
      draftFilter_.multiline.ground_min_seed_points);
  groundMaxTiltDeg_->setValue(draftFilter_.multiline.ground_max_tilt_deg);
  groundDistanceThreshold_->setValue(
      draftFilter_.multiline.ground_distance_threshold_m);
  groundRemovalDistance_->setValue(
      draftFilter_.multiline.ground_removal_distance_m);
  groundMaxIterations_->setValue(
      draftFilter_.multiline.ground_max_iterations);

  for (auto it = sensorEditors_.begin(); it != sensorEditors_.end(); ++it) {
    const QString id = it.key();
    SensorEditor& editor = it.value();
    auto* sensor = sensorConfig(&draftFilter_, id);
    if (!sensor) continue;
    editor.enabled->setChecked(sensor->enabled);
    editor.fusionEnabled->setChecked(sensor->fusion_enabled);
    editor.wiring->setText(QStringLiteral("%1 → %2\nframe: %3")
        .arg(QString::fromStdString(sensor->input_topic))
        .arg(QString::fromStdString(sensor->output_topic))
        .arg(QString::fromStdString(sensor->source_frame)));
    editor.extrinsics->setText(
        QStringLiteral("xyz=(%1, %2, %3)  rpy=(%4, %5, %6)")
            .arg(sensor->translation_x, 0, 'f', 3)
            .arg(sensor->translation_y, 0, 'f', 3)
            .arg(sensor->translation_z, 0, 'f', 3)
            .arg(sensor->roll, 0, 'f', 3)
            .arg(sensor->pitch, 0, 'f', 3)
            .arg(sensor->yaw, 0, 'f', 3));
    auto* multiline = multilineConfig(&draftFilter_, id);
    if (!multiline) continue;
    editor.voxelLeaf->setValue(multiline->voxel_leaf_m);
    editor.minimumPoints->setValue(multiline->minimum_points_per_voxel);
    editor.heightClipEnabled->setChecked(multiline->height_clip_enabled);
    editor.heightMin->setValue(multiline->height_min_m);
    editor.heightMax->setValue(multiline->height_max_m);
    editor.rangeClipEnabled->setChecked(multiline->range_clip_enabled);
    editor.rangeMinX->setValue(multiline->range_min_x);
    editor.rangeMaxX->setValue(multiline->range_max_x);
    editor.rangeMinY->setValue(multiline->range_min_y);
    editor.rangeMaxY->setValue(multiline->range_max_y);
  }
}

void MainWindow::readFilterEditor() {
  if (!editorChangesAllowed()) return;
  if (!draftAvailable_) return;
  draftFilter_.sensor_receive_timeout_ms =
      static_cast<uint32_t>(filterReceiveTimeoutMs_->value());
  draftFilter_.source_timestamp_future_tolerance_ms =
      static_cast<uint32_t>(filterFutureToleranceMs_->value());
  draftFilter_.preserve_source_stamp = preserveSourceStamp_->isChecked();
  draftFilter_.fusion_rate_hz = fusionRateHz_->value();
  draftFilter_.fusion_freshness_timeout_ms =
      static_cast<uint32_t>(fusionFreshnessMs_->value());
  draftFilter_.multiline.ground_filter_enabled =
      groundFilterEnabled_->isChecked();
  draftFilter_.multiline.ground_seed_min_x = groundSeedMinX_->value();
  draftFilter_.multiline.ground_seed_max_x = groundSeedMaxX_->value();
  draftFilter_.multiline.ground_seed_min_y = groundSeedMinY_->value();
  draftFilter_.multiline.ground_seed_max_y = groundSeedMaxY_->value();
  draftFilter_.multiline.ground_seed_max_z_m = groundSeedMaxZ_->value();
  draftFilter_.multiline.ground_min_seed_points =
      static_cast<uint32_t>(groundMinSeedPoints_->value());
  draftFilter_.multiline.ground_max_tilt_deg = groundMaxTiltDeg_->value();
  draftFilter_.multiline.ground_distance_threshold_m =
      groundDistanceThreshold_->value();
  draftFilter_.multiline.ground_removal_distance_m =
      groundRemovalDistance_->value();
  draftFilter_.multiline.ground_max_iterations =
      static_cast<uint32_t>(groundMaxIterations_->value());

  for (auto it = sensorEditors_.begin(); it != sensorEditors_.end(); ++it) {
    const QString id = it.key();
    const SensorEditor& editor = it.value();
    auto* sensor = sensorConfig(&draftFilter_, id);
    if (!sensor) continue;
    sensor->enabled = editor.enabled->isChecked();
    sensor->fusion_enabled = editor.fusionEnabled->isChecked();
    if (auto* multiline = multilineConfig(&draftFilter_, id)) {
      multiline->enabled = sensor->enabled;
      multiline->fusion_enabled = sensor->fusion_enabled;
      multiline->voxel_leaf_m = editor.voxelLeaf->value();
      multiline->minimum_points_per_voxel =
          static_cast<uint32_t>(editor.minimumPoints->value());
      multiline->height_clip_enabled =
          editor.heightClipEnabled->isChecked();
      multiline->height_min_m = editor.heightMin->value();
      multiline->height_max_m = editor.heightMax->value();
      multiline->range_clip_enabled = editor.rangeClipEnabled->isChecked();
      multiline->range_min_x = editor.rangeMinX->value();
      multiline->range_max_x = editor.rangeMaxX->value();
      multiline->range_min_y = editor.rangeMinY->value();
      multiline->range_max_y = editor.rangeMaxY->value();
    } else if (auto* single = singleLineConfig(&draftFilter_, id)) {
      single->enabled = sensor->enabled;
      single->fusion_enabled = sensor->fusion_enabled;
    }
  }
}

void MainWindow::setEditingEnabled(bool enabled) {
  enabled = enabled && editorChangesAllowed() && pendingSuiteLoadRequest_ == 0 &&
      pendingSuiteSaveRequest_ == 0 && pendingProfileCreateRequest_ == 0 &&
      pendingProfileDeleteRequest_ == 0;
  for (auto* check : editorTabs_->findChildren<QCheckBox*>())
    check->setEnabled(enabled);
  for (auto* spin : editorTabs_->findChildren<QDoubleSpinBox*>())
    spin->setReadOnly(!enabled);
  // 模式切换不能解除配置时序字段的只读状态。
  // Keep configuration timing fields read-only across editor mode changes.
  for (auto* field : {protectionReceiveTimeoutMs_, protectionFutureToleranceMs_,
                      protectionClearMs_, routeInputTimeoutMs_,
                      routeFutureToleranceMs_, routeClearMs_})
    field->setReadOnly(true);
  // Filter future tolerance is owned by runtime.yaml, which is deliberately
  // outside the offline training suite and must not be edited there.
  filterFutureToleranceMs_->setReadOnly(!enabled || mode_ == Training);
  totalLength_->setReadOnly(true);
  routeDecel_[X]->setReadOnly(true);
  routeStop_[X]->setReadOnly(true);
  for (auto* field : referencePoint_) {
    field->setReadOnly(!enabled);
    field->setEnabled(enabled);
  }
  addDecelBoxButton_->setEnabled(enabled && zone());
  addStopBoxButton_->setEnabled(enabled && zone());
  decelBoxSelector_->setEnabled(enabled && decelBoxes() && !decelBoxes()->isEmpty());
  stopBoxSelector_->setEnabled(enabled && stopBoxes() && !stopBoxes()->isEmpty());
  removeDecelBox_->setEnabled(
      enabled && hasNumericBoxSuffix(selectedDecelKey_));
  removeStopBox_->setEnabled(
      enabled && hasNumericBoxSuffix(selectedStopKey_));
  const bool editableGroup = enabled && !selectedGroupId_.startsWith("rotation__");
  regionGroupIdEdit_->setReadOnly(!editableGroup);
  regionGroupSelector_->setEnabled(draftAvailable_);
  addGroupButton_->setEnabled(enabled && currentDirectionGroups());
  removeGroupButton_->setEnabled(editableGroup && zone());
  conditionEnabled_->setEnabled(enabled && profile_.profileId != "special_unloading");
  for (auto* check : conditionDirections_) check->setEnabled(enabled);
  pickupThreshold_->setReadOnly(!enabled);
  suiteNameEdit_->setReadOnly(!enabled);
  selectCurrentBoxes();
}

void MainWindow::markDraftDirty() {
  if (editorChangesAllowed() && draftAvailable_) setDraftDirty(true);
}

void MainWindow::setDraftDirty(bool dirty) {
  draftDirty_ = dirty;
  if (!draftStatus_) return;
  if (!draftAvailable_) {
    draftStatus_->setText(QStringLiteral("未载入编辑套件"));
  } else if (draftBaseStale_) {
    draftStatus_->setText(QStringLiteral("%1 · 草稿基线 rev %2 已过期（当前 rev %3）")
        .arg(dirty ? QStringLiteral("未保存修改") : QStringLiteral("已保存"))
        .arg(static_cast<qulonglong>(draftBaseRevision_))
        .arg(static_cast<qulonglong>(runtimeRevision_)));
  } else if (currentSuiteImmutable()) {
    draftStatus_->setText(dirty ? QStringLiteral("未保存修改 · 原套件只读，可新建套件")
                                : QStringLiteral("已保存 · 原套件只读"));
  } else {
    draftStatus_->setText(dirty ? QStringLiteral("未保存修改")
                                : QStringLiteral("已保存"));
  }
  updateSaveSuiteUi();
}

bool MainWindow::currentSuiteImmutable() const {
  if (mode_ == Training) return false;
  return editingSuiteId_.isEmpty() || (!isOperatingConditionSuite(editingSuiteId_) && immutableSuiteId(editingSuiteId_));
}

qulonglong MainWindow::nextRequestId() {
  return ++requestSerial_;
}

// 只读状态从模式和独立车辆状态监视器统一推导。 / Derive access from mode and vehicle status.
bool MainWindow::editorChangesAllowed() const {
  if (pendingSuiteLoadRequest_ != 0 || pendingSuiteSaveRequest_ != 0 ||
      pendingProfileCreateRequest_ != 0 || pendingProfileDeleteRequest_ != 0) return false;
  if (mode_ == Training) return administratorMode_;
  return mode_ == EditTemplate && ros_ && ros_->runtimeEditsAllowed();
}

bool MainWindow::ensureEditorChangesAllowed(uint64_t token) {
  QString reason;
  const bool operationPending = pendingSuiteLoadRequest_ != 0 ||
      pendingSuiteSaveRequest_ != 0 || pendingProfileCreateRequest_ != 0 ||
      pendingProfileDeleteRequest_ != 0;
  if (operationPending) reason = QStringLiteral("套件操作正在处理中，请等待完成");
  const bool allowed = !operationPending && (mode_ == Training ? administratorMode_
      : mode_ == EditTemplate && ros_ &&
          (token == 0 ? ros_->runtimeEditsAllowed(&reason)
                      : ros_->runtimeEditTokenValid(token, &reason)));
  if (allowed) return true;
  if (reason.isEmpty()) reason = mode_ == Training
      ? QStringLiteral("训练模式仅管理员可用")
      : QStringLiteral("当前模式不允许修改参数");
  updateEditorPermissions();
  operationResult(reason + QStringLiteral("；草稿已保留"), true);
  return false;
}

void MainWindow::handleTaskStateChanged(const QString& orderId,
                                        const QString& state, bool active,
                                        const QString& summary) {
  Q_UNUSED(orderId);
  Q_UNUSED(state);
  Q_UNUSED(active);
  Q_UNUSED(summary);
  if (mode_ == Training) return;
  // 已排队的信号可能跨越训练重启，真实门控始终优先。
  // Queued notifications may outlive a transport restart; use the current gate.
  const bool locked = ros_ && !ros_->runtimeEditsAllowed();
  if (taskStateLabel_) {
    taskStateLabel_->setText(ros_ ? ros_->taskStateSummary() : QStringLiteral("运行通信未连接"));
    taskStateLabel_->setStyleSheet(locked ? QStringLiteral("color:#f2b35f;") : QString());
  }
  // 丢弃尚未完成的载入，避免任务回调后覆盖正在查看的草稿。
  // Invalidate pending loads so late results cannot replace the retained draft.
  if (locked && pendingSuiteLoadRequest_ != 0) {
    pendingSuiteLoadRequest_ = 0;
    pendingSuiteLoadToken_ = 0;
  }
  updateEditorPermissions();
}

void MainWindow::updateSaveSuiteUi() {
  updateEditorPermissions();
}

void MainWindow::updateEditorPermissions() {
  if (!saveSuiteButton_) return;
  const bool editable = editorChangesAllowed();
  const bool operationPending = pendingSuiteLoadRequest_ != 0 ||
      pendingSuiteSaveRequest_ != 0 || pendingProfileCreateRequest_ != 0 ||
      pendingProfileDeleteRequest_ != 0;
  const bool runtimeEditable = editable && mode_ == EditTemplate;
  setEditingEnabled(editable && draftAvailable_ && !operationPending);
  saveSuiteButton_->setEnabled(
      editable && draftAvailable_ && draftDirty_ &&
      !editingSuiteId_.isEmpty() && !currentSuiteImmutable() && !operationPending);
  if (applyButton_)
    applyButton_->setEnabled(runtimeEditable && draftAvailable_ &&
        !operationPending && !isOperatingConditionSuite(editingSuiteId_) && pendingApplyRequest_ == 0 && pendingRevision_ == 0);
  if (deleteSuiteButton_)
    deleteSuiteButton_->setEnabled(runtimeEditable && draftAvailable_ &&
        !editingSuiteId_.isEmpty() && !editingSuiteIsTemplate_ &&
        !currentSuiteImmutable() && !isOperatingConditionSuite(editingSuiteId_) && !operationPending &&
        pendingApplyRequest_ == 0 && pendingRevision_ == 0);
  if (createProfileButton_)
    createProfileButton_->setEnabled(runtimeEditable && draftAvailable_ && !isOperatingConditionSuite(editingSuiteId_) && !operationPending);
  if (suiteDescriptionEdit_)
    suiteDescriptionEdit_->setReadOnly(!editable || !draftAvailable_ || operationPending);
  const bool suiteSelectionEnabled = editable && !operationPending;
  if (runtimeTemplateSelector_) runtimeTemplateSelector_->setEnabled(suiteSelectionEnabled);
  if (loadTemplateButton_) loadTemplateButton_->setEnabled(suiteSelectionEnabled);
  if (followModeButton_) followModeButton_->setEnabled(pendingProfileDeleteRequest_ == 0);
  if (editModeButton_) {
    editModeButton_->setEnabled(mode_ != Training && pendingProfileDeleteRequest_ == 0 &&
                                ros_ && ros_->runtimeEditsAllowed());
    QString reason;
    if (ros_) ros_->runtimeEditsAllowed(&reason);
    editModeButton_->setToolTip(editModeButton_->isEnabled() ? QString()
        : reason + QStringLiteral("；已有草稿保留并锁定"));
  }
  if (reloadButton_) reloadButton_->setEnabled(mode_ != Training &&
      (mode_ != EditTemplate || editable));
  if (trainingModeButton_) trainingModeButton_->setVisible(administratorMode_);
}

QString MainWindow::suiteProfilePath(const QString& suiteId, uint32_t version, bool isTemplate) const {
  if (configDirectory_.trimmed().isEmpty() || suiteId.isEmpty()) return QString();
  const QString group = isTemplate ? QStringLiteral("templates") : QStringLiteral("profiles");
  const QString directory = isTemplate ? suiteId : QStringLiteral("%1_v%2").arg(suiteId).arg(version);
  return QDir(configDirectory_).filePath(group + QDir::separator() + directory + QDir::separator() + QStringLiteral("profile.yaml"));
}

bool MainWindow::loadSuiteDescription(const QString& suiteId, uint32_t version, bool isTemplate, QString* description) const {
  if (!description) return false;
  const QString path = suiteProfilePath(suiteId, version, isTemplate);
  if (path.isEmpty() || !QFileInfo::exists(path)) return false;
  try { const YAML::Node root = YAML::LoadFile(path.toStdString()); *description = root["description"] ? QString::fromStdString(root["description"].as<std::string>()) : QString(); return true; }
  catch (...) { return false; }
}

bool MainWindow::saveSuiteDescription(const QString& suiteId, uint32_t version, bool isTemplate, const QString& description, QString* error) const {
  if (!error) return false;
  const QString path = suiteProfilePath(suiteId, version, isTemplate);
  if (path.isEmpty()) { *error = QStringLiteral("config_root 未配置"); return false; }
  try {
    YAML::Node root = YAML::LoadFile(path.toStdString());
    root["description"] = description.toStdString();
    YAML::Emitter emitter; emitter << root;
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) { *error = file.errorString(); return false; }
    file.write(emitter.c_str()); error->clear(); return true;
  } catch (const std::exception& ex) { *error = QString::fromUtf8(ex.what()); return false; }
}

bool MainWindow::saveCurrentSuite(bool askConfirmation) {
  if (!ensureEditorChangesAllowed()) return false;
  const uint64_t editToken = mode_ == Training ? 0 : ros_->runtimeEditToken();
  if ((mode_ != EditTemplate && mode_ != Training) || !draftAvailable_ || editingSuiteId_.isEmpty()) {
    operationResult(QStringLiteral("请先进入编辑模式并载入参数套件"), true);
    return false;
  }
  if (pendingSuiteSaveRequest_ != 0 || pendingProfileCreateRequest_ != 0 ||
      pendingProfileDeleteRequest_ != 0) {
    operationResult(QStringLiteral("已有套件操作正在执行"), true);
    return false;
  }
  if (mode_ != Training && currentSuiteImmutable()) {
    operationResult(QStringLiteral("当前套件为只读套件，请使用“新建参数套件”另存"), true);
    return false;
  }
  readEditor();
  readFilterEditor();
  QString validation_error;
  if (!validateDraft(&validation_error)) {
    operationResult("参数校验失败: " + validation_error, true);
    return false;
  }
  if (!confirmDraftWarnings(QStringLiteral("保存"))) return false;
  if (!ensureEditorChangesAllowed(editToken)) return false;
  profile_.description = suiteDescriptionEdit_ ? suiteDescriptionEdit_->toPlainText() : profile_.description;
  protectionFromProfile();
  evaluatorFromProfile();
  if (mode_ == Training) {
    if (!localSuiteStore_.save(LocalSuiteStore::Suite{editingSuiteId_, editingSuiteVersion_,
        profile_.name, QString(), editingSuiteIsTemplate_}, profile_, draftFilter_,
        draftProtection_, draftEvaluator_, &validation_error)) {
      operationResult(QStringLiteral("训练套件保存失败：") + validation_error, true);
      return false;
    }
    setDraftDirty(false);
    operationResult(QStringLiteral("已保存训练套件 %1 v%2；运行服务未连接")
        .arg(editingSuiteId_).arg(editingSuiteVersion_));
    return true;
  }
  if (askConfirmation) {
    const auto answer = QMessageBox::question(
        this, QStringLiteral("保存参数套件"),
        QStringLiteral("将覆盖 %1 v%2，运行状态不会改变，是否继续？")
            .arg(editingSuiteId_).arg(editingSuiteVersion_),
        QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
    if (answer != QMessageBox::Yes) return false;
  }
  if (!ensureEditorChangesAllowed(editToken)) return false;
  RosTopicAdapter::SuiteRef suite;
  suite.id = editingSuiteId_;
  suite.version = editingSuiteVersion_;
  suite.isTemplate = editingSuiteIsTemplate_;
  suite.displayName = profile_.name;
  suite.metadata = profile_.suiteMetadata;
  pendingSuiteSaveRequest_ = nextRequestId();
  // 请求序号隔离超时与迟到响应。 / Request token prevents duplicate late results.
  QTimer::singleShot(10000, this, [this, request = pendingSuiteSaveRequest_] {
    if (pendingSuiteSaveRequest_ != request) return;
    pendingSuiteSaveRequest_ = 0;
    updateSaveSuiteUi();
    operationResult(QStringLiteral("保存参数套件超时，请检查配置管理服务；草稿已保留"), true);
  });
  ros_->requestSaveSuite(pendingSuiteSaveRequest_, suite, draftFilter_,
                         draftProtection_, draftEvaluator_, editToken);
  updateSaveSuiteUi();
  message(QStringLiteral("正在保存 %1 v%2；运行状态不会改变")
              .arg(editingSuiteId_).arg(editingSuiteVersion_));
  return true;
}

void MainWindow::saveSuite() {
  saveCurrentSuite();
}

void MainWindow::deleteSuite() {
  if (mode_ == Training) {
    operationResult(QStringLiteral("训练模式禁止删除套件；请直接编辑并保存当前套件"), true);
    return;
  }
  if (!ensureEditorChangesAllowed()) return;
  const uint64_t editToken = ros_->runtimeEditToken();
  if (mode_ != EditTemplate || !draftAvailable_ || editingSuiteId_.isEmpty()) {
    operationResult(QStringLiteral("请先进入编辑模式并载入要删除的参数套件"), true);
    return;
  }
  if (editingSuiteIsTemplate_ || currentSuiteImmutable() || isOperatingConditionSuite(editingSuiteId_)) {
    operationResult(QStringLiteral("当前套件为只读套件，不能删除"), true);
    return;
  }
  if (pendingSuiteLoadRequest_ != 0 || pendingSuiteSaveRequest_ != 0 ||
      pendingProfileCreateRequest_ != 0 || pendingProfileDeleteRequest_ != 0 ||
      pendingApplyRequest_ != 0 || pendingRevision_ != 0) {
    operationResult(QStringLiteral("当前有参数操作正在执行，请稍后再删除"), true);
    return;
  }

  const QString suiteId = editingSuiteId_;
  const uint32_t suiteVersion = editingSuiteVersion_;
  const QString dirtyNotice = draftDirty_
      ? QStringLiteral("\n当前未保存修改也会一并丢弃。") : QString();
  const auto answer = QMessageBox::warning(
      this, QStringLiteral("删除参数套件"),
      QStringLiteral("将永久删除参数套件 %1 v%2，并移除其路由关联；使用这些关联的路线将变为未映射，可能触发安全停车策略。此操作不可撤销。%3\n\n是否继续？")
          .arg(suiteId).arg(suiteVersion).arg(dirtyNotice),
      QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
  if (answer != QMessageBox::Yes) return;
  if (!ensureEditorChangesAllowed(editToken)) return;

  RosTopicAdapter::SuiteRef suite;
  suite.id = suiteId;
  suite.version = suiteVersion;
  suite.isTemplate = false;
  pendingProfileDeleteRequest_ = nextRequestId();
  const qulonglong requestId = pendingProfileDeleteRequest_;
  QTimer::singleShot(10000, this, [this, requestId] {
    if (pendingProfileDeleteRequest_ != requestId) return;
    pendingProfileDeleteRequest_ = 0;
    updateSaveSuiteUi();
    updateEditorPermissions();
    operationResult(QStringLiteral("删除参数套件超时，请检查 Business 服务；当前编辑内容已保留"), true);
  });
  saveSuiteButton_->setEnabled(false);
  deleteSuiteButton_->setEnabled(false);
  createProfileButton_->setEnabled(false);
  applyButton_->setEnabled(false);
  setEditingEnabled(false);
  ros_->requestDeleteProfile(requestId, suite, editToken);
  message(QStringLiteral("正在删除 %1 v%2…").arg(suiteId).arg(suiteVersion));
}

void MainWindow::handleProfileDeleteFinished(qulonglong requestId, bool success,
                                             uint routeMappingsRemoved,
                                             const QString& error) {
  if (requestId != pendingProfileDeleteRequest_) return;
  pendingProfileDeleteRequest_ = 0;
  if (!success) {
    updateSaveSuiteUi();
    updateEditorPermissions();
    operationResult(QStringLiteral("删除参数套件失败：%1").arg(error), true);
    return;
  }

  const QString deletedId = editingSuiteId_;
  editingSuiteId_.clear();
  editingSuiteVersion_ = 0;
  editingSuiteIsTemplate_ = false;
  draftAvailable_ = false;
  draftDirty_ = false;
  profile_.description.clear();
  {
    QSignalBlocker blocker(suiteDescriptionEdit_);
    suiteDescriptionEdit_->clear();
  }
  setDraftDirty(false);
  setEditingEnabled(false);
  applyButton_->setEnabled(false);
  createProfileButton_->setEnabled(false);
  updateEditorPermissions();
  loadTemplateList();
  QString result = QStringLiteral("已删除参数套件 %1；清理了 %2 条路由映射")
                       .arg(deletedId).arg(routeMappingsRemoved);
  if (!error.isEmpty()) result += QStringLiteral("；") + error;
  operationResult(result);
}

bool MainWindow::confirmPendingChanges() {
  if (!draftDirty_) return true;
  QMessageBox box(QMessageBox::Warning, QStringLiteral("存在未保存修改"),
                  QStringLiteral("当前编辑套件有未保存修改。"),
                  QMessageBox::NoButton, this);
  QPushButton* save = nullptr;
  if (currentSuiteImmutable()) {
    save = box.addButton(QStringLiteral("新建参数套件"), QMessageBox::AcceptRole);
  } else {
    save = box.addButton(QStringLiteral("保存参数套件"), QMessageBox::AcceptRole);
  }
  save->setEnabled(editorChangesAllowed());
  QPushButton* discard = box.addButton(QStringLiteral("放弃修改"), QMessageBox::DestructiveRole);
  QPushButton* cancel = box.addButton(QStringLiteral("取消"), QMessageBox::RejectRole);
  box.exec();
  if (box.clickedButton() == save) {
    if (currentSuiteImmutable()) {
      if (!saveAsNewProfileInteractive()) return false;
      return false;
    }
    const bool training = mode_ == Training;
    const bool saved = saveCurrentSuite(false);
    return training && saved && !draftDirty_;
  }
  if (box.clickedButton() == discard) {
    setDraftDirty(false);
    return true;
  }
  Q_UNUSED(cancel);
  return false;
}

void MainWindow::closeEvent(QCloseEvent* event) {
  if (pendingProfileDeleteRequest_ != 0) {
    operationResult(QStringLiteral("删除参数套件正在执行，请等待完成后再关闭窗口"), true);
    event->ignore();
    return;
  }
  if (confirmPendingChanges()) {
    event->accept();
  } else {
    event->ignore();
  }
}

bool MainWindow::validateDraft(QString* error) const {
  if (!error) return false;
  if (!vehicleModelError_.isEmpty()) {
    *error = "车辆参数校验失败: " + vehicleModelError_;
    return false;
  }
  QString profile_error;
  if (!ProfileModel::validate(profile_, profile_error)) {
    *error = "防护参数校验失败: " + profile_error;
    return false;
  }
  auto protection = draftProtection_;
  applyProfileToProtectionSnapshot(profile_, vehicleModel_, &protection);
  std::string protection_error;
  if (!forklift_perception_business::protection_validation::validate(
          protection, &protection_error)) {
    *error = QStringLiteral("防护配置校验失败: %1")
        .arg(QString::fromStdString(protection_error));
    return false;
  }
  if (groundSeedMinX_->value() >= groundSeedMaxX_->value() ||
      groundSeedMinY_->value() >= groundSeedMaxY_->value()) {
    *error = "地面种子区域 min 必须小于 max";
    return false;
  }
  if (profile_.startOffset < 0.0) {
    *error = QStringLiteral("路线起始偏移必须非负");
    return false;
  }
  // Console 允许配置 1～10000ms；运行节点独立校验其支持范围。
  // Console accepts 1–10000ms; runtime nodes validate their own supported range.
  if (draftEvaluator_.input_timeout_ms == 0 ||
      draftEvaluator_.input_timeout_ms > 10000) {
    *error = QStringLiteral("目标输入超时必须在 1 到 10000 ms（10 秒）之间");
    return false;
  }
  for (auto it = sensorEditors_.constBegin();
       it != sensorEditors_.constEnd(); ++it) {
    const auto& sensor = it.value();
    if (sensor.heightMin &&
        sensor.heightMin->value() >= sensor.heightMax->value()) {
      *error = QStringLiteral("%1 高度 min 必须小于 max").arg(it.key());
      return false;
    }
    if (sensor.rangeMinX &&
        (sensor.rangeMinX->value() >= sensor.rangeMaxX->value() ||
         sensor.rangeMinY->value() >= sensor.rangeMaxY->value())) {
      *error = QStringLiteral("%1 范围 min 必须小于 max").arg(it.key());
      return false;
    }
  }
  error->clear();
  return true;
}

#if 0  // Legacy local current/perception.yaml workflow retained for reference.
void MainWindow::refreshList(){
  const QString currentPath=QDir(currentDirectory_).filePath("perception.yaml");
  const bool hasCurrent=QFileInfo::exists(currentPath);
  if(hasCurrent){
    Profile p; QString error;
    if(ProfileModel::loadFile(currentPath,p,error)){ profile_=p; currentFile_=currentPath; refreshEditor(); vehicle_->setText("车辆 ID\n" + p.vehicleId); active_->setText(QString("当前参数\n%1 v%2").arg(p.name).arg(p.version)); if(!vehicleModelError_.isEmpty()) operationResult("车辆参数加载失败: " + vehicleModelError_, true); else if(p.vehicleId.trimmed() != vehicleModel_.vehicleId.trimmed()) operationResult(QString("车辆 ID 不匹配：感知参数为 %1，车辆参数为 %2").arg(p.vehicleId,vehicleModel_.vehicleId), true); else if(!vehicleModelWarning_.isEmpty()) message(vehicleModelWarning_); else message("已加载 current/perception.yaml"); }
    else { currentFile_.clear(); operationResult("当前参数加载失败: "+error, true); }
  } else { currentFile_.clear(); vehicle_->setText("车辆 ID\n未加载"); active_->setText("当前参数\n未加载"); }
  refreshProfileList();
  if(!directoryError_.isEmpty()) operationResult(directoryError_, true);
  else if(!vehicleModelError_.isEmpty()) operationResult("车辆参数加载失败: " + vehicleModelError_, true);
  else if(!hasCurrent) operationResult("未找到 config/current/perception.yaml，请先创建当前参数文件", true);
}

void MainWindow::refreshProfileList(){
  if(!savedProfileSelector_) return;
  const QString previous = savedProfileSelector_->currentData().toString();
  QSignalBlocker blocker(savedProfileSelector_);
  savedProfileSelector_->clear();
  QDir profiles(profilesDirectory_);
  QStringList names;
  const QFileInfoList entries = profiles.entryInfoList(
      QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name | QDir::IgnoreCase);
  for(const QFileInfo& entry : entries) {
    if(QFileInfo::exists(QDir(entry.filePath()).filePath("perception.yaml"))) names.append(entry.fileName());
  }
  for(const QString& name : names) savedProfileSelector_->addItem(name, name);
  const int selected = savedProfileSelector_->findData(previous);
  if(selected >= 0) savedProfileSelector_->setCurrentIndex(selected);
  if(replaceSavedProfile_) replaceSavedProfile_->setEnabled(savedProfileSelector_->count() > 0);
}
#endif

DirectionGroups* MainWindow::currentDirectionGroups() {
  const QString name = direction_ == Front ? "front" : direction_ == Rear ? "rear" : direction_ == Left ? "left" : "right";
  for (auto& direction : profile_.directionGroups) if (direction.direction == name) return &direction;
  return nullptr;
}
ZoneConfig* MainWindow::zone() {
  if (!profile_.directionGroups.isEmpty()) {
    auto* direction = currentDirectionGroups(); if (!direction) return nullptr;
    for (auto& group : direction->groups) if (group.id == selectedGroupId_) return &group.zone;
    return direction->groups.isEmpty() ? nullptr : &direction->groups.first().zone;
  }
  if (direction_ == Front) return &profile_.front;
  if (direction_ == Rear) return rearFork_ == LeftFork ? &profile_.rearLeftFork : &profile_.rearRightFork;
  return direction_ == Left ? &profile_.left : &profile_.right;
}
void MainWindow::refreshGroupSelector() {
  QSignalBlocker blocker(regionGroupSelector_);
  regionGroupSelector_->clear();
  auto* direction = currentDirectionGroups();
  if (direction) {
    for (const auto& group : direction->groups)
      regionGroupSelector_->addItem(group.id + (group.zone.enabled ? QString() : QStringLiteral("（已关闭）")), group.id);
    int selected = regionGroupSelector_->findData(selectedGroupId_);
    if (selected < 0 && !direction->groups.isEmpty()) selected = 0;
    regionGroupSelector_->setCurrentIndex(selected);
    selectedGroupId_ = regionGroupSelector_->currentData().toString();
    QSignalBlocker enabledBlocker(actualDirectionEnabled_);
    actualDirectionEnabled_->setChecked(direction->enabled);
  }
  QSignalBlocker idBlocker(regionGroupIdEdit_);
  regionGroupIdEdit_->setText(selectedGroupId_);
  actualDirectionEnabled_->setVisible(direction != nullptr);
}
void MainWindow::refreshConditionEditor() {
  const bool special = isOperatingConditionSuite(profile_.profileId);
  QSignalBlocker nameBlocker(suiteNameEdit_); suiteNameEdit_->setText(profile_.name);
  suiteKindLabel_->setText(special ? QStringLiteral("工况 / %1").arg(suiteKindForId(profile_.profileId)) : QStringLiteral("基础套件"));
  QSignalBlocker enabledBlocker(conditionEnabled_); conditionEnabled_->setChecked(profile_.suiteMetadata.condition_enabled);
  conditionEnabled_->setVisible(special);
  for (auto it = conditionDirections_.begin(); it != conditionDirections_.end(); ++it) {
    QSignalBlocker block(it.value());
    it.value()->setChecked(std::find(profile_.suiteMetadata.affected_directions.begin(), profile_.suiteMetadata.affected_directions.end(), it.key().toStdString()) != profile_.suiteMetadata.affected_directions.end());
    it.value()->setVisible(special);
  }
  QSignalBlocker thresholdBlocker(pickupThreshold_); pickupThreshold_->setValue(profile_.suiteMetadata.pickup_distance_threshold_m);
  pickupThreshold_->setVisible(profile_.profileId == "special_pickup_approach");
}
void MainWindow::readConditionEditor() {
  profile_.name = suiteNameEdit_->text();
  profile_.suiteMetadata.suite_kind = suiteKindForId(profile_.profileId).toStdString();
  profile_.suiteMetadata.condition_enabled = isOperatingConditionSuite(profile_.profileId) && profile_.profileId != "special_unloading" && conditionEnabled_->isChecked();
  profile_.suiteMetadata.affected_directions.clear();
  for (auto it = conditionDirections_.cbegin(); it != conditionDirections_.cend(); ++it)
    if (it.value()->isChecked()) profile_.suiteMetadata.affected_directions.push_back(it.key().toStdString());
  profile_.suiteMetadata.pickup_distance_threshold_m = pickupThreshold_->value();
}

QVector<NamedBox>* MainWindow::decelBoxes(){if(auto* value=zone())return &value->decelBoxes;return nullptr;}
QVector<NamedBox>* MainWindow::stopBoxes(){if(auto* value=zone())return &value->stopBoxes;return nullptr;}
NamedBox* MainWindow::selectedBox(QVector<NamedBox>* boxes,const QString& key){if(!boxes)return nullptr;for(auto& item:*boxes)if(item.key==key)return &item;return nullptr;}
void MainWindow::setBox(QDoubleSpinBox* fields[6],const BoxConfig& b){const double v[6]={b.length,b.width,b.height,b.x,b.y,b.z};for(int i=0;i<6;++i)fields[i]->setValue(v[i]);}
void MainWindow::readBox(QDoubleSpinBox* fields[6],BoxConfig& b){b.length=fields[L]->value();b.width=fields[W]->value();b.height=fields[H]->value();b.x=fields[X]->value();b.y=fields[Y]->value();b.z=fields[Z]->value();}
void MainWindow::refreshBoxSelectors(){
  const auto* decels=decelBoxes(); const auto* stops=stopBoxes();
  QSignalBlocker blockDecel(decelBoxSelector_); QSignalBlocker blockStop(stopBoxSelector_);
  decelBoxSelector_->clear(); stopBoxSelector_->clear();
  if (!decels || decels->isEmpty()) selectedDecelKey_.clear();
  if (!stops || stops->isEmpty()) selectedStopKey_.clear();
  if(decels){for(const auto& item:*decels)decelBoxSelector_->addItem(item.key,item.key);if(!decels->isEmpty()){if(!selectedBox(decelBoxes(),selectedDecelKey_))selectedDecelKey_=decels->first().key;decelBoxSelector_->setCurrentIndex(decelBoxSelector_->findData(selectedDecelKey_));}}
  if(stops){for(const auto& item:*stops)stopBoxSelector_->addItem(item.key,item.key);if(!stops->isEmpty()){if(!selectedBox(stopBoxes(),selectedStopKey_))selectedStopKey_=stops->first().key;stopBoxSelector_->setCurrentIndex(stopBoxSelector_->findData(selectedStopKey_));}}
  removeDecelBox_->setEnabled(
      editorChangesAllowed() && draftAvailable_ && hasNumericBoxSuffix(selectedDecelKey_));
  removeStopBox_->setEnabled(
      editorChangesAllowed() && draftAvailable_ && hasNumericBoxSuffix(selectedStopKey_));
  const bool editing = editorChangesAllowed() && draftAvailable_ && !selectedGroupId_.startsWith("rotation__");
  decelBoxSelector_->setEnabled(editing && decels && !decels->isEmpty());
  stopBoxSelector_->setEnabled(editing && stops && !stops->isEmpty());
  addDecelBoxButton_->setEnabled(editing && zone());
  addStopBoxButton_->setEnabled(editing && zone());
}
void MainWindow::showCurrentDirection() {
  refreshGroupSelector();
  const bool wasReady = editorReady_;
  editorReady_ = false;
  if (auto* current = zone()) directionToggle_->setChecked(current->enabled);
  ReferencePointConfig reference;
  if (direction_ == Front) reference = profile_.frontReferenceOffset;
  else if (direction_ == Rear) reference = profile_.rearReferenceOffset;
  else if (direction_ == Left) reference = profile_.leftReferenceOffset;
  else reference = profile_.rightReferenceOffset;
  for (int index = 0; index < 3; ++index) {
    QSignalBlocker blocker(referencePoint_[index]);
    const double value = index == 0 ? reference.x : index == 1 ? reference.y : reference.z;
    referencePoint_[index]->setValue(value);
  }
  const VehicleReference referenceKind = direction_ == Front ? VehicleReference::Front
      : (direction_ == Rear ? VehicleReference::Rear
         : (direction_ == Left ? VehicleReference::Left : VehicleReference::Right));
  const VehiclePoint effectivePoint = resolveProfileReference(profile_, vehicleModel_, referenceKind);
  if (effectiveReferencePointLabel_) {
    effectiveReferencePointLabel_->setText(QStringLiteral("(%1, %2, %3) m")
        .arg(effectivePoint.x, 0, 'f', 3).arg(effectivePoint.y, 0, 'f', 3)
        .arg(effectivePoint.z, 0, 'f', 3));
  }
  const bool editingReference = editorChangesAllowed() && draftAvailable_;
  for (auto* field : referencePoint_) {
    field->setReadOnly(!editingReference);
    field->setEnabled(editingReference);
  }
  const ZoneConfig* current = zone();
  if (rearForkTabs_) rearForkTabs_->setVisible(direction_ == Rear && profile_.directionGroups.isEmpty());
  if (rearSourceGroup_) rearSourceGroup_->setExclusive(!profile_.directionGroups.isEmpty() || direction_ == Rear);
  directionToggle_->setText(!profile_.directionGroups.isEmpty() ? QStringLiteral("启用当前区域组") : direction_ == Rear ? QStringLiteral("启用当前叉臂")
                                               : QStringLiteral("启用当前方向"));
  for (auto it = cloudSourceChecks_.cbegin(); it != cloudSourceChecks_.cend(); ++it) {
    QSignalBlocker blocker(it.value());
    it.value()->setChecked(current && current->cloudSources.contains(it.key()));
    it.value()->setEnabled(editingReference);
  }
  refreshBoxSelectors();
  selectCurrentBoxes();
  editorReady_ = wasReady;
}
void MainWindow::selectCurrentBoxes(){
  const bool wasReady=editorReady_; editorReady_=false;
  const bool editing = editorChangesAllowed() && draftAvailable_ && !selectedGroupId_.startsWith("rotation__");
  const NamedBox* currentDecel = selectedBox(decelBoxes(), selectedDecelKey_);
  updateSafetyBoxEditor(currentDecel, editing, decelBoxEnabled_, decel_);
  decelSpeed_->setValue(currentDecel ? currentDecel->box.recommendedSpeedKmh : 1.0);
  decelSpeed_->setEnabled(editing && currentDecel);
  decelSpeed_->setReadOnly(!editing);
  updateSafetyBoxEditor(selectedBox(stopBoxes(), selectedStopKey_),
                        editing, stopBoxEnabled_, stop_);
  editorReady_=wasReady;
}
void MainWindow::addDecelBox(){if(!editorChangesAllowed()||!draftAvailable_||!editorReady_)return;readEditor();auto* boxes=decelBoxes();if(!boxes)return;const auto* current=selectedBox(boxes,selectedDecelKey_);boxes->append(NamedBox{nextBoxKey(*boxes,QStringLiteral("decel")),true,current?current->box:BoxConfig{}});selectedDecelKey_=boxes->last().key;refreshBoxSelectors();selectCurrentBoxes();if(preview_)preview_->setBodyZones(profile_);markDraftDirty();}
void MainWindow::addStopBox(){if(!editorChangesAllowed()||!draftAvailable_||!editorReady_)return;readEditor();auto* boxes=stopBoxes();if(!boxes)return;const auto* current=selectedBox(boxes,selectedStopKey_);boxes->append(NamedBox{nextBoxKey(*boxes,QStringLiteral("stop")),true,current?current->box:BoxConfig{}});selectedStopKey_=boxes->last().key;refreshBoxSelectors();selectCurrentBoxes();if(preview_)preview_->setBodyZones(profile_);markDraftDirty();}
void MainWindow::removeDecelBox(){if(!editorChangesAllowed()||!draftAvailable_||!editorReady_||!hasNumericBoxSuffix(selectedDecelKey_))return;readEditor();auto* boxes=decelBoxes();if(!boxes)return;for(int i=0;i<boxes->size();++i)if(boxes->at(i).key==selectedDecelKey_){boxes->remove(i);break;}selectedDecelKey_=QStringLiteral("decel");refreshBoxSelectors();selectCurrentBoxes();if(preview_)preview_->setBodyZones(profile_);markDraftDirty();}
void MainWindow::removeStopBox(){if(!editorChangesAllowed()||!draftAvailable_||!editorReady_||!hasNumericBoxSuffix(selectedStopKey_))return;readEditor();auto* boxes=stopBoxes();if(!boxes)return;for(int i=0;i<boxes->size();++i)if(boxes->at(i).key==selectedStopKey_){boxes->remove(i);break;}selectedStopKey_=QStringLiteral("stop");refreshBoxSelectors();selectCurrentBoxes();if(preview_)preview_->setBodyZones(profile_);markDraftDirty();}
void MainWindow::refreshEditor() {
  editorReady_ = false;
  profile_.geometryMode = QStringLiteral("adjacent");
  bodyEnabled_->setChecked(profile_.bodyEnabled);
  protectionReceiveTimeoutMs_->setValue(draftProtection_.sensor_receive_timeout_ms);
  protectionFutureToleranceMs_->setValue(
      draftProtection_.source_timestamp_future_tolerance_ms);
  protectionClearMs_->setValue(draftProtection_.body_3d.clear_ms);
  routeEnabled_->setChecked(profile_.routeEnabled);
  routeInputTimeoutMs_->setValue(draftEvaluator_.input_timeout_ms);
  routeFutureToleranceMs_->setValue(
      draftEvaluator_.source_timestamp_future_tolerance_ms);
  routeClearMs_->setValue(draftEvaluator_.clear_ms);
  startOffset_->setValue(profile_.startOffset);
  setBox(routeDecel_, profile_.routeDecel);
  setBox(routeStop_, profile_.routeStop);
  updateTotalLength();
  changeDirection(directionTabs_->currentIndex());
  if (preview_) {
    preview_->setBodyZones(profile_);
    preview_->setRouteProfile(profile_);
  }
}

void MainWindow::readEditor() {
  if (!draftAvailable_ || !editorChangesAllowed()) return;
  readConditionEditor();
  if (auto* direction = currentDirectionGroups()) direction->enabled = actualDirectionEnabled_->isChecked();
  profile_.bodyEnabled = bodyEnabled_->isChecked();
  profile_.geometryMode = QStringLiteral("adjacent");
  profile_.routeEnabled = routeEnabled_->isChecked();
  profile_.startOffset = startOffset_->value();
  readBox(routeDecel_, profile_.routeDecel);
  readBox(routeStop_, profile_.routeStop);
  profile_.routeDecel.x = 0.0;
  profile_.routeStop.x = 0.0;
  ZoneConfig* current = zone();
  if (current) {
    current->enabled = directionToggle_->isChecked();
    ReferencePointConfig* offset = direction_ == Front
        ? &profile_.frontReferenceOffset
        : (direction_ == Rear ? &profile_.rearReferenceOffset
           : (direction_ == Left ? &profile_.leftReferenceOffset
                                  : &profile_.rightReferenceOffset));
    offset->x = referencePoint_[0]->value();
    offset->y = referencePoint_[1]->value();
    offset->z = referencePoint_[2]->value();
    normalizeProfileReferences(&profile_, vehicleModel_);
    current->cloudSources.clear();
    for (const QString& source : QStringList{"fused", "main", "top", "left",
                                             "right", "bleft", "bright"}) {
      const auto* check = cloudSourceChecks_.value(source, nullptr);
      if (check && check->isChecked()) current->cloudSources.append(source);
    }
  }
  profile_.rearEnabled = profile_.rearLeftFork.enabled || profile_.rearRightFork.enabled;
  if (auto* box = selectedBox(decelBoxes(), selectedDecelKey_)) {
    box->enabled = decelBoxEnabled_->isChecked();
    readBox(decel_, box->box);
    box->box.recommendedSpeedKmh = decelSpeed_->value();
  }
  if (auto* box = selectedBox(stopBoxes(), selectedStopKey_)) {
    box->enabled = stopBoxEnabled_->isChecked();
    readBox(stop_, box->box);
  }
}

void MainWindow::changeDirection(int index){
  if(editorReady_) readEditor();
  editorReady_=false;
  if(index==0) direction_=Front;
  else if(index==1) direction_=Rear;
  else if(index==2) direction_=Left;
  else direction_=Right;
  showCurrentDirection();
  editorReady_=true;
  if(preview_) preview_->setBodyZones(profile_);
}
void MainWindow::changeRearFork(int index){
  if (direction_ != Rear) return;
  if (editorReady_) readEditor();
  editorReady_ = false;
  rearFork_ = index == 1 ? RightFork : LeftFork;
  showCurrentDirection();
  editorReady_ = true;
  if (preview_) preview_->setBodyZones(profile_);
}
void MainWindow::updateTotalLength(){totalLength_->setValue(routeDecel_[L]->value()+routeStop_[L]->value());}
// 草稿检查展示布局建议；基础数据错误仍阻断。 / Report advisory layout issues separately.
void MainWindow::validateProfile() {
  if ((mode_ != EditTemplate && mode_ != Training) || !draftAvailable_) {
    operationResult(QStringLiteral("请先进入编辑模式并载入模板"), true);
    return;
  }
  readEditor(); readFilterEditor();
  QString error;
  if (!validateDraft(&error)) { operationResult(QStringLiteral("参数校验失败：") + error, true); return; }
  const QStringList warnings = draftWarnings();
  if (warnings.isEmpty()) { operationResult(QStringLiteral("草稿参数校验通过")); return; }
  QMessageBox box(QMessageBox::Warning, QStringLiteral("草稿校验警告"),
      warnings.join(QStringLiteral("\n")) + QStringLiteral("\n\n以上为操作提示，可继续提交或保存。"), QMessageBox::NoButton, this);
  box.addButton(QStringLiteral("确定"), QMessageBox::AcceptRole);
  box.exec();
}

// 汇总非阻断警告，不改变输入几何。 / Collect advisory warnings without changing geometry.
QStringList MainWindow::draftWarnings() const {
  QStringList warnings = ProfileModel::missingSafetyBoxWarnings(profile_);
  warnings.append(ProfileModel::rearForkInputWarnings(profile_));
  auto protection = draftProtection_;
  applyProfileToProtectionSnapshot(profile_, vehicleModel_, &protection);
  for (const auto& warning : forklift_perception_business::protection_validation::geometryWarnings(protection))
    warnings.append(translateConsoleMessage(QString::fromStdString(warning)));
  warnings.removeDuplicates();
  return warnings;
}

// 每次操作统一确认一次；取消不发送服务请求。 / Confirm once before sending a service request.
bool MainWindow::confirmDraftWarnings(const QString& action) {
  const QStringList warnings = draftWarnings();
  if (warnings.isEmpty()) return true;
  QMessageBox box(QMessageBox::Warning, QStringLiteral("参数操作警告"),
      warnings.join(QStringLiteral("\n")) + QStringLiteral("\n\n是否继续%1？").arg(action), QMessageBox::NoButton, this);
  auto* proceed = box.addButton(QStringLiteral("继续%1").arg(action), QMessageBox::AcceptRole);
  auto* cancel = box.addButton(QStringLiteral("取消"), QMessageBox::RejectRole);
  box.setDefaultButton(cancel);
  box.exec();
  return box.clickedButton() == proceed;
}

#if 0  // Legacy local YAML save/archive actions retained for reference.
void MainWindow::saveProfile(){if(mode_!=EditTemplate||!draftAvailable_){operationResult("请先进入编辑模式并载入模板", true);return;}readEditor();QString error;if(currentFile_.isEmpty()){operationResult("本地草稿路径不可用", true);return;}if(!ProfileModel::saveFile(currentFile_,profile_,error))operationResult("保存失败: "+error, true);else message("已保存本地防护草稿；运行参数未改变");}
#endif
void MainWindow::applyCurrentProfile(){
  if (isOperatingConditionSuite(editingSuiteId_)) { operationResult(QStringLiteral("工况套件仅允许保存，由 Business 自动合成"), true); return; }
  if (mode_ == Training) {
    operationResult(QStringLiteral("训练模式禁止提交到 Business；请使用保存参数套件"), true);
    return;
  }
  if (!ensureEditorChangesAllowed()) return;
  const uint64_t editToken = ros_->runtimeEditToken();
  if (mode_ != EditTemplate || !draftAvailable_) {
    operationResult("请先进入编辑模式并载入模板", true);
    return;
  }
  if (pendingApplyRequest_ != 0 || pendingRevision_ != 0) {
    operationResult(QStringLiteral("已有 Apply 操作正在执行"), true);
    return;
  }
  readEditor();
  readFilterEditor();
  forklift_perception_business::ForkliftPerceptionFilterConfigSnapshot currentFilter;
  forklift_perception_business::Forklift3DProtectionConfigSnapshot currentProtection;
  forklift_perception_business::ForkliftTrajectoryEvaluatorConfigSnapshot currentEvaluator;
  QString currentError;
  if (!ros_ || !ros_->currentConfig(&currentFilter, &currentProtection,
                                    &currentEvaluator, &currentError)) {
    operationResult(QStringLiteral("提交前无法确认三个运行节点共同回显：") + currentError,
                   true);
    return;
  }
  runtimeRevision_ = currentFilter.config_revision;
  if (draftBaseStale_ || runtimeRevision_ != draftBaseRevision_) {
    draftBaseStale_ = true;
    draftStatus_->setText(QStringLiteral("草稿基线 rev %1；当前运行 rev %2，请先刷新并确认")
        .arg(static_cast<qulonglong>(draftBaseRevision_))
        .arg(static_cast<qulonglong>(runtimeRevision_)));
    operationResult(QStringLiteral("提交已阻止：草稿基线 rev %1 与当前运行 rev %2 不一致")
        .arg(static_cast<qulonglong>(draftBaseRevision_))
        .arg(static_cast<qulonglong>(runtimeRevision_)), true);
    return;
  }
  QString error;
  if (!validateDraft(&error)) {
    operationResult("参数校验失败: " + error, true);
    return;
  }
  if (!confirmDraftWarnings(QStringLiteral("提交"))) return;
  if (!ensureEditorChangesAllowed(editToken)) return;
  if (!ros_->currentConfig(&currentFilter, &currentProtection,
                           &currentEvaluator, &currentError) ||
      currentFilter.config_revision != draftBaseRevision_) {
    draftBaseStale_ = true;
    operationResult(QStringLiteral("确认期间运行 revision 再次变化，提交已阻止；请刷新并确认基线"), true);
    return;
  }
  protectionFromProfile();
  evaluatorFromProfile();
  pendingApplyRequest_ = nextRequestId();
  applyButton_->setEnabled(false);
  applyTimeout_->start(2000);
  ros_->requestApplyConfig(pendingApplyRequest_, draftFilter_, draftProtection_,
                           draftEvaluator_, draftBaseRevision_, editToken);
  message(QStringLiteral("正在向 Business 提交配置，等待响应"));
}

void MainWindow::saveAsNewProfile() {
  if (mode_ == Training) {
    operationResult(QStringLiteral("训练模式禁止新建套件"), true);
    return;
  }
  saveAsNewProfileInteractive();
}

bool MainWindow::saveAsNewProfileInteractive() {
  if (isOperatingConditionSuite(editingSuiteId_)) { operationResult(QStringLiteral("固定工况套件不允许复制为基础套件"), true); return false; }
  if (!ensureEditorChangesAllowed()) return false;
  const uint64_t editToken = ros_->runtimeEditToken();
  if (pendingProfileDeleteRequest_ != 0) {
    operationResult(QStringLiteral("删除参数套件正在执行，请等待完成"), true);
    return false;
  }
  if (mode_ != EditTemplate || !draftAvailable_) {
    operationResult("请先进入编辑模式并载入模板", true);
    return false;
  }
  readEditor();
  readFilterEditor();
  QString validation_error;
  if (!validateDraft(&validation_error)) {
    operationResult("参数校验失败: " + validation_error, true);
    return false;
  }
  if (!confirmDraftWarnings(QStringLiteral("保存"))) return false;
  if (!ensureEditorChangesAllowed(editToken)) return false;
  profile_.description = suiteDescriptionEdit_ ? suiteDescriptionEdit_->toPlainText() : profile_.description;
  protectionFromProfile();
  evaluatorFromProfile();

  bool accepted = false;
  const QString profile_id = QInputDialog::getText(
      this, QStringLiteral("另存为新参数集"),
      QStringLiteral("新参数集 ID（字母、数字、_、-）:"),
      QLineEdit::Normal, QString(), &accepted).trimmed();
  if (!accepted || profile_id.isEmpty()) return false;
  if (!ensureEditorChangesAllowed(editToken)) return false;
  const QString display_name = QInputDialog::getText(
      this, QStringLiteral("另存为新参数集"),
      QStringLiteral("显示名称:"), QLineEdit::Normal, profile_id,
      &accepted).trimmed();
  if (!accepted || display_name.isEmpty()) return false;
  if (!ensureEditorChangesAllowed(editToken)) return false;

  pendingProfileCreateRequest_ = nextRequestId();
  // 请求序号隔离超时与迟到响应。 / Request token prevents duplicate late results.
  QTimer::singleShot(10000, this, [this, request = pendingProfileCreateRequest_] {
    if (pendingProfileCreateRequest_ != request) return;
    pendingProfileCreateRequest_ = 0;
    updateSaveSuiteUi();
    operationResult(QStringLiteral("新建参数套件超时，请检查配置管理服务；草稿已保留"), true);
  });
  pendingProfileCreateId_ = profile_id;
  ros_->requestCreateProfile(pendingProfileCreateRequest_, profile_id,
                             display_name, draftFilter_, draftProtection_,
                             draftEvaluator_, editToken);
  updateSaveSuiteUi();
  message(QStringLiteral("正在保存新参数集 %1…").arg(profile_id));
  return true;
}

void MainWindow::handleApplyFinished(qulonglong requestId, bool success,
                                     qulonglong publishedRevision,
                                     const QString& error) {
  if (requestId != pendingApplyRequest_) return;
  pendingApplyRequest_ = 0;
  if (!success) {
    if (applyTimeout_) applyTimeout_->stop();
    updateEditorPermissions();
    if (error == QStringLiteral("REVISION_CONFLICT")) {
      const qulonglong current = publishedRevision != 0
          ? publishedRevision : static_cast<qulonglong>(runtimeRevision_);
      runtimeRevision_ = static_cast<uint64_t>(current);
      draftBaseStale_ = true;
      draftStatus_->setText(QStringLiteral("草稿基线 rev %1 已过期；Business 当前 rev %2")
          .arg(static_cast<qulonglong>(draftBaseRevision_)).arg(current));
      operationResult(QStringLiteral("提交被拒绝：草稿基线 rev %1，Business 当前 rev %2；草稿已保留，请刷新并确认新基线")
          .arg(static_cast<qulonglong>(draftBaseRevision_)).arg(current), true);
    } else {
      operationResult("提交失败: " + error, true);
    }
    return;
  }
  pendingRevision_ = static_cast<uint64_t>(publishedRevision);
  if (applyTimeout_) applyTimeout_->start(2000);
  loadEffectiveConfiguration();
  message(QStringLiteral("Business 已发布 revision %1，等待三个运行节点回显")
      .arg(publishedRevision));
}

void MainWindow::handleProfileCreateFinished(qulonglong requestId, bool success,
                                             const QString& error) {
  if (requestId != pendingProfileCreateRequest_) return;
  pendingProfileCreateRequest_ = 0;
  const QString profileId = pendingProfileCreateId_;
  pendingProfileCreateId_.clear();
  if (!success) {
    updateSaveSuiteUi();
    operationResult("新参数集保存失败: " + error, true);
    return;
  }
  QString descriptionError;
  if (!saveSuiteDescription(profileId, 2, false, profile_.description, &descriptionError)) {
    operationResult(QStringLiteral("参数集已保存，但备注写入失败：%1").arg(descriptionError), true);
    updateSaveSuiteUi();
    return;
  }
  setDraftDirty(false);
  updateSaveSuiteUi();
  loadTemplateList();
  operationResult(QStringLiteral("已保存新参数集 %1 v2；当前运行参数未改变，未自动切换编辑套件")
              .arg(profileId));
}

void MainWindow::handleSuiteSaveFinished(qulonglong requestId, bool success,
                                         const QString& error) {
  if (requestId != pendingSuiteSaveRequest_) return;
  pendingSuiteSaveRequest_ = 0;
  if (!success) {
    updateSaveSuiteUi();
    operationResult("保存参数套件失败: " + error, true);
    return;
  }
  QString descriptionError;
  if (!saveSuiteDescription(editingSuiteId_, editingSuiteVersion_, editingSuiteIsTemplate_, profile_.description, &descriptionError)) {
    operationResult(QStringLiteral("参数已保存，但备注写入失败：%1").arg(descriptionError), true);
    updateSaveSuiteUi();
    return;
  }
  setDraftDirty(false);
  operationResult(QStringLiteral("已保存 %1 v%2；运行状态未改变")
              .arg(editingSuiteId_).arg(editingSuiteVersion_));
}
#if 0  // Legacy local Profile archive actions retained for reference.
void MainWindow::saveAsProfile(){
  const QString name = QInputDialog::getText(this, "另存为新参数集", "参数集名称（字母、数字、_、-）:").trimmed();
  if(name.isEmpty()) return;
  if(!isProfileDirectoryName(name)) {
    QMessageBox::warning(this, "名称无效", "参数集名称须以字母或数字开头，只能包含字母、数字、下划线和连字符。");
    return;
  }
  if(QFileInfo::exists(QDir(profilesDirectory_).filePath(name))) {
    QMessageBox::warning(this, "参数集已存在", "同名参数集已存在，请使用“覆盖选中参数集”。");
    return;
  }
  saveProfileDirectory(name, false);
}

void MainWindow::replaceProfile(){
  if(!savedProfileSelector_ || savedProfileSelector_->currentIndex() < 0) {
    QMessageBox::warning(this, "未选择参数集", "请先选择要覆盖的参数集。");
    return;
  }
  const QString name = savedProfileSelector_->currentData().toString();
  if(!isProfileDirectoryName(name)) {
    operationResult("选择的参数集名称无效", true);
    return;
  }
  const auto answer = QMessageBox::question(
      this, "覆盖参数集", QString("将使用当前参数完整替换 profiles/%1，是否继续？").arg(name),
      QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
  if(answer != QMessageBox::Yes) return;
  saveProfileDirectory(name, true);
}

bool MainWindow::saveProfileDirectory(const QString& name, bool replace){
  if(currentFile_.isEmpty()) {
    operationResult("请先加载 config/current/perception.yaml", true);
    return false;
  }
  readEditor();
  QString error;
  if(!ProfileModel::validate(profile_, error)) {
    operationResult("参数校验失败: " + error, true);
    return false;
  }
  if(!isProfileDirectoryName(name)) {
    operationResult("参数集名称无效", true);
    return false;
  }
  if(!QDir().mkpath(profilesDirectory_)) {
    operationResult("无法创建参数集目录: " + profilesDirectory_, true);
    return false;
  }

  const QDir profiles(profilesDirectory_);
  const QString targetPath = profiles.filePath(name);
  const QFileInfo targetInfo(targetPath);
  if(targetInfo.exists() && !replace) {
    operationResult("参数集已存在: profiles/" + name, true);
    return false;
  }

  const QString stagingName = "." + name + ".saving";
  const QString stagingPath = profiles.filePath(stagingName);
  if(QFileInfo::exists(stagingPath)) {
    operationResult("发现未完成的参数集存档，请检查目录: " + stagingPath, true);
    return false;
  }
  if(!copyDirectoryContents(currentDirectory_, stagingPath, error) ||
     !ProfileModel::saveFile(QDir(stagingPath).filePath("perception.yaml"), profile_, error)) {
    operationResult("保存参数集失败: " + error, true);
    return false;
  }

  if(targetInfo.exists()) {
    const bool removed = targetInfo.isDir() ? QDir(targetPath).removeRecursively()
                                            : QFile::remove(targetPath);
    if(!removed) {
      operationResult("无法替换参数集: profiles/" + name, true);
      return false;
    }
  }
  if(!QDir(profilesDirectory_).rename(stagingName, name)) {
    operationResult("参数集已生成，但无法完成存档: " + stagingPath, true);
    return false;
  }
  refreshProfileList();
  const int index = savedProfileSelector_->findData(name);
  if(index >= 0) savedProfileSelector_->setCurrentIndex(index);
  message("已保存参数集: profiles/" + name);
  return true;
}
#endif
// 用户操作结果，未知错误仅在展开详情中保留原文。 / Operator result with raw diagnostic details.
void MainWindow::operationResult(const QString& value, bool error) {
  const QString translated = translateConsoleMessage(value);
  message(translated, error);
  QMessageBox box(error ? QMessageBox::Warning : QMessageBox::Information,
      error ? QStringLiteral("操作失败") : QStringLiteral("操作结果"),
      translated, QMessageBox::NoButton, this);
  box.addButton(QStringLiteral("确定"), QMessageBox::AcceptRole);
  if (translated != value) box.setDetailedText(value);
  box.exec();
}
// 更新非弹窗消息；自动回显不得触发弹窗。 / Update passive message only.
void MainWindow::message(const QString& value, bool error) {
  message_->setText(value);
  message_->setStyleSheet(error ? "color:#f25f5c;" : "color:#5cd68c;");
}
// 仅修改灯颜色和提示，名称及几何保持固定。 / Update color/detail without changing geometry.
void MainWindow::updateIndicator(int index, const IndicatorState& state) {
  if (index < 0 || index >= 8) return;
  auto* label = indicators_[index];
  if (!label) return;
  updateIndicatorLabel(label, state);
}

void MainWindow::showRosEvent(const QString& value){message(value);}
}
