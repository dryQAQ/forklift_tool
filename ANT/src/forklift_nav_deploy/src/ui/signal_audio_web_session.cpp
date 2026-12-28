#include "forklift_nav_deploy/ui/signal_audio_web_session.h"
#include "forklift_nav_deploy/utils/path_utils.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include <QLockFile>
#include <QSaveFile>
#include <QSocketNotifier>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QThread>
#include <cerrno>
#include <fcntl.h>
#include <unistd.h>
#include <functional>

namespace forklift_nav {

// Chrome's private DevTools pipe allows a normal exit without exposing a TCP port.
class SignalAudioBrowserProcess : public QProcess {
public:
  explicit SignalAudioBrowserProcess(QObject* parent) : QProcess(parent) {
    for (auto& channel : channels_) {
      int descriptors[2];
      if (::pipe(descriptors) != 0) continue;
      for (int i = 0; i < 2; ++i) {
        channel[i] = ::fcntl(descriptors[i], F_DUPFD_CLOEXEC, 5);
        ::close(descriptors[i]);
      }
    }
    if (hasControlPipe()) {
      ::fcntl(channels_[0][1], F_SETFL, O_NONBLOCK);
      ::fcntl(channels_[1][0], F_SETFL, O_NONBLOCK);
      writeNotifier_ = new QSocketNotifier(channels_[0][1], QSocketNotifier::Write, this);
      writeNotifier_->setEnabled(false);
      connect(writeNotifier_, &QSocketNotifier::activated, this, [this](int) { flushCommands(); });
      responseNotifier_ = new QSocketNotifier(channels_[1][0], QSocketNotifier::Read, this);
      connect(responseNotifier_, &QSocketNotifier::activated, this, [this](int) {
        char response[4096];
        ssize_t count;
        while ((count = ::read(channels_[1][0], response, sizeof(response))) > 0)
          responses_.append(response, static_cast<int>(count));
        int end;
        while ((end = responses_.indexOf('\0')) >= 0) {
          const QJsonObject message = QJsonDocument::fromJson(responses_.left(end)).object();
          responses_.remove(0, end + 1);
          const int id = message.value("id").toInt();
          if (callbacks_.contains(id)) {
            const auto callback = callbacks_.take(id);
            callback(message);
          }
        }
      });
    }
  }
  ~SignalAudioBrowserProcess() override {
    if (responseNotifier_) responseNotifier_->setEnabled(false);
    if (writeNotifier_) writeNotifier_->setEnabled(false);
    for (auto& channel : channels_) {
      for (const int descriptor : channel) if (descriptor >= 0) ::close(descriptor);
    }
  }
  bool hasControlPipe() const {
    return channels_[0][0] >= 0 && channels_[0][1] >= 0 && channels_[1][0] >= 0 && channels_[1][1] >= 0;
  }
  bool requestClose() {
    return send("Browser.close", {}, {}, {});
  }
  void resetControl() {
    callbacks_.clear();
    commands_.clear();
    responses_.clear();
    pageSession_.clear();
    writeNotifier_->setEnabled(false);
  }
  void fillText(const QUrl& page, const QString& text, const std::function<void(const QString&)>& completed) {
    if (!pageSession_.isEmpty()) {
      evaluateText(text, completed);
      return;
    }
    command("Target.getTargets", {}, {}, [this, page, text, completed](const QJsonObject& message) {
      QString target;
      for (const auto& value : message.value("result").toObject().value("targetInfos").toArray()) {
        const auto info = value.toObject();
        const QUrl url(info.value("url").toString());
        if (info.value("type").toString() == "page" && url.scheme() == page.scheme() &&
            url.host() == page.host() && url.port() == page.port() && url.path() == page.path()) {
          target = info.value("targetId").toString();
          break;
        }
      }
      if (target.isEmpty()) { completed("wait"); return; }
      command("Target.attachToTarget", {{"targetId", target}, {"flatten", true}}, {},
          [this, text, completed](const QJsonObject& attached) {
        const QString session = attached.value("result").toObject().value("sessionId").toString();
        if (session.isEmpty()) { completed("wait"); return; }
        pageSession_ = session;
        evaluateText(text, completed);
      });
    });
  }
protected:
  void setupChildProcess() override {
    ::dup2(channels_[0][0], 3);
    ::dup2(channels_[1][1], 4);
  }
private:
  void evaluateText(const QString& text, const std::function<void(const QString&)>& completed) {
    // Wait for document scripts, but not images, adverts or other load-event dependencies.
    const QString literal = QString::fromUtf8(QJsonDocument(QJsonArray{text}).toJson(QJsonDocument::Compact));
    const QString expression = QStringLiteral(
            "(() => { if (document.readyState === 'loading') return 'wait';"
            "const navigation = performance.getEntriesByType('navigation')[0];"
            "if (navigation && !navigation.domContentLoadedEventEnd) return 'wait';"
            "const el = document.getElementById('UserInputTextarea');"
            "if (!el || el.tagName !== 'TEXTAREA' || el.disabled || el.readOnly || !el.getClientRects().length) return 'wait';"
            "const text = %1[0];"
            "if (el.maxLength >= 0 && text.length > el.maxLength) return 'too_long';"
            "Object.getOwnPropertyDescriptor(HTMLTextAreaElement.prototype, 'value').set.call(el, text);"
            "el.dispatchEvent(new Event('input', {bubbles:true}));"
            "el.dispatchEvent(new Event('change', {bubbles:true}));"
            "el.dispatchEvent(new KeyboardEvent('keyup', {bubbles:true}));"
            "el.focus(); return el.value === text ? 'filled' : 'wait'; })()").arg(literal);
    command("Runtime.evaluate", {{"expression", expression}, {"returnByValue", true}}, pageSession_,
            [this, completed](const QJsonObject& evaluated) {
          const QString result = evaluated.value("result").toObject().value("result").toObject().value("value").toString();
          if (evaluated.contains("error") || evaluated.isEmpty()) pageSession_.clear();
          if (result == "filled" || result == "too_long") {
            send("Target.detachFromTarget", {{"sessionId", pageSession_}}, {}, {});
            pageSession_.clear();
          }
          completed(result.isEmpty() ? "wait" : result);
        });
  }
  using Callback = std::function<void(const QJsonObject&)>;
  bool send(const QString& method, const QJsonObject& parameters, const QString& session, const Callback& callback) {
    if (!hasControlPipe() || state() == QProcess::NotRunning) return false;
    const int id = ++nextId_;
    QJsonObject message{{"id", id}, {"method", method}, {"params", parameters}};
    if (!session.isEmpty()) message.insert("sessionId", session);
    if (callback) {
      callbacks_.insert(id, callback);
      QTimer::singleShot(3000, this, [this, id]() {
        if (callbacks_.contains(id)) callbacks_.take(id)({});
      });
    }
    commands_ += QJsonDocument(message).toJson(QJsonDocument::Compact) + '\0';
    flushCommands();
    return true;
  }
  void command(const QString& method, const QJsonObject& parameters, const QString& session, const Callback& callback) {
    if (!send(method, parameters, session, callback)) callback({});
  }
  void flushCommands() {
    while (!commands_.isEmpty()) {
      const ssize_t count = ::write(channels_[0][1], commands_.constData(), commands_.size());
      if (count > 0) commands_.remove(0, static_cast<int>(count));
      else if (count < 0 && errno == EINTR) continue;
      else break;
    }
    writeNotifier_->setEnabled(!commands_.isEmpty());
  }
  int channels_[2][2]{{-1, -1}, {-1, -1}};
  QSocketNotifier* responseNotifier_ = nullptr;
  QSocketNotifier* writeNotifier_ = nullptr;
  QByteArray commands_, responses_;
  QString pageSession_;
  QHash<int, Callback> callbacks_;
  int nextId_ = 0;
};

class Mp3SaveWorker : public QThread {
public:
  Mp3SaveWorker(const QString& source, const QString& target, bool overwrite,
                const AudioFileVersion& expected, const SignalAudioSessionOptions& options)
      : source_(source), target_(target), overwrite_(overwrite), expected_(expected), options_(options) {}
  bool succeeded() const { return succeeded_; }
  QString error() const { return error_; }
protected:
  void run() override {
    succeeded_ = saveValidatedMp3(source_, target_, overwrite_, &error_, options_.probeProgram, &expected_,
                                  [this]() { return isInterruptionRequested(); }, options_.probeTimeoutMs);
  }
private:
  QString source_, target_, error_;
  bool overwrite_, succeeded_ = false;
  AudioFileVersion expected_;
  SignalAudioSessionOptions options_;
};

SignalAudioWebSession::SignalAudioWebSession(QObject* parent, const QString& profileDirectory,
                                             const SignalAudioSessionOptions& options)
    : QObject(parent), browser_(new SignalAudioBrowserProcess(this)), options_(options), profileDirectory_(profileDirectory.isEmpty()
          ? QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + "/forklift_nav_deploy/ttsmaker-profile"
          : profileDirectory) {
  poll_.setInterval(300);
  stopTimer_.setSingleShot(true);
  stopTimer_.setInterval(5000);
  textPoll_.setInterval(100);
  connect(&textPoll_, &QTimer::timeout, this, &SignalAudioWebSession::fillPageText);
  connect(&poll_, &QTimer::timeout, this, &SignalAudioWebSession::collectDownload);
  connect(&stopTimer_, &QTimer::timeout, this, [this]() { browser_->kill(); });
  connect(browser_.get(), &QProcess::started, this, [this]() {
    poll_.start();
    if (!pageText_.isEmpty()) { textWait_.start(); textPoll_.start(); fillPageText(); }
  });
  connect(browser_.get(), QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), this,
      [this](int, QProcess::ExitStatus) {
        collectDownload();
        poll_.stop();
        stopTimer_.stop();
        textPoll_.stop();
        browser_->resetControl();
        profileLock_.reset();
        finishIfIdle();
      });
  connect(browser_.get(), &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
    if (error != QProcess::FailedToStart) return;
    poll_.stop();
    textPoll_.stop();
    profileLock_.reset();
    emit failed(QStringLiteral("无法打开配音浏览器：%1").arg(browser_->errorString()));
    finishIfIdle();
  });
  // Browser diagnostics may contain account data. Drain them without logging.
  connect(browser_.get(), &QProcess::readyReadStandardError, this, [this]() { browser_->readAllStandardError(); });
  connect(browser_.get(), &QProcess::readyReadStandardOutput, this, [this]() { browser_->readAllStandardOutput(); });
}

SignalAudioWebSession::~SignalAudioWebSession() {
  browser_->disconnect(this);
  if (worker_) {
    worker_->disconnect(this);
    worker_->requestInterruption();
    if (!worker_->wait(2000)) {
      if (downloads_) downloads_->setAutoRemove(false);
      connect(worker_.get(), &QThread::finished, worker_.get(), &QObject::deleteLater);
      worker_.release();
    }
  }
  if (browser_->state() != QProcess::NotRunning) {
    stop();
    if (!browser_->waitForFinished(5000)) {
      browser_->kill();
      browser_->waitForFinished(1500);
    }
  }
}

bool SignalAudioWebSession::isActive() const {
  return browser_->state() != QProcess::NotRunning || savePending_;
}

QString SignalAudioWebSession::findBrowserExecutable() {
  for (const auto& name : {"google-chrome", "google-chrome-stable", "chromium", "chromium-browser"}) {
    const QString executable = QStandardPaths::findExecutable(QString::fromLatin1(name));
    if (!executable.isEmpty()) return executable;
  }
  return {};
}

bool SignalAudioWebSession::start(const QString& outputPath, bool overwrite, const QUrl& page, bool useSystemProxy,
                                   const AudioFileVersion* confirmedTarget, const QString& text) {
  if (isActive()) return false;
  const QString executable = options_.browserProgram.isEmpty() ? findBrowserExecutable()
      : QStandardPaths::findExecutable(options_.browserProgram);
  const QFileInfo target(outputPath);
  QString error;
  if (!browser_->hasControlPipe()) error = QStringLiteral("无法创建配音浏览器控制通道，请关闭对话框后重试");
  else if (executable.isEmpty()) error = QStringLiteral("未找到 Chrome / Chromium，请安装浏览器后重试，或导入已有 MP3");
  else if (!page.isValid() || (page.scheme() != "https" && page.scheme() != "http"))
    error = QStringLiteral("配音网页地址无效");
  else if (target.suffix().compare("mp3", Qt::CaseInsensitive) != 0)
    error = QStringLiteral("文件名必须以 .mp3 结尾");
  else if (!target.dir().exists() || !QFileInfo(target.absolutePath()).isWritable())
    error = QStringLiteral("保存目录不存在或不可写：%1").arg(target.absolutePath());
  else if (target.exists() && (!overwrite || !target.isFile()))
    error = QStringLiteral("目标文件已存在或不是普通文件：%1").arg(outputPath);
  else if (QStandardPaths::findExecutable(options_.probeProgram.isEmpty() ? "ffprobe" : options_.probeProgram).isEmpty())
    error = QStringLiteral("未找到音频解析器 ffprobe，请安装 ffmpeg 后重试");
  AudioFileVersion version;
  if (error.isEmpty() && !readAudioFileVersion(outputPath, &version, &error)) { emit failed(error); return false; }
  if (error.isEmpty() && confirmedTarget && !(version == *confirmedTarget))
    error = QStringLiteral("目标音频在确认期间被修改，未覆盖：%1").arg(outputPath);
  if (!error.isEmpty()) { emit failed(error); return false; }

  const QString profile = profileDirectory_;
  if (!QDir().mkpath(profile + "/Default")) {
    emit failed(QStringLiteral("无法创建配音浏览器配置目录：%1").arg(profile));
    return false;
  }
  profileLock_.reset(new QLockFile(profile + "/forklift-session.lock"));
  profileLock_->setStaleLockTime(0);
  if (!profileLock_->tryLock()) {
    profileLock_.reset();
    emit failed(QStringLiteral("已有配音网页正在使用，请先关闭该窗口后重试"));
    return false;
  }
  downloads_.reset(new QTemporaryDir(QDir::tempPath() + "/forklift-mp3-XXXXXX"));
  downloadDirectory_ = downloads_->path();
  if (!downloads_->isValid()) {
    profileLock_.reset();
    emit failed(QStringLiteral("无法创建配音浏览器临时目录"));
    return false;
  }
  // Preserve login/profile settings; only the download destination changes per session.
  const QString preferencesPath = profile + "/Default/Preferences";
  QJsonObject preferences;
  QFile existing(preferencesPath);
  if (existing.exists()) {
    QJsonParseError parseError;
    const bool opened = existing.open(QIODevice::ReadOnly);
    const QJsonDocument document = QJsonDocument::fromJson(opened ? existing.readAll() : QByteArray(), &parseError);
    if (!opened || parseError.error != QJsonParseError::NoError || !document.isObject()) {
      profileLock_.reset();
      emit failed(QStringLiteral("无法读取配音浏览器配置，原配置已保留：%1").arg(preferencesPath));
      return false;
    }
    preferences = document.object();
    existing.close();
  }
  QJsonObject download = preferences.value("download").toObject();
  download.insert("default_directory", downloadDirectory_);
  download.insert("prompt_for_download", false);
  download.insert("directory_upgrade", true);
  preferences.insert("download", download);
  QSaveFile file(preferencesPath);
  const QByteArray bytes = QJsonDocument(preferences).toJson();
  if (!file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size() || !file.commit()) {
    profileLock_.reset();
    emit failed(QStringLiteral("无法设置网页下载目录：%1").arg(file.errorString()));
    return false;
  }
  outputPath_ = target.absoluteFilePath();
  overwrite_ = overwrite;
  outputVersion_ = version;
  captureState_ = CaptureState::Waiting;
  rejected_.clear();
  stopping_ = false;
  operationOpen_ = true;
  webOperation_ = true;
  browser_->resetControl();
  page_ = page;
  pageText_ = text;
  textRequestPending_ = false;
  QStringList arguments{"--user-data-dir=" + profile, "--no-first-run", "--no-default-browser-check",
                        "--disable-background-mode", "--remote-debugging-pipe", "--app=" + page.toString()};
  if (!useSystemProxy) arguments.append("--no-proxy-server");
  arguments.append(options_.browserArguments);
  browser_->start(executable, arguments);
  emit activeChanged(true);
  return true;
}

void SignalAudioWebSession::fillPageText() {
  if (stopping_ || !textPoll_.isActive()) return;
  if (textWait_.elapsed() >= options_.textFillTimeoutMs) {
    textPoll_.stop();
    emit textFillFailed(QStringLiteral("文案未自动填入：网页未就绪或未找到正文输入框，请检查网页连接或登录状态"));
    return;
  }
  if (textRequestPending_) return;
  textRequestPending_ = true;
  browser_->fillText(page_, pageText_, [this](const QString& result) {
    textRequestPending_ = false;
    if (stopping_ || !textPoll_.isActive()) return;
    if (result == "filled") {
      textPoll_.stop();
      emit textFilled();
    } else if (result == "too_long") {
      textPoll_.stop();
      emit textFillFailed(QStringLiteral("文案超过网页输入框的字数上限，未填入或截断，请缩短文案"));
    }
  });
}

void SignalAudioWebSession::stop() {
  if (!isActive() || stopping_) return;
  stopping_ = true;
  textPoll_.stop();
  poll_.stop();
  if (worker_) {
    worker_->requestInterruption();
    if (pendingDownloaded_ && downloads_) downloads_->setAutoRemove(false);
  }
  if (browser_->state() == QProcess::NotRunning) { finishIfIdle(); return; }
  // Ask this profile to quit normally so Chrome flushes cookies before exiting.
  if (!browser_->requestClose()) browser_->terminate();
  stopTimer_.start();
}

void SignalAudioWebSession::collectDownload() {
  if (!webOperation_ || captureState_ == CaptureState::Saved || savePending_ || stopping_ || downloadDirectory_.isEmpty()) return;
  const QStringList files = QDir(downloadDirectory_).entryList({"*.mp3"}, QDir::Files, QDir::Time | QDir::Reversed);
  for (const QString& name : files) {
    const QString source = QDir(downloadDirectory_).filePath(name);
    AudioFileVersion version;
    QString error;
    if (!readAudioFileVersion(source, &version, &error) || !version.exists) continue;
    if (rejected_.contains(source) && rejected_.value(source) == version) continue;
    pendingVersion_ = version;
    beginSave(source, true);
    return;
  }
}

bool SignalAudioWebSession::importMp3(const QString& source, const QString& target, bool overwrite,
                                       const AudioFileVersion* confirmedTarget) {
  if (isActive()) return false;
  QString error;
  AudioFileVersion version;
  if (!readAudioFileVersion(target, &version, &error)) { emit failed(error); return false; }
  if (confirmedTarget && !(version == *confirmedTarget)) {
    emit failed(QStringLiteral("目标音频在确认期间被修改，未覆盖：%1").arg(target));
    return false;
  }
  outputPath_ = QFileInfo(expandHomePath(target)).absoluteFilePath();
  overwrite_ = overwrite;
  outputVersion_ = version;
  stopping_ = false;
  operationOpen_ = true;
  webOperation_ = false;
  beginSave(source, false);
  return true;
}

void SignalAudioWebSession::beginSave(const QString& source, bool downloaded) {
  pendingSource_ = source;
  pendingDownloaded_ = downloaded;
  savePending_ = true;
  captureState_ = CaptureState::Processing;
  worker_.reset(new Mp3SaveWorker(source, outputPath_, overwrite_, outputVersion_, options_));
  connect(worker_.get(), &QThread::finished, this, [this]() {
    auto completed = std::move(worker_);
    completed->wait();
    savePending_ = false;
    if (completed->succeeded()) {
      captureState_ = CaptureState::Saved;
      emit fileSaved(outputPath_);
      stop();
    } else {
      captureState_ = CaptureState::Waiting;
      QString error = completed->error();
      if (pendingDownloaded_) {
        rejected_.insert(pendingSource_, pendingVersion_);
        if (downloads_) downloads_->setAutoRemove(false);
        error += QStringLiteral("\n原下载文件保留：%1").arg(pendingSource_);
      }
      emit failed(error);
      if (!stopping_) collectDownload();
    }
    finishIfIdle();
  });
  worker_->start();
  emit activeChanged(true);
  emit processingStarted();
}

void SignalAudioWebSession::finishIfIdle() {
  if (!operationOpen_ || isActive()) return;
  operationOpen_ = false;
  emit activeChanged(false);
  emit ended();
}

bool SignalAudioWebSession::saveMp3(const QString& source, const QString& target, bool overwrite, QString* error) {
  return saveValidatedMp3(source, target, overwrite, error);
}

}  // namespace forklift_nav
