#include "ant_ui/perception/perception_page.h"

#include "ant_ui/perception/perception_box_editor.h"
#include "ant_ui/perception/perception_config_bundle.h"
#include "ant_ui/perception/perception_profile_store.h"
#include "ant_ui/perception/perception_scene_widget.h"
#include "ant_ui/storage/remote_fs.h"
#include "ant_ui/storage/zip_archive.h"
#include "ant_ui/tool/vehicle_perception_config_io.h"
#include "ant_ui/view/vehicle_model_state.h"
#include "ant_ui/ui/app_theme.h"

#include <QApplication>
#include <QAbstractItemView>
#include <QButtonGroup>
#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QDateTime>
#include <QDoubleSpinBox>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFontMetrics>
#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QInputDialog>
#include <QJsonArray>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QRegularExpression>
#include <QResizeEvent>
#include <QSaveFile>
#include <QScrollArea>
#include <QSettings>
#include <QShowEvent>
#include <QSignalBlocker>
#include <QSplitter>
#include <QStackedWidget>
#include <QStyle>
#include <QStyledItemDelegate>
#include <QStyleOptionViewItem>
#include <QStringList>
#include <QTabBar>
#include <QTabWidget>
#include <QTableWidget>
#include <QTextLayout>
#include <QTextOption>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>

#include <algorithm>

namespace ant_ui
{
namespace perception
{
namespace
{

const QString kBundleSettingsDirectory = QStringLiteral("perception/lastBundleDirectory");
const QString kBundleLocalDirectoryKey = QStringLiteral("perception/lastLocalBundleDirectory");
// 成功导入过的本机 perception 目录；套件库之后读取这个已导入配置包的 profiles/。
const QString kTrainingLocalRootKey = QStringLiteral("perception/lastLocalImportedDirectory");

QString parentDirectoryOf(const QString& path)
{
  QString cleaned = QDir::cleanPath(QDir::fromNativeSeparators(path.trimmed()));
  while (cleaned.endsWith(QLatin1Char('/')))
  {
    cleaned.chop(1);
  }
  const int slash = cleaned.lastIndexOf(QLatin1Char('/'));
  if (slash <= 0)
  {
    return {};
  }
  return cleaned.left(slash);
}

QString normalizeVehicleBundlePath(const QString& path)
{
  const QString trimmed = path.trimmed();
  if (trimmed.isEmpty() || trimmed.contains(QLatin1Char('\\')) ||
      QDir::isAbsolutePath(trimmed) || trimmed.startsWith(QLatin1Char('/')))
  {
    return {};
  }
  QStringList parts = trimmed.split(QLatin1Char('/'), QString::SkipEmptyParts);
  QStringList normalized;
  for (const QString& part : parts)
  {
    if (part == QLatin1String("."))
    {
      continue;
    }
    if (part == QLatin1String(".."))
    {
      return {};
    }
    normalized.append(part);
  }
  return normalized.join(QLatin1Char('/'));
}

enum ItemRole
{
  SuiteIdRole = Qt::UserRole,
  SuiteVersionRole,
  SuiteTemplateRole,
  SuiteKindRole,
  SuiteLocalRole,
  SuiteUnsavedRole,
  SuiteDescriptionRole,
  SuiteFolderRole,
};

QString kindLabel(const QString& kind)
{
  if (kind == QStringLiteral("rotation"))
  {
    return QStringLiteral("自转补充工况");
  }
  if (kind == QStringLiteral("pickup_approach"))
  {
    return QStringLiteral("取货接近工况");
  }
  if (kind == QStringLiteral("unloading"))
  {
    return QStringLiteral("卸货防护工况");
  }
  if (kind == QStringLiteral("rain"))
  {
    return QStringLiteral("雨天过滤工况");
  }
  if (kind == QStringLiteral("snow"))
  {
    return QStringLiteral("雪天过滤工况");
  }
  if (kind.isEmpty() || kind == QStringLiteral("base"))
  {
    return QStringLiteral("基础套件");
  }
  return kind;
}

QIcon configurationIcon(const QColor& color, bool weather)
{
  QPixmap pixmap(32, 32);
  pixmap.setDevicePixelRatio(2);
  pixmap.fill(Qt::transparent);
  QPainter painter(&pixmap);
  painter.setRenderHint(QPainter::Antialiasing);
  painter.setPen(QPen(color, 1.2, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
  if (weather)
  {
    QPainterPath cloud;
    cloud.moveTo(3.5, 10);
    cloud.cubicTo(0, 9.5, 1, 4.5, 4.7, 4.7);
    cloud.cubicTo(5.5, 1, 11, 1, 12, 5.3);
    cloud.cubicTo(15.4, 5.3, 16, 9.3, 12.8, 10);
    painter.drawPath(cloud);
    painter.drawLine(QPointF(6.5, 10.3), QPointF(5.2, 13.5));
    painter.drawLine(QPointF(10.2, 10.5), QPointF(8.9, 14));
  }
  else
  {
    painter.drawLine(QPointF(1.5, 4.5), QPointF(4.5, 4.5));
    painter.drawLine(QPointF(7.5, 4.5), QPointF(14.5, 4.5));
    painter.drawLine(QPointF(1.5, 11.5), QPointF(8.5, 11.5));
    painter.drawLine(QPointF(11.5, 11.5), QPointF(14.5, 11.5));
    painter.drawRoundedRect(QRectF(4.5, 2.8, 3, 3.4), 0.5, 0.5);
    painter.drawRoundedRect(QRectF(8.5, 9.8, 3, 3.4), 0.5, 0.5);
  }
  return QIcon(pixmap);
}

/**
 * @brief 套件库行代理：默认代理会把带换行的「名称 + 详情」整段当成单行，
 * 名称明明已完整却仍被截断并补上省略号，第二行详情也不显示。这里按段落
 * 自绘：名称和详情都完整显示，放不下就换行（不让面板里出现省略号）。
 */
class SuiteListDelegate final : public QStyledItemDelegate
{
public:
  explicit SuiteListDelegate(QObject* parent = nullptr)
    : QStyledItemDelegate(parent)
  {
  }

  static void appendCharacterWrapped(const QString& paragraph, const QFont& font,
                                     int width, QStringList* result)
  {
    const QFontMetrics metrics(font);
    QTextLayout layout(paragraph, font);
    QTextOption textOption;
    textOption.setWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
    layout.setTextOption(textOption);
    layout.beginLayout();
    QVector<int> starts;
    QVector<int> lengths;
    for (;;)
    {
      QTextLine line = layout.createLine();
      if (!line.isValid())
      {
        break;
      }
      line.setLineWidth(width);
      starts.append(line.textStart());
      lengths.append(line.textLength());
    }
    layout.endLayout();
    // 两行且第二行只剩一个字时，把首行最后一个字挪下去，避免出现「本 / 地」。
    if (starts.size() == 2 && lengths.last() == 1 && lengths.first() >= 3)
    {
      const int split = starts.first() + lengths.first() - 1;
      const QString head = paragraph.left(split);
      const QString tail = paragraph.mid(split);
      if (metrics.horizontalAdvance(head) <= width &&
          metrics.horizontalAdvance(tail) <= width)
      {
        *result << head << tail;
        return;
      }
    }
    for (int i = 0; i < starts.size(); ++i)
    {
      *result << paragraph.mid(starts.at(i), lengths.at(i));
    }
  }

  static QStringList wrappedLines(const QString& text, const QFont& font, int width)
  {
    const QFontMetrics metrics(font);
    const int lineWidth = qMax(1, width);
    QStringList result;
    const QString separator = QStringLiteral(" · ");
    const QStringList paragraphs = text.split(QLatin1Char('\n'));
    for (const QString& paragraph : paragraphs)
    {
      // 详情以「 · 」分段：优先在分隔符处换行，避免第二行以「·」开头。
      if (!paragraph.contains(separator))
      {
        appendCharacterWrapped(paragraph, font, lineWidth, &result);
        continue;
      }
      const QStringList parts = paragraph.split(separator);
      QString current;
      for (const QString& part : parts)
      {
        const QString candidate =
            current.isEmpty() ? part : current + separator + part;
        if (metrics.horizontalAdvance(candidate) <= lineWidth)
        {
          current = candidate;
          continue;
        }
        if (!current.isEmpty())
        {
          result << current;
          current.clear();
        }
        if (metrics.horizontalAdvance(part) <= lineWidth)
        {
          current = part;
          continue;
        }
        // 单个字段本身比一行还宽时退回逐字换行；最后一行留给后续字段续接。
        QStringList partLines;
        appendCharacterWrapped(part, font, lineWidth, &partLines);
        for (int i = 0; i + 1 < partLines.size(); ++i)
        {
          result << partLines.at(i);
        }
        current = partLines.isEmpty() ? QString() : partLines.last();
      }
      if (!current.isEmpty())
      {
        result << current;
      }
    }
    return result;
  }

  QSize sizeHint(const QStyleOptionViewItem& option, const QModelIndex& index) const override
  {
    const QString text = index.data(Qt::DisplayRole).toString();
    if (!text.contains(QLatin1Char('\n')))
    {
      return QStyledItemDelegate::sizeHint(option, index);
    }
    int width = 0;
    if (const QAbstractItemView* view = qobject_cast<const QAbstractItemView*>(option.widget))
    {
      // 布局给 sizeHint 的 option.rect 是最宽可用宽度（含滚动条预留），
      // 实际绘制用的是滚动条占位后的视口宽度；两者必须取同一个宽度。
      width = view->viewport()->width();
    }
    if (width <= 0)
    {
      width = option.rect.width();
    }
    if (width <= 0 && option.widget != nullptr)
    {
      width = option.widget->width();
    }
    if (width <= 0)
    {
      return QStyledItemDelegate::sizeHint(option, index);
    }
    const int textWidth = qMax(1, width - 26);
    const int split = text.indexOf(QLatin1Char('\n'));
    const QFont title = titleFont(option.font, true);
    const int height = wrappedLines(text.left(split), title, textWidth).size() *
                           QFontMetrics(title).height() +
                       wrappedLines(text.mid(split + 1), option.font, textWidth).size() *
                           QFontMetrics(option.font).height() + 21;
    return QSize(0, qMax(57, height));
  }

  void paint(QPainter* painter, const QStyleOptionViewItem& option,
             const QModelIndex& index) const override
  {
    if (painter == nullptr)
    {
      return;
    }
    const QString text = index.data(Qt::DisplayRole).toString();
    if (!text.contains(QLatin1Char('\n')))
    {
      // 分组标题等单行条目仍走默认绘制。
      QStyledItemDelegate::paint(painter, option, index);
      return;
    }

    QStyleOptionViewItem opt = option;
    initStyleOption(&opt, index);
    // 先只画选中/悬停底色与圆角，文本由下面按行分别绘制。
    opt.text.clear();
    QStyle* style = opt.widget != nullptr ? opt.widget->style() : QApplication::style();
    if (style != nullptr)
    {
      style->drawControl(QStyle::CE_ItemViewItem, &opt, painter, opt.widget);
    }

    painter->save();
    const bool selected = opt.state.testFlag(QStyle::State_Selected);
    const QRect textRect = opt.rect.adjusted(13, 9, -13, -9);
    int top = textRect.top();
    auto drawLines = [&](const QString& paragraph, const QFont& font, const char* color) {
      painter->setFont(font);
      const QColor themed = opt.widget ? opt.widget->property(color).value<QColor>() : QColor();
      painter->setPen(themed.isValid() ? themed : opt.palette.color(QPalette::Text));
      const int lineHeight = QFontMetrics(font).height();
      for (const QString& line : wrappedLines(paragraph, font, textRect.width()))
      {
        painter->drawText(QRect(textRect.left(), top, textRect.width(), lineHeight),
                          Qt::AlignLeft | Qt::AlignVCenter, line);
        top += lineHeight;
      }
    };
    const int split = text.indexOf(QLatin1Char('\n'));
    drawLines(text.left(split), titleFont(opt.font, selected),
              selected ? "suiteAccent" : "suiteText");
    top += 3;
    drawLines(text.mid(split + 1), opt.font, "suiteDetail");
    painter->restore();
  }

private:
  static QFont titleFont(QFont font, bool selected)
  {
    font.setFamily(QStringLiteral("Consolas"));
    font.setBold(selected);
    return font;
  }
};

/**
 * @brief 套件库列表：行高随文字换行变化，左右拖动分栏或窗口变窄后要立即重排，
 * 否则旧行高会把换行后的详情压到下一项上。
 */
class SuiteListWidget final : public QListWidget
{
public:
  explicit SuiteListWidget(QWidget* parent = nullptr)
    : QListWidget(parent)
  {
  }

protected:
  void resizeEvent(QResizeEvent* event) override
  {
    QListWidget::resizeEvent(event);
    const int width = viewport()->width();
    if (width != lastLayoutWidth_)
    {
      lastLayoutWidth_ = width;
      // 基类先更新视口与滚动条，再在下一轮事件循环按新宽度重算行高。
      QTimer::singleShot(0, this, [this]() { doItemsLayout(); });
    }
  }

private:
  int lastLayoutWidth_{0};
};

void refreshStyle(QWidget* widget)
{
  if (widget != nullptr && widget->style() != nullptr)
  {
    widget->style()->unpolish(widget);
    widget->style()->polish(widget);
  }
}

void setPillState(QLabel* pill, const QString& state, const QString& text)
{
  pill->setText(text);
  pill->setProperty("state", state);
  refreshStyle(pill);
}

QString sectionStyle()
{
  return QStringLiteral("font-weight: 600; color: #eef4f7;");
}

QWidget* propertySection(QVBoxLayout* parent, const QString& title)
{
  auto* section = new QWidget;
  auto* layout = new QVBoxLayout(section);
  layout->setContentsMargins(0, 0, 0, 0);
  layout->setSpacing(5);
  auto* toggle = new QToolButton(section);
  toggle->setObjectName(QStringLiteral("percPropertySection"));
  toggle->setText(title);
  toggle->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
  toggle->setArrowType(Qt::DownArrow);
  toggle->setCheckable(true);
  toggle->setChecked(true);
  toggle->setCursor(Qt::PointingHandCursor);
  toggle->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
  auto* content = new QWidget(section);
  layout->addWidget(toggle);
  layout->addWidget(content);
  QObject::connect(toggle, &QToolButton::toggled, content, [toggle, content](bool open) {
    content->setVisible(open);
    toggle->setArrowType(open ? Qt::DownArrow : Qt::RightArrow);
  });
  parent->addWidget(section);
  return content;
}

QWidget* segmentBar(QComboBox* selection, const QStringList& captions,
                    const QStringList& keys = {})
{
  auto* bar = new QWidget;
  auto* layout = new QHBoxLayout(bar);
  layout->setContentsMargins(0, 0, 0, 0);
  layout->setSpacing(4);
  for (int i = 0; i < captions.size(); ++i)
  {
    auto* button = new QPushButton(captions.at(i), bar);
    button->setObjectName(QStringLiteral("percSegment"));
    button->setCheckable(true);
    button->setAutoExclusive(true);
    button->setProperty("comboIndex", i);
    if (i < keys.size()) button->setProperty("comboKey", keys.at(i));
    layout->addWidget(button, 1);
    QObject::connect(button, &QPushButton::clicked, selection, [selection, button] {
      const QVariant key = button->property("comboKey");
      selection->setCurrentIndex(key.isValid() ? selection->findData(key)
                                               : button->property("comboIndex").toInt());
    });
  }
  return bar;
}

void syncSegments(QWidget* bar, const QComboBox* selection)
{
  for (auto* button : bar->findChildren<QPushButton*>(QString(), Qt::FindDirectChildrenOnly))
  {
    const QVariant key = button->property("comboKey");
    const int index = key.isValid() ? selection->findData(key) : button->property("comboIndex").toInt();
    button->setEnabled(selection->isEnabled() && index >= 0);
    button->setAutoExclusive(false);
    button->setChecked(index >= 0 && selection->currentIndex() == index);
    button->setAutoExclusive(true);
  }
}

QLabel* makeHint(const QString& text)
{
  QLabel* label = new QLabel(text);
  label->setObjectName(QStringLiteral("percHint"));
  label->setWordWrap(true);
  return label;
}

QString pageStyleSheet()
{
  return QStringLiteral(R"QSS(
QWidget#perceptionPage { background: #10151b; color: #c5d0d8;
    font-family: 'Microsoft YaHei','Noto Sans CJK SC',sans-serif; font-size: 13px; }
QFrame#percHeader, QFrame#percScenePanel {
    background: #171e26; border: 1px solid #303b48; border-radius: 5px; }
QLabel#percTitle { color: #eef4f7; font-size: 18px; font-weight: 600; }
QLabel#percHeaderCaption { color: #91a1ae; font-size: 12px; }
QLabel#percPill { background: #1d2630; color: #9ae6ba; border: 1px solid #303b48;
                  border-radius: 13px; padding: 5px 11px; font-size: 12px; }
QLabel#percPill[state="ok"] { background: #15372e; color: #9ae6ba; border-color: #286350; }
QLabel#percPill[state="busy"] { background: #3a3014; color: #ffd478; border-color: #756023; }
QLabel#percPill[state="warn"] { background: #402516; color: #ffb97e; border-color: #7b4930; }
QLabel#percPill[state="off"] { background: #1d2630; color: #91a1ae; border-color: #303b48; }
QPushButton#perceptionModeButton, QPushButton#percButton, QPushButton#percSmallButton {
    background: #1d2630; border: 1px solid #3a4654; border-radius: 4px; padding: 8px;
    color: #c5d0d8; min-height: 18px; }
QPushButton#perceptionModeButton:hover, QPushButton#percButton:hover,
QPushButton#percSmallButton:hover { border-color: #49d8d4; background: #243440; }
QPushButton#perceptionModeButton:checked { background: #1e4c4c; border-color: #49d8d4; color: #d9ffff; }
QPushButton#perceptionPaneToggle { background: #1d2630; color: #91a1ae; border: 1px solid #3a4654;
    border-radius: 4px; padding: 4px 9px; font-size: 11px; }
QPushButton#perceptionPaneToggle:hover { border-color: #49d8d4; background: #243440; }
QPushButton#perceptionPaneToggle:checked { background: #24424a; color: #d9ffff; border-color: #49d8d4; }
QPushButton#perceptionModeButton:disabled, QPushButton#perceptionPaneToggle:disabled,
QPushButton#percButton:disabled, QPushButton#percSmallButton:disabled {
    color: #657887; background: #171e26; border-color: #303b48; }
QPushButton#percPrimaryButton { background: #1e4c4c; color: #d9ffff; border: 1px solid #49d8d4;
    border-radius: 4px; padding: 8px; font-weight: 600; min-height: 18px; }
QPushButton#percPrimaryButton:hover { background: #255c5c; border-color: #8cffff; }
QPushButton#percPrimaryButton:disabled { color: #657887; background: #171e26; border-color: #303b48; }
QPushButton#percDangerButton, QPushButton#percSmallDangerButton {
    background: #302224; color: #ffb4ad; border: 1px solid #70453f; border-radius: 4px; padding: 6px 10px; }
QPushButton#percDangerButton:hover, QPushButton#percSmallDangerButton:hover { border-color: #f25f5c; }
QPushButton#percDangerButton:disabled, QPushButton#percSmallDangerButton:disabled {
    color: #657887; background: #171e26; border-color: #303b48; }
QLabel#percSection { font-weight: 600; color: #eef4f7; font-size: 17px; }
QLabel#percFieldLabel { color: #91a1ae; font-size: 12px; }
QLabel#percHint { color: #91a1ae; font-size: 12px; }
QLabel#percValue { color: #dce8ed; font-size: 13px; }
QLabel#percModeText { color: #c5d0d8; background: #1d2630; border: 1px solid #3a4654;
    border-radius: 4px; padding: 7px 9px; }
QLabel#percWarnings { color: #f2b35f; background: #2b2618; border: 1px solid #5f4d28;
    border-radius: 4px; padding: 7px 9px; font-size: 12px; }
QLabel#percWarnings[alert="true"] { color: #ff8a84; background: #311f20; border-color: #7a403c; }
QLabel#percSummary { color: #91a1ae; font-size: 12px; }
QLabel#percMessage { background: #101820; color: #c5d0d8; border: 1px solid #303b48;
    border-radius: 4px; padding: 7px 11px; font-size: 12px; }
QLabel#percLight { color: #91a1ae; font-size: 12px; padding-right: 4px; }
QListWidget#suiteList { background: transparent; border: none; outline: 0; }
QListWidget#suiteList::item { color: #c5d0d8; padding: 8px 8px; border-radius: 4px; margin: 1px 0; }
QListWidget#suiteList::item:selected { background: #24424a; color: #d9ffff; }
QListWidget#suiteList::item:hover:!selected { background: #21343b; color: #dce8ed; }
QListWidget#suiteList::item:disabled { color: #657887; background: transparent; }
QLineEdit, QPlainTextEdit, QComboBox, QDoubleSpinBox, QSpinBox {
    background: #101820; color: #dce8ed; border: 1px solid #303b48; border-radius: 3px;
    padding: 5px; selection-background-color: #286a78; selection-color: #ffffff; }
QLineEdit:hover, QPlainTextEdit:hover, QComboBox:hover, QDoubleSpinBox:hover { border-color: #49d8d4; }
QLineEdit:focus, QPlainTextEdit:focus, QComboBox:focus, QDoubleSpinBox:focus { border-color: #49d8d4; }
QLineEdit:disabled, QPlainTextEdit:disabled, QComboBox:disabled, QDoubleSpinBox:disabled {
    color: #657887; background: #171e26; border-color: #303b48; }
QComboBox::drop-down { background: #101820; border: 0; border-left: 1px solid #303b48; width: 22px; }
QComboBox QAbstractItemView { background: #1d2630; color: #c5d0d8; border: 1px solid #303b48;
    selection-background-color: #24424a; selection-color: #d9ffff; outline: 0; }
QTabWidget { background: #171e26; }
QTabWidget::pane { border: 1px solid #303b48; border-radius: 4px; top: -1px; background: #171e26; }
QTabBar { background: #171e26; }
QTabBar::tab { background: #252f39; color: #91a1ae; padding: 8px 15px; border: 1px solid transparent;
    border-radius: 4px; margin-right: 4px; }
QTabBar::tab:hover { background: #21343b; color: #dce8ed; border-color: #303b48; }
QTabBar::tab:selected { background: #24424a; color: #d9ffff; border: 1px solid #49d8d4; font-weight: 600; }
QTabBar::tab:disabled { background: #171e26; color: #657887; border-color: transparent; }
QTableWidget { background: #101820; color: #dce8ed; border: 1px solid #303b48;
    border-radius: 4px; gridline-color: #2a3542; alternate-background-color: #1d2630; }
QTableWidget::item { padding: 4px 6px; }
QTableWidget::item:hover { background: #21343b; color: #dce8ed; }
QTableWidget::item:selected { background: #24424a; color: #d9ffff; }
QHeaderView::section { background: #1d2630; color: #91a1ae; border: none; padding: 5px 6px; font-weight: 600; }
QTreeWidget { background: #101820; color: #dce8ed; border: 1px solid #303b48; border-radius: 4px;
    alternate-background-color: #1d2630; }
QTreeWidget::item { padding: 3px 2px; }
QTreeWidget::item:hover { background: #21343b; color: #dce8ed; }
QTreeWidget::item:selected { background: #24424a; color: #d9ffff; }
QCheckBox { color: #c5d0d8; spacing: 6px; background: transparent; font-size: 12px; }
QCheckBox:hover { color: #dce8ed; }
QCheckBox:disabled { color: #657887; }
QCheckBox::indicator { width: 15px; height: 15px; border: 1px solid #303b48;
    border-radius: 2px; background: #101820; }
QCheckBox::indicator:hover { border-color: #49d8d4; }
QCheckBox::indicator:checked { background: #49d8d4; border-color: #49d8d4; }
QCheckBox::indicator:disabled { background: #171e26; border-color: #303b48; }
QScrollBar:vertical { width: 9px; background: #171e26; margin: 0; }
QScrollBar::handle:vertical { background: #3a4b5c; border-radius: 4px; min-height: 22px; }
QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical { height: 0; }
QScrollBar::add-page:vertical, QScrollBar::sub-page:vertical { background: #171e26; }
QScrollBar:horizontal { height: 9px; background: #171e26; margin: 0; }
QScrollBar::handle:horizontal { background: #3a4b5c; border-radius: 4px; min-width: 22px; }
QScrollBar::add-line:horizontal, QScrollBar::sub-line:horizontal { width: 0; }
QScrollBar::add-page:horizontal, QScrollBar::sub-page:horizontal { background: #171e26; }
QScrollArea { background: #171e26; border: none; }
QScrollArea::viewport { background: #171e26; }
QScrollArea#percTabScroll { background: transparent; border: none; }
QScrollArea#percTabScroll > QWidget > QWidget { background: transparent; }
QDialog, QMessageBox, QInputDialog { background-color: #171e26; color: #eef4f7; }
QMessageBox QLabel, QInputDialog QLabel { background: transparent; color: #eef4f7; }
QMessageBox QPushButton, QInputDialog QPushButton { background: #304452; color: #ffffff;
    border: 1px solid #8295a5; border-radius: 4px; padding: 8px 16px; min-height: 22px; }
QMessageBox QPushButton:hover, QInputDialog QPushButton:hover { background: #3c596a; border-color: #8cffff; }
)QSS");
}
class SuiteSaveDialog final : public QDialog
{
public:
  SuiteSaveDialog(const QString& suggestedId, const QString& suggestedName,
                  const QString& suggestedDescription, bool allowTemplate, QWidget* parent)
    : QDialog(parent)
  {
    setWindowTitle(QStringLiteral("另存为新套件"));
    setMinimumWidth(430);
    QVBoxLayout* layout = new QVBoxLayout(this);
    QLabel* title = new QLabel(QStringLiteral("保存套件副本"));
    title->setStyleSheet(sectionStyle() + QStringLiteral("font-size: 15px;"));
    layout->addWidget(title);
    QLabel* hint = makeHint(QStringLiteral("另存不会改变正在跟随的运行配置，也不会自动应用。套件 id 保存后不能再改。"));
    layout->addWidget(hint);

    QGridLayout* form = new QGridLayout();
    form->setHorizontalSpacing(10);
    form->setVerticalSpacing(8);
    QLabel* idLabel = new QLabel(QStringLiteral("套件 ID"));
    QLabel* nameLabel = new QLabel(QStringLiteral("显示名称"));
    QLabel* descLabel = new QLabel(QStringLiteral("说明"));
    idLabel->setObjectName(QStringLiteral("percFieldLabel"));
    nameLabel->setObjectName(QStringLiteral("percFieldLabel"));
    descLabel->setObjectName(QStringLiteral("percFieldLabel"));
    idEdit_ = new QLineEdit(suggestedId);
    nameEdit_ = new QLineEdit(suggestedName);
    descEdit_ = new QPlainTextEdit(suggestedDescription);
    descEdit_->setMaximumHeight(72);
    templateCheck_ = new QCheckBox(QStringLiteral("保存为模板"));
    templateCheck_->setVisible(allowTemplate);
    form->addWidget(idLabel, 0, 0);
    form->addWidget(idEdit_, 0, 1);
    form->addWidget(nameLabel, 1, 0);
    form->addWidget(nameEdit_, 1, 1);
    form->addWidget(descLabel, 2, 0, Qt::AlignTop);
    form->addWidget(descEdit_, 2, 1);
    form->addWidget(templateCheck_, 3, 0, 1, 2);
    form->setColumnStretch(1, 1);
    layout->addLayout(form);
    errorLabel_ = new QLabel();
    errorLabel_->setStyleSheet(QStringLiteral("color: #f25f5c;"));
    errorLabel_->setWordWrap(true);
    layout->addWidget(errorLabel_);

    QDialogButtonBox* buttons =
        new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    buttons->button(QDialogButtonBox::Ok)->setText(QStringLiteral("保存副本"));
    buttons->button(QDialogButtonBox::Cancel)->setText(QStringLiteral("取消"));
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(buttons, &QDialogButtonBox::accepted, this, [this]() {
      static const QRegularExpression pattern(
          QStringLiteral("^[A-Za-z][A-Za-z0-9_-]{0,63}$"));
      const QString id = idEdit_->text().trimmed();
      if (!pattern.match(id).hasMatch())
      {
        errorLabel_->setText(QStringLiteral("套件 ID 必须以字母开头，只含字母、数字、下划线和连字符，最长 64 字符。"));
        return;
      }
      if (nameEdit_->text().trimmed().isEmpty())
      {
        errorLabel_->setText(QStringLiteral("显示名称不能为空。"));
        return;
      }
      accept();
    });
    layout->addWidget(buttons);
  }

  QString suiteId() const { return idEdit_->text().trimmed(); }
  QString suiteName() const { return nameEdit_->text().trimmed(); }
  QString description() const { return descEdit_->toPlainText().trimmed(); }
  bool asTemplate() const { return templateCheck_->isChecked(); }

private:
  QLineEdit* idEdit_{nullptr};
  QLineEdit* nameEdit_{nullptr};
  QPlainTextEdit* descEdit_{nullptr};
  QCheckBox* templateCheck_{nullptr};
  QLabel* errorLabel_{nullptr};
};

}  // namespace

PerceptionPage::PerceptionPage(QWidget* parent)
  : QWidget(parent), controller_(new PerceptionController(this))
{
  setObjectName(QStringLiteral("perceptionPage"));
  buildUi();
  const QColor accent(QStringLiteral("#4a90d9"));
  // Standalone pages use the deployment tool defaults until their host supplies the active theme.
  applyUiTheme(ui::makeRegionPalette(QColor("#2b2f33"), QColor("#ffffff"), accent),
               ui::makeRegionPalette(QColor("#262a2d"), QColor("#d6dde4"), accent),
               ui::makeRegionPalette(QColor("#2e3235"), QColor("#cfd7df"), accent));
  connectSignals();
  updateTrainingLocationLabel();
  syncAll();
  cloudWatchdog_->start();
}

void PerceptionPage::applyUiTheme(const ui::RegionPalette& properties,
                                  const ui::RegionPalette& sidebar,
                                  const ui::RegionPalette& toolbar)
{
  const QColor accentText = ui::contrastRatio(properties.background, properties.accent) >= 3.8
      ? properties.accent : ui::mixColor(properties.accent, properties.foreground, 0.58);
  setStyleSheet(pageStyleSheet() + ui::formatThemeCss(QStringLiteral(R"QSS(
QWidget#perceptionPage { background: %1; color: %5; }
QFrame#percHeader { background: %15; border-color: %2; }
QFrame#percScenePanel { background: %3; border-color: %2; }
QMessageBox#percBundleResult { background: %3; color: %5; }
QMessageBox#percBundleResult QLabel { color: %5; }
QMessageBox#percBundleResult QPushButton {
    background: %4; color: %5; border-color: %2; }
QMessageBox#percBundleResult QPushButton:hover,
QMessageBox#percBundleResult QPushButton:focus {
    background: %11; border-color: %8; }
QSplitter#percSplitter::handle { background: %2; }
QSplitter#percSplitter::handle:hover { background: %8; }
QLabel#percTitle, QLabel#percSection { color: %5; }
QLabel#percHeaderCaption, QLabel#percHint, QLabel#percFieldLabel,
QLabel#percSummary, QLabel#percLight { color: %6; }
QLabel#percValue { color: %5; }
QLabel#percMessage { color: %5; background: %7; border-color: %2; }
QLabel#percPreviewBanner { color: %5; background: %10; padding: 5px 9px; border-radius: 4px; }
QLabel#percPill[state="off"] { background: %4; color: %6; border-color: %2; }
QPushButton#perceptionModeButton, QPushButton#perceptionPaneToggle, QPushButton#percButton,
QPushButton#percSmallButton { color: %5; background: %4; border-color: %2; }
QPushButton#perceptionModeButton:checked, QPushButton#perceptionPaneToggle:checked {
    color: %5; background: %10; border-color: %8; }
QPushButton#perceptionModeButton:hover, QPushButton#perceptionPaneToggle:hover, QPushButton#percButton:hover,
QPushButton#percSmallButton:hover { background: %11; border-color: %8; }
QPushButton#percPrimaryButton, #percProperties QPushButton#percPrimaryButton {
    color: %13; background: %8; border-color: %8; }
QPushButton#percPrimaryButton:hover, #percProperties QPushButton#percPrimaryButton:hover { background: %14; }
QPushButton#perceptionModeButton:disabled, QPushButton#perceptionPaneToggle:disabled,
QPushButton#percPrimaryButton:disabled, QPushButton#percButton:disabled, QPushButton#percSmallButton:disabled {
    color: %9; background: %3; border-color: %2; }
QListWidget#suiteList::item { color: %5; }
QListWidget#suiteList::item:selected { background: %10; color: %5; }
QListWidget#suiteList::item:hover:!selected { background: %11; color: %5; }
QListWidget#suiteList::item:disabled { color: %9; }
QLineEdit, QPlainTextEdit, QComboBox, QDoubleSpinBox, QSpinBox {
    background: %7; color: %5; border-color: %2; selection-background-color: %8; selection-color: %13; }
QLineEdit:hover, QPlainTextEdit:hover, QComboBox:hover, QDoubleSpinBox:hover,
QLineEdit:focus, QPlainTextEdit:focus, QComboBox:focus, QDoubleSpinBox:focus { border-color: %8; }
QLineEdit:disabled, QPlainTextEdit:disabled, QComboBox:disabled, QDoubleSpinBox:disabled {
    color: %9; background: %3; border-color: %2; }
QComboBox::drop-down { background: %4; border-left-color: %2; }
QComboBox QAbstractItemView { background: %4; color: %5; border-color: %2;
    selection-background-color: %10; selection-color: %5; }
QCheckBox { color: %5; }
QCheckBox:hover { color: %5; }
QCheckBox:disabled { color: %9; }
QCheckBox::indicator { background: %7; border-color: %2; }
QCheckBox::indicator:hover { border-color: %8; }
QCheckBox::indicator:checked { background: %8; border-color: %8; }
QCheckBox::indicator:disabled { background: %3; }
QCheckBox::indicator:checked:disabled { background: %10; border-color: %9; }
QScrollBar:vertical, QScrollBar:horizontal, QScrollArea, QScrollArea::viewport { background: %1; }
QScrollBar::handle:vertical, QScrollBar::handle:horizontal { background: %2; }
QFrame#percProperties { background: %1; border: 1px solid %2; border-radius: 8px; }
QScrollArea#percWeatherPage, QWidget#percWeatherViewport, QWidget#percWeatherContent { background: %1; }
QLabel#percPropertyTitle { color: %5; font-size: 17px; font-weight: 600; }
QLabel#percPropertyMode { color: %12; background: %10; font-size: 11px;
    padding: 3px 7px; border-radius: 4px; }
#percProperties QTabWidget, #percProperties QTabBar { background: transparent; }
#percProperties QTabWidget::pane { border: none; background: transparent; }
#percProperties QTabBar::tab { background: transparent; color: %6; min-height: 21px;
    padding: 7px 0; border: none; border-bottom: 1px solid %2; border-radius: 0; margin-right: 0; }
#percProperties QTabBar::tab:selected { color: %12; border-bottom: 2px solid %8; }
#percProperties QTabBar::tab:hover { background: %11; }
#percProperties QLabel#percSection { color: %5; font-size: 14px; }
#percProperties QLabel#percModeText { background: %4; color: %5; border-color: %2; }
#percProperties QFrame#percPropertyRow { border: none; border-bottom: 1px solid %2; }
#percProperties QLabel#percPropertyValueDot { color: %6; font-size: 12px; }
#percProperties QLabel#percPropertyValueDot[writable="true"] { color: %12; }
#percProperties QToolButton#percPropertySection { background: %4; color: %5;
    padding: 7px; border: 0; border-radius: 5px; font-weight: 600; }
#percProperties QToolButton#percPropertySection:hover { background: %11; color: %12; }
#percProperties QLabel#percPropertyGroup { color: %12; font-weight: 600; padding-top: 7px; }
#percProperties QLabel#percValue[switchState="on"] { color: %12; }
#percProperties QLabel#percSwitch[switchState="on"] { color: %13; background: %8; }
#percProperties QLabel#percSwitch[switchState="off"] { color: %5; background: %2; }
#percProperties QLabel#percSwitch { border-radius: 8px; font-size: 10px; padding: 0 2px; }
#percProperties QLabel#percValue[switchState="off"] { color: %6; }
#percProperties QPushButton#percSegment { background: %4; color: %5; border: 1px solid %2;
    border-radius: 5px; min-height: 29px; padding: 0 4px; }
#percProperties QPushButton#percSegment:hover { background: %11; }
#percProperties QPushButton#percSegment:checked { background: %10; color: %12; border-color: %8; }
#percProperties QPushButton#percSegment:disabled { color: %9; background: %3; }
#percProperties QTreeWidget, #percProperties QTableWidget {
    color: %5; background: %7; border-color: %2; gridline-color: %2; alternate-background-color: %3; }
#percProperties QHeaderView::section { background: %4; color: %6; }
#percProperties QTreeWidget::item:hover, #percProperties QTableWidget::item:hover,
#percProperties QTreeWidget::item:selected { background: %10; color: %5; }
#percProperties QPushButton:disabled { background: %3; color: %9; border-color: %2; }
#percProperties QPushButton#percCollapse { color: %12; padding: 3px 0; border: none; font-size: 11px; }
)QSS"), {
      ui::cssColor(properties.background), ui::cssColor(properties.border),
      ui::cssColor(properties.surface), ui::cssColor(properties.raised),
      ui::cssColor(properties.foreground), ui::cssColor(properties.muted),
      ui::cssColor(properties.inputBackground), ui::cssColor(properties.accent),
      ui::cssColor(properties.disabled), ui::cssColor(properties.selected),
      ui::cssColor(properties.hover), ui::cssColor(accentText), ui::cssColor(properties.onAccent),
      ui::cssColor(properties.accentHover), ui::cssColor(toolbar.background)}) + ui::formatThemeCss(QStringLiteral(R"QSS(
QFrame#percSuitePanel { background: %1; border: 1px solid %2; border-radius: 14px; }
QLabel#percSuiteHeading { color: %3; font-size: 15px; font-weight: 600; padding-left: 3px; }
QFrame#percSuiteDivider { background: %2; border: none; }
QPushButton#percConfigNav { background: transparent; border: none; border-radius: 9px;
    color: %3; text-align: left; padding: 0 13px; font-size: 15px; }
QPushButton#percConfigNav:hover, QPushButton#percConfigNav:focus { background: %4; }
QPushButton#percConfigNav:checked { background: %5; color: %6; font-weight: 600; }
QLineEdit#suiteFilter { background: %7; border: 1px solid %2; border-radius: 9px;
    color: %3; padding: 0 10px; font-size: 15px; }
QLineEdit#suiteFilter:focus { border-color: %6; }
QListWidget#suiteList { font-size: 13px; }
QListWidget#suiteList::item { color: %3; border-radius: 9px; margin: 0; }
QListWidget#suiteList::item:selected { background: %5; color: %6; }
QListWidget#suiteList::item:hover:!selected { background: %4; }
QListWidget#suiteList::item:disabled { color: %8; }
QListWidget#suiteList QScrollBar:vertical { width: 12px; background: %4; }
QListWidget#suiteList QScrollBar::handle:vertical { background: %8; border-radius: 4px; }
)QSS"), {
      ui::cssColor(sidebar.background), ui::cssColor(sidebar.border), ui::cssColor(sidebar.foreground),
      ui::cssColor(sidebar.hover), ui::cssColor(ui::mixColor(sidebar.background, sidebar.accent, 0.28)),
      ui::cssColor(accentText), ui::cssColor(sidebar.raised), ui::cssColor(sidebar.muted)}));
  suiteList_->setProperty("suiteText", sidebar.foreground);
  suiteList_->setProperty("suiteAccent", accentText);
  suiteList_->setProperty("suiteDetail", ui::mixColor(sidebar.foreground, sidebar.background, 0.22));
  suiteParametersButton_->setIcon(configurationIcon(accentText, false));
  weatherRulesButton_->setIcon(configurationIcon(sidebar.muted, true));
}

PerceptionPage::~PerceptionPage() = default;

void PerceptionPage::showEvent(QShowEvent* event)
{
  QWidget::showEvent(event);
  reloadVehicleModelFromSettings();
}

void PerceptionPage::reloadVehicleModelFromSettings()
{
  QSettings settings;
  const view::VehicleModelRecord record = view::loadVehicleModelRecord(settings);
  const QString nextPath = view::isUsableVehicleModelCache(record.localPath)
                               ? record.localPath
                               : QString();
  if (nextPath == vehicleModelLoadedPath_)
  {
    return;
  }
  if (nextPath.isEmpty())
  {
    scene_->clearVehicleModel();
    vehicleModelLoadedPath_.clear();
    return;
  }
  QString error;
  if (scene_->loadVehicleModelFile(nextPath, &error, record.displayName))
  {
    vehicleModelLoadedPath_ = nextPath;
    return;
  }
  scene_->clearVehicleModel();
  vehicleModelLoadedPath_.clear();
  showNoticeMessage(QStringLiteral("warn"),
                    QStringLiteral("车体模型加载失败：%1").arg(error));
}

void PerceptionPage::buildUi()
{
  QVBoxLayout* root = new QVBoxLayout(this);
  root->setContentsMargins(18, 16, 18, 18);
  root->setSpacing(12);

  QFrame* header = new QFrame();
  header->setObjectName(QStringLiteral("percHeader"));
  QVBoxLayout* headerLayout = new QVBoxLayout(header);
  headerLayout->setContentsMargins(16, 11, 14, 9);
  headerLayout->setSpacing(7);
  QHBoxLayout* headerTop = new QHBoxLayout();
  headerTop->setSpacing(8);
  QLabel* title = new QLabel(QStringLiteral("叉车感知控制台"));
  title->setObjectName(QStringLiteral("percTitle"));
  headerTop->addWidget(title);
  headerTop->addSpacing(10);
  linkPill_ = new QLabel(QStringLiteral("未连接车体"));
  linkPill_->setObjectName(QStringLiteral("percPill"));
  linkPill_->setProperty("state", QStringLiteral("off"));
  gatePill_ = new QLabel(QStringLiteral("门控未就绪"));
  gatePill_->setObjectName(QStringLiteral("percPill"));
  gatePill_->setProperty("state", QStringLiteral("off"));
  headerTop->addWidget(linkPill_);
  headerTop->addWidget(gatePill_);
  headerTop->addStretch(1);

  previewButton_ = new QPushButton(QStringLiteral("套件预览"));
  followButton_ = new QPushButton(QStringLiteral("跟随运行"));
  editButton_ = new QPushButton(QStringLiteral("编辑套件"));
  trainingButton_ = new QPushButton(QStringLiteral("离线训练"));
  for (QPushButton* button : {previewButton_, followButton_, editButton_, trainingButton_})
  {
    button->setObjectName(QStringLiteral("perceptionModeButton"));
    button->setCheckable(true);
    button->setCursor(Qt::PointingHandCursor);
    headerTop->addWidget(button);
  }
  importConfigBundleButton_ = new QPushButton(QStringLiteral("导入配置包"));
  exportConfigBundleButton_ = new QPushButton(QStringLiteral("导出配置包"));
  for (QPushButton* button : {importConfigBundleButton_, exportConfigBundleButton_})
  {
    button->setObjectName(QStringLiteral("percButton"));
    button->setToolTip(QStringLiteral("以 zip 管理整个 %1 目录（车体文件或本机文件）")
                           .arg(tool::defaultVehiclePerceptionConfigDirectory()));
    headerTop->addWidget(button);
  }
  headerLayout->addLayout(headerTop);

  QHBoxLayout* headerBottom = new QHBoxLayout();
  headerBottom->setSpacing(6);
  QLabel* lightCaption = new QLabel(QStringLiteral("状态灯"));
  lightCaption->setObjectName(QStringLiteral("percHeaderCaption"));
  headerBottom->addWidget(lightCaption);
  indicatorsHost_ = new QWidget();
  indicatorsLayout_ = new QHBoxLayout(indicatorsHost_);
  indicatorsLayout_->setContentsMargins(0, 0, 0, 0);
  indicatorsLayout_->setSpacing(9);
  headerBottom->addWidget(indicatorsHost_);
  headerBottom->addStretch(1);
  adminButton_ = new QPushButton(QStringLiteral("解锁编辑"));
  adminButton_->setObjectName(QStringLiteral("perceptionPaneToggle"));
  adminButton_->setToolTip(QStringLiteral("输入管理员密码后，本会话才允许应用/保存/删除"));
  headerBottom->addWidget(adminButton_);
  paneSuitesButton_ = new QPushButton(QStringLiteral("套件栏"));
  paneInspectorButton_ = new QPushButton(QStringLiteral("属性栏"));
  for (QPushButton* button : {paneSuitesButton_, paneInspectorButton_})
  {
    button->setObjectName(QStringLiteral("perceptionPaneToggle"));
    button->setCheckable(true);
    button->setChecked(true);
    headerBottom->addWidget(button);
  }
  headerLayout->addLayout(headerBottom);
  root->addWidget(header);

  QSplitter* splitter = new QSplitter(Qt::Horizontal);
  splitter->setObjectName(QStringLiteral("percSplitter"));
  splitter->setHandleWidth(7);
  splitter->setChildrenCollapsible(false);
  root->addWidget(splitter, 1);

  QFrame* left = new QFrame();
  left->setObjectName(QStringLiteral("percSuitePanel"));
  left->setMinimumWidth(224);
  left->setMaximumWidth(310);
  leftPanel_ = left;
  QVBoxLayout* leftLayout = new QVBoxLayout(left);
  leftLayout->setContentsMargins(13, 15, 13, 12);
  leftLayout->setSpacing(8);
  auto* configurationTitle = new QLabel(QStringLiteral("配置中心"));
  configurationTitle->setObjectName(QStringLiteral("percSuiteHeading"));
  leftLayout->addWidget(configurationTitle);

  suiteParametersButton_ = new QPushButton(QStringLiteral("套件参数"));
  weatherRulesButton_ = new QPushButton(QStringLiteral("天气规则"));
  auto* configurationGroup = new QButtonGroup(left);
  for (auto* button : {suiteParametersButton_, weatherRulesButton_})
  {
    button->setCheckable(true);
    configurationGroup->addButton(button);
    button->setObjectName(QStringLiteral("percConfigNav"));
    button->setMinimumHeight(37);
    button->setIconSize(QSize(16, 16));
    button->setCursor(Qt::PointingHandCursor);
    leftLayout->addWidget(button);
  }
  suiteParametersButton_->setChecked(true);
  auto* configurationDivider = new QFrame();
  configurationDivider->setObjectName(QStringLiteral("percSuiteDivider"));
  configurationDivider->setFixedHeight(1);
  leftLayout->addSpacing(3);
  leftLayout->addWidget(configurationDivider);
  leftLayout->addSpacing(2);

  auto* suiteTitle = new QLabel(QStringLiteral("套件库"));
  suiteTitle->setObjectName(QStringLiteral("percSuiteHeading"));
  leftLayout->addWidget(suiteTitle);
  suiteFilter_ = new QLineEdit();
  suiteFilter_->setObjectName(QStringLiteral("suiteFilter"));
  suiteFilter_->setAccessibleName(QStringLiteral("筛选套件"));
  suiteFilter_->setPlaceholderText(QStringLiteral("筛选套件"));
  suiteFilter_->setClearButtonEnabled(true);
  suiteFilter_->setMinimumHeight(42);
  leftLayout->addWidget(suiteFilter_);
  suiteFilterEmpty_ = makeHint(QStringLiteral("没有匹配的套件"));
  suiteFilterEmpty_->hide();
  leftLayout->addWidget(suiteFilterEmpty_);
  suiteStatus_ = makeHint(QString());
  suiteStatus_->setTextFormat(Qt::PlainText);
  suiteStatus_->hide();
  suiteList_ = new SuiteListWidget();
  suiteList_->setObjectName(QStringLiteral("suiteList"));
  suiteList_->setAlternatingRowColors(false);
  suiteList_->setMouseTracking(true);
  suiteList_->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
  suiteList_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
  suiteList_->setSelectionMode(QAbstractItemView::SingleSelection);
  suiteList_->setResizeMode(QListView::Adjust);
  suiteList_->setTextElideMode(Qt::ElideNone);
  suiteList_->setItemDelegate(new SuiteListDelegate(suiteList_));
  leftLayout->addWidget(suiteList_, 1);
  leftLayout->addWidget(suiteStatus_);
  QHBoxLayout* listButtons = new QHBoxLayout();
  refreshButton_ = new QPushButton(QStringLiteral("刷新"));
  refreshButton_->setObjectName(QStringLiteral("percButton"));
  useSuiteButton_ = new QPushButton(QStringLiteral("加载并编辑"));
  useSuiteButton_->setObjectName(QStringLiteral("percPrimaryButton"));
  listButtons->addWidget(refreshButton_);
  listButtons->addWidget(useSuiteButton_, 1);
  leftLayout->addLayout(listButtons);
  QLabel* localCaption = new QLabel(QStringLiteral("套件文件位置"));
  localCaption->setObjectName(QStringLiteral("percFieldLabel"));
  leftLayout->addWidget(localCaption);
  localPathLabel_ = makeHint(QString());
  localPathLabel_->setTextFormat(Qt::PlainText);
  localPathLabel_->setTextInteractionFlags(Qt::TextSelectableByMouse);
  leftLayout->addWidget(localPathLabel_);
  splitter->addWidget(left);

  QFrame* center = new QFrame();
  center->setObjectName(QStringLiteral("percScenePanel"));
  QVBoxLayout* centerLayout = new QVBoxLayout(center);
  centerLayout->setContentsMargins(8, 8, 8, 7);
  centerLayout->setSpacing(6);
  QHBoxLayout* sceneTools = new QHBoxLayout();
  sceneTools->setSpacing(7);
  QLabel* viewCaption = new QLabel(QStringLiteral("视图"));
  viewCaption->setObjectName(QStringLiteral("percHeaderCaption"));
  sceneTools->addWidget(viewCaption);
  QButtonGroup* viewGroup = new QButtonGroup(center);
  viewGroup->setExclusive(true);
  threeButton_ = new QPushButton(QStringLiteral("三维"));
  topButton_ = new QPushButton(QStringLiteral("俯视"));
  for (QPushButton* button : {threeButton_, topButton_})
  {
    button->setObjectName(QStringLiteral("perceptionModeButton"));
    button->setCheckable(true);
    button->setMinimumHeight(26);
    button->setStyleSheet(QStringLiteral("padding: 3px 9px;"));
    viewGroup->addButton(button);
    sceneTools->addWidget(button);
  }
  threeButton_->setChecked(true);
  resetViewButton_ = new QPushButton(QStringLiteral("复位视角"));
  resetViewButton_->setObjectName(QStringLiteral("perceptionPaneToggle"));
  sceneTools->addWidget(resetViewButton_);
  QLabel* divider = new QLabel(QStringLiteral("|"));
  divider->setObjectName(QStringLiteral("percHeaderCaption"));
  sceneTools->addWidget(divider);
  zoneCheck_ = new QCheckBox(QStringLiteral("防护框"));
  routeCheck_ = new QCheckBox(QStringLiteral("路线"));
  intrusionCheck_ = new QCheckBox(QStringLiteral("侵入点云"));
  calibrationCheck_ = new QCheckBox(QStringLiteral("全量标定"));
  zoneCheck_->setChecked(true);
  routeCheck_->setChecked(true);
  intrusionCheck_->setChecked(false);
  calibrationCheck_->setChecked(false);
  for (QCheckBox* check : {zoneCheck_, routeCheck_, intrusionCheck_, calibrationCheck_})
    sceneTools->addWidget(check);
  sceneTools->addStretch(1);
  centerLayout->addLayout(sceneTools);
  previewBanner_ = makeHint({});
  previewBanner_->setObjectName(QStringLiteral("percPreviewBanner"));
  previewBanner_->setTextFormat(Qt::PlainText);
  centerLayout->addWidget(previewBanner_);

  scene_ = new PerceptionSceneWidget();
  centerLayout->addWidget(scene_, 1);
  messageLabel_ = new QLabel();
  messageLabel_->setObjectName(QStringLiteral("percMessage"));
  messageLabel_->setTextFormat(Qt::PlainText);
  messageLabel_->setWordWrap(true);
  messageLabel_->setTextInteractionFlags(Qt::TextSelectableByMouse);
  centerLayout->addWidget(messageLabel_);
  splitter->addWidget(center);
  splitter->setStretchFactor(1, 1);

  QFrame* right = new QFrame();
  right->setObjectName(QStringLiteral("percProperties"));
  right->setMinimumWidth(300);
  right->setMaximumWidth(410);
  rightPanel_ = right;
  auto* panelLayout = new QVBoxLayout(right);
  panelLayout->setContentsMargins(11, 11, 11, 11);
  propertyPages_ = new QStackedWidget(right);
  propertyPages_->setObjectName(QStringLiteral("percPropertyPages"));
  panelLayout->addWidget(propertyPages_);
  auto* suiteProperties = new QWidget(propertyPages_);
  propertyPages_->addWidget(suiteProperties);
  auto* rightLayout = new QVBoxLayout(suiteProperties);
  rightLayout->setContentsMargins(0, 0, 0, 0);
  rightLayout->setSpacing(8);
  weatherPage_ = buildWeatherPage();
  propertyPages_->addWidget(weatherPage_);
  auto* propertyTitle = new QLabel(QStringLiteral("属性栏"), right);
  propertyTitle->setObjectName(QStringLiteral("percPropertyTitle"));
  auto* propertyHeader = new QHBoxLayout;
  propertyHeader->addWidget(propertyTitle);
  propertyHeader->addStretch(1);
  propertyModeLabel_ = new QLabel(right);
  propertyModeLabel_->setObjectName(QStringLiteral("percPropertyMode"));
  propertyHeader->addWidget(propertyModeLabel_);
  rightLayout->addLayout(propertyHeader);
  tabs_ = new QTabWidget();
  tabs_->setDocumentMode(true);
  tabs_->tabBar()->setExpanding(true);
  tabs_->tabBar()->setUsesScrollButtons(false);
  rightLayout->addWidget(tabs_, 1);
  auto* footer = new QHBoxLayout;
  footer->addStretch(1);
  collapsePropertiesButton_ = new QPushButton(QStringLiteral("全部折叠"), right);
  collapsePropertiesButton_->setObjectName(QStringLiteral("percCollapse"));
  footer->addWidget(collapsePropertiesButton_);
  rightLayout->addLayout(footer);
  connect(collapsePropertiesButton_, &QPushButton::clicked, this, [this] {
    QVector<QToolButton*> sections;
    for (auto* section : tabs_->currentWidget()->findChildren<QToolButton*>("percPropertySection"))
    {
      if (!section->parentWidget()->isHidden()) sections.append(section);
    }
    const bool open = std::none_of(sections.cbegin(), sections.cend(),
                                    [](QToolButton* section) { return section->isChecked(); });
    for (auto* section : sections) section->setChecked(open);
    collapsePropertiesButton_->setText(open ? QStringLiteral("全部折叠") : QStringLiteral("全部展开"));
  });
  connect(tabs_, &QTabWidget::currentChanged, this, [this](int) {
    collapsePropertiesButton_->setText(QStringLiteral("全部折叠"));
  });
  auto addScrollableTab = [this](QWidget* content, const QString& title) {
    QScrollArea* area = new QScrollArea();
    area->setObjectName(QStringLiteral("percTabScroll"));
    area->setWidgetResizable(true);
    area->setFrameShape(QFrame::NoFrame);
    area->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    area->viewport()->setAutoFillBackground(false);
    area->setWidget(content);
    tabs_->addTab(area, title);
  };

  // 概览
  QWidget* overview = new QWidget();
  QVBoxLayout* overviewLayout = new QVBoxLayout(overview);
  overviewLayout->setContentsMargins(8, 10, 8, 8);
  overviewLayout->setSpacing(7);
  auto* overviewContent = new QVBoxLayout(propertySection(overviewLayout, QStringLiteral("套件概览")));
  overviewContent->setContentsMargins(6, 0, 6, 4);
  QGridLayout* overviewGrid = new QGridLayout();
  overviewGrid->setHorizontalSpacing(8);
  overviewGrid->setVerticalSpacing(5);
  QLabel* nameLabel = new QLabel(QStringLiteral("名称"));
  nameLabel->setObjectName(QStringLiteral("percFieldLabel"));
  overviewGrid->addWidget(nameLabel, 0, 0);
  suiteNameEdit_ = new QLineEdit();
  suiteNameEdit_->setObjectName(QStringLiteral("profileDisplayName"));
  suiteNameEdit_->setPlaceholderText(QStringLiteral("尚无配置"));
  overviewGrid->addWidget(suiteNameEdit_, 0, 1);
  QLabel* idLabel = new QLabel(QStringLiteral("套件"));
  idLabel->setObjectName(QStringLiteral("percFieldLabel"));
  overviewGrid->addWidget(idLabel, 1, 0);
  suiteIdLabel_ = new QLabel(QStringLiteral("—"));
  suiteIdLabel_->setObjectName(QStringLiteral("percValue"));
  suiteIdLabel_->setTextInteractionFlags(Qt::TextSelectableByMouse);
  overviewGrid->addWidget(suiteIdLabel_, 1, 1);
  QLabel* versionLabel = new QLabel(QStringLiteral("版本"));
  versionLabel->setObjectName(QStringLiteral("percFieldLabel"));
  overviewGrid->addWidget(versionLabel, 2, 0);
  suiteVersionLabel_ = new QLabel(QStringLiteral("—"));
  suiteVersionLabel_->setObjectName(QStringLiteral("percValue"));
  overviewGrid->addWidget(suiteVersionLabel_, 2, 1);
  QLabel* revisionTitle = new QLabel(QStringLiteral("基线 revision"));
  revisionTitle->setObjectName(QStringLiteral("percFieldLabel"));
  overviewGrid->addWidget(revisionTitle, 3, 0);
  revisionLabel_ = new QLabel(QStringLiteral("—"));
  revisionLabel_->setObjectName(QStringLiteral("percValue"));
  revisionLabel_->setTextInteractionFlags(Qt::TextSelectableByMouse);
  overviewGrid->addWidget(revisionLabel_, 3, 1);
  overviewGrid->setColumnStretch(1, 1);
  overviewContent->addLayout(overviewGrid);
  QLabel* descTitle = new QLabel(QStringLiteral("说明"));
  descTitle->setObjectName(QStringLiteral("percFieldLabel"));
  overviewContent->addWidget(descTitle);
  suiteDescEdit_ = new QPlainTextEdit();
  suiteDescEdit_->setMaximumHeight(62);
  overviewContent->addWidget(suiteDescEdit_);
  modeStateLabel_ = new QLabel();
  modeStateLabel_->setTextFormat(Qt::PlainText);
  modeStateLabel_->setObjectName(QStringLiteral("percModeText"));
  modeStateLabel_->setWordWrap(true);
  overviewLayout->addWidget(modeStateLabel_);
  summaryLabel_ = new QLabel();
  summaryLabel_->setObjectName(QStringLiteral("percSummary"));
  summaryLabel_->setWordWrap(true);
  overviewLayout->addWidget(summaryLabel_);
  warningsLabel_ = new QLabel();
  warningsLabel_->setObjectName(QStringLiteral("percWarnings"));
  warningsLabel_->setWordWrap(true);
  warningsLabel_->setTextFormat(Qt::PlainText);
  overviewLayout->addWidget(warningsLabel_);
  buildPreviewSection(0, QStringLiteral("套件信息与工况"), overviewLayout);
  overviewLayout->addStretch(1);
  addScrollableTab(overview, QStringLiteral("概览"));

  // 雷达
  QWidget* radar = new QWidget();
  QVBoxLayout* radarLayout = new QVBoxLayout(radar);
  radarLayout->setContentsMargins(8, 10, 8, 8);
  radarLayout->setSpacing(7);
  auto* radarContent = new QVBoxLayout(propertySection(radarLayout, QStringLiteral("雷达过滤")));
  radarContent->setContentsMargins(3, 0, 3, 0);
  sensorHint_ = makeHint(QStringLiteral("勾选启用与融合开关。输入话题来自车端快照，当前页面只读显示。"));
  radarContent->addWidget(sensorHint_);
  sensorTable_ = new QTableWidget(0, 3);
  sensorTable_->setHorizontalHeaderLabels(QStringList() << QStringLiteral("雷达")
                                                         << QStringLiteral("启用")
                                                         << QStringLiteral("融合"));
  sensorTable_->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
  sensorTable_->horizontalHeader()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
  sensorTable_->horizontalHeader()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
  sensorTable_->verticalHeader()->setVisible(false);
  sensorTable_->setEditTriggers(QAbstractItemView::NoEditTriggers);
  sensorTable_->setSelectionMode(QAbstractItemView::NoSelection);
  sensorTable_->setFocusPolicy(Qt::NoFocus);
  sensorTable_->setAlternatingRowColors(true);
  sensorTable_->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
  sensorTable_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
  radarContent->addWidget(sensorTable_);
  buildPreviewSection(1, QStringLiteral("接收与融合"), radarLayout);
  buildPreviewSection(2, QStringLiteral("裁剪与降采样"), radarLayout);
  buildPreviewSection(3, QStringLiteral("地面过滤"), radarLayout);
  buildPreviewSection(4, QStringLiteral("雨雪过滤"), radarLayout);
  radarLayout->addStretch(1);
  addScrollableTab(radar, QStringLiteral("雷达"));

  // 防护
  QWidget* protection = new QWidget();
  QVBoxLayout* protectionLayout = new QVBoxLayout(protection);
  protectionLayout->setContentsMargins(8, 10, 8, 8);
  protectionLayout->setSpacing(7);
  auto* protectionContent = new QVBoxLayout(propertySection(protectionLayout, QStringLiteral("方向与区域组")));
  protectionContent->setContentsMargins(2, 0, 2, 0);
  protectionHint_ = makeHint(QStringLiteral("未配置三维防护"));
  protectionContent->addWidget(protectionHint_);
  QGridLayout* protectionGrid = new QGridLayout();
  protectionGrid->setHorizontalSpacing(8);
  protectionGrid->setVerticalSpacing(5);
  directionCombo_ = new QComboBox(protection);
  directionCombo_->hide();
  directionsBar_ = segmentBar(directionCombo_,
      {QStringLiteral("前方"), QStringLiteral("后方"), QStringLiteral("左侧"), QStringLiteral("右侧")},
      {QStringLiteral("front"), QStringLiteral("rear"), QStringLiteral("left"), QStringLiteral("right")});
  protectionContent->addWidget(directionsBar_);
  QLabel* groupLabel = new QLabel(QStringLiteral("区域组"));
  groupLabel->setObjectName(QStringLiteral("percFieldLabel"));
  protectionGrid->addWidget(groupLabel, 1, 0);
  groupCombo_ = new QComboBox();
  protectionGrid->addWidget(groupCombo_, 1, 1);
  protectionGrid->setColumnStretch(1, 1);
  protectionContent->addLayout(protectionGrid);
  previewGroupFields_ = new QWidget;
  protectionContent->addWidget(previewGroupFields_);
  groupEnabledCheck_ = new QCheckBox(QStringLiteral("启用这个区域组"));
  protectionContent->addWidget(groupEnabledCheck_);
  sourceTitle_ = new QLabel(QStringLiteral("点云来源"));
  sourceTitle_->setObjectName(QStringLiteral("percFieldLabel"));
  protectionGrid->addWidget(sourceTitle_, 2, 0);
  sourceCombo_ = new QComboBox();
  sourceCombo_->setToolTip(QStringLiteral("来源选择只影响预览；输入话题、传感器启用状态和超时始终取实际运行状态。"));
  protectionGrid->addWidget(sourceCombo_, 2, 1);
  boxEditor_ = new PerceptionBoxEditor();
  protectionLayout->addWidget(boxEditor_);
  previewBoxes_ = new QWidget();
  protectionLayout->addWidget(previewBoxes_);
  buildPreviewSection(6, QStringLiteral("当前方向与绑定雷达"), protectionLayout);
  buildPreviewSection(5, QStringLiteral("三维防护全局设置"), protectionLayout);
  protectionLayout->addStretch(1);
  addScrollableTab(protection, QStringLiteral("防护"));

  // 路线
  QWidget* route = new QWidget();
  QVBoxLayout* routeLayout = new QVBoxLayout(route);
  routeLayout->setContentsMargins(8, 10, 8, 8);
  routeLayout->setSpacing(7);
  auto* routeContent = new QVBoxLayout(propertySection(routeLayout, QStringLiteral("路线工作感知")));
  routeContent->setContentsMargins(3, 0, 3, 0);
  routeHint_ = makeHint(QStringLiteral("未配置路线评估"));
  routeContent->addWidget(routeHint_);
  routeEnabledCheck_ = new QCheckBox(QStringLiteral("启用路线工作感知"));
  routeContent->addWidget(routeEnabledCheck_);
  QHBoxLayout* offsetRow = new QHBoxLayout();
  offsetLabel_ = new QLabel(QStringLiteral("起点偏移"));
  offsetLabel_->setObjectName(QStringLiteral("percFieldLabel"));
  routeStartSpin_ = new QDoubleSpinBox();
  routeStartSpin_->setObjectName(QStringLiteral("routeStartOffset"));
  routeStartSpin_->setDecimals(2);
  routeStartSpin_->setRange(-30.0, 30.0);
  routeStartSpin_->setSingleStep(0.1);
  routeStartSpin_->setSuffix(QStringLiteral(" m"));
  offsetRow->addWidget(offsetLabel_);
  offsetRow->addWidget(routeStartSpin_, 1);
  routeContent->addLayout(offsetRow);
  routeZoneLabel_ = new QLabel(QStringLiteral("编辑区域"));
  routeZoneLabel_->setObjectName(QStringLiteral("percFieldLabel"));
  routeContent->addWidget(routeZoneLabel_);
  routeZoneCombo_ = new QComboBox(route);
  routeZoneCombo_->hide();
  routeZoneCombo_->addItem(QStringLiteral("路线停车区"), 0);
  routeZoneCombo_->addItem(QStringLiteral("路线减速区"), 1);
  routeZonesBar_ = segmentBar(routeZoneCombo_,
      {QStringLiteral("路线停车区"), QStringLiteral("路线减速区")});
  routeContent->addWidget(routeZonesBar_);
  routeZoneEnabledCheck_ = new QCheckBox(QStringLiteral("启用所选路线区域"));
  routeContent->addWidget(routeZoneEnabledCheck_);
  routeSourceTitle_ = new QLabel(QStringLiteral("区域点云来源"));
  routeSourceTitle_->setObjectName(QStringLiteral("percFieldLabel"));
  routeContent->addWidget(routeSourceTitle_);
  routeSourceCombo_ = new QComboBox();
  routeContent->addWidget(routeSourceCombo_);
  routeBoxEditor_ = new PerceptionBoxEditor();
  routeBoxEditor_->setSingleKind(true);
  routeContent->addWidget(routeBoxEditor_);
  previewZones_ = new QWidget();
  routeContent->addWidget(previewZones_);
  buildPreviewSection(7, QStringLiteral("路线时限与清除延时"), routeLayout);
  routeLayout->addStretch(1);
  addScrollableTab(route, QStringLiteral("路线"));

  QGridLayout* actionGrid = new QGridLayout();
  actionGrid->setHorizontalSpacing(7);
  actionGrid->setVerticalSpacing(7);
  applyButton_ = new QPushButton(QStringLiteral("应用配置"));
  applyButton_->setObjectName(QStringLiteral("percPrimaryButton"));
  saveButton_ = new QPushButton(QStringLiteral("保存套件"));
  saveButton_->setObjectName(QStringLiteral("percButton"));
  discardButton_ = new QPushButton(QStringLiteral("放弃修改"));
  discardButton_->setObjectName(QStringLiteral("percButton"));
  saveAsButton_ = new QPushButton(QStringLiteral("另存为"));
  saveAsButton_->setObjectName(QStringLiteral("percButton"));
  deleteButton_ = new QPushButton(QStringLiteral("删除"));
  deleteButton_->setObjectName(QStringLiteral("percDangerButton"));
  actionGrid->addWidget(applyButton_, 0, 0);
  actionGrid->addWidget(saveButton_, 0, 1);
  actionGrid->addWidget(discardButton_, 1, 0);
  actionGrid->addWidget(saveAsButton_, 1, 1);
  actionGrid->addWidget(deleteButton_, 2, 0, 1, 2);
  rightLayout->addLayout(actionGrid);
  splitter->addWidget(right);

  // 右侧属性栏默认展开到最大宽度；减少中间场景区的初始宽度，保持总宽不变。
  splitter->setSizes(QList<int>() << 266 << 798 << right->maximumWidth());
  displayDebounce_ = new QTimer(this);
  displayDebounce_->setSingleShot(true);
  displayDebounce_->setInterval(300);
  cloudRefresh_ = new QTimer(this);
  cloudRefresh_->setTimerType(Qt::PreciseTimer);
  cloudRefresh_->setInterval(16);
  cloudWatchdog_ = new QTimer(this);
  cloudWatchdog_->setInterval(250);
}

QWidget* PerceptionPage::buildWeatherPage()
{
  auto* scroll = new QScrollArea();
  scroll->setObjectName(QStringLiteral("percWeatherPage"));
  scroll->setWidgetResizable(true);
  scroll->setFrameShape(QFrame::NoFrame);
  scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
  scroll->viewport()->setObjectName(QStringLiteral("percWeatherViewport"));
  scroll->viewport()->setAttribute(Qt::WA_StyledBackground);
  auto* content = new QWidget();
  content->setObjectName(QStringLiteral("percWeatherContent"));
  content->setAttribute(Qt::WA_StyledBackground);
  scroll->setWidget(content);

  auto* weatherLayout = new QVBoxLayout(content);
  weatherLayout->setContentsMargins(0, 0, 0, 0);
  weatherLayout->setSpacing(8);
  auto* title = new QLabel(QStringLiteral("全局天气配置"));
  title->setObjectName(QStringLiteral("percPropertyTitle"));
  auto* heading = new QHBoxLayout();
  heading->addWidget(title);
  heading->addStretch();
  weatherPathLabel_ = new QLabel();
  weatherPathLabel_->setObjectName(QStringLiteral("percPropertyMode"));
  heading->addWidget(weatherPathLabel_);
  weatherLayout->addLayout(heading);

  weatherPanel_ = new QWidget();
  auto* thresholdLayout = new QVBoxLayout(weatherPanel_);
  thresholdLayout->setContentsMargins(0, 4, 0, 4);
  thresholdLayout->setSpacing(7);
  auto* thresholdTitle = new QLabel(QStringLiteral("雨量分级下限"));
  thresholdTitle->setObjectName(QStringLiteral("percSection"));
  thresholdLayout->addWidget(thresholdTitle);
  weatherThresholdsLayout_ = new QGridLayout();
  weatherThresholdsLayout_->setHorizontalSpacing(8);
  weatherThresholdsLayout_->setVerticalSpacing(5);
  weatherThresholdsLayout_->setColumnStretch(1, 1);
  thresholdLayout->addLayout(weatherThresholdsLayout_);
  weatherLayout->addWidget(weatherPanel_);

  weatherStatusLabel_ = makeHint(QString());
  weatherStatusLabel_->setTextFormat(Qt::PlainText);
  weatherLayout->addWidget(weatherStatusLabel_);

  auto* weatherActions = new QHBoxLayout();
  weatherRefreshButton_ = new QPushButton(QStringLiteral("重新读取"));
  weatherRefreshButton_->setObjectName(QStringLiteral("percButton"));
  weatherEditButton_ = new QPushButton(QStringLiteral("编辑雨量"));
  weatherEditButton_->setObjectName(QStringLiteral("percPrimaryButton"));
  weatherSaveButton_ = new QPushButton(QStringLiteral("保存"));
  weatherSaveButton_->setObjectName(QStringLiteral("percPrimaryButton"));
  weatherCancelButton_ = new QPushButton(QStringLiteral("取消"));
  weatherCancelButton_->setObjectName(QStringLiteral("percButton"));
  weatherActions->addWidget(weatherRefreshButton_);
  weatherActions->addStretch(1);
  weatherActions->addWidget(weatherCancelButton_);
  weatherActions->addWidget(weatherEditButton_);
  weatherActions->addWidget(weatherSaveButton_);
  weatherLayout->addLayout(weatherActions);
  weatherLayout->addStretch();

  connect(weatherRefreshButton_, &QPushButton::clicked, this, &PerceptionPage::refreshWeatherFile);
  connect(weatherEditButton_, &QPushButton::clicked, this, [this]() { setWeatherEditing(true); });
  connect(weatherCancelButton_, &QPushButton::clicked, this, [this]() { setWeatherEditing(false); });
  connect(weatherSaveButton_, &QPushButton::clicked, this, &PerceptionPage::saveWeatherFile);
  return scroll;
}

void PerceptionPage::connectSignals()
{
  connect(controller_, &PerceptionController::stateChanged, this,
          [this]() {
            if (isPreviewing())
            {
              // 运行推送只刷新链路、状态灯和操作权限，不重建文件属性与三维场景。
              syncHeader();
              syncIndicators();
              syncActions();
              return;
            }
            if (hasLastMode_ && lastMode_ != controller_->mode())
            {
              if (lastMode_ == ConsoleMode::FollowRuntime)
              {
                previewMode_ = false;
                clearVehicleSuites();
              }
              else if (showsVehicleSuites())
              {
                refreshVehicleSuites();
                return;
              }
            }
            syncAll();
          });
  connect(controller_, &PerceptionController::notice, this,
          [this](const QString& level, const QString& text) { showNoticeMessage(level, text); });
  connect(controller_, &PerceptionController::runtimeSuiteCreated, this, [this](const SuiteInfo& suite) {
    const QString targetRoot = runtimeSaveAsRoot_;
    runtimeSaveAsRoot_.clear();
    if (targetRoot.isEmpty() || !vehicleLinked_ || !vehicleFs_ || targetRoot != bundleVehicleRequestRoot())
    {
      showNoticeMessage(QStringLiteral("warn"),
                        QStringLiteral("套件「%1」已保存，车体文件连接或目录已变化，未更新 runtime.yaml。")
                            .arg(suite.name));
      return;
    }
    QString error;
    const PerceptionProfileStore store(vehicleFs_, targetRoot);
    if (!store.registerRuntimeProfile(suite, &error))
    {
      showNoticeMessage(QStringLiteral("error"),
                        QStringLiteral("套件「%1」已保存，更新 runtime.yaml 失败：%2").arg(suite.name, error));
      return;
    }
    emit runtimeConfigChanged(FileScope::Vehicle);
    showNoticeMessage(QStringLiteral("info"),
                      QStringLiteral("套件「%1」已保存为版本 %2，并已更新 runtime.yaml。")
                          .arg(suite.name).arg(suite.version));
  });
  connect(controller_, &PerceptionController::cloudReceived, this,
          &PerceptionPage::onCloudReceived);
  connect(controller_, &PerceptionController::cloudsCleared, this, [this]() {
    if (!controller_->topicCloudsAvailable()) clearClouds();
  });
  connect(cloudRefresh_, &QTimer::timeout, this, &PerceptionPage::refreshTopicClouds);
  connect(displayDebounce_, &QTimer::timeout, this,
          [this]() { controller_->syncDisplay(); });
  connect(cloudWatchdog_, &QTimer::timeout, this, &PerceptionPage::expireClouds);
  // 门控与点云一样有本地新鲜度：没有新事件时，按钮/状态也必须随本机单调
  // 时间自动变灰。只刷新轻量状态，不重建编辑表单。
  connect(cloudWatchdog_, &QTimer::timeout, this, [this]() {
    syncHeader();
    syncActions();
  });
  connect(scene_, &PerceptionSceneWidget::renderInfoChanged, this, [this]() {
    if (!scene_->isOpenGLAvailable())
    {
      showNoticeMessage(QStringLiteral("warn"), scene_->openGLMessage());
    }
  });

  connect(previewButton_, &QPushButton::clicked, this, &PerceptionPage::enterPreview);
  connect(followButton_, &QPushButton::clicked, this, &PerceptionPage::onFollowClicked);
  connect(editButton_, &QPushButton::clicked, this, &PerceptionPage::onEditClicked);
  connect(trainingButton_, &QPushButton::clicked, this, &PerceptionPage::onTrainingClicked);
  connect(importConfigBundleButton_, &QPushButton::clicked, this,
          &PerceptionPage::onImportConfigBundleClicked);
  connect(exportConfigBundleButton_, &QPushButton::clicked, this,
          &PerceptionPage::onExportConfigBundleClicked);
  connect(paneSuitesButton_, &QPushButton::toggled, this,
          [this](bool checked) { leftPanel_->setVisible(checked); });
  connect(paneInspectorButton_, &QPushButton::toggled, this,
          [this](bool checked) { rightPanel_->setVisible(checked); });
  connect(adminButton_, &QPushButton::clicked, this, [this]() {
    if (controller_->isAdminUnlocked())
    {
      controller_->lockAdmin();
      return;
    }
    bool accepted = false;
    const QString password = QInputDialog::getText(
        this, QStringLiteral("解锁编辑"), QStringLiteral("管理员密码"),
        QLineEdit::Password, QString(), &accepted);
    if (accepted)
    {
      controller_->requestAdminUnlock(password);
    }
  });

  connect(suiteParametersButton_, &QPushButton::clicked, this, [this]() {
    propertyPages_->setCurrentIndex(0);
    paneInspectorButton_->setChecked(true);
    suiteList_->setFocus();
  });
  connect(weatherRulesButton_, &QPushButton::clicked, this, [this]() {
    const bool opening = propertyPages_->currentWidget() != weatherPage_;
    propertyPages_->setCurrentWidget(weatherPage_);
    paneInspectorButton_->setChecked(true);
    if (opening) refreshWeatherFile();
  });
  connect(suiteFilter_, &QLineEdit::textChanged, this, &PerceptionPage::filterSuites);
  connect(suiteList_, &QListWidget::itemClicked, this, [this](QListWidgetItem* item) {
    const auto suite = selectedSuite();
    if (suite.id.isEmpty() || item->isHidden()) return;
    if (isPreviewing())
    {
      if (suite.sourceName != previewDirectory_) loadPreview(suite);
    }
    else if (controller_->isTraining() || controller_->mode() == ConsoleMode::Edit)
    {
      const auto active = controller_->activeSuite();
      if (suite.id != active.id || suite.version != active.version) onUseSuiteClicked();
    }
  });
  connect(suiteList_, &QListWidget::itemSelectionChanged, this,
          [this]() { if (!populating_) syncActions(); });
  connect(suiteList_, &QListWidget::itemDoubleClicked, this,
          &PerceptionPage::onSuiteDoubleClicked);
  connect(refreshButton_, &QPushButton::clicked, this,
          &PerceptionPage::onRefreshClicked);
  connect(useSuiteButton_, &QPushButton::clicked, this,
          &PerceptionPage::onUseSuiteClicked);

  connect(applyButton_, &QPushButton::clicked, this, &PerceptionPage::onApplyClicked);
  connect(discardButton_, &QPushButton::clicked, this, &PerceptionPage::onDiscardClicked);
  connect(saveButton_, &QPushButton::clicked, this, &PerceptionPage::onSaveClicked);
  connect(saveAsButton_, &QPushButton::clicked, this, &PerceptionPage::onSaveAsClicked);
  connect(deleteButton_, &QPushButton::clicked, this, &PerceptionPage::onDeleteClicked);
  connect(suiteNameEdit_, &QLineEdit::editingFinished, this, &PerceptionPage::onNameEdited);
  connect(suiteDescEdit_, &QPlainTextEdit::textChanged, this,
          &PerceptionPage::onDescriptionEdited);

  connect(scene_, &PerceptionSceneWidget::protectionBoxPicked, this,
          [this](const QString& direction, const QString& group, const QString& boxId) {
    const int directionIndex = directionCombo_->findData(direction);
    if (directionIndex < 0) return;
    directionCombo_->setCurrentIndex(directionIndex);
    groupCombo_->setCurrentIndex(groupCombo_->findData(group));
    tabs_->setCurrentIndex(2);
    if (!isPreviewing()) return;
    for (auto* section : previewBoxes_->findChildren<QWidget*>(QString(), Qt::FindDirectChildrenOnly))
    {
      if (!section->property("boxId").isValid() || section->property("boxId").toString() != boxId) continue;
      if (auto* toggle = section->findChild<QToolButton*>("percPropertySection")) toggle->setChecked(true);
      if (auto* scroll = qobject_cast<QScrollArea*>(tabs_->currentWidget())) scroll->ensureWidgetVisible(section);
      break;
    }
  });
  connect(scene_, &PerceptionSceneWidget::routeZonePicked, this, [this](bool decel) {
    routeZoneCombo_->setCurrentIndex(decel ? 1 : 0);
    tabs_->setCurrentIndex(3);
  });
  connect(directionCombo_, QOverload<int>::of(&QComboBox::currentIndexChanged), this,
          [this](int) { onDirectionChanged(); });
  connect(groupCombo_, QOverload<int>::of(&QComboBox::currentIndexChanged), this,
          [this](int) { onGroupChanged(); });
  connect(groupEnabledCheck_, &QCheckBox::toggled, this,
          &PerceptionPage::onGroupEnabledChanged);
  connect(sourceCombo_, QOverload<int>::of(&QComboBox::currentIndexChanged), this,
          [this](int) { onSourceChanged(); });
  connect(boxEditor_, &PerceptionBoxEditor::boxesEdited, this,
          &PerceptionPage::onGroupBoxesEdited);

  connect(routeEnabledCheck_, &QCheckBox::toggled, this,
          &PerceptionPage::onRouteEnabledChanged);
  connect(routeStartSpin_, QOverload<double>::of(&QDoubleSpinBox::valueChanged), this,
          [this](double value) { onRouteStartChanged(value); });
  connect(routeZoneCombo_, QOverload<int>::of(&QComboBox::currentIndexChanged), this,
          [this](int) { onRouteZoneChanged(); });
  connect(routeZoneEnabledCheck_, &QCheckBox::toggled, this,
          &PerceptionPage::onRouteZoneEnabledChanged);
  connect(routeSourceCombo_, QOverload<int>::of(&QComboBox::currentIndexChanged), this,
          [this](int) { onRouteSourceChanged(); });
  connect(routeBoxEditor_, &PerceptionBoxEditor::boxesEdited, this,
          &PerceptionPage::onRouteBoxesEdited);

  // 视图工具只在页面内响应，不安装应用级事件过滤器，也不接管主窗口全屏/滚轮。
  connect(threeButton_, &QPushButton::clicked, this, [this]() { scene_->setTopView(false); });
  connect(topButton_, &QPushButton::clicked, this, [this]() { scene_->setTopView(true); });
  connect(resetViewButton_, &QPushButton::clicked, this, [this]() { scene_->resetView(); });
  connect(zoneCheck_, &QCheckBox::toggled, this,
          [this](bool checked) { scene_->setShowZones(checked); });
  connect(routeCheck_, &QCheckBox::toggled, this,
          [this](bool checked) { scene_->setShowRoute(checked); });
  connect(calibrationCheck_, &QCheckBox::toggled, this, [this](bool checked) {
    if (populating_)
    {
      return;
    }
    controller_->setCalibrationDisplayEnabled(checked);
    syncCloudDisplay();
  });
  connect(intrusionCheck_, &QCheckBox::toggled, this, [this](bool checked) {
    if (populating_)
    {
      return;
    }
    controller_->setIntrusionDisplayEnabled(checked);
    syncCloudDisplay();
  });
}

void PerceptionPage::setGatewayConnected(bool connected)
{
  controller_->setGatewayConnected(connected);
}

void PerceptionPage::setGatewayPong(const QJsonObject& pongContent)
{
  bool available = false;
  for (const auto& value : pongContent.value(QStringLiteral("topics")).toArray())
  {
    const auto item = value.toObject();
    if (item.value(QStringLiteral("channel")).toInt() == kPerceptionDisplayChannel &&
        PerceptionCloudStream::accepts(item.value(QStringLiteral("topic")).toString()))
    {
      available = true;
      break;
    }
  }
  if (!available && controller_->topicCloudsAvailable()) clearTopicClouds();
  controller_->setTopicCloudsAvailable(available);
  controller_->setGatewayPong(pongContent);
}

void PerceptionPage::handleGatewayFrame(const QJsonObject& envelope)
{
  controller_->handleGatewayFrame(envelope);
}

void PerceptionPage::handleCloudFrame(const QByteArray& body, int channel)
{
  controller_->handleCloudFrame(body, channel);
}

void PerceptionPage::setFileLocationChooser(FileLocationChooser chooser)
{
  fileLocationChooser_ = std::move(chooser);
}

void PerceptionPage::setVehicleFileSystem(view::IRemoteFs* fs)
{
  if (vehicleFs_ == fs) return;
  runtimeSaveAsRoot_.clear();
  vehicleFs_ = fs;
  syncWeatherFileScope();
  if (showsVehicleSuites())
  {
    previewDirectory_.clear();
    refreshVehicleSuites();
  }
}

void PerceptionPage::setVehicleLinkState(bool connected)
{
  if (vehicleLinked_ == connected) return;
  vehicleLinked_ = connected;
  if (!connected)
  {
    fileReady_ = false;
    runtimeSaveAsRoot_.clear();
    clearTopicClouds();
    controller_->setTopicCloudsAvailable(false);
  }
  syncWeatherFileScope();
  if (controller_->mode() != ConsoleMode::FollowRuntime) syncModeButtons();
  if (controller_->mode() == ConsoleMode::FollowRuntime)
  {
    previewMode_ = connected;
    if (connected) refreshVehicleSuites();
    else
    {
      clearVehicleSuites();
      syncAll();
    }
  }
}

bool PerceptionPage::showsVehicleSuites() const
{
  return vehicleLinked_ && controller_->mode() == ConsoleMode::FollowRuntime;
}

const PerceptionConfig& PerceptionPage::currentConfig() const
{
  if (isPreviewing()) return preview_.config;
  return controller_->mode() == ConsoleMode::FollowRuntime ? controller_->effectiveConfig()
                                                           : controller_->draftConfig();
}

bool PerceptionPage::hasCurrentConfig() const
{
  if (isPreviewing()) return !preview_.config.suite.id.isEmpty();
  return controller_->mode() == ConsoleMode::FollowRuntime
             ? controller_->hasCompleteEffectiveConfig()
             : !controller_->draftConfig().suite.id.isEmpty();
}

bool PerceptionPage::configEditable() const
{
  return controller_->mode() != ConsoleMode::FollowRuntime && !controller_->isDraftStale() &&
         !controller_->isWaitingForApply();
}

bool PerceptionPage::configLocked() const
{
  return !configEditable();
}

SuiteInfo PerceptionPage::selectedSuite() const
{
  if (suiteList_ == nullptr)
  {
    return SuiteInfo();
  }
  const QListWidgetItem* item = suiteList_->currentItem();
  if (item == nullptr)
  {
    return SuiteInfo();
  }
  const QString id = item->data(SuiteIdRole).toString();
  if (id.isEmpty())
  {
    return SuiteInfo();
  }
  if (showsVehicleSuites())
  {
    const QString folder = item->data(SuiteFolderRole).toString();
    for (const auto& suite : previewSuites_)
      if (suite.sourceName == folder) return suite;
    return {};
  }
  SuiteInfo info;
  info.id = id;
  info.name = item->text().section(QLatin1Char('\n'), 0, 0).trimmed();
  if (info.name.startsWith(QStringLiteral("● ")))
  {
    info.name = info.name.mid(2).trimmed();
  }
  info.version = static_cast<quint32>(item->data(SuiteVersionRole).toUInt());
  info.isTemplate = item->data(SuiteTemplateRole).toBool();
  info.suiteKind = item->data(SuiteKindRole).toString();
  info.description = item->data(SuiteDescriptionRole).toString();
  return info;
}

void PerceptionPage::syncAll()
{
  if (writingDraft_)
  {
    return;
  }
  populating_ = true;
  syncHeader();
  syncIndicators();
  syncModeButtons();
  syncWeatherFileScope();
  syncSuiteList();
  syncOverview();
  syncPreviewFields();
  syncSceneConfig();
  syncSensors();
  syncProtection();
  syncRoute();
  syncWarnings();
  syncActions();
  populating_ = false;
}

void PerceptionPage::syncHeader()
{
  const LinkState state = controller_->linkState();
  QString pillState = QStringLiteral("off");
  if (state == LinkState::Ready)
  {
    pillState = QStringLiteral("ok");
  }
  else if (state == LinkState::Handshaking)
  {
    pillState = QStringLiteral("busy");
  }
  else if (state == LinkState::Unsupported || state == LinkState::Stale)
  {
    pillState = QStringLiteral("warn");
  }
  QString linkText = linkStateText(state);
  if (state == LinkState::Ready)
  {
    linkText = QStringLiteral("感知服务已连接");
  }
  setPillState(linkPill_, pillState, linkText);
  linkPill_->setToolTip(controller_->linkDetail());

  QString message = controller_->linkDetail();
  if (controller_->isTraining())
  {
    message = QStringLiteral("当前处于离线训练模式。");
  }
  else if (state == LinkState::Ready)
  {
    message = QStringLiteral("感知服务已连接，正在通过车体网关接收数据。");
  }
  else if (state == LinkState::Handshaking)
  {
    message = QStringLiteral("正在等待车体感知服务就绪…");
  }
  else if (state == LinkState::Disconnected)
  {
    message = QStringLiteral("未连接车体网关。");
  }
  if (connectionMessage_ != message)
  {
    connectionMessage_ = message;
    showNoticeMessage(QStringLiteral("info"), message);
  }

  if (controller_->isTraining())
  {
    setPillState(gatePill_, QStringLiteral("busy"), QStringLiteral("离线训练 · 不应用运行配置"));
    gatePill_->setToolTip(
        QStringLiteral("离线训练可把套件保存到车体文件或本机文件；不会应用运行配置，运行点云订阅已停止。"));
  }
  else if (state != LinkState::Ready)
  {
    setPillState(gatePill_, QStringLiteral("off"), QStringLiteral("门控未就绪"));
    gatePill_->setToolTip(controller_->linkDetail());
  }
  else
  {
    const VehicleGate& gate = controller_->vehicleGate();
    if (vehicleGateFresh(gate) && gate.idle)
    {
      setPillState(gatePill_, QStringLiteral("ok"), QStringLiteral("车辆空闲 · 可编辑"));
      gatePill_->setToolTip(gate.text);
    }
    else if (vehicleGateFresh(gate))
    {
      setPillState(gatePill_, QStringLiteral("warn"), QStringLiteral("车辆占用 · 仅查看"));
      gatePill_->setToolTip(gate.text.isEmpty() ? QStringLiteral("车辆不处于空闲状态") : gate.text);
    }
    else
    {
      setPillState(gatePill_, QStringLiteral("warn"), QStringLiteral("车辆状态未就绪"));
      gatePill_->setToolTip(gate.text.isEmpty()
                                ? QStringLiteral("尚未收到新鲜的空闲车辆状态")
                                : gate.text + QStringLiteral("；状态已过期"));
    }
  }

  syncCloudDisplay();

  if (adminButton_ != nullptr)
  {
    const bool required = controller_->adminSessionRequired();
    adminButton_->setVisible(required && !controller_->isTraining());
    adminButton_->setText(controller_->isAdminUnlocked() ? QStringLiteral("编辑已解锁")
                                                         : QStringLiteral("解锁编辑"));
    adminButton_->setEnabled(state == LinkState::Ready && controller_->hello().runtimeWrites);
    adminButton_->setToolTip(controller_->isAdminUnlocked()
                                 ? QStringLiteral("管理员编辑已解锁；离开空闲、应用成功或断线后自动锁定")
                                 : QStringLiteral("需要管理员密码；密码在 ant_ui.json 的 "
                                                  "deployment.perception_admin_password 配置（默认 1）"));
  }
}

void PerceptionPage::syncIndicators()
{
  while (QLayoutItem* item = indicatorsLayout_->takeAt(0))
  {
    if (item->widget() != nullptr)
    {
      item->widget()->deleteLater();
    }
    delete item;
  }
  if (controller_->indicators().isEmpty())
  {
    QLabel* waiting = new QLabel(QStringLiteral("等待车端状态"));
    waiting->setObjectName(QStringLiteral("percHeaderCaption"));
    indicatorsLayout_->addWidget(waiting);
    return;
  }
  for (const IndicatorState& state : controller_->indicators())
  {
    QWidget* lightItem = new QWidget(indicatorsHost_);
    QHBoxLayout* lightLayout = new QHBoxLayout(lightItem);
    lightLayout->setContentsMargins(0, 0, 0, 0);
    lightLayout->setSpacing(5);

    QFrame* dot = new QFrame(lightItem);
    dot->setFixedSize(8, 8);
    lightLayout->addWidget(dot, 0, Qt::AlignVCenter);

    QLabel* light = new QLabel(state.label, lightItem);
    lightLayout->addWidget(light);
    light->setObjectName(QStringLiteral("percLight"));
    QString color = QStringLiteral("#8ca4b7");
    switch (state.level)
    {
      case IndicatorLevel::Normal:
        color = QStringLiteral("#66d9a8");
        break;
      case IndicatorLevel::Warning:
        color = QStringLiteral("#f4bf58");
        break;
      case IndicatorLevel::Stop:
        color = QStringLiteral("#ff7770");
        break;
      case IndicatorLevel::Disabled:
        color = QStringLiteral("#667b8d");
        break;
      case IndicatorLevel::Unknown:
        break;
    }
    dot->setStyleSheet(QStringLiteral("background-color: %1; border: none; border-radius: 4px;")
                           .arg(color));
    light->setStyleSheet(QStringLiteral("color: %1;").arg(color));
    light->setToolTip(QStringLiteral("%1：%2%3")
                          .arg(state.label, indicatorLevelText(state.level),
                               state.tooltip.isEmpty() ? QString()
                                                       : QStringLiteral(" · ") + state.tooltip));
    dot->setToolTip(light->toolTip());
    indicatorsLayout_->addWidget(lightItem);
  }
}

void PerceptionPage::syncModeButtons()
{
  const QSignalBlocker blocker1(followButton_);
  const QSignalBlocker blocker2(editButton_);
  const QSignalBlocker blocker3(trainingButton_);
  const QSignalBlocker blocker4(previewButton_);
  previewButton_->setChecked(isPreviewing());
  previewButton_->setEnabled(vehicleLinked_);
  followButton_->setChecked(!isPreviewing() && controller_->mode() == ConsoleMode::FollowRuntime);
  editButton_->setChecked(controller_->mode() == ConsoleMode::Edit);
  trainingButton_->setChecked(controller_->mode() == ConsoleMode::Training);
}

void PerceptionPage::filterSuites()
{
  const QString query = suiteFilter_->text().trimmed();
  bool matches = false;
  for (int row = 0; row < suiteList_->count(); ++row)
  {
    auto* item = suiteList_->item(row);
    const QString id = item->data(SuiteIdRole).toString();
    const bool match = !id.isEmpty() && (id.contains(query, Qt::CaseInsensitive) ||
                                         item->text().contains(query, Qt::CaseInsensitive));
    item->setHidden(!query.isEmpty() && !match);
    matches = matches || match;
  }
  suiteFilterEmpty_->setVisible(!query.isEmpty() && !matches);
}

void PerceptionPage::syncSuiteList(bool force)
{
  const bool training = controller_->isTraining();
  if (showsVehicleSuites())
  {
    const QSignalBlocker blocker(suiteList_);
    suiteListSignature_.clear();
    // 切换预览时保留原列表项，避免双击回调销毁正在发信号的条目。
    const bool rebuild = force || suiteList_->count() != previewSuites_.size() ||
        (suiteList_->count() && !suiteList_->item(0)->data(SuiteFolderRole).isValid());
    if (rebuild) suiteList_->clear();
    int row = 0;
    for (const auto& suite : previewSuites_)
    {
      QString detail = QStringLiteral("%1 · v%2 · %3").arg(suite.name).arg(suite.version)
                           .arg(kindLabel(suite.suiteKind));
      if (isPreviewing() && preview_.config.suite.sourceName == suite.sourceName)
        detail.prepend(QStringLiteral("预览中 · "));
      auto* item = rebuild ? new QListWidgetItem(suiteList_) : suiteList_->item(row);
      ++row;
      item->setText(suite.sourceName + QLatin1Char('\n') + detail);
      item->setData(SuiteIdRole, suite.id);
      item->setData(SuiteVersionRole, suite.version);
      item->setData(SuiteFolderRole, suite.sourceName);
      item->setToolTip(suite.description);
      if (rebuild && suite.sourceName == previewDirectory_)
        suiteList_->setCurrentItem(item);
    }
    suiteStatus_->setText(previewSuites_.isEmpty() ? previewStatus_ : QString());
    suiteStatus_->setVisible(!suiteStatus_->text().isEmpty());
    filterSuites();
    updateTrainingLocationLabel();
    return;
  }
  suiteStatus_->hide();
  const bool trainingOnVehicle = training && trainingScope_ == FileScope::Vehicle;
  const QVector<SuiteInfo>& trainingSuites = trainingOnVehicle ? vehicleSuites_ : localSuites_;
  QStringList signature;
  signature << (training ? QStringLiteral("training:%1").arg(trainingOnVehicle
                                                                   ? QStringLiteral("vehicle")
                                                                   : QStringLiteral("local"))
                         : QStringLiteral("runtime"));
  if (training)
  {
    for (const SuiteInfo& suite : trainingSuites)
    {
      signature << QStringLiteral("%1:%2:%3:%4:%5")
                       .arg(suite.id)
                       .arg(suite.version)
                       .arg(suite.name)
                       .arg(suite.suiteKind)
                       .arg(suite.description);
    }
  }
  else
  {
    for (const SuiteInfo& suite : controller_->catalog().suites)
    {
      signature << QStringLiteral("%1:%2:%3").arg(suite.id).arg(suite.version).arg(suite.isTemplate);
    }
    for (const SuiteInfo& suite : controller_->catalog().templates)
    {
      signature << QStringLiteral("t:%1:%2").arg(suite.id).arg(suite.version);
    }
  }
  const SuiteInfo active = controller_->activeSuite();
  signature << QStringLiteral("active:%1:%2:%3")
                   .arg(active.id)
                   .arg(active.version)
                   .arg(controller_->isDraftDirty());
  const QString signatureText = signature.join(QLatin1Char('|'));
  if (!force && signatureText == suiteListSignature_)
  {
    return;
  }
  suiteListSignature_ = signatureText;

  QString previousId;
  quint32 previousVersion = 0;
  if (const QListWidgetItem* current = suiteList_->currentItem())
  {
    previousId = current->data(SuiteIdRole).toString();
    previousVersion = current->data(SuiteVersionRole).toUInt();
  }
  const QSignalBlocker blocker(suiteList_);
  suiteList_->clear();

  auto addHeader = [this](const QString& text) {
    QListWidgetItem* item = new QListWidgetItem(text);
    item->setFlags(Qt::NoItemFlags);
    item->setSizeHint(QSize(0, 26));
    suiteList_->addItem(item);
  };
  auto addSuite = [this, training, trainingOnVehicle](const SuiteInfo& info, bool stored,
                                                       bool unsaved) {
    const bool active = info.id == controller_->activeSuite().id &&
                        info.version == controller_->activeSuite().version;
    // 文件套件的列表名称就是 profiles/ 下的原始条目名（目录名）；profile.yaml 的
    // display_name 放在第二行，概览/属性栏仍以 YAML 字段为准回填。
    QString title = training && !info.sourceName.isEmpty() ? info.sourceName : info.name;
    if (active && controller_->mode() != ConsoleMode::FollowRuntime)
    {
      title = QStringLiteral("● ") + title;
    }
    QString detail = QStringLiteral("v%1 · %2").arg(info.version).arg(kindLabel(info.suiteKind));
    if (training && !info.sourceName.isEmpty() && !info.name.isEmpty() &&
        info.name != info.sourceName)
    {
      detail = QStringLiteral("%1 · %2").arg(info.name, detail);
    }
    if (stored && unsaved)
    {
      detail += QStringLiteral(" · 尚未保存");
    }
    else if (!unsaved && (info.isTemplate || training))
    {
      detail += info.isTemplate
                    ? QStringLiteral(" · 模板")
                    : (trainingOnVehicle ? QStringLiteral(" · 车体") : QStringLiteral(" · 本地"));
    }
    QListWidgetItem* item = new QListWidgetItem(title + QLatin1Char('\n') + detail);
    item->setData(SuiteIdRole, info.id);
    item->setData(SuiteVersionRole, info.version);
    item->setData(SuiteTemplateRole, info.isTemplate);
    item->setData(SuiteKindRole, info.suiteKind);
    item->setData(SuiteLocalRole, stored);
    item->setData(SuiteUnsavedRole, unsaved);
    item->setData(SuiteDescriptionRole, info.description);
    item->setToolTip(info.description.isEmpty() ? info.name : info.description);
    item->setSizeHint(QSize(0, 51));
    suiteList_->addItem(item);
  };

  if (training)
  {
    addHeader(trainingOnVehicle ? QStringLiteral("车体 · perception/profiles")
                                : QStringLiteral("本机 · perception/profiles"));
    QVector<SuiteInfo> display = trainingSuites;
    const SuiteInfo current = controller_->activeSuite();
    bool activeFound = false;
    for (const SuiteInfo& suite : display)
    {
      activeFound = activeFound || (suite.id == current.id && suite.version == current.version);
    }
    if (!current.id.isEmpty() && !activeFound)
    {
      SuiteInfo example = current;
      example.isTemplate = false;
      addSuite(example, false, true);
    }
    for (const SuiteInfo& suite : display)
    {
      addSuite(suite, true, false);
    }
    if (suiteList_->count() == 0)
    {
      addHeader(trainingOnVehicle ? QStringLiteral("车体 perception/profiles 下还没有套件")
                                  : QStringLiteral("本机 perception/profiles 下还没有套件"));
    }
  }
  else
  {
    QVector<SuiteInfo> runtime;
    for (const SuiteInfo& suite : controller_->catalog().suites)
    {
      if (!suite.isTemplate)
      {
        runtime.append(suite);
      }
    }
    if (!runtime.isEmpty())
    {
      addHeader(QStringLiteral("运行套件"));
      for (const SuiteInfo& suite : runtime)
      {
        addSuite(suite, false, false);
      }
    }
    if (!controller_->catalog().templates.isEmpty())
    {
      addHeader(QStringLiteral("模板"));
      for (const SuiteInfo& suite : controller_->catalog().templates)
      {
        SuiteInfo copy = suite;
        copy.isTemplate = true;
        addSuite(copy, false, false);
      }
    }
    if (suiteList_->count() == 0)
    {
      addHeader(controller_->linkState() == LinkState::Ready
                    ? QStringLiteral("正在读取套件列表…")
                    : QStringLiteral("连接感知服务后显示套件"));
    }
  }

  QListWidgetItem* choose = nullptr;
  QListWidgetItem* firstSelectable = nullptr;
  for (int i = 0; i < suiteList_->count(); ++i)
  {
    QListWidgetItem* item = suiteList_->item(i);
    if (item->data(SuiteIdRole).toString().isEmpty())
    {
      continue;
    }
    if (firstSelectable == nullptr)
    {
      firstSelectable = item;
    }
    if (item->data(SuiteIdRole).toString() == previousId &&
        item->data(SuiteVersionRole).toUInt() == previousVersion)
    {
      choose = item;
    }
    if (choose == nullptr && item->data(SuiteIdRole).toString() == active.id &&
        item->data(SuiteVersionRole).toUInt() == active.version)
    {
      choose = item;
    }
  }
  if (choose == nullptr)
  {
    choose = firstSelectable;
  }
  if (choose != nullptr)
  {
    suiteList_->setCurrentItem(choose);
  }
  filterSuites();
  updateTrainingLocationLabel();
}

void PerceptionPage::syncOverview()
{
  const PerceptionConfig& config = currentConfig();
  const bool hasConfig = hasCurrentConfig();
  const bool editable = configEditable();
  propertyModeLabel_->setText(isPreviewing() ? QStringLiteral("只读预览")
      : controller_->isTraining() ? QStringLiteral("离线训练")
      : controller_->mode() == ConsoleMode::Edit ? QStringLiteral("编辑套件") : QStringLiteral("跟随运行"));
  suiteDescEdit_->setPlaceholderText(isPreviewing() && hasConfig ? QStringLiteral("未配置") : QString());
  {
    const QSignalBlocker nameBlocker(suiteNameEdit_);
    const QSignalBlocker descBlocker(suiteDescEdit_);
    suiteNameEdit_->setEnabled((editable || isPreviewing()) && hasConfig);
    suiteNameEdit_->setReadOnly(isPreviewing());
    suiteDescEdit_->setEnabled((editable || isPreviewing()) && hasConfig);
    suiteDescEdit_->setReadOnly(isPreviewing());
    const QString wantedName = !hasConfig ? QString() :
        (isPreviewing() && !preview_.metadata.contains("display_name") &&
         !preview_.metadata.contains("name") ? QStringLiteral("未配置") : config.suite.name);
    const QString wantedDescription = hasConfig ? config.suite.description : QString();
    // 只在内容变化时回填，避免正在输入说明时 setPlainText 把光标移回开头。
    if (suiteNameEdit_->text() != wantedName)
    {
      suiteNameEdit_->setText(wantedName);
    }
    if (suiteDescEdit_->toPlainText() != wantedDescription)
    {
      suiteDescEdit_->setPlainText(wantedDescription);
    }
  }
  suiteIdLabel_->setText(!hasConfig ? QStringLiteral("—") :
      isPreviewing() && !preview_.metadata.contains("profile_id") ? QStringLiteral("未配置") :
      config.suite.id);
  suiteVersionLabel_->setText(!hasConfig ? QStringLiteral("—") :
      isPreviewing() && !preview_.metadata.contains("version") ? QStringLiteral("未配置") :
      QStringLiteral("v%1").arg(config.suite.version));
  revisionLabel_->setText(hasConfig && !config.configRevision.isEmpty()
                              ? config.configRevision
                              : QStringLiteral("—"));

  if (isPreviewing())
  {
    modeStateLabel_->setText(hasConfig ? QStringLiteral("车体文件 · 只读预览，未应用到运行配置")
                                      : previewStatus_);
  }
  else if (controller_->mode() == ConsoleMode::FollowRuntime)
  {
    if (hasConfig)
    {
      modeStateLabel_->setText(QStringLiteral("跟随运行 · 只读三个运行节点共同确认的有效配置，不能在此模式修改。"));
    }
    else
    {
      modeStateLabel_->setText(QStringLiteral("等待完整有效配置：%1")
                                   .arg(controller_->effectiveReason().isEmpty()
                                            ? QStringLiteral("车端还未回显全部节点")
                                            : controller_->effectiveReason()));
    }
  }
  else if (controller_->mode() == ConsoleMode::Training)
  {
    modeStateLabel_->setText(controller_->isDraftDirty()
                                 ? QStringLiteral("离线训练 · 有未保存修改；保存时可选择车体文件或本机文件。")
                                 : QStringLiteral("离线训练 · 草稿与已保存的训练套件一致，不会应用运行配置。"));
  }
  else if (controller_->isDraftStale())
  {
    modeStateLabel_->setText(QStringLiteral("运行编辑已锁定：基线过时。请重新读取套件后再改。"));
  }
  else if (controller_->isWaitingForApply())
  {
    modeStateLabel_->setText(QStringLiteral("已提交，等待三个运行节点共同回显配置 revision %1；此期间不能继续编辑。")
                                 .arg(controller_->applyTargetRevision()));
  }
  else if (controller_->isDraftDirty())
  {
    modeStateLabel_->setText(QStringLiteral("运行编辑 · 有未提交修改；提交仍需车辆保持空闲。"));
  }
  else
  {
    modeStateLabel_->setText(QStringLiteral("运行编辑 · 草稿与基线一致。"));
  }

  if (!hasConfig)
  {
    summaryLabel_->setText(QStringLiteral("没有可显示的配置。"));
  }
  else
  {
    int groupCount = 0;
    int decelCount = 0;
    int stopCount = 0;
    for (const DirectionSpec& direction : config.directions)
    {
      groupCount += direction.groups.size();
      for (const RegionGroupSpec& group : direction.groups)
      {
        decelCount += group.decelBoxes.size();
        stopCount += group.stopBoxes.size();
      }
    }
    summaryLabel_->setText(QStringLiteral("%1 路雷达 · %2 个方向 / %3 个区域组 · %4 个减速框 / %5 个停车框 · 路线%6")
                               .arg(config.sensors.size())
                               .arg(config.directions.size())
                               .arg(groupCount)
                               .arg(decelCount)
                               .arg(stopCount)
                               .arg(isPreviewing() && !preview_.evaluator.contains("enabled") ? QStringLiteral("未配置")
                                   : config.route.enabled ? QStringLiteral("启用")
                                                        : QStringLiteral("停用")));
  }
}

void PerceptionPage::syncWarnings()
{
  if (isPreviewing())
  {
    warningsLabel_->setText(previewWarning_);
    warningsLabel_->setVisible(!previewWarning_.isEmpty());
    return;
  }
  const bool hasConfig = hasCurrentConfig();
  if (!hasConfig)
  {
    warningsLabel_->setVisible(false);
    return;
  }
  const PerceptionConfig& config = currentConfig();
  const QString blocking = validateConfig(config);
  const QStringList warnings = configWarnings(config);
  bool alert = false;
  QString text;
  if (!blocking.isEmpty())
  {
    alert = true;
    text = QStringLiteral("阻断问题：") + blocking;
  }
  else if (!warnings.isEmpty())
  {
    text = QStringLiteral("提醒（不阻断保存/提交）：\n") + warnings.join(QLatin1Char('\n'));
  }
  else if (controller_->mode() == ConsoleMode::FollowRuntime)
  {
    text = QStringLiteral("当前有效配置已通过本地一致性检查。");
  }
  else
  {
    text = controller_->isTraining()
               ? QStringLiteral("训练草稿已通过本地校验；不会应用运行配置。")
               : QStringLiteral("本地校验通过；最终仍由车端原服务校验。");
  }
  warningsLabel_->setText(text);
  warningsLabel_->setVisible(true);
  warningsLabel_->setProperty("alert", alert);
  refreshStyle(warningsLabel_);
}

void PerceptionPage::syncSceneConfig()
{
  if (!hasLastMode_ || lastMode_ != controller_->mode())
  {
    hasLastMode_ = true;
    lastMode_ = controller_->mode();
    scene_->resetView();
  }
  if (isPreviewing() && !preview_.protectionEnabled)
  {
    PerceptionConfig visible = currentConfig();
    visible.directions.clear();
    scene_->setConfig(visible);
    return;
  }
  scene_->setConfig(currentConfig());
}

void PerceptionPage::syncSensors()
{
  const PerceptionConfig& config = currentConfig();
  const bool hasConfig = hasCurrentConfig();
  const bool editable = configEditable() && hasConfig;
  sensorTable_->setVisible(!isPreviewing() || !config.sensors.isEmpty());
  sensorTable_->clearContents();
  sensorTable_->setRowCount(0);
  if (!hasConfig)
  {
    sensorHint_->setText(QStringLiteral("等待完整配置后显示雷达。"));
  }
  else if (isPreviewing())
    sensorHint_->setText(preview_.filter.isEmpty() ? QStringLiteral("未配置雷达过滤")
                        : QStringLiteral("文件内 %1 路雷达").arg(config.sensors.size()));
  else
    sensorHint_->setText(QStringLiteral("%1 路雷达。输入话题与坐标系由车端快照提供，这里只读显示。")
                           .arg(config.sensors.size()));
  sensorTable_->setRowCount(hasConfig ? config.sensors.size() : 0);
  for (int row = 0; row < sensorTable_->rowCount(); ++row)
  {
    const SensorSpec& sensor = config.sensors.at(row);
    const QString label = sensor.label.trimmed();
    const bool showLabel = !label.isEmpty() && label.compare(sensor.id, Qt::CaseInsensitive) != 0;
    auto* name = new QTableWidgetItem(showLabel
        ? QStringLiteral("%1\n%2").arg(label, sensor.id) : sensor.id);
    const int lines = showLabel ? 2 : 1;
    sensorTable_->setRowHeight(row, qMax(30, lines * sensorTable_->fontMetrics().lineSpacing() + 10));
    name->setToolTip(QStringLiteral("输入：%1\n输出：%2")
                         .arg(sensor.inputTopic.isEmpty() ? QStringLiteral("—") : sensor.inputTopic,
                              sensor.outputTopic.isEmpty() ? QStringLiteral("—")
                                                           : sensor.outputTopic));
    name->setFlags(Qt::ItemIsEnabled);
    sensorTable_->setItem(row, 0, name);
    if (isPreviewing())
    {
      for (int col = 1; col <= 2; ++col)
      {
        const QString suffix = sensor.id + (col == 1 ? ".enabled" : ".fusion_enabled");
        const QString key = preview_.filter.contains("multiline." + suffix)
                                ? "multiline." + suffix : "single_line." + suffix;
        const bool hasValue = preview_.filter.contains(key);
        const bool on = col == 1 ? sensor.enabled : sensor.fusionEnabled;
        auto* value = new QTableWidgetItem(!hasValue ? QStringLiteral("未配置") :
                                           on ? QStringLiteral("开启") : QStringLiteral("关闭"));

        value->setTextAlignment(Qt::AlignCenter);
        value->setFlags(Qt::ItemIsEnabled);
        sensorTable_->setItem(row, col, value);
      }
      continue;
    }
    QCheckBox* enabled = new QCheckBox();
    enabled->setChecked(sensor.enabled);
    enabled->setEnabled(editable);
    enabled->setToolTip(QStringLiteral("传感器启用状态"));
    QCheckBox* fusion = new QCheckBox();
    fusion->setChecked(sensor.fusionEnabled);
    fusion->setEnabled(editable);
    fusion->setToolTip(QStringLiteral("融合开关"));
    sensorTable_->setCellWidget(row, 1, enabled);
    sensorTable_->setCellWidget(row, 2, fusion);
    connect(enabled, &QCheckBox::toggled, this,
            [this, row](bool checked) { onSensorToggled(row, 1, checked); });
    connect(fusion, &QCheckBox::toggled, this,
            [this, row](bool checked) { onSensorToggled(row, 2, checked); });
  }
  sensorTable_->ensurePolished();
  auto* header = sensorTable_->horizontalHeader();
  sensorTable_->setFixedHeight(header->sizeHint().height() + sensorTable_->verticalHeader()->length() +
                               2 * sensorTable_->frameWidth());
}

void PerceptionPage::syncProtection()
{
  const PerceptionConfig& config = currentConfig();
  const bool hasConfig = hasCurrentConfig();
  const bool editable = configEditable() && hasConfig;
  QString wantedDirection = directionCombo_->currentData().toString();
  QString wantedGroup = groupCombo_->currentData().toString();
  {
    const QSignalBlocker directionBlocker(directionCombo_);
    const QSignalBlocker groupBlocker(groupCombo_);
    directionCombo_->clear();
    for (const DirectionSpec& direction : config.directions)
    {
      directionCombo_->addItem(QStringLiteral("%1  ·  %2").arg(direction.label, direction.id),
                               direction.id);
    }
    int directionIndex = directionCombo_->findData(wantedDirection);
    if (directionIndex < 0)
    {
      directionIndex = directionCombo_->count() > 0 ? 0 : -1;
    }
    directionCombo_->setCurrentIndex(directionIndex);

    groupCombo_->clear();
    const DirectionSpec* direction =
        directionIndex >= 0 && directionIndex < config.directions.size()
            ? &config.directions.at(directionIndex)
            : nullptr;
    if (direction != nullptr)
    {
      for (const RegionGroupSpec& group : direction->groups)
      {
        groupCombo_->addItem(QStringLiteral("%1%2")
                                 .arg(group.enabled ? QString() : QStringLiteral("[禁用] "),
                                      group.id),
                             group.id);
      }
    }
    int groupIndex = groupCombo_->findData(wantedGroup);
    if (groupIndex < 0)
    {
      groupIndex = groupCombo_->count() > 0 ? 0 : -1;
    }
    groupCombo_->setCurrentIndex(groupIndex);
  }
  syncPreviewDirection();
  directionCombo_->setEnabled(directionCombo_->count() > 0);
  syncSegments(directionsBar_, directionCombo_);
  groupCombo_->setEnabled(groupCombo_->count() > 0);

  const DirectionSpec* direction = nullptr;
  const RegionGroupSpec* group = nullptr;
  const int directionIndex = directionCombo_->currentIndex();
  if (directionIndex >= 0 && directionIndex < config.directions.size())
  {
    direction = &config.directions.at(directionIndex);
    const int groupIndex = groupCombo_->currentIndex();
    if (groupIndex >= 0 && groupIndex < direction->groups.size())
    {
      group = &direction->groups.at(groupIndex);
    }
  }
  if (group == nullptr)
  {
    groupEnabledCheck_->setChecked(false);
    groupEnabledCheck_->setEnabled(false);
    const QSignalBlocker sourceBlocker(sourceCombo_);
    sourceCombo_->clear();
    sourceCombo_->setEnabled(false);
    boxEditor_->setReadOnly(true);
    boxEditor_->setBoxes(QVector<BoxSpec>(), QVector<BoxSpec>());
    scene_->setSelection(QString(), QString());
    return;
  }

  {
    const QSignalBlocker enabledBlocker(groupEnabledCheck_);
    const QSignalBlocker sourceBlocker(sourceCombo_);
    groupEnabledCheck_->setChecked(group->enabled);
    groupEnabledCheck_->setEnabled(editable);
    sourceCombo_->clear();
    sourceCombo_->addItem(QStringLiteral("融合  ·  fused"), QStringLiteral("fused"));
    for (const SensorSpec& sensor : config.sensors)
    {
      sourceCombo_->addItem(QStringLiteral("%1  ·  %2").arg(sensor.label, sensor.id), sensor.id);
    }
    int sourceIndex = sourceCombo_->findData(group->cloudSource);
    if (sourceIndex < 0)
    {
      sourceCombo_->addItem(isPreviewing() ? group->cloudSource :
                                QStringLiteral("未配置来源  ·  %1").arg(group->cloudSource),
                            group->cloudSource);
      sourceIndex = sourceCombo_->count() - 1;
    }
    sourceCombo_->setCurrentIndex(sourceIndex);
    sourceCombo_->setEnabled(editable);
  }
  boxEditor_->setReadOnly(!editable);
  boxEditor_->setBoxes(group->decelBoxes, group->stopBoxes);
  scene_->setSelection(direction->id, group->id);
}

void PerceptionPage::syncRoute()
{
  const PerceptionConfig& config = currentConfig();
  const bool hasConfig = hasCurrentConfig();
  const bool editable = configEditable() && hasConfig;
  {
    const QSignalBlocker enabledBlocker(routeEnabledCheck_);
    const QSignalBlocker startBlocker(routeStartSpin_);
    const QSignalBlocker zoneBlocker(routeZoneCombo_);
    routeEnabledCheck_->setChecked(config.route.enabled);
    routeEnabledCheck_->setEnabled(editable);
    routeStartSpin_->setValue(config.route.startOffset);
    routeStartSpin_->setEnabled(editable);
    if (routeZoneCombo_->currentIndex() < 0)
    {
      routeZoneCombo_->setCurrentIndex(0);
    }
    routeZoneCombo_->setEnabled(hasConfig);
  }
  syncSegments(routeZonesBar_, routeZoneCombo_);
  const bool decel = routeZoneCombo_->currentIndex() == 1;
  const RouteZoneSpec& zone = decel ? config.route.decelZone : config.route.stopZone;
  {
    const QSignalBlocker zoneEnabledBlocker(routeZoneEnabledCheck_);
    const QSignalBlocker zoneSourceBlocker(routeSourceCombo_);
    routeZoneEnabledCheck_->setChecked(zone.enabled);
    routeZoneEnabledCheck_->setEnabled(editable);
    routeSourceCombo_->clear();
    routeSourceCombo_->addItem(QStringLiteral("融合  ·  fused"), QStringLiteral("fused"));
    for (const SensorSpec& sensor : config.sensors)
    {
      routeSourceCombo_->addItem(QStringLiteral("%1  ·  %2").arg(sensor.label, sensor.id),
                                 sensor.id);
    }
    int sourceIndex = routeSourceCombo_->findData(zone.cloudSource);
    if (sourceIndex < 0)
    {
      routeSourceCombo_->addItem(QStringLiteral("未配置来源  ·  %1").arg(zone.cloudSource),
                                 zone.cloudSource);
      sourceIndex = routeSourceCombo_->count() - 1;
    }
    routeSourceCombo_->setCurrentIndex(sourceIndex);
    routeSourceCombo_->setEnabled(editable);
  }
  routeBoxEditor_->setReadOnly(!editable);
  routeBoxEditor_->setBoxes(zone.boxes, QVector<BoxSpec>());
  syncPreviewRoute();
}

void PerceptionPage::syncActions()
{
  const ConsoleMode mode = controller_->mode();
  const bool training = mode == ConsoleMode::Training;
  const bool edit = mode == ConsoleMode::Edit;
  const bool editable = configEditable() && !training;
  const bool waiting = controller_->isWaitingForApply() || controller_->isWaitingForSave() ||
                       controller_->isWaitingForDelete();
  applyButton_->setVisible(edit);
  discardButton_->setVisible(edit || training);
  saveButton_->setVisible(edit || training);
  saveAsButton_->setVisible(edit || training);
  deleteButton_->setVisible(edit || training);

  if (edit)
  {
    applyButton_->setText(QStringLiteral("应用配置"));
    applyButton_->setEnabled(controller_->canApplyDraft());
    QString why;
    if (controller_->isDraftStale())
    {
      why = QStringLiteral("基线已过时，请重新读取套件");
    }
    else if (controller_->isWaitingForApply())
    {
      why = QStringLiteral("等待三节点确认，不能重复提交");
    }
    else if (!controller_->isDraftDirty())
    {
      why = QStringLiteral("草稿与基线一致");
    }
    else if (!validateConfig(controller_->draftConfig()).isEmpty())
    {
      why = validateConfig(controller_->draftConfig());
    }
    else if (!controller_->canEditRuntime())
    {
      why = QStringLiteral("需要新鲜的空闲车辆状态与车端写入能力");
    }
    applyButton_->setToolTip(why);
    discardButton_->setText(controller_->isDraftStale() ? QStringLiteral("重新读取基线")
                                                         : QStringLiteral("放弃修改"));
    discardButton_->setEnabled(!waiting &&
                               (controller_->isDraftDirty() || controller_->isDraftStale()));
    discardButton_->setToolTip(controller_->isDraftStale()
                                  ? QStringLiteral("重新从车端读取当前套件，替换过时草稿")
                                  : QStringLiteral("把草稿恢复为读取时的基线"));
    saveButton_->setText(QStringLiteral("保存套件"));
    saveButton_->setEnabled(editable && !waiting && controller_->canEditRuntime() &&
                            !controller_->isDraftStale() &&
                            validateConfig(controller_->draftConfig()).isEmpty());
    saveButton_->setToolTip(saveButton_->isEnabled()
                                ? QStringLiteral("把当前草稿保存成新版本；不改变运行配置")
                                : QStringLiteral("保存需要未锁定的编辑基线、车辆空闲及有效配置"));
    saveAsButton_->setEnabled(editable && !waiting && !controller_->isDraftStale() &&
                              validateConfig(controller_->draftConfig()).isEmpty());
    saveAsButton_->setToolTip(QStringLiteral("另存为独立套件或模板；不会覆盖原套件"));
    deleteButton_->setEnabled(editable && !waiting && controller_->canEditRuntime() &&
                              !controller_->baselineConfig().suite.isTemplate);
    deleteButton_->setToolTip(QStringLiteral("删除当前套件会同时清除引用它的路线映射"));
  }
  else if (training)
  {
    discardButton_->setText(QStringLiteral("放弃修改"));
    discardButton_->setEnabled(controller_->isDraftDirty());
    saveButton_->setText(QStringLiteral("保存套件"));
    saveButton_->setEnabled(!controller_->draftConfig().suite.id.isEmpty());
    saveButton_->setToolTip(
        QStringLiteral("把属性栏修改写回 perception/profiles 下对应的四份 YAML；不应用运行配置"));
    saveAsButton_->setEnabled(!controller_->draftConfig().suite.id.isEmpty());
    saveAsButton_->setToolTip(
        QStringLiteral("把当前草稿另存为 perception/profiles 下的新套件目录"));
    bool local = false;
    if (const QListWidgetItem* item = suiteList_->currentItem())
    {
      local = item->data(SuiteLocalRole).toBool();
    }
    deleteButton_->setEnabled(local);
    const QString location = trainingScope_ == FileScope::Vehicle ? QStringLiteral("车体")
                                                                   : QStringLiteral("本机");
    deleteButton_->setToolTip(local ? QStringLiteral("删除所选套件在 perception/profiles 下的整个目录（%1）").arg(location)
                                    : QStringLiteral("示例草稿尚未落盘，没有可删除的套件目录"));
  }

  if (showsVehicleSuites())
  {
    useSuiteButton_->setText(QStringLiteral("加载所选套件"));
    useSuiteButton_->setEnabled(fileReady_ && !selectedSuite().sourceName.isEmpty());
  }
  else if (training)
  {
    useSuiteButton_->setText(QStringLiteral("载入所选套件"));
    useSuiteButton_->setEnabled(!selectedSuite().id.isEmpty());
  }
  else
  {
    useSuiteButton_->setText(QStringLiteral("加载并编辑"));
    useSuiteButton_->setEnabled(!selectedSuite().id.isEmpty());
  }
}

void PerceptionPage::showNoticeMessage(const QString& level, const QString& text)
{
  if (messageLabel_ == nullptr)
  {
    return;
  }
  QString color = QStringLiteral("#c4d7e6");
  if (level == QStringLiteral("warn"))
  {
    color = QStringLiteral("#ffdb9d");
  }
  else if (level == QStringLiteral("error"))
  {
    color = QStringLiteral("#ffb4ad");
  }
  messageLabel_->setStyleSheet(QStringLiteral("color: %1;").arg(color));
  messageLabel_->setText(text);
}

void PerceptionPage::showBundleResult(BundleOperation operation, bool success,
                                      const QString& message)
{
  showNoticeMessage(success ? QStringLiteral("info") : QStringLiteral("error"), message);

  const QString action =
      operation == BundleOperation::Import ? QStringLiteral("导入") : QStringLiteral("导出");
  const QString title = QStringLiteral("感知配置包%1%2")
                            .arg(action, success ? QStringLiteral("成功") : QStringLiteral("失败"));
  QMessageBox box(success ? QMessageBox::Information : QMessageBox::Critical,
                  title, QString(), QMessageBox::Ok, this);
  box.setObjectName(QStringLiteral("percBundleResult"));
  box.setTextFormat(Qt::PlainText);
  box.setText(message);
  box.setTextInteractionFlags(Qt::TextSelectableByMouse | Qt::TextSelectableByKeyboard);
  const QIcon icon(success ? QStringLiteral(":/icons/ant-message-success.svg")
                           : QStringLiteral(":/icons/ant-message-error.svg"));
  const int iconSize = box.style()->pixelMetric(QStyle::PM_MessageBoxIconSize, nullptr, &box);
  const QPixmap pixmap = icon.pixmap(iconSize, iconSize);
  if (!pixmap.isNull())
  {
    box.setIconPixmap(pixmap);
  }
  box.button(QMessageBox::Ok)->setText(QStringLiteral("确定"));
  box.exec();
}

bool PerceptionPage::confirmAbandon()
{
  if (!controller_->isDraftDirty())
  {
    return true;
  }
  const QMessageBox::StandardButton answer =
      QMessageBox::question(this, QStringLiteral("放弃未保存修改"),
                            QStringLiteral("当前有未保存的草稿修改。继续会丢弃这些修改，是否继续？"),
                            QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
  return answer == QMessageBox::Yes;
}

bool PerceptionPage::confirmWarnings(const PerceptionConfig& config)
{
  const QStringList warnings = configWarnings(config);
  if (warnings.isEmpty())
  {
    return true;
  }
  QMessageBox box(this);
  box.setIcon(QMessageBox::Question);
  box.setWindowTitle(QStringLiteral("确认非阻断提醒"));
  box.setText(QStringLiteral("这份配置有需要确认的布局提醒，仍可继续保存或提交。"));
  box.setInformativeText(warnings.join(QLatin1Char('\n')));
  QPushButton* proceed = box.addButton(QStringLiteral("仍然继续"), QMessageBox::AcceptRole);
  box.addButton(QStringLiteral("返回修改"), QMessageBox::RejectRole);
  box.setDefaultButton(qobject_cast<QPushButton*>(box.buttons().last()));
  box.exec();
  return box.clickedButton() == proceed;
}

PerceptionProfileStore PerceptionPage::profileStoreFor(FileScope scope) const
{
  if (scope == FileScope::Vehicle)
  {
    return PerceptionProfileStore(vehicleFs_, bundleVehicleRequestRoot());
  }
  return PerceptionProfileStore(&localProfileFs_, localPerceptionRoot());
}

void PerceptionPage::updateTrainingLocationLabel()
{
  if (localPathLabel_ == nullptr)
  {
    return;
  }
  if (showsVehicleSuites())
  {
    QString path = bundleVehicleDisplayRoot() + QStringLiteral("/profiles");
    if (isPreviewing() && !previewDirectory_.isEmpty())
    {
      path += QLatin1Char('/') + previewDirectory_;
    }
    localPathLabel_->setText(QStringLiteral("车体 · ") + path);
    localPathLabel_->setToolTip(path);
    return;
  }
  if (trainingScope_ == FileScope::Vehicle)
  {
    localPathLabel_->setText(
        QStringLiteral("车体 · %1/profiles").arg(bundleVehicleDisplayRoot()));
    localPathLabel_->setToolTip(
        QStringLiteral("车体文件 %1/profiles（相对网关 fs_root；网关上报绝对路径时以绝对路径为准）")
            .arg(bundleVehicleRequestRoot()));
  }
  else
  {
    const QString localProfiles =
        QDir(localPerceptionRoot()).filePath(QStringLiteral("profiles"));
    localPathLabel_->setText(QStringLiteral("本机 · %1").arg(localProfiles));
    localPathLabel_->setToolTip(localProfiles);
  }
}

bool PerceptionPage::vehicleTrainingFileReady(const QString& action)
{
  if (vehicleFs_ != nullptr && vehicleLinked_)
  {
    return true;
  }
  showNoticeMessage(QStringLiteral("warn"),
                    QStringLiteral("未连接车体：%1需要连接车体后使用车体文件。").arg(action));
  return false;
}

bool PerceptionPage::chooseFileLocation(FileScope defaultScope, FileScope* chosen,
                                        const QString& title, const QString& purpose,
                                        const QString& localPurpose)
{
  FileScope picked = defaultScope;
  if (fileLocationChooser_)
  {
    if (!fileLocationChooser_(defaultScope, &picked))
    {
      return false;
    }
  }
  else
  {
    QMessageBox box(this);
    box.setIcon(QMessageBox::Question);
    box.setWindowTitle(title);
    box.setText(QStringLiteral("请选择文件位置："));
    if (purpose.isEmpty())
    {
      box.setInformativeText(QStringLiteral(
          "车体文件 = 读写车体上的训练套件文件（需要已连接车体）；\n"
          "本机文件 = 读写本机上的训练套件文件。"));
    }
    else
    {
      box.setInformativeText(QStringLiteral("车体文件 = 操作车体上的%1（需要已连接车体）；\n"
                                            "本机文件 = 操作本机上的%2。")
                                 .arg(purpose,
                                      localPurpose.isEmpty() ? purpose : localPurpose));
    }
    QPushButton* vehicleButton = box.addButton(QStringLiteral("车体文件"), QMessageBox::AcceptRole);
    QPushButton* localButton = box.addButton(QStringLiteral("本机文件"), QMessageBox::AcceptRole);
    box.addButton(QStringLiteral("取消"), QMessageBox::RejectRole);
    box.setDefaultButton(defaultScope == FileScope::Vehicle ? vehicleButton : localButton);
    box.exec();
    if (box.clickedButton() == vehicleButton)
    {
      picked = FileScope::Vehicle;
    }
    else if (box.clickedButton() == localButton)
    {
      picked = FileScope::Local;
    }
    else
    {
      return false;
    }
  }
  preferredFileScope_ = picked;
  if (chosen != nullptr)
  {
    *chosen = picked;
  }
  return true;
}

void PerceptionPage::setVehiclePerceptionConfigPath(const QString& path)
{
  const QString old = bundleVehicleRequestRoot();
  vehiclePerceptionConfigPath_ = QDir::fromNativeSeparators(path.trimmed());
  syncWeatherFileScope();
  if (showsVehicleSuites() && old != bundleVehicleRequestRoot())
  {
    previewDirectory_.clear();
    refreshVehicleSuites();
  }
}

void PerceptionPage::setLocalPerceptionConfigPath(const QString& path)
{
  localPerceptionConfigPath_ = QDir::fromNativeSeparators(path.trimmed());
  syncWeatherFileScope();
}

void PerceptionPage::setBundlePathChooser(BundlePathChooser chooser)
{
  bundlePathChooser_ = chooser;
}

void PerceptionPage::setBundleVehiclePathChooser(BundleVehiclePathChooser chooser)
{
  bundleVehiclePathChooser_ = chooser;
}

void PerceptionPage::setBundleLocalDirectoryChooser(BundleLocalDirectoryChooser chooser)
{
  bundleLocalDirectoryChooser_ = chooser;
}

void PerceptionPage::setPerceptionConfigRootsForTesting(const QString& localRoot,
                                                        const QString& vehicleRequestRoot)
{
  localBundleRootOverride_ = QDir::fromNativeSeparators(localRoot.trimmed());
  const QString old = bundleVehicleRequestRoot();
  vehicleBundleRequestRootOverride_ = QDir::fromNativeSeparators(vehicleRequestRoot.trimmed());
  syncWeatherFileScope();
  if (showsVehicleSuites() && old != bundleVehicleRequestRoot())
  {
    previewDirectory_.clear();
    refreshVehicleSuites();
  }
}

QString PerceptionPage::bundleLocalRoot() const
{
  if (!localBundleRootOverride_.isEmpty())
  {
    return localBundleRootOverride_;
  }
  const QString configured = localPerceptionConfigPath_.trimmed();
  if (!configured.isEmpty())
  {
    QString expanded = QDir::fromNativeSeparators(configured);
    if (expanded.startsWith(QStringLiteral("~/")))
    {
      expanded = QDir::homePath() + expanded.mid(1);
    }
    if (!QDir::isAbsolutePath(expanded))
    {
      expanded = QDir(QDir::homePath()).filePath(expanded);
    }
    const QString parent = parentDirectoryOf(expanded);
    if (!parent.isEmpty())
    {
      return parent;
    }
  }
  return tool::defaultLocalPerceptionConfigDirectory();
}

QString PerceptionPage::localPerceptionRoot() const
{
  if (!localBundleRootOverride_.isEmpty())
  {
    return localBundleRootOverride_;
  }
  QSettings settings;
  // 最近成功导入的本机配置包就是套件库的数据源。旧版本只记录了导入目标
  // lastLocalBundleDirectory，因此没有新键时用它做一次迁移回退。
  for (const QString& key : {kTrainingLocalRootKey, kBundleLocalDirectoryKey})
  {
    const QString remembered = settings.value(key).toString().trimmed();
    if (remembered.isEmpty())
    {
      continue;
    }
    const QString cleaned = QDir::cleanPath(QDir::fromNativeSeparators(remembered));
    const QDir directory(cleaned);
    if (directory.exists() &&
        (directory.exists(QStringLiteral("runtime.yaml")) ||
         directory.exists(QStringLiteral("profiles"))))
    {
      return cleaned;
    }
  }
  return bundleLocalRoot();
}

QString PerceptionPage::localRuntimeConfigPath() const
{
  return QDir(localPerceptionRoot()).filePath(QStringLiteral("runtime.yaml"));
}

QString PerceptionPage::bundleVehicleRequestRoot() const
{
  if (!vehicleBundleRequestRootOverride_.isEmpty())
  {
    return vehicleBundleRequestRootOverride_;
  }
  const QString configured = vehiclePerceptionConfigPath_;
  if (!configured.isEmpty() && !configured.startsWith(QLatin1Char('~')))
  {
    const QString parent = parentDirectoryOf(configured);
    if (!parent.isEmpty())
    {
      return parent;
    }
  }
  return tool::defaultVehiclePerceptionRequestDirectory();
}

QString PerceptionPage::bundleVehicleDisplayRoot() const
{
  const QString root = bundleVehicleRequestRoot();
  if (tool::isVehiclePerceptionAbsolutePath(root))
  {
    return root;
  }
  return QStringLiteral("~/work/") + root;
}

void PerceptionPage::setBundleBusy(bool busy)
{
  if (bundleBusy_ == busy)
  {
    return;
  }
  bundleBusy_ = busy;
  if (importConfigBundleButton_ != nullptr)
  {
    importConfigBundleButton_->setEnabled(!busy);
  }
  if (exportConfigBundleButton_ != nullptr)
  {
    exportConfigBundleButton_->setEnabled(!busy);
  }
  if (busy)
  {
    QApplication::setOverrideCursor(Qt::WaitCursor);
  }
  else
  {
    QApplication::restoreOverrideCursor();
  }
}

QString PerceptionPage::chooseBundleZipPath(const QString& title, bool save,
                                            const QString& suggested)
{
  if (bundlePathChooser_)
  {
    return bundlePathChooser_(title, save, suggested);
  }
  if (save)
  {
    return QFileDialog::getSaveFileName(this, title, suggested,
                                        QStringLiteral("感知配置包 (*.zip)"));
  }
  return QFileDialog::getOpenFileName(this, title, suggested,
                                      QStringLiteral("感知配置包 (*.zip)"));
}

QString PerceptionPage::chooseBundleImportPath(const QString& title,
                                               const QString& startDirectory)
{
  // 测试/嵌入调用方保持原有一个选择器：它可以直接返回 .zip 文件或文件夹路径。
  if (bundlePathChooser_)
  {
    return bundlePathChooser_(title, false, startDirectory);
  }

  // 原生「打开文件」对话框不能同时接受文件和文件夹，因此先明确选择来源类型，
  // 再弹出对应的 ZIP 文件框或目录框。取消其中任一步都不执行导入。
  QMessageBox box(this);
  box.setIcon(QMessageBox::Question);
  box.setWindowTitle(title);
  box.setText(QStringLiteral("请选择要导入的感知配置包来源："));
  box.setInformativeText(
      QStringLiteral("ZIP 压缩包：选择一个 .zip 文件；\n"
                     "文件夹：选择整个 perception 感知配置目录（或其父目录）。"));
  QPushButton* zipButton =
      box.addButton(QStringLiteral("选择 ZIP 压缩包"), QMessageBox::AcceptRole);
  QPushButton* folderButton =
      box.addButton(QStringLiteral("选择文件夹"), QMessageBox::AcceptRole);
  box.addButton(QStringLiteral("取消"), QMessageBox::RejectRole);
  box.setDefaultButton(zipButton);
  box.exec();
  if (box.clickedButton() == zipButton)
  {
    return QFileDialog::getOpenFileName(this, title, startDirectory,
                                        QStringLiteral("感知配置包 (*.zip)"));
  }
  if (box.clickedButton() == folderButton)
  {
    return QFileDialog::getExistingDirectory(this, title, startDirectory,
                                              QFileDialog::ShowDirsOnly |
                                                  QFileDialog::DontResolveSymlinks);
  }
  return {};
}

QString PerceptionPage::chooseBundleLocalDirectory(const QString& title,
                                                   const QString& startDirectory)
{
  if (bundleLocalDirectoryChooser_)
  {
    return bundleLocalDirectoryChooser_(title, startDirectory).trimmed();
  }
  return QFileDialog::getExistingDirectory(this, title, startDirectory,
                                            QFileDialog::ShowDirsOnly |
                                                QFileDialog::DontResolveSymlinks)
      .trimmed();
}

QString PerceptionPage::bundleLocalDirectoryStart() const
{
  QSettings settings;
  const QString remembered = settings.value(kBundleLocalDirectoryKey).toString();
  if (!remembered.isEmpty() && QDir(remembered).exists())
  {
    return remembered;
  }
  const QString configured = bundleLocalRoot();
  if (!configured.isEmpty() && QDir(configured).exists())
  {
    return configured;
  }
  return QDir::homePath();
}

bool PerceptionPage::exportPerceptionConfigBundle(FileScope scope, const QString& zipPath,
                                                  QString* error, const QString& localDirectory)
{
  const QString target = zipPath.trimmed();
  if (target.isEmpty())
  {
    if (error != nullptr) *error = QStringLiteral("未选择导出 zip 路径");
    return false;
  }
  view::IRemoteFs* fs = nullptr;
  QString root;
  view::LocalFs localFs;
  if (scope == FileScope::Vehicle)
  {
    if (vehicleFs_ == nullptr || !vehicleLinked_)
    {
      if (error != nullptr) *error = QStringLiteral("未连接车体，不能导出车体感知配置包");
      return false;
    }
    fs = vehicleFs_;
    root = bundleVehicleRequestRoot();
  }
  else
  {
    fs = &localFs;
    root = localDirectory.trimmed().isEmpty()
               ? localPerceptionRoot()
               : QDir::cleanPath(QDir::fromNativeSeparators(localDirectory.trimmed()));
  }
  QString vehicleTarget;
  if (scope == FileScope::Vehicle)
  {
    vehicleTarget = normalizeVehicleBundlePath(target);
    if (vehicleTarget.isEmpty())
    {
      if (error != nullptr) *error = QStringLiteral("车体保存路径无效：%1").arg(target);
      return false;
    }
  }

  QByteArray archive;
  QString zipError;
  if (!exportPerceptionConfigDirectory(fs, root, &archive, &zipError))
  {
    if (error != nullptr) *error = zipError;
    return false;
  }
  if (scope == FileScope::Vehicle)
  {
    QString writeError;
    if (!fs->writeAtomically(vehicleTarget, archive, QByteArray(), &writeError))
    {
      if (error != nullptr)
      {
        *error = QStringLiteral("写入车体感知配置包失败：%1（%2）")
                     .arg(vehicleTarget, writeError);
      }
      return false;
    }
    if (error != nullptr) error->clear();
    return true;
  }
  QSaveFile file(target);
  if (!file.open(QIODevice::WriteOnly))
  {
    if (error != nullptr)
    {
      *error = QStringLiteral("无法写入感知配置包：%1（%2）").arg(target, file.errorString());
    }
    return false;
  }
  if (file.write(archive) != archive.size() || !file.commit())
  {
    if (error != nullptr)
    {
      *error = QStringLiteral("写入感知配置包失败：%1（%2）").arg(target, file.errorString());
    }
    return false;
  }
  if (error != nullptr) error->clear();
  return true;
}

bool PerceptionPage::readPerceptionConfigBundleSource(FileScope scope, const QString& sourcePath,
                                                      QByteArray* archive, QString* error)
{
  const QString source = sourcePath.trimmed();
  if (archive == nullptr)
  {
    if (error != nullptr) *error = QStringLiteral("内部错误：未提供配置包缓冲区");
    return false;
  }
  archive->clear();
  if (source.isEmpty())
  {
    if (error != nullptr) *error = QStringLiteral("未选择要导入的配置包（ZIP 压缩包或文件夹）");
    return false;
  }
  if (scope == FileScope::Vehicle)
  {
    if (vehicleFs_ == nullptr || !vehicleLinked_)
    {
      if (error != nullptr) *error = QStringLiteral("未连接车体，不能导入车体感知配置包");
      return false;
    }
    const QString remotePath = normalizeVehicleBundlePath(source);
    if (remotePath.isEmpty())
    {
      if (error != nullptr) *error = QStringLiteral("车体配置包路径无效：%1").arg(source);
      return false;
    }
    view::FileEntry sourceInfo;
    if (vehicleFs_->stat(remotePath, &sourceInfo) && sourceInfo.isDirectory)
    {
      QString folderError;
      if (!exportPerceptionConfigDirectory(vehicleFs_, remotePath, archive, &folderError))
      {
        if (error != nullptr)
        {
          *error = QStringLiteral("无法读取车体感知配置文件夹：%1").arg(folderError);
        }
        return false;
      }
      return true;
    }
    QString readError;
    const QByteArray data = vehicleFs_->read(remotePath, &readError);
    if (!readError.isEmpty())
    {
      if (error != nullptr)
      {
        *error = QStringLiteral("无法读取车体压缩包：%1（%2）").arg(remotePath, readError);
      }
      return false;
    }
    if (data.size() > storage::kZipMaxArchiveBytes)
    {
      if (error != nullptr)
      {
        *error = QStringLiteral("压缩包过大（上限 256 MiB）：%1").arg(remotePath);
      }
      return false;
    }
    *archive = data;
    return true;
  }

  const QFileInfo localSource(source);
  if (localSource.isDir())
  {
    view::LocalFs localFs;
    QString folderError;
    const QString localRoot = QDir::cleanPath(localSource.absoluteFilePath());
    if (!exportPerceptionConfigDirectory(&localFs, localRoot, archive, &folderError))
    {
      if (error != nullptr)
      {
        *error = QStringLiteral("无法读取本机感知配置文件夹：%1").arg(folderError);
      }
      return false;
    }
    return true;
  }
  if (!localSource.exists())
  {
    if (error != nullptr)
    {
      *error = QStringLiteral("配置包不存在：%1").arg(QDir::toNativeSeparators(source));
    }
    return false;
  }
  QFile file(source);
  if (!file.open(QIODevice::ReadOnly))
  {
    if (error != nullptr)
    {
      *error = QStringLiteral("无法读取 zip 文件：%1（%2）").arg(source, file.errorString());
    }
    return false;
  }
  if (file.size() > storage::kZipMaxArchiveBytes)
  {
    if (error != nullptr) *error = QStringLiteral("压缩包过大（上限 256 MiB）：%1").arg(source);
    return false;
  }
  const QByteArray data = file.readAll();
  file.close();
  *archive = data;
  return true;
}

bool PerceptionPage::applyPerceptionConfigBundleArchive(FileScope scope, const QByteArray& archive,
                                                        QString* error,
                                                        const QString& localDirectory)
{
  view::IRemoteFs* fs = nullptr;
  QString root;
  view::LocalFs localFs;
  if (scope == FileScope::Vehicle)
  {
    if (vehicleFs_ == nullptr || !vehicleLinked_)
    {
      if (error != nullptr) *error = QStringLiteral("未连接车体，不能导入车体感知配置包");
      return false;
    }
    fs = vehicleFs_;
    root = bundleVehicleRequestRoot();
  }
  else
  {
    fs = &localFs;
    root = localDirectory.trimmed().isEmpty()
               ? localPerceptionRoot()
               : QDir::cleanPath(QDir::fromNativeSeparators(localDirectory.trimmed()));
  }
  if (!importPerceptionConfigDirectory(fs, root, archive, error))
  {
    return false;
  }
  if (scope == FileScope::Local)
  {
    // 导入成功的目标（可能是用户临时选的 Desktop/perception 等目录）就是接下来
    // 套件库要读取的配置包；只记录成功导入的目录，失败时保留原读取位置。
    QSettings().setValue(kTrainingLocalRootKey, root);
  }
  if (weatherFile().scope == scope) refreshWeatherFile();
  return true;
}

QString PerceptionPage::adoptLocalPerceptionConfigFolder(const QString& sourcePath,
                                                         QString* error)
{
  const QFileInfo sourceInfo(sourcePath.trimmed());
  view::LocalFs localFs;
  const QString absoluteSource =
      QDir::cleanPath(QDir::fromNativeSeparators(sourceInfo.absoluteFilePath()));
  const QString root = QDir::cleanPath(QDir::fromNativeSeparators(
      resolvePerceptionConfigDirectory(&localFs, absoluteSource)));
  if (!sourceInfo.isDir() || root.isEmpty() ||
      !QFileInfo(QDir(root).filePath(QStringLiteral("runtime.yaml"))).isFile())
  {
    if (error != nullptr)
    {
      *error = QStringLiteral("本机感知配置文件夹无效：%1")
                   .arg(QDir::toNativeSeparators(absoluteSource));
    }
    return {};
  }
  // 本机选中文件夹导入：只是把本机感知配置目录指向这个（已校验的）文件夹，
  // 不复制、不替换、不动该文件夹里的文件；~/work/... 默认目录完全不参与。
  QSettings settings;
  settings.setValue(kTrainingLocalRootKey, root);
  settings.setValue(kBundleLocalDirectoryKey, root);
  settings.setValue(kBundleSettingsDirectory, sourceInfo.absolutePath());
  syncWeatherFileScope();
  if (error != nullptr)
  {
    error->clear();
  }
  return root;
}

QString PerceptionPage::adoptLocalPerceptionConfigBundleSource(const QString& sourcePath,
                                                               const QByteArray& archive,
                                                               QString* error)
{
  const QFileInfo sourceInfo(sourcePath.trimmed());
  if (sourceInfo.isDir())
  {
    return adoptLocalPerceptionConfigFolder(sourcePath, error);
  }
  // 本机 ZIP 导入：把压缩包里的 perception 配置解压到压缩包同级的 perception
  // 目录，再直接采用这个文件夹；不再替换任何“当前本机感知配置目录”。
  const QString extractedRoot = QDir::cleanPath(QDir::fromNativeSeparators(
      sourceInfo.absoluteDir().filePath(QStringLiteral("perception"))));
  if (!extractPerceptionConfigDirectoryInPlace(extractedRoot, archive, error))
  {
    return {};
  }
  return adoptLocalPerceptionConfigFolder(extractedRoot, error);
}

bool PerceptionPage::importPerceptionConfigBundle(FileScope scope, const QString& sourcePath,
                                                  QString* error, const QString& localDirectory)
{
  QByteArray archive;
  if (!readPerceptionConfigBundleSource(scope, sourcePath, &archive, error))
  {
    return false;
  }
  if (scope == FileScope::Local)
  {
    if (adoptLocalPerceptionConfigBundleSource(sourcePath, archive, error).isEmpty())
    {
      return false;
    }
    refreshAfterConfigBundleImport(scope);
    return true;
  }
  if (!applyPerceptionConfigBundleArchive(scope, archive, error, localDirectory))
  {
    return false;
  }
  refreshAfterConfigBundleImport(scope);
  return true;
}

void PerceptionPage::onExportConfigBundleClicked()
{
  if (bundleBusy_)
  {
    return;
  }
  // 配置包默认读取车体上的感知配置目录；仍可在选择框中改用本机文件。
  FileScope scope = FileScope::Vehicle;
  if (!chooseFileLocation(FileScope::Vehicle, &scope,
                          QStringLiteral("导出感知配置包 — 选择来源"),
                          QStringLiteral("感知配置目录 %1")
                              .arg(tool::defaultVehiclePerceptionConfigDirectory()),
                          QStringLiteral("当前感知配置目录（直接选择 ZIP 保存位置）")))
  {
    return;
  }
  if (scope == FileScope::Vehicle && (vehicleFs_ == nullptr || !vehicleLinked_))
  {
    showBundleResult(BundleOperation::Export, false,
                     QStringLiteral("未连接车体：导出车体感知配置包需要先连接车体。"));
    return;
  }
  const QString stamp = QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmmss"));
  if (scope == FileScope::Vehicle)
  {
    if (!bundleVehiclePathChooser_)
    {
      showBundleResult(BundleOperation::Export, false,
                       QStringLiteral("车体文件浏览器不可用，无法选择车体保存位置。"));
      return;
    }
    const QString suggestedName = QStringLiteral("perception-%1.zip").arg(stamp);
    QString path =
        bundleVehiclePathChooser_(QStringLiteral("导出感知配置包 — 选择车体保存位置"), true,
                                  suggestedName)
            .trimmed();
    if (path.isEmpty())
    {
      return;
    }
    path = normalizeVehicleBundlePath(path);
    if (path.isEmpty())
    {
      showBundleResult(BundleOperation::Export, false,
                       QStringLiteral("车体保存路径无效。"));
      return;
    }
    if (!path.endsWith(QStringLiteral(".zip"), Qt::CaseInsensitive))
    {
      path += QStringLiteral(".zip");
    }
    view::FileEntry existing;
    if (vehicleFs_->stat(path, &existing))
    {
      if (existing.isDirectory)
      {
        showBundleResult(BundleOperation::Export, false,
                         QStringLiteral("车体保存路径是目录：vehicle:/%1").arg(path));
        return;
      }
      if (QMessageBox::question(
              this, QStringLiteral("确认覆盖"),
              QStringLiteral("车体上已存在感知配置包：vehicle:/%1。\n是否覆盖？").arg(path),
              QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes)
      {
        return;
      }
    }
    setBundleBusy(true);
    QString error;
    const bool ok = exportPerceptionConfigBundle(FileScope::Vehicle, path, &error);
    setBundleBusy(false);
    showBundleResult(BundleOperation::Export, ok,
                     ok ? QStringLiteral("已导出车体感知配置包：vehicle:/%1").arg(path)
                        : error);
    return;
  }

  QSettings settings;
  // 导出本机配置包不再先弹「选择目录」：直接读取当前本机感知配置目录
  // （本机套件库正在使用的位置；没导入过时就是配置/默认的本机 perception
  // 目录），只让用户在保存对话框里选择 ZIP 的文件名和位置。
  const QString localDirectory = localPerceptionRoot();
  if (!QDir(localDirectory).exists())
  {
    showBundleResult(BundleOperation::Export, false,
                     QStringLiteral("本机感知配置目录不存在：%1")
                         .arg(QDir::toNativeSeparators(localDirectory)));
    return;
  }
  QString startDirectory = settings.value(kBundleSettingsDirectory).toString();
  if (startDirectory.isEmpty() || !QDir(startDirectory).exists())
  {
    startDirectory = QDir::homePath();
  }
  const QString suggested =
      QDir(startDirectory).filePath(QStringLiteral("perception-%1.zip").arg(stamp));
  QString path = chooseBundleZipPath(QStringLiteral("导出感知配置包"), true, suggested);
  path = path.trimmed();
  if (path.isEmpty())
  {
    return;
  }
  if (!path.endsWith(QStringLiteral(".zip"), Qt::CaseInsensitive))
  {
    path += QStringLiteral(".zip");
  }
  setBundleBusy(true);
  QString error;
  const bool ok = exportPerceptionConfigBundle(scope, path, &error, localDirectory);
  setBundleBusy(false);
  if (!ok)
  {
    showBundleResult(BundleOperation::Export, false, error);
    return;
  }
  settings.setValue(kBundleSettingsDirectory, QFileInfo(path).absolutePath());
  settings.setValue(kBundleLocalDirectoryKey, localDirectory);
  showBundleResult(BundleOperation::Export, true,
                   QStringLiteral("已导出本机感知配置包：%1")
                       .arg(QDir::toNativeSeparators(path)));
}

void PerceptionPage::onImportConfigBundleClicked()
{
  if (bundleBusy_)
  {
    return;
  }
  // 配置包默认导入到车体上的感知配置目录；仍可在选择框中改用本机文件。
  FileScope scope = FileScope::Vehicle;
  if (!chooseFileLocation(FileScope::Vehicle, &scope,
                          QStringLiteral("导入感知配置包 — 选择目标"),
                          QStringLiteral("感知配置目录 %1")
                              .arg(tool::defaultVehiclePerceptionConfigDirectory()),
                          QStringLiteral("感知配置目录（下一步自行选择）")))
  {
    return;
  }
  if (scope == FileScope::Vehicle && (vehicleFs_ == nullptr || !vehicleLinked_))
  {
    showBundleResult(BundleOperation::Import, false,
                     QStringLiteral("未连接车体，请先连接车体再导入。"));
    return;
  }
  QString sourcePath;
  if (scope == FileScope::Vehicle)
  {
    if (!bundleVehiclePathChooser_)
    {
      showBundleResult(BundleOperation::Import, false,
                       QStringLiteral("车体文件浏览器不可用，无法选择车体配置包。"));
      return;
    }
    sourcePath = bundleVehiclePathChooser_(
                     QStringLiteral("导入感知配置包 — 选择车体 ZIP 或文件夹"), false, QString())
                     .trimmed();
    if (sourcePath.isEmpty())
    {
      return;
    }
    sourcePath = normalizeVehicleBundlePath(sourcePath);
    if (sourcePath.isEmpty())
    {
      showBundleResult(BundleOperation::Import, false,
                       QStringLiteral("车体配置包路径无效。"));
      return;
    }
  }
  else
  {
    QSettings settings;
    QString startDirectory = settings.value(kBundleSettingsDirectory).toString();
    if (startDirectory.isEmpty() || !QDir(startDirectory).exists())
    {
      const QString localDefault = tool::defaultLocalPerceptionConfigDirectory();
      startDirectory = QDir(localDefault).exists() ? localDefault : QDir::homePath();
    }
    sourcePath =
        chooseBundleImportPath(QStringLiteral("导入感知配置包 — 选择 ZIP 或文件夹"), startDirectory)
            .trimmed();
    if (sourcePath.isEmpty())
    {
      return;
    }
  }

  QByteArray archive;
  QString error;
  if (!readPerceptionConfigBundleSource(scope, sourcePath, &archive, &error))
  {
    showBundleResult(BundleOperation::Import, false,
                     QStringLiteral("无法读取配置包：%1").arg(error));
    return;
  }
  if (scope == FileScope::Local)
  {
    // 本机导入：选中文件夹直接采用该文件夹（只读校验）；选中 ZIP 时后台把它里面的
    // perception 解压到压缩包同级目录，再采用这个文件夹。两种方式都不去替换/改写
    // ~/work/... 或其它目录，也不再弹确认框。
    setBundleBusy(true);
    const QString adoptedRoot =
        adoptLocalPerceptionConfigBundleSource(sourcePath, archive, &error);
    setBundleBusy(false);
    if (adoptedRoot.isEmpty())
    {
      showBundleResult(BundleOperation::Import, false, error);
      return;
    }
    refreshAfterConfigBundleImport(scope);
    showBundleResult(BundleOperation::Import, true,
                     QStringLiteral("已导入感知配置包到本机：%1")
                         .arg(QDir::toNativeSeparators(adoptedRoot)));
    return;
  }

  // 车体导入：读取 ZIP 或文件夹后确认，整个替换车体上的感知配置目录。
  QList<storage::ZipEntry> zipFiles;
  QStringList zipDirectories;
  QString zipError;
  if (!storage::readZipArchiveTree(archive, &zipFiles, &zipDirectories, &zipError))
  {
    showBundleResult(BundleOperation::Import, false,
                     QStringLiteral("无法解析配置包：%1").arg(zipError));
    return;
  }

  const QString displayPath = bundleVehicleDisplayRoot();
  const QString question =
      QStringLiteral("将用所选配置包整个替换车体感知配置目录：\n%1\n\n"
                     "配置包内共有 %2 个文件、%3 个目录。\n"
                     "原目录内容会被替换；导入失败会保留原目录。是否继续？")
          .arg(displayPath)
          .arg(zipFiles.size())
          .arg(zipDirectories.size());
  if (QMessageBox::question(this, QStringLiteral("确认导入感知配置包"), question,
                            QMessageBox::Yes | QMessageBox::No, QMessageBox::No) !=
      QMessageBox::Yes)
  {
    return;
  }
  setBundleBusy(true);
  error.clear();
  const bool ok = applyPerceptionConfigBundleArchive(scope, archive, &error);
  setBundleBusy(false);
  if (!ok)
  {
    showBundleResult(BundleOperation::Import, false, error);
    return;
  }
  refreshAfterConfigBundleImport(scope);
  QString notice = QStringLiteral("已导入感知配置包到车体：%1").arg(displayPath);
  if (!error.isEmpty())
  {
    notice += QStringLiteral("（%1）").arg(error);
  }
  showBundleResult(BundleOperation::Import, true, notice);
}

bool PerceptionPage::refreshTrainingSuites(FileScope scope)
{
  const QString where = scope == FileScope::Vehicle ? QStringLiteral("车体") : QStringLiteral("本机");
  if (scope == FileScope::Vehicle &&
      !vehicleTrainingFileReady(QStringLiteral("读取车体 perception/profiles 套件库")))
  {
    return false;
  }
  PerceptionProfileStore store = profileStoreFor(scope);
  QVector<SuiteInfo> suites;
  QString error;
  if (!store.list(&suites, &error))
  {
    showNoticeMessage(QStringLiteral("error"),
                      QStringLiteral("读取%1 perception/profiles 套件库失败：%2")
                          .arg(where, error));
    return false;
  }
  if (!error.isEmpty())
  {
    showNoticeMessage(QStringLiteral("warn"),
                      QStringLiteral("%1 perception/profiles 有无法识别的套件条目：%2")
                          .arg(where, error));
  }
  if (scope == FileScope::Vehicle)
  {
    vehicleSuites_ = suites;
  }
  else
  {
    localSuites_ = suites;
  }
  trainingScope_ = scope;
  preferredFileScope_ = scope;
  syncWeatherFileScope();
  updateTrainingLocationLabel();
  return true;
}

void PerceptionPage::refreshAfterConfigBundleImport(FileScope scope)
{
  emit runtimeConfigChanged(scope);
  if (showsVehicleSuites())
  {
    if (scope == FileScope::Vehicle) refreshVehicleSuites();
    return;
  }
  const bool wasTraining = controller_->isTraining();
  const bool hadUnsavedDraft = wasTraining && controller_->isDraftDirty();
  const SuiteInfo previous = controller_->activeSuite();
  if (!refreshTrainingSuites(scope) || !wasTraining || hadUnsavedDraft)
  {
    syncSuiteList(true);
    return;
  }

  const QVector<SuiteInfo>& available =
      scope == FileScope::Vehicle ? vehicleSuites_ : localSuites_;
  if (available.isEmpty())
  {
    loadedProfileFiles_.clear();
    controller_->startTrainingExample();
    syncSuiteList(true);
    return;
  }

  // 导入已确认整目录替换。只要训练草稿干净，就把属性栏重新指向新配置包里的
  // 套件：优先保持仍在包内的当前 id，否则载入排序后的第一个套件，让属性栏
  // 立即显示导入 YAML 的字段，而不是旧目录或内置示例。
  SuiteInfo chosen = available.constFirst();
  for (const SuiteInfo& suite : available)
  {
    if (suite.id == previous.id && suite.version == previous.version)
    {
      chosen = suite;
      break;
    }
  }
  adoptTrainingSuite(chosen);
  syncSuiteList(true);
}

bool PerceptionPage::adoptTrainingSuite(const SuiteInfo& suite)
{
  if (suite.id.isEmpty())
  {
    return false;
  }
  const PerceptionProfileStore store = profileStoreFor(trainingScope_);
  PerceptionConfig config;
  QString error;
  if (!store.load(suite.id, &config, &error))
  {
    showNoticeMessage(QStringLiteral("error"),
                      QStringLiteral("载入套件「%1」失败：%2").arg(suite.name, error));
    return false;
  }
  const QString validation = validateConfig(config);
  if (!validation.isEmpty())
  {
    showNoticeMessage(QStringLiteral("error"),
                      QStringLiteral("套件「%1」的配置不能载入编辑：%2")
                          .arg(suite.name, validation));
    return false;
  }
  QHash<QString, QByteArray> files;
  QString filesError;
  if (store.readSuiteFiles(suite.id, &files, &filesError))
  {
    loadedProfileFiles_ = files;
  }
  else
  {
    loadedProfileFiles_.clear();
  }
  return controller_->startTraining(config);
}

bool PerceptionPage::commitDraft(const PerceptionConfig& config)
{
  if (controller_->mode() != ConsoleMode::Edit && controller_->mode() != ConsoleMode::Training)
  {
    return false;
  }
  if (controller_->isDraftStale() || controller_->isWaitingForApply())
  {
    showNoticeMessage(QStringLiteral("warn"), QStringLiteral("当前草稿不可编辑。"));
    return false;
  }
  writingDraft_ = true;
  const bool accepted = controller_->setDraftConfig(config);
  writingDraft_ = false;
  if (!accepted)
  {
    syncAll();
    return false;
  }
  scene_->setConfig(config);
  syncOverview();
  syncWarnings();
  syncActions();
  scheduleDisplaySync();
  return true;
}

void PerceptionPage::scheduleDisplaySync()
{
  if (displayDebounce_ != nullptr)
  {
    displayDebounce_->start();
  }
}

void PerceptionPage::onRefreshClicked()
{
  if (showsVehicleSuites())
  {
    refreshVehicleSuites();
    if (!isPreviewing()) controller_->refresh();
    return;
  }
  if (controller_->isTraining())
  {
    FileScope scope = trainingScope_;
    if (!chooseFileLocation(trainingScope_, &scope,
                            QStringLiteral("刷新训练套件 — 选择文件位置")))
    {
      return;
    }
    if (!refreshTrainingSuites(scope))
    {
      return;
    }
    syncSuiteList(true);
    showNoticeMessage(QStringLiteral("info"),
                      scope == FileScope::Vehicle
                          ? QStringLiteral("已刷新车体 perception/profiles 套件库。")
                          : QStringLiteral("已刷新本机 perception/profiles 套件库。"));
  }
  else
  {
    controller_->refresh();
    showNoticeMessage(QStringLiteral("info"), QStringLiteral("正在刷新套件与车端状态…"));
  }
}

void PerceptionPage::enterEditFromSelection()
{
  if (controller_->mode() == ConsoleMode::Training)
  {
    showNoticeMessage(QStringLiteral("info"), QStringLiteral("请先点击「编辑套件」退出离线训练。"));
    return;
  }
  if (controller_->adminSessionRequired() && !controller_->isAdminUnlocked())
  {
    showNoticeMessage(QStringLiteral("warn"),
                       QStringLiteral("请先点击顶部「解锁编辑」并输入管理员密码。"));
    return;
  }
  const SuiteInfo suite = selectedSuite();
  if (suite.id.isEmpty())
  {
    showNoticeMessage(QStringLiteral("warn"), QStringLiteral("请先在套件库选择要编辑的套件。"));
    return;
  }
  if (controller_->mode() == ConsoleMode::Edit &&
      suite.id == controller_->activeSuite().id &&
      suite.version == controller_->activeSuite().version && !controller_->isDraftStale())
  {
    showNoticeMessage(QStringLiteral("info"), QStringLiteral("该套件已经在编辑中。"));
    return;
  }
  if (!confirmAbandon())
  {
    return;
  }
  controller_->requestEditOfSuite(suite);
}

void PerceptionPage::loadSelectedTrainingSuite()
{
  if (!controller_->isTraining())
  {
    return;
  }
  const SuiteInfo chosen = selectedSuite();
  if (chosen.id.isEmpty())
  {
    showNoticeMessage(QStringLiteral("warn"), QStringLiteral("先选择要载入的训练套件。"));
    return;
  }
  if (chosen.id == controller_->activeSuite().id && !controller_->isDraftDirty())
  {
    showNoticeMessage(QStringLiteral("info"), QStringLiteral("该训练套件已经载入。"));
    return;
  }
  if (!confirmAbandon())
  {
    return;
  }
  if (trainingScope_ == FileScope::Vehicle &&
      !vehicleTrainingFileReady(QStringLiteral("载入车体 perception/profiles 套件")))
  {
    return;
  }
  if (!adoptTrainingSuite(chosen))
  {
    syncAll();
  }
}

void PerceptionPage::onUseSuiteClicked()
{
  if (showsVehicleSuites())
  {
    loadPreview(selectedSuite());
    return;
  }
  if (controller_->isTraining())
  {
    loadSelectedTrainingSuite();
  }
  else
  {
    enterEditFromSelection();
  }
}

void PerceptionPage::onSuiteDoubleClicked(QListWidgetItem* item)
{
  if (item == nullptr || item->data(SuiteIdRole).toString().isEmpty())
  {
    return;
  }
  onUseSuiteClicked();
}

void PerceptionPage::onFollowClicked()
{
  if (isPreviewing())
  {
    previewMode_ = false;
    syncAll();
    return;
  }
  if (controller_->mode() == ConsoleMode::FollowRuntime)
  {
    syncModeButtons();
    return;
  }
  if (controller_->isWaitingForApply())
  {
    showNoticeMessage(QStringLiteral("warn"), QStringLiteral("配置正在等待三节点确认，暂不能切换模式。"));
    syncModeButtons();
    return;
  }
  if (!confirmAbandon())
  {
    syncModeButtons();
    return;
  }
  if (controller_->mode() == ConsoleMode::Training)
  {
    controller_->leaveTraining();
  }
  else if (controller_->mode() == ConsoleMode::Edit)
  {
    controller_->leaveEdit();
  }
}

void PerceptionPage::onEditClicked()
{
  if (controller_->mode() == ConsoleMode::Edit)
  {
    syncModeButtons();
    return;
  }
  if (controller_->mode() == ConsoleMode::Training)
  {
    if (!confirmAbandon())
    {
      syncModeButtons();
      return;
    }
    controller_->leaveTraining();
  }
  enterEditFromSelection();
  syncModeButtons();
}

void PerceptionPage::onTrainingClicked()
{
  if (controller_->mode() == ConsoleMode::Training)
  {
    syncModeButtons();
    return;
  }
  if (controller_->isWaitingForApply())
  {
    showNoticeMessage(QStringLiteral("warn"), QStringLiteral("配置正在等待确认，结果明确前不能进入训练。"));
    syncModeButtons();
    return;
  }
  if (!confirmAbandon())
  {
    syncModeButtons();
    return;
  }
  FileScope scope = preferredFileScope_;
  if (!chooseFileLocation(preferredFileScope_, &scope,
                          QStringLiteral("离线训练 — 选择文件位置")))
  {
    syncModeButtons();
    return;
  }
  if (scope == FileScope::Vehicle && !vehicleTrainingFileReady(QStringLiteral("进入离线训练")))
  {
    syncModeButtons();
    return;
  }
  if (!refreshTrainingSuites(scope))
  {
    syncModeButtons();
    return;
  }
  if (controller_->mode() == ConsoleMode::Edit)
  {
    controller_->leaveEdit();
  }
  // 套件库来自所选位置的 perception/profiles：进入训练后直接载入列表第一项，
  // 让属性栏显示该套件文件里的字段；目录为空时才退回内置训练示例。
  const QVector<SuiteInfo> available = scope == FileScope::Vehicle ? vehicleSuites_ : localSuites_;
  bool opened = false;
  if (!available.isEmpty())
  {
    opened = adoptTrainingSuite(available.constFirst());
  }
  if (!opened && !controller_->isTraining())
  {
    loadedProfileFiles_.clear();
    if (!controller_->startTrainingExample())
    {
      showNoticeMessage(QStringLiteral("warn"), QStringLiteral("无法进入离线训练。"));
    }
  }
  syncSuiteList(true);
}

void PerceptionPage::onApplyClicked()
{
  if (controller_->mode() != ConsoleMode::Edit)
  {
    return;
  }
  const QString error = validateConfig(controller_->draftConfig());
  if (!error.isEmpty())
  {
    showNoticeMessage(QStringLiteral("error"), QStringLiteral("提交前校验失败：%1").arg(error));
    return;
  }
  if (!controller_->canApplyDraft())
  {
    showNoticeMessage(QStringLiteral("warn"), QStringLiteral("当前不满足提交条件，请查看按钮提示和门控状态。"));
    return;
  }
  if (!confirmWarnings(controller_->draftConfig()))
  {
    return;
  }
  controller_->applyDraft();
}

void PerceptionPage::onDiscardClicked()
{
  if (controller_->mode() == ConsoleMode::Edit && controller_->isDraftStale())
  {
    const SuiteInfo active = controller_->activeSuite();
    if (active.id.isEmpty())
    {
      showNoticeMessage(QStringLiteral("warn"), QStringLiteral("缺少可重新读取的套件身份。"));
    }
    else
    {
      controller_->requestEditOfSuite(active);
    }
    return;
  }
  controller_->discardDraft();
}

void PerceptionPage::onSaveClicked()
{
  if (controller_->mode() == ConsoleMode::Training)
  {
    PerceptionConfig saved = controller_->draftConfig();
    const QString validation = validateConfig(saved);
    if (!validation.isEmpty())
    {
      showNoticeMessage(QStringLiteral("error"), QStringLiteral("保存前校验失败：%1").arg(validation));
      return;
    }
    if (!confirmWarnings(saved))
    {
      return;
    }
    FileScope scope = preferredFileScope_;
    if (!chooseFileLocation(preferredFileScope_, &scope,
                            QStringLiteral("保存训练套件 — 选择文件位置")))
    {
      return;
    }
    if (scope == FileScope::Vehicle &&
        !vehicleTrainingFileReady(QStringLiteral("保存到车体 perception/profiles")))
    {
      return;
    }
    saved.suite.isTemplate = false;
    const PerceptionProfileStore store = profileStoreFor(scope);
    QString error;
    if (!store.save(saved, loadedProfileFiles_, &error))
    {
      showNoticeMessage(QStringLiteral("error"),
                        scope == FileScope::Vehicle
                            ? QStringLiteral("保存车体 perception/profiles 套件失败：%1").arg(error)
                            : QStringLiteral("保存本机 perception/profiles 套件失败：%1").arg(error));
      return;
    }
    const QString savedDirectory = store.suiteDirectory(saved.suite.id);
    QHash<QString, QByteArray> savedFiles;
    QString filesError;
    if (store.readSuiteFiles(saved.suite.id, &savedFiles, &filesError))
    {
      loadedProfileFiles_ = savedFiles;
    }
    refreshTrainingSuites(scope);
    controller_->markTrainingSaved(saved);
    syncSuiteList(true);
    QString notice =
        scope == FileScope::Vehicle
            ? QStringLiteral("已保存到车体 perception/profiles 套件目录：%1")
                  .arg(QFileInfo(savedDirectory).fileName())
            : QStringLiteral("已保存到本机 perception/profiles 套件目录：%1")
                  .arg(savedDirectory);
    if (!error.isEmpty())
    {
      notice += QStringLiteral("（%1）").arg(error);
    }
    showNoticeMessage(QStringLiteral("info"), notice);
    return;
  }
  if (controller_->mode() == ConsoleMode::Edit)
  {
    const QString validation = validateConfig(controller_->draftConfig());
    if (!validation.isEmpty())
    {
      showNoticeMessage(QStringLiteral("error"), QStringLiteral("保存前校验失败：%1").arg(validation));
      return;
    }
    if (!confirmWarnings(controller_->draftConfig()))
    {
      return;
    }
    FileScope scope = preferredFileScope_;
    if (!chooseFileLocation(preferredFileScope_, &scope,
                            QStringLiteral("保存运行套件 — 选择文件位置")))
    {
      return;
    }
    if (scope == FileScope::Vehicle)
    {
      controller_->saveDraft();
      return;
    }
    // 本机保存只写训练套件副本，不改变运行草稿、不提交运行配置。
    PerceptionConfig saved = controller_->draftConfig();
    saved.suite.isTemplate = false;
    saved.suite.revision = QStringLiteral("local");
    saved.configRevision = QStringLiteral("local");
    QString error;
    if (!localStore_.save(saved, &error))
    {
      showNoticeMessage(QStringLiteral("error"), QStringLiteral("保存本地套件失败：%1").arg(error));
      return;
    }
    showNoticeMessage(QStringLiteral("info"),
                      QStringLiteral("已保存到本机训练目录：%1").arg(localStore_.root()));
  }
}

void PerceptionPage::onSaveAsClicked()
{
  if (controller_->mode() != ConsoleMode::Edit && controller_->mode() != ConsoleMode::Training)
  {
    return;
  }
  const bool training = controller_->mode() == ConsoleMode::Training;
  FileScope scope = preferredFileScope_;
  if (!chooseFileLocation(preferredFileScope_, &scope,
                          QStringLiteral("另存为套件 — 选择文件位置")))
  {
    return;
  }
  if (scope == FileScope::Vehicle &&
      !vehicleTrainingFileReady(QStringLiteral("另存到车体")))
  {
    return;
  }
  const PerceptionConfig& source = controller_->draftConfig();
  const QString suggestedId = source.suite.id + QStringLiteral("_copy");
  const QString suggestedName = source.suite.name + QStringLiteral(" 副本");
  // 训练套件在本机和车体都以普通套件保存；模板仅属于车端运行套件服务。
  SuiteSaveDialog dialog(suggestedId, suggestedName, source.suite.description,
                         !training && scope == FileScope::Vehicle, this);
  if (dialog.exec() != QDialog::Accepted)
  {
    return;
  }
  const QString validation = validateConfig(source);
  if (!validation.isEmpty())
  {
    showNoticeMessage(QStringLiteral("error"), QStringLiteral("保存前校验失败：%1").arg(validation));
    return;
  }
  if (!confirmWarnings(source))
  {
    return;
  }
  if (!training && scope == FileScope::Vehicle)
  {
    if (controller_->isWaitingForSave()) return;
    runtimeSaveAsRoot_ = bundleVehicleRequestRoot();
    if (!controller_->saveDraftAsNew(dialog.suiteId(), dialog.suiteName(), dialog.description(),
                                     dialog.asTemplate()))
    {
      runtimeSaveAsRoot_.clear();
    }
    return;
  }

  PerceptionConfig copy = source;
  copy.suite.id = dialog.suiteId();
  copy.suite.name = dialog.suiteName();
  copy.suite.description = dialog.description();
  copy.suite.version = 1;
  copy.suite.isTemplate = false;
  copy.suite.revision.clear();
  copy.configRevision.clear();
  copy.suite.sourceName = PerceptionProfileStore::suiteFolderName(copy.suite.id, copy.suite.version);
  const PerceptionProfileStore store = profileStoreFor(scope);
  QString error;
  const QHash<QString, QByteArray> templates = training ? loadedProfileFiles_ : QHash<QString, QByteArray>();
  if (!store.saveAs(copy, templates, &error))
  {
    showNoticeMessage(QStringLiteral("error"), QStringLiteral("另存为套件失败：%1").arg(error));
    return;
  }
  if (training)
  {
    refreshTrainingSuites(scope);
    QHash<QString, QByteArray> savedFiles;
    QString filesError;
    if (store.readSuiteFiles(copy.suite.id, &savedFiles, &filesError))
    {
      loadedProfileFiles_ = savedFiles;
    }
    if (!controller_->startTraining(copy))
    {
      syncAll();
    }
    syncSuiteList(true);
  }
  const QString location = scope == FileScope::Vehicle ? QStringLiteral("车体") : QStringLiteral("本机");
  emit runtimeConfigChanged(scope);
  showNoticeMessage(QStringLiteral("info"),
                    QStringLiteral("已另存为%1套件「%2」，并已更新 runtime.yaml。")
                        .arg(location, copy.suite.name));
}

void PerceptionPage::onDeleteClicked()
{
  if (controller_->mode() == ConsoleMode::Training)
  {
    const SuiteInfo selected = selectedSuite();
    const QListWidgetItem* item = suiteList_->currentItem();
    if (selected.id.isEmpty() || item == nullptr || !item->data(SuiteLocalRole).toBool())
    {
      showNoticeMessage(QStringLiteral("warn"),
                        QStringLiteral("只能删除 perception/profiles 下的套件目录。"));
      return;
    }
    FileScope scope = trainingScope_;
    if (!chooseFileLocation(trainingScope_, &scope,
                            QStringLiteral("删除套件文件 — 选择文件位置")))
    {
      return;
    }
    const bool onVehicle = scope == FileScope::Vehicle;
    if (onVehicle &&
        !vehicleTrainingFileReady(QStringLiteral("删除车体 perception/profiles 套件")))
    {
      return;
    }
    const PerceptionProfileStore store = profileStoreFor(scope);
    if (scope != trainingScope_)
    {
      QVector<SuiteInfo> targetSuites;
      QString listError;
      if (!store.list(&targetSuites, &listError))
      {
        showNoticeMessage(QStringLiteral("error"),
                          QStringLiteral("读取%1 perception/profiles 套件库失败：%2")
                              .arg(onVehicle ? QStringLiteral("车体") : QStringLiteral("本机"),
                                   listError));
        return;
      }
      bool found = false;
      for (const SuiteInfo& suite : targetSuites)
      {
        found = found || suite.id == selected.id;
      }
      if (!found)
      {
        showNoticeMessage(QStringLiteral("warn"),
                          QStringLiteral("%1 perception/profiles 中没有套件「%2」。")
                              .arg(onVehicle ? QStringLiteral("车体") : QStringLiteral("本机"),
                                   selected.name));
        return;
      }
    }
    if (QMessageBox::question(this,
                              onVehicle ? QStringLiteral("删除车体套件文件")
                                        : QStringLiteral("删除本机套件文件"),
                              onVehicle
                                  ? QStringLiteral("将删除车体 perception/profiles 下的整个套件目录「%1」（四份 YAML）。此操作不可撤销。")
                                        .arg(selected.name)
                                  : QStringLiteral("将删除本机 perception/profiles 下的整个套件目录「%1」（四份 YAML）。此操作不可撤销。")
                                        .arg(selected.name),
                              QMessageBox::Yes | QMessageBox::No, QMessageBox::No) !=
        QMessageBox::Yes)
    {
      return;
    }
    QString error;
    if (!store.remove(selected.id, &error))
    {
      showNoticeMessage(QStringLiteral("error"),
                        onVehicle ? QStringLiteral("删除车体套件文件失败：%1").arg(error)
                                  : QStringLiteral("删除本机套件文件失败：%1").arg(error));
      return;
    }
    refreshTrainingSuites(scope);
    if (controller_->activeSuite().id == selected.id)
    {
      loadedProfileFiles_.clear();
      controller_->leaveTraining();
    }
    syncSuiteList(true);
    showNoticeMessage(QStringLiteral("info"),
                      onVehicle ? QStringLiteral("已删除车体套件文件「%1」").arg(selected.name)
                                : QStringLiteral("已删除本机套件文件「%1」").arg(selected.name));
    return;
  }
  if (controller_->mode() == ConsoleMode::Edit)
  {
    const SuiteInfo active = controller_->activeSuite();
    FileScope scope = preferredFileScope_;
    if (!chooseFileLocation(preferredFileScope_, &scope,
                            QStringLiteral("删除套件 — 选择文件位置")))
    {
      return;
    }
    if (scope == FileScope::Local)
    {
      QVector<SuiteInfo> localSuites;
      QString error;
      if (!localStore_.list(&localSuites, &error))
      {
        showNoticeMessage(QStringLiteral("error"),
                          QStringLiteral("读取本地训练套件失败：%1").arg(error));
        return;
      }
      bool exists = false;
      for (const SuiteInfo& suite : localSuites)
      {
        exists = exists || suite.id == active.id;
      }
      if (!exists)
      {
        showNoticeMessage(QStringLiteral("warn"),
                          QStringLiteral("本机训练目录中没有与当前套件同 ID 的训练文件：%1")
                              .arg(active.id));
        return;
      }
      if (QMessageBox::question(
              this, QStringLiteral("删除本机训练套件"),
              QStringLiteral("从本机训练目录删除「%1」？此操作不可撤销，不会修改当前车端套件。")
                  .arg(active.name),
              QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes)
      {
        return;
      }
      if (!localStore_.remove(active.id, &error))
      {
        showNoticeMessage(QStringLiteral("error"),
                          QStringLiteral("删除本地套件失败：%1").arg(error));
        return;
      }
      showNoticeMessage(QStringLiteral("info"),
                        QStringLiteral("已删除本机训练套件「%1」，当前运行套件不受影响。")
                            .arg(active.name));
      return;
    }
    if (active.isTemplate || active.suiteKind != QStringLiteral("base"))
    {
      showNoticeMessage(QStringLiteral("warn"),
                        QStringLiteral("模板和特殊工况不能直接删除，只可另存。"));
      return;
    }
    if (QMessageBox::question(this, QStringLiteral("删除套件"),
                              QStringLiteral("删除套件「%1」会同时清除引用它的路线映射。确定删除？")
                                  .arg(active.name),
                              QMessageBox::Yes | QMessageBox::No, QMessageBox::No) !=
        QMessageBox::Yes)
    {
      return;
    }
    controller_->deleteSuite(active);
  }
}

void PerceptionPage::onNameEdited()
{
  if (populating_ || writingDraft_ || !configEditable())
  {
    return;
  }
  PerceptionConfig copy = controller_->draftConfig();
  copy.suite.name = suiteNameEdit_->text().trimmed();
  if (!commitDraft(copy))
  {
    syncAll();
  }
}

void PerceptionPage::onDescriptionEdited()
{
  if (populating_ || writingDraft_ || !configEditable())
  {
    return;
  }
  PerceptionConfig copy = controller_->draftConfig();
  if (copy.suite.description == suiteDescEdit_->toPlainText())
  {
    return;
  }
  copy.suite.description = suiteDescEdit_->toPlainText();
  if (!commitDraft(copy))
  {
    syncAll();
  }
}

void PerceptionPage::onSensorToggled(int row, int column, bool checked)
{
  if (populating_ || writingDraft_ || !configEditable())
  {
    return;
  }
  PerceptionConfig copy = controller_->draftConfig();
  if (row < 0 || row >= copy.sensors.size() || column < 1 || column > 2)
  {
    return;
  }
  if (column == 1)
  {
    copy.sensors[row].enabled = checked;
  }
  else
  {
    copy.sensors[row].fusionEnabled = checked;
  }
  if (!commitDraft(copy))
  {
    syncAll();
  }
}

void PerceptionPage::onDirectionChanged()
{
  if (populating_)
  {
    return;
  }
  syncProtection();
  syncActions();
}

void PerceptionPage::onGroupChanged()
{
  if (populating_)
  {
    return;
  }
  syncProtection();
  syncActions();
}

void PerceptionPage::onGroupEnabledChanged(bool enabled)
{
  if (populating_ || writingDraft_ || !configEditable())
  {
    return;
  }
  PerceptionConfig copy = controller_->draftConfig();
  const QString directionId = directionCombo_->currentData().toString();
  const QString groupId = groupCombo_->currentData().toString();
  for (DirectionSpec& direction : copy.directions)
  {
    if (direction.id != directionId)
    {
      continue;
    }
    for (RegionGroupSpec& group : direction.groups)
    {
      if (group.id == groupId)
      {
        group.enabled = enabled;
        if (!commitDraft(copy))
        {
          syncAll();
        }
        return;
      }
    }
  }
}

void PerceptionPage::onSourceChanged()
{
  if (populating_ || writingDraft_ || !configEditable())
  {
    return;
  }
  PerceptionConfig copy = controller_->draftConfig();
  const QString directionId = directionCombo_->currentData().toString();
  const QString groupId = groupCombo_->currentData().toString();
  const QString source = sourceCombo_->currentData().toString();
  for (DirectionSpec& direction : copy.directions)
  {
    if (direction.id != directionId)
    {
      continue;
    }
    for (RegionGroupSpec& group : direction.groups)
    {
      if (group.id == groupId)
      {
        group.cloudSource = source;
        if (!commitDraft(copy))
        {
          syncAll();
        }
        return;
      }
    }
  }
}

void PerceptionPage::onGroupBoxesEdited(const QVector<BoxSpec>& decelBoxes,
                                        const QVector<BoxSpec>& stopBoxes)
{
  if (populating_ || writingDraft_ || !configEditable())
  {
    return;
  }
  PerceptionConfig copy = controller_->draftConfig();
  const QString directionId = directionCombo_->currentData().toString();
  const QString groupId = groupCombo_->currentData().toString();
  for (DirectionSpec& direction : copy.directions)
  {
    if (direction.id != directionId)
    {
      continue;
    }
    for (RegionGroupSpec& group : direction.groups)
    {
      if (group.id == groupId)
      {
        group.decelBoxes = decelBoxes;
        group.stopBoxes = stopBoxes;
        if (!commitDraft(copy))
        {
          syncAll();
        }
        return;
      }
    }
  }
}

void PerceptionPage::onRouteEnabledChanged(bool enabled)
{
  if (populating_ || writingDraft_ || !configEditable())
  {
    return;
  }
  PerceptionConfig copy = controller_->draftConfig();
  copy.route.enabled = enabled;
  if (!commitDraft(copy))
  {
    syncAll();
  }
}

void PerceptionPage::onRouteStartChanged(double value)
{
  if (populating_ || writingDraft_ || !configEditable())
  {
    return;
  }
  PerceptionConfig copy = controller_->draftConfig();
  copy.route.startOffset = value;
  if (!commitDraft(copy))
  {
    syncAll();
  }
}

void PerceptionPage::onRouteZoneChanged()
{
  if (populating_)
  {
    return;
  }
  syncRoute();
}

void PerceptionPage::onRouteZoneEnabledChanged(bool enabled)
{
  if (populating_ || writingDraft_ || !configEditable())
  {
    return;
  }
  PerceptionConfig copy = controller_->draftConfig();
  RouteZoneSpec& zone = routeZoneCombo_->currentIndex() == 1 ? copy.route.decelZone
                                                              : copy.route.stopZone;
  zone.enabled = enabled;
  if (!commitDraft(copy))
  {
    syncAll();
  }
}

void PerceptionPage::onRouteSourceChanged()
{
  if (populating_ || writingDraft_ || !configEditable())
  {
    return;
  }
  PerceptionConfig copy = controller_->draftConfig();
  RouteZoneSpec& zone = routeZoneCombo_->currentIndex() == 1 ? copy.route.decelZone
                                                              : copy.route.stopZone;
  zone.cloudSource = routeSourceCombo_->currentData().toString();
  if (!commitDraft(copy))
  {
    syncAll();
  }
}

void PerceptionPage::onRouteBoxesEdited(const QVector<BoxSpec>& decelBoxes,
                                        const QVector<BoxSpec>&)
{
  if (populating_ || writingDraft_ || !configEditable())
  {
    return;
  }
  PerceptionConfig copy = controller_->draftConfig();
  RouteZoneSpec& zone = routeZoneCombo_->currentIndex() == 1 ? copy.route.decelZone
                                                              : copy.route.stopZone;
  zone.boxes = decelBoxes;
  if (!commitDraft(copy))
  {
    syncAll();
  }
}

void PerceptionPage::syncCloudDisplay()
{
  const bool intrusion = controller_->intrusionDisplayEnabled();
  const bool calibration = controller_->calibrationDisplayEnabled();
  const QSignalBlocker intrusionBlocker(intrusionCheck_);
  const QSignalBlocker calibrationBlocker(calibrationCheck_);
  intrusionCheck_->setChecked(intrusion);
  calibrationCheck_->setChecked(calibration);
  scene_->setShowIntrusionCloud(intrusion);
  scene_->setShowCalibrationCloud(calibration);

  using Mode = PerceptionCloudStream::Mode;
  Mode mode = Mode::Off;
  if (controller_->topicCloudsAvailable())
  {
    if (intrusion) mode = Mode::Intrusion;
    if (calibration) mode = Mode::Calibration;
  }
  cloudStream_->setMode(mode);
  if (mode == Mode::Off)
  {
    if (cloudRefresh_->isActive())
    {
      cloudRefresh_->stop();
      clearClouds();
    }
    return;
  }
  if (!cloudRefresh_->isActive()) cloudRefresh_->start();
  refreshTopicClouds();
}

void PerceptionPage::refreshTopicClouds()
{
  QHash<QString, QVector<Point3f>> clouds;
  if (!cloudStream_->poll(scene_->config(), &clouds)) return;
  scene_->setLiveClouds(clouds, controller_->intrusionDisplayEnabled());
}

void PerceptionPage::clearTopicClouds()
{
  cloudStream_->clear();
  clearClouds();
}

void PerceptionPage::onCloudReceived(const CloudPacket& packet)
{
  if (controller_->topicCloudsAvailable()) return;
  const qint64 now = monotonicNowMs();
  if (packet.kind == CloudKind::Intrusion)
  {
    scene_->setIntrusionCloud(packet.points);
    scene_->setShowIntrusionCloud(true);
    intrusionDeadlineMs_ = now + packet.validForMs;
  }
  else if (packet.kind == CloudKind::Calibration)
  {
    scene_->setCalibrationCloud(packet.points);
    scene_->setShowCalibrationCloud(true);
    calibrationDeadlineMs_ = now + packet.validForMs;
  }
}

void PerceptionPage::expireClouds()
{
  const qint64 now = monotonicNowMs();
  if (intrusionDeadlineMs_ > 0 && now >= intrusionDeadlineMs_)
  {
    scene_->clearIntrusionCloud();
    intrusionDeadlineMs_ = 0;
    showNoticeMessage(QStringLiteral("warn"),
                      QStringLiteral("侵入点云已超时，画面已清空；不会保留过期的最后画面。"));
  }
  if (calibrationDeadlineMs_ > 0 && now >= calibrationDeadlineMs_)
  {
    scene_->clearCalibrationCloud();
    calibrationDeadlineMs_ = 0;
    showNoticeMessage(QStringLiteral("warn"),
                      QStringLiteral("全量标定点云已超时，画面已清空。"));
  }
}

void PerceptionPage::clearClouds()
{
  scene_->setLiveClouds({}, false);
  scene_->clearIntrusionCloud();
  scene_->clearCalibrationCloud();
  intrusionDeadlineMs_ = 0;
  calibrationDeadlineMs_ = 0;
}

}  // namespace perception
}  // namespace ant_ui
