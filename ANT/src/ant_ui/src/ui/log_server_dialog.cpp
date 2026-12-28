#include "ant_ui/ui/log_server_dialog.h"

#include "ant_ui/ui/log_download_dialog.h"
#include "ant_ui/ui/log_retention_dialog.h"

#include <QHBoxLayout>
#include <QLabel>
#include <QScrollArea>
#include <QTabBar>
#include <QTabWidget>
#include <QVBoxLayout>

namespace ant_ui
{
namespace ui
{
namespace
{

QString logServerStyleSheet()
{
  return QStringLiteral(R"QSS(
QDialog#logServerDialog { background-color: #eef2f7; }
QDialog#logServerDialog QLabel { color: #344054; }
QDialog#logServerDialog QGroupBox {
  background-color: #ffffff;
  border: 1px solid #d8e0eb;
  border-radius: 10px;
  margin-top: 14px;
  padding: 16px 14px 12px 14px;
}
QDialog#logServerDialog QGroupBox::title {
  subcontrol-origin: margin;
  subcontrol-position: top left;
  left: 14px;
  padding: 0 6px;
  color: #1d2939;
  font-weight: 700;
  background-color: #eef2f7;
}
QDialog#logServerDialog QLineEdit,
QDialog#logServerDialog QComboBox,
QDialog#logServerDialog QAbstractSpinBox,
QDialog#logServerDialog QPlainTextEdit,
QDialog#logServerDialog QTreeWidget,
QDialog#logServerDialog QTableWidget {
  background-color: #ffffff;
  border: 1px solid #cfd8e3;
  border-radius: 6px;
  padding: 5px 8px;
  color: #101828;
  selection-background-color: #d1e1ff;
  selection-color: #101828;
}
QDialog#logServerDialog QAbstractSpinBox QLineEdit {
  border: none;
  padding: 0px;
  background: transparent;
}
QDialog#logServerDialog QLineEdit:focus,
QDialog#logServerDialog QComboBox:focus,
QDialog#logServerDialog QAbstractSpinBox:focus,
QDialog#logServerDialog QPlainTextEdit:focus {
  border: 1px solid #2563eb;
}
QDialog#logServerDialog QLineEdit:disabled,
QDialog#logServerDialog QComboBox:disabled,
QDialog#logServerDialog QAbstractSpinBox:disabled,
QDialog#logServerDialog QPlainTextEdit:disabled {
  background-color: #f2f4f7;
  color: #98a2b3;
}
QDialog#logServerDialog QComboBox::drop-down { border: none; width: 26px; }
QDialog#logServerDialog QComboBox QAbstractItemView {
  background: #ffffff;
  border: 1px solid #cfd8e3;
  selection-background-color: #e8f0ff;
  selection-color: #101828;
  outline: 0;
}
QDialog#logServerDialog QTreeWidget,
QDialog#logServerDialog QTableWidget { padding: 0px; }
QDialog#logServerDialog QTreeWidget::item { padding: 3px 2px; }
QDialog#logServerDialog QHeaderView::section {
  background-color: #f5f7fb;
  color: #475467;
  border: none;
  border-bottom: 1px solid #d8e0eb;
  padding: 6px 8px;
  font-weight: 600;
}
QDialog#logServerDialog QTableWidget {
  gridline-color: #e4e9f0;
}
QDialog#logServerDialog QPushButton {
  background-color: #ffffff;
  color: #344054;
  border: 1px solid #c8d2df;
  border-radius: 6px;
  padding: 6px 14px;
  min-height: 20px;
}
QDialog#logServerDialog QPushButton:hover {
  background-color: #f5f8fc;
  border-color: #95a6ba;
}
QDialog#logServerDialog QPushButton:pressed { background-color: #e8eef6; }
QDialog#logServerDialog QPushButton:disabled {
  color: #98a2b3;
  background-color: #f4f5f7;
  border-color: #e4e7ec;
}
QDialog#logServerDialog QPushButton#logServiceLoginButton,
QDialog#logServerDialog QPushButton#logDownloadStartButton,
QDialog#logServerDialog QPushButton#logRetentionSubmitButton {
  background-color: #1f6feb;
  color: #ffffff;
  border: 1px solid #1f6feb;
  font-weight: 600;
}
QDialog#logServerDialog QPushButton#logServiceLoginButton:hover,
QDialog#logServerDialog QPushButton#logDownloadStartButton:hover,
QDialog#logServerDialog QPushButton#logRetentionSubmitButton:hover {
  background-color: #185abc;
  border-color: #185abc;
}
QDialog#logServerDialog QPushButton#logServiceLoginButton:pressed,
QDialog#logServerDialog QPushButton#logDownloadStartButton:pressed,
QDialog#logServerDialog QPushButton#logRetentionSubmitButton:pressed {
  background-color: #144a9c;
  border-color: #144a9c;
}
QDialog#logServerDialog QPushButton#logServiceLoginButton:disabled,
QDialog#logServerDialog QPushButton#logDownloadStartButton:disabled,
QDialog#logServerDialog QPushButton#logRetentionSubmitButton:disabled {
  background-color: #a9c4f8;
  border-color: #a9c4f8;
  color: #f8fbff;
}
QDialog#logServerDialog QTabWidget::pane {
  border: none;
  background: transparent;
  top: 0px;
}
QDialog#logServerDialog QTabBar::tab {
  background-color: #e2e9f2;
  color: #475467;
  padding: 9px 24px;
  margin-right: 4px;
  border-top-left-radius: 8px;
  border-top-right-radius: 8px;
  border: 1px solid #d8e0eb;
  border-bottom: none;
}
QDialog#logServerDialog QTabBar::tab:selected {
  background-color: #ffffff;
  color: #1f4fa8;
  font-weight: 600;
}
QDialog#logServerDialog QProgressBar {
  border: 1px solid #d8e0eb;
  border-radius: 6px;
  background-color: #e9eef5;
  color: #1d2939;
  text-align: center;
  min-height: 20px;
}
QDialog#logServerDialog QProgressBar::chunk {
  background-color: #2f7df6;
  border-radius: 5px;
}
QDialog#logServerDialog QScrollArea { background: transparent; border: none; }
QDialog#logServerDialog QScrollArea > QWidget > QWidget { background: transparent; }
)QSS");
}

}  // namespace

LogServerDialog::LogServerDialog(QWidget* parent, bool showRetention,
                                 const QString& connectedVehicleHost)
    : QDialog(parent)
{
  setObjectName(QStringLiteral("logServerDialog"));
  setWindowTitle(QStringLiteral("日志服务器"));
  setModal(false);
  setSizeGripEnabled(true);
  setMinimumSize(1040, 760);
  resize(1240, 980);
  setStyleSheet(logServerStyleSheet());

  auto* root = new QVBoxLayout(this);
  root->setContentsMargins(18, 14, 18, 16);
  root->setSpacing(10);

  auto* headerRow = new QHBoxLayout();
  headerRow->setContentsMargins(4, 0, 4, 0);
  headerRow->setSpacing(14);
  auto* titleLabel = new QLabel(QStringLiteral("日志服务器"), this);
  titleLabel->setObjectName(QStringLiteral("logServerTitleLabel"));
  titleLabel->setStyleSheet(QStringLiteral("font-size:22px; font-weight:700; color:#101828;"));
  headerRow->addWidget(titleLabel, 0, Qt::AlignBottom);
  auto* subtitleLabel = new QLabel(
      QStringLiteral("连接日志服务器并选择日志时间包；约 30 GB 的大文件建议选择「网线传输」。"),
      this);
  subtitleLabel->setObjectName(QStringLiteral("logServerSubtitleLabel"));
  subtitleLabel->setStyleSheet(QStringLiteral("color:#667085; font-size:12px;"));
  headerRow->addWidget(subtitleLabel, 1, Qt::AlignBottom);
  root->addLayout(headerRow);

  tabs_ = new QTabWidget(this);
  tabs_->setObjectName(QStringLiteral("logServerTabWidget"));
  tabs_->setDocumentMode(true);
  downloadPage_ = new LogDownloadDialog(tabs_);
  downloadPage_->setWindowTitle(QStringLiteral("日志下载"));
  // 下载页内容较高（尤其 30 GB 传输时的状态/进度信息），放进无边框滚动区：
  // 默认窗口尺寸下空间不足时出现纵向滚动条，绝不会把控件挤到文字被裁掉。
  auto* downloadScroll = new QScrollArea(tabs_);
  downloadScroll->setObjectName(QStringLiteral("logDownloadScrollArea"));
  downloadScroll->setWidgetResizable(true);
  downloadScroll->setFrameShape(QFrame::NoFrame);
  downloadScroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
  downloadScroll->setWidget(downloadPage_);
  tabs_->addTab(downloadScroll, QStringLiteral("日志下载"));
  // 是否显示「留存配置」由配置文件 display.log_server.show_retention 决定
  // （默认 false）。隐藏时整个页对象都不创建：不会有定时器、后台刷新或接口请求。
  if (showRetention)
  {
    retentionPage_ = new LogRetentionDialog(tabs_);
    retentionPage_->setWindowTitle(QStringLiteral("留存配置"));
    tabs_->addTab(retentionPage_, QStringLiteral("留存配置"));
  }
  // 只有一个页签时不显示页签条，让连接与下载界面更干净；配置恢复留存后自动显示两个页签。
  tabs_->tabBar()->setVisible(tabs_->count() > 1);
  root->addWidget(tabs_, 1);

  if (!connectedVehicleHost.trimmed().isEmpty())
  {
    setConnectedVehicleHost(connectedVehicleHost);
  }
}

LogServerDialog::~LogServerDialog() = default;

void LogServerDialog::showDownloadTab()
{
  tabs_->setCurrentIndex(0);
}

void LogServerDialog::setConnectedVehicleHost(const QString& host)
{
  if (host.trimmed().isEmpty())
  {
    return;
  }
  if (downloadPage_ != nullptr)
  {
    downloadPage_->applyConnectedVehicleHost(host);
  }
  if (retentionPage_ != nullptr)
  {
    retentionPage_->applyConnectedVehicleHost(host);
  }
}

}  // namespace ui
}  // namespace ant_ui
