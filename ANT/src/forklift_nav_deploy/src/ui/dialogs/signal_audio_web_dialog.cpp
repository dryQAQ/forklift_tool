#include "forklift_nav_deploy/ui/dialogs/signal_audio_web_dialog.h"
#include "forklift_nav_deploy/ui/dialog_presenter.h"
#include "forklift_nav_deploy/utils/path_utils.h"

#include <QApplication>
#include <QClipboard>
#include <QCheckBox>
#include <QCloseEvent>
#include <QDesktopServices>
#include <QDir>
#include <QFileInfo>
#include <QFormLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSettings>
#include <QStyle>
#include <QToolButton>
#include <QVBoxLayout>

namespace forklift_nav {

SignalAudioWebDialog::SignalAudioWebDialog(int soundId, const QString& description,
                                         const QString& defaultDirectory, QWidget* parent)
    : QDialog(parent), soundId_(soundId), directory_(new QLineEdit(this)), filename_(new QLineEdit(this)),
      destination_(new QLineEdit(this)),
      text_(new QPlainTextEdit(description, this)), status_(new QLabel(this)),
      launch_(new QPushButton(QStringLiteral("打开配音网页"), this)),
      useSystemProxy_(new QCheckBox(QStringLiteral("使用系统代理"), this)),
      import_(new QPushButton(QStringLiteral("导入 MP3"), this)), browse_(new QToolButton(this)),
      stop_(new QToolButton(this)), play_(new QToolButton(this)) {
  setObjectName(QStringLiteral("signalAudioWebDialog"));
  setWindowTitle(QStringLiteral("网页配音 · 音频 %1").arg(soundId));
  resize(650, 430);
  setMinimumSize(480, 350);
  directory_->setObjectName(QStringLiteral("signalAudioDirectory"));
  filename_->setObjectName(QStringLiteral("signalAudioFilename"));
  destination_->setObjectName(QStringLiteral("signalAudioDestination"));
  destination_->setReadOnly(true);
  text_->setObjectName(QStringLiteral("signalAudioText"));
  launch_->setObjectName(QStringLiteral("signalAudioLaunch"));
  useSystemProxy_->setObjectName(QStringLiteral("signalAudioUseSystemProxy"));
  import_->setObjectName(QStringLiteral("signalAudioImport"));
  status_->setObjectName(QStringLiteral("signalAudioStatus"));
  status_->setWordWrap(true);
  status_->setTextFormat(Qt::PlainText);
  text_->setMinimumHeight(100);
  text_->setStyleSheet("QPlainTextEdit { background: #383838; color: white; border: 1px solid #666666; }");
  QSettings settings;
  useSystemProxy_->setChecked(settings.value("signalAudio/useSystemProxy", false).toBool());
  directory_->setText(settings.value("signalAudio/directory", defaultDirectory).toString());
  filename_->setText(QStringLiteral("%1.mp3").arg(soundId));
  auto updateDestination = [this]() {
    destination_->setText(targetPath());
    destination_->setToolTip(destination_->text());
    destination_->setCursorPosition(0);
  };
  connect(directory_, &QLineEdit::textChanged, this, updateDestination);
  connect(filename_, &QLineEdit::textChanged, this, updateDestination);
  updateDestination();
  browse_->setIcon(style()->standardIcon(QStyle::SP_DirOpenIcon));
  browse_->setToolTip(QStringLiteral("选择保存目录"));
  stop_->setIcon(style()->standardIcon(QStyle::SP_BrowserStop));
  stop_->setToolTip(QStringLiteral("关闭配音网页"));
  play_->setIcon(style()->standardIcon(QStyle::SP_MediaPlay));
  play_->setToolTip(QStringLiteral("试听已保存的 MP3"));
  play_->setObjectName(QStringLiteral("signalAudioPlay"));
  auto* copy = new QToolButton(this);
  copy->setIcon(style()->standardIcon(QStyle::SP_FileDialogContentsView));
  copy->setToolTip(QStringLiteral("复制播报文案"));
  copy->setObjectName(QStringLiteral("signalAudioCopy"));
  launch_->setIcon(style()->standardIcon(QStyle::SP_DriveNetIcon));
  import_->setIcon(style()->standardIcon(QStyle::SP_DialogOpenButton));
  auto* close = new QPushButton(QStringLiteral("关闭"), this);
  auto* form = new QFormLayout();
  auto* directoryRow = new QHBoxLayout();
  directoryRow->addWidget(directory_, 1);
  directoryRow->addWidget(browse_);
  form->addRow(QStringLiteral("保存根目录"), directoryRow);
  form->addRow(QStringLiteral("文件名"), filename_);
  form->addRow(QStringLiteral("保存路径"), destination_);
  form->addRow(QStringLiteral("网络"), useSystemProxy_);
  auto* textTitle = new QHBoxLayout();
  textTitle->addWidget(new QLabel(QStringLiteral("播报文案"), this));
  textTitle->addStretch();
  textTitle->addWidget(copy);
  auto* buttons = new QHBoxLayout();
  buttons->addWidget(launch_);
  buttons->addWidget(stop_);
  buttons->addWidget(import_);
  buttons->addWidget(play_);
  buttons->addStretch();
  buttons->addWidget(close);
  auto* layout = new QVBoxLayout(this);
  layout->addLayout(form);
  layout->addLayout(textTitle);
  layout->addWidget(text_, 1);
  layout->addWidget(status_);
  layout->addLayout(buttons);
  setActive(false);

  connect(copy, &QToolButton::clicked, this, [this]() {
    QApplication::clipboard()->setText(text_->toPlainText());
    status_->setText(QStringLiteral("播报文案已复制"));
  });
  connect(browse_, &QToolButton::clicked, this, [this]() {
    const QString directory = DialogPresenter::existingDirectory(this, QStringLiteral("MP3 保存目录"), directory_->text());
    if (!directory.isEmpty()) directory_->setText(directory);
  });
  connect(launch_, &QPushButton::clicked, this, [this]() {
    const QString path = outputPath();
    if (path.isEmpty() || !confirmOverwrite(path)) return;
    received_ = false;
    if (session_.start(path, QFileInfo::exists(path), QUrl(QStringLiteral("https://ttsmaker.cn/")),
                       useSystemProxy_->isChecked(), &confirmedTarget_, text_->toPlainText())) {
      QSettings().setValue("signalAudio/directory", directory_->text());
      QSettings().setValue("signalAudio/useSystemProxy", useSystemProxy_->isChecked());
      status_->setText(QStringLiteral("正在打开中国站网页并填入文案"));
    }
  });
  connect(import_, &QPushButton::clicked, this, [this]() {
    const QString source = DialogPresenter::openFileName(this, QStringLiteral("选择 MP3"), directory_->text(), "MP3 (*.mp3 *.MP3)");
    if (source.isEmpty()) return;
    const QString path = outputPath();
    if (path.isEmpty() || !confirmOverwrite(path)) return;
    received_ = false;
    session_.importMp3(source, path, QFileInfo::exists(path), &confirmedTarget_);
  });
  connect(stop_, &QToolButton::clicked, this, [this]() {
    if (QMessageBox::question(this, QStringLiteral("停止配音操作"), QStringLiteral("结束当前音频处理并关闭配音网页？"),
        QMessageBox::Yes | QMessageBox::No, QMessageBox::No) == QMessageBox::Yes) session_.stop();
  });
  connect(play_, &QToolButton::clicked, this, [this]() {
    if (!QDesktopServices::openUrl(QUrl::fromLocalFile(savedPath_))) status_->setText(QStringLiteral("无法打开系统音频播放器"));
  });
  connect(close, &QPushButton::clicked, this, &SignalAudioWebDialog::reject);
  connect(&session_, &SignalAudioWebSession::activeChanged, this, &SignalAudioWebDialog::setActive);
  connect(&session_, &SignalAudioWebSession::fileSaved, this, &SignalAudioWebDialog::recordSaved);
  connect(&session_, &SignalAudioWebSession::processingStarted, this, [this]() {
    received_ = false;
    status_->setText(QStringLiteral("正在校验并保存 MP3"));
  });
  connect(&session_, &SignalAudioWebSession::textFilled, this, [this]() {
    if (!received_) status_->setText(QStringLiteral("文案已填入网页 · 等待导出 MP3"));
  });
  connect(&session_, &SignalAudioWebSession::textFillFailed, this, [this](const QString& error) {
    if (!received_) status_->setText(error);
  });
  connect(&session_, &SignalAudioWebSession::failed, this, [this](const QString& error) { received_ = true; status_->setText(error); });
  connect(&session_, &SignalAudioWebSession::ended, this, [this]() {
    if (!received_) status_->setText(QStringLiteral("配音网页已关闭，未收到 MP3"));
    if (closing_) QDialog::reject();
  });
}

QString SignalAudioWebDialog::targetPath() const {
  const QString root = expandHomePath(directory_->text().trimmed());
  if (root.isEmpty()) return {};
  const QString folder = QStringLiteral("%1").arg(soundId_, 3, 10, QLatin1Char('0'));
  return QDir(QDir(root).absoluteFilePath(folder)).filePath(filename_->text().trimmed());
}

QString SignalAudioWebDialog::outputPath() {
  const QString name = filename_->text().trimmed();
  if (name.isEmpty() || name.contains('/') || name.contains('\\') ||
      QFileInfo(name).suffix().compare("mp3", Qt::CaseInsensitive) != 0) {
    status_->setText(QStringLiteral("请输入以 .mp3 结尾的文件名，文件名不能包含路径"));
    return {};
  }
  const QString directory = expandHomePath(directory_->text().trimmed());
  if (!QDir(directory).exists() || directory.isEmpty()) {
    status_->setText(QStringLiteral("请选择存在的保存目录"));
    return {};
  }
  const QString path = targetPath();
  const QString folder = QFileInfo(path).absolutePath();
  if (!QDir().mkpath(folder)) {
    status_->setText(QStringLiteral("无法创建音频目录：%1").arg(folder));
    return {};
  }
  return path;
}

bool SignalAudioWebDialog::confirmOverwrite(const QString& path) {
  QString error;
  if (!readAudioFileVersion(path, &confirmedTarget_, &error)) { status_->setText(error); return false; }
  return !confirmedTarget_.exists || QMessageBox::question(this, QStringLiteral("覆盖 MP3"),
      QStringLiteral("覆盖已有文件？\n%1").arg(path), QMessageBox::Yes | QMessageBox::No,
      QMessageBox::No) == QMessageBox::Yes;
}

void SignalAudioWebDialog::setActive(bool active) {
  text_->setReadOnly(active);
  directory_->setReadOnly(active);
  filename_->setReadOnly(active);
  browse_->setEnabled(!active);
  launch_->setEnabled(!active);
  useSystemProxy_->setEnabled(!active);
  import_->setEnabled(!active);
  stop_->setEnabled(active);
  play_->setEnabled(!savedPath_.isEmpty());
}

void SignalAudioWebDialog::recordSaved(const QString& path) {
  received_ = true;
  savedPath_ = path;
  QSettings().setValue("signalAudio/directory", directory_->text());
  play_->setEnabled(true);
  status_->setText(QStringLiteral("MP3 已保存：%1").arg(path));
}

void SignalAudioWebDialog::reject() {
  if (!session_.isActive()) { QDialog::reject(); return; }
  if (QMessageBox::question(this, QStringLiteral("关闭配音"), QStringLiteral("关闭配音网页并结束本次导出？已保存的 MP3 会保留。"),
      QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes) return;
  closing_ = true;
  session_.stop();
}

void SignalAudioWebDialog::closeEvent(QCloseEvent* event) {
  event->ignore();
  reject();
}

}  // namespace forklift_nav
