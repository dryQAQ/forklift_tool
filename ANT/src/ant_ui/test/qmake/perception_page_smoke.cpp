#include "ant_ui/perception/perception_controller.h"
#include "ant_ui/perception/perception_page.h"
#include "ant_ui/perception/perception_scene_widget.h"

#include <QApplication>
#include <QPixmap>
#include <QSplitter>
#include <QSurfaceFormat>
#include <QTabWidget>
#include <QTimer>

#include <cstdio>

using namespace ant_ui::perception;

int main(int argc, char** argv)
{
  QSurfaceFormat format;
  format.setVersion(3, 3);
  format.setProfile(QSurfaceFormat::CoreProfile);
  format.setDepthBufferSize(24);
  format.setSamples(4);
  QSurfaceFormat::setDefaultFormat(format);
  QApplication application(argc, argv);
  application.setApplicationName(QStringLiteral("ANT UI"));
  application.setOrganizationName(QStringLiteral("ANT"));

  PerceptionPage page;
  page.resize(1480, 940);
  page.controller()->startTrainingExample();
  page.show();
  page.reloadVehicleModelFromSettings();

  const QString prefix = argc > 1 ? QString::fromLocal8Bit(argv[1])
                                  : QStringLiteral("perception_page_smoke");
  QTimer::singleShot(900, &page, [&page, prefix, &application]() {
    const bool overview = page.grab().save(prefix + QStringLiteral("_overview.png"));
    QTabWidget* tabs = page.findChild<QTabWidget*>();
    if (tabs != nullptr)
    {
      tabs->setCurrentIndex(2);
    }
    QTimer::singleShot(650, &page, [&page, prefix, overview, &application]() {
      const bool protection = page.grab().save(prefix + QStringLiteral("_protection.png"));
      const bool gl = page.scene()->isOpenGLAvailable();
      QSplitter* splitter = page.findChild<QSplitter*>(QStringLiteral("percSplitter"));
      QWidget* inspector = splitter != nullptr && splitter->count() == 3
                               ? splitter->widget(2)
                               : nullptr;
      const bool inspectorAtMaxWidth =
          inspector != nullptr && inspector->width() == inspector->maximumWidth();
      std::printf("overview=%d protection=%d gl=%d message=%s\n", overview ? 1 : 0,
                  protection ? 1 : 0, gl ? 1 : 0,
                  page.scene()->openGLMessage().toUtf8().constData());
      std::printf("vehicle_model=%d vehicle_triangles=%d\n",
                  page.scene()->hasVehicleModel() ? 1 : 0,
                  page.scene()->vehicleModelTriangleCount());
      std::printf("inspector_width=%d inspector_max_width=%d inspector_at_max=%d\n",
                  inspector != nullptr ? inspector->width() : 0,
                  inspector != nullptr ? inspector->maximumWidth() : 0,
                  inspectorAtMaxWidth ? 1 : 0);
      application.exit(overview && protection && gl && inspectorAtMaxWidth ? 0 : 2);
    });
  });
  return application.exec();
}
