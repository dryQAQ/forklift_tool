/**
 * @file status_message_popup_test.cpp
 * @brief 状态消息弹窗：系统消息框外观、必须确认关闭、不抢焦点、仅保存成功位置提示可弹窗。
 */
#include <gtest/gtest.h>

#include <QApplication>
#include <QByteArray>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QLabel>
#include <QPushButton>
#include <QThread>
#include <QWidget>

#include "ant_ui/ui/status_message_popup.h"

using ant_ui::ui::StatusMessagePopup;

namespace
{

void pumpEvents(int milliseconds)
{
  QElapsedTimer timer;
  timer.start();
  while (timer.elapsed() < milliseconds)
  {
    QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
    QThread::msleep(5);
  }
}

}  // namespace

TEST(StatusMessagePopupTest, UsesSystemMessageBoxAndRequiresExplicitConfirm)
{
  QWidget host;
  host.resize(900, 650);
  host.show();
  QApplication::processEvents();

  StatusMessagePopup popup(&host);
  int dismissed = 0;
  QObject::connect(&popup, &StatusMessagePopup::dismissed, &popup,
                   [&dismissed]() { ++dismissed; });

  popup.showMessage(QStringLiteral("已保存地图压缩包：D:/maps/factory.zip"));
  QApplication::processEvents();
  EXPECT_TRUE(popup.isVisible());
  EXPECT_TRUE(popup.isWindow());
  EXPECT_EQ(popup.objectName(), QStringLiteral("statusMessagePopup"));
  EXPECT_EQ(popup.windowTitle(), QStringLiteral("状态消息"));
  EXPECT_EQ(popup.windowModality(), Qt::NonModal);
  EXPECT_TRUE(popup.testAttribute(Qt::WA_ShowWithoutActivating));
  EXPECT_FALSE(popup.styleSheet().contains(QStringLiteral("#bedbf9")));
  EXPECT_EQ(popup.messageText(),
            QStringLiteral("已保存地图压缩包：D:/maps/factory.zip"));
  EXPECT_NE(popup.findChild<QLabel*>(QStringLiteral("statusMessagePopupText")), nullptr);

  QPushButton* confirm =
      popup.findChild<QPushButton*>(QStringLiteral("statusMessagePopupConfirm"));
  ASSERT_NE(confirm, nullptr);
  EXPECT_EQ(confirm->text(), QStringLiteral("确定"));

  // 不自动消失：等一段时间仍必须可见。
  pumpEvents(300);
  EXPECT_TRUE(popup.isVisible()) << "状态消息必须由用户确认/关闭";

  confirm->click();
  pumpEvents(30);
  EXPECT_FALSE(popup.isVisible());
  EXPECT_EQ(dismissed, 1);
}

TEST(StatusMessagePopupTest, AllowsOnlySaveSuccessLocationMessages)
{
  using ant_ui::ui::isSaveLocationStatusPopupText;

  // 保存/另存成功且带保存位置：允许弹窗。
  EXPECT_TRUE(isSaveLocationStatusPopupText(
      QStringLiteral("已保存地图压缩包：D:/maps/factory.zip")));
  EXPECT_TRUE(isSaveLocationStatusPopupText(
      QStringLiteral("已保存地图压缩包到车体：MAPS/load/factory.zip")));
  EXPECT_TRUE(isSaveLocationStatusPopupText(QStringLiteral("已保存：D:/maps/floor1")));
  EXPECT_TRUE(isSaveLocationStatusPopupText(
      QStringLiteral("已保存到车体 MAPS/load（6 个文件）")));
  EXPECT_TRUE(isSaveLocationStatusPopupText(
      QStringLiteral("已写回车体 MAPS/load（3 个文件）")));
  EXPECT_TRUE(isSaveLocationStatusPopupText(
      QStringLiteral("已另存为：D:/maps/backup")));
  EXPECT_TRUE(isSaveLocationStatusPopupText(
      QStringLiteral("已另存到车体：MAPS/backup（已写入）")));
  EXPECT_TRUE(isSaveLocationStatusPopupText(
      QStringLiteral("已另存编辑点云图：D:/maps/f1_edited.png（同名 JSON 已写入）")));
  EXPECT_TRUE(isSaveLocationStatusPopupText(
      QStringLiteral("已保存地图压缩包：D:/maps/factory.zip；"
                     "已另存编辑点云图：D:/maps/f1_edited.png（同名 JSON 已写入）")));
  EXPECT_TRUE(isSaveLocationStatusPopupText(
      QStringLiteral("  已保存地图压缩包：D:/maps/factory.zip  ")));
  EXPECT_TRUE(isSaveLocationStatusPopupText(
      QStringLiteral("已导出点云：10.00×5.00 m → 800×400 px → D:/maps/pixel.png")));
  EXPECT_TRUE(isSaveLocationStatusPopupText(
      QStringLiteral("已加载点云文件：\nD:/maps/a.pcd\nD:/maps/b.ply")));

  // 其它状态消息（含截图中的导入/点云图/地图路径/地图压缩包提示）都不弹窗。
  EXPECT_FALSE(isSaveLocationStatusPopupText(
      QStringLiteral("已导入点云：1 个文件 → F1（共 4269368 点） · 正在生成点云图…")));
  EXPECT_FALSE(isSaveLocationStatusPopupText(
      QStringLiteral("F1 点云图已显示：4774 × 3793 px · 0.089 m/px · 点 63703 像素")));
  EXPECT_FALSE(isSaveLocationStatusPopupText(
      QStringLiteral("地图：C:/Users/13785/AppData/Local/ANT/ANT UI/cache/map-imports/"
                     "8fc9ae3ef50f9d05")));
  EXPECT_FALSE(isSaveLocationStatusPopupText(
      QStringLiteral("已导入地图压缩包 222.zip（6 个文件）")));
  EXPECT_FALSE(isSaveLocationStatusPopupText(
      QStringLiteral("已打开 D:/maps/floor1")));
  EXPECT_FALSE(isSaveLocationStatusPopupText(
      QStringLiteral("已连接 192.168.1.100:9100")));
  EXPECT_FALSE(isSaveLocationStatusPopupText(
      QStringLiteral("已导出当前视野：3840×3053 → D:/maps/123.png")));
  EXPECT_FALSE(isSaveLocationStatusPopupText(
      QStringLiteral("正在保存地图压缩包到车体 MAPS/factory.zip…")));
  EXPECT_FALSE(isSaveLocationStatusPopupText(QStringLiteral("已取消保存")));
  EXPECT_FALSE(isSaveLocationStatusPopupText(
      QStringLiteral("已取消保存：车体文件未覆盖")));
  EXPECT_FALSE(isSaveLocationStatusPopupText(
      QStringLiteral("保存失败（详见操作日志）")));
  EXPECT_FALSE(isSaveLocationStatusPopupText(
      QStringLiteral("写入地图压缩包失败：D:/maps/factory.zip（拒绝访问）")));
  EXPECT_FALSE(isSaveLocationStatusPopupText(
      QStringLiteral("已另存到车体，但写入未完成")));
  EXPECT_FALSE(isSaveLocationStatusPopupText(
      QStringLiteral("已切换为车体文件：MAPS/load（当前地图已写入车体）")));
  EXPECT_FALSE(isSaveLocationStatusPopupText(
      QStringLiteral("已切换为本机文件：D:/maps/floor1（保存只写本机）")));
  EXPECT_FALSE(isSaveLocationStatusPopupText(
      QStringLiteral("设置已保存")));
  EXPECT_FALSE(isSaveLocationStatusPopupText(
      QStringLiteral("初始化位置已写入车体：~/work/param/ndt_init_pose.yaml")));
  EXPECT_FALSE(isSaveLocationStatusPopupText(
      QStringLiteral("车体文件服务可用：自动读取车体地图")));
  EXPECT_FALSE(isSaveLocationStatusPopupText(
      QStringLiteral("未连接车体：保存需要连接车体后进行（已弹出连接提示）")));
  EXPECT_FALSE(isSaveLocationStatusPopupText(QString()));
}

int main(int argc, char** argv)
{
  qputenv("QT_QPA_PLATFORM", QByteArrayLiteral("offscreen"));
  QApplication app(argc, argv);
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
