#include "ant_ui/ui/deployment_page.h"

#include "ant_ui/platform/window_embedder.h"

#include <QApplication>
#include <QDateTime>
#include <QDockWidget>
#include <QFont>
#include <QFrame>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QStackedWidget>
#include <QTableWidget>
#include <QTextCursor>
#include <QTreeWidget>
#include <QTreeWidgetItem>
#include <QVBoxLayout>

namespace ant_ui
{
namespace ui
{
namespace
{

QLabel* makeCaption(const QString& text, QWidget* parent)
{
  QLabel* label = new QLabel(text, parent);
  label->setStyleSheet(QStringLiteral("color:#7a8795; font-size:11px;"));
  return label;
}

QWidget* makeDockHeader(const QString& title, const QString& hint, QWidget* parent)
{
  QWidget* header = new QWidget(parent);
  QHBoxLayout* layout = new QHBoxLayout(header);
  layout->setContentsMargins(10, 5, 8, 5);
  QLabel* label = new QLabel(title, header);
  label->setStyleSheet(QStringLiteral("font-weight:600; color:#27384a;"));
  layout->addWidget(label);
  layout->addStretch();
  if (!hint.isEmpty())
  {
    QLabel* hintLabel = new QLabel(hint, header);
    hintLabel->setStyleSheet(QStringLiteral("color:#8794a2; font-size:11px;"));
    layout->addWidget(hintLabel);
  }
  return header;
}

QPlainTextEdit* makeLogView(QWidget* parent)
{
  QPlainTextEdit* view = new QPlainTextEdit(parent);
  view->setReadOnly(true);
  view->setMaximumBlockCount(2000);
  view->setFrameShape(QFrame::NoFrame);
  QFont font(QStringLiteral("monospace"));
  font.setStyleHint(QFont::TypeWriter);
  font.setPointSize(9);
  view->setFont(font);
  view->setStyleSheet(QStringLiteral("background:#ffffff; color:#35475a;"));
  return view;
}

}  // namespace

DeploymentPage::DeploymentPage(const QString& listenText, QWidget* parent)
  : ModuleWindow(parent)
  , startButton_(nullptr)
  , stopButton_(nullptr)
  , embedButton_(nullptr)
  , settingsButton_(nullptr)
  , processLabel_(nullptr)
  , listenLabel_(nullptr)
  , embedLabel_(nullptr)
  , stack_(nullptr)
  , embedder_(nullptr)
  , liveTopic_(nullptr)
  , liveType_(nullptr)
  , liveRoute_(nullptr)
  , liveTime_(nullptr)
  , liveTable_(nullptr)
  , liveDetail_(nullptr)
  , commLog_(nullptr)
  , processLog_(nullptr)
{
  buildCentral();
  buildDocks();
  setListenState(listenText, false, 0);
  setProcessState(QStringLiteral("未启动"), false, 0);
  setEmbedState(QStringLiteral("未嵌入"));
  saveDefaultLayout();
}

void DeploymentPage::buildCentral()
{
  QWidget* central = new QWidget(this);
  QVBoxLayout* layout = new QVBoxLayout(central);
  layout->setContentsMargins(10, 8, 10, 10);
  layout->setSpacing(8);

  layout->addWidget(buildControlBar());

  stack_ = new QStackedWidget(central);

  QWidget* placeholder = new QWidget(stack_);
  QVBoxLayout* placeholderLayout = new QVBoxLayout(placeholder);
  placeholderLayout->setContentsMargins(24, 40, 24, 40);
  placeholderLayout->setSpacing(10);
  placeholderLayout->addStretch();
  // 单进程形态：编辑器已编进本程序，不再有 roslaunch / 窗口嵌入。
  QLabel* hint = new QLabel(tr("地图视图"), placeholder);
  hint->setAlignment(Qt::AlignCenter);
  hint->setStyleSheet(QStringLiteral("font-size:18px; font-weight:600; color:#27384a;"));
  QLabel* sub = new QLabel(
      tr("当前构建未包含部署工具源码，无法在页内编辑地图。\n"
         "可点击下方按钮打开只读地图视图；本程序同时监听端口，系统侧可直接下发话题数据。"),
      placeholder);
  sub->setAlignment(Qt::AlignCenter);
  sub->setStyleSheet(QStringLiteral("color:#7a8795;"));
  placeholderLayout->addWidget(hint);
  placeholderLayout->addWidget(sub);

  QPushButton* openMapButton = new QPushButton(tr("打开地图视图…"), placeholder);
  openMapButton->setFixedWidth(180);
  connect(openMapButton, &QPushButton::clicked, this, &DeploymentPage::openMapViewRequested);
  placeholderLayout->addWidget(openMapButton, 0, Qt::AlignCenter);
  placeholderLayout->addStretch();
  stack_->addWidget(placeholder);

  embedder_ = new launcher::WindowEmbedder(stack_);
  stack_->addWidget(embedder_);
  stack_->setCurrentIndex(0);

  layout->addWidget(stack_, 1);
  setCentralWidget(central);
}

QWidget* DeploymentPage::buildControlBar()
{
  QWidget* bar = new QWidget(this);
  QHBoxLayout* layout = new QHBoxLayout(bar);
  layout->setContentsMargins(2, 0, 2, 0);
  layout->setSpacing(8);

  // 启动/停止/切换独立窗口三个按钮不再显示：编辑器由主窗口自动拉起并默认嵌入，
  // 保留成员为空指针，setProcessState/setEmbedState 中的判空逻辑会自动跳过。
  settingsButton_ = new QPushButton(tr("监听设置"), bar);

  processLabel_ = new QLabel(bar);
  listenLabel_ = new QLabel(bar);
  embedLabel_ = new QLabel(bar);
  processLabel_->setStyleSheet(QStringLiteral("color:#526274;"));
  listenLabel_->setStyleSheet(QStringLiteral("color:#526274;"));
  embedLabel_->setStyleSheet(QStringLiteral("color:#526274;"));

  layout->addWidget(settingsButton_);
  layout->addSpacing(12);
  layout->addWidget(processLabel_);
  layout->addSpacing(12);
  layout->addWidget(listenLabel_);
  layout->addStretch();
  layout->addWidget(embedLabel_);

  connect(settingsButton_, &QPushButton::clicked, this, &DeploymentPage::listenSettingsRequested);

  return bar;
}

void DeploymentPage::buildDocks()
{
  QTreeWidget* tree = new QTreeWidget(this);
  tree->setHeaderHidden(true);
  tree->setIndentation(18);
  const auto addGroup = [tree](const QString& name, const QStringList& children) {
    QTreeWidgetItem* group = new QTreeWidgetItem(tree, {name});
    group->setIcon(0, QApplication::style()->standardIcon(QStyle::SP_DirIcon));
    group->setExpanded(true);
    for (const QString& child : children)
    {
      QTreeWidgetItem* item = new QTreeWidgetItem(group, {child});
      item->setIcon(0, QApplication::style()->standardIcon(QStyle::SP_FileIcon));
    }
  };
  addGroup(tr("地图资源"), {tr("A区仓库.map"), tr("障碍物层"), tr("禁行区"), tr("交通管制区"),
                            tr("叉车取放货区域"), tr("货架识别区")});
  addGroup(tr("点位资源"), {tr("站点"), tr("路线"), tr("任务序列"), tr("互斥区域"),
                            tr("门禁 / 对接设备")});
  addGroup(tr("机器人配置"), {tr("叉车底盘模型"), tr("激光 / 相机"), tr("叉齿 / 编码器"),
                              tr("安全 IO"), tr("标定参数")});
  // 默认全部隐藏：中央画布只显示嵌入的工具软件窗体。
  // 需要时可在「窗口」菜单里逐个打开（资源树 / 实时数据 / 通信日志 / 编辑器输出）。
  QDockWidget* resourcesDock = addModuleDock(
      tr("资源树"), QStringLiteral("deploymentResourcesDock"), tree, Qt::LeftDockWidgetArea);
  resourcesDock->hide();

  QDockWidget* liveDock = addModuleDock(tr("实时数据"),
                                        QStringLiteral("deploymentLiveDock"), buildLiveDock(),
                                        Qt::RightDockWidgetArea);
  liveDock->hide();

  QDockWidget* commDock = addModuleDock(tr("通信日志"),
                                        QStringLiteral("deploymentCommDock"),
                                        buildCommLogDock(), Qt::BottomDockWidgetArea);
  commDock->hide();

  QWidget* processPanel = new QWidget(this);
  QVBoxLayout* processLayout = new QVBoxLayout(processPanel);
  processLayout->setContentsMargins(8, 6, 8, 8);
  processLog_ = makeLogView(processPanel);
  processLayout->addWidget(processLog_);
  QDockWidget* processDock = addModuleDock(tr("编辑器输出"),
                                           QStringLiteral("deploymentProcessDock"), processPanel,
                                           Qt::BottomDockWidgetArea);
  processDock->hide();
}

QWidget* DeploymentPage::buildLiveDock()
{
  QWidget* panel = new QWidget(this);
  QVBoxLayout* layout = new QVBoxLayout(panel);
  layout->setContentsMargins(10, 8, 10, 8);
  layout->setSpacing(6);

  liveTopic_ = new QLabel(tr("等待数据…"), panel);
  liveTopic_->setStyleSheet(QStringLiteral("font-weight:600; color:#27384a;"));
  liveType_ = makeCaption(tr("msg_type: -"), panel);
  liveRoute_ = makeCaption(tr("路由: -"), panel);
  liveTime_ = makeCaption(tr("时间: -"), panel);

  layout->addWidget(liveTopic_);
  layout->addWidget(liveType_);
  layout->addWidget(liveRoute_);
  layout->addWidget(liveTime_);

  liveTable_ = new QTableWidget(0, 2, panel);
  liveTable_->setHorizontalHeaderLabels({tr("字段"), tr("值")});
  liveTable_->verticalHeader()->hide();
  liveTable_->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
  liveTable_->setEditTriggers(QAbstractItemView::NoEditTriggers);
  liveTable_->setSelectionMode(QAbstractItemView::NoSelection);
  liveTable_->setAlternatingRowColors(true);
  liveTable_->setShowGrid(false);
  liveTable_->setMinimumHeight(180);
  layout->addWidget(liveTable_, 1);

  layout->addWidget(makeCaption(tr("完整 content"), panel));
  liveDetail_ = makeLogView(panel);
  liveDetail_->setMinimumHeight(120);
  liveDetail_->setPlainText(tr("暂无数据"));
  layout->addWidget(liveDetail_, 1);

  return panel;
}

QWidget* DeploymentPage::buildCommLogDock()
{
  QWidget* panel = new QWidget(this);
  QVBoxLayout* layout = new QVBoxLayout(panel);
  layout->setContentsMargins(8, 6, 8, 8);
  layout->setSpacing(4);

  QWidget* header = new QWidget(panel);
  QHBoxLayout* headerLayout = new QHBoxLayout(header);
  headerLayout->setContentsMargins(0, 0, 0, 0);
  headerLayout->addWidget(makeCaption(tr("RX 收帧 / ERR 错误 / INFO 状态"), header));
  headerLayout->addStretch();
  QPushButton* clear = new QPushButton(tr("清空"), header);
  clear->setFlat(true);
  headerLayout->addWidget(clear);
  connect(clear, &QPushButton::clicked, this, [this]() {
    clearCommLog();
    appendCommLog(QStringLiteral("INFO"), tr("日志已清空"));
  });

  commLog_ = makeLogView(panel);
  layout->addWidget(header);
  layout->addWidget(commLog_);
  return panel;
}

void DeploymentPage::appendCommLog(const QString& channel, const QString& text)
{
  if (commLog_ == nullptr)
  {
    return;
  }
  const QString stamp = QDateTime::currentDateTime().toString(QStringLiteral("HH:mm:ss.zzz"));
  commLog_->appendPlainText(QStringLiteral("[%1] %2  %3").arg(stamp, channel, text));
}

void DeploymentPage::clearCommLog()
{
  if (commLog_ != nullptr)
  {
    commLog_->clear();
  }
}

void DeploymentPage::appendProcessOutput(const QString& text)
{
  if (processLog_ == nullptr)
  {
    return;
  }
  processLog_->moveCursor(QTextCursor::End);
  processLog_->insertPlainText(text);
}

void DeploymentPage::setListenState(const QString& text, bool listening, int clients)
{
  if (listenLabel_ == nullptr)
  {
    return;
  }
  listenLabel_->setText(QStringLiteral("%1 · 客户端 %2").arg(text).arg(clients));
  listenLabel_->setStyleSheet(listening ? QStringLiteral("color:#31935e;")
                                        : QStringLiteral("color:#d28732;"));
}

void DeploymentPage::setProcessState(const QString& text, bool running, qint64 pid)
{
  if (processLabel_ == nullptr)
  {
    return;
  }
  processLabel_->setText(pid > 0 ? QStringLiteral("%1 · PID %2").arg(text).arg(pid) : text);
  processLabel_->setStyleSheet(running ? QStringLiteral("color:#31935e;")
                                       : QStringLiteral("color:#526274;"));
  if (startButton_ != nullptr)
  {
    startButton_->setEnabled(!running);
  }
  if (stopButton_ != nullptr)
  {
    stopButton_->setEnabled(running);
  }
  if (embedButton_ != nullptr)
  {
    embedButton_->setEnabled(running);
  }
}

void DeploymentPage::setEmbedState(const QString& text)
{
  if (embedLabel_ == nullptr)
  {
    return;
  }
  embedLabel_->setText(text);
  if (embedButton_ != nullptr && embedder_ != nullptr)
  {
    embedButton_->setText(embedder_->embedded() ? tr("切换独立窗口") : tr("嵌入到本页"));
  }
}

void DeploymentPage::setEmbeddedMode(bool embedded)
{
  if (stack_ == nullptr)
  {
    return;
  }
  stack_->setCurrentIndex(embedded ? 1 : 0);
}

void DeploymentPage::showMessagePanel(const QString& topic, const QString& msgType,
                                      const QString& routeText,
                                      const QList<QPair<QString, QString>>& fields,
                                      const QString& detail)
{
  if (liveTopic_ == nullptr)
  {
    return;
  }
  liveTopic_->setText(topic.isEmpty() ? tr("等待数据…") : topic);
  liveType_->setText(QStringLiteral("msg_type: %1").arg(msgType.isEmpty() ? QStringLiteral("-") : msgType));
  liveRoute_->setText(QStringLiteral("路由: %1").arg(routeText));
  liveTime_->setText(QStringLiteral("时间: %1")
                         .arg(QDateTime::currentDateTime().toString(QStringLiteral("HH:mm:ss.zzz"))));

  liveTable_->setRowCount(fields.size());
  for (int row = 0; row < fields.size(); ++row)
  {
    liveTable_->setItem(row, 0, new QTableWidgetItem(fields.at(row).first));
    liveTable_->setItem(row, 1, new QTableWidgetItem(fields.at(row).second));
  }
  liveDetail_->setPlainText(detail.isEmpty() ? QStringLiteral("{}") : detail);
}

}  // namespace ui
}  // namespace ant_ui
