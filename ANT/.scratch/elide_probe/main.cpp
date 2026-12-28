#include <QApplication>
#include <QListWidget>
#include <QStyledItemDelegate>
#include <QStyleOptionViewItem>
#include <QPainter>
#include <QImage>
#include <QDebug>

class SuiteDelegate : public QStyledItemDelegate
{
public:
  explicit SuiteDelegate(QObject* parent = nullptr) : QStyledItemDelegate(parent) {}

  void paint(QPainter* painter, const QStyleOptionViewItem& option,
             const QModelIndex& index) const override
  {
    const QString text = index.data(Qt::DisplayRole).toString();
    if (!text.contains(QLatin1Char('\n')))
    {
      QStyledItemDelegate::paint(painter, option, index);
      return;
    }
    QStyleOptionViewItem opt = option;
    initStyleOption(&opt, index);
    opt.text.clear();
    QStyle* style = opt.widget ? opt.widget->style() : QApplication::style();
    style->drawControl(QStyle::CE_ItemViewItem, &opt, painter, opt.widget);

    painter->save();
    painter->setFont(opt.font);
    const bool selected = (opt.state & QStyle::State_Selected) != 0;
    painter->setPen(selected ? QColor(QStringLiteral("#d9ffff")) : QColor(QStringLiteral("#c5d0d8")));
    const QRect area = opt.rect.adjusted(10, 6, -10, -6);
    const QFontMetrics fm(opt.font);
    const int lineHeight = fm.height();
    const QStringList lines = text.split(QLatin1Char('\n'));
    int y = area.top();
    for (const QString& line : lines)
    {
      const QString shown = fm.elidedText(line, Qt::ElideRight, area.width());
      painter->drawText(QRect(area.left(), y, area.width(), lineHeight),
                        Qt::AlignLeft | Qt::AlignVCenter, shown);
      y += lineHeight;
    }
    painter->restore();
  }
};

int main(int argc, char** argv)
{
  QApplication app(argc, argv);
  QWidget w;
  w.setStyleSheet(QStringLiteral(
    "QListWidget#suiteList { background: #171e26; border: none; outline: 0; }"
    "QListWidget#suiteList::item { color: #c5d0d8; padding: 8px 8px; border-radius: 4px; margin: 1px 0; }"
    "QListWidget#suiteList::item:selected { background: #24424a; color: #d9ffff; }"));
  w.resize(247, 407);
  QListWidget* list = new QListWidget(&w);
  list->setObjectName("suiteList");
  list->setGeometry(0, 0, 247, 407);
  list->setAlternatingRowColors(false);
  list->setSelectionMode(QAbstractItemView::SingleSelection);
  list->setTextElideMode(Qt::ElideNone);
  list->setItemDelegate(new SuiteDelegate(list));
  QStringList names = {"10_point_mid", "10_xingzou", "chajian", "chongdian", "chongdianchu", "default", "diantichu", "diantijin"};
  for (int i = 0; i < names.size(); ++i)
  {
    QString title = names[i];
    if (names[i] == "default") title = QStringLiteral("● ") + title;
    QListWidgetItem* item = new QListWidgetItem(title + QLatin1Char('\n') + QStringLiteral("v1  ·  基础套件"));
    item->setSizeHint(QSize(0, 51));
    list->addItem(item);
  }
  list->setCurrentRow(5);
  w.show();
  app.processEvents();
  w.grab().save("probe_delegate.png");
  return 0;
}
