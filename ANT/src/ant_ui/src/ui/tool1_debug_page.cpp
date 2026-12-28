#include "ant_ui/ui/tool1_debug_page.h"

#include <QAbstractItemView>
#include <QCheckBox>
#include <QColor>
#include <QComboBox>
#include <QDateTime>
#include <QFont>
#include <QFontDatabase>
#include <QFormLayout>
#include <QFrame>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QItemSelectionModel>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QJsonValue>
#include <QLabel>
#include <QLineEdit>
#include <QModelIndex>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QScrollBar>
#include <QSet>
#include <QShowEvent>
#include <QSignalBlocker>
#include <QSplitter>
#include <QStringList>
#include <QTabWidget>
#include <QTableWidget>
#include <QTableWidgetItem>
#include <QTimer>
#include <QVBoxLayout>

#include <algorithm>

namespace ant_ui
{
namespace ui
{
namespace
{

constexpr int kMaxEventRows = 1000;
constexpr int kHexDisplayBytes = 16 * 1024;
constexpr int kRefreshIntervalMs = 150;

QLabel* makeCaption(const QString& text, QWidget* parent)
{
  QLabel* label = new QLabel(text, parent);
  label->setStyleSheet(QStringLiteral("color:#7a8795; font-size:11px;"));
  label->setWordWrap(true);
  return label;
}

QLabel* makeValueLabel(QWidget* parent)
{
  QLabel* label = new QLabel(QStringLiteral("-"), parent);
  label->setTextInteractionFlags(Qt::TextSelectableByMouse);
  label->setWordWrap(true);
  label->setStyleSheet(QStringLiteral("color:#35475a;"));
  return label;
}

QPlainTextEdit* makeTextView(QWidget* parent, const QString& objectName)
{
  QPlainTextEdit* view = new QPlainTextEdit(parent);
  view->setObjectName(objectName);
  view->setReadOnly(true);
  view->setLineWrapMode(QPlainTextEdit::NoWrap);
  QFont font = QFontDatabase::systemFont(QFontDatabase::FixedFont);
  font.setPointSize(9);
  view->setFont(font);
  view->setStyleSheet(
      QStringLiteral("background:#ffffff; color:#35475a; border:1px solid #e3e8ee;"));
  return view;
}

QTableWidget* makeTable(const QString& objectName, const QStringList& headers, QWidget* parent)
{
  QTableWidget* table = new QTableWidget(0, headers.size(), parent);
  table->setObjectName(objectName);
  table->setHorizontalHeaderLabels(headers);
  table->verticalHeader()->hide();
  table->setEditTriggers(QAbstractItemView::NoEditTriggers);
  table->setSelectionBehavior(QAbstractItemView::SelectRows);
  table->setSelectionMode(QAbstractItemView::SingleSelection);
  table->setAlternatingRowColors(true);
  table->setShowGrid(false);
  table->setSortingEnabled(false);
  table->setWordWrap(false);
  QFont tableFont = table->font();
  tableFont.setPointSize(9);
  table->setFont(tableFont);
  table->horizontalHeader()->setHighlightSections(false);
  table->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
  for (int column = 1; column < headers.size(); ++column)
  {
    table->horizontalHeader()->setSectionResizeMode(column, QHeaderView::ResizeToContents);
  }
  table->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
  return table;
}

QString timeText(qint64 milliseconds)
{
  if (milliseconds <= 0)
  {
    return QStringLiteral("-");
  }
  return QDateTime::fromMSecsSinceEpoch(milliseconds)
      .toString(QStringLiteral("HH:mm:ss.zzz"));
}

QString durationText(qint64 milliseconds)
{
  if (milliseconds < 0)
  {
    return QStringLiteral("-");
  }
  const qint64 totalSeconds = milliseconds / 1000;
  if (totalSeconds >= 3600)
  {
    return QStringLiteral("%1h %2m").arg(totalSeconds / 3600).arg((totalSeconds / 60) % 60);
  }
  if (totalSeconds >= 60)
  {
    return QStringLiteral("%1m %2s").arg(totalSeconds / 60).arg(totalSeconds % 60);
  }
  return QStringLiteral("%1s").arg(totalSeconds);
}

QString prettyJson(const QByteArray& compact)
{
  if (compact.isEmpty())
  {
    return QStringLiteral("（空）");
  }
  QJsonParseError error{};
  const QJsonDocument document = QJsonDocument::fromJson(compact, &error);
  if (error.error == QJsonParseError::NoError)
  {
    if (document.isObject())
    {
      return QString::fromUtf8(document.toJson(QJsonDocument::Indented));
    }
    if (document.isArray())
    {
      return QString::fromUtf8(document.toJson(QJsonDocument::Indented));
    }
  }
  return QString::fromUtf8(compact);
}

QString singleLine(const QString& text, int maxChars = 240)
{
  QString result = text.simplified();
  if (result.size() > maxChars)
  {
    result = result.left(maxChars) + QStringLiteral("…");
  }
  return result;
}

QString frameRouteText(const debug::DebugFrame& frame)
{
  if (debug::DebugFrameStore::isControlOperation(frame.operation))
  {
    return QStringLiteral("不适用（链路/整合消息）");
  }
  if (!frame.routeValid)
  {
    return frame.routeError.isEmpty() ? QStringLiteral("无效（未路由）")
                                      : QStringLiteral("无效：%1").arg(frame.routeError);
  }
  QString text = frame.routeModule.isEmpty() ? QStringLiteral("-") : frame.routeModule;
  if (!frame.routeNote.isEmpty())
  {
    text += QStringLiteral("（%1）").arg(frame.routeNote);
  }
  return text;
}

QString hexDump(const QByteArray& data, int maxBytes)
{
  if (data.isEmpty())
  {
    return QStringLiteral("（无原始字节）");
  }
  const int limit = qMin(data.size(), maxBytes);
  QStringList lines;
  lines.reserve(limit / 16 + 2);
  lines << QStringLiteral("offset    00 01 02 03 04 05 06 07  08 09 0A 0B 0C 0D 0E 0F  |ascii|");
  for (int offset = 0; offset < limit; offset += 16)
  {
    const int count = qMin(16, limit - offset);
    QString hex;
    QString ascii;
    for (int index = 0; index < 16; ++index)
    {
      if (index == 8)
      {
        hex += QLatin1Char(' ');
      }
      if (index < count)
      {
        const unsigned char byte = static_cast<unsigned char>(data.at(offset + index));
        hex += QStringLiteral("%1 ").arg(byte, 2, 16, QLatin1Char('0')).toUpper();
        ascii += (byte >= 0x20 && byte <= 0x7e) ? QChar(static_cast<ushort>(byte))
                                                 : QChar(static_cast<ushort>(0x2e));
      }
      else
      {
        hex += QStringLiteral("   ");
        ascii += QLatin1Char(' ');
      }
    }
    const QString offsetText =
        QStringLiteral("%1").arg(offset, 8, 16, QLatin1Char('0')).toUpper();
    lines << QStringLiteral("%1  %2 |%3|").arg(offsetText, hex, ascii);
  }
  if (limit < data.size())
  {
    lines << QStringLiteral("…（仅显示前 %1 字节，原始 %2 字节）").arg(limit).arg(data.size());
  }
  return lines.join(QLatin1Char('\n'));
}

}  // namespace

Tool1DebugPage::Tool1DebugPage(QWidget* parent)
  : QWidget(parent)
{
  setObjectName(QStringLiteral("tool1DebugPage"));
  setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
  buildUi();

  refreshTimer_ = new QTimer(this);
  refreshTimer_->setSingleShot(true);
  refreshTimer_->setInterval(kRefreshIntervalMs);
  connect(refreshTimer_, &QTimer::timeout, this, &Tool1DebugPage::refreshViews);

  setServerState(QString(), false, 0);
  setClientState(QString(), false, false, QStringLiteral("未连接"), -1, 0);
  setSubscriptionInfo(QString(), false, 0, false);
  refreshViews();
}

void Tool1DebugPage::buildUi()
{
  QVBoxLayout* root = new QVBoxLayout(this);
  root->setContentsMargins(10, 8, 10, 10);
  root->setSpacing(8);

  root->addWidget(buildTopBar());
  root->addWidget(buildFilterBar());

  QSplitter* splitter = new QSplitter(Qt::Horizontal, this);
  splitter->setObjectName(QStringLiteral("tool1MainSplitter"));
  splitter->addWidget(buildRosPanel());
  splitter->addWidget(buildIntegrationPanel());
  splitter->setStretchFactor(0, 3);
  splitter->setStretchFactor(1, 2);
  splitter->setSizes({900, 560});
  root->addWidget(splitter, 1);

  QWidget* footer = new QWidget(this);
  QHBoxLayout* footerLayout = new QHBoxLayout(footer);
  footerLayout->setContentsMargins(0, 0, 0, 0);
  footerLayout->setSpacing(10);
  countersLabel_ = makeCaption(QString(), footer);
  pausedLabel_ = makeCaption(QString(), footer);
  bufferLabel_ = makeCaption(QString(), footer);
  countersLabel_->setObjectName(QStringLiteral("tool1Counters"));
  pausedLabel_->setObjectName(QStringLiteral("tool1PausedHint"));
  bufferLabel_->setObjectName(QStringLiteral("tool1Buffer"));
  countersLabel_->setWordWrap(false);
  pausedLabel_->setWordWrap(false);
  bufferLabel_->setWordWrap(false);
  bufferLabel_->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
  footerLayout->addWidget(countersLabel_);
  footerLayout->addWidget(pausedLabel_);
  footerLayout->addStretch();
  footerLayout->addWidget(bufferLabel_);
  root->addWidget(footer);
}

QWidget* Tool1DebugPage::buildTopBar()
{
  QWidget* bar = new QWidget(this);
  QVBoxLayout* outer = new QVBoxLayout(bar);
  outer->setContentsMargins(0, 0, 0, 0);
  outer->setSpacing(2);

  QHBoxLayout* head = new QHBoxLayout();
  head->setContentsMargins(0, 0, 0, 0);
  head->setSpacing(10);
  QLabel* title = new QLabel(QStringLiteral("协议调试台"), bar);
  title->setStyleSheet(QStringLiteral("font-size:15px; font-weight:600; color:#27384a;"));
  QPushButton* listenButton = new QPushButton(QStringLiteral("监听设置…"), bar);
  QPushButton* connectButton = new QPushButton(QStringLiteral("连接车体…"), bar);
  connect(listenButton, &QPushButton::clicked, this, &Tool1DebugPage::listenSettingsRequested);
  connect(connectButton, &QPushButton::clicked, this, &Tool1DebugPage::connectVehicleRequested);
  head->addWidget(title);
  head->addStretch();
  head->addWidget(listenButton);
  head->addWidget(connectButton);
  outer->addLayout(head);

  QHBoxLayout* status = new QHBoxLayout();
  status->setContentsMargins(0, 0, 0, 0);
  status->setSpacing(16);
  serverLabel_ = makeValueLabel(bar);
  clientLabel_ = makeValueLabel(bar);
  serverLabel_->setWordWrap(false);
  clientLabel_->setWordWrap(false);
  serverLabel_->setObjectName(QStringLiteral("tool1ServerStatus"));
  clientLabel_->setObjectName(QStringLiteral("tool1ClientStatus"));
  status->addWidget(serverLabel_);
  status->addWidget(clientLabel_);
  status->addStretch();
  outer->addLayout(status);
  return bar;
}

QWidget* Tool1DebugPage::buildFilterBar()
{
  QWidget* bar = new QWidget(this);
  QHBoxLayout* layout = new QHBoxLayout(bar);
  layout->setContentsMargins(0, 0, 0, 0);
  layout->setSpacing(6);

  QLabel* caption = new QLabel(QStringLiteral("过滤"), bar);
  caption->setStyleSheet(QStringLiteral("color:#526274;"));

  topicCombo_ = new QComboBox(bar);
  topicCombo_->setObjectName(QStringLiteral("tool1TopicFilter"));
  topicCombo_->setMinimumWidth(220);
  topicCombo_->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
  topicCombo_->addItem(QStringLiteral("全部话题"), QString());

  operationCombo_ = new QComboBox(bar);
  operationCombo_->setObjectName(QStringLiteral("tool1OperationFilter"));
  operationCombo_->setMinimumWidth(100);
  operationCombo_->addItem(QStringLiteral("全部 op"), QString());

  modeCombo_ = new QComboBox(bar);
  modeCombo_->setObjectName(QStringLiteral("tool1ModeFilter"));
  modeCombo_->addItem(QStringLiteral("全部 mode"), QString());
  modeCombo_->addItem(QStringLiteral("data"), QStringLiteral("data"));
  modeCombo_->addItem(QStringLiteral("file"), QStringLiteral("file"));

  keywordEdit_ = new QLineEdit(bar);
  keywordEdit_->setObjectName(QStringLiteral("tool1KeywordFilter"));
  keywordEdit_->setPlaceholderText(QStringLiteral("关键字：话题 / 类型 / 载荷 / 来源"));
  keywordEdit_->setClearButtonEnabled(true);
  keywordEdit_->setMinimumWidth(220);

  problemsCheck_ = new QCheckBox(QStringLiteral("只看异常"), bar);
  problemsCheck_->setObjectName(QStringLiteral("tool1ProblemsOnly"));

  pauseButton_ = new QPushButton(QStringLiteral("继续"), bar);
  pauseButton_->setObjectName(QStringLiteral("tool1PauseButton"));
  pauseButton_->setCheckable(true);
  // 默认暂停：页面打开时先不铺缓冲帧，由用户点「继续」开始刷新。
  pauseButton_->setChecked(true);

  clearButton_ = new QPushButton(QStringLiteral("清空"), bar);
  clearButton_->setObjectName(QStringLiteral("tool1ClearButton"));

  autoScrollCheck_ = new QCheckBox(QStringLiteral("自动滚动"), bar);
  autoScrollCheck_->setObjectName(QStringLiteral("tool1AutoScroll"));
  autoScrollCheck_->setChecked(true);

  layout->addWidget(caption);
  layout->addWidget(topicCombo_);
  layout->addWidget(operationCombo_);
  layout->addWidget(modeCombo_);
  layout->addWidget(keywordEdit_, 1);
  layout->addWidget(problemsCheck_);
  layout->addWidget(pauseButton_);
  layout->addWidget(clearButton_);
  layout->addWidget(autoScrollCheck_);

  connect(topicCombo_, QOverload<int>::of(&QComboBox::currentIndexChanged), this,
          &Tool1DebugPage::applyFilter);
  connect(operationCombo_, QOverload<int>::of(&QComboBox::currentIndexChanged), this,
          &Tool1DebugPage::applyFilter);
  connect(modeCombo_, QOverload<int>::of(&QComboBox::currentIndexChanged), this,
          &Tool1DebugPage::applyFilter);
  connect(keywordEdit_, &QLineEdit::textChanged, this, &Tool1DebugPage::applyFilter);
  connect(problemsCheck_, &QCheckBox::toggled, this, &Tool1DebugPage::applyFilter);
  connect(pauseButton_, &QPushButton::toggled, this, &Tool1DebugPage::handlePauseToggled);
  connect(clearButton_, &QPushButton::clicked, this, &Tool1DebugPage::handleClear);
  return bar;
}

QWidget* Tool1DebugPage::buildRosPanel()
{
  QGroupBox* box = new QGroupBox(QStringLiteral("ROS 发送部分（op=publish 的 ROS 数据）"), this);
  QVBoxLayout* layout = new QVBoxLayout(box);
  layout->setContentsMargins(8, 8, 8, 8);
  layout->setSpacing(6);
  layout->addWidget(makeCaption(
      QStringLiteral("网关/桥接从 ROS 收到并转发的数据；tabs 依次为话题汇总、网关声明的 ROS 话题、"
                     "解析后的载荷与原始字节。"),
      box));

  QTabWidget* tabs = new QTabWidget(box);
  tabs->setObjectName(QStringLiteral("tool1RosTables"));
  topicTable_ =
      makeTable(QStringLiteral("tool1TopicTable"),
                {QStringLiteral("话题"), QStringLiteral("类型"), QStringLiteral("op/mode"),
                 QStringLiteral("帧数"), QStringLiteral("最近"), QStringLiteral("频率"),
                 QStringLiteral("异常")},
                box);
  // 话题与类型吸收剩余宽度，其余列按内容收紧；避免在左栏出现横向滚动条。
  topicTable_->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
  topicTable_->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
  for (int column = 2; column < topicTable_->columnCount(); ++column)
  {
    topicTable_->horizontalHeader()->setSectionResizeMode(column,
                                                          QHeaderView::ResizeToContents);
  }
  gatewayTopicTable_ =
      makeTable(QStringLiteral("tool1GatewayTopicTable"),
                {QStringLiteral("话题"), QStringLiteral("tid"), QStringLiteral("rate_hz"),
                 QStringLiteral("dynamic")},
                box);
  tabs->addTab(topicTable_, QStringLiteral("接收汇总"));
  tabs->addTab(gatewayTopicTable_, QStringLiteral("网关 ROS 话题"));
  layout->addWidget(tabs, 3);

  rosDetailTabs_ = buildRosDetailTabs();
  layout->addWidget(rosDetailTabs_, 2);

  connect(topicTable_, &QTableWidget::itemSelectionChanged, this,
          &Tool1DebugPage::handleTopicSelectionChanged);
  connect(gatewayTopicTable_, &QTableWidget::cellDoubleClicked, this,
          &Tool1DebugPage::handleGatewayTopicActivated);
  return box;
}

QTabWidget* Tool1DebugPage::buildRosDetailTabs()
{
  QTabWidget* tabs = new QTabWidget(this);
  tabs->setObjectName(QStringLiteral("tool1RosDetailTabs"));
  contentView_ = makeTextView(tabs, QStringLiteral("tool1ContentView"));
  bodyView_ = makeTextView(tabs, QStringLiteral("tool1BodyView"));
  rawView_ = makeTextView(tabs, QStringLiteral("tool1RawView"));
  contentView_->setPlainText(QStringLiteral("等待 ROS 数据…"));
  tabs->addTab(contentView_, QStringLiteral("解析载荷"));
  tabs->addTab(bodyView_, QStringLiteral("原始 body"));
  tabs->addTab(rawView_, QStringLiteral("整帧 HEX/ASCII"));
  return tabs;
}

QWidget* Tool1DebugPage::buildIntegrationPanel()
{
  QGroupBox* box = new QGroupBox(QStringLiteral("本软件及网关整合部分"), this);
  QVBoxLayout* layout = new QVBoxLayout(box);
  layout->setContentsMargins(8, 8, 8, 8);
  layout->setSpacing(6);
  layout->addWidget(makeCaption(
      QStringLiteral("链路、网关能力/发现/统计、订阅，以及其他 op、文件服务响应与协议错误；"
                     "下栏为路由结果与整帧原始数据。"),
      box));

  QGroupBox* status = new QGroupBox(QStringLiteral("链路与网关"), box);
  status->setObjectName(QStringLiteral("tool1GatewayStatus"));
  status->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Maximum);
  QFormLayout* form = new QFormLayout(status);
  form->setContentsMargins(8, 6, 8, 6);
  form->setHorizontalSpacing(10);
  form->setVerticalSpacing(4);
  capabilitiesLabel_ = makeValueLabel(status);
  discoveryLabel_ = makeValueLabel(status);
  gatewayStatsLabel_ = makeValueLabel(status);
  lastPongLabel_ = makeValueLabel(status);
  subscriptionLabel_ = makeValueLabel(status);
  lastFrameLabel_ = makeValueLabel(status);
  capabilitiesLabel_->setObjectName(QStringLiteral("tool1Capabilities"));
  discoveryLabel_->setObjectName(QStringLiteral("tool1Discovery"));
  gatewayStatsLabel_->setObjectName(QStringLiteral("tool1GatewayStats"));
  lastPongLabel_->setObjectName(QStringLiteral("tool1LastPong"));
  subscriptionLabel_->setObjectName(QStringLiteral("tool1Subscription"));
  lastFrameLabel_->setObjectName(QStringLiteral("tool1LastFrame"));
  form->addRow(QStringLiteral("网关能力："), capabilitiesLabel_);
  form->addRow(QStringLiteral("发现："), discoveryLabel_);
  form->addRow(QStringLiteral("网关统计："), gatewayStatsLabel_);
  form->addRow(QStringLiteral("最近 pong："), lastPongLabel_);
  form->addRow(QStringLiteral("订阅："), subscriptionLabel_);
  form->addRow(QStringLiteral("最近收帧："), lastFrameLabel_);
  layout->addWidget(status);

  eventTable_ =
      makeTable(QStringLiteral("tool1EventTable"),
                {QStringLiteral("时间"), QStringLiteral("类型"), QStringLiteral("话题"),
                 QStringLiteral("结果")},
                box);
  // 结果列吸收剩余宽度，前几列按内容收紧。
  eventTable_->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
  eventTable_->horizontalHeader()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
  eventTable_->horizontalHeader()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
  eventTable_->horizontalHeader()->setSectionResizeMode(3, QHeaderView::Stretch);
  layout->addWidget(eventTable_, 3);

  integrationDetailTabs_ = buildIntegrationDetailTabs();
  layout->addWidget(integrationDetailTabs_, 2);

  connect(eventTable_, &QTableWidget::itemSelectionChanged, this,
          &Tool1DebugPage::handleEventSelectionChanged);
  return box;
}

QTabWidget* Tool1DebugPage::buildIntegrationDetailTabs()
{
  QTabWidget* tabs = new QTabWidget(this);
  tabs->setObjectName(QStringLiteral("tool1IntegrationDetailTabs"));
  integrationDetailView_ = makeTextView(tabs, QStringLiteral("tool1IntegrationDetail"));
  integrationRawView_ = makeTextView(tabs, QStringLiteral("tool1IntegrationRaw"));
  integrationDetailView_->setPlainText(QStringLiteral("选择右侧一行查看整合详情…"));
  tabs->addTab(integrationDetailView_, QStringLiteral("整合详情"));
  tabs->addTab(integrationRawView_, QStringLiteral("原始帧"));
  return tabs;
}

void Tool1DebugPage::recordIncomingFrame(const debug::IncomingFrame& frame)
{
  const qint64 now = QDateTime::currentMSecsSinceEpoch();
  store_.add(frame, now);
  lastFrameMs_ = now;
  lastFrameBytes_ = frame.frameBytes;
  lastFramePeer_ = frame.peer;
  if (lastFramePeer_.isEmpty() && frame.connectionId >= 0)
  {
    lastFramePeer_ = QStringLiteral("连接 %1").arg(frame.connectionId);
  }
  if (lastFramePeer_.isEmpty())
  {
    lastFramePeer_ = frame.fromClient ? QStringLiteral("客户端网关") : QStringLiteral("服务端");
  }

  if (paused_ || !isVisible())
  {
    ++unseenFrames_;
    // 页面隐藏时不刷新标签，避免默认暂停期间每帧都更新 UI；
    // 首次显示（showEvent）会补一次状态与计数。
    if (paused_ && isVisible())
    {
      updateStatusLabels();
    }
    return;
  }
  scheduleRefresh();
}

void Tool1DebugPage::recordDecodedFrames(const QVector<debug::DebugFrame>& frames)
{
  if (frames.isEmpty())
  {
    return;
  }

  for (const debug::DebugFrame& frame : frames)
  {
    store_.addDecoded(frame);
    lastFrameMs_ = frame.receivedAtMs;
    lastFrameBytes_ = frame.frameBytes;
    if (!frame.peer.isEmpty())
    {
      lastFramePeer_ = frame.peer;
    }
  }

  if (paused_ || !isVisible())
  {
    unseenFrames_ += frames.size();
    if (paused_ && isVisible())
    {
      updateStatusLabels();
    }
    return;
  }
  scheduleRefresh();
}

void Tool1DebugPage::scheduleRefresh()
{
  if (paused_ || refreshTimer_ == nullptr || !isVisible())
  {
    return;
  }
  if (!refreshTimer_->isActive())
  {
    refreshTimer_->start();
  }
}

void Tool1DebugPage::showEvent(QShowEvent* event)
{
  QWidget::showEvent(event);
  if (paused_)
  {
    // 默认暂停时首次打开也不铺缓冲历史，只同步链路状态与底部计数；
    // 表格保持空白，等用户点「继续」后再统一刷新。
    updateStatusLabels();
    updateCounters();
    return;
  }
  unseenFrames_ = 0;
  refreshViews();
}

void Tool1DebugPage::setServerState(const QString& endpoint, bool listening, int clients)
{
  serverEndpoint_ = endpoint;
  serverListening_ = listening;
  serverClients_ = clients;
  updateStatusLabels();
}

void Tool1DebugPage::setClientState(const QString& endpoint, bool configured, bool connected,
                                    const QString& stateText, qint64 rttMs, quint64 dropped)
{
  clientEndpoint_ = endpoint;
  clientConfigured_ = configured;
  clientConnected_ = connected;
  clientStateText_ = stateText;
  clientRttMs_ = rttMs;
  clientDropped_ = dropped;
  updateStatusLabels();
}

void Tool1DebugPage::setGatewayPong(const QJsonObject& content)
{
  QStringList capabilities;
  const QJsonArray capabilityArray = content.value(QStringLiteral("capabilities")).toArray();
  for (const QJsonValue& value : capabilityArray)
  {
    const QString text = value.toString().trimmed();
    if (!text.isEmpty())
    {
      capabilities.append(text);
    }
  }
  gatewayCapabilities_ = capabilities.join(QStringLiteral(" / "));

  gatewayDiscovery_.clear();
  const QJsonObject discovery = content.value(QStringLiteral("discovery")).toObject();
  if (!discovery.isEmpty())
  {
    QStringList parts;
    if (discovery.contains(QStringLiteral("enabled")))
    {
      parts << (discovery.value(QStringLiteral("enabled")).toBool() ? QStringLiteral("启用")
                                                                  : QStringLiteral("关闭"));
    }
    if (discovery.contains(QStringLiteral("active")))
    {
      parts << QStringLiteral("活动 %1").arg(discovery.value(QStringLiteral("active")).toInt());
    }
    if (discovery.contains(QStringLiteral("max_topics")))
    {
      const int maxTopics = discovery.value(QStringLiteral("max_topics")).toInt();
      parts << (maxTopics > 0 ? QStringLiteral("上限 %1").arg(maxTopics)
                              : QStringLiteral("上限 不限"));
    }
    if (discovery.contains(QStringLiteral("oversized_dropped")))
    {
      parts << QStringLiteral("超限丢弃 %1")
                   .arg(discovery.value(QStringLiteral("oversized_dropped")).toInt());
    }
    gatewayDiscovery_ = parts.join(QStringLiteral(" · "));
  }

  QStringList stats;
  if (content.contains(QStringLiteral("rx_frames")))
  {
    stats << QStringLiteral("rx_frames %1")
                 .arg(static_cast<qlonglong>(
                     content.value(QStringLiteral("rx_frames")).toDouble()));
  }
  if (content.contains(QStringLiteral("dropped")))
  {
    stats << QStringLiteral("dropped %1")
                 .arg(static_cast<qlonglong>(
                     content.value(QStringLiteral("dropped")).toDouble()));
  }
  if (content.contains(QStringLiteral("uptime_ms")))
  {
    stats << QStringLiteral("uptime %1")
                 .arg(durationText(static_cast<qlonglong>(
                     content.value(QStringLiteral("uptime_ms")).toDouble())));
  }
  if (content.contains(QStringLiteral("clients")))
  {
    stats << QStringLiteral("clients %1").arg(content.value(QStringLiteral("clients")).toInt());
  }
  gatewayFsRoot_ = content.value(QStringLiteral("fs_root")).toString();
  if (!gatewayFsRoot_.isEmpty())
  {
    stats << QStringLiteral("fs_root %1").arg(gatewayFsRoot_);
  }
  gatewayStats_ = stats.join(QStringLiteral(" · "));

  gatewayTopics_.clear();
  const QJsonArray topics = content.value(QStringLiteral("topics")).toArray();
  gatewayTopics_.reserve(topics.size());
  for (const QJsonValue& value : topics)
  {
    const QJsonObject object = value.toObject();
    GatewayTopic topic;
    topic.topic = object.value(QStringLiteral("topic")).toString();
    topic.tid = object.value(QStringLiteral("tid")).toInt();
    topic.rateHz = object.value(QStringLiteral("rate_hz")).toInt();
    topic.dynamic = object.value(QStringLiteral("dynamic")).toBool(false);
    if (!topic.topic.isEmpty())
    {
      gatewayTopics_.append(topic);
    }
  }

  lastPongMs_ = QDateTime::currentMSecsSinceEpoch();
  updateStatusLabels();
  rebuildGatewayTopicTable();
  rebuildFilterChoices();
  scheduleRefresh();
}

void Tool1DebugPage::resetGateway()
{
  gatewayCapabilities_.clear();
  gatewayDiscovery_.clear();
  gatewayStats_.clear();
  gatewayFsRoot_.clear();
  gatewayTopics_.clear();
  lastPongMs_ = -1;
  subscriptionSent_ = false;
  updateStatusLabels();
  rebuildGatewayTopicTable();
  rebuildFilterChoices();
  scheduleRefresh();
}

void Tool1DebugPage::setSubscriptionInfo(const QString& path, bool listMode, int ruleCount,
                                         bool sent)
{
  subscriptionPath_ = path;
  subscriptionListMode_ = listMode;
  subscriptionRuleCount_ = ruleCount;
  subscriptionSent_ = sent;
  updateStatusLabels();
}

void Tool1DebugPage::applyFilter()
{
  if (updatingUi_ || paused_)
  {
    // 暂停期间改过滤条件只记录状态，等「继续」后统一刷新，避免绕过暂停。
    return;
  }
  refreshViews();
}

debug::FrameFilter Tool1DebugPage::currentFilter() const
{
  debug::FrameFilter filter;
  if (topicCombo_ != nullptr)
  {
    filter.topic = topicCombo_->currentData().toString();
  }
  if (operationCombo_ != nullptr)
  {
    filter.operation = operationCombo_->currentData().toString();
  }
  if (modeCombo_ != nullptr)
  {
    filter.mode = modeCombo_->currentData().toString();
  }
  if (keywordEdit_ != nullptr)
  {
    filter.keyword = keywordEdit_->text().trimmed();
  }
  filter.problemsOnly = problemsCheck_ != nullptr && problemsCheck_->isChecked();
  return filter;
}

void Tool1DebugPage::refreshViews()
{
  if (refreshTimer_ != nullptr)
  {
    refreshTimer_->stop();
  }
  updatingUi_ = true;
  rebuildFilterChoices();
  rebuildTopicTable();
  rebuildGatewayTopicTable();
  rebuildEventTable();
  updateRosDetail();
  updateIntegrationDetail();
  updateStatusLabels();
  updateCounters();
  updatingUi_ = false;
}

void Tool1DebugPage::rebuildFilterChoices()
{
  QSet<QString> topics;
  for (const debug::DebugFrame& frame : store_.frames())
  {
    if (!frame.topic.isEmpty())
    {
      topics.insert(frame.topic);
    }
  }
  for (const GatewayTopic& topic : gatewayTopics_)
  {
    if (!topic.topic.isEmpty())
    {
      topics.insert(topic.topic);
    }
  }
  QStringList topicList = topics.values();
  topicList.sort(Qt::CaseInsensitive);
  const QString topicSignature = topicList.join(QLatin1Char('\n'));
  if (topicSignature != filterTopicSignature_)
  {
    filterTopicSignature_ = topicSignature;
    QSignalBlocker blocker(topicCombo_);
    const QString current = topicCombo_->currentData().toString();
    topicCombo_->clear();
    topicCombo_->addItem(QStringLiteral("全部话题"), QString());
    for (const QString& topic : topicList)
    {
      topicCombo_->addItem(topic, topic);
    }
    const int index = topicCombo_->findData(current);
    topicCombo_->setCurrentIndex(index >= 0 ? index : 0);
  }

  QSet<QString> operations;
  operations << QStringLiteral("publish") << QStringLiteral("subscribe")
             << QStringLiteral("add") << QStringLiteral("ping") << QStringLiteral("pong")
             << QStringLiteral("status") << QStringLiteral("fs");
  for (const debug::DebugFrame& frame : store_.frames())
  {
    if (!frame.operation.isEmpty())
    {
      operations.insert(frame.operation.toLower());
    }
  }
  QStringList operationList = operations.values();
  operationList.sort(Qt::CaseInsensitive);
  const QString operationSignature = operationList.join(QLatin1Char('\n'));
  if (operationSignature != filterOperationSignature_)
  {
    filterOperationSignature_ = operationSignature;
    QSignalBlocker blocker(operationCombo_);
    const QString current = operationCombo_->currentData().toString();
    operationCombo_->clear();
    operationCombo_->addItem(QStringLiteral("全部 op"), QString());
    for (const QString& operation : operationList)
    {
      operationCombo_->addItem(operation, operation);
    }
    const int index = operationCombo_->findData(current);
    operationCombo_->setCurrentIndex(index >= 0 ? index : 0);
  }
}

void Tool1DebugPage::rebuildTopicTable()
{
  const QVector<debug::TopicStat> stats = store_.rosTopicStats(currentFilter());
  QSignalBlocker blocker(topicTable_);
  const int scrollValue =
      topicTable_->verticalScrollBar() != nullptr ? topicTable_->verticalScrollBar()->value() : 0;
  topicTable_->setUpdatesEnabled(false);
  topicTable_->clearContents();
  topicTable_->setRowCount(stats.size());

  int selectedRow = -1;
  for (int row = 0; row < stats.size(); ++row)
  {
    const debug::TopicStat& stat = stats.at(row);
    auto* topicItem = new QTableWidgetItem(stat.topic);
    topicItem->setData(Qt::UserRole, stat.latestIndex);
    topicItem->setToolTip(stat.topic);
    topicTable_->setItem(row, 0, topicItem);
    const QString typeText = stat.msgType.isEmpty() ? QStringLiteral("-") : stat.msgType;
    auto* typeItem = new QTableWidgetItem(typeText);
    typeItem->setToolTip(typeText);
    topicTable_->setItem(row, 1, typeItem);
    topicTable_->setItem(row, 2,
                         new QTableWidgetItem(QStringLiteral("%1/%2")
                                                  .arg(stat.operation.isEmpty() ? QStringLiteral("-")
                                                                                : stat.operation,
                                                       stat.mode.isEmpty() ? QStringLiteral("-")
                                                                           : stat.mode)));
    topicTable_->setItem(row, 3, new QTableWidgetItem(QString::number(stat.count)));
    topicTable_->setItem(row, 4, new QTableWidgetItem(timeText(stat.lastMs)));
    topicTable_->setItem(
        row, 5,
        new QTableWidgetItem(stat.rateHz > 0.0 ? QStringLiteral("%1 Hz").arg(stat.rateHz, 0, 'f', 1)
                                               : QStringLiteral("-")));
    auto* problemItem = new QTableWidgetItem(QString::number(stat.problemCount));
    if (stat.problemCount > 0)
    {
      problemItem->setForeground(QColor(0xb0, 0x1c, 0x1c));
    }
    topicTable_->setItem(row, 6, problemItem);

    if (stat.topic == selectedTopic_)
    {
      selectedRow = row;
    }
  }

  if (selectedRow < 0 && !stats.isEmpty())
  {
    selectedRow = 0;
    selectedTopic_ = stats.first().topic;
  }
  if (selectedRow >= 0)
  {
    topicTable_->selectRow(selectedRow);
  }
  else
  {
    selectedTopic_.clear();
  }
  topicTable_->setUpdatesEnabled(true);
  if (topicTable_->verticalScrollBar() != nullptr)
  {
    topicTable_->verticalScrollBar()->setValue(scrollValue);
  }
}

void Tool1DebugPage::rebuildGatewayTopicTable()
{
  QSignalBlocker blocker(gatewayTopicTable_);
  gatewayTopicTable_->setUpdatesEnabled(false);
  gatewayTopicTable_->clearContents();
  gatewayTopicTable_->setRowCount(gatewayTopics_.size());
  for (int row = 0; row < gatewayTopics_.size(); ++row)
  {
    const GatewayTopic& topic = gatewayTopics_.at(row);
    auto* topicItem = new QTableWidgetItem(topic.topic);
    topicItem->setData(Qt::UserRole, topic.topic);
    gatewayTopicTable_->setItem(row, 0, topicItem);
    gatewayTopicTable_->setItem(row, 1,
                                new QTableWidgetItem(topic.tid > 0 ? QString::number(topic.tid)
                                                                   : QStringLiteral("-")));
    gatewayTopicTable_->setItem(
        row, 2,
        new QTableWidgetItem(topic.rateHz > 0 ? QString::number(topic.rateHz)
                                              : QStringLiteral("-")));
    gatewayTopicTable_->setItem(row, 3,
                                new QTableWidgetItem(topic.dynamic ? QStringLiteral("是")
                                                                   : QStringLiteral("否")));
  }
  gatewayTopicTable_->setUpdatesEnabled(true);
}

void Tool1DebugPage::rebuildEventTable()
{
  const QVector<int> indices =
      store_.filteredIndices(currentFilter(), debug::FrameKind::Integration);
  const int start = qMax(0, indices.size() - kMaxEventRows);
  const bool followTail = autoScrollCheck_ != nullptr && autoScrollCheck_->isChecked();
  const int previousScroll =
      eventTable_->verticalScrollBar() != nullptr ? eventTable_->verticalScrollBar()->value() : 0;

  QSignalBlocker blocker(eventTable_);
  eventTable_->setUpdatesEnabled(false);
  eventTable_->clearContents();
  eventTable_->setRowCount(indices.size() - start);

  int selectedRow = -1;
  for (int row = 0; row < eventTable_->rowCount(); ++row)
  {
    const int frameIndex = indices.at(start + row);
    const debug::DebugFrame* frame = store_.frameAt(frameIndex);
    if (frame == nullptr)
    {
      continue;
    }
    auto* timeItem = new QTableWidgetItem(timeText(frame->receivedAtMs));
    timeItem->setData(Qt::UserRole, frameIndex);
    timeItem->setToolTip(frameSourceText(*frame));
    eventTable_->setItem(row, 0, timeItem);
    eventTable_->setItem(row, 1,
                         new QTableWidgetItem(frame->operation.isEmpty() ? QStringLiteral("错误")
                                                                        : frame->operation));
    eventTable_->setItem(row, 2,
                         new QTableWidgetItem(frame->topic.isEmpty() ? QStringLiteral("-")
                                                                     : frame->topic));
    QString result = frame->hasProblem
                         ? (!frame->parseError.isEmpty() ? frame->parseError
                                                        : (!frame->routeError.isEmpty()
                                                               ? frame->routeError
                                                               : frame->summary))
                         : frame->summary;
    auto* resultItem = new QTableWidgetItem(singleLine(result));
    resultItem->setToolTip(result);
    eventTable_->setItem(row, 3, resultItem);

    if (frame->hasProblem)
    {
      for (int column = 0; column < eventTable_->columnCount(); ++column)
      {
        if (QTableWidgetItem* item = eventTable_->item(row, column))
        {
          item->setForeground(QColor(0xb0, 0x1c, 0x1c));
        }
      }
      if (eventTable_->item(row, 3) != nullptr)
      {
        eventTable_->item(row, 3)->setToolTip(result);
      }
    }

    if (frameIndex == selectedEventIndex_)
    {
      selectedRow = row;
    }
  }

  if (followTail && eventTable_->rowCount() > 0)
  {
    // 自动滚动时详情必须跟当前可见的最新一行一致，否则会出现
    // "列表停在底部、详情却是旧帧"的错觉。
    selectedRow = eventTable_->rowCount() - 1;
  }
  else if (selectedRow < 0 && eventTable_->rowCount() > 0)
  {
    selectedRow = eventTable_->rowCount() - 1;
  }
  if (selectedRow >= 0)
  {
    const QTableWidgetItem* item = eventTable_->item(selectedRow, 0);
    selectedEventIndex_ = item != nullptr ? item->data(Qt::UserRole).toInt() : -1;
    eventTable_->selectRow(selectedRow);
    if (followTail)
    {
      eventTable_->scrollToBottom();
    }
    else if (eventTable_->verticalScrollBar() != nullptr)
    {
      eventTable_->verticalScrollBar()->setValue(previousScroll);
    }
  }
  else
  {
    selectedEventIndex_ = -1;
  }
  eventTable_->setUpdatesEnabled(true);
}

int Tool1DebugPage::selectedTopicFrameIndex() const
{
  if (topicTable_ == nullptr || topicTable_->selectionModel() == nullptr)
  {
    return -1;
  }
  const QModelIndexList rows = topicTable_->selectionModel()->selectedRows();
  if (rows.isEmpty())
  {
    return -1;
  }
  const QTableWidgetItem* item = topicTable_->item(rows.first().row(), 0);
  return item != nullptr ? item->data(Qt::UserRole).toInt() : -1;
}

QString Tool1DebugPage::frameSourceText(const debug::DebugFrame& frame) const
{
  QString source = frame.fromClient ? QStringLiteral("客户端网关") : QStringLiteral("服务端");
  if (!frame.peer.isEmpty())
  {
    source += QStringLiteral(" %1").arg(frame.peer);
  }
  else if (frame.connectionId >= 0)
  {
    source += QStringLiteral(" 连接 %1").arg(frame.connectionId);
  }
  return source;
}

void Tool1DebugPage::updateRosDetail()
{
  const debug::DebugFrame* frame = store_.frameAt(selectedTopicFrameIndex());
  if (frame == nullptr)
  {
    contentView_->setPlainText(QStringLiteral("等待该话题的数据…"));
    bodyView_->clear();
    rawView_->clear();
    return;
  }

  QString contentText;
  if (frame->modeIsFile)
  {
    contentText = prettyJson(frame->contentCompact);
    contentText.prepend(QStringLiteral("文件模式（只显示摘要，不展开 base64）\n\n"));
  }
  else
  {
    contentText = prettyJson(frame->contentCompact);
  }
  if (frame->contentTruncated)
  {
    contentText += QStringLiteral("\n\n[载荷预览已截断]");
  }
  if (frame->hasProblem)
  {
    contentText += QStringLiteral("\n\n[协议问题] %1")
                       .arg(!frame->parseError.isEmpty() ? frame->parseError
                                                        : (!frame->routeError.isEmpty()
                                                               ? frame->routeError
                                                               : frame->summary));
  }
  contentView_->setPlainText(contentText);

  QString bodyText = QString::fromUtf8(frame->bodyPreview);
  if (frame->bodyTruncated)
  {
    bodyText += QStringLiteral("\n\n[原始 body 已截断：共 %1 字节，仅显示前 %2 字节]")
                    .arg(frame->bodyBytes)
                    .arg(frame->bodyPreview.size());
  }
  bodyView_->setPlainText(bodyText.isEmpty() ? QStringLiteral("（空 body）") : bodyText);
  rawView_->setPlainText(formatFrameDump(*frame));
}

void Tool1DebugPage::updateIntegrationDetail()
{
  const debug::DebugFrame* frame = store_.frameAt(selectedEventIndex_);
  if (frame == nullptr)
  {
    integrationDetailView_->setPlainText(QStringLiteral("选择右侧一行查看整合详情…"));
    integrationRawView_->clear();
    return;
  }

  QStringList lines;
  lines << QStringLiteral("时间    : %1").arg(timeText(frame->receivedAtMs));
  lines << QStringLiteral("来源    : %1").arg(frameSourceText(*frame));
  lines << QStringLiteral("分类    : %1")
               .arg(frame->hasProblem ? QStringLiteral("协议错误")
                                      : QStringLiteral("整合消息"));
  lines << QStringLiteral("topic   : %1")
               .arg(frame->topic.isEmpty() ? QStringLiteral("-") : frame->topic);
  lines << QStringLiteral("op/mode : %1/%2")
               .arg(frame->operation.isEmpty() ? QStringLiteral("-") : frame->operation,
                    frame->mode.isEmpty() ? QStringLiteral("-") : frame->mode);
  lines << QStringLiteral("msg_type: %1")
               .arg(frame->msgType.isEmpty() ? QStringLiteral("-") : frame->msgType);
  lines << QStringLiteral("reserved: 0x%1").arg(frame->reserved, 4, 16, QLatin1Char('0'));
  lines << QStringLiteral("body    : %1 字节").arg(frame->bodyBytes);
  lines << QStringLiteral("整帧    : %1 字节").arg(frame->frameBytes);
  lines << QStringLiteral("路由    : %1").arg(frameRouteText(*frame));
  if (!frame->routeNote.isEmpty())
  {
    lines << QStringLiteral("路由备注: %1").arg(frame->routeNote);
  }
  if (!frame->routeError.isEmpty())
  {
    lines << QStringLiteral("路由错误: %1").arg(frame->routeError);
  }
  if (!frame->parseError.isEmpty())
  {
    lines << QStringLiteral("协议错误: %1").arg(frame->parseError);
  }
  lines << QStringLiteral("结果    : %1")
               .arg(frame->summary.isEmpty() ? QStringLiteral("-") : frame->summary);
  lines << QString();
  lines << QStringLiteral("content :");
  lines << prettyJson(frame->contentCompact);
  if (frame->contentTruncated)
  {
    lines << QStringLiteral("[content 预览已截断]");
  }

  integrationDetailView_->setPlainText(lines.join(QLatin1Char('\n')));
  integrationRawView_->setPlainText(formatFrameDump(*frame));
}

QString Tool1DebugPage::formatFrameDump(const debug::DebugFrame& frame) const
{
  QStringList lines;
  lines << QStringLiteral("topic    : %1")
               .arg(frame.topic.isEmpty() ? QStringLiteral("-") : frame.topic);
  lines << QStringLiteral("op/mode  : %1/%2")
               .arg(frame.operation.isEmpty() ? QStringLiteral("-") : frame.operation,
                    frame.mode.isEmpty() ? QStringLiteral("-") : frame.mode);
  lines << QStringLiteral("msg_type : %1")
               .arg(frame.msgType.isEmpty() ? QStringLiteral("-") : frame.msgType);
  lines << QStringLiteral("reserved : 0x%1").arg(frame.reserved, 4, 16, QLatin1Char('0'));
  lines << QStringLiteral("body     : %1 字节").arg(frame.bodyBytes);
  lines << QStringLiteral("整帧     : %1 字节").arg(frame.frameBytes);
  lines << QStringLiteral("帧头     : AA 55 | body 长度（大端 4 字节）| reserved（大端 2 字节）");
  lines << QString();
  lines << QStringLiteral("HEX/ASCII:");
  lines << hexDump(frame.rawPreview, kHexDisplayBytes);
  if (frame.rawTruncated)
  {
    lines << QStringLiteral("[原始帧预览已截断：共 %1 字节，仅保存前 %2 字节]")
                 .arg(frame.rawBytes)
                 .arg(frame.rawPreview.size());
  }
  return lines.join(QLatin1Char('\n'));
}

void Tool1DebugPage::updateStatusLabels()
{
  if (serverLabel_ != nullptr)
  {
    if (serverListening_)
    {
      serverLabel_->setText(QStringLiteral("服务端：%1 · 连接 %2")
                                .arg(serverEndpoint_.isEmpty() ? QStringLiteral("-")
                                                               : serverEndpoint_)
                                .arg(serverClients_));
      serverLabel_->setStyleSheet(QStringLiteral("color:#2e7d32; font-weight:600;"));
    }
    else
    {
      serverLabel_->setText(QStringLiteral("服务端：未监听"));
      serverLabel_->setStyleSheet(QStringLiteral("color:#7a8699;"));
    }
  }

  if (clientLabel_ != nullptr)
  {
    if (!clientConfigured_)
    {
      clientLabel_->setText(QStringLiteral("客户端：未连接"));
      clientLabel_->setStyleSheet(QStringLiteral("color:#7a8699;"));
    }
    else
    {
      QString text = QStringLiteral("客户端：%1 · %2")
                         .arg(clientEndpoint_.isEmpty() ? QStringLiteral("-") : clientEndpoint_,
                              clientStateText_.isEmpty() ? QStringLiteral("-")
                                                         : clientStateText_);
      if (clientRttMs_ >= 0)
      {
        text += QStringLiteral(" · RTT %1 ms").arg(clientRttMs_);
      }
      if (clientDropped_ > 0)
      {
        text += QStringLiteral(" · 丢弃 %1").arg(clientDropped_);
      }
      clientLabel_->setText(text);
      clientLabel_->setStyleSheet(
          clientConnected_ ? QStringLiteral("color:#2e7d32; font-weight:600;")
                           : QStringLiteral("color:#c62828; font-weight:600;"));
    }
  }

  const bool hasGateway = lastPongMs_ >= 0;
  if (!clientConfigured_)
  {
    // 服务端模式不主动连网关：pong 只可能是对端发来的普通帧，
    // 不把它当成"网关状态"，否则会误报链路能力/话题清单。
    if (capabilitiesLabel_ != nullptr)
    {
      capabilitiesLabel_->setText(QStringLiteral("服务端模式（不跟踪网关状态）"));
    }
    if (discoveryLabel_ != nullptr)
    {
      discoveryLabel_->setText(QStringLiteral("-"));
    }
    if (gatewayStatsLabel_ != nullptr)
    {
      gatewayStatsLabel_->setText(QStringLiteral("-"));
    }
    if (lastPongLabel_ != nullptr)
    {
      lastPongLabel_->setText(QStringLiteral("-"));
    }
  }
  else
  {
    if (capabilitiesLabel_ != nullptr)
    {
      capabilitiesLabel_->setText(
          gatewayCapabilities_.isEmpty()
              ? (hasGateway ? QStringLiteral("-") : QStringLiteral("未收到网关 pong"))
              : gatewayCapabilities_);
    }
    if (discoveryLabel_ != nullptr)
    {
      discoveryLabel_->setText(gatewayDiscovery_.isEmpty() ? QStringLiteral("-")
                                                           : gatewayDiscovery_);
    }
    if (gatewayStatsLabel_ != nullptr)
    {
      gatewayStatsLabel_->setText(gatewayStats_.isEmpty() ? QStringLiteral("-") : gatewayStats_);
    }
    if (lastPongLabel_ != nullptr)
    {
      lastPongLabel_->setText(hasGateway ? timeText(lastPongMs_) : QStringLiteral("-"));
    }
  }
  if (subscriptionLabel_ != nullptr)
  {
    QString text;
    if (subscriptionPath_.isEmpty())
    {
      text = QStringLiteral("全收（未配置 topics 段）");
    }
    else if (subscriptionListMode_)
    {
      text = QStringLiteral("%1（list，%2 条）· %3")
                 .arg(subscriptionPath_)
                 .arg(subscriptionRuleCount_)
                 .arg(subscriptionSent_ ? QStringLiteral("已下发") : QStringLiteral("未下发"));
    }
    else
    {
      text = QStringLiteral("%1（all，全收）").arg(subscriptionPath_);
    }
    subscriptionLabel_->setText(text);
  }
  if (lastFrameLabel_ != nullptr)
  {
    if (lastFrameMs_ <= 0)
    {
      lastFrameLabel_->setText(QStringLiteral("等待数据…"));
    }
    else
    {
      QString text = QStringLiteral("%1 · %2 · %3 字节")
                         .arg(timeText(lastFrameMs_),
                              lastFramePeer_.isEmpty() ? QStringLiteral("-") : lastFramePeer_)
                         .arg(lastFrameBytes_);
      lastFrameLabel_->setText(text);
    }
  }
  if (pausedLabel_ != nullptr)
  {
    pausedLabel_->setText(paused_ ? QStringLiteral("已暂停（后台继续接收 %1 帧）").arg(unseenFrames_)
                                  : QString());
    pausedLabel_->setStyleSheet(QStringLiteral("color:#b26a00;"));
  }
}

void Tool1DebugPage::updateCounters()
{
  if (countersLabel_ != nullptr)
  {
    countersLabel_->setText(QStringLiteral("已收 %1 · ROS %2 · 整合 %3 · 异常 %4")
                                .arg(store_.totalReceived())
                                .arg(store_.count(debug::FrameKind::RosData))
                                .arg(store_.count(debug::FrameKind::Integration))
                                .arg(store_.problemCount()));
  }
  if (bufferLabel_ != nullptr)
  {
    bufferLabel_->setText(
        QStringLiteral("缓冲 %1 帧 · %2 KB / 上限 %3 帧或 %4 MB · 溢出丢弃 %5")
            .arg(store_.frames().size())
            .arg(store_.storedBytes() / 1024)
            .arg(store_.maxFrames())
            .arg(store_.maxBytes() / (1024 * 1024))
            .arg(store_.evictedFrames()));
  }
}

void Tool1DebugPage::handlePauseToggled(bool paused)
{
  paused_ = paused;
  unseenFrames_ = 0;
  if (pauseButton_ != nullptr)
  {
    pauseButton_->setText(paused ? QStringLiteral("继续") : QStringLiteral("暂停"));
  }
  if (paused_)
  {
    if (refreshTimer_ != nullptr)
    {
      refreshTimer_->stop();
    }
    updateStatusLabels();
    return;
  }
  refreshViews();
}

void Tool1DebugPage::handleClear()
{
  store_.clear();
  selectedTopic_.clear();
  selectedEventIndex_ = -1;
  lastFrameMs_ = 0;
  lastFrameBytes_ = 0;
  lastFramePeer_.clear();
  unseenFrames_ = 0;
  refreshViews();
}

void Tool1DebugPage::handleTopicSelectionChanged()
{
  if (updatingUi_)
  {
    return;
  }
  const QModelIndexList rows = topicTable_->selectionModel()->selectedRows();
  if (rows.isEmpty())
  {
    selectedTopic_.clear();
  }
  else
  {
    const QTableWidgetItem* item = topicTable_->item(rows.first().row(), 0);
    selectedTopic_ = item != nullptr ? item->text() : QString();
  }
  updateRosDetail();
}

void Tool1DebugPage::handleGatewayTopicActivated(int row, int column)
{
  Q_UNUSED(column);
  if (gatewayTopicTable_ == nullptr)
  {
    return;
  }
  const QTableWidgetItem* item = gatewayTopicTable_->item(row, 0);
  if (item == nullptr)
  {
    return;
  }
  const QString topic = item->data(Qt::UserRole).toString();
  const int index = topicCombo_->findData(topic);
  if (index >= 0)
  {
    topicCombo_->setCurrentIndex(index);
  }
}

void Tool1DebugPage::handleEventSelectionChanged()
{
  if (updatingUi_)
  {
    return;
  }
  const QModelIndexList rows = eventTable_->selectionModel()->selectedRows();
  if (rows.isEmpty())
  {
    selectedEventIndex_ = -1;
  }
  else
  {
    const int row = rows.first().row();
    const QTableWidgetItem* item = eventTable_->item(row, 0);
    selectedEventIndex_ = item != nullptr ? item->data(Qt::UserRole).toInt() : -1;
    // 用户手动选中历史行时停止自动滚动，否则 150 ms 后又被拉到最新行。
    if (autoScrollCheck_ != nullptr && autoScrollCheck_->isChecked() &&
        row != eventTable_->rowCount() - 1)
    {
      QSignalBlocker blocker(autoScrollCheck_);
      autoScrollCheck_->setChecked(false);
    }
  }
  updateIntegrationDetail();
}

}  // namespace ui
}  // namespace ant_ui
