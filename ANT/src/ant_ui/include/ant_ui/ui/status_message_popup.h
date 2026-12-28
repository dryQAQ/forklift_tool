/**
 * @file status_message_popup.h
 * @brief 非模态状态消息弹窗：系统消息框外观，必须由用户确认关闭。
 *
 * 主窗口仅对「保存成功并显示保存位置」的状态消息使用本类；导入、导出、连接等
 * 其它状态消息均不弹窗。回调仍由 MainWindow 排队。
 *
 * 与旧的自绘浅蓝卡片不同，本类使用系统窗体（原生标题栏、系统标准信息图标、
 * 正文和标准「确定」按钮），但仍然：
 *   - 非模态、不抢键盘焦点，不阻塞主界面操作；
 *   - 不自动消失，用户确认后才关闭；
 *   - 同一时间只显示一条，连续消息由 MainWindow 排队，关闭后显示下一条。
 *
 * 车体活动错误码（/signal_controller/active_code，例如 C2400001）仍走
 * AntMessage 底部自动消失消息条，不使用本类。
 */
#ifndef ANT_UI_UI_STATUS_MESSAGE_POPUP_H
#define ANT_UI_UI_STATUS_MESSAGE_POPUP_H

#include <QDialog>
#include <QList>
#include <QPointer>
#include <QRect>
#include <QString>

class QLabel;
class QPushButton;

namespace ant_ui
{
namespace ui
{

/**
 * @brief 是否为需要弹窗的「保存成功且带保存位置」状态消息。
 *
 * 只匹配保存/另存/写回车体成功的文案（例如「已保存地图压缩包：…」
 * 「已保存到车体 …」「已另存为：…」「已另存编辑点云图：…」），
 * 其余状态消息（导入、导出、连接、进度、失败、取消、设置已保存等）返回 false。
 * 判断前先去掉首尾空白，前缀允许带动态路径、文件名与后缀。
 */
bool isSaveLocationStatusPopupText(const QString& text);

class StatusMessagePopup final : public QDialog
{
  Q_OBJECT

public:
  /**
   * @brief 构造系统样式状态弹窗。
   * @param host 宿主窗口（主窗口）；始终以非模态顶层窗口显示。
   */
  explicit StatusMessagePopup(QWidget* host);
  ~StatusMessagePopup() override;

  /**
   * @brief 显示一条状态消息。
   *
   * 空文本等价于隐藏。弹窗已显示时直接更新文本与位置，不新建窗口。
   * 调用方负责排队；本类不会自动隐藏，也不会定时关闭。
   */
  void showMessage(const QString& text);

  /** @brief 当前显示的完整消息文本（测试/调试用）。 */
  QString messageText() const;

  /**
   * @brief 设置弹窗锚定的画布控件（可空）。
   *
   * 弹窗水平居中在画布上，垂直位置为画布中心再向下 centerOffsetY() 像素。
   * 锚定控件必须是 host 的后代；为 null、不可见或不是 host 的后代时，
   * 回退为居中在宿主窗口上。画布（含其父容器）移动/缩放、显示/隐藏时自动重定位。
   */
  void setAnchorWidget(QWidget* anchor);

  /** @brief 当前锚定的画布控件；未设置或已销毁时返回 nullptr。 */
  QWidget* anchorWidget() const { return anchor_.data(); }

  /**
   * @brief 弹窗中心相对画布中心的向下偏移（像素，默认 40）。
   *
   * 正值表示偏下；设置后立即重新定位。
   */
  void setCenterOffsetY(int pixels);
  /** @brief 当前向下偏移（像素）。 */
  int centerOffsetY() const { return centerOffsetY_; }

signals:
  /** @brief 用户确认或关闭了弹窗（弹窗已隐藏）。 */
  void dismissed();

protected:
  bool eventFilter(QObject* watched, QEvent* event) override;

private:
  void buildUi();
  void reposition();
  /** @brief 画布矩形（host 坐标系）；锚定不可用时退回 host 客户区。 */
  QRect effectiveCanvasRect() const;

  QPointer<QWidget> host_;
  QPointer<QWidget> anchor_;
  /** @brief 锚定控件到 host 之间的控件链（含锚定控件），用于跟随几何变化。 */
  QList<QPointer<QWidget>> watchedWidgets_;
  QLabel* messageLabel_{nullptr};
  QPushButton* confirmButton_{nullptr};
  int centerOffsetY_{40};
};

}  // namespace ui
}  // namespace ant_ui

#endif  // ANT_UI_UI_STATUS_MESSAGE_POPUP_H
