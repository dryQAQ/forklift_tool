#ifndef FORKLIFT_NAV_DEPLOY_SIGNAL_AUDIO_WEB_SESSION_H
#define FORKLIFT_NAV_DEPLOY_SIGNAL_AUDIO_WEB_SESSION_H

#include <QObject>
#include <QProcess>
#include <QTimer>
#include <QUrl>
#include <QHash>
#include <QElapsedTimer>
#include <QStringList>
#include <memory>
#include "forklift_nav_deploy/ui/mp3_file_io.h"

class QTemporaryDir;
class QLockFile;

namespace forklift_nav {

class SignalAudioBrowserProcess;
class Mp3SaveWorker;

struct SignalAudioSessionOptions {
  QString browserProgram;
  QString probeProgram;
  QStringList browserArguments;
  int probeTimeoutMs = 10000;
  int textFillTimeoutMs = 60000;
};

class SignalAudioWebSession : public QObject {
  Q_OBJECT
public:
  explicit SignalAudioWebSession(QObject* parent = nullptr, const QString& profileDirectory = {},
                                  const SignalAudioSessionOptions& options = {});
  ~SignalAudioWebSession() override;
  bool start(const QString& outputPath, bool overwrite,
             const QUrl& page = QUrl(QStringLiteral("https://ttsmaker.cn/")), bool useSystemProxy = false,
             const AudioFileVersion* confirmedTarget = nullptr, const QString& text = {});
  bool importMp3(const QString& source, const QString& target, bool overwrite,
                 const AudioFileVersion* confirmedTarget = nullptr);
  bool isActive() const;
  void stop();
  static bool saveMp3(const QString& source, const QString& target, bool overwrite, QString* error);
  static QString findBrowserExecutable();

signals:
  void activeChanged(bool active);
  void fileSaved(const QString& path);
  void failed(const QString& error);
  void ended();
  void processingStarted();
  void textFilled();
  void textFillFailed(const QString& error);

private:
  void collectDownload();
  void beginSave(const QString& source, bool downloaded);
  void finishIfIdle();
  void fillPageText();
  std::unique_ptr<SignalAudioBrowserProcess> browser_;
  std::unique_ptr<Mp3SaveWorker> worker_;
  SignalAudioSessionOptions options_;
  QTimer poll_;
  QTimer stopTimer_;
  QTimer textPoll_;
  QElapsedTimer textWait_;
  QUrl page_;
  QString pageText_;
  bool textRequestPending_ = false;
  QString profileDirectory_;
  std::unique_ptr<QLockFile> profileLock_;
  std::unique_ptr<QTemporaryDir> downloads_;
  QString outputPath_;
  QString downloadDirectory_;
  bool overwrite_ = false;
  enum class CaptureState { Waiting, Processing, Saved };
  CaptureState captureState_ = CaptureState::Waiting;
  AudioFileVersion outputVersion_;
  AudioFileVersion pendingVersion_;
  QHash<QString, AudioFileVersion> rejected_;
  QString pendingSource_;
  bool pendingDownloaded_ = false;
  bool savePending_ = false;
  bool stopping_ = false;
  bool operationOpen_ = false;
  bool webOperation_ = false;
};

}  // namespace forklift_nav

#endif
