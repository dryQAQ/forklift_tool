#include "ant_ui/view/font_settings.h"

#include "ant_ui/storage/config_store.h"

#include <QEvent>
#include <QPlainTextEdit>
#include <QRegularExpression>
#include <QStyle>
#include <QTextEdit>
#include <QWidget>

namespace ant_ui
{
namespace view
{
namespace
{

bool g_enabled = false;
bool g_applying = false;
bool g_hasFamily = false;
bool g_hasSize = false;
/**
 * @brief 是否已经记住"配置前的系统字体"。
 *
 * `install()` 可能被调用多次（测试、或运行时重载配置）。若每次都
 * `g_baseFont = QApplication::font()`，第二次拿到的就是**已配置的字体**，
 * 地图画布/标尺会跟着 font_* 一起变——正是"字体配置越界"的入口。
 * 因此基础字体只在第一次捕获。
 */
bool g_baseFontCaptured = false;
QString g_family;
int g_size = 0;
QFont g_baseFont;
QFont g_font;

// 动态属性：记录控件在字体配置生效前的状态，取消配置时据此还原。
// 放在匿名命名空间里而不是头文件：只有本实现会读写这些属性。
const char kCapturedProperty[] = "antUiPreFontCaptured";
const char kHadExplicitFontProperty[] = "antUiPreFontHadExplicitFont";
const char kBaseFontProperty[] = "antUiPreFontWidgetFont";
const char kOriginalStyleSheetProperty[] = "antUiPreFontStyleSheet";
const char kAppliedStyleSheetProperty[] = "antUiAppliedFontStyleSheet";
const char kPreserveAuthorFontSizeProperty[] = "antUiPreserveAuthorFontSize";

QString firstFamily(const QString& families)
{
  return families.split(QLatin1Char(',')).first().trimmed();
}

/**
 * @brief 把字体的磅字号强制设为 @p size。
 *
 * QFont::setPointSize() 在 SizeResolved 且请求值相同时会提前返回；而从样式表
 * 解析出来的字体可能同时带着旧的像素字号，直接用 setPointSize(相同磅值) 会
 * 保留像素字号。先设一个不同的磅值清掉像素字号，再设目标值。
 */
void applyPointSize(QFont* font, int size)
{
  if (font == nullptr || size <= 0)
  {
    return;
  }
  if (font->pointSize() == size && font->pixelSize() < 0)
  {
    return;
  }
  font->setPointSize(size == 1 ? 2 : size - 1);
  font->setPointSize(size);
}

QString stripDeclarations(const QString& styleSheet, bool stripSize, bool stripFamily)
{
  if (styleSheet.isEmpty() || (!stripSize && !stripFamily))
  {
    return styleSheet;
  }
  QString cleaned = styleSheet;
  if (stripSize)
  {
    static const QRegularExpression sizeExpression(
        QStringLiteral(R"(font-size\s*:\s*[^;}]+;?)"),
        QRegularExpression::CaseInsensitiveOption);
    cleaned.remove(sizeExpression);
  }
  if (stripFamily)
  {
    static const QRegularExpression familyExpression(
        QStringLiteral(R"(font-family\s*:\s*[^;}]+;?)"),
        QRegularExpression::CaseInsensitiveOption);
    cleaned.remove(familyExpression);
  }
  return cleaned;
}

/** @brief 控件或其祖先是否声明了“保留作者字号”的配置区域。 */
bool preservesAuthorFontSizes(const QWidget* widget)
{
  for (const QWidget* current = widget; current != nullptr; current = current->parentWidget())
  {
    if (current->property(kPreserveAuthorFontSizeProperty).toBool())
    {
      return true;
    }
  }
  return false;
}

/** @brief 文本控件的 HTML 正文默认继承文档字体；恢复/变更字体后同步一次。 */
void updateDocumentFont(QWidget* widget)
{
  if (auto* textEdit = qobject_cast<QTextEdit*>(widget))
  {
    textEdit->document()->setDefaultFont(widget->font());
  }
  else if (auto* plainTextEdit = qobject_cast<QPlainTextEdit*>(widget))
  {
    plainTextEdit->document()->setDefaultFont(widget->font());
  }
}

/** @brief 首次应用前记录控件自己的字体与样式表（只记录一次）。 */
void rememberBaseline(QWidget* widget)
{
  if (widget->property(kCapturedProperty).toBool())
  {
    return;
  }
  // WA_SetFont=false 的控件字体继承自父控件/应用字体：不能把当前（可能已被
  // 父控件配置污染）的字体当成基线，取消配置时用空 QFont 重新继承。
  const bool hadExplicitFont = widget->testAttribute(Qt::WA_SetFont);
  widget->setProperty(kHadExplicitFontProperty, hadExplicitFont);
  if (hadExplicitFont)
  {
    widget->setProperty(kBaseFontProperty, widget->font());
  }
  widget->setProperty(kOriginalStyleSheetProperty, widget->styleSheet());
  widget->setProperty(kCapturedProperty, true);
}

/** @brief 取消字体配置时恢复控件自己的字体与作者原始样式表。 */
void restoreBaseline(QWidget* widget)
{
  if (!widget->property(kCapturedProperty).toBool())
  {
    return;
  }

  if (widget->property(kHadExplicitFontProperty).toBool())
  {
    const QFont baseFont = widget->property(kBaseFontProperty).value<QFont>();
    if (widget->font() != baseFont)
    {
      widget->setFont(baseFont);
    }
  }
  else if (widget->testAttribute(Qt::WA_SetFont))
  {
    // 空 QFont：清除显式字体，重新继承父控件/应用字体（Qt 会清 WA_SetFont）。
    widget->setFont(QFont());
  }

  const QVariant originalValue = widget->property(kOriginalStyleSheetProperty);
  const QVariant appliedValue = widget->property(kAppliedStyleSheetProperty);
  if (originalValue.isValid() && appliedValue.isValid())
  {
    const QString original = originalValue.toString();
    // 只有当前样式表仍是我们上一次写入的内容时才恢复；否则说明作者在
    // 字体配置生效期间主动改过样式表，保留其新值。
    if (widget->styleSheet() == appliedValue.toString() && widget->styleSheet() != original)
    {
      widget->setStyleSheet(original);
    }
  }

  widget->setProperty(kCapturedProperty, QVariant());
  widget->setProperty(kHadExplicitFontProperty, QVariant());
  widget->setProperty(kBaseFontProperty, QVariant());
  widget->setProperty(kOriginalStyleSheetProperty, QVariant());
  widget->setProperty(kAppliedStyleSheetProperty, QVariant());
  updateDocumentFont(widget);
}

/**
 * @brief 取控件作者写的样式表（首次应用或作者改动时更新记录）。
 *
 * 用「上一次写入的剥离结果」区分「作者新写的样式表」和「我们自己写回的内容」，
 * 这样字体配置在只改字体族 / 改统一字号 / 取消字号之间切换时，总能从原始
 * 样式表重新计算，不会把已经剥掉的 font-size 永久丢掉。
 */
QString authorStyleSheet(QWidget* widget)
{
  const QString current = widget->styleSheet();
  const QVariant originalValue = widget->property(kOriginalStyleSheetProperty);
  const QVariant appliedValue = widget->property(kAppliedStyleSheetProperty);
  if (!originalValue.isValid() ||
      (appliedValue.isValid() && current != appliedValue.toString()))
  {
    widget->setProperty(kOriginalStyleSheetProperty, current);
    return current;
  }
  return originalValue.toString();
}

}  // namespace

void FontSettings::install()
{
  // 先记住未配置前的系统字体：地图画布/标尺固定用它，不受 font_* 影响。
  // 只在第一次捕获——重复 install 不能把"已配置的字体"当成基础字体（见 g_baseFontCaptured）。
  if (!g_baseFontCaptured)
  {
    g_baseFont = QApplication::font();
    g_baseFontCaptured = true;
    if (qApp != nullptr)
    {
      qApp->setProperty("antUiBaseFont", g_baseFont);
    }
  }

  const QString family =
      ConfigStore::value(QStringLiteral("font_family")).trimmed();
  bool sizeOk = false;
  const int size =
      ConfigStore::value(QStringLiteral("font_size"), QStringLiteral("0")).toInt(&sizeOk);
  g_hasFamily = !family.isEmpty();
  g_hasSize = sizeOk && size > 0;
  if (!g_hasFamily && !g_hasSize)
  {
    // 没有字体配置：恢复系统字体和现有界面的字号层级。
    g_enabled = false;
    g_family.clear();
    g_size = 0;
    g_font = QFont();
    if (qApp != nullptr)
    {
      QApplication::setFont(g_baseFont);
    }
    return;
  }

  g_family = firstFamily(family);
  g_size = size;
  // 以首次捕获的基础字体为底，而不是当前的 QApplication 字体：否则连续
  // 保存（例如先 16 磅、再只改字体族）会把上一次配置当成新基准。
  QFont font = g_baseFont;
  if (g_hasFamily)
  {
    font.setFamily(g_family);
  }
  if (g_hasSize)
  {
    applyPointSize(&font, g_size);
  }
  g_font = font;
  g_enabled = true;
  if (qApp != nullptr)
  {
    QApplication::setFont(font);
  }
}

void FontSettings::reload()
{
  // install() 负责重读 ConfigStore 并重设应用字体；随后把新配置落到已经
  // 创建好的控件上（启动时由 AntApplication 在 Polish/Show 时完成这一步）。
  install();
  const QWidgetList widgets = QApplication::allWidgets();
  for (QWidget* widget : widgets)
  {
    applyToWidget(widget);
  }
}

bool FontSettings::enabled()
{
  return g_enabled;
}

QFont FontSettings::configuredFont()
{
  return g_font;
}

QString FontSettings::stripFontDeclarations(const QString& styleSheet)
{
  return stripDeclarations(styleSheet, true, true);
}

void FontSettings::preserveAuthorFontSizes(QWidget* root)
{
  if (root != nullptr)
  {
    root->setProperty(kPreserveAuthorFontSizeProperty, true);
  }
}

void FontSettings::applyToWidget(QWidget* widget)
{
  if (widget == nullptr || g_applying)
  {
    return;
  }
  if (widget->property("antUiMapSurface").toBool())
  {
    // 地图画布/标尺等非界面文字：恢复应用字体配置之前的基础字体。
    if (!g_baseFont.family().isEmpty() && widget->font() != g_baseFont)
    {
      widget->setFont(g_baseFont);
    }
    return;
  }

  g_applying = true;

  if (!g_enabled)
  {
    restoreBaseline(widget);
    g_applying = false;
    return;
  }

  rememberBaseline(widget);

  // 先改样式表再设字体：QStyleSheetStyle 会在 setFont 末尾用当前样式规则
  // 重新解析字体；若此时样式表里还留着旧的 font-size，刚设的磅字号会被它
  // 覆盖成像素字号。先剥掉旧声明，再把配置字体落到控件上。
  // 标记为独立字号配置的区域（如左侧工具栏）保留样式表的 font-size，
  // 也不覆盖其字号；全局字体族仍照常应用。
  const bool preserveFontSize = preservesAuthorFontSizes(widget);
  const QString originalStyleSheet = authorStyleSheet(widget);
  const QString cleaned =
      stripDeclarations(originalStyleSheet, g_hasSize && !preserveFontSize, g_hasFamily);
  if (cleaned != widget->styleSheet())
  {
    widget->setStyleSheet(cleaned);
    // 未显示的控件 setStyleSheet 不会 repolish，QStyleSheetStyle 里仍缓存着
    // 旧样式表的 font-size；显式 polish 一次让字体规则按新样式表重算。
    if (widget->style() != nullptr)
    {
      widget->style()->unpolish(widget);
      widget->style()->polish(widget);
    }
  }

  // 只覆盖配置过的维度：只配了字体族时保留各控件原有字号；配了字号时
  // 才统一字号。这样日志/表格等内容条目也会跟随，同时不会无故丢层级。
  QFont font = widget->font();
  if (g_hasFamily)
  {
    font.setFamily(g_family);
  }
  if (g_hasSize && !preserveFontSize)
  {
    applyPointSize(&font, g_size);
  }
  if (widget->font() != font)
  {
    widget->setFont(font);
  }
  widget->setProperty(kAppliedStyleSheetProperty, cleaned);

  // 文本控件的 HTML 正文默认继承文档字体；日志正文里的内联 font-size 已在
  // EditorLogWidget 中移除。
  updateDocumentFont(widget);

  g_applying = false;
}

AntApplication::AntApplication(int& argc, char** argv) : QApplication(argc, argv)
{
}

bool AntApplication::notify(QObject* receiver, QEvent* event)
{
  if (event != nullptr && receiver != nullptr && receiver->isWidgetType() &&
      (event->type() == QEvent::Polish || event->type() == QEvent::Show ||
       event->type() == QEvent::StyleChange))
  {
    // enabled() 为 false 时也要进 applyToWidget：取消字体配置后由它把
    // 已记录基线的控件恢复成原字体/样式表。
    FontSettings::applyToWidget(static_cast<QWidget*>(receiver));
  }
  return QApplication::notify(receiver, event);
}

}  // namespace view
}  // namespace ant_ui
