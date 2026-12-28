#ifndef FORKLIFT_NAV_DEPLOY_SIGNAL_AUDIO_WEB_DIALOG_H
#define FORKLIFT_NAV_DEPLOY_SIGNAL_AUDIO_WEB_DIALOG_H

#include <QDialog>
#include "forklift_nav_deploy/ui/signal_audio_web_session.h"

class QLabel;
class QLineEdit;
class QPlainTextEdit;
class QPushButton;
class QToolButton;
class QCheckBox;

namespace forklift_nav {

class SignalAudioWebDialog : public QDialog {
public:
  SignalAudioWebDialog(int soundId, const QString& description, const QString& defaultDirectory,
                       QWidget* parent = nullptr);
protected:
  void reject() override;
  void closeEvent(QCloseEvent* event) override;
private:
  QString outputPath();
  QString targetPath() const;
  bool confirmOverwrite(const QString& path);
  void setActive(bool active);
  void recordSaved(const QString& path);
  int soundId_;
  SignalAudioWebSession session_;
  QLineEdit* directory_;
  QLineEdit* filename_;
  QLineEdit* destination_;
  QPlainTextEdit* text_;
  QLabel* status_;
  QPushButton* launch_;
  QCheckBox* useSystemProxy_;
  QPushButton* import_;
  QToolButton* browse_;
  QToolButton* stop_;
  QToolButton* play_;
  QString savedPath_;
  bool received_ = false;
  bool closing_ = false;
  AudioFileVersion confirmedTarget_;
};

}  // namespace forklift_nav

#endif
