// ============================================================================
// AntDialog 独立冒烟：不依赖 GTest / CMake，只编译通用弹窗外壳。
//
// 覆盖：overlay 覆盖宿主、卡片居中、宿主 resize 跟随、遮罩点击策略、
// Esc / 关闭按钮、标题栏拖动、右下角缩放、无宿主 card 模式。
// 可选参数：第一张输出宿主 + overlay 合成截图，便于人工核对暗色遮罩与卡片。
// 退出码 0 = 通过。
// ============================================================================
#include "ant_ui/ui/ant_dialog.h"

#include <QApplication>
#include <QFont>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QMouseEvent>
#include <QPainter>
#include <QPixmap>
#include <QPushButton>
#include <QTimer>
#include <QVBoxLayout>
#include <QWidget>

#include <cstdio>

namespace
{

int g_failures = 0;

void expect(bool ok, const QString& what)
{
  if (!ok)
  {
    ++g_failures;
    std::printf("FAIL %s\n", what.toUtf8().constData());
  }
}

QPushButton* findButton(QWidget* root, const char* name)
{
  return root->findChild<QPushButton*>(QString::fromLatin1(name));
}

void sendMouse(QWidget* target, QEvent::Type type, const QPoint& local, const QPoint& global,
               Qt::MouseButton button, Qt::MouseButtons buttons)
{
  const QPointF localF(local);
  const QPointF globalF(global);
  QMouseEvent event(type, localF, localF, globalF, button, buttons, Qt::NoModifier);
  QApplication::sendEvent(target, &event);
}

void sendClick(QWidget* target, const QPoint& local)
{
  const QPoint global = target->mapToGlobal(local);
  sendMouse(target, QEvent::MouseButtonPress, local, global, Qt::LeftButton, Qt::LeftButton);
  sendMouse(target, QEvent::MouseButtonRelease, local, global, Qt::LeftButton, Qt::NoButton);
}

}  // namespace

int main(int argc, char** argv)
{
  // 自动化环境（无显示器）可设 ANT_DIALOG_SMOKE_OFFSCREEN=1；默认用本机平台
  // 渲染，保证截图能拿到系统字体（offscreen 插件不会加载 Windows 字体目录）。
  if (qEnvironmentVariableIsSet("ANT_DIALOG_SMOKE_OFFSCREEN"))
  {
    qputenv("QT_QPA_PLATFORM", QByteArrayLiteral("offscreen"));
  }
  QApplication app(argc, argv);
  QApplication::setApplicationName(QStringLiteral("ant_dialog_smoke"));

  QWidget host;
  host.setObjectName(QStringLiteral("antDialogSmokeHost"));
  host.setStyleSheet(QStringLiteral("QWidget#antDialogSmokeHost { background:#dfe7ef; }"));
  host.resize(1000, 760);
  host.show();
  QApplication::processEvents();

  ant_ui::ui::AntDialog dialog(&host);
  dialog.setObjectName(QStringLiteral("antDialogSmoke"));
  dialog.setDialogTitle(QStringLiteral("确认删除"));
  dialog.setDialogSubtitle(QStringLiteral("删除后不可恢复，确定继续吗？"));
  dialog.setCardSize(QSize(620, 360));
  dialog.setMinimumCardSize(QSize(420, 260));
  dialog.setResizable(true);
  dialog.setCloseOnMaskClick(true);
  dialog.setAnimationEnabled(false);

  auto* message = new QLabel(QStringLiteral("已选择 12 个站点，将同时删除 8 条相关路径。"),
                             dialog.bodyWidget());
  message->setWordWrap(true);
  dialog.contentLayout()->addWidget(message);

  dialog.actionLayout()->addStretch(1);
  auto* cancel = dialog.addActionButton(QStringLiteral("取消"),
                                        QStringLiteral("smokeCancelButton"),
                                        ant_ui::ui::AntDialog::ActionRole::Secondary);
  QObject::connect(cancel, &QPushButton::clicked, &dialog, &QDialog::reject);
  auto* remove = dialog.addActionButton(QStringLiteral("删除"),
                                        QStringLiteral("smokeDeleteButton"),
                                        ant_ui::ui::AntDialog::ActionRole::Primary);
  QObject::connect(remove, &QPushButton::clicked, &dialog, &QDialog::accept);

  dialog.show();
  QApplication::processEvents();

  expect(dialog.isOverlayMode(), QStringLiteral("有宿主时应进入 overlay 模式"));
  expect((dialog.windowFlags() & Qt::FramelessWindowHint) != 0,
         QStringLiteral("overlay 应为无边框窗口"));
  expect(dialog.testAttribute(Qt::WA_TranslucentBackground),
         QStringLiteral("overlay 应启用透明背景"));
  expect(dialog.size() == host.size(), QStringLiteral("overlay 尺寸应铺满宿主客户区"));

  auto* card = dialog.findChild<QWidget*>(QStringLiteral("antDialogCard"));
  auto* header = dialog.findChild<QWidget*>(QStringLiteral("antDialogHeader"));
  auto* title = dialog.findChild<QLabel*>(QStringLiteral("antDialogTitle"));
  auto* subtitle = dialog.findChild<QLabel*>(QStringLiteral("antDialogSubtitle"));
  auto* closeButton = findButton(&dialog, "antDialogCloseButton");
  auto* grip = dialog.findChild<QWidget*>(QStringLiteral("antDialogSizeGrip"));
  expect(card != nullptr && header != nullptr && title != nullptr && subtitle != nullptr,
         QStringLiteral("缺少卡片/标题/副标题/头部"));
  expect(closeButton != nullptr, QStringLiteral("缺少关闭按钮"));
  expect(grip != nullptr && grip->isVisible(), QStringLiteral("resizable 时应有缩放握把"));
  expect(title != nullptr && title->text() == QStringLiteral("确认删除"),
         QStringLiteral("标题文本不对"));
  expect(card != nullptr && qAbs(card->geometry().center().x() - dialog.rect().center().x()) <= 2 &&
             qAbs(card->geometry().center().y() - dialog.rect().center().y()) <= 2,
         QStringLiteral("卡片未居中"));

  // 宿主 resize 后 overlay 跟随，卡片重新居中。
  host.resize(1200, 900);
  QApplication::processEvents();
  expect(dialog.size() == host.size(), QStringLiteral("宿主 resize 后 overlay 未跟随"));
  expect(card != nullptr && qAbs(card->geometry().center().x() - dialog.rect().center().x()) <= 2,
         QStringLiteral("宿主 resize 后卡片未居中"));

  // 标题栏拖动：卡片位置应发生偏移。
  if (header != nullptr && card != nullptr)
  {
    const QRect before = card->geometry();
    const QPoint local = header->rect().center();
    const QPoint global = header->mapToGlobal(local);
    sendMouse(header, QEvent::MouseButtonPress, local, global, Qt::LeftButton, Qt::LeftButton);
    sendMouse(header, QEvent::MouseMove, local + QPoint(40, 26), global + QPoint(40, 26),
              Qt::NoButton, Qt::LeftButton);
    sendMouse(header, QEvent::MouseButtonRelease, local + QPoint(40, 26), global + QPoint(40, 26),
              Qt::LeftButton, Qt::NoButton);
    QApplication::processEvents();
    expect(card->geometry().topLeft() != before.topLeft(), QStringLiteral("标题栏拖动未移动卡片"));
  }

  // 右下角缩放：卡片尺寸应变大，且 preferred size 被记住。
  if (grip != nullptr && card != nullptr)
  {
    const QSize before = card->size();
    const QPoint local = grip->rect().center();
    const QPoint global = grip->mapToGlobal(local);
    sendMouse(grip, QEvent::MouseButtonPress, local, global, Qt::LeftButton, Qt::LeftButton);
    sendMouse(grip, QEvent::MouseMove, local + QPoint(40, 30), global + QPoint(40, 30),
              Qt::NoButton, Qt::LeftButton);
    sendMouse(grip, QEvent::MouseButtonRelease, local + QPoint(40, 30), global + QPoint(40, 30),
              Qt::LeftButton, Qt::NoButton);
    QApplication::processEvents();
    expect(card->width() > before.width() && card->height() > before.height(),
           QStringLiteral("右下角缩放未改变卡片尺寸"));
  }

  // closeOnMaskClick=false：点遮罩只拦截，不关闭。
  dialog.setCloseOnMaskClick(false);
  sendClick(&dialog, QPoint(4, 4));
  QApplication::processEvents();
  expect(dialog.isVisible(), QStringLiteral("closeOnMaskClick=false 时点遮罩不应关闭"));

  // closeOnMaskClick=true：点遮罩关闭。
  dialog.setCloseOnMaskClick(true);
  sendClick(&dialog, QPoint(4, 4));
  QApplication::processEvents();
  expect(!dialog.isVisible(), QStringLiteral("closeOnMaskClick=true 时点遮罩应关闭"));
  expect(dialog.result() == QDialog::Rejected, QStringLiteral("点遮罩关闭应返回 Rejected"));

  // 重新打开，Esc 关闭。
  dialog.setCloseOnMaskClick(false);
  dialog.show();
  QApplication::processEvents();
  QKeyEvent escape(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
  QApplication::sendEvent(&dialog, &escape);
  QApplication::processEvents();
  expect(!dialog.isVisible(), QStringLiteral("Esc 未关闭弹窗"));

  // 关闭按钮。
  dialog.show();
  QApplication::processEvents();
  closeButton = findButton(&dialog, "antDialogCloseButton");
  if (closeButton != nullptr)
  {
    closeButton->click();
  }
  QApplication::processEvents();
  expect(!dialog.isVisible(), QStringLiteral("关闭按钮未关闭弹窗"));

  // 再打开一次，输出宿主 + overlay 合成截图。
  dialog.show();
  QApplication::processEvents();
  if (argc > 1 && card != nullptr)
  {
    QPixmap shot(host.size());
    shot.fill(Qt::transparent);
    host.render(&shot);
    QPainter painter(&shot);
    dialog.render(&painter, QPoint(0, 0));
    painter.end();
    const QString path = QString::fromLocal8Bit(argv[1]);
    expect(shot.save(path), QStringLiteral("截图保存失败：%1").arg(path));
  }
  dialog.hide();

  // 无宿主：退化为 card 模式，不铺满、不出现 overlay。
  ant_ui::ui::AntDialog plain;
  plain.setDialogTitle(QStringLiteral("卡片模式"));
  plain.setCardSize(QSize(520, 320));
  plain.setAnimationEnabled(false);
  plain.show();
  QApplication::processEvents();
  expect(!plain.isOverlayMode(), QStringLiteral("无宿主不应进入 overlay 模式"));
  expect(plain.size() == QSize(520, 320), QStringLiteral("无宿主窗口尺寸应等于卡片尺寸"));
  auto* plainCard = plain.findChild<QWidget*>(QStringLiteral("antDialogCard"));
  expect(plainCard != nullptr && plainCard->geometry() == plain.rect(),
         QStringLiteral("无宿主时卡片应铺满窗口"));
  plain.hide();

  // exec() 模态路径：定时器关闭，确认嵌套事件循环与动画不会卡住。
  ant_ui::ui::AntDialog execDialog(&host);
  execDialog.setDialogTitle(QStringLiteral("exec 模式"));
  execDialog.setCardSize(QSize(500, 280));
  execDialog.setAnimationEnabled(true);
  QTimer::singleShot(300, &execDialog, &QDialog::reject);
  const int execResult = execDialog.exec();
  expect(execResult == QDialog::Rejected, QStringLiteral("exec() 模态返回值应为 Rejected"));

  if (g_failures > 0)
  {
    std::printf("ant_dialog_smoke: %d 项失败\n", g_failures);
    return 1;
  }
  std::printf("ant_dialog_smoke: OK\n");
  return 0;
}
