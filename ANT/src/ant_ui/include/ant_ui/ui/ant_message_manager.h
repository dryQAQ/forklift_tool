/**
 * @file ant_message_manager.h
 * @brief 窗口底部消息条队列：定位、堆叠、去重、超时与进出场动画。
 *
 * 与参考工程 QtAntWidgets 的 AntMessageManager 的区别：
 *   - 不是全局单例，按“锚定控件 target + 消息宿主 host”构造；
 *   - 消息锚定在 target 底部居中（参考实现是主窗口顶部居中）；
 *   - 每条消息先落到 target 底部，再向上堆叠，最多 3 条；相同文案只续期不重复；
 *   - target/宿主尺寸变化时重新居中；可用底部边距提供者把消息抬到底部状态栏上方。
 */
#ifndef ANT_UI_UI_ANT_MESSAGE_MANAGER_H
#define ANT_UI_UI_ANT_MESSAGE_MANAGER_H

#include <functional>

#include <QList>
#include <QObject>
#include <QPointer>
#include <QRect>
#include <QString>

#include <QPropertyAnimation>

#include "ant_ui/ui/ant_message.h"

namespace ant_ui
{
namespace ui
{

class AntMessageManager final : public QObject
{
  Q_OBJECT

public:
  /** @brief 每次布局时返回“消息底边到 target 底边”的距离（例如状态栏高度 + 间距）。 */
  using BottomMarginProvider = std::function<int()>;

  /**
   * @brief 构造消息队列。
   * @param target 锚定控件：消息水平居中、底边对齐到它的底部；不接管所有权。
   * @param host   消息宿主：消息作为它的子控件显示，应位于 target 之上；
   *               通常与 target 同一个窗口，但不要求是直接父子。
   * @param parent QObject 父对象（通常是主窗口）。
   */
  AntMessageManager(QWidget* target, QWidget* host, QObject* parent = nullptr);
  ~AntMessageManager() override;

  /**
   * @brief 显示一条消息。
   * @param type       类型图标。
   * @param message    文案；空串忽略。
   * @param durationMs 显示时长；<=0 时按 4000ms 处理，避免永不消失。
   */
  void showMessage(AntMessage::Type type, const QString& message, int durationMs = 4000);

  /** @brief 立即清空所有消息并把队列归零（窗口隐藏/销毁前用）。 */
  void clearMessages();

  /** @brief 当前仍在队列中的消息数（含正在淡入的，不含已进入退场动画的）。 */
  int messageCount() const { return messages_.size(); }

  /**
   * @brief 设置底部边距提供者；为空时使用默认 24px。
   *
   * 主窗口用它把消息抬到底部状态栏上方：provider 返回
   * `statusBar()->height() + 间距`。设置后立即重新布局现有消息。
   */
  void setBottomMarginProvider(BottomMarginProvider provider);

  /** @brief 当前“消息底边距 target 底边”的像素数（provider 优先）；测试/布局用。 */
  int bottomMargin() const
  {
    const int value = bottomMarginProvider_ ? bottomMarginProvider_() : kBottomMargin;
    return value < 0 ? 0 : value;
  }

protected:
  bool eventFilter(QObject* watched, QEvent* event) override;

private:
  struct Entry
  {
    QPointer<AntMessage> widget;
    QPointer<QPropertyAnimation> positionAnimation;
  };

  /** @brief target 矩形在 host 坐标系中的位置。 */
  QRect targetRectInHost() const;

  /**
   * @brief 重新计算并应用所有消息的位置。
   * @param animate 是否用 pos 动画移动已有消息。
   * @param instant 不参与动画、直接落位的消息（通常是刚创建的新消息）。
   */
  void relayout(bool animate, AntMessage* instant = nullptr);

  /** @brief 移出一条消息；animate=true 时先淡出再删除。 */
  void removeMessage(AntMessage* message, bool animate);

  /** @brief 显示时长归一化（<=0 → 默认 4000ms）。 */
  static int normalizedDuration(int durationMs);

  QPointer<QWidget> target_;
  QPointer<QWidget> host_;
  QList<Entry> messages_;
  BottomMarginProvider bottomMarginProvider_;

  static constexpr int kBottomMargin = 24;
  static constexpr int kSpacing = 10;
  static constexpr int kMaxVisible = 3;
  static constexpr int kDefaultDurationMs = 4000;
  /** @brief 退场/补位动画时长。 */
  static constexpr int kMoveDurationMs = 220;
  static constexpr int kExitDurationMs = 180;
};

}  // namespace ui
}  // namespace ant_ui

#endif  // ANT_UI_UI_ANT_MESSAGE_MANAGER_H
