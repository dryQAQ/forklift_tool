#include <QApplication>
#include <QLabel>
#include <QTimer>
#include <QDebug>
#include <QCursor>
#include "../../src/ant_ui/src/perception/perception_property_help.h"

using namespace ant_ui::perception;

int main(int argc, char** argv)
{
  QApplication app(argc, argv);
  QLabel label(QStringLiteral("清除延时"));
  label.setToolTip(QStringLiteral("route_work.clear_ms"));
  label.resize(260, 76); label.move(520, 220); label.show(); app.processEvents(); QCursor::setPos(label.mapToGlobal(QPoint(10, 10))); app.processEvents();
  attachPropertyHelp(&label, label.text(), label.toolTip());
  if (!label.accessibleDescription().contains(QStringLiteral("解除路线障碍状态"))) return 1;
  if (propertyDescription("body_3d.directions.rear.groups.default.stop_boxes[1].width").isEmpty()) return 2;
  QMouseEvent click(QEvent::MouseButtonPress, QPointF(4,4), Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
  QApplication::sendEvent(&label, &click);
  app.processEvents();
  if (!(propertyHelpPopup(&label) && propertyHelpPopup(&label)->isVisible()) || !propertyHelpPopup(&label)->text().contains(QStringLiteral("route_work.clear_ms"))) return 3;
  QEvent leave(QEvent::Leave);
  QApplication::sendEvent(&label, &leave);
  QTimer::singleShot(500, &app, [&app, &label](){ app.exit((propertyHelpPopup(&label) && propertyHelpPopup(&label)->isVisible()) ? 4 : 0); });
  return app.exec();
}


