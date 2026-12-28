/**
 * @file ant_message.h
 * @brief 窗口底部状态消息条：白色圆角气泡 + 类型图标 + 阴影。
 *
 * 移植自参考工程 QtAntWidgets 的 AntMessage：
 *   - 保留四种类型、白底圆角、左侧图标、阴影和淡入淡出；
 *   - 去掉 DesignSystem / MaskWidget / TransparentMask 依赖，颜色固定为参考
 *     工程的浅色主题，保证在深色地图画布/浅色界面上对比清晰；
 *   - 不链接 QtSvg：图标走 `QIcon` + 现有 qsvg 插件，与顶栏/侧栏 SVG 图标一致。
 *
 * 本类只负责单条消息的绘制和计时；进出场位置由 AntMessageManager 负责。
 */
#ifndef ANT_UI_UI_ANT_MESSAGE_H
#define ANT_UI_UI_ANT_MESSAGE_H

#include <QColor>
#include <QIcon>
#include <QString>
#include <QWidget>

class QTimer;

namespace ant_ui
{
namespace ui
{

class AntMessage final : public QWidget
{
  Q_OBJECT
  Q_PROPERTY(qreal customOpacity READ customOpacity WRITE setCustomOpacity)

public:
  /** @brief 消息类型：决定左侧图标与兜底圆点颜色。 */
  enum Type
  {
    Info,
    Success,
    Error,
    Warning,
  };

  /**
   * @brief 构造一条消息。
   * @param parent   消息宿主（当前是主窗口，位于各模块页上方）。
   * @param type     类型图标。
   * @param message  文案；内部按单行 simplified() 显示，过长时右侧省略。
   * @param maxWidth 可用最大宽度（含左右内边距）；0 = 按文案自然宽度。
   */
  explicit AntMessage(QWidget* parent, Type type, const QString& message, int maxWidth = 0);
  ~AntMessage() override;

  /** @brief 启动显示计时；ms<=0 表示不自动退出（由管理器/宿主负责清理）。 */
  void startDisplayTimer(int ms);

  /** @brief 是否已经超时（管理器用它决定排队退出）。 */
  bool hasTimeoutOccurred() const { return timeoutOccurred_; }

  /** @brief 动画属性：0 = 全透明，1 = 完全不透明。 */
  qreal customOpacity() const { return customOpacity_; }
  void setCustomOpacity(qreal opacity);

  /** @brief 显示类型（测试与去重用）。 */
  Type type() const { return type_; }
  /** @brief 规范化后的原始文案（未省略），供去重/调试。 */
  QString text() const { return message_; }
  /** @brief 当前图标是否加载成功（qsvg 插件缺失时为 false，绘制圆点兜底）。 */
  bool hasIcon() const { return !icon_.isNull(); }

  /**
   * @brief 锚定控件缩放后更新可用最大宽度并重新计算省略文本/固定尺寸。
   *
   * maxWidth<=0 表示恢复自然宽度；宽度未变时立即返回，避免反复排版。
   */
  void setAvailableWidth(int maxWidth);

signals:
  /** @brief 计时结束，请求管理器把本条消息移出屏幕。 */
  void requestExit(AntMessage* message);

protected:
  void paintEvent(QPaintEvent* event) override;

private:
  /** @brief 创建图标与阴影（只做一次）。 */
  void initResources();
  /** @brief 按 message_/maxWidth_ 重新计算显示文本与固定尺寸。 */
  void updateTextLayout();
  /** @brief 类型对应的兜底圆点颜色。 */
  QColor typeColor() const;

  bool timeoutOccurred_{false};
  Type type_{Info};
  /** @brief 规范化后的完整文案（换行折叠为空格）。 */
  QString message_;
  /** @brief 实际绘制的单行文本（可能带省略号）。 */
  QString displayText_;
  QIcon icon_;
  int maxWidth_{0};
  qreal customOpacity_{0.0};
  QTimer* timer_{nullptr};
};

}  // namespace ui
}  // namespace ant_ui

#endif  // ANT_UI_UI_ANT_MESSAGE_H
