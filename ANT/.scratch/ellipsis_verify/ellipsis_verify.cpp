#include "ant_ui/perception/perception_page.h"

#include <QApplication>
#include <QDir>
#include <QFontMetrics>
#include <QListWidget>
#include <QPushButton>
#include <QSplitter>
#include <QSurfaceFormat>
#include <QTimer>

#include <cstdio>

using ant_ui::perception::PerceptionPage;

static QStringList suiteListText(const PerceptionPage& page)
{
  QStringList rows;
  const QListWidget* list = page.findChild<QListWidget*>(QStringLiteral("suiteList"));
  if (list == nullptr)
  {
    return rows;
  }
  for (int i = 0; i < list->count(); ++i)
  {
    rows << list->item(i)->text();
  }
  return rows;
}

int main(int argc, char** argv)
{
  QSurfaceFormat format;
  format.setVersion(3, 3);
  format.setProfile(QSurfaceFormat::CoreProfile);
  format.setDepthBufferSize(24);
  format.setSamples(4);
  QSurfaceFormat::setDefaultFormat(format);
  QApplication application(argc, argv);
  application.setOrganizationName(QStringLiteral("ANT Ellipsis Verify"));
  application.setApplicationName(QStringLiteral("ellipsis_verify"));

  const QString root = argc > 1 ? QString::fromLocal8Bit(argv[1])
                                : QDir::current().filePath(QStringLiteral("perception"));
  PerceptionPage page;
  page.resize(1480, 920);
  page.setPerceptionConfigRootsForTesting(root, QStringLiteral("workspace/config/perception"));
  page.setFileLocationChooser([](PerceptionPage::FileScope, PerceptionPage::FileScope* chosen) {
    *chosen = PerceptionPage::FileScope::Local;
    return true;
  });
  page.show();

  QTimer::singleShot(400, &page, [&page]() {
    for (QPushButton* button : page.findChildren<QPushButton*>())
    {
      if (button->text() == QStringLiteral("离线训练"))
      {
        button->click();
        return;
      }
    }
    std::fprintf(stderr, "training button not found\n");
  });
  QTimer::singleShot(1500, &page, [&page, &application]() {
    const bool saved = page.grab().save(QStringLiteral("verify_training.png"));
    QListWidget* list = page.findChild<QListWidget*>(QStringLiteral("suiteList"));
    std::printf("saved=%d list=%p count=%d\n", saved ? 1 : 0, static_cast<void*>(list),
                list != nullptr ? list->count() : -1);
    if (list != nullptr)
    {
      std::printf("viewport_width=%d delegate=%s elide_mode=%d\n", list->viewport()->width(),
                  list->itemDelegate()->metaObject()->className(), static_cast<int>(list->textElideMode()));
    }
    const QStringList rows = suiteListText(page);
    for (const QString& row : rows)
    {
      std::printf("ROW[%s]\n", row.toUtf8().constData());
      if (list != nullptr)
      {
        const QFontMetrics metrics(list->font());
        const QStringList parts = row.split(QLatin1Char('\n'));
        for (const QString& part : parts)
        {
          std::printf("  WIDTH=%d [%s]\n", metrics.horizontalAdvance(part),
                      part.toUtf8().constData());
          std::printf("  WIDTH_SINGLE=%d [%s]\n",
                      metrics.horizontalAdvance(QString(part).replace(QStringLiteral("  ·  "),
                                                                      QStringLiteral(" · "))),
                      QString(part).replace(QStringLiteral("  ·  "), QStringLiteral(" · "))
                          .toUtf8()
                          .constData());
        }
      }
    }
    for (QPushButton* button : page.findChildren<QPushButton*>())
    {
      if (button->text().contains(QStringLiteral("配置包")) ||
          button->text() == QStringLiteral("另存为") || button->text() == QStringLiteral("删除") ||
          button->text().endsWith(QStringLiteral("…")))
      {
        std::printf("BUTTON[%s]\n", button->text().toUtf8().constData());
      }
    }
    QSplitter* splitter = page.findChild<QSplitter*>(QStringLiteral("percSplitter"));
    if (splitter != nullptr && splitter->count() == 3)
    {
      QList<int> sizes = splitter->sizes();
      sizes[0] = 224;
      sizes[1] += splitter->sizes()[0] - 224;
      splitter->setSizes(sizes);
      QTimer::singleShot(500, &page, [&page, &application, list, sizes]() {
        page.grab().save(QStringLiteral("verify_narrow.png"));
        std::printf("after_resize viewport_width=%d sizes=%d,%d,%d\n",
                    list != nullptr ? list->viewport()->width() : -1,
                    sizes.at(0), sizes.at(1), sizes.at(2));
        application.exit(0);
      });
      return;
    }
    application.exit(0);
  });
  return application.exec();
}
