/**
 * @file ant_dialog.h
 * @brief 通用弹窗外壳：居中卡片 + 暗色遮罩 + 标题/关闭 + 底部操作区。
 *
 * 交互参考 QtAntWidgets 的 DialogViewController（遮罩联动、居中、淡入缩放、
 * 可配置点遮罩关闭），但按 ant_ui 现有 Qt5 Widgets 技术栈实现：
 *   - 有父窗口时用铺满父窗口客户区的 QDialog 做 overlay，遮罩与卡片在同一个
 *     模态窗口里，避免“独立遮罩被 Qt 窗口模态挡住收不到点击”的问题；
 *   - 没有父窗口时退化为卡片大小的普通窗口（测试/无宿主场景）；
 *   - 不使用 QGraphicsView / QGraphicsProxyWidget，避免表格、OpenGL 控件的
 *     合成与焦点问题；
 *   - 不引入 QtSvg / DesignSystem / MaskWidget 等第三方依赖。
 *
 * 典型用法：
 *   auto* dialog = new AntDialog(parent);
 *   dialog->setDialogTitle(QStringLiteral("设置"));
 *   dialog->contentLayout()->addWidget(content);
 *   auto* save = dialog->addActionButton(QStringLiteral("保存"), "saveButton",
 *                                        AntDialog::ActionRole::Primary);
 *   connect(save, &QPushButton::clicked, dialog, &QDialog::accept);
 *   dialog->exec();
 */
#ifndef ANT_UI_UI_ANT_DIALOG_H
#define ANT_UI_UI_ANT_DIALOG_H

#include <QColor>
#include <QDialog>
#include <QPoint>
#include <QPointer>
#include <QRect>
#include <QSize>
#include <QString>

class QFrame;
class QHBoxLayout;
class QLabel;
class QParallelAnimationGroup;
class QPushButton;
class QVBoxLayout;
class QWidget;

namespace ant_ui
{
namespace ui
{

class AntDialog : public QDialog
{
  Q_OBJECT

public:
  enum class ActionRole
  {
    Secondary,
    Primary,
  };

  explicit AntDialog(QWidget* parent = nullptr);
  ~AntDialog() override;

  // ---- 标题 / 外观 ----
  /** @brief 设置卡片标题；同时设置窗口标题（任务栏/Alt-Tab 用）。 */
  void setDialogTitle(const QString& title);
  void setDialogSubtitle(const QString& subtitle);
  void setCardBackground(const QColor& color);
  void setRoundedCard(bool rounded);
  void setCloseButtonVisible(bool visible);
  void setCloseButtonEnabled(bool enabled);

  // ---- 尺寸 / 交互 ----
  /** @brief 首选卡片尺寸；未设置时取内容 sizeHint。 */
  void setCardSize(const QSize& size);
  /** @brief 卡片最小尺寸；-1 表示该方向不限制。 */
  void setMinimumCardSize(const QSize& size);
  /** @brief 卡片最大尺寸；-1 表示该方向不限制。 */
  void setMaximumCardSize(const QSize& size);
  void setResizable(bool resizable);
  /** @brief true（默认）= 有父窗口时铺满父窗口做遮罩；false = 始终卡片大小。 */
  void setOverlayEnabled(bool enabled);
  void setCloseOnMaskClick(bool enabled);
  void setAnimationEnabled(bool enabled);

  // ---- 内容槽 ----
  QWidget* bodyWidget() const;
  QWidget* footerWidget() const;
  QVBoxLayout* contentLayout() const;
  QHBoxLayout* actionLayout() const;

  /**
   * @brief 创建一个统一样式的底部按钮并加入 footer。
   * @param objectName 保留给测试/业务 findChild 的对象名。
   */
  QPushButton* addActionButton(const QString& text, const QString& objectName,
                               ActionRole role = ActionRole::Secondary);

  /**
   * @brief 把宿主自建的按钮加入底部操作区（例如 AntButton），并显示 footer。
   *
   * 不套用 addActionButton 的 QSS/字体，按钮外观由控件自身负责；用于设置窗口
   * 这类需要自定义按钮类、但仍复用底部布局与遮罩行为的场景。
   */
  void addFooterButton(QWidget* button);

  bool isOverlayMode() const;

protected:
  void showEvent(QShowEvent* event) override;
  void hideEvent(QHideEvent* event) override;
  void resizeEvent(QResizeEvent* event) override;
  void mousePressEvent(QMouseEvent* event) override;
  void paintEvent(QPaintEvent* event) override;
  bool eventFilter(QObject* watched, QEvent* event) override;

private:
  void buildUi();
  void applyChromeStyle();
  void updateTitleFonts();
  void updateFooterVisibility();

  QWidget* hostWindow() const;
  void updateHost();
  void updateOverlayGeometry();
  void positionCard();
  QSize resolveCardSize() const;
  QSize clampCardSize(const QSize& size) const;
  QSize availableArea() const;
  void resizeCardTo(const QSize& size);
  void updateGripPosition();

  void startShowAnimation();
  void stopShowAnimation();

  bool overlayMode() const;

private:
  QPointer<QWidget> host_;
  QFrame* card_{nullptr};
  QWidget* header_{nullptr};
  QLabel* titleLabel_{nullptr};
  QLabel* subtitleLabel_{nullptr};
  QPushButton* closeButton_{nullptr};
  QWidget* body_{nullptr};
  QWidget* footer_{nullptr};
  QVBoxLayout* bodyLayout_{nullptr};
  QHBoxLayout* actionLayout_{nullptr};
  QWidget* sizeGrip_{nullptr};

  QPointer<QParallelAnimationGroup> showAnim_;

  QSize preferredCardSize_{-1, -1};
  QSize minimumCardSize_{-1, -1};
  QSize maximumCardSize_{-1, -1};
  QColor cardBackground_{QStringLiteral("#ffffff")};
  QRect finalCardRect_;

  bool overlayEnabled_{true};
  bool closeOnMaskClick_{false};
  bool animationEnabled_{true};
  bool resizable_{false};
  bool roundedCard_{true};
  bool closeButtonEnabled_{true};
  bool updatingGeometry_{false};

  bool draggingHeader_{false};
  QPoint headerDragOffset_;
};

}  // namespace ui
}  // namespace ant_ui

#endif  // ANT_UI_UI_ANT_DIALOG_H
