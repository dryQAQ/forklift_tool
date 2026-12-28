#ifndef FORKLIFT_NAV_DEPLOY_SIGNAL_CONFIG_DIALOG_H
#define FORKLIFT_NAV_DEPLOY_SIGNAL_CONFIG_DIALOG_H

#include <QDialog>
#include "forklift_nav_deploy/ui/signal_config_document.h"

class QCheckBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QTableWidget;
class QTabWidget;
class QCloseEvent;

namespace forklift_nav {

class SignalDeploymentCheck;

class SignalConfigDialog : public QDialog {
  Q_OBJECT
public:
  /**
   * @param access 非空表示两份配置在车体上：读写走注入的文件访问层，
   *               路径不可在本机重新选择（「打开配置」变为「重新读取」）；
   *               空 = 本机文件（工具原有行为）。
   */
  explicit SignalConfigDialog(const QString& signalPath, const QString& constraintsPath,
                              QWidget* parent = nullptr,
                              const SignalConfigFileAccess& access = SignalConfigFileAccess());
  QString signalPath() const { return document_.signalPath(); }
  QString constraintsPath() const { return document_.constraintsPath(); }

protected:
  void reject() override;
  void closeEvent(QCloseEvent* event) override;

private:
  void reloadFiles();
  void rebuild();
  void buildOutputs();
  void buildStates();
  void buildSignalSettings();
  void buildBusinessSettings();
  void buildDictionaries();
  void filterRows();
  void syncPriorityOrder();
  void updateEditingState();
  void refreshStatus();
  void openFiles(bool importing);
  bool save();
  bool confirmDiscard();
  void moveSelected(int offset);
  QTableWidget* createTable(const QStringList& headers, const QString& objectName);

  SignalConfigDocument document_;
  QLineEdit* signalPathEdit_;
  QLineEdit* constraintsPathEdit_;
  QLineEdit* search_;
  QCheckBox* editing_;
  QTabWidget* tabs_;
  QTableWidget* outputs_ = nullptr;
  QTableWidget* states_ = nullptr;
  QTableWidget* sounds_ = nullptr;
  QLabel* status_;
  QPushButton* open_;
  QPushButton* save_;
  QPushButton* up_;
  QPushButton* down_;
  QPushButton* import_;
  QPushButton* export_;
  QPushButton* reset_;
  QPushButton* deploymentButton_;
  SignalDeploymentCheck* deployment_;
  bool rebuilding_ = false;
  /** 车体模式：路径与读写都由注入的 SignalConfigFileAccess 提供。 */
  bool remote_ = false;
};

}  // namespace forklift_nav

#endif
