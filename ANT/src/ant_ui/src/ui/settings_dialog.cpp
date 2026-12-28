#include "ant_ui/ui/settings_dialog.h"

#include "ant_ui/storage/config_store.h"
#include "ant_ui/ui/ant_base_double_spin_box.h"
#include "ant_ui/ui/ant_base_input.h"
#include "ant_ui/ui/ant_button.h"
#include "ant_ui/ui/ant_combo_box.h"
#include "ant_ui/ui/app_theme.h"
#include "ant_ui/view/point_cloud.h"

#include <QAbstractItemView>
#include <QAbstractSocket>
#include <QBrush>
#include <QCheckBox>
#include <QColorDialog>
#include <QComboBox>
#include <QDir>
#include <QDoubleSpinBox>
#include <QFileInfo>
#include <QFont>
#include <QFontDatabase>
#include <QFontMetricsF>
#include <QFormLayout>
#include <QFrame>
#include <QGridLayout>
#include <QHeaderView>
#include <QHideEvent>
#include <QHBoxLayout>
#include <QHostAddress>
#include <QIcon>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QListWidgetItem>
#include <QMessageBox>
#include <QNetworkAddressEntry>
#include <QNetworkInterface>
#include <QPainter>
#include <QPainterPath>
#include <QPixmap>
#include <QPolygonF>
#include <QPushButton>
#include <QResizeEvent>
#include <QScrollArea>
#include <QSignalBlocker>
#include <QSize>
#include <QStackedWidget>
#include <QTableWidget>
#include <QTabWidget>
#include <QTimer>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>

namespace ant_ui
{
namespace ui
{
namespace
{

QLabel* makePageTitle(const QString& text, QWidget* parent)
{
  auto* label = new QLabel(text, parent);
  label->setProperty("settingsRole", QStringLiteral("page"));
  return label;
}

QLabel* makeSectionTitle(const QString& text, QWidget* parent)
{
  auto* label = new QLabel(text, parent);
  label->setProperty("settingsRole", QStringLiteral("section"));
  return label;
}

QLabel* makeHint(const QString& text, QWidget* parent)
{
  auto* label = new QLabel(text, parent);
  label->setProperty("settingsRole", QStringLiteral("hint"));
  label->setWordWrap(true);
  return label;
}

QLabel* makeValueLabel(QWidget* parent, const QString& objectName = QString())
{
  auto* label = new QLabel(parent);
  label->setWordWrap(true);
  label->setTextInteractionFlags(Qt::TextSelectableByMouse);
  if (!objectName.isEmpty())
  {
    label->setObjectName(objectName);
  }
  return label;
}

QFrame* makeCard(QWidget* parent)
{
  auto* card = new QFrame(parent);
  card->setObjectName(QStringLiteral("settingsCard"));
  card->setFrameShape(QFrame::NoFrame);
  return card;
}

QLabel* makeCardTitle(const QString& text, QWidget* parent)
{
  auto* label = new QLabel(text, parent);
  label->setProperty("settingsRole", QStringLiteral("cardTitle"));
  return label;
}

QLabel* makeFieldLabel(const QString& text, QWidget* parent)
{
  auto* label = new QLabel(text, parent);
  label->setProperty("settingsRole", QStringLiteral("field"));
  return label;
}

QLabel* makeLegendLabel(const QString& text, QWidget* parent)
{
  auto* label = new QLabel(text, parent);
  label->setProperty("settingsRole", QStringLiteral("legend"));
  return label;
}

struct ThemePreset
{
  QString name;
  QMap<QString, QColor> colors;
};

const QVector<ThemePreset>& themePresets()
{
  // 「初版」记录部署工具初版界面的生效配色，其余来自主题工坊。
  static const QVector<ThemePreset> presets{
      {QStringLiteral("初版"),
       {
           {QStringLiteral("theme_top_bar_bg"), QColor(0x1c2431)},
           {QStringLiteral("theme_top_bar_fg"), QColor(0xe6edf3)},
           {QStringLiteral("theme_tool_menu_bar_bg"), QColor(0x343841)},
           {QStringLiteral("theme_tool_action_bar_fg"), QColor(0xcfd7df)},
           {QStringLiteral("theme_station_route_bg"), QColor(0x242c39)},
           {QStringLiteral("theme_station_route_fg"), QColor(0xffffff)},
           {QStringLiteral("theme_tool_sidebar_bg"), QColor(0x181f29)},
           {QStringLiteral("theme_tool_sidebar_fg"), QColor(0xd6dde4)},
           {QStringLiteral("theme_status_bar_bg"), QColor(0x27313b)},
           {QStringLiteral("theme_status_bar_fg"), QColor(0xe6edf3)},
           {QStringLiteral("theme_accent"), QColor(0x1f7ce0)},
       }},
      {QStringLiteral("原味 ANT"),
       {
           {QStringLiteral("theme_top_bar_bg"), QColor(0x1f1f1f)},
           {QStringLiteral("theme_top_bar_fg"), QColor(0xcbd6e1)},
           {QStringLiteral("theme_tool_menu_bar_bg"), QColor(0x3f3f3f)},
           {QStringLiteral("theme_tool_action_bar_fg"), QColor(0xd4dce4)},
           {QStringLiteral("theme_station_route_bg"), QColor(0x2b2f33)},
           {QStringLiteral("theme_station_route_fg"), QColor(0xf4f7fa)},
           {QStringLiteral("theme_tool_sidebar_bg"), QColor(0x262a2d)},
           {QStringLiteral("theme_tool_sidebar_fg"), QColor(0xd8e0e7)},
           {QStringLiteral("theme_status_bar_bg"), QColor(0xffffff)},
           {QStringLiteral("theme_status_bar_fg"), QColor(0x526274)},
           {QStringLiteral("theme_accent"), QColor(0x4a90d9)},
       }},
      {QStringLiteral("极夜蓝图"),
       {
           {QStringLiteral("theme_top_bar_bg"), QColor(0x071725)},
           {QStringLiteral("theme_top_bar_fg"), QColor(0xc9e4ef)},
           {QStringLiteral("theme_tool_menu_bar_bg"), QColor(0x0b2839)},
           {QStringLiteral("theme_tool_action_bar_fg"), QColor(0xcaede9)},
           {QStringLiteral("theme_station_route_bg"), QColor(0x0b2231)},
           {QStringLiteral("theme_station_route_fg"), QColor(0xe0f0f4)},
           {QStringLiteral("theme_tool_sidebar_bg"), QColor(0x071b2a)},
           {QStringLiteral("theme_tool_sidebar_fg"), QColor(0xb1d8df)},
           {QStringLiteral("theme_status_bar_bg"), QColor(0x0a1c2a)},
           {QStringLiteral("theme_status_bar_fg"), QColor(0xa7d2dc)},
           {QStringLiteral("theme_accent"), QColor(0x55d6c2)},
       }},
      {QStringLiteral("薄荷日光"),
       {
           {QStringLiteral("theme_top_bar_bg"), QColor(0xe4eee5)},
           {QStringLiteral("theme_top_bar_fg"), QColor(0x1d3a33)},
           {QStringLiteral("theme_tool_menu_bar_bg"), QColor(0xd4e7da)},
           {QStringLiteral("theme_tool_action_bar_fg"), QColor(0x204239)},
           {QStringLiteral("theme_station_route_bg"), QColor(0xf7fbf6)},
           {QStringLiteral("theme_station_route_fg"), QColor(0x19372f)},
           {QStringLiteral("theme_tool_sidebar_bg"), QColor(0x234b42)},
           {QStringLiteral("theme_tool_sidebar_fg"), QColor(0xe8f7ef)},
           {QStringLiteral("theme_status_bar_bg"), QColor(0xf7fbf7)},
           {QStringLiteral("theme_status_bar_fg"), QColor(0x345f54)},
           {QStringLiteral("theme_accent"), QColor(0xb84a24)},
       }},
      {QStringLiteral("熔岩信号"),
       {
           {QStringLiteral("theme_top_bar_bg"), QColor(0x1a130f)},
           {QStringLiteral("theme_top_bar_fg"), QColor(0xffe2bf)},
           {QStringLiteral("theme_tool_menu_bar_bg"), QColor(0x30221a)},
           {QStringLiteral("theme_tool_action_bar_fg"), QColor(0xf4dfc6)},
           {QStringLiteral("theme_station_route_bg"), QColor(0x241912)},
           {QStringLiteral("theme_station_route_fg"), QColor(0xffebd4)},
           {QStringLiteral("theme_tool_sidebar_bg"), QColor(0x17100d)},
           {QStringLiteral("theme_tool_sidebar_fg"), QColor(0xefd5b8)},
           {QStringLiteral("theme_status_bar_bg"), QColor(0x2a1c15)},
           {QStringLiteral("theme_status_bar_fg"), QColor(0xf1cfa5)},
           {QStringLiteral("theme_accent"), QColor(0xffb326)},
       }},
      {QStringLiteral("电子葡萄"),
       {
           {QStringLiteral("theme_top_bar_bg"), QColor(0x171225)},
           {QStringLiteral("theme_top_bar_fg"), QColor(0xe9dcff)},
           {QStringLiteral("theme_tool_menu_bar_bg"), QColor(0x2a1e46)},
           {QStringLiteral("theme_tool_action_bar_fg"), QColor(0xf0dcff)},
           {QStringLiteral("theme_station_route_bg"), QColor(0x211736)},
           {QStringLiteral("theme_station_route_fg"), QColor(0xf4e9ff)},
           {QStringLiteral("theme_tool_sidebar_bg"), QColor(0x150f23)},
           {QStringLiteral("theme_tool_sidebar_fg"), QColor(0xe2cfff)},
           {QStringLiteral("theme_status_bar_bg"), QColor(0x201733)},
           {QStringLiteral("theme_status_bar_fg"), QColor(0xd5c0ee)},
           {QStringLiteral("theme_accent"), QColor(0xff69b4)},
       }},
      {QStringLiteral("海盐苏打"),
       {
           {QStringLiteral("theme_top_bar_bg"), QColor(0xcfe7f0)},
           {QStringLiteral("theme_top_bar_fg"), QColor(0x123845)},
           {QStringLiteral("theme_tool_menu_bar_bg"), QColor(0x1b5670)},
           {QStringLiteral("theme_tool_action_bar_fg"), QColor(0xeff9fc)},
           {QStringLiteral("theme_station_route_bg"), QColor(0xf1f9fb)},
           {QStringLiteral("theme_station_route_fg"), QColor(0x163744)},
           {QStringLiteral("theme_tool_sidebar_bg"), QColor(0x0d4257)},
           {QStringLiteral("theme_tool_sidebar_fg"), QColor(0xe4f4fa)},
           {QStringLiteral("theme_status_bar_bg"), QColor(0xf6fbfd)},
           {QStringLiteral("theme_status_bar_fg"), QColor(0x2d5262)},
           {QStringLiteral("theme_accent"), QColor(0x006791)},
       }},
  };
  return presets;
}

QString shortThemeColorLabel(const QString& key)
{
  if (key == QLatin1String("theme_top_bar_bg"))
  {
    return QStringLiteral("顶部系统栏");
  }
  if (key == QLatin1String("theme_top_bar_fg"))
  {
    return QStringLiteral("系统栏文字");
  }
  if (key == QLatin1String("theme_tool_menu_bar_bg"))
  {
    return QStringLiteral("顶部工具栏");
  }
  if (key == QLatin1String("theme_tool_action_bar_fg"))
  {
    return QStringLiteral("工具栏文字");
  }
  if (key == QLatin1String("theme_station_route_bg"))
  {
    return QStringLiteral("站点/路线页");
  }
  if (key == QLatin1String("theme_station_route_fg"))
  {
    return QStringLiteral("路线页文字");
  }
  if (key == QLatin1String("theme_tool_sidebar_bg"))
  {
    return QStringLiteral("左侧工具组");
  }
  if (key == QLatin1String("theme_tool_sidebar_fg"))
  {
    return QStringLiteral("工具组文字");
  }
  if (key == QLatin1String("theme_status_bar_bg"))
  {
    return QStringLiteral("底部状态栏");
  }
  if (key == QLatin1String("theme_status_bar_fg"))
  {
    return QStringLiteral("状态栏文字");
  }
  if (key == QLatin1String("theme_accent"))
  {
    return QStringLiteral("强调色");
  }
  return key;
}

/** @brief 把很长的配置路径收成「盘符…\目录\文件名」，完整路径另放 tooltip。 */
QString compactPathText(const QString& path)
{
  const QString native = QDir::toNativeSeparators(path);
  if (native.size() <= 42)
  {
    return native;
  }
  const QFileInfo info(native);
  const QString fileName = info.fileName();
  const QString parentName = info.dir().dirName();
  QString tail = fileName;
  if (!parentName.isEmpty() && parentName.size() + fileName.size() + 1 <= 30)
  {
    tail = parentName + QDir::separator() + fileName;
  }
  QString prefix = native.left(3);
  if (!prefix.endsWith(QLatin1Char(':')) && !prefix.endsWith(QLatin1Char('\\')))
  {
    prefix.clear();
  }
  return prefix + QStringLiteral("…") + QDir::separator() + tail;
}

QFormLayout* makeForm(QFrame* card)
{
  auto* form = new QFormLayout(card);
  form->setContentsMargins(16, 14, 16, 14);
  form->setHorizontalSpacing(18);
  form->setVerticalSpacing(10);
  form->setLabelAlignment(Qt::AlignLeft | Qt::AlignVCenter);
  form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
  return form;
}

QLabel* makeChip(QWidget* parent)
{
  auto* chip = new QLabel(parent);
  chip->setFixedSize(12, 12);
  return chip;
}

void setChipColor(QLabel* chip, const QColor& color)
{
  if (chip == nullptr)
  {
    return;
  }
  const QColor border = color.lightnessF() > 0.78 ? QColor(QStringLiteral("#b9c3ce"))
                                                 : QColor(15, 23, 42, 52);
  chip->setStyleSheet(QStringLiteral("background:%1; border:1px solid rgba(%2,%3,%4,%5);"
                                     " border-radius:4px;")
                          .arg(color.name())
                          .arg(border.red())
                          .arg(border.green())
                          .arg(border.blue())
                          .arg(border.alpha()));
}

/** @brief 图例里的「选中框」：只画描边，不填色。 */
void setSelectionChipColor(QLabel* chip, const QColor& color)
{
  if (chip == nullptr)
  {
    return;
  }
  chip->setStyleSheet(QStringLiteral("background:transparent; border:1px dashed %1;"
                                     " border-radius:4px;")
                          .arg(color.name()));
}

QColor selectionColorForCanvas(const QColor& background)
{
  return background.lightnessF() < 0.5 ? QColor(QStringLiteral("#78c8ff"))
                                       : QColor(QStringLiteral("#1a6fd4"));
}

/** @brief 颜色按钮：左侧色块图标 + 右侧 #rrggbb 文本（与画布自定义颜色按钮一致）。 */
void setColorButton(QPushButton* button, const QColor& color, const QString& fallbackText)
{
  if (button == nullptr)
  {
    return;
  }
  if (!color.isValid())
  {
    button->setIcon(QIcon());
    button->setText(fallbackText);
    return;
  }
  QPixmap swatch(14, 14);
  swatch.fill(color);
  button->setIcon(QIcon(swatch));
  button->setIconSize(QSize(14, 14));
  button->setText(color.name());
}

/**
 * @brief 主题页的紧凑取色控件：界面配色用「色块 + 名称」，画布/点云用「名称 + #hex」。
 *
 * 仍继承 AntButton，因此既保留键盘焦点、点击与测试里的 AntButton 类型约定，
 * 也继续通过 text() 暴露当前颜色值（#rrggbb / #aarrggbb）。
 */
class ThemeColorButton final : public AntButton
{
public:
  ThemeColorButton(const QString& label, bool chipStyle, QWidget* parent = nullptr)
    : AntButton(QString(), parent)
    , label_(label)
    , chipStyle_(chipStyle)
  {
    setVariant(AntButton::Variant::Secondary);
    setCursor(Qt::PointingHandCursor);
    if (chipStyle_)
    {
      setFixedHeight(preferredHeight());
      // sizeHint 优先保持「色块 + 标签 + #hex」的完整宽度；窗口收窄到最小尺寸时
      // 允许被横向压缩并在 paintEvent 中省略文字，避免把栅格顶宽。
      setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
    }
    else
    {
      setFixedHeight(preferredHeight());
      setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    }
    setToolTip(label_);
  }

  QSize sizeHint() const override
  {
    const QFontMetrics labelMetrics(labelFont());
    if (!chipStyle_)
    {
      return QSize(4 + 14 + 7 + labelMetrics.horizontalAdvance(label_) + 4,
                   preferredHeight());
    }
    const QFontMetrics hexMetrics(hexFont());
    return QSize(6 + 12 + 6 + labelMetrics.horizontalAdvance(label_) + 5 +
                     hexMetrics.horizontalAdvance(text()) + 7,
                 preferredHeight());
  }

  QSize minimumSizeHint() const override
  {
    return chipStyle_ ? QSize(76, preferredHeight()) : QSize(22, preferredHeight());
  }

protected:
  void paintEvent(QPaintEvent* event) override
  {
    Q_UNUSED(event);
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, true);
    const QRectF bounds = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
    const bool enabled = isEnabled();
    const bool hovered = underMouse() && enabled;
    const bool pressed = isDown() && enabled;

    if (chipStyle_)
    {
      QColor fill(QStringLiteral("#f8fafc"));
      QColor border(QStringLiteral("#e1e7ee"));
      if (!enabled)
      {
        fill = QColor(QStringLiteral("#f5f7f9"));
        border = QColor(QStringLiteral("#e7ebef"));
      }
      else if (pressed)
      {
        fill = QColor(QStringLiteral("#e6f4ff"));
        border = QColor(QStringLiteral("#69a9ff"));
      }
      else if (hovered)
      {
        fill = QColor(QStringLiteral("#f3f8ff"));
        border = QColor(QStringLiteral("#91bfff"));
      }
      painter.setPen(QPen(border, 1.0));
      painter.setBrush(fill);
      painter.drawRoundedRect(bounds, 5.0, 5.0);

      const QRectF swatch(bounds.left() + 6.0, bounds.center().y() - 6.0, 12.0, 12.0);
      drawSwatch(painter, swatch, QColor(text().trimmed()), enabled);

      const QFontMetrics labelMetrics(labelFont());
      const QFontMetrics valueMetrics(hexFont());
      const qreal textLeft = swatch.right() + 6.0;
      // 与 sizeHint() 的 6 + 12 + 6 + 文本 + 5 + 7 布局逐像素对应，避免差 1px 时把 #hex 省略。
      const int textWidth = qMax(0, width() - 31);
      const QString shownLabel = labelMetrics.elidedText(label_, Qt::ElideRight, textWidth);
      const int shownLabelWidth = labelMetrics.horizontalAdvance(shownLabel);
      const int valueSpace = textWidth - shownLabelWidth - 5;
      const QString shownValue =
          valueSpace >= valueMetrics.horizontalAdvance(text()) ? text() : QString();
      const QRectF labelRect(textLeft, bounds.top(), shownLabelWidth + 2.0, bounds.height());
      const QRectF valueRect(textLeft + shownLabelWidth + 5.0, bounds.top(),
                             qMax(0, valueSpace) + 1.0, bounds.height());
      painter.setFont(labelFont());
      painter.setPen(enabled ? QColor(QStringLiteral("#27384a"))
                             : QColor(QStringLiteral("#98a4b2")));
      painter.drawText(labelRect, Qt::AlignVCenter | Qt::AlignLeft, shownLabel);
      painter.setFont(hexFont());
      painter.setPen(enabled ? QColor(QStringLiteral("#718096"))
                             : QColor(QStringLiteral("#aab3bf")));
      painter.drawText(valueRect, Qt::AlignVCenter | Qt::AlignLeft, shownValue);
    }
    else
    {
      if (enabled && (hovered || pressed))
      {
        painter.setPen(Qt::NoPen);
        painter.setBrush(pressed ? QColor(QStringLiteral("#e3f1ff"))
                                 : QColor(QStringLiteral("#f1f7fe")));
        painter.drawRoundedRect(bounds, 6.0, 6.0);
      }
      const QRectF swatch(bounds.left() + 4.0, bounds.center().y() - 7.0, 14.0, 14.0);
      drawSwatch(painter, swatch, QColor(text().trimmed()), enabled);
      painter.setFont(labelFont());
      if (!enabled)
      {
        painter.setPen(QColor(QStringLiteral("#a8b2bd")));
      }
      else
      {
        painter.setPen(hovered ? QColor(QStringLiteral("#1677ff"))
                               : QColor(QStringLiteral("#33475b")));
      }
      const qreal labelLeft = swatch.right() + 7.0;
      const QRectF labelRect(labelLeft, bounds.top(), bounds.right() - labelLeft - 2.0,
                             bounds.height());
      const QString shownLabel =
          QFontMetrics(labelFont()).elidedText(label_, Qt::ElideRight,
                                               qMax(0, static_cast<int>(labelRect.width())));
      painter.drawText(labelRect, Qt::AlignVCenter | Qt::AlignLeft, shownLabel);
    }

    if (hasFocus() && enabled)
    {
      painter.setPen(QPen(QColor(QStringLiteral("#1677ff")), 1.2));
      painter.setBrush(Qt::NoBrush);
      painter.drawRoundedRect(bounds.adjusted(1.2, 1.2, -1.2, -1.2), 5.0, 5.0);
    }
  }

private:
  int preferredHeight() const
  {
    const int base = chipStyle_ ? 28 : 27;
    return qMax(base, QFontMetrics(font()).height() + (chipStyle_ ? 8 : 9));
  }

  QFont labelFont() const
  {
    QFont result = font();
    if (chipStyle_)
    {
      result.setWeight(QFont::DemiBold);
    }
    return result;
  }
  QFont hexFont() const { return font(); }

  static void drawSwatch(QPainter& painter, const QRectF& swatch, const QColor& color,
                         bool enabled)
  {
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing, true);
    const QRectF inner = swatch.adjusted(1.5, 1.5, -1.5, -1.5);
    QPainterPath clip;
    clip.addRoundedRect(inner, 2.5, 2.5);
    painter.setClipPath(clip);
    painter.fillRect(inner, QColor(QStringLiteral("#ffffff")));
    if (color.isValid())
    {
      if (color.alpha() < 255)
      {
        const QColor light(QStringLiteral("#eef1f4"));
        const QColor dark(QStringLiteral("#d8dee5"));
        for (int y = 0; y < static_cast<int>(inner.height()); y += 4)
        {
          for (int x = 0; x < static_cast<int>(inner.width()); x += 4)
          {
            painter.fillRect(QRectF(inner.left() + x, inner.top() + y, 4.0, 4.0),
                             ((x / 4 + y / 4) % 2 == 0) ? light : dark);
          }
        }
      }
      painter.setOpacity(color.alphaF());
      painter.fillRect(inner, color);
      painter.setOpacity(1.0);
    }
    painter.restore();
    painter.save();
    painter.setPen(QPen(QColor(15, 23, 42, 56), 1.0));
    painter.setBrush(Qt::NoBrush);
    painter.drawRoundedRect(swatch.adjusted(0.5, 0.5, -0.5, -0.5), 3.0, 3.0);
    if (!enabled)
    {
      painter.setPen(Qt::NoPen);
      painter.setBrush(QColor(255, 255, 255, 122));
      painter.drawRoundedRect(swatch.adjusted(0.6, 0.6, -0.6, -0.6), 3.0, 3.0);
    }
    painter.restore();
  }

  QString label_;
  bool chipStyle_{false};
};

/**
 * @brief 界面配色按钮的自适应栅格：常规窗口 3 列，收窄到最小时自动切为 2 列。
 *
 * 这样 11 个颜色项（背景 + 对应文字 + 强调色）在 1040 宽默认卡片按参考图排成 3 列，
 * 在 920 宽最小卡片也不会把六个字的颜色名全部省略成「顶部系…」。
 */
class ThemePaletteGrid final : public QWidget
{
public:
  explicit ThemePaletteGrid(QWidget* parent = nullptr)
    : QWidget(parent)
  {
    grid_ = new QGridLayout(this);
    grid_->setContentsMargins(0, 0, 0, 0);
    grid_->setHorizontalSpacing(6);
    grid_->setVerticalSpacing(2);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
  }

  void addButton(QPushButton* button)
  {
    if (button == nullptr)
    {
      return;
    }
    button->setParent(this);
    buttons_.append(button);
    button->show();
    relayout(columnsForWidth(width()));
  }

protected:
  void resizeEvent(QResizeEvent* event) override
  {
    QWidget::resizeEvent(event);
    relayout(columnsForWidth(event->size().width()));
  }

private:
  static int columnsForWidth(int width)
  {
    return width > 0 && width < 318 ? 2 : 3;
  }

  void relayout(int columns)
  {
    if (columns == columns_ && laidOutCount_ == buttons_.size())
    {
      return;
    }
    while (QLayoutItem* item = grid_->takeAt(0))
    {
      delete item;
    }
    for (int column = 0; column < 4; ++column)
    {
      grid_->setColumnStretch(column, column < columns ? 1 : 0);
    }
    columns_ = columns;
    laidOutCount_ = buttons_.size();
    const int rowsPerColumn = (buttons_.size() + columns - 1) / columns;
    for (int i = 0; i < buttons_.size(); ++i)
    {
      if (columns == 3)
      {
        // 每列 4 项：第一列=系统栏+工具栏，第二列=站点/路线页+左侧工具组，第三列=状态栏+强调色。
        grid_->addWidget(buttons_.at(i), i % rowsPerColumn, i / rowsPerColumn);
      }
      else
      {
        // 两列时按原顺序逐项横排，保留纵向成对关系。
        grid_->addWidget(buttons_.at(i), i / columns, i % columns);
      }
    }
    updateGeometry();
  }

  QGridLayout* grid_{nullptr};
  QVector<QPushButton*> buttons_;
  int columns_{0};
  int laidOutCount_{0};
};

/** @brief 地图画布预览的数据：全部取自设置页当前编辑值，不读取任何全局配置。 */
struct CanvasPreviewState
{
  QColor canvas;
  QColor pointLow;
  QColor pointHigh;
  QColor station;
  QColor route;
  QColor label;
  double lineWidth{0.024};
  bool labelBold{true};
};

/**
 * @brief 主题页底部的实时画布预览。
 *
 * 用固定种子生成点云散点，再按当前点云低/高处色插值着色；路线、站点、选中框和
 * 站点名都直接取设置页正在编辑的颜色，因此改动任一控件都能马上在预览里看到。
 */
class CanvasPreviewWidget final : public QWidget
{
public:
  explicit CanvasPreviewWidget(QWidget* parent = nullptr)
    : QWidget(parent)
  {
    setObjectName(QStringLiteral("settingsCanvasPreviewCanvas"));
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    setFixedHeight(preferredHeight());
    setToolTip(QStringLiteral("实时预览：按当前编辑的画布、点云、站点、路线与站点名样式绘制。"));
  }

  QSize sizeHint() const override { return QSize(360, preferredHeight()); }

  void setState(const CanvasPreviewState& state)
  {
    state_ = state;
    update();
  }

protected:
  void paintEvent(QPaintEvent* event) override
  {
    Q_UNUSED(event);
    if (width() <= 4 || height() <= 4)
    {
      return;
    }
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, true);
    const QRectF box = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
    QPainterPath clip;
    clip.addRoundedRect(box, 6.0, 6.0);
    painter.save();
    painter.setClipPath(clip);
    painter.fillRect(box, QColor(QStringLiteral("#ffffff")));
    painter.fillRect(box, state_.canvas.isValid() ? state_.canvas : QColor(Qt::white));

    const qreal boxWidth = box.width();
    const qreal boxHeight = box.height();
    auto px = [&](qreal u) { return box.left() + u * boxWidth; };
    auto py = [&](qreal v) { return box.top() + v * boxHeight; };

    const QColor low = state_.pointLow.isValid() ? state_.pointLow : QColor(QStringLiteral("#1f4fb8"));
    const QColor high =
        state_.pointHigh.isValid() ? state_.pointHigh : QColor(QStringLiteral("#d1541a"));

    // 点云：按纵向高度在低处色与高处色之间插值，位置使用确定性伪随机数，重绘不抖动。
    const int dotCount = qBound(64, static_cast<int>(boxWidth / 6.0), 136);
    for (int i = 0; i < dotCount; ++i)
    {
      const qreal x = box.left() + 5.0 + unitNoise(i, 1) * qMax(1.0, boxWidth - 10.0);
      const qreal yRatio = 0.08 + unitNoise(i, 2) * 0.84;
      const qreal y = box.top() + yRatio * boxHeight;
      const qreal heightRatio = qBound<qreal>(0.0, 1.0 - yRatio + (unitNoise(i, 5) - 0.5) * 0.10, 1.0);
      QColor dotColor = mixColor(low, high, heightRatio);
      dotColor.setAlpha(qBound(105, 145 + static_cast<int>(unitNoise(i, 4) * 90.0), 245));
      const qreal radius = 0.85 + unitNoise(i, 3) * 0.65;
      painter.setPen(Qt::NoPen);
      painter.setBrush(dotColor);
      painter.drawEllipse(QPointF(x, y), radius, radius);
    }

    // 路线：参照参考图的折线节奏，使用三次贝塞尔曲线平滑过渡。
    QPainterPath route;
    route.moveTo(px(-0.03), py(0.69));
    route.lineTo(px(0.12), py(0.69));
    route.cubicTo(px(0.23), py(0.69), px(0.26), py(0.42), px(0.36), py(0.42));
    route.cubicTo(px(0.46), py(0.42), px(0.53), py(0.42), px(0.57), py(0.55));
    route.cubicTo(px(0.60), py(0.66), px(0.62), py(0.73), px(0.66), py(0.73));
    route.lineTo(px(0.75), py(0.73));
    route.cubicTo(px(0.82), py(0.73), px(0.84), py(0.36), px(0.90), py(0.36));
    route.lineTo(px(1.03), py(0.36));

    const QColor routeColor = state_.route.isValid() ? state_.route : QColor(QStringLiteral("#7a7f7b"));
    const qreal stroke =
        qBound<qreal>(2.2, 3.0 * (state_.lineWidth > 0.0 ? state_.lineWidth : 0.024) / 0.024, 7.0);
    painter.setBrush(Qt::NoBrush);
    painter.setPen(QPen(QColor(0, 0, 0, state_.canvas.lightnessF() < 0.5 ? 70 : 35),
                        stroke + 2.0, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    painter.drawPath(route);
    painter.setPen(QPen(routeColor, stroke, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    painter.drawPath(route);

    struct PreviewStation
    {
      qreal x;
      qreal y;
      const char* label;
    };
    const PreviewStation stations[] = {
        {0.14, 0.69, "A01 入库口"},
        {0.36, 0.42, "A02 分拣位"},
        {0.66, 0.73, "A03 出库口"},
        {0.90, 0.36, "A04 充电位"},
    };
    const int stationCount = static_cast<int>(sizeof(stations) / sizeof(stations[0]));
    const QColor stationColor =
        state_.station.isValid() ? state_.station : QColor(QStringLiteral("#396059"));
    const QColor selection = selectionColorForCanvas(state_.canvas);
    const QColor halo = state_.canvas.lightnessF() < 0.5 ? QColor(255, 255, 255, 205)
                                                         : QColor(15, 23, 42, 145);
    const qreal stationRadius = qBound<qreal>(3.3, boxHeight * 0.055, 5.2);

    painter.setPen(QPen(halo, 1.2));
    painter.setBrush(stationColor);
    for (int i = 0; i < stationCount; ++i)
    {
      const QPointF center(px(stations[i].x), py(stations[i].y));
      painter.drawEllipse(center, stationRadius, stationRadius);
    }

    // 选中框：第一个站点外围虚线环（与图例「选中框」同色）。
    const QPointF selectedCenter(px(stations[0].x), py(stations[0].y));
    QPen ring(selection, 1.6, Qt::CustomDashLine, Qt::RoundCap);
    ring.setDashPattern(QVector<qreal>{2.6, 2.0});
    painter.setPen(ring);
    painter.setBrush(Qt::NoBrush);
    painter.drawEllipse(selectedCenter, stationRadius + 4.6, stationRadius + 4.6);

    QFont labelFont = font();
    labelFont.setBold(state_.labelBold);
    painter.setFont(labelFont);
    painter.setPen(state_.label.isValid() ? state_.label : QColor(QStringLiteral("#396059")));
    const QFontMetricsF labelMetrics(labelFont);
    for (int i = 0; i < stationCount - 1; ++i)
    {
      const QString labelText = QString::fromUtf8(stations[i].label);
      const qreal textWidth = labelMetrics.horizontalAdvance(labelText);
      const qreal centerX = px(stations[i].x);
      const qreal left = qBound(box.left() + 6.0, centerX - textWidth / 2.0,
                                box.right() - 6.0 - textWidth);
      const qreal top = py(stations[i].y) - stationRadius - 5.0 - labelMetrics.height();
      if (top < box.top() + 2.0)
      {
        continue;
      }
      painter.drawText(QRectF(left, top, textWidth + 2.0, labelMetrics.height()),
                       Qt::AlignLeft | Qt::AlignVCenter, labelText);
    }
    painter.restore();

    painter.setPen(QPen(QColor(QStringLiteral("#d2dbe5")), 1.0));
    painter.setBrush(Qt::NoBrush);
    painter.drawRoundedRect(box, 6.0, 6.0);
  }

private:
  int preferredHeight() const
  {
    return qMax(108, QFontMetrics(font()).height() * 3 + 26);
  }

  static qreal unitNoise(int index, int channel)
  {
    const qreal value = std::sin((index + 1) * 12.9898 + channel * 78.233) * 43758.5453;
    return value - std::floor(value);
  }

  CanvasPreviewState state_;
};

QColor stateColor(const QString& text)
{
  if (text.contains(QStringLiteral("正常")) || text.contains(QStringLiteral("已连接")) ||
      text.contains(QStringLiteral("监听中")))
  {
    return QColor(QStringLiteral("#2e7d32"));
  }
  if (text.contains(QStringLiteral("延迟升高")) || text.contains(QStringLiteral("重连中")))
  {
    return QColor(QStringLiteral("#b26a00"));
  }
  if (text.contains(QStringLiteral("中断")) || text.contains(QStringLiteral("断链")))
  {
    return QColor(QStringLiteral("#c62828"));
  }
  return QColor(QStringLiteral("#7a8796"));
}

QString adapterTypeText(QNetworkInterface::InterfaceType type)
{
  switch (type)
  {
    case QNetworkInterface::Loopback:
      return QStringLiteral("回环");
    case QNetworkInterface::Virtual:
      return QStringLiteral("虚拟");
    case QNetworkInterface::Ethernet:
      return QStringLiteral("以太网");
    case QNetworkInterface::Wifi:
      return QStringLiteral("WiFi");
    case QNetworkInterface::Unknown:
      break;
    default:
      break;
  }
  return QStringLiteral("其他");
}

QString joinedPeers(const QStringList& peers)
{
  if (peers.isEmpty())
  {
    return QStringLiteral("无客户端");
  }
  if (peers.size() <= 3)
  {
    return peers.join(QStringLiteral("、"));
  }
  return QStringLiteral("%1 等 %2 个")
      .arg(peers.mid(0, 3).join(QStringLiteral("、")))
      .arg(peers.size());
}

void setTableItem(QTableWidget* table, int row, int column, const QString& text,
                  const QColor& color = QColor())
{
  if (table == nullptr)
  {
    return;
  }
  QTableWidgetItem* item = table->item(row, column);
  if (item == nullptr)
  {
    item = new QTableWidgetItem();
    item->setFlags(Qt::ItemIsSelectable | Qt::ItemIsEnabled);
    table->setItem(row, column, item);
  }
  item->setText(text);
  item->setForeground(color.isValid() ? QBrush(color) : QBrush(QColor(QStringLiteral("#35475a"))));
}

}  // namespace

SettingsDialog::SettingsDialog(const SettingsInitial& initial, QWidget* parent)
  : AntDialog(parent)
  , initial_(initial)
  , link_(initial.link)
{
  setObjectName(QStringLiteral("settingsDialog"));
  setDialogTitle(QStringLiteral("设置"));
  setDialogSubtitle(QStringLiteral("启动、网络、主题与字体的全局设置"));
  setCardSize(QSize(1040, 720));
  setMinimumCardSize(QSize(920, 640));
  setCardBackground(QColor(QStringLiteral("#f3f6f9")));
  setResizable(true);
  setCloseOnMaskClick(false);

  QColor configColor(initial_.canvasBackgroundConfig);
  if (!configColor.isValid())
  {
    configColor = QColor(view::defaultCanvasBackground());
  }
  canvasColor_ = QColor(initial_.canvasBackground);
  if (!canvasColor_.isValid())
  {
    canvasColor_ = configColor;
  }

  // 点云默认单色 #55aaff（浅蓝，白底上清晰）；渐变两色没有配置时按画布底色
  // 取一组对比色作种子，这样首次切到「高度渐变」就能看到有意义的低/高处颜色。
  const view::PointCloudDisplayColors autoPointColors = view::resolvePointCloudDisplayColors(
      canvasColor_, view::PointCloudColorMode::Auto, QColor(), QColor(), QColor());
  const QColor configuredSingle(initial_.pointColor);
  const QColor configuredLow(initial_.pointColorLow);
  const QColor configuredHigh(initial_.pointColorHigh);
  pointColor_ = configuredSingle.isValid() ? configuredSingle : view::defaultPointCloudColor();
  pointLowColor_ = configuredLow.isValid() ? configuredLow : autoPointColors.low;
  pointHighColor_ = configuredHigh.isValid() ? configuredHigh : autoPointColors.high;

  // 站点名标签默认 #396059；配置文件/本机覆盖值非法时回退默认。
  const QColor configuredLabel(initial_.labelColor);
  labelColor_ = configuredLabel.isValid() ? configuredLabel
                                           : QColor(view::defaultStationLabelColor());

  // 需求 7：站点球颜色与路线基色（同理回退到内置默认）。
  const QColor configuredStation(initial_.stationColor);
  stationColor_ = configuredStation.isValid() ? configuredStation
                                              : QColor(view::defaultStationColor());
  const QColor configuredRoute(initial_.routeColor);
  routeColor_ =
      configuredRoute.isValid() ? configuredRoute : QColor(view::defaultRouteColor());

  // 输入框/数字框/按钮/下拉框均已改为 Ant 风格自绘控件（AntBaseInput /
  // AntBaseDoubleSpinBox / AntButton / AntComboBox），下面的 QSS 不再覆盖
  // 这些控件的背景与边框。
  setStyleSheet(QStringLiteral(
      "QWidget#antDialogBody QLabel { color:#35475a; background:transparent; }"
      "QLabel[settingsRole=\"page\"] { font-size:16px; font-weight:600; color:#27384a; }"
      "QLabel[settingsRole=\"section\"] { font-size:14px; font-weight:600; color:#27384a; }"
      "QLabel[settingsRole=\"hint\"] { color:#7a8795; font-size:12px; }"
      "QLabel[settingsRole=\"error\"] { color:#c62828; font-size:12px; }"
      "QWidget#antDialogBody QLabel[settingsRole=\"cardTitle\"] { font-size:14px;"
      " font-weight:600; color:#27384a; background:transparent; }"
      "QWidget#antDialogBody QLabel[settingsRole=\"field\"] { color:#526274;"
      " background:transparent; }"
      "QWidget#antDialogBody QLabel[settingsRole=\"legend\"] { color:#526274;"
      " font-size:12px; background:transparent; }"
      "QWidget#antDialogBody QLabel[settingsRole=\"readonlyField\"] { color:#526274;"
      " background:#f8fafc; border:1px solid #dfe6ee; border-radius:6px; padding:0 10px; }"
      "QFrame#settingsCard, QFrame#settingsCanvasPreview { background:#ffffff;"
      " border:1px solid #e3e8ee; border-radius:8px; }"
      "QFrame#settingsStatusStrip { background:#f6f8fa; border:1px solid #e3e8ee;"
      " border-radius:8px; }"
      "QListWidget#settingsNav { background:#ffffff; border:1px solid #e3e8ee;"
      " border-radius:8px; padding:6px; outline:0; }"
      "QListWidget#settingsNav::item { padding:10px 12px; border-radius:6px;"
      " color:#4a5b6d; }"
      "QListWidget#settingsNav::item:hover { background:#f2f6fa; }"
      "QListWidget#settingsNav::item:selected { background:#e6f4ff; color:#1677ff;"
      " font-weight:600; }"
      "QTabWidget#settingsNetworkTabs::pane { border:1px solid #e3e8ee;"
      " border-radius:8px; background:#ffffff; top:-1px; }"
      "QTabWidget#settingsNetworkTabs QTabBar::tab { background:#edf1f5; color:#526274;"
      " padding:7px 18px; border:1px solid #dfe5ec; border-radius:6px; margin-right:6px; }"
      "QTabWidget#settingsNetworkTabs QTabBar::tab:selected { background:#ffffff;"
      " color:#1677ff; font-weight:600; border-color:#1677ff; }"
      "QWidget#antDialogBody QTableWidget { background:#ffffff; border:0; color:#35475a;"
      " gridline-color:#eef2f6; }"
      "QWidget#antDialogBody QTableWidget::item { padding:4px 6px; }"
      "QWidget#antDialogBody QTableWidget::item:selected { background:#e6f4ff; color:#27384a; }"
      "QWidget#antDialogBody QHeaderView::section { background:#f5f7f9; color:#657487;"
      " border:0; border-bottom:1px solid #e3e8ee; padding:6px; }"
      "QWidget#antDialogBody QScrollArea { background:transparent; border:0; }"));

  auto* bodyContainer = new QWidget(bodyWidget());
  bodyContainer->setObjectName(QStringLiteral("settingsBody"));
  auto* body = new QHBoxLayout(bodyContainer);
  body->setContentsMargins(0, 0, 0, 0);
  body->setSpacing(18);

  nav_ = new QListWidget(bodyContainer);
  nav_->setObjectName(QStringLiteral("settingsNav"));
  nav_->setFixedWidth(190);
  nav_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);

  pages_ = new QStackedWidget(bodyContainer);
  pages_->setObjectName(QStringLiteral("settingsPages"));
  pages_->addWidget(buildScrollPage(buildBasicPage()));
  pages_->addWidget(buildNetworkPage());
  QWidget* themeScroll = buildScrollPage(buildThemePage());
  themeScroll->setObjectName(QStringLiteral("settingsThemeScroll"));
  pages_->addWidget(themeScroll);
  pages_->addWidget(buildScrollPage(buildAboutPage()));

  const struct
  {
    const char* key;
    const char* title;
  } kPages[] = {{"basic", "基础设置"}, {"network", "网络"}, {"theme", "主题"}, {"about", "关于"}};
  for (const auto& page : kPages)
  {
    auto* item = new QListWidgetItem(QString::fromUtf8(page.title), nav_);
    item->setData(Qt::UserRole, QString::fromLatin1(page.key));
    item->setSizeHint(QSize(0, 40));
  }
  nav_->setCurrentRow(0);

  body->addWidget(nav_);
  body->addWidget(pages_, 1);
  contentLayout()->addWidget(bodyContainer, 1);

  auto* footerHint =
      new QLabel(QStringLiteral("主题（界面字体 / 界面配色 / 画布配色 / 点云颜色 / 站点名颜色）"
                                "保存后立即生效；启动页在下次启动生效"),
                 footerWidget());
  footerHint->setStyleSheet(QStringLiteral("color:#7a8795; background:transparent;"));
  footerHint->setProperty("settingsRole", QStringLiteral("hint"));
  actionLayout()->addWidget(footerHint);
  actionLayout()->addStretch(1);
  auto* cancelButton = new AntButton(QStringLiteral("取消"), footerWidget());
  cancelButton->setObjectName(QStringLiteral("settingsCancelButton"));
  cancelButton->setVariant(AntButton::Variant::Secondary);
  cancelButton_ = cancelButton;
  addFooterButton(cancelButton_);
  auto* saveButton = new AntButton(QStringLiteral("保存"), footerWidget());
  saveButton->setObjectName(QStringLiteral("settingsSaveButton"));
  saveButton->setVariant(AntButton::Variant::Primary);
  saveButton->setDefault(true);
  saveButton->setAutoDefault(true);
  saveButton_ = saveButton;
  addFooterButton(saveButton_);

  connect(nav_, &QListWidget::currentRowChanged, pages_, &QStackedWidget::setCurrentIndex);
  connect(cancelButton_, &QPushButton::clicked, this, &QDialog::reject);
  connect(saveButton_, &QPushButton::clicked, this, &SettingsDialog::accept);

  refreshLinkSnapshot();
  refreshAdapters();
  updateCanvasPreview();

  if (initial_.linkProvider)
  {
    statusTimer_ = new QTimer(this);
    statusTimer_->setInterval(1000);
    connect(statusTimer_, &QTimer::timeout, this, &SettingsDialog::refreshLinkSnapshot);
    statusTimer_->start();
  }
}

QWidget* SettingsDialog::buildScrollPage(QWidget* content)
{
  auto* scroll = new QScrollArea(this);
  scroll->setWidgetResizable(true);
  scroll->setFrameShape(QFrame::NoFrame);
  scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
  scroll->viewport()->setAutoFillBackground(false);
  scroll->setStyleSheet(QStringLiteral(
      "QScrollArea { background:transparent; border:0; }"
      "QScrollArea > QWidget > QWidget { background:transparent; }"));
  scroll->setWidget(content);
  return scroll;
}

QWidget* SettingsDialog::buildBasicPage()
{
  auto* page = new QWidget(this);
  page->setObjectName(QStringLiteral("settingsPageBasic"));
  auto* layout = new QVBoxLayout(page);
  layout->setContentsMargins(2, 2, 12, 12);
  layout->setSpacing(10);

  layout->addWidget(makePageTitle(QStringLiteral("基础设置"), page));
  layout->addWidget(makeSectionTitle(QStringLiteral("启动"), page));

  auto* startCard = makeCard(page);
  auto* startForm = makeForm(startCard);
  startPageCombo_ = new AntComboBox(startCard);
  startPageCombo_->setObjectName(QStringLiteral("settingsStartPage"));
  int selected = -1;
  for (int i = 0; i < initial_.startPages.size(); ++i)
  {
    const SettingsPageEntry& entry = initial_.startPages.at(i);
    startPageCombo_->addItem(entry.title, entry.key);
    if (entry.key == initial_.startPageKey)
    {
      selected = i;
    }
  }
  if (selected >= 0)
  {
    startPageCombo_->setCurrentIndex(selected);
  }
  startForm->addRow(QStringLiteral("启动时打开的页面"), startPageCombo_);
  layout->addWidget(startCard);
  startPageCombo_->setMaximumWidth(320);
  layout->addWidget(makeHint(
      QStringLiteral("只列出当前启用的模块页；保存后下次启动生效。启动后自动连接车体在「网络」页设置。"),
      page));

  layout->addSpacing(4);
  layout->addWidget(makeSectionTitle(QStringLiteral("路径"), page));

  auto* pathCard = makeCard(page);
  auto* pathForm = makeForm(pathCard);
  configPathLabel_ = makeValueLabel(pathCard, QStringLiteral("settingsConfigPath"));
  configPathLabel_->setText(initial_.configPath.isEmpty()
                                ? QStringLiteral("未找到（使用内置默认值）")
                                : QDir::toNativeSeparators(initial_.configPath));
  dataRootLabel_ = makeValueLabel(pathCard, QStringLiteral("settingsDataRoot"));
  dataRootLabel_->setText(initial_.dataRoot.isEmpty()
                              ? QStringLiteral("—")
                              : QDir::toNativeSeparators(initial_.dataRoot));
  pathForm->addRow(QStringLiteral("配置文件"), configPathLabel_);
  pathForm->addRow(QStringLiteral("数据目录"), dataRootLabel_);
  layout->addWidget(pathCard);
  layout->addWidget(makeHint(
      QStringLiteral("配置文件按 --display-config > --config > 程序目录 > 当前目录 > "
                     "用户配置目录的顺序查找；修改后重启生效。"),
      page));
  layout->addStretch(1);
  return page;
}

QWidget* SettingsDialog::buildNetworkPage()
{
  auto* page = new QWidget(this);
  page->setObjectName(QStringLiteral("settingsPageNetwork"));
  auto* layout = new QVBoxLayout(page);
  layout->setContentsMargins(2, 2, 12, 12);
  layout->setSpacing(10);

  layout->addWidget(makePageTitle(QStringLiteral("网络"), page));
  layout->addWidget(makeHint(
      QStringLiteral("车体链路、本机监听与本机网卡。只读展示本机网卡；车体（SRC）网卡 IP "
                     "需在车体侧修改。"),
      page));

  networkTabs_ = new QTabWidget(page);
  networkTabs_->setObjectName(QStringLiteral("settingsNetworkTabs"));
  networkTabs_->addTab(buildConnectionTab(), QStringLiteral("连接配置"));
  networkTabs_->addTab(buildAdapterTab(), QStringLiteral("本机网卡"));
  layout->addWidget(networkTabs_, 1);

  auto* strip = new QFrame(page);
  strip->setObjectName(QStringLiteral("settingsStatusStrip"));
  auto* stripLayout = new QHBoxLayout(strip);
  stripLayout->setContentsMargins(12, 7, 12, 7);
  stripLayout->setSpacing(14);
  linkStatusLabel_ = new QLabel(strip);
  linkStatusLabel_->setObjectName(QStringLiteral("settingsLinkStatusLabel"));
  linkStatusLabel_->setWordWrap(true);
  listenStatusLabel_ = new QLabel(strip);
  listenStatusLabel_->setObjectName(QStringLiteral("settingsLinkListenLabel"));
  listenStatusLabel_->setWordWrap(true);
  stripLayout->addWidget(linkStatusLabel_, 3);
  stripLayout->addWidget(listenStatusLabel_, 2);
  layout->addWidget(strip);
  return page;
}

QWidget* SettingsDialog::buildConnectionTab()
{
  auto* tab = new QWidget(this);
  tab->setObjectName(QStringLiteral("settingsNetworkConnectionTab"));
  auto* layout = new QHBoxLayout(tab);
  layout->setContentsMargins(12, 12, 12, 12);
  layout->setSpacing(14);

  auto* left = new QVBoxLayout();
  left->setSpacing(8);
  auto* tableHeader = new QHBoxLayout();
  tableHeader->addWidget(makeSectionTitle(QStringLiteral("连接状态"), tab));
  tableHeader->addStretch(1);
  auto* networkRefresh = new AntButton(QStringLiteral("刷新"), tab);
  networkRefresh->setObjectName(QStringLiteral("settingsNetworkRefresh"));
  networkRefresh->setVariant(AntButton::Variant::Secondary);
  networkRefreshButton_ = networkRefresh;
  tableHeader->addWidget(networkRefreshButton_);
  left->addLayout(tableHeader);

  connectionTable_ = new QTableWidget(2, 3, tab);
  connectionTable_->setObjectName(QStringLiteral("settingsConnectionTable"));
  connectionTable_->setHorizontalHeaderLabels(
      {QStringLiteral("对象"), QStringLiteral("地址"), QStringLiteral("状态")});
  connectionTable_->verticalHeader()->setVisible(false);
  connectionTable_->verticalHeader()->setDefaultSectionSize(30);
  connectionTable_->setEditTriggers(QAbstractItemView::NoEditTriggers);
  connectionTable_->setSelectionBehavior(QAbstractItemView::SelectRows);
  connectionTable_->setSelectionMode(QAbstractItemView::SingleSelection);
  connectionTable_->setShowGrid(false);
  connectionTable_->horizontalHeader()->setStretchLastSection(false);
  connectionTable_->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
  connectionTable_->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
  connectionTable_->horizontalHeader()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
  connectionTable_->setMinimumHeight(150);
  connectionTable_->setItem(0, 0, new QTableWidgetItem(QStringLiteral("车体网关")));
  connectionTable_->setItem(1, 0, new QTableWidgetItem(QStringLiteral("本机监听")));
  for (int row = 0; row < 2; ++row)
  {
    QTableWidgetItem* item = connectionTable_->item(row, 0);
    item->setFlags(Qt::ItemIsSelectable | Qt::ItemIsEnabled);
    QFont font = item->font();
    font.setBold(true);
    item->setFont(font);
  }
  left->addWidget(connectionTable_, 1);
  left->addWidget(makeHint(
      QStringLiteral("状态每 1 秒自动刷新；「连接 / 断开」立即生效，保存只记录默认目标。"),
      tab));
  layout->addLayout(left, 1);

  auto* card = makeCard(tab);
  card->setFixedWidth(290);
  auto* cardLayout = new QVBoxLayout(card);
  cardLayout->setContentsMargins(14, 12, 14, 12);
  cardLayout->setSpacing(8);
  connectionEditors_ = new QStackedWidget(card);
  connectionEditors_->setObjectName(QStringLiteral("settingsConnectionEditors"));
  connectionEditors_->addWidget(buildGatewayEditor());
  connectionEditors_->addWidget(buildListenEditor());
  cardLayout->addWidget(connectionEditors_, 1);
  layout->addWidget(card);

  connect(networkRefreshButton_, &QPushButton::clicked, this, &SettingsDialog::refreshLinkSnapshot);
  connect(connectionTable_, &QTableWidget::itemSelectionChanged, this, [this]() {
    const int row = connectionTable_->currentRow();
    if (row >= 0)
    {
      connectionEditors_->setCurrentIndex(row == 1 ? 1 : 0);
    }
  });
  connectionTable_->selectRow(0);
  return tab;
}

QWidget* SettingsDialog::buildGatewayEditor()
{
  auto* editor = new QWidget(this);
  editor->setObjectName(QStringLiteral("settingsGatewayEditor"));
  auto* layout = new QVBoxLayout(editor);
  layout->setContentsMargins(0, 0, 0, 0);
  layout->setSpacing(8);

  layout->addWidget(makeSectionTitle(QStringLiteral("车体网关"), editor));
  layout->addWidget(makeHint(QStringLiteral("TCP 客户端连接的目标地址。"), editor));

  auto* form = new QFormLayout();
  form->setContentsMargins(0, 4, 0, 4);
  form->setHorizontalSpacing(14);
  form->setVerticalSpacing(8);
  vehicleHostEdit_ = new AntBaseInput(editor);
  vehicleHostEdit_->setObjectName(QStringLiteral("settingsVehicleHost"));
  vehicleHostEdit_->setPlaceholderText(QStringLiteral("192.168.1.100"));
  vehicleHostEdit_->setText(initial_.vehicleHost);
  vehiclePortSpin_ = new AntBaseDoubleSpinBox(editor);
  vehiclePortSpin_->setObjectName(QStringLiteral("settingsVehiclePort"));
  vehiclePortSpin_->setDecimals(0);
  vehiclePortSpin_->setSingleStep(1);
  vehiclePortSpin_->setRange(1024, 65535);
  vehiclePortSpin_->setValue(initial_.vehiclePort >= 1024 && initial_.vehiclePort <= 65535
                                 ? initial_.vehiclePort
                                 : 9100);
  form->addRow(QStringLiteral("IP 地址"), vehicleHostEdit_);
  form->addRow(QStringLiteral("端口"), vehiclePortSpin_);
  layout->addLayout(form);

  autoConnectCheck_ = new QCheckBox(QStringLiteral("启动后自动连接"), editor);
  autoConnectCheck_->setObjectName(QStringLiteral("settingsAutoConnect"));
  autoConnectCheck_->setChecked(initial_.autoConnect);
  layout->addWidget(autoConnectCheck_);

  auto* buttonRow = new QHBoxLayout();
  auto* connectButton = new AntButton(QStringLiteral("连接"), editor);
  connectButton->setObjectName(QStringLiteral("settingsConnectButton"));
  connectButton->setVariant(AntButton::Variant::Primary);
  connectButton_ = connectButton;
  auto* disconnectButton = new AntButton(QStringLiteral("断开"), editor);
  disconnectButton->setObjectName(QStringLiteral("settingsDisconnectButton"));
  disconnectButton->setVariant(AntButton::Variant::Secondary);
  disconnectButton_ = disconnectButton;
  buttonRow->addWidget(connectButton_);
  buttonRow->addWidget(disconnectButton_);
  buttonRow->addStretch(1);
  layout->addLayout(buttonRow);

  gatewayErrorLabel_ = new QLabel(editor);
  gatewayErrorLabel_->setObjectName(QStringLiteral("settingsGatewayError"));
  gatewayErrorLabel_->setProperty("settingsRole", QStringLiteral("error"));
  gatewayErrorLabel_->setWordWrap(true);
  gatewayErrorLabel_->setVisible(false);
  layout->addWidget(gatewayErrorLabel_);

  gatewayLiveLabel_ = new QLabel(editor);
  gatewayLiveLabel_->setObjectName(QStringLiteral("settingsGatewayState"));
  gatewayLiveLabel_->setWordWrap(true);
  layout->addWidget(gatewayLiveLabel_);

  layout->addWidget(makeHint(
      QStringLiteral("车体网卡 IP 需在车体侧修改；这里只设置连接目标。连接成功后本程序会记住该地址。"),
      editor));
  layout->addStretch(1);

  connect(connectButton_, &QPushButton::clicked, this, &SettingsDialog::onConnectClicked);
  connect(disconnectButton_, &QPushButton::clicked, this, &SettingsDialog::disconnectRequested);
  connect(vehicleHostEdit_, &QLineEdit::textChanged, this, [this](const QString&) {
    clearGatewayError();
  });
  return editor;
}

QWidget* SettingsDialog::buildListenEditor()
{
  auto* editor = new QWidget(this);
  editor->setObjectName(QStringLiteral("settingsListenEditor"));
  auto* layout = new QVBoxLayout(editor);
  layout->setContentsMargins(0, 0, 0, 0);
  layout->setSpacing(8);

  layout->addWidget(makeSectionTitle(QStringLiteral("本机监听"), editor));
  layout->addWidget(makeHint(QStringLiteral("车体反向连接 / 调试用 TCP 服务端。"), editor));

  auto* form = new QFormLayout();
  form->setContentsMargins(0, 4, 0, 4);
  form->setHorizontalSpacing(14);
  form->setVerticalSpacing(8);
  listenAddressEdit_ = new AntBaseInput(editor);
  listenAddressEdit_->setObjectName(QStringLiteral("settingsListenAddress"));
  listenAddressEdit_->setPlaceholderText(QStringLiteral("0.0.0.0"));
  listenAddressEdit_->setText(initial_.listenAddress);
  listenPortSpin_ = new AntBaseDoubleSpinBox(editor);
  listenPortSpin_->setObjectName(QStringLiteral("settingsListenPort"));
  listenPortSpin_->setDecimals(0);
  listenPortSpin_->setSingleStep(1);
  listenPortSpin_->setRange(1024, 65535);
  listenPortSpin_->setValue(initial_.listenPort >= 1024 && initial_.listenPort <= 65535
                                ? initial_.listenPort
                                : 9201);
  form->addRow(QStringLiteral("绑定地址"), listenAddressEdit_);
  form->addRow(QStringLiteral("端口"), listenPortSpin_);
  layout->addLayout(form);

  listenStateLabel_ = new QLabel(editor);
  listenStateLabel_->setObjectName(QStringLiteral("settingsListenState"));
  listenStateLabel_->setWordWrap(true);
  layout->addWidget(listenStateLabel_);

  layout->addWidget(makeHint(
      QStringLiteral("留空 = 127.0.0.1；0.0.0.0 = 全部网卡。保存后立即按新地址重新监听；"
                     "ant_ui.json 写了 protocol.server 时，下次启动仍以文件为准。"),
      editor));
  layout->addStretch(1);
  return editor;
}

QWidget* SettingsDialog::buildAdapterTab()
{
  auto* tab = new QWidget(this);
  tab->setObjectName(QStringLiteral("settingsNetworkAdapterTab"));
  auto* layout = new QHBoxLayout(tab);
  layout->setContentsMargins(12, 12, 12, 12);
  layout->setSpacing(14);

  auto* left = new QVBoxLayout();
  left->setSpacing(8);
  auto* tableHeader = new QHBoxLayout();
  tableHeader->addWidget(makeSectionTitle(QStringLiteral("本机网卡"), tab));
  tableHeader->addStretch(1);
  auto* adapterRefresh = new AntButton(QStringLiteral("刷新"), tab);
  adapterRefresh->setObjectName(QStringLiteral("settingsAdapterRefresh"));
  adapterRefresh->setVariant(AntButton::Variant::Secondary);
  adapterRefreshButton_ = adapterRefresh;
  tableHeader->addWidget(adapterRefreshButton_);
  left->addLayout(tableHeader);

  adapterTable_ = new QTableWidget(0, 4, tab);
  adapterTable_->setObjectName(QStringLiteral("settingsAdapterTable"));
  adapterTable_->setHorizontalHeaderLabels({QStringLiteral("网卡"), QStringLiteral("类型"),
                                            QStringLiteral("IPv4 地址"), QStringLiteral("状态")});
  adapterTable_->verticalHeader()->setVisible(false);
  adapterTable_->verticalHeader()->setDefaultSectionSize(30);
  adapterTable_->setEditTriggers(QAbstractItemView::NoEditTriggers);
  adapterTable_->setSelectionBehavior(QAbstractItemView::SelectRows);
  adapterTable_->setSelectionMode(QAbstractItemView::SingleSelection);
  adapterTable_->setShowGrid(false);
  adapterTable_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
  adapterTable_->horizontalHeader()->setStretchLastSection(false);
  adapterTable_->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
  adapterTable_->horizontalHeader()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
  adapterTable_->horizontalHeader()->setSectionResizeMode(2, QHeaderView::Stretch);
  adapterTable_->horizontalHeader()->setSectionResizeMode(3, QHeaderView::ResizeToContents);
  left->addWidget(adapterTable_, 1);
  left->addWidget(makeHint(
      QStringLiteral("蓝色名称 = 车体可访问的本机地址。只读展示；程序不修改本机网络设置，"
                     "连车体时优先选择与车体同网段的网卡。"),
      tab));
  layout->addLayout(left, 1);

  auto* card = makeCard(tab);
  card->setFixedWidth(270);
  auto* cardLayout = new QVBoxLayout(card);
  cardLayout->setContentsMargins(14, 12, 14, 12);
  cardLayout->setSpacing(10);
  cardLayout->addWidget(makeSectionTitle(QStringLiteral("网卡详情"), card));
  auto* detailsForm = new QFormLayout();
  detailsForm->setContentsMargins(0, 4, 0, 4);
  detailsForm->setHorizontalSpacing(14);
  detailsForm->setVerticalSpacing(8);
  adapterNameLabel_ = makeValueLabel(card, QStringLiteral("settingsAdapterName"));
  adapterTypeLabel_ = makeValueLabel(card, QStringLiteral("settingsAdapterType"));
  adapterMacLabel_ = makeValueLabel(card, QStringLiteral("settingsAdapterMac"));
  adapterIpv4Label_ = makeValueLabel(card, QStringLiteral("settingsAdapterIpv4"));
  adapterMaskLabel_ = makeValueLabel(card, QStringLiteral("settingsAdapterMask"));
  adapterStateLabel_ = makeValueLabel(card, QStringLiteral("settingsAdapterState"));
  detailsForm->addRow(QStringLiteral("名称"), adapterNameLabel_);
  detailsForm->addRow(QStringLiteral("类型"), adapterTypeLabel_);
  detailsForm->addRow(QStringLiteral("MAC"), adapterMacLabel_);
  detailsForm->addRow(QStringLiteral("IPv4"), adapterIpv4Label_);
  detailsForm->addRow(QStringLiteral("子网掩码"), adapterMaskLabel_);
  detailsForm->addRow(QStringLiteral("状态"), adapterStateLabel_);
  cardLayout->addLayout(detailsForm);
  cardLayout->addWidget(makeHint(
      QStringLiteral("网关 / DNS 等系统级信息请到操作系统网络设置查看；本程序只读取 Qt "
                     "提供的网卡信息。"),
      card));
  cardLayout->addStretch(1);
  layout->addWidget(card);

  connect(adapterRefreshButton_, &QPushButton::clicked, this, &SettingsDialog::refreshAdapters);
  connect(adapterTable_, &QTableWidget::itemSelectionChanged, this, [this]() {
    applyAdapterSelection(adapterTable_->currentRow());
  });
  return tab;
}

QWidget* SettingsDialog::buildThemePage()
{
  auto* page = new QWidget(this);
  page->setObjectName(QStringLiteral("settingsPageTheme"));
  auto* layout = new QVBoxLayout(page);
  layout->setContentsMargins(0, 0, 6, 8);
  layout->setSpacing(0);

  layout->addWidget(makePageTitle(QStringLiteral("主题"), page));
  layout->addSpacing(8);

  // 参考布局：第一行「界面字体 / 界面配色」，第二行「地图画布 / 点云」，
  // 底部通栏为实时预览。详细配置说明收敛到标题/控件的 tooltip，默认窗口不滚动。
  // 四张卡片与底部预览共用同一个两列栅格，保证上下两行的左右列严格对齐。
  auto* cardGrid = new QGridLayout();
  cardGrid->setContentsMargins(0, 0, 0, 0);
  cardGrid->setHorizontalSpacing(12);
  cardGrid->setVerticalSpacing(12);
  cardGrid->setColumnStretch(0, 1);
  cardGrid->setColumnStretch(1, 1);

  // ---------- 界面字体 ----------
  auto* fontCard = makeCard(page);
  fontCard->setProperty("themeSection", QStringLiteral("font"));
  auto* fontLayout = new QVBoxLayout(fontCard);
  fontLayout->setContentsMargins(16, 14, 16, 14);
  fontLayout->setSpacing(8);

  auto* fontTitle = makeCardTitle(QStringLiteral("界面字体"), fontCard);
  fontTitle->setToolTip(
      QStringLiteral("字体和字号作用于所有界面控件（含列表、表格、日志），不含地图画布与标尺。"
                     "字号「保持默认」保留各控件原有层级；保存后立即应用到当前界面（无需重启）。"));
  fontLayout->addWidget(fontTitle);

  auto* fontGrid = new QGridLayout();
  fontGrid->setContentsMargins(0, 0, 0, 0);
  fontGrid->setHorizontalSpacing(12);
  fontGrid->setVerticalSpacing(8);
  fontGrid->setColumnMinimumWidth(0, 66);
  fontGrid->setColumnStretch(1, 1);

  fontFamilyCombo_ = new AntComboBox(fontCard);
  fontFamilyCombo_->setObjectName(QStringLiteral("settingsFontFamily"));
  fontFamilyCombo_->addItem(QStringLiteral("跟随系统（默认）"), QString());
  QFontDatabase fontDatabase;
  const QStringList families = fontDatabase.families();
  for (const QString& family : families)
  {
    fontFamilyCombo_->addItem(family, family);
  }
  const QString configuredFamily = initial_.fontFamily.trimmed();
  if (configuredFamily.isEmpty())
  {
    fontFamilyCombo_->setCurrentIndex(0);
  }
  else
  {
    int configuredIndex = fontFamilyCombo_->findData(configuredFamily);
    if (configuredIndex < 0)
    {
      // 配置里是现场机器特有的字体名：本机没装也保留为选项，避免保存时被悄悄清掉。
      fontFamilyCombo_->addItem(configuredFamily, configuredFamily);
      configuredIndex = fontFamilyCombo_->count() - 1;
    }
    fontFamilyCombo_->setCurrentIndex(configuredIndex);
  }
  fontFamilyCombo_->setMaxVisibleItems(20);
  fontFamilyCombo_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
  fontFamilyCombo_->setToolTip(
      QStringLiteral("保存到 ant_ui.json 的 display.font_family；「跟随系统」为空值。"));

  fontSizeSpin_ = new AntBaseDoubleSpinBox(fontCard);
  fontSizeSpin_->setObjectName(QStringLiteral("settingsFontSize"));
  fontSizeSpin_->setDecimals(0);
  fontSizeSpin_->setSingleStep(1);
  fontSizeSpin_->setRange(0, 999);
  fontSizeSpin_->setSpecialValueText(QStringLiteral("保持默认"));
  fontSizeSpin_->setValue(qBound(0, initial_.fontSize, 999));
  fontSizeSpin_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
  fontSizeSpin_->setToolTip(
      QStringLiteral("保存到 ant_ui.json 的 display.font_size（磅）；0 = 保持各控件原有字号层级。"));

  const QString fontConfigPath = QDir::toNativeSeparators(initial_.fontConfigPath);
  fontConfigPathLabel_ = new QLabel(
      initial_.fontConfigPath.isEmpty() ? QStringLiteral("未找到可写入的配置文件")
                                       : compactPathText(initial_.fontConfigPath),
      fontCard);
  fontConfigPathLabel_->setObjectName(QStringLiteral("settingsFontConfigPath"));
  fontConfigPathLabel_->setProperty("settingsRole", QStringLiteral("readonlyField"));
  fontConfigPathLabel_->setAlignment(Qt::AlignVCenter | Qt::AlignLeft);
  fontConfigPathLabel_->setMinimumHeight(32);
  fontConfigPathLabel_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
  fontConfigPathLabel_->setToolTip(
      (initial_.fontConfigPath.isEmpty() ? QStringLiteral("未找到可写入的配置文件")
                                        : fontConfigPath) +
      QStringLiteral("\n仅修改配置文件里的 display.font_family / display.font_size，"
                     "保留注释和其他设置。"));

  auto* fontFamilyLabel = makeFieldLabel(QStringLiteral("字体"), fontCard);
  fontFamilyLabel->setBuddy(fontFamilyCombo_);
  auto* fontSizeLabel = makeFieldLabel(QStringLiteral("字号（磅）"), fontCard);
  fontSizeLabel->setBuddy(fontSizeSpin_);
  auto* fontPathLabel = makeFieldLabel(QStringLiteral("保存位置"), fontCard);
  fontPathLabel->setBuddy(fontConfigPathLabel_);
  fontGrid->addWidget(fontFamilyLabel, 0, 0);
  fontGrid->addWidget(fontFamilyCombo_, 0, 1);
  fontGrid->addWidget(fontSizeLabel, 1, 0);
  fontGrid->addWidget(fontSizeSpin_, 1, 1);
  fontGrid->addWidget(fontPathLabel, 2, 0);
  fontGrid->addWidget(fontConfigPathLabel_, 2, 1);
  fontLayout->addLayout(fontGrid);

  cardGrid->addWidget(fontCard, 0, 0);

  // ---------- 界面配色 ----------
  auto* paletteCard = makeCard(page);
  paletteCard->setProperty("themeSection", QStringLiteral("palette"));
  auto* paletteLayout = new QVBoxLayout(paletteCard);
  paletteLayout->setContentsMargins(16, 10, 16, 10);
  paletteLayout->setSpacing(8);

  auto* paletteTitle = makeCardTitle(QStringLiteral("界面配色"), paletteCard);
  paletteTitle->setToolTip(
      QStringLiteral("界面配色对应 ant_ui.json 的 display.theme_*：顶部系统栏（自绘标题栏、"
                     "菜单栏及模块页签栏）、工具栏、站点/路线页、左侧工具组和底部状态栏。"
                     "颜色支持 #RRGGBB / #AARRGGBB；保存后下次启动仍生效。"));
  auto* presetCombo = new AntComboBox(paletteCard);
  presetCombo->setObjectName(QStringLiteral("settingsThemePreset"));
  presetCombo->setAccessibleName(QStringLiteral("主题预设"));
  presetCombo->setMinimumWidth(116);
  presetCombo->setFixedHeight(28);
  presetCombo->setToolTip(QStringLiteral("选择预设以预览区域配色，仍可单独调整每项颜色。"));
  presetCombo->addItem(QStringLiteral("自定义"));
  for (const ThemePreset& preset : themePresets())
  {
    presetCombo->addItem(preset.name);
  }
  auto* presetLabel = makeFieldLabel(QStringLiteral("主题预设"), paletteCard);
  presetLabel->setBuddy(presetCombo);
  auto* paletteHeader = new QHBoxLayout();
  paletteHeader->addWidget(paletteTitle);
  paletteHeader->addStretch(1);
  paletteHeader->addWidget(presetLabel);
  paletteHeader->addWidget(presetCombo);
  paletteLayout->addLayout(paletteHeader);

  const auto setThemeColor = [this](const ThemeColorOption& option, const QColor& color) {
    themeColors_.insert(option.key, color.toRgb());
    QPushButton* button = themeColorButtons_.value(option.key);
    setColorButton(button, color, option.defaultColor);
    const QString text = themeColorText(color);
    button->setText(text);
    button->setToolTip(QStringLiteral("display.%1 = %2\n%3\n支持 #RRGGBB / #AARRGGBB；"
                                     "点击选择颜色")
                           .arg(option.key, text, option.label));
  };
  const auto updatePresetSelection = [this, presetCombo]() {
    const auto& presets = themePresets();
    const auto match = std::find_if(presets.cbegin(), presets.cend(),
                                    [this](const ThemePreset& preset) {
                                      return preset.colors == themeColors_;
                                    });
    presetCombo->setCurrentIndex(match == presets.cend() ? 0
                                                        : int(match - presets.cbegin()) + 1);
  };

  auto* paletteGrid = new ThemePaletteGrid(paletteCard);
  const auto colorOptions = themeColorOptions();
  for (const ThemeColorOption& option : colorOptions)
  {
    QColor color(initial_.themeColors.value(option.key).trimmed());
    if (!color.isValid())
    {
      color = QColor(option.defaultColor);
    }
    auto* colorButton = new ThemeColorButton(shortThemeColorLabel(option.key), false, paletteCard);
    colorButton->setObjectName(QStringLiteral("settings_") + option.key);
    colorButton->setVariant(AntButton::Variant::Secondary);
    themeColorButtons_.insert(option.key, colorButton);
    setThemeColor(option, color);
    // 按「区域背景 + 区域文字」纵向成组；栅格在窄窗口自动从 3 列切到 2 列。
    paletteGrid->addButton(colorButton);
    connect(colorButton, &QPushButton::clicked, this,
            [this, option, setThemeColor, updatePresetSelection]() {
              const QColor chosen = QColorDialog::getColor(
                  themeColors_.value(option.key), this,
                  QStringLiteral("选择%1").arg(option.label), QColorDialog::ShowAlphaChannel);
              if (!chosen.isValid() || chosen.rgba() == themeColors_.value(option.key).rgba())
              {
                return;
              }
              setThemeColor(option, chosen);
              updatePresetSelection();
              emit themeColorsEdited(themeColors_);
            });
  }
  updatePresetSelection();
  connect(presetCombo, QOverload<int>::of(&QComboBox::activated), this,
          [this, colorOptions, setThemeColor](int index) {
            if (index <= 0 || index > themePresets().size())
            {
              return;
            }
            const ThemePreset& preset = themePresets().at(index - 1);
            for (const ThemeColorOption& option : colorOptions)
            {
              setThemeColor(option, preset.colors.value(option.key));
            }
            emit themeColorsEdited(themeColors_);
          });
  paletteLayout->addWidget(paletteGrid);
  paletteLayout->addStretch(1);
  cardGrid->addWidget(paletteCard, 0, 1);

  // ---------- 第二行：地图画布 / 点云 ----------
  auto* canvasCard = makeCard(page);
  canvasCard->setProperty("themeSection", QStringLiteral("canvas"));
  auto* canvasLayout = new QVBoxLayout(canvasCard);
  canvasLayout->setContentsMargins(16, 14, 16, 14);
  canvasLayout->setSpacing(7);

  auto* canvasTitle = makeCardTitle(QStringLiteral("地图画布"), canvasCard);
  canvasTitle->setToolTip(
      QStringLiteral("「跟随 ant_ui.json」使用 display.canvas_background（默认白色）；其它选项"
                     "会写入本机覆盖值并优先于配置文件。保存后立即应用到地图画布。"));
  canvasLayout->addWidget(canvasTitle);

  auto* canvasGrid = new QGridLayout();
  canvasGrid->setContentsMargins(0, 0, 0, 0);
  canvasGrid->setHorizontalSpacing(12);
  canvasGrid->setVerticalSpacing(6);
  canvasGrid->setColumnMinimumWidth(0, 66);
  canvasGrid->setColumnStretch(1, 1);

  canvasModeCombo_ = new AntComboBox(canvasCard);
  canvasModeCombo_->setObjectName(QStringLiteral("settingsCanvasMode"));
  canvasModeCombo_->addItem(QStringLiteral("跟随配置文件"), QString());
  canvasModeCombo_->addItem(QStringLiteral("深色画布 · #2b2f33"), QStringLiteral("#2b2f33"));
  canvasModeCombo_->addItem(QStringLiteral("浅色画布 · #a9a9a9"), QStringLiteral("#a9a9a9"));
  canvasModeCombo_->addItem(QStringLiteral("自定义颜色"), QStringLiteral("custom"));
  canvasModeCombo_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
  canvasModeCombo_->setToolTip(
      QStringLiteral("预设写入本机覆盖值；「跟随配置文件」使用 display.canvas_background。"));
  int modeIndex = 0;
  if (initial_.canvasOverridden)
  {
    const QString hex = canvasColor_.name();
    if (hex.compare(QStringLiteral("#2b2f33"), Qt::CaseInsensitive) == 0)
    {
      modeIndex = 1;
    }
    else if (hex.compare(QStringLiteral("#a9a9a9"), Qt::CaseInsensitive) == 0)
    {
      modeIndex = 2;
    }
    else
    {
      modeIndex = 3;
    }
  }
  canvasModeCombo_->setCurrentIndex(modeIndex);

  auto* canvasColorButton = new AntButton(QString(), canvasCard);
  canvasColorButton_ = canvasColorButton;
  canvasColorButton->setObjectName(QStringLiteral("settingsCanvasColorButton"));
  canvasColorButton->setVariant(AntButton::Variant::Secondary);
  canvasColorButton->setIconSize(QSize(16, 16));
  canvasColorButton->setFixedSize(34, 34);
  canvasColorButton->setToolTip(QStringLiteral("选择自定义画布底色"));
  canvasColorButton->setEnabled(modeIndex == 3);
  canvasColorButton->setVisible(modeIndex == 3);

  auto* canvasModeRow = new QHBoxLayout();
  canvasModeRow->setContentsMargins(0, 0, 0, 0);
  canvasModeRow->setSpacing(6);
  canvasModeRow->addWidget(canvasModeCombo_, 1);
  canvasModeRow->addWidget(canvasColorButton_, 0);
  auto* canvasModeLabel = makeFieldLabel(QStringLiteral("配色方案"), canvasCard);
  canvasModeLabel->setBuddy(canvasModeCombo_);
  canvasGrid->addWidget(canvasModeLabel, 0, 0);
  canvasGrid->addLayout(canvasModeRow, 0, 1);

  // 三个紧凑取色片：站点 / 站点名 / 路线（参考图的色块 + 名称 + #hex 形式）。
  auto* canvasChips = new QHBoxLayout();
  canvasChips->setContentsMargins(0, 0, 0, 0);
  canvasChips->setSpacing(6);

  auto* stationColorButton = new ThemeColorButton(QStringLiteral("站点"), true, canvasCard);
  stationColorButton->setObjectName(QStringLiteral("settingsStationColorButton"));
  stationColorButton->setVariant(AntButton::Variant::Secondary);
  stationColorButton_ = stationColorButton;
  setColorButton(stationColorButton_, stationColor_, view::defaultStationColor());
  stationColorButton_->setToolTip(QStringLiteral("display.station_color；点击修改站点颜色"));

  auto* labelColorButton = new ThemeColorButton(QStringLiteral("站点名"), true, canvasCard);
  labelColorButton->setObjectName(QStringLiteral("settingsLabelColorButton"));
  labelColorButton->setVariant(AntButton::Variant::Secondary);
  labelColorButton_ = labelColorButton;
  setColorButton(labelColorButton_, labelColor_, view::defaultStationLabelColor());
  labelColorButton_->setToolTip(
      QStringLiteral("display.label_color；点击修改站点名标签文字颜色"));

  auto* routeColorButton = new ThemeColorButton(QStringLiteral("路线"), true, canvasCard);
  routeColorButton->setObjectName(QStringLiteral("settingsRouteColorButton"));
  routeColorButton->setVariant(AntButton::Variant::Secondary);
  routeColorButton_ = routeColorButton;
  setColorButton(routeColorButton_, routeColor_, view::defaultRouteColor());
  routeColorButton_->setToolTip(QStringLiteral("display.route_color；点击修改路线基色"));

  canvasChips->addWidget(stationColorButton_);
  canvasChips->addWidget(labelColorButton_);
  canvasChips->addWidget(routeColorButton_);
  canvasChips->addStretch(1);
  // 与参考图一致：配色片从卡片左内边距起排，横跨标签列和字段列。
  canvasGrid->addLayout(canvasChips, 1, 0, 1, 2);

  // 需求 7/8 的路线线宽与名称加粗保留在卡片底部，避免为放控件额外拉高整页。
  auto* canvasStyleRow = new QHBoxLayout();
  canvasStyleRow->setContentsMargins(0, 0, 0, 0);
  canvasStyleRow->setSpacing(6);
  auto* lineWidthLabel = makeFieldLabel(QStringLiteral("路线线宽"), canvasCard);
  lineWidthSpin_ = new AntBaseDoubleSpinBox(canvasCard);
  lineWidthSpin_->setObjectName(QStringLiteral("settingsLineWidthSpin"));
  lineWidthSpin_->setDecimals(3);
  lineWidthSpin_->setRange(0.005, 0.5);
  lineWidthSpin_->setSingleStep(0.005);
  lineWidthSpin_->setSuffix(QStringLiteral(" m"));
  lineWidthSpin_->setValue(initial_.lineWidth > 0.0 ? initial_.lineWidth : 0.024);
  lineWidthSpin_->setFixedWidth(104);
  lineWidthSpin_->setToolTip(QStringLiteral("display.line_width（米）；默认 0.024"));
  lineWidthLabel->setBuddy(lineWidthSpin_);

  stationLabelBoldCheck_ = new QCheckBox(QStringLiteral("站点名称加粗"), canvasCard);
  stationLabelBoldCheck_->setObjectName(QStringLiteral("settingsStationLabelBoldCheck"));
  stationLabelBoldCheck_->setChecked(initial_.stationLabelBold);
  stationLabelBoldCheck_->setToolTip(QStringLiteral("display.station_label_bold；控制画布站点名称字重"));

  canvasStyleRow->addWidget(lineWidthLabel);
  canvasStyleRow->addWidget(lineWidthSpin_);
  canvasStyleRow->addSpacing(10);
  canvasStyleRow->addWidget(stationLabelBoldCheck_);
  canvasStyleRow->addStretch(1);
  canvasGrid->addLayout(canvasStyleRow, 2, 0, 1, 2);

  canvasLayout->addLayout(canvasGrid);
  cardGrid->addWidget(canvasCard, 1, 0);

  // ---------- 点云 ----------
  auto* pointCard = makeCard(page);
  pointCard->setProperty("themeSection", QStringLiteral("point"));
  auto* pointLayout = new QVBoxLayout(pointCard);
  pointLayout->setContentsMargins(16, 14, 16, 14);
  pointLayout->setSpacing(7);

  auto* pointTitle = makeCardTitle(QStringLiteral("点云"), pointCard);
  pointTitle->setToolTip(
      QStringLiteral("点云颜色可在 ant_ui.json 的 display.pointcloud_color* 中设置；设置窗口写入"
                     "本机覆盖值（param/pointcloud_color*）并优先于配置文件。单色用该色，"
                     "高度渐变用低处/高处两色，跟随画布按底色自动取对比色。保存后立即应用。"));
  pointLayout->addWidget(pointTitle);

  auto* pointGrid = new QGridLayout();
  pointGrid->setContentsMargins(0, 0, 0, 0);
  pointGrid->setHorizontalSpacing(12);
  pointGrid->setVerticalSpacing(7);
  pointGrid->setColumnMinimumWidth(0, 66);
  pointGrid->setColumnStretch(1, 1);

  pointColorModeCombo_ = new AntComboBox(pointCard);
  pointColorModeCombo_->setObjectName(QStringLiteral("settingsPointColorMode"));
  pointColorModeCombo_->addItem(
      QStringLiteral("单色（默认 #55aaff）"),
      view::pointCloudColorModeKey(view::PointCloudColorMode::Single));
  pointColorModeCombo_->addItem(
      QStringLiteral("高度渐变（自定义两色）"),
      view::pointCloudColorModeKey(view::PointCloudColorMode::Gradient));
  pointColorModeCombo_->addItem(
      QStringLiteral("跟随画布配色"),
      view::pointCloudColorModeKey(view::PointCloudColorMode::Auto));
  const view::PointCloudColorMode initialPointMode =
      view::pointCloudColorModeFromKey(initial_.pointColorMode);
  const int initialPointModeIndex =
      pointColorModeCombo_->findData(view::pointCloudColorModeKey(initialPointMode));
  pointColorModeCombo_->setCurrentIndex(qMax(0, initialPointModeIndex));
  pointColorModeCombo_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
  auto* pointModeLabel = makeFieldLabel(QStringLiteral("着色方式"), pointCard);
  pointModeLabel->setBuddy(pointColorModeCombo_);
  pointGrid->addWidget(pointModeLabel, 0, 0);
  pointGrid->addWidget(pointColorModeCombo_, 0, 1);

  auto* pointChipHost = new QWidget(pointCard);
  auto* pointChips = new QHBoxLayout(pointChipHost);
  pointChips->setContentsMargins(0, 0, 0, 0);
  pointChips->setSpacing(6);

  auto* pointColorButton = new ThemeColorButton(QStringLiteral("点云"), true, pointChipHost);
  pointColorButton->setObjectName(QStringLiteral("settingsPointColorButton"));
  pointColorButton->setVariant(AntButton::Variant::Secondary);
  pointColorButton_ = pointColorButton;
  auto* pointLowColorButton = new ThemeColorButton(QStringLiteral("低处"), true, pointChipHost);
  pointLowColorButton->setObjectName(QStringLiteral("settingsPointLowColorButton"));
  pointLowColorButton->setVariant(AntButton::Variant::Secondary);
  pointLowColorButton_ = pointLowColorButton;
  auto* pointHighColorButton = new ThemeColorButton(QStringLiteral("高处"), true, pointChipHost);
  pointHighColorButton->setObjectName(QStringLiteral("settingsPointHighColorButton"));
  pointHighColorButton->setVariant(AntButton::Variant::Secondary);
  pointHighColorButton_ = pointHighColorButton;

  pointModeHint_ = makeFieldLabel(QStringLiteral("自动取色 · 跟随画布对比"), pointChipHost);
  pointModeHint_->setObjectName(QStringLiteral("settingsPointModeHint"));
  pointModeHint_->setVisible(false);

  pointChips->addWidget(pointColorButton_);
  pointChips->addWidget(pointLowColorButton_);
  pointChips->addWidget(pointHighColorButton_);
  pointChips->addWidget(pointModeHint_);
  pointChips->addStretch(1);
  pointGrid->addWidget(pointChipHost, 1, 1);

  pointColorButton_->setToolTip(QStringLiteral("单色模式下的点云颜色"));
  pointLowColorButton_->setToolTip(QStringLiteral("高度渐变低处颜色"));
  pointHighColorButton_->setToolTip(QStringLiteral("高度渐变高处颜色"));

  pointLayout->addLayout(pointGrid);
  pointLayout->addStretch(1);
  cardGrid->addWidget(pointCard, 1, 1);

  // ---------- 地图画布预览 ----------
  canvasPreviewFrame_ = makeCard(page);
  canvasPreviewFrame_->setObjectName(QStringLiteral("settingsCanvasPreview"));
  canvasPreviewFrame_->setProperty("themeSection", QStringLiteral("preview"));
  canvasPreviewFrame_->setToolTip(
      QStringLiteral("预览按当前编辑值实时绘制；「选中框」颜色会随画布明暗自动选择高对比色。"
                     "保存后立即应用到地图画布与点云。"));
  auto* previewLayout = new QVBoxLayout(canvasPreviewFrame_);
  previewLayout->setContentsMargins(16, 14, 16, 14);
  previewLayout->setSpacing(8);

  canvasPreviewTitle_ = makeCardTitle(QStringLiteral("地图画布预览"), canvasPreviewFrame_);
  previewLayout->addWidget(canvasPreviewTitle_);

  canvasPreviewWidget_ = new CanvasPreviewWidget(canvasPreviewFrame_);
  previewLayout->addWidget(canvasPreviewWidget_);

  canvasChipLow_ = makeChip(canvasPreviewFrame_);
  canvasChipLow_->setObjectName(QStringLiteral("settingsPointLowChip"));
  canvasChipHigh_ = makeChip(canvasPreviewFrame_);
  canvasChipHigh_->setObjectName(QStringLiteral("settingsPointHighChip"));
  canvasChipSelection_ = makeChip(canvasPreviewFrame_);
  canvasChipSelection_->setObjectName(QStringLiteral("settingsSelectionChip"));
  canvasChipLabel_ = makeChip(canvasPreviewFrame_);
  canvasChipLabel_->setObjectName(QStringLiteral("settingsLabelColorChip"));
  canvasChipStation_ = makeChip(canvasPreviewFrame_);
  canvasChipStation_->setObjectName(QStringLiteral("settingsStationColorChip"));
  canvasChipRoute_ = makeChip(canvasPreviewFrame_);
  canvasChipRoute_->setObjectName(QStringLiteral("settingsRouteColorChip"));

  canvasLegendLowLabel_ = makeLegendLabel(QStringLiteral("点云低处"), canvasPreviewFrame_);
  canvasLegendHighLabel_ = makeLegendLabel(QStringLiteral("点云高处"), canvasPreviewFrame_);

  auto makeLegendItem = [this](QLabel* chip, QLabel* caption) -> QWidget* {
    auto* item = new QWidget(canvasPreviewFrame_);
    auto* itemLayout = new QHBoxLayout(item);
    itemLayout->setContentsMargins(0, 0, 0, 0);
    itemLayout->setSpacing(5);
    itemLayout->addWidget(chip);
    itemLayout->addWidget(caption);
    return item;
  };

  auto* legendRow = new QHBoxLayout();
  legendRow->setContentsMargins(0, 0, 0, 0);
  legendRow->setSpacing(16);
  legendRow->addWidget(makeLegendItem(canvasChipLow_, canvasLegendLowLabel_));
  canvasLegendHighItem_ = makeLegendItem(canvasChipHigh_, canvasLegendHighLabel_);
  legendRow->addWidget(canvasLegendHighItem_);
  legendRow->addWidget(
      makeLegendItem(canvasChipSelection_, makeLegendLabel(QStringLiteral("选中框"),
                                                           canvasPreviewFrame_)));
  legendRow->addWidget(
      makeLegendItem(canvasChipLabel_, makeLegendLabel(QStringLiteral("站点名"),
                                                       canvasPreviewFrame_)));
  legendRow->addWidget(
      makeLegendItem(canvasChipStation_, makeLegendLabel(QStringLiteral("站点"),
                                                         canvasPreviewFrame_)));
  legendRow->addWidget(
      makeLegendItem(canvasChipRoute_, makeLegendLabel(QStringLiteral("路线"),
                                                       canvasPreviewFrame_)));
  legendRow->addStretch(1);
  previewLayout->addLayout(legendRow);

  cardGrid->addWidget(canvasPreviewFrame_, 2, 0, 1, 2);
  layout->addLayout(cardGrid);
  layout->addStretch(1);

  // ---------- 交互与实时预览 ----------
  connect(canvasModeCombo_, static_cast<void (QComboBox::*)(int)>(&QComboBox::currentIndexChanged),
          this, [this](int) {
            const QString mode = canvasModeCombo_->currentData().toString();
            if (mode.isEmpty())
            {
              QColor config(initial_.canvasBackgroundConfig);
              canvasColor_ = config.isValid() ? config
                                              : QColor(view::defaultCanvasBackground());
            }
            else if (mode != QStringLiteral("custom"))
            {
              const QColor preset(mode);
              if (preset.isValid())
              {
                canvasColor_ = preset;
              }
            }
            canvasColorButton_->setEnabled(mode == QStringLiteral("custom"));
            updateCanvasPreview();
          });
  connect(canvasColorButton_, &QPushButton::clicked, this, [this]() {
    const QColor chosen = QColorDialog::getColor(canvasColor_, this, QStringLiteral("选择画布底色"));
    if (!chosen.isValid())
    {
      return;
    }
    canvasColor_ = chosen;
    if (canvasModeCombo_->currentData().toString() != QStringLiteral("custom"))
    {
      const QSignalBlocker blocker(canvasModeCombo_);
      canvasModeCombo_->setCurrentIndex(3);
    }
    canvasColorButton_->setEnabled(true);
    updateCanvasPreview();
  });
  connect(labelColorButton_, &QPushButton::clicked, this, [this]() {
    const QColor chosen =
        QColorDialog::getColor(labelColor_, this, QStringLiteral("选择站点名颜色"));
    if (!chosen.isValid())
    {
      return;
    }
    labelColor_ = chosen;
    setColorButton(labelColorButton_, labelColor_, view::defaultStationLabelColor());
    updateCanvasPreview();
  });
  connect(stationColorButton_, &QPushButton::clicked, this, [this]() {
    const QColor chosen =
        QColorDialog::getColor(stationColor_, this, QStringLiteral("选择站点颜色"));
    if (!chosen.isValid())
    {
      return;
    }
    stationColor_ = chosen;
    setColorButton(stationColorButton_, stationColor_, view::defaultStationColor());
    updateCanvasPreview();
  });
  connect(routeColorButton_, &QPushButton::clicked, this, [this]() {
    const QColor chosen =
        QColorDialog::getColor(routeColor_, this, QStringLiteral("选择路线颜色"));
    if (!chosen.isValid())
    {
      return;
    }
    routeColor_ = chosen;
    setColorButton(routeColorButton_, routeColor_, view::defaultRouteColor());
    updateCanvasPreview();
  });
  connect(lineWidthSpin_,
          static_cast<void (QDoubleSpinBox::*)(double)>(&QDoubleSpinBox::valueChanged), this,
          [this](double) { updateCanvasPreview(); });
  connect(stationLabelBoldCheck_, &QCheckBox::toggled, this,
          [this](bool) { updateCanvasPreview(); });

  connect(pointColorModeCombo_,
          static_cast<void (QComboBox::*)(int)>(&QComboBox::currentIndexChanged), this,
          [this](int) {
            updatePointColorControls();
            updateCanvasPreview();
          });
  connect(pointColorButton_, &QPushButton::clicked, this, [this]() {
    const QColor chosen =
        QColorDialog::getColor(pointColor_, this, QStringLiteral("选择点云颜色"));
    if (!chosen.isValid())
    {
      return;
    }
    pointColor_ = chosen;
    updatePointColorControls();
    updateCanvasPreview();
  });
  connect(pointLowColorButton_, &QPushButton::clicked, this, [this]() {
    const QColor chosen =
        QColorDialog::getColor(pointLowColor_, this, QStringLiteral("选择点云低处颜色"));
    if (!chosen.isValid())
    {
      return;
    }
    pointLowColor_ = chosen;
    updatePointColorControls();
    updateCanvasPreview();
  });
  connect(pointHighColorButton_, &QPushButton::clicked, this, [this]() {
    const QColor chosen =
        QColorDialog::getColor(pointHighColor_, this, QStringLiteral("选择点云高处颜色"));
    if (!chosen.isValid())
    {
      return;
    }
    pointHighColor_ = chosen;
    updatePointColorControls();
    updateCanvasPreview();
  });

  updatePointColorControls();
  return page;
}

QWidget* SettingsDialog::buildAboutPage()
{
  auto* page = new QWidget(this);
  page->setObjectName(QStringLiteral("settingsPageAbout"));
  auto* layout = new QVBoxLayout(page);
  layout->setContentsMargins(2, 2, 12, 12);
  layout->setSpacing(10);

  layout->addWidget(makePageTitle(QStringLiteral("关于"), page));
  layout->addWidget(makeSectionTitle(QStringLiteral("软件信息"), page));

  auto* card = makeCard(page);
  auto* form = makeForm(card);
  auto* appLabel = makeValueLabel(card, QStringLiteral("settingsAboutApp"));
  appLabel->setText(initial_.applicationName.isEmpty() ? QStringLiteral("ANT UI")
                                                       : initial_.applicationName);
  auto* qtLabel = makeValueLabel(card, QStringLiteral("settingsAboutQt"));
  qtLabel->setText(QStringLiteral("Qt %1").arg(initial_.qtVersion));
  auto* platformLabel = makeValueLabel(card, QStringLiteral("settingsAboutPlatform"));
  platformLabel->setText(initial_.platformName.isEmpty() ? QStringLiteral("—")
                                                          : initial_.platformName);
  form->addRow(QStringLiteral("程序名称"), appLabel);
  form->addRow(QStringLiteral("界面框架"), qtLabel);
  form->addRow(QStringLiteral("运行系统"), platformLabel);
  layout->addWidget(card);
  layout->addWidget(makeHint(
      QStringLiteral("配置文件与数据目录见「基础设置 → 路径」；版本与构建信息随发布包提供。"),
      page));
  layout->addStretch(1);
  return page;
}

void SettingsDialog::selectPage(const QString& key)
{
  if (nav_ == nullptr)
  {
    return;
  }
  for (int i = 0; i < nav_->count(); ++i)
  {
    QListWidgetItem* item = nav_->item(i);
    if (item != nullptr && item->data(Qt::UserRole).toString() == key)
    {
      nav_->setCurrentRow(i);
      return;
    }
  }
}

void SettingsDialog::selectNetworkEntry(const QString& key)
{
  selectPage(QStringLiteral("network"));
  if (connectionTable_ == nullptr)
  {
    return;
  }
  selectConnectionRow(key == QStringLiteral("listen") ? 1 : 0);
}

void SettingsDialog::selectConnectionRow(int row)
{
  if (connectionTable_ == nullptr || row < 0 || row >= connectionTable_->rowCount())
  {
    return;
  }
  connectionTable_->selectRow(row);
  connectionTable_->setCurrentCell(row, 0);
  if (connectionEditors_ != nullptr)
  {
    connectionEditors_->setCurrentIndex(row == 1 ? 1 : 0);
  }
}

SettingsValues SettingsDialog::values() const
{
  SettingsValues values;
  if (startPageCombo_ != nullptr)
  {
    values.startPageKey = startPageCombo_->currentData().toString();
  }
  if (autoConnectCheck_ != nullptr)
  {
    values.autoConnect = autoConnectCheck_->isChecked();
  }
  if (listenAddressEdit_ != nullptr)
  {
    values.listenAddress = listenAddressEdit_->text().trimmed();
  }
  if (listenPortSpin_ != nullptr)
  {
    values.listenPort = qRound(listenPortSpin_->value());
  }
  if (vehicleHostEdit_ != nullptr)
  {
    values.vehicleHost = vehicleHostEdit_->text().trimmed();
  }
  if (vehiclePortSpin_ != nullptr)
  {
    values.vehiclePort = qRound(vehiclePortSpin_->value());
  }
  if (fontFamilyCombo_ != nullptr)
  {
    values.fontFamily = fontFamilyCombo_->currentData().toString().trimmed();
  }
  if (fontSizeSpin_ != nullptr)
  {
    values.fontSize = qRound(fontSizeSpin_->value());
  }
  for (const ThemeColorOption& option : themeColorOptions())
  {
    const QColor color = themeColors_.value(option.key);
    if (color.isValid())
    {
      values.themeColors.insert(option.key, themeColorText(color));
    }
  }
  if (canvasModeCombo_ != nullptr)
  {
    values.canvasFollowConfig = canvasModeCombo_->currentData().toString().isEmpty();
    const QColor color = currentCanvasColor();
    values.canvasBackground = color.isValid() ? color.name() : QString();
  }
  if (labelColor_.isValid())
  {
    values.labelColor = labelColor_.name();
  }
  // 需求 7/8：站点颜色、路线颜色、路线线宽、站点名称加粗。
  if (stationColor_.isValid())
  {
    values.stationColor = stationColor_.name();
  }
  if (routeColor_.isValid())
  {
    values.routeColor = routeColor_.name();
  }
  if (lineWidthSpin_ != nullptr)
  {
    values.lineWidth = lineWidthSpin_->value();
  }
  if (stationLabelBoldCheck_ != nullptr)
  {
    values.stationLabelBold = stationLabelBoldCheck_->isChecked();
  }
  if (pointColorModeCombo_ != nullptr)
  {
    values.pointColorMode = currentPointColorModeKey();
  }
  if (pointColor_.isValid())
  {
    values.pointColor = pointColor_.name();
  }
  if (pointLowColor_.isValid())
  {
    values.pointColorLow = pointLowColor_.name();
  }
  if (pointHighColor_.isValid())
  {
    values.pointColorHigh = pointHighColor_.name();
  }
  return values;
}

void SettingsDialog::accept()
{
  if (autoConnectCheck_ != nullptr && autoConnectCheck_->isChecked() &&
      (vehicleHostEdit_ == nullptr || vehicleHostEdit_->text().trimmed().isEmpty()))
  {
    selectPage(QStringLiteral("network"));
    if (networkTabs_ != nullptr)
    {
      networkTabs_->setCurrentIndex(0);
    }
    selectConnectionRow(0);
    setGatewayError(QStringLiteral("勾选「启动后自动连接」需要填写车体网关 IP。"));
    if (vehicleHostEdit_ != nullptr)
    {
      vehicleHostEdit_->setFocus();
    }
    return;
  }
  QDialog::accept();
}

void SettingsDialog::hideEvent(QHideEvent* event)
{
  if (statusTimer_ != nullptr)
  {
    statusTimer_->stop();
  }
  AntDialog::hideEvent(event);
}

void SettingsDialog::refreshLinkSnapshot()
{
  if (initial_.linkProvider)
  {
    link_ = initial_.linkProvider();
  }
  if (connectionTable_ == nullptr || connectionTable_->rowCount() < 2)
  {
    return;
  }

  const QString gatewayAddress =
      link_.endpoint.isEmpty() ? QStringLiteral("未配置") : link_.endpoint;
  QString gatewayState;
  if (link_.connected)
  {
    gatewayState = link_.linkState;
  }
  else if (link_.autoReconnect)
  {
    gatewayState = QStringLiteral("未连接（自动重连中）");
  }
  else
  {
    gatewayState = QStringLiteral("未连接");
  }
  setTableItem(connectionTable_, 0, 1, gatewayAddress);
  setTableItem(connectionTable_, 0, 2, gatewayState, stateColor(gatewayState));

  const QString endpointShort = link_.listenEndpoint.isEmpty()
                                    ? (link_.listening ? QStringLiteral("监听中")
                                                       : QStringLiteral("未监听"))
                                    : link_.listenEndpoint;
  const QString listenState = link_.listening ? QStringLiteral("监听中") : QStringLiteral("未监听");
  setTableItem(connectionTable_, 1, 1, endpointShort);
  setTableItem(connectionTable_, 1, 2, listenState, stateColor(listenState));

  if (gatewayLiveLabel_ != nullptr)
  {
    QStringList lines;
    if (link_.endpoint.isEmpty())
    {
      lines.append(QStringLiteral("当前状态：未配置车体网关"));
    }
    else
    {
      lines.append(QStringLiteral("当前状态：%1 · %2")
                       .arg(gatewayState,
                            link_.connected ? link_.protocol : QStringLiteral("—")));
      if (link_.connected && link_.rttMs >= 0)
      {
        QString detail = QStringLiteral("RTT %1/%2 ms · 抖动 %3 ms")
                             .arg(link_.rttMs)
                             .arg(link_.maxRttMs)
                             .arg(link_.jitterMs);
        if (!link_.capabilities.isEmpty() && link_.capabilities != QStringLiteral("—"))
        {
          detail += QStringLiteral(" · %1").arg(link_.capabilities);
        }
        lines.append(detail);
      }
    }
    gatewayLiveLabel_->setText(lines.join(QLatin1Char('\n')));
  }

  if (linkStatusLabel_ != nullptr)
  {
    QString linkText;
    if (!link_.endpoint.isEmpty())
    {
      linkText = QStringLiteral("车体：%1 · %2").arg(link_.endpoint, link_.linkState);
      if (link_.connected && link_.rttMs >= 0)
      {
        linkText += QStringLiteral(" · RTT %1/%2 ms").arg(link_.rttMs).arg(link_.maxRttMs);
      }
    }
    else
    {
      linkText = QStringLiteral("车体：未配置");
    }
    linkStatusLabel_->setText(linkText);
    linkStatusLabel_->setStyleSheet(
        QStringLiteral("color:%1; background:transparent; font-size:12px;")
            .arg(stateColor(link_.endpoint.isEmpty() ? QString() : link_.linkState).name()));
  }
  if (listenStatusLabel_ != nullptr)
  {
    listenStatusLabel_->setText(QStringLiteral("本机监听：%1 · 客户端 %2")
                                    .arg(endpointShort)
                                    .arg(link_.serverPeers.size()));
    listenStatusLabel_->setStyleSheet(
        QStringLiteral("color:%1; background:transparent; font-size:12px;")
            .arg(link_.listening ? QStringLiteral("#2e7d32") : QStringLiteral("#7a8796")));
  }
  if (listenStateLabel_ != nullptr)
  {
    listenStateLabel_->setText(QStringLiteral("当前状态：%1\n已连接客户端：%2")
                                   .arg(link_.listening ? (link_.listenState.isEmpty()
                                                               ? QStringLiteral("监听中")
                                                               : link_.listenState)
                                                        : QStringLiteral("未监听"))
                                   .arg(joinedPeers(link_.serverPeers)));
  }
  if (disconnectButton_ != nullptr)
  {
    disconnectButton_->setEnabled(link_.connected);
  }
}

void SettingsDialog::refreshAdapters()
{
  if (adapterTable_ == nullptr)
  {
    return;
  }
  const QString previous =
      (adapterTable_->currentRow() >= 0 && adapterTable_->currentRow() < adapterRows_.size())
          ? adapterRows_.at(adapterTable_->currentRow()).name
          : QString();
  adapterRows_.clear();

  const QString recommended = initial_.recommendedLocalIp.trimmed();
  const QList<QNetworkInterface> interfaces = QNetworkInterface::allInterfaces();
  for (const QNetworkInterface& iface : interfaces)
  {
    if (!iface.isValid() || iface.name().isEmpty())
    {
      continue;
    }
    AdapterRow row;
    row.name = iface.name();
    row.typeText = adapterTypeText(iface.type());
    row.macText = iface.hardwareAddress().isEmpty() ? QStringLiteral("—")
                                                    : iface.hardwareAddress();

    QStringList ipv4;
    QString netmask;
    bool recommendedHit = false;
    const QList<QNetworkAddressEntry> entries = iface.addressEntries();
    for (const QNetworkAddressEntry& entry : entries)
    {
      if (entry.ip().protocol() != QAbstractSocket::IPv4Protocol)
      {
        continue;
      }
      const QString ip = entry.ip().toString();
      ipv4.append(ip);
      if (netmask.isEmpty())
      {
        netmask = entry.netmask().toString();
      }
      if (!recommended.isEmpty() && ip == recommended)
      {
        recommendedHit = true;
      }
    }
    row.ipv4Text = ipv4.isEmpty() ? QStringLiteral("—") : ipv4.join(QStringLiteral(", "));
    row.netmaskText = netmask.isEmpty() ? QStringLiteral("—") : netmask;
    row.recommended = recommendedHit;

    const QNetworkInterface::InterfaceFlags flags = iface.flags();
    QString state;
    if (iface.type() == QNetworkInterface::Loopback)
    {
      state = QStringLiteral("回环");
    }
    else if (iface.type() == QNetworkInterface::Virtual)
    {
      state = QStringLiteral("虚拟网卡");
    }
    else if (!(flags & QNetworkInterface::IsUp))
    {
      state = QStringLiteral("未启用");
    }
    else if (!(flags & QNetworkInterface::IsRunning))
    {
      state = QStringLiteral("未运行");
    }
    else
    {
      state = QStringLiteral("已启用");
    }
    row.stateText = state;
    adapterRows_.append(row);  }

  std::stable_sort(adapterRows_.begin(), adapterRows_.end(),
                   [](const AdapterRow& a, const AdapterRow& b) {
                     const bool aVirtual = a.typeText.contains(QStringLiteral("虚拟")) ||
                                           a.typeText.contains(QStringLiteral("回环"));
                     const bool bVirtual = b.typeText.contains(QStringLiteral("虚拟")) ||
                                           b.typeText.contains(QStringLiteral("回环"));
                     if (aVirtual != bVirtual)
                     {
                       return !aVirtual;
                     }
                     return QString::localeAwareCompare(a.name, b.name) < 0;
                   });

  adapterTable_->setRowCount(adapterRows_.size());
  int selected = -1;
  for (int i = 0; i < adapterRows_.size(); ++i)
  {
    const AdapterRow& row = adapterRows_.at(i);
    setTableItem(adapterTable_, i, 0, row.name,
                 row.recommended ? QColor(QStringLiteral("#1677ff")) : QColor());
    setTableItem(adapterTable_, i, 1, row.typeText);
    setTableItem(adapterTable_, i, 2, row.ipv4Text);
    setTableItem(adapterTable_, i, 3, row.stateText,
                 row.recommended ? QColor(QStringLiteral("#2e7d32")) : QColor());
    if (!previous.isEmpty() && row.name == previous)
    {
      selected = i;
    }
  }
  if (selected < 0 && !adapterRows_.isEmpty())
  {
    selected = 0;
  }
  if (selected >= 0)
  {
    adapterTable_->selectRow(selected);
  }
  applyAdapterSelection(selected);
}

void SettingsDialog::applyAdapterSelection(int row)
{
  const QString empty = QStringLiteral("—");
  if (row < 0 || row >= adapterRows_.size())
  {
    if (adapterNameLabel_ != nullptr)
    {
      adapterNameLabel_->setText(adapterRows_.isEmpty() ? QStringLiteral("未发现可用网卡") : empty);
      adapterTypeLabel_->setText(empty);
      adapterMacLabel_->setText(empty);
      adapterIpv4Label_->setText(empty);
      adapterMaskLabel_->setText(empty);
      adapterStateLabel_->setText(empty);
    }
    return;
  }
  const AdapterRow& adapter = adapterRows_.at(row);
  if (adapterNameLabel_ != nullptr)
  {
    adapterNameLabel_->setText(adapter.name);
    adapterTypeLabel_->setText(adapter.typeText);
    adapterMacLabel_->setText(adapter.macText);
    adapterIpv4Label_->setText(adapter.ipv4Text);
    adapterMaskLabel_->setText(adapter.netmaskText);
    adapterStateLabel_->setText(adapter.recommended
                                    ? QStringLiteral("%1 · 对外地址").arg(adapter.stateText)
                                    : adapter.stateText);
  }
}

void SettingsDialog::updateCanvasPreview()
{
  if (canvasPreviewFrame_ == nullptr)
  {
    return;
  }
  const QColor background = currentCanvasColor();
  const view::PointCloudColorMode pointMode =
      view::pointCloudColorModeFromKey(currentPointColorModeKey());
  const view::PointCloudDisplayColors pointColors = view::resolvePointCloudDisplayColors(
      background, pointMode, pointColor_, pointLowColor_, pointHighColor_);
  const QColor selection = selectionColorForCanvas(background);
  const bool singlePoint = pointMode == view::PointCloudColorMode::Single;

  setChipColor(canvasChipLow_, pointColors.low);
  setChipColor(canvasChipHigh_, pointColors.high);
  setSelectionChipColor(canvasChipSelection_, selection);
  setChipColor(canvasChipLabel_, labelColor_);
  setChipColor(canvasChipStation_, stationColor_);
  setChipColor(canvasChipRoute_, routeColor_);
  if (stationColorButton_ != nullptr)
  {
    stationColorButton_->setToolTip(
        QStringLiteral("display.station_color = %1\n点击修改站点颜色").arg(stationColor_.name()));
  }
  if (labelColorButton_ != nullptr)
  {
    labelColorButton_->setToolTip(
        QStringLiteral("display.label_color = %1\n点击修改站点名标签文字颜色").arg(labelColor_.name()));
  }
  if (routeColorButton_ != nullptr)
  {
    routeColorButton_->setToolTip(
        QStringLiteral("display.route_color = %1\n点击修改路线基色").arg(routeColor_.name()));
  }
  if (canvasLegendLowLabel_ != nullptr)
  {
    canvasLegendLowLabel_->setText(singlePoint ? QStringLiteral("点云")
                                               : QStringLiteral("点云低处"));
  }
  if (canvasLegendHighItem_ != nullptr)
  {
    canvasLegendHighItem_->setVisible(!singlePoint);
  }

  if (auto* preview = static_cast<CanvasPreviewWidget*>(canvasPreviewWidget_))
  {
    CanvasPreviewState state;
    state.canvas = background;
    state.pointLow = pointColors.low;
    state.pointHigh = pointColors.high;
    state.station = stationColor_;
    state.route = routeColor_;
    state.label = labelColor_;
    state.lineWidth = lineWidthSpin_ != nullptr ? lineWidthSpin_->value() : 0.024;
    state.labelBold = stationLabelBoldCheck_ != nullptr ? stationLabelBoldCheck_->isChecked()
                                                       : true;
    preview->setState(state);
  }

  if (canvasColorButton_ != nullptr)
  {
    QPixmap swatch(16, 16);
    swatch.fill(background);
    canvasColorButton_->setIcon(QIcon(swatch));
    canvasColorButton_->setIconSize(QSize(16, 16));
    canvasColorButton_->setText(QString());
    canvasColorButton_->setToolTip(
        QStringLiteral("选择自定义画布底色 · %1").arg(background.name()));
  }
  if (canvasModeCombo_ != nullptr)
  {
    const int customIndex = canvasModeCombo_->findData(QStringLiteral("custom"));
    if (customIndex >= 0)
    {
      const bool custom = canvasModeCombo_->currentData().toString() == QStringLiteral("custom");
      canvasModeCombo_->setItemText(
          customIndex,
          custom ? QStringLiteral("自定义 · %1").arg(background.name())
                 : QStringLiteral("自定义颜色"));
      if (canvasColorButton_ != nullptr)
      {
        canvasColorButton_->setEnabled(custom);
        canvasColorButton_->setVisible(custom);
      }
    }
  }
}

QColor SettingsDialog::currentCanvasColor() const
{
  QColor config(initial_.canvasBackgroundConfig);
  if (!config.isValid())
  {
    config = QColor(view::defaultCanvasBackground());
  }
  if (canvasModeCombo_ == nullptr)
  {
    return canvasColor_.isValid() ? canvasColor_ : config;
  }
  const QString mode = canvasModeCombo_->currentData().toString();
  if (mode.isEmpty())
  {
    return config;
  }
  if (mode == QStringLiteral("custom"))
  {
    return canvasColor_.isValid() ? canvasColor_ : config;
  }
  const QColor preset(mode);
  return preset.isValid() ? preset : config;
}

QString SettingsDialog::currentPointColorModeKey() const
{
  if (pointColorModeCombo_ == nullptr)
  {
    return view::pointCloudColorModeKey(view::PointCloudColorMode::Single);
  }
  return view::pointCloudColorModeKey(
      view::pointCloudColorModeFromKey(pointColorModeCombo_->currentData().toString()));
}

void SettingsDialog::updatePointColorControls()
{
  if (pointColorModeCombo_ == nullptr)
  {
    return;
  }
  const view::PointCloudColorMode mode =
      view::pointCloudColorModeFromKey(pointColorModeCombo_->currentData().toString());
  if (pointColorButton_ != nullptr)
  {
    pointColorButton_->setEnabled(mode == view::PointCloudColorMode::Single);
    pointColorButton_->setVisible(mode == view::PointCloudColorMode::Single);
  }
  if (pointLowColorButton_ != nullptr)
  {
    pointLowColorButton_->setEnabled(mode == view::PointCloudColorMode::Gradient);
    pointLowColorButton_->setVisible(mode == view::PointCloudColorMode::Gradient);
  }
  if (pointHighColorButton_ != nullptr)
  {
    pointHighColorButton_->setEnabled(mode == view::PointCloudColorMode::Gradient);
    pointHighColorButton_->setVisible(mode == view::PointCloudColorMode::Gradient);
  }
  if (pointModeHint_ != nullptr)
  {
    pointModeHint_->setVisible(mode == view::PointCloudColorMode::Auto);
  }
  setColorButton(pointColorButton_, pointColor_, QStringLiteral("默认 #55aaff"));
  setColorButton(pointLowColorButton_, pointLowColor_, QStringLiteral("—"));
  setColorButton(pointHighColorButton_, pointHighColor_, QStringLiteral("—"));
  if (pointColorButton_ != nullptr)
  {
    pointColorButton_->setToolTip(
        QStringLiteral("单色模式点云颜色 = %1\n点击修改").arg(pointColor_.name()));
  }
  if (pointLowColorButton_ != nullptr)
  {
    pointLowColorButton_->setToolTip(
        QStringLiteral("高度渐变低处颜色 = %1\n点击修改").arg(pointLowColor_.name()));
  }
  if (pointHighColorButton_ != nullptr)
  {
    pointHighColorButton_->setToolTip(
        QStringLiteral("高度渐变高处颜色 = %1\n点击修改").arg(pointHighColor_.name()));
  }
}

void SettingsDialog::setGatewayError(const QString& text)
{
  if (gatewayErrorLabel_ == nullptr)
  {
    return;
  }
  gatewayErrorLabel_->setText(text);
  gatewayErrorLabel_->setVisible(!text.isEmpty());
}

void SettingsDialog::clearGatewayError()
{
  setGatewayError(QString());
}

void SettingsDialog::onConnectClicked()
{
  const QString host = vehicleHostEdit_ != nullptr ? vehicleHostEdit_->text().trimmed() : QString();
  if (host.isEmpty())
  {
    setGatewayError(QStringLiteral("请填写车体网关 IP。"));
    if (vehicleHostEdit_ != nullptr)
    {
      vehicleHostEdit_->setFocus();
    }
    return;
  }
  clearGatewayError();

  refreshLinkSnapshot();
  const SettingsLinkSnapshot current = link_;
  const int port = vehiclePortSpin_ != nullptr ? qRound(vehiclePortSpin_->value()) : 9100;
  const QString endpoint = QStringLiteral("%1:%2").arg(host).arg(port);
  if (current.connected)
  {
    if (current.endpoint == endpoint)
    {
      QMessageBox::information(this, QStringLiteral("连接车体"),
                               QStringLiteral("已连接到 %1。").arg(endpoint));
      return;
    }
    const auto answer = QMessageBox::question(
        this, QStringLiteral("连接车体"),
        QStringLiteral("当前已连接 %1。\n是否断开当前连接并连接 %2？")
            .arg(current.endpoint, endpoint),
        QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
    if (answer != QMessageBox::Yes)
    {
      return;
    }
  }
  emit connectRequested(host, port);
}

}  // namespace ui
}  // namespace ant_ui
