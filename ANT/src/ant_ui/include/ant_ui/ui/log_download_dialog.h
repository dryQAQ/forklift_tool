/**
 * @file log_download_dialog.h
 * @brief 「行车日志 → 下载日志…」窗口：主动调用日志 HTTP 下载接口。
 *
 * 流程严格按接口文档：login → devices → catalog → prepare → status → file。
 *  - 中央入口普通下载：prepare 后 deferred=false 立即 GET；deferred=true 查状态，
 *    等 ready:true 立即 GET 文件，不能等到 done。
 *  - 车端局域网普通下载：deferred=false 立即 GET；deferred=true 查状态，在
 *    waiting 时立即 GET 文件以触发起打包。
 *  - 直存（仅中央且目录 server_archive_saving:true）：只轮询状态到 done，
 *    核对 saved.path/bytes/sha256，永不请求 url（直存 url=null）。
 *  - 本地文件：首次 GET 无 Range；仅当上次响应同时有 Accept-Ranges:bytes 与
 *    ETag 才自动 Range/If-Range 续传；完成后核对 Content-Length 与 ETag摘要。
 *
 * Cookie、密码只在本窗口内存里；用户名/密码/本地保存目录不进入请求体。
 */
#ifndef ANT_UI_UI_LOG_DOWNLOAD_DIALOG_H
#define ANT_UI_UI_LOG_DOWNLOAD_DIALOG_H

#include <QByteArray>
#include <QCryptographicHash>
#include <QString>
#include <QVector>
#include <QWidget>

#include <memory>

#include "ant_ui/protocol/log_service_api.h"
#include "ant_ui/protocol/log_service_client.h"

class QCheckBox;
class QComboBox;
class QFile;
class QLabel;
class QLineEdit;
class QNetworkReply;
class QProgressBar;
class QPushButton;
class QRadioButton;
class QTimer;
class QTreeWidget;
class QTreeWidgetItem;

namespace ant_ui
{
namespace ui
{

class LogServiceConnectionWidget;

class LogDownloadDialog final : public QWidget
{
public:
  explicit LogDownloadDialog(QWidget* parent = nullptr);
  ~LogDownloadDialog() override;

  bool isTaskActive() const;
  /** @brief 当前本机 .part 临时文件路径（无则空），供诊断/测试读取。 */
  QString currentPartPath() const { return stagingPath_; }
  /** @brief 已连接车体时，把车体 IP 自动填入连接区（不覆盖手工填写的地址）。 */
  void applyConnectedVehicleHost(const QString& host);

private:
  enum class TaskStage
  {
    None,
    Preparing,
    Waiting,
    Transferring,
    DirectSaving,
    Cancelling,
    Succeeded,
    Failed,
    Cancelled,
  };

  void buildUi();
  void wireSignals();

  // ---- 入口 / 登录 / 车辆 ----
  bool taskActive() const;
  bool loggedIn() const { return loggedIn_; }
  void onLoginRequested(protocol::LogServiceEntry entry, const QUrl& baseUrl,
                        const QString& username, const QString& password);
  void onLoginFinished(quint64 epoch, const protocol::LogServiceClient::Response& response);
  void onLogoutRequested();
  void invalidateSession(const QString& reason);
  void fetchDevices();
  void onDevicesFinished(quint64 epoch, quint64 requestId,
                         const protocol::LogServiceClient::Response& response);
  void fetchCatalog();
  void onCatalogFinished(quint64 epoch, quint64 requestId,
                         const protocol::LogServiceClient::Response& response);

  // ---- 目录选择 ----
  void populateDevices(const QVector<protocol::LogDevice>& devices);
  void rebuildCatalogTree();
  QVector<protocol::LogSelectedFile> selectedFiles() const;
  void setAllModulesChecked(bool checked);
  void onTreeItemChanged(QTreeWidgetItem* item, int column);
  void updateSelectedSummary();
  qint64 selectedSourceBytes() const;
  void invalidateReusablePrepare();
  void updateDirectAvailability();
  void updateUiState();

  // ---- 下载任务状态机 ----
  void beginDownload();
  void handlePrepareResponse(const protocol::LogServiceClient::Response& response,
                             const QString& requestId);
  void scheduleStatusPoll(int delayMs);
  void pollStatus();
  void handleStatusResponse(const protocol::LogServiceClient::Response& response);
  void beginFileTransfer();
  void startFileRequest(bool resume, qint64 offset, const QByteArray& etag);
  void onFileReadyRead(QNetworkReply* reply);
  void onFileFinished(QNetworkReply* reply);
  bool setupFileResponse(QNetworkReply* reply);
  void finalizeLocalFile();
  void maybeScheduleResume(const QString& why);
  void cleanupPartFile();
  void cancelDownload();
  void finishTaskFailure(const QString& message, bool allowPreparedRequestReuse);
  void finishLocalSuccess(const QString& path, qint64 bytes, const QString& sha256,
                          const QString& etagNote);
  void finishDirectSuccess(const protocol::LogSavedFile& saved);
  void resetTaskFields();

  // ---- 其它 UI ----
  void setTaskStatus(const QString& text, bool error = false);
  void updateTaskProgress(qint64 sent, qint64 total);
  void browseDirectory();
  void openSaveDirectory();
  QString fallbackArchiveName() const;
  QString describeTransferFailure(int status, const QByteArray& body) const;
  QString describeStatusCode(int status, const QByteArray& body) const;

  LogServiceConnectionWidget* connection_{nullptr};
  QComboBox* deviceCombo_{nullptr};
  QPushButton* refreshDevicesButton_{nullptr};
  QPushButton* refreshCatalogButton_{nullptr};
  QLabel* catalogStatusLabel_{nullptr};
  QTreeWidget* packageTree_{nullptr};
  QPushButton* selectAllButton_{nullptr};
  QPushButton* clearSelectionButton_{nullptr};
  QLabel* selectedLabel_{nullptr};
  QRadioButton* localRadio_{nullptr};
  QRadioButton* directRadio_{nullptr};
  QCheckBox* preferZipCheck_{nullptr};
  QLineEdit* directoryEdit_{nullptr};
  QPushButton* browseButton_{nullptr};
  QLabel* directHintLabel_{nullptr};
  QLabel* localHintLabel_{nullptr};
  QProgressBar* progressBar_{nullptr};
  QLabel* transferInfoLabel_{nullptr};
  QLabel* taskStatusLabel_{nullptr};
  QPushButton* startButton_{nullptr};
  QPushButton* cancelButton_{nullptr};
  QPushButton* openDirectoryButton_{nullptr};

  protocol::LogServiceClient* client_{nullptr};
  QTimer* statusTimer_{nullptr};
  QTimer* fileIdleTimer_{nullptr};
  QNetworkReply* fileReply_{nullptr};

  bool loggedIn_{false};
  bool loggingIn_{false};
  bool loggingOut_{false};
  quint64 epoch_{0};

  QVector<protocol::LogDevice> devices_;
  bool devicesLoading_{false};
  quint64 devicesRequest_{0};
  bool catalogLoading_{false};
  quint64 catalogRequest_{0};
  protocol::LogCatalog catalog_;
  bool hasCatalog_{false};
  QString catalogDeviceId_;
  bool populatingTree_{false};

  TaskStage taskStage_{TaskStage::None};
  QString taskId_;
  QString fileUrl_;
  bool taskIsDirect_{false};
  bool taskIsDeferred_{false};
  bool statusRequestInFlight_{false};
  quint64 statusRequestSeq_{0};
  quint64 taskToken_{0};

  // prepare 请求幂等重试：只在“同一会话 + 完全相同请求体 + 结果未知”时复用。
  bool reusablePrepare_{false};
  QString reusableRequestId_;
  QString reusableFingerprint_;
  QString lastSubmitDeviceId_;
  QString fallbackName_;
  QString lastLocalPath_;

  // 本地文件传输
  QString saveDirectory_;
  QString stagingPath_;
  QString suggestedName_;
  std::unique_ptr<QFile> partFile_;
  qint64 expectedTotal_{-1};
  qint64 receivedBytes_{0};
  bool responseStarted_{false};
  bool responseWritable_{false};
  int responseStatus_{0};
  bool canResumeAfterResponse_{false};
  QByteArray responseEtag_;            //!< 原样（含引号）用于下一次 If-Range
  QByteArray acceptRangesAfterResponse_;
  QString expectedDigestSha_;          //!< ETag 去掉引号后的 SHA-256（若有）
  QString fileError_;
  bool fileIdleTimedOut_{false};
  int fileAttempts_{0};
  quint64 resumeToken_{0};
  bool resumeScheduled_{false};
  // 大文件：流式写入时增量计算 SHA-256，不下载完再读一遍 30 GB 文件。
  QCryptographicHash fileHash_{QCryptographicHash::Sha256};
  bool fileHashActive_{false};
  qint64 transferStartedMs_{0};
  qint64 lastProgressUiMs_{0};
};

}  // namespace ui
}  // namespace ant_ui

#endif  // ANT_UI_UI_LOG_DOWNLOAD_DIALOG_H
