#ifndef FORKLIFT_NAV_DEPLOY_VEHICLE_ERROR_WIDGET_H
#define FORKLIFT_NAV_DEPLOY_VEHICLE_ERROR_WIDGET_H

#include <QFrame>

class QLabel;
class QWidget;

namespace forklift_nav {

class VehicleErrorMonitor;

class VehicleErrorWidget : public QFrame {
  Q_OBJECT

public:
  explicit VehicleErrorWidget(VehicleErrorMonitor* monitor, QWidget* parent = nullptr);
  void showDetailsDialog(QWidget* parent = nullptr);

private slots:
  void refresh();

private:
  VehicleErrorMonitor* monitor_;
  QLabel* levelLabel_;
  QLabel* messageLabel_;
  QLabel* codeLabel_;
};

}  // namespace forklift_nav

#endif
