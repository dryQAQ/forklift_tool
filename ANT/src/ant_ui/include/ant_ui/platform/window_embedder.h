/**
 * @file window_embedder.h
 * @brief 把外部 X11 顶层窗口嵌入 / 脱离当前 Qt 界面。
 *
 * 使用 QWindow::fromWinId() + createWindowContainer() 接管外部窗口，
 * 这是 Qt 内嵌外部窗口唯一可靠的路径（手动 XReparentWindow 在 reparent 型
 * 窗口管理器下不稳定）。
 *
 * 该方案的风险是：外部进程退出后 Qt 仍可能对已销毁窗口发请求，产生
 * `QXcbConnection: XCB error: 3 (BadWindow)`。为此：
 *   - 所有对外的 X 操作前先做 windowExists() 存活检查；
 *   - 用定时器探测窗口消失，立即销毁容器且不再触碰该窗口；
 *   - 进程级 X 错误处理器静默 BadWindow（其他错误转发给 Qt）。
 *
 * 容器成员为 `container_`；窗口 id 记录为解析后的 client 窗口。
 */
#ifndef ANT_UI_LAUNCHER_WINDOW_EMBEDDER_H
#define ANT_UI_LAUNCHER_WINDOW_EMBEDDER_H

#include <QSize>
#include <QWidget>

class QLabel;
class QTimer;
class QVBoxLayout;

namespace ant_ui
{
namespace launcher
{

class WindowEmbedder final : public QWidget
{
  Q_OBJECT

public:
  explicit WindowEmbedder(QWidget* parent = nullptr);
  ~WindowEmbedder() override;

  /**
   * @brief 把外部窗口嵌入本控件。
   * @return true 表示已接管；false 时调用方应保持独立窗口。
   */
  bool attach(unsigned long windowId, QString* error);

  /** @brief 释放外部窗口，使其恢复独立顶层显示。 */
  void detach();

  bool embedded() const { return container_ != nullptr && windowId_ != 0; }
  unsigned long windowId() const { return windowId_; }

  /** @brief 嵌入前外部窗口的原始尺寸，用于让主窗口适配。 */
  QSize foreignOriginalSize() const { return foreignOriginalSize_; }

  /** @brief 把外部窗口同步到当前容器尺寸（布局变化后调用）。 */
  void refreshForeignGeometry();

signals:
  void embedFailed(const QString& reason);

  /** @brief 被嵌入的外部窗口已消失（外部进程退出或窗口被关闭）。 */
  void foreignWindowClosed();

protected:
  bool eventFilter(QObject* watched, QEvent* event) override;

private:
  void clearPlaceholder();
  void showPlaceholder(const QString& text);
  void syncForeignGeometry();
  void startWatch();
  void stopWatch();
  void handleForeignLost();

  QVBoxLayout* layout_;
  QLabel* placeholder_;
  QWidget* container_;
  QTimer* watchTimer_;
  unsigned long windowId_{0};
  QSize foreignOriginalSize_;
};

}  // namespace launcher
}  // namespace ant_ui

#endif  // ANT_UI_LAUNCHER_WINDOW_EMBEDDER_H
