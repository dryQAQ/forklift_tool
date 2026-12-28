#include "ant_ui/perception/perception_page.h"
#include <QApplication>
#include <QCoreApplication>
#include <QSplitter>
#include <QTextStream>
#include <QTimer>

using namespace ant_ui::perception;

int main(int argc, char** argv)
{
  QApplication app(argc, argv);
  PerceptionPage page;
  page.resize(1480, 940);
  page.show();
  QTextStream out(stdout);
  auto report = [&](const char* tag) {
    QCoreApplication::processEvents();
    QSplitter* splitter = page.findChild<QSplitter*>(QStringLiteral("percSplitter"));
    if (!splitter || splitter->count() != 3) { out << "missing splitter\n"; return; }
    QWidget* right = splitter->widget(2);
    const QList<int> sizes = splitter->sizes();
    out << tag << " page=" << page.width() << " splitter=" << splitter->width()
        << " left=" << sizes.at(0) << " center=" << sizes.at(1)
        << " right=" << sizes.at(2) << " rightWidth=" << right->width()
        << " rightMax=" << right->maximumWidth()
        << " atMax=" << (right->width() == right->maximumWidth()) << "\n";
  };
  QTimer::singleShot(100, [&]() {
    report("initial");
    for (int width : {1280, 1360, 1440, 1480, 1600, 1920}) {
      page.resize(width, 940);
      report(QByteArray::number(width).constData());
    }
    app.quit();
  });
  return app.exec();
}
