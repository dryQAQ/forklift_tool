// ============================================================================
// SettingsDialog 独立冒烟：不依赖 GTest / CMake，只编译设置窗口本身。
//
// 用法：
//   qmake settings_dialog_smoke.pro && mingw32-make
//   release\settings_dialog_smoke.exe [网络页.png [本机网卡页.png [主题页.png
//       [基础设置页.png [overlay.png [数字框悬停页.png [下拉弹层.png
//       [主题页参考配色.png [主题页最小尺寸.png]]]]]]]]]]
//
// 覆盖：四页导航、网络页两个标签/连接表/编辑器切换、字段回读、连接/断开信号、
// 状态刷新（假 provider）、自动连接校验、本机网卡刷新与详情、画布配色模式、
// 点云颜色（默认单色 #55aaff/渐变/跟随画布）回读、AntComboBox 弹层展开/键盘选择/Esc、
// 以及通用弹窗 overlay/exec/居中/卡片样式。
// 退出码 0 = 通过。
// ============================================================================
#include "ant_ui/protocol/config_edit.h"
#include "ant_ui/storage/config_store.h"
#include "ant_ui/ui/ant_base_double_spin_box.h"
#include "ant_ui/ui/ant_base_input.h"
#include "ant_ui/ui/ant_button.h"
#include "ant_ui/ui/ant_combo_box.h"
#include "ant_ui/ui/app_theme.h"
#include "ant_ui/ui/material_progress_bar.h"
#include "ant_ui/ui/point_cloud_transfer_progress_dialog.h"
#include "ant_ui/ui/settings_dialog.h"

#include <QApplication>
#include <QCheckBox>
#include <QColor>
#include <QColorDialog>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QElapsedTimer>
#include <QEvent>
#include <QEventLoop>
#include <QFile>
#include <QFrame>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QListView>
#include <QListWidget>
#include <QMap>
#include <QPainter>
#include <QPixmap>
#include <QPushButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QStackedWidget>
#include <QTableWidget>
#include <QTabWidget>
#include <QTemporaryDir>
#include <QTimer>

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

void expectEq(const QString& actual, const QString& expected, const QString& what)
{
  expect(actual == expected, QStringLiteral("%1（实际：%2，期望：%3）").arg(what, actual, expected));
}

bool writeAll(const QString& path, const QByteArray& bytes)
{
  QFile file(path);
  if (!file.open(QIODevice::WriteOnly))
  {
    return false;
  }
  return file.write(bytes) == bytes.size();
}

QByteArray readAll(const QString& path)
{
  QFile file(path);
  if (!file.open(QIODevice::ReadOnly))
  {
    return {};
  }
  return file.readAll();
}

using ant_ui::protocol::DisplayFontSetting;
using ant_ui::protocol::readDisplayFontSetting;
using ant_ui::protocol::writeDisplayThemeColors;
using ant_ui::protocol::writeDisplayFontSetting;
using ant_ui::ui::AntBaseDoubleSpinBox;
using ant_ui::ui::AntBaseInput;
using ant_ui::ui::AntButton;
using ant_ui::ui::AntComboBox;
using ant_ui::ui::SettingsDialog;
using ant_ui::ui::SettingsInitial;
using ant_ui::ui::SettingsLinkSnapshot;
using ant_ui::ui::SettingsPageEntry;
using ant_ui::ui::SettingsValues;
using ant_ui::ui::themeColorOptions;

SettingsInitial makeInitial()
{
  SettingsInitial initial;
  initial.startPageKey = QStringLiteral("deployment");
  initial.listenAddress = QStringLiteral("0.0.0.0");
  initial.listenPort = 9301;
  initial.vehicleHost = QStringLiteral("192.168.1.185");
  initial.vehiclePort = 9100;
  initial.canvasBackground = QStringLiteral("#a9a9a9");
  initial.canvasBackgroundConfig = QStringLiteral("#a9a9a9");
  initial.canvasOverridden = false;
  initial.fontFamily = QStringLiteral("SimSun");
  initial.fontSize = 14;
  initial.fontConfigPath = QStringLiteral("D:/ant/ant_ui.json");
  initial.configPath = QStringLiteral("D:/ant/ant_ui.json");
  initial.dataRoot = QStringLiteral("D:/ant");
  initial.applicationName = QStringLiteral("ANT UI");
  initial.qtVersion = QStringLiteral("5.12.8");
  initial.platformName = QStringLiteral("Windows 10");
  initial.recommendedLocalIp = QStringLiteral("192.168.1.103");
  initial.startPages.append(SettingsPageEntry{QStringLiteral("deployment"),
                                              QStringLiteral("部署工具")});
  initial.startPages.append(SettingsPageEntry{QStringLiteral("tool1"),
                                              QStringLiteral("工具1")});
  initial.link.connected = false;
  initial.link.endpoint = QStringLiteral("192.168.1.185:9100");
  initial.link.linkState = QStringLiteral("未连接");
  initial.link.protocol = QStringLiteral("v2 三连接");
  initial.link.capabilities = QStringLiteral("文件服务");
  initial.link.listening = true;
  initial.link.listenState = QStringLiteral("监听 0.0.0.0:9301（全部网卡）");
  initial.link.listenEndpoint = QStringLiteral("0.0.0.0:9301");
  initial.link.serverPeers = QStringList{QStringLiteral("192.168.1.5:50000")};
  return initial;
}

}  // namespace

int main(int argc, char** argv)
{
  QApplication app(argc, argv);
  QApplication::setApplicationName(QStringLiteral("ANT UI"));
  QApplication::setOrganizationName(QStringLiteral("ANT"));

  const SettingsInitial initial = makeInitial();
  SettingsDialog dialog(initial);
  dialog.setAnimationEnabled(false);
  dialog.show();
  QApplication::processEvents();

  expect((dialog.windowFlags() & Qt::FramelessWindowHint) != 0,
         QStringLiteral("设置窗口应为无边框卡片"));
  expect(dialog.findChild<QWidget*>(QStringLiteral("antDialogCard")) != nullptr,
         QStringLiteral("缺少通用弹窗卡片"));
  auto* dialogTitle = dialog.findChild<QLabel*>(QStringLiteral("antDialogTitle"));
  expect(dialogTitle != nullptr && dialogTitle->text() == QStringLiteral("设置"),
         QStringLiteral("缺少通用弹窗标题"));
  expect(dialog.findChild<QPushButton*>(QStringLiteral("antDialogCloseButton")) != nullptr,
         QStringLiteral("缺少通用弹窗关闭按钮"));
  expect(dialog.windowTitle() == QStringLiteral("设置"),
         QStringLiteral("窗口标题应为设置"));

  auto* nav = dialog.findChild<QListWidget*>(QStringLiteral("settingsNav"));
  expect(nav != nullptr, QStringLiteral("缺少导航列表 settingsNav"));
  expect(nav != nullptr && nav->count() == 4, QStringLiteral("导航应有 4 页"));
  if (nav != nullptr)
  {
    expectEq(nav->item(0)->text(), QStringLiteral("基础设置"), QStringLiteral("导航第 1 项"));
    expectEq(nav->item(1)->text(), QStringLiteral("网络"), QStringLiteral("导航第 2 项"));
    expectEq(nav->item(2)->text(), QStringLiteral("主题"), QStringLiteral("导航第 3 项"));
    expectEq(nav->item(3)->text(), QStringLiteral("关于"), QStringLiteral("导航第 4 项"));
  }
  auto* pages = dialog.findChild<QStackedWidget*>(QStringLiteral("settingsPages"));
  expect(pages != nullptr && pages->count() == 4, QStringLiteral("页栈应有 4 页"));
  dialog.selectPage(QStringLiteral("theme"));
  expect(pages != nullptr && pages->currentIndex() == 2, QStringLiteral("selectPage(theme) 未切页"));

  {
    // 参考图布局：第一行字体/配色双列，第二行画布/点云双列，底部通栏实时预览；
    // 默认 1040×720 卡片应一屏展示完整主题页，不出现纵向滚动条。
    QApplication::processEvents();
    const auto findThemeCard = [&dialog](const QString& section) -> QFrame* {
      for (QFrame* frame : dialog.findChildren<QFrame*>())
      {
        if (frame->property("themeSection").toString() == section)
        {
          return frame;
        }
      }
      return nullptr;
    };
    auto* fontCard = findThemeCard(QStringLiteral("font"));
    auto* paletteCard = findThemeCard(QStringLiteral("palette"));
    auto* canvasCard = findThemeCard(QStringLiteral("canvas"));
    auto* pointCard = findThemeCard(QStringLiteral("point"));
    auto* previewFrame = dialog.findChild<QFrame*>(QStringLiteral("settingsCanvasPreview"));
    auto* previewCanvas =
        dialog.findChild<QWidget*>(QStringLiteral("settingsCanvasPreviewCanvas"));
    auto* themeScroll =
        dialog.findChild<QScrollArea*>(QStringLiteral("settingsThemeScroll"));
    expect(fontCard != nullptr && paletteCard != nullptr && canvasCard != nullptr &&
               pointCard != nullptr && previewFrame != nullptr && previewCanvas != nullptr,
           QStringLiteral("主题页缺少参考图对应的卡片/实时预览画布"));
    if (fontCard != nullptr && paletteCard != nullptr && canvasCard != nullptr &&
        pointCard != nullptr && previewFrame != nullptr)
    {
      const QPoint fontPos = fontCard->mapTo(&dialog, QPoint(0, 0));
      const QPoint palettePos = paletteCard->mapTo(&dialog, QPoint(0, 0));
      const QPoint canvasPos = canvasCard->mapTo(&dialog, QPoint(0, 0));
      const QPoint pointPos = pointCard->mapTo(&dialog, QPoint(0, 0));
      const QPoint previewPos = previewFrame->mapTo(&dialog, QPoint(0, 0));
      expect(fontPos.y() == palettePos.y() && palettePos.x() >= fontPos.x() + fontCard->width(),
             QStringLiteral("界面字体/界面配色未按第一行双列排布"));
      expect(canvasPos.y() == pointPos.y() && pointPos.x() >= canvasPos.x() + canvasCard->width(),
             QStringLiteral("地图画布/点云未按第二行双列排布"));
      expect(previewPos.y() >= canvasPos.y() + canvasCard->height(),
             QStringLiteral("地图画布预览应位于第二行卡片下方"));
      expect(previewPos.x() <= fontPos.x() &&
                 previewPos.x() + previewFrame->width() >=
                     palettePos.x() + paletteCard->width(),
             QStringLiteral("地图画布预览应横跨两列"));
    }
    expect(themeScroll != nullptr && themeScroll->verticalScrollBar() != nullptr &&
               themeScroll->verticalScrollBar()->maximum() == 0,
           QStringLiteral("默认窗口大小下主题页不应需要纵向滚动"));
  }

  {
    // 最小卡片（920×640）时左右两行仍共用同一组等宽列，取色片必须落在画布卡片内。
    SettingsDialog compactDialog(initial);
    compactDialog.setAnimationEnabled(false);
    compactDialog.setCardSize(QSize(920, 640));
    compactDialog.show();
    compactDialog.selectPage(QStringLiteral("theme"));
    QApplication::processEvents();
    const auto cardBySection = [&compactDialog](const QString& section) -> QFrame* {
      for (QFrame* frame : compactDialog.findChildren<QFrame*>())
      {
        if (frame->property("themeSection").toString() == section)
        {
          return frame;
        }
      }
      return nullptr;
    };
    auto* compactFont = cardBySection(QStringLiteral("font"));
    auto* compactPalette = cardBySection(QStringLiteral("palette"));
    auto* compactCanvas = cardBySection(QStringLiteral("canvas"));
    auto* compactPoint = cardBySection(QStringLiteral("point"));
    expect(compactFont != nullptr && compactPalette != nullptr && compactCanvas != nullptr &&
               compactPoint != nullptr,
           QStringLiteral("最小卡片缺少主题页卡片"));
    if (compactFont != nullptr && compactPalette != nullptr && compactCanvas != nullptr &&
        compactPoint != nullptr)
    {
      expect(compactFont->width() == compactCanvas->width() &&
                 compactPalette->width() == compactPoint->width(),
             QStringLiteral("两行主题卡片的左右列宽应保持对齐"));
      for (const QString& name :
           {QStringLiteral("settingsStationColorButton"),
            QStringLiteral("settingsLabelColorButton"),
            QStringLiteral("settingsRouteColorButton")})
      {
        auto* button = compactDialog.findChild<QPushButton*>(name);
        if (button == nullptr)
        {
          expect(false, QStringLiteral("最小卡片缺少画布取色片：%1").arg(name));
          continue;
        }
        const QRect rect(button->mapTo(compactCanvas, QPoint(0, 0)), button->size());
        expect(rect.left() >= 10 && rect.right() <= compactCanvas->width() - 10,
               QStringLiteral("最小卡片下画布取色片超出卡片：%1").arg(name));
      }
    }
    compactDialog.hide();
  }

  auto* fontFamily = dialog.findChild<AntComboBox*>(QStringLiteral("settingsFontFamily"));
  auto* fontSize = dialog.findChild<AntBaseDoubleSpinBox*>(QStringLiteral("settingsFontSize"));
  auto* fontPath = dialog.findChild<QLabel*>(QStringLiteral("settingsFontConfigPath"));
  expect(fontFamily != nullptr && fontSize != nullptr && fontPath != nullptr,
         QStringLiteral("主题页缺少字体/字号/保存路径控件"));
  expect(fontSize != nullptr && fontSize->decimals() == 0,
         QStringLiteral("字号应为整数 Ant 数字框"));
  if (fontFamily != nullptr)
  {
    expectEq(fontFamily->currentData().toString(), QStringLiteral("SimSun"),
             QStringLiteral("字体初值"));
    expect(fontFamily->count() >= 2, QStringLiteral("字体下拉应有默认项和配置字体项"));

    // 长列表：弹层高度封顶，超出部分用滚动条；不改变当前选择。
    const int fontIndexBefore = fontFamily->currentIndex();
    fontFamily->showPopup();
    QApplication::processEvents();
    auto* fontPopup = fontFamily->findChild<QWidget*>(QStringLiteral("antComboBoxPopup"));
    auto* fontList =
        fontFamily->findChild<QListView*>(QStringLiteral("antComboBoxPopupList"));
    expect(fontFamily->isPopupVisible(), QStringLiteral("字体下拉弹层未展开"));
    expect(fontPopup != nullptr && fontPopup->height() <= 280,
           QStringLiteral("字体弹层高度未按 240px 上限封顶"));
    expect(fontList != nullptr && fontList->model() != nullptr &&
               fontList->model()->rowCount() == fontFamily->count(),
           QStringLiteral("字体弹层行数与下拉项数不一致"));
    if (fontList != nullptr && fontFamily->count() > 6)
    {
      expect(fontList->verticalScrollBar() != nullptr &&
                 fontList->verticalScrollBar()->maximum() > 0,
             QStringLiteral("字体长列表应出现滚动条"));
    }
    fontFamily->hidePopup();
    expect(fontFamily->currentIndex() == fontIndexBefore,
           QStringLiteral("展开字体弹层不应改变当前字体"));
  }
  if (fontSize != nullptr)
  {
    expect(fontSize->value() == 14, QStringLiteral("字号初值"));
    expect(fontSize->specialValueText() == QStringLiteral("保持默认"),
           QStringLiteral("字号 0 应显示为保持默认"));
  }
  if (fontPath != nullptr)
  {
    expect(fontPath->text().contains(QStringLiteral("ant_ui.json")),
           QStringLiteral("字体保存路径未显示"));
  }

  {
    const QVector<ant_ui::ui::ThemeColorOption> options = themeColorOptions();
    expect(options.size() == 11, QStringLiteral("界面配色应有 11 项"));
    bool hasUnifiedToolbarBackground = false;
    bool hasLegacyActionBackground = false;
    bool titleBarLabelExposed = false;
    for (const ant_ui::ui::ThemeColorOption& option : options)
    {
      hasUnifiedToolbarBackground =
          hasUnifiedToolbarBackground ||
          option.key == QStringLiteral("theme_tool_menu_bar_bg");
      hasLegacyActionBackground =
          hasLegacyActionBackground ||
          option.key == QStringLiteral("theme_tool_action_bar_bg");
      titleBarLabelExposed =
          titleBarLabelExposed ||
          (option.key == QStringLiteral("theme_top_bar_bg") &&
           option.label.contains(QStringLiteral("标题栏")));
      auto* button = dialog.findChild<AntButton*>(
          QStringLiteral("settings_") + option.key);
      expect(button != nullptr,
             QStringLiteral("主题页缺少界面配色控件：%1").arg(option.key));
      if (button != nullptr)
      {
        expectEq(button->text(), option.defaultColor,
                 QStringLiteral("界面配色默认值不对：%1").arg(option.key));
      }
    }
    expect(hasUnifiedToolbarBackground && !hasLegacyActionBackground,
           QStringLiteral("工具栏背景应统一到 theme_tool_menu_bar_bg"));
    expect(titleBarLabelExposed, QStringLiteral("顶部系统栏配色应明确覆盖自绘标题栏"));
    const SettingsValues themeValues = dialog.values();
    expect(themeValues.themeColors.size() == 11,
           QStringLiteral("界面配色回读项数不对"));
    expectEq(themeValues.themeColors.value(QStringLiteral("theme_top_bar_bg")),
             QStringLiteral("#ffffff"), QStringLiteral("顶部系统栏背景回读"));
    expectEq(themeValues.themeColors.value(QStringLiteral("theme_accent")),
             QStringLiteral("#4a90d9"), QStringLiteral("强调色回读"));
  }

  {
    SettingsInitial colorInitial = makeInitial();
    colorInitial.themeColors.insert(QStringLiteral("theme_top_bar_bg"),
                                    QStringLiteral("#123456"));
    colorInitial.themeColors.insert(QStringLiteral("theme_accent"),
                                    QStringLiteral("#80ff0000"));
    SettingsDialog colorDialog(colorInitial);
    colorDialog.show();
    QApplication::processEvents();
    auto* topBg = colorDialog.findChild<AntButton*>(
        QStringLiteral("settings_theme_top_bar_bg"));
    auto* accent = colorDialog.findChild<AntButton*>(
        QStringLiteral("settings_theme_accent"));
    expect(topBg != nullptr && topBg->text() == QStringLiteral("#123456"),
           QStringLiteral("顶部系统栏背景初值未回显"));
    expect(accent != nullptr && accent->text() == QStringLiteral("#80ff0000"),
           QStringLiteral("强调色透明度初值未回显"));
    const SettingsValues colorValues = colorDialog.values();
    expectEq(colorValues.themeColors.value(QStringLiteral("theme_top_bar_bg")),
             QStringLiteral("#123456"), QStringLiteral("顶部系统栏背景初值回读"));
    expectEq(colorValues.themeColors.value(QStringLiteral("theme_accent")),
             QStringLiteral("#80ff0000"), QStringLiteral("强调色透明度初值回读"));
    expectEq(colorValues.themeColors.value(QStringLiteral("theme_status_bar_bg")),
             QStringLiteral("#ffffff"), QStringLiteral("未覆盖的界面配色仍回退默认"));
    colorDialog.selectPage(QStringLiteral("theme"));
    auto* preset = colorDialog.findChild<AntComboBox*>(QStringLiteral("settingsThemePreset"));
    const QStringList names{QStringLiteral("初版"), QStringLiteral("原味 ANT"), QStringLiteral("极夜蓝图"),
                            QStringLiteral("薄荷日光"), QStringLiteral("熔岩信号"),
                            QStringLiteral("电子葡萄"), QStringLiteral("海盐苏打")};
    const QStringList topBackgrounds{QStringLiteral("#1c2431"), QStringLiteral("#1f1f1f"),
                                     QStringLiteral("#071725"),
                                     QStringLiteral("#e4eee5"), QStringLiteral("#1a130f"),
                                     QStringLiteral("#171225"), QStringLiteral("#cfe7f0")};
    expect(preset != nullptr && preset->count() == names.size() + 1,
           QStringLiteral("应有初版、工坊六套预设和自定义项"));
    if (preset != nullptr && topBg != nullptr)
    {
      expectEq(preset->currentText(), QStringLiteral("自定义"),
               QStringLiteral("已有配置颜色应显示为自定义"));
      QMap<QString, QColor> previewedColors;
      QObject::connect(&colorDialog, &SettingsDialog::themeColorsEdited, &colorDialog,
                       [&previewedColors](const QMap<QString, QColor>& colors) {
                         previewedColors = colors;
                       });
      for (int i = 0; i < names.size(); ++i)
      {
        QKeyEvent nextPreset(QEvent::KeyPress, Qt::Key_Down, Qt::NoModifier);
        QApplication::sendEvent(preset, &nextPreset);
        expectEq(preset->currentText(), names.at(i), QStringLiteral("主题预设名称"));
        expectEq(topBg->text(), topBackgrounds.at(i), QStringLiteral("切换预设后更新色块"));
        expectEq(previewedColors.value(QStringLiteral("theme_top_bar_bg")).name(),
                 topBackgrounds.at(i), QStringLiteral("切换预设后发送区域预览配色"));
        expect(previewedColors.size() == themeColorOptions().size(),
               QStringLiteral("切换预设后应预览全部区域配色"));
      }
      const QColor customColor(QStringLiteral("#80123456"));
      const bool nativeDialogsDisabled = QApplication::testAttribute(Qt::AA_DontUseNativeDialogs);
      QApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
      QTimer::singleShot(0, &colorDialog, [customColor]() {
        if (auto* picker = qobject_cast<QColorDialog*>(QApplication::activeModalWidget()))
        {
          picker->setCurrentColor(customColor);
          picker->accept();
        }
      });
      topBg->click();
      QApplication::setAttribute(Qt::AA_DontUseNativeDialogs, nativeDialogsDisabled);
      expectEq(preset->currentText(), QStringLiteral("自定义"),
               QStringLiteral("手动调整预设颜色后应显示为自定义"));
      expectEq(colorDialog.values().themeColors.value(QStringLiteral("theme_top_bar_bg")),
               customColor.name(QColor::HexArgb), QStringLiteral("手动调整预设颜色后可保存"));
    }
    colorDialog.hide();
  }

  {
    // 部署工具栏尺寸统一由 ant_ui.json 配置，主题页不再生成对应控件。
    for (const ant_ui::ui::ToolbarMetricOption& option :
         ant_ui::ui::toolbarMetricOptions())
    {
      expect(dialog.findChild<QWidget*>(
                 QStringLiteral("settingsToolbarMetric_") + option.key) == nullptr,
             QStringLiteral("设置窗口不应再提供工具栏尺寸控件：%1").arg(option.key));
    }
    for (const QLabel* label : dialog.findChildren<QLabel*>())
    {
      expect(label->text() != QStringLiteral("部署工具栏尺寸"),
             QStringLiteral("设置窗口不应再显示部署工具栏尺寸分区"));
    }
  }

  dialog.selectPage(QStringLiteral("basic"));
  expect(pages != nullptr && pages->currentIndex() == 0, QStringLiteral("selectPage(basic) 未切页"));

  {
    // AntComboBox：弹层展开、键盘下移 + Enter 提交、Esc 取消。
    auto* basicStart = dialog.findChild<AntComboBox*>(QStringLiteral("settingsStartPage"));
    expect(basicStart != nullptr, QStringLiteral("启动页应使用 AntComboBox"));
    if (basicStart != nullptr)
    {
      expect(basicStart->count() == 2, QStringLiteral("启动页下拉应有 2 项"));
      int activatedIndex = -1;
      QObject::connect(basicStart,
                       static_cast<void (QComboBox::*)(int)>(&QComboBox::activated),
                       [&activatedIndex](int index) { activatedIndex = index; });

      basicStart->showPopup();
      QApplication::processEvents();
      expect(basicStart->isPopupVisible(), QStringLiteral("AntComboBox 弹层未展开"));

      auto* popup = basicStart->findChild<QWidget*>(QStringLiteral("antComboBoxPopup"));
      auto* popupList =
          basicStart->findChild<QListView*>(QStringLiteral("antComboBoxPopupList"));
      expect(popup != nullptr && popup->isVisible(), QStringLiteral("缺少可见的下拉弹层"));
      expect(popupList != nullptr && popupList->model() != nullptr,
             QStringLiteral("下拉弹层缺少列表模型"));
      if (popupList != nullptr && popupList->model() != nullptr)
      {
        expect(popupList->model()->rowCount() == basicStart->count(),
               QStringLiteral("弹层行数与下拉项数不一致"));
        expect(popupList->currentIndex().row() == basicStart->currentIndex(),
               QStringLiteral("弹层未定位到当前选项"));

        QKeyEvent down(QEvent::KeyPress, Qt::Key_Down, Qt::NoModifier);
        QApplication::sendEvent(popupList, &down);
        QApplication::processEvents();
        QKeyEvent enter(QEvent::KeyPress, Qt::Key_Return, Qt::NoModifier);
        QApplication::sendEvent(popupList, &enter);
        QApplication::processEvents();
      }
      expect(!basicStart->isPopupVisible(), QStringLiteral("Enter 选择后弹层应关闭"));
      expect(basicStart->currentIndex() == 1, QStringLiteral("键盘下移后应选中第 2 项"));
      expect(activatedIndex == 1, QStringLiteral("弹层选择应发出 activated(1)"));

      const int indexBeforeEscape = basicStart->currentIndex();
      basicStart->showPopup();
      QApplication::processEvents();
      auto* escapeList =
          basicStart->findChild<QListView*>(QStringLiteral("antComboBoxPopupList"));
      if (escapeList != nullptr)
      {
        QKeyEvent escape(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
        QApplication::sendEvent(escapeList, &escape);
        QApplication::processEvents();
      }
      expect(!basicStart->isPopupVisible(), QStringLiteral("Esc 应关闭 AntComboBox 弹层"));
      expect(basicStart->currentIndex() == indexBeforeEscape,
             QStringLiteral("Esc 不应改变下拉当前项"));

      basicStart->hidePopup();
      basicStart->setCurrentIndex(0);
    }
  }

  auto* tabs = dialog.findChild<QTabWidget*>(QStringLiteral("settingsNetworkTabs"));
  expect(tabs != nullptr && tabs->count() == 2, QStringLiteral("网络页应有 2 个标签"));
  if (tabs != nullptr)
  {
    expectEq(tabs->tabText(0), QStringLiteral("连接配置"), QStringLiteral("网络页标签 1"));
    expectEq(tabs->tabText(1), QStringLiteral("本机网卡"), QStringLiteral("网络页标签 2"));
  }
  auto* connectionTable =
      dialog.findChild<QTableWidget*>(QStringLiteral("settingsConnectionTable"));
  expect(connectionTable != nullptr && connectionTable->rowCount() == 2,
         QStringLiteral("连接表应有 2 行"));
  auto* editors = dialog.findChild<QStackedWidget*>(QStringLiteral("settingsConnectionEditors"));
  dialog.selectNetworkEntry(QStringLiteral("listen"));
  expect(pages != nullptr && pages->currentIndex() == 1, QStringLiteral("未切到网络页"));
  expect(connectionTable != nullptr && connectionTable->currentRow() == 1,
         QStringLiteral("未选中本机监听行"));
  expect(editors != nullptr && editors->currentIndex() == 1,
         QStringLiteral("未切到本机监听编辑器"));
  dialog.selectNetworkEntry(QStringLiteral("gateway"));
  expect(connectionTable != nullptr && connectionTable->currentRow() == 0,
         QStringLiteral("未选中车体网关行"));
  expect(editors != nullptr && editors->currentIndex() == 0,
         QStringLiteral("未切到车体网关编辑器"));

  auto* listenAddress = dialog.findChild<AntBaseInput*>(QStringLiteral("settingsListenAddress"));
  auto* listenPort = dialog.findChild<AntBaseDoubleSpinBox*>(QStringLiteral("settingsListenPort"));
  auto* vehicleHost = dialog.findChild<AntBaseInput*>(QStringLiteral("settingsVehicleHost"));
  auto* vehiclePort = dialog.findChild<AntBaseDoubleSpinBox*>(QStringLiteral("settingsVehiclePort"));
  auto* autoConnect = dialog.findChild<QCheckBox*>(QStringLiteral("settingsAutoConnect"));
  auto* startPage = dialog.findChild<AntComboBox*>(QStringLiteral("settingsStartPage"));
  expect(listenAddress != nullptr && listenPort != nullptr && vehicleHost != nullptr &&
             vehiclePort != nullptr && autoConnect != nullptr && startPage != nullptr,
         QStringLiteral("缺少网络页/基础页输入控件"));
  expect(listenPort != nullptr && listenPort->decimals() == 0 &&
             vehiclePort != nullptr && vehiclePort->decimals() == 0,
         QStringLiteral("端口应为整数 Ant 数字框"));
  auto* saveButton = dialog.findChild<AntButton*>(QStringLiteral("settingsSaveButton"));
  auto* cancelButton = dialog.findChild<AntButton*>(QStringLiteral("settingsCancelButton"));
  expect(saveButton != nullptr && saveButton->variant() == AntButton::Variant::Primary,
         QStringLiteral("保存应为 AntButton 主按钮"));
  expect(cancelButton != nullptr && cancelButton->variant() == AntButton::Variant::Secondary,
         QStringLiteral("取消应为 AntButton 次按钮"));
  if (listenAddress != nullptr)
  {
    listenAddress->setText(QStringLiteral("127.0.0.1"));
  }
  if (listenPort != nullptr)
  {
    listenPort->setValue(9400);
  }
  if (vehicleHost != nullptr)
  {
    vehicleHost->setText(QStringLiteral("192.168.1.190"));
  }
  if (vehiclePort != nullptr)
  {
    vehiclePort->setValue(9200);
  }
  if (autoConnect != nullptr)
  {
    autoConnect->setChecked(true);
  }
  if (startPage != nullptr)
  {
    startPage->setCurrentIndex(1);
  }

  SettingsValues values = dialog.values();
  expectEq(values.listenAddress, QStringLiteral("127.0.0.1"), QStringLiteral("监听地址回读"));
  expect(values.listenPort == 9400, QStringLiteral("监听端口回读"));
  expectEq(values.vehicleHost, QStringLiteral("192.168.1.190"), QStringLiteral("网关地址回读"));
  expect(values.vehiclePort == 9200, QStringLiteral("网关端口回读"));
  expect(values.autoConnect, QStringLiteral("自动连接回读"));
  expectEq(values.startPageKey, QStringLiteral("tool1"), QStringLiteral("启动页回读"));
  expectEq(values.fontFamily, QStringLiteral("SimSun"), QStringLiteral("字体回读"));
  expect(values.fontSize == 14, QStringLiteral("字号回读"));

  if (fontSize != nullptr)
  {
    fontSize->setValue(16);
  }
  if (fontFamily != nullptr)
  {
    fontFamily->setCurrentIndex(0);
  }
  values = dialog.values();
  expectEq(values.fontFamily, QString(), QStringLiteral("跟随系统回读"));
  expect(values.fontSize == 16, QStringLiteral("修改后字号回读"));

  QString connectedHost;
  int connectedPort = 0;
  QObject::connect(&dialog, &SettingsDialog::connectRequested,
                   [&connectedHost, &connectedPort](const QString& host, int port) {
                     connectedHost = host;
                     connectedPort = port;
                   });
  auto* connectButton = dialog.findChild<AntButton*>(QStringLiteral("settingsConnectButton"));
  expect(connectButton != nullptr &&
             connectButton->variant() == AntButton::Variant::Primary,
         QStringLiteral("连接按钮应为 AntButton 主按钮"));
  if (connectButton != nullptr)
  {
    connectButton->click();
  }
  expectEq(connectedHost, QStringLiteral("192.168.1.190"), QStringLiteral("连接信号地址"));
  expect(connectedPort == 9200, QStringLiteral("连接信号端口"));

  SettingsInitial connectedInitial = makeInitial();
  connectedInitial.link.connected = true;
  connectedInitial.link.linkState = QStringLiteral("正常");
  connectedInitial.link.rttMs = 3;
  connectedInitial.link.maxRttMs = 8;
  connectedInitial.link.jitterMs = 1;
  SettingsDialog connectedDialog(connectedInitial);
  connectedDialog.show();
  QApplication::processEvents();
  bool disconnected = false;
  QObject::connect(&connectedDialog, &SettingsDialog::disconnectRequested,
                   [&disconnected]() { disconnected = true; });
  auto* disconnectButton =
      connectedDialog.findChild<AntButton*>(QStringLiteral("settingsDisconnectButton"));
  expect(disconnectButton != nullptr && disconnectButton->isEnabled(),
         QStringLiteral("已连接时断开按钮应可用"));
  if (disconnectButton != nullptr)
  {
    disconnectButton->click();
  }
  expect(disconnected, QStringLiteral("断开信号未发出"));
  connectedDialog.hide();

  int providerCalls = 0;
  SettingsInitial liveInitial = makeInitial();
  liveInitial.link.connected = true;
  liveInitial.link.linkState = QStringLiteral("正常");
  liveInitial.link.rttMs = 3;
  liveInitial.link.maxRttMs = 8;
  liveInitial.link.jitterMs = 1;
  liveInitial.linkProvider = [&providerCalls, &liveInitial]() {
    ++providerCalls;
    SettingsLinkSnapshot snapshot = liveInitial.link;
    snapshot.rttMs = 42;
    snapshot.maxRttMs = 50;
    snapshot.jitterMs = 4;
    return snapshot;
  };
  SettingsDialog liveDialog(liveInitial);
  liveDialog.show();
  QApplication::processEvents();
  auto* refreshButton =
      liveDialog.findChild<AntButton*>(QStringLiteral("settingsNetworkRefresh"));
  auto* linkStatus = liveDialog.findChild<QLabel*>(QStringLiteral("settingsLinkStatusLabel"));
  expect(refreshButton != nullptr && refreshButton->variant() == AntButton::Variant::Secondary,
         QStringLiteral("刷新应为 AntButton 次按钮"));
  expect(linkStatus != nullptr, QStringLiteral("缺少链路状态条"));
  const int callsBefore = providerCalls;
  if (refreshButton != nullptr)
  {
    refreshButton->click();
  }
  expect(providerCalls > callsBefore, QStringLiteral("刷新未调用状态来源"));
  expect(linkStatus != nullptr && linkStatus->text().contains(QStringLiteral("42")),
         QStringLiteral("刷新后状态条未更新 RTT"));
  liveDialog.hide();

  auto* canvasMode = dialog.findChild<AntComboBox*>(QStringLiteral("settingsCanvasMode"));
  expect(canvasMode != nullptr && canvasMode->count() == 4, QStringLiteral("画布配色应有 4 项"));
  if (canvasMode != nullptr)
  {
    canvasMode->setCurrentIndex(1);
    expect(canvasMode->currentData().toString() == QStringLiteral("#2b2f33"),
           QStringLiteral("深色预设数据不对"));
    values = dialog.values();
    expectEq(values.canvasBackground, QStringLiteral("#2b2f33"), QStringLiteral("画布配色回读"));
    expect(!values.canvasFollowConfig, QStringLiteral("深色不应是跟随配置"));
    canvasMode->setCurrentIndex(0);
    values = dialog.values();
    expect(values.canvasFollowConfig, QStringLiteral("跟随配置未回读"));
  }

  auto* labelColor = dialog.findChild<AntButton*>(QStringLiteral("settingsLabelColorButton"));
  auto* labelChip = dialog.findChild<QLabel*>(QStringLiteral("settingsLabelColorChip"));
  expect(labelColor != nullptr && labelChip != nullptr,
         QStringLiteral("主题页缺少站点名颜色控件/预览色块"));
  if (labelColor != nullptr)
  {
    expectEq(labelColor->text(), QStringLiteral("#396059"),
             QStringLiteral("站点名颜色默认应为 #396059"));
  }
  if (labelChip != nullptr)
  {
    expect(labelChip->styleSheet().contains(QStringLiteral("#396059")),
           QStringLiteral("站点名颜色预览色块未使用默认色"));
  }
  values = dialog.values();
  expectEq(values.labelColor, QStringLiteral("#396059"), QStringLiteral("站点名颜色默认回读"));

  {
    SettingsInitial labelInitial = makeInitial();
    labelInitial.labelColor = QStringLiteral("#123456");
    SettingsDialog labelDialog(labelInitial);
    labelDialog.show();
    QApplication::processEvents();
    auto* customLabel =
        labelDialog.findChild<AntButton*>(QStringLiteral("settingsLabelColorButton"));
    auto* customChip =
        labelDialog.findChild<QLabel*>(QStringLiteral("settingsLabelColorChip"));
    expect(customLabel != nullptr && customLabel->text() == QStringLiteral("#123456"),
           QStringLiteral("站点名颜色初值未回显"));
    expect(customChip != nullptr &&
               customChip->styleSheet().contains(QStringLiteral("#123456")),
           QStringLiteral("站点名颜色预览色块未使用初值"));
    expectEq(labelDialog.values().labelColor, QStringLiteral("#123456"),
             QStringLiteral("站点名颜色初值回读"));
    labelDialog.hide();
  }

  // 需求 7/8：站点颜色、路线颜色、路线线宽、站点名称加粗。
  auto* stationColor = dialog.findChild<AntButton*>(QStringLiteral("settingsStationColorButton"));
  auto* routeColor = dialog.findChild<AntButton*>(QStringLiteral("settingsRouteColorButton"));
  auto* lineWidth = dialog.findChild<QDoubleSpinBox*>(QStringLiteral("settingsLineWidthSpin"));
  auto* boldCheck = dialog.findChild<QCheckBox*>(QStringLiteral("settingsStationLabelBoldCheck"));
  expect(stationColor != nullptr && routeColor != nullptr && lineWidth != nullptr &&
             boldCheck != nullptr,
         QStringLiteral("主题页缺少站点/路线样式控件（需求 7/8）"));
  if (stationColor != nullptr)
  {
    expectEq(stationColor->text(), QStringLiteral("#396059"),
             QStringLiteral("站点颜色默认应为 #396059"));
  }
  if (routeColor != nullptr)
  {
    expectEq(routeColor->text(), QStringLiteral("#7a7f7b"),
             QStringLiteral("路线颜色默认应为 #7A7F7B"));
  }
  if (lineWidth != nullptr)
  {
    expect(lineWidth->value() > 0.019 && lineWidth->value() < 0.03,
           QStringLiteral("路线线宽默认应在 0.02 附近"));
  }
  if (boldCheck != nullptr)
  {
    expect(boldCheck->isChecked(), QStringLiteral("站点名称默认加粗"));
  }
  values = dialog.values();
  expectEq(values.stationColor, QStringLiteral("#396059"), QStringLiteral("站点颜色默认回读"));
  expectEq(values.routeColor, QStringLiteral("#7a7f7b"), QStringLiteral("路线颜色默认回读"));
  expect(values.lineWidth > 0.019 && values.lineWidth < 0.03,
         QStringLiteral("路线线宽默认回读"));
  expect(values.stationLabelBold, QStringLiteral("站点名称加粗默认回读"));

  {
    SettingsInitial styleInitial = makeInitial();
    styleInitial.stationColor = QStringLiteral("#112233");
    styleInitial.routeColor = QStringLiteral("#445566");
    styleInitial.lineWidth = 0.05;
    styleInitial.stationLabelBold = false;
    SettingsDialog styleDialog(styleInitial);
    styleDialog.show();
    QApplication::processEvents();
    auto* styledStation =
        styleDialog.findChild<AntButton*>(QStringLiteral("settingsStationColorButton"));
    auto* styledRoute =
        styleDialog.findChild<AntButton*>(QStringLiteral("settingsRouteColorButton"));
    auto* styledWidth =
        styleDialog.findChild<QDoubleSpinBox*>(QStringLiteral("settingsLineWidthSpin"));
    auto* styledBold =
        styleDialog.findChild<QCheckBox*>(QStringLiteral("settingsStationLabelBoldCheck"));
    expect(styledStation != nullptr && styledStation->text() == QStringLiteral("#112233"),
           QStringLiteral("站点颜色初值未回显"));
    expect(styledRoute != nullptr && styledRoute->text() == QStringLiteral("#445566"),
           QStringLiteral("路线颜色初值未回显"));
    expect(styledWidth != nullptr && qAbs(styledWidth->value() - 0.05) < 1e-6,
           QStringLiteral("路线线宽初值未回显"));
    expect(styledBold != nullptr && !styledBold->isChecked(),
           QStringLiteral("站点名称加粗初值未回显"));
    const SettingsValues styledValues = styleDialog.values();
    expectEq(styledValues.stationColor, QStringLiteral("#112233"),
             QStringLiteral("站点颜色初值回读"));
    expectEq(styledValues.routeColor, QStringLiteral("#445566"),
             QStringLiteral("路线颜色初值回读"));
    expect(qAbs(styledValues.lineWidth - 0.05) < 1e-6, QStringLiteral("路线线宽初值回读"));
    expect(!styledValues.stationLabelBold, QStringLiteral("站点名称加粗初值回读"));
    styleDialog.hide();
  }

  auto* pointMode = dialog.findChild<AntComboBox*>(QStringLiteral("settingsPointColorMode"));
  auto* pointColor = dialog.findChild<AntButton*>(QStringLiteral("settingsPointColorButton"));
  auto* pointLow = dialog.findChild<AntButton*>(QStringLiteral("settingsPointLowColorButton"));
  auto* pointHigh = dialog.findChild<AntButton*>(QStringLiteral("settingsPointHighColorButton"));
  auto* pointLowChip = dialog.findChild<QLabel*>(QStringLiteral("settingsPointLowChip"));
  auto* pointHighChip = dialog.findChild<QLabel*>(QStringLiteral("settingsPointHighChip"));
  expect(pointMode != nullptr && pointColor != nullptr && pointLow != nullptr &&
             pointHigh != nullptr,
         QStringLiteral("主题页缺少点云颜色控件"));
  expect(pointLowChip != nullptr && pointHighChip != nullptr,
         QStringLiteral("预览缺少点云低处/高处色块"));
  if (pointMode != nullptr)
  {
    expect(pointMode->count() == 3, QStringLiteral("点云着色应有 3 项"));
    expectEq(pointMode->currentData().toString(), QStringLiteral("single"),
             QStringLiteral("点云着色默认单色"));
  }
  if (pointColor != nullptr)
  {
    expect(pointColor->isEnabled(), QStringLiteral("默认单色时点云颜色按钮应可用"));
    expectEq(pointColor->text(), QStringLiteral("#55aaff"),
             QStringLiteral("默认点云颜色为 #55aaff"));
  }
  if (pointLow != nullptr && pointHigh != nullptr)
  {
    expect(!pointLow->isEnabled() && !pointHigh->isEnabled(),
           QStringLiteral("单色模式不应启用渐变颜色按钮"));
  }
  values = dialog.values();
  expectEq(values.pointColorMode, QStringLiteral("single"), QStringLiteral("点云模式回读"));
  expectEq(values.pointColor, QStringLiteral("#55aaff"), QStringLiteral("点云默认 #55aaff 回读"));

  if (pointMode != nullptr)
  {
    pointMode->setCurrentIndex(pointMode->findData(QStringLiteral("gradient")));
    expect(pointLow != nullptr && pointLow->isEnabled() && pointHigh != nullptr &&
               pointHigh->isEnabled(),
           QStringLiteral("渐变模式应启用低/高颜色按钮"));
    expect(pointColor != nullptr && !pointColor->isEnabled(),
           QStringLiteral("渐变模式不应启用单色按钮"));
    values = dialog.values();
    expectEq(values.pointColorMode, QStringLiteral("gradient"), QStringLiteral("渐变模式回读"));
    expect(QColor(values.pointColorLow).isValid() && QColor(values.pointColorHigh).isValid(),
           QStringLiteral("渐变两色应为有效颜色"));

    pointMode->setCurrentIndex(pointMode->findData(QStringLiteral("auto")));
    expect(pointColor != nullptr && !pointColor->isEnabled() && pointLow != nullptr &&
               !pointLow->isEnabled() && pointHigh != nullptr && !pointHigh->isEnabled(),
           QStringLiteral("跟随画布模式不应启用颜色按钮"));
    values = dialog.values();
    expectEq(values.pointColorMode, QStringLiteral("auto"),
             QStringLiteral("跟随画布模式回读"));

    pointMode->setCurrentIndex(pointMode->findData(QStringLiteral("single")));
  }

  {
    SettingsInitial gradientInitial = makeInitial();
    gradientInitial.pointColorMode = QStringLiteral("gradient");
    gradientInitial.pointColorLow = QStringLiteral("#112233");
    gradientInitial.pointColorHigh = QStringLiteral("#445566");
    SettingsDialog gradientDialog(gradientInitial);
    gradientDialog.show();
    QApplication::processEvents();

    auto* gradientMode =
        gradientDialog.findChild<AntComboBox*>(QStringLiteral("settingsPointColorMode"));
    auto* gradientLowChip =
        gradientDialog.findChild<QLabel*>(QStringLiteral("settingsPointLowChip"));
    auto* gradientHighChip =
        gradientDialog.findChild<QLabel*>(QStringLiteral("settingsPointHighChip"));
    expect(gradientMode != nullptr &&
               gradientMode->currentData().toString() == QStringLiteral("gradient"),
           QStringLiteral("渐变初值未回显"));
    expect(gradientLowChip != nullptr &&
               gradientLowChip->styleSheet().contains(QStringLiteral("#112233")),
           QStringLiteral("渐变低处色块未使用配置颜色"));
    expect(gradientHighChip != nullptr &&
               gradientHighChip->styleSheet().contains(QStringLiteral("#445566")),
           QStringLiteral("渐变高处色块未使用配置颜色"));
    const SettingsValues gradientValues = gradientDialog.values();
    expectEq(gradientValues.pointColorLow, QStringLiteral("#112233"),
             QStringLiteral("渐变低处颜色回读"));
    expectEq(gradientValues.pointColorHigh, QStringLiteral("#445566"),
             QStringLiteral("渐变高处颜色回读"));
    gradientDialog.hide();
  }

  SettingsInitial invalidInitial = makeInitial();
  invalidInitial.vehicleHost.clear();
  invalidInitial.autoConnect = true;
  SettingsDialog invalidDialog(invalidInitial);
  invalidDialog.show();
  QApplication::processEvents();
  invalidDialog.accept();
  expect(invalidDialog.result() != QDialog::Accepted,
         QStringLiteral("自动连接 + 空地址时不应通过"));
  auto* invalidHost =
      invalidDialog.findChild<QLineEdit*>(QStringLiteral("settingsVehicleHost"));
  if (invalidHost != nullptr)
  {
    invalidHost->setText(QStringLiteral("192.168.1.5"));
  }
  invalidDialog.accept();
  expect(invalidDialog.result() == QDialog::Accepted, QStringLiteral("补齐地址后应可保存"));

  auto* adapterTable =
      dialog.findChild<QTableWidget*>(QStringLiteral("settingsAdapterTable"));
  auto* adapterRefresh =
      dialog.findChild<AntButton*>(QStringLiteral("settingsAdapterRefresh"));
  expect(adapterTable != nullptr && adapterRefresh != nullptr &&
             adapterRefresh->variant() == AntButton::Variant::Secondary,
         QStringLiteral("缺少本机网卡表/刷新按钮"));
  if (tabs != nullptr)
  {
    tabs->setCurrentIndex(1);
  }
  QApplication::processEvents();
  if (adapterRefresh != nullptr)
  {
    adapterRefresh->click();
  }
  if (adapterTable != nullptr && adapterTable->rowCount() > 0)
  {
    adapterTable->selectRow(0);
    QApplication::processEvents();
    auto* adapterName = dialog.findChild<QLabel*>(QStringLiteral("settingsAdapterName"));
    expect(adapterName != nullptr && !adapterName->text().isEmpty() &&
               adapterName->text() != QStringLiteral("—"),
           QStringLiteral("网卡详情为空"));
  }

  {
    // 主题页的持久化核心：只改两个值，注释与其他 display 键保留。
    QTemporaryDir fontRoot;
    expect(fontRoot.isValid(), QStringLiteral("字体配置临时目录创建失败"));
    const QString path = fontRoot.filePath(QStringLiteral("ant_ui.json"));
    expect(writeAll(path, R"({
    // 保留注释
    "version": 1,
    "display": {
      "font_family": "SimSun",
      "font_size": 12,
      "canvas_background": "#101418"
    }
  })"),
           QStringLiteral("字体配置种子文件创建失败"));

    DisplayFontSetting setting;
    setting.family = QStringLiteral("Microsoft YaHei");
    setting.size = 15;
    QString error;
    expect(writeDisplayFontSetting(path, setting, &error),
           QStringLiteral("字体配置写入失败：%1").arg(error));
    const QByteArray updated = readAll(path);
    expect(updated.contains("// 保留注释"), QStringLiteral("字体写入丢了注释"));
    expect(updated.contains("\"canvas_background\": \"#101418\""),
           QStringLiteral("字体写入改了其他 display 键"));
    expect(updated.contains("\"font_family\": \"Microsoft YaHei\""),
           QStringLiteral("字体族没有写入"));
    expect(updated.contains("\"font_size\": 15"), QStringLiteral("字号没有写入"));

    DisplayFontSetting readBack;
    expect(readDisplayFontSetting(path, &readBack, &error),
           QStringLiteral("字体配置回读失败：%1").arg(error));
    expectEq(readBack.family, QStringLiteral("Microsoft YaHei"),
             QStringLiteral("字体配置回读字体"));
    expect(readBack.size == 15, QStringLiteral("字体配置回读字号"));

    // display 已存在但字体键缺失：插入新键，画布键保留。
    const QString missingKeysPath = fontRoot.filePath(QStringLiteral("missing-keys.json"));
    expect(writeAll(missingKeysPath, R"({
    "version": 1,
    "display": {
      "canvas_background": "#101418"
    }
  })"),
           QStringLiteral("缺键配置种子文件创建失败"));
    DisplayFontSetting inserted;
    inserted.family = QStringLiteral("SimSun");
    inserted.size = 12;
    expect(writeDisplayFontSetting(missingKeysPath, inserted, &error),
           QStringLiteral("缺键配置写入失败：%1").arg(error));
    const QByteArray missingUpdated = readAll(missingKeysPath);
    expect(missingUpdated.contains("\"canvas_background\": \"#101418\""),
           QStringLiteral("插入字体键时改掉了画布键"));
    DisplayFontSetting insertedBack;
    expect(readDisplayFontSetting(missingKeysPath, &insertedBack, &error),
           QStringLiteral("缺键配置回读失败：%1").arg(error));
    expectEq(insertedBack.family, QStringLiteral("SimSun"),
             QStringLiteral("缺键配置回读字体"));
    expect(insertedBack.size == 12, QStringLiteral("缺键配置回读字号"));

    // 无 display 段：插入 display，其他模块保留。
    const QString noDisplayPath = fontRoot.filePath(QStringLiteral("no-display.json"));
    expect(writeAll(noDisplayPath, R"({
    "version": 1,
    "protocol": { "mode": "v1" }
  })"),
           QStringLiteral("无 display 配置种子文件创建失败"));
    DisplayFontSetting noDisplayFont;
    noDisplayFont.family = QStringLiteral("Microsoft YaHei");
    noDisplayFont.size = 13;
    expect(writeDisplayFontSetting(noDisplayPath, noDisplayFont, &error),
           QStringLiteral("无 display 配置写入失败：%1").arg(error));
    const QByteArray noDisplayUpdated = readAll(noDisplayPath);
    expect(noDisplayUpdated.contains("\"protocol\": { \"mode\": \"v1\" }"),
           QStringLiteral("插入 display 时改掉了 protocol 段"));
    DisplayFontSetting noDisplayBack;
    expect(readDisplayFontSetting(noDisplayPath, &noDisplayBack, &error),
           QStringLiteral("无 display 配置回读失败：%1").arg(error));
    expectEq(noDisplayBack.family, QStringLiteral("Microsoft YaHei"),
             QStringLiteral("无 display 配置回读字体"));
    expect(noDisplayBack.size == 13, QStringLiteral("无 display 配置回读字号"));

    // 非法 JSON：拒绝写入，原字节不变。
    const QString invalidPath = fontRoot.filePath(QStringLiteral("invalid.json"));
    const QByteArray invalid = "{ this is not json // broken\n}";
    expect(writeAll(invalidPath, invalid), QStringLiteral("非法配置种子文件创建失败"));
    expect(!writeDisplayFontSetting(invalidPath, setting, &error) && !error.isEmpty(),
           QStringLiteral("非法 JSON 应拒绝写入并给出错误"));
    expect(readAll(invalidPath) == invalid, QStringLiteral("非法 JSON 写入失败却改了原文件"));
  }

  {
    // 界面配色写回：保留注释和其他 display 键；缺键插入；未知键拒绝。
    QTemporaryDir themeRoot;
    expect(themeRoot.isValid(), QStringLiteral("界面配色临时目录创建失败"));
    const QString path = themeRoot.filePath(QStringLiteral("ant_ui.json"));
    expect(writeAll(path, R"({
    // 保留注释
    "version": 1,
    "display": {
      "style": 1, // 旧风格覆盖
      "font_family": "SimSun",
      "canvas_background": "#101418"
    }
  })"),
           QStringLiteral("界面配色种子文件创建失败"));
    QMap<QString, QString> colors;
    colors.insert(QStringLiteral("theme_top_bar_bg"), QStringLiteral("#123456"));
    colors.insert(QStringLiteral("theme_accent"), QStringLiteral("#80ff0000"));
    QString themeError;
    expect(writeDisplayThemeColors(path, colors, &themeError),
           QStringLiteral("界面配色写入失败：%1").arg(themeError));
    QByteArray updated = readAll(path);
    expect(updated.contains("// 保留注释"), QStringLiteral("界面配色写入丢了注释"));
    expect(updated.contains("\"canvas_background\": \"#101418\""),
           QStringLiteral("界面配色写入改了画布键"));
    expect(updated.contains("\"style\": 0, // 旧风格覆盖"),
           QStringLiteral("保存区域配色应关闭旧风格的覆盖并保留注释"));
    expect(updated.contains("\"theme_top_bar_bg\": \"#123456\""),
           QStringLiteral("界面配色缺键未插入"));
    expect(updated.contains("\"theme_accent\": \"#80ff0000\""),
           QStringLiteral("界面配色未保留透明度"));

    colors.insert(QStringLiteral("theme_top_bar_bg"), QStringLiteral("#abcdef"));
    expect(writeDisplayThemeColors(path, colors, &themeError),
           QStringLiteral("界面配色更新失败：%1").arg(themeError));
    updated = readAll(path);
    expect(updated.contains("\"theme_top_bar_bg\": \"#abcdef\""),
           QStringLiteral("已有界面配色未更新"));
    expect(updated.contains("\"theme_accent\": \"#80ff0000\""),
           QStringLiteral("更新界面配色时改了另一个颜色"));
    using ant_ui::view::ConfigStore;
    ConfigStore::reset();
    expect(ConfigStore::loadDisplayConfig(path, &themeError),
           QStringLiteral("重新读取已保存的区域配色：%1").arg(themeError));
    expectEq(ant_ui::ui::topBarPalette().background.name(), QStringLiteral("#abcdef"),
             QStringLiteral("重新读取配置后应沿用手动保存的区域颜色"));
    ConfigStore::reset();

    QMap<QString, QString> unknown;
    unknown.insert(QStringLiteral("theme_unknown"), QStringLiteral("#123456"));
    const QByteArray before = updated;
    themeError.clear();
    expect(!writeDisplayThemeColors(path, unknown, &themeError) && !themeError.isEmpty(),
           QStringLiteral("未知界面配色键应拒绝"));
    expect(readAll(path) == before, QStringLiteral("未知界面配色键被拒绝后仍改了文件"));

    const QString noDisplayPath = themeRoot.filePath(QStringLiteral("no-display.json"));
    expect(writeAll(noDisplayPath, R"({
    "version": 1,
    "protocol": { "mode": "v1" }
  })"),
           QStringLiteral("无 display 界面配色种子文件创建失败"));
    expect(writeDisplayThemeColors(noDisplayPath, colors, &themeError),
           QStringLiteral("无 display 时界面配色写入失败：%1").arg(themeError));
    const QByteArray noDisplayUpdated = readAll(noDisplayPath);
    expect(noDisplayUpdated.contains("\"protocol\": { \"mode\": \"v1\" }"),
           QStringLiteral("插入 display 时改掉了 protocol 段"));
    expect(noDisplayUpdated.contains("\"theme_top_bar_bg\": \"#abcdef\"") &&
               noDisplayUpdated.contains("\"theme_accent\": \"#80ff0000\""),
           QStringLiteral("无 display 时界面配色未写入"));
  }

  {
    using ant_ui::ui::MaterialProgressBar;
    using ant_ui::ui::PointCloudTransferProgressDialog;
    MaterialProgressBar bar;
    bar.resize(260, 10);
    bar.setRealProgress(45);
    QEventLoop wait;
    QTimer::singleShot(1400, &wait, &QEventLoop::quit);
    wait.exec();
    expect(bar.value() == 45, QStringLiteral("确定进度应平滑到达目标值"));
    bar.setIndeterminate(true);
    expect(bar.isIndeterminate(), QStringLiteral("不确定进度动画应可开启"));
    bar.setIndeterminate(false);
    expect(!bar.isIndeterminate(), QStringLiteral("不确定进度动画应可停止"));

    PointCloudTransferProgressDialog progress(QStringLiteral("导出点云"));
    progress.show();
    progress.setProgress(2, 4);
    auto* progressBar =
        progress.findChild<MaterialProgressBar*>(QStringLiteral("pointCloudProgressBar"));
    auto* valueLabel =
        progress.findChild<QLabel*>(QStringLiteral("pointCloudProgressValue"));
    auto* cancel = progress.findChild<QPushButton*>(QStringLiteral("pointCloudProgressCancel"));
    expect(progressBar != nullptr && valueLabel != nullptr && cancel != nullptr,
           QStringLiteral("进度窗口缺少进度条/计数/取消按钮"));
    expect(valueLabel != nullptr && valueLabel->text() == QStringLiteral("2 / 4"),
           QStringLiteral("进度窗口计数未更新"));
    progress.setIndeterminate();
    expect(progressBar != nullptr && progressBar->isIndeterminate(),
           QStringLiteral("无总量时进度窗口应切为不确定动画"));
    progress.setCancelable(true);
    bool cancelRequested = false;
    QObject::connect(&progress, &PointCloudTransferProgressDialog::cancelRequested,
                     [&]() { cancelRequested = true; });
    if (cancel != nullptr)
    {
      cancel->click();
    }
    expect(cancelRequested, QStringLiteral("进度窗口取消按钮应发出取消请求"));
    progress.hide();
  }

  if (argc > 1)
  {
    SettingsInitial previewInitial = makeInitial();
    previewInitial.link.connected = true;
    previewInitial.link.linkState = QStringLiteral("正常");
    previewInitial.link.rttMs = 3;
    previewInitial.link.maxRttMs = 12;
    previewInitial.link.jitterMs = 2;
    previewInitial.link.protocol = QStringLiteral("v2 三连接");
    previewInitial.link.capabilities = QStringLiteral("文件服务 · 动态订阅");
    SettingsDialog preview(previewInitial);
    preview.selectPage(QStringLiteral("network"));
    preview.show();
    QApplication::processEvents();
    auto* previewTabs =
        preview.findChild<QTabWidget*>(QStringLiteral("settingsNetworkTabs"));
    if (previewTabs != nullptr)
    {
      previewTabs->setCurrentIndex(0);
    }
    // 让网络页截图带上输入框聚焦态，便于人工核对 Ant 聚焦描边。
    if (auto* previewHost =
            preview.findChild<AntBaseInput*>(QStringLiteral("settingsVehicleHost")))
    {
      previewHost->setFocus();
    }
    QApplication::processEvents();
    preview.grab().save(QString::fromLocal8Bit(argv[1]));
    if (argc > 2 && previewTabs != nullptr)
    {
      previewTabs->setCurrentIndex(1);
      QApplication::processEvents();
      preview.grab().save(QString::fromLocal8Bit(argv[2]));
    }
    if (argc > 3)
    {
      preview.selectPage(QStringLiteral("theme"));
      QApplication::processEvents();
      preview.grab().save(QString::fromLocal8Bit(argv[3]));
    }
    if (argc > 8)
    {
      // 参考图配色下的主题页截图：深色画布 + 高度渐变点云 + 暖色站点/路线。
      SettingsInitial styledInitial = makeInitial();
      styledInitial.fontFamily = QStringLiteral("Microsoft YaHei UI");
      styledInitial.fontSize = 10;
      styledInitial.canvasBackground = QStringLiteral("#2b2f33");
      styledInitial.canvasBackgroundConfig = QStringLiteral("#2b2f33");
      styledInitial.canvasOverridden = true;
      styledInitial.labelColor = QStringLiteral("#ffe9bb");
      styledInitial.stationColor = QStringLiteral("#ffc43d");
      styledInitial.routeColor = QStringLiteral("#f1b84f");
      styledInitial.lineWidth = 0.036;
      styledInitial.stationLabelBold = true;
      styledInitial.pointColorMode = QStringLiteral("gradient");
      styledInitial.pointColorLow = QStringLiteral("#ad4e2c");
      styledInitial.pointColorHigh = QStringLiteral("#ffe38a");
      styledInitial.themeColors = {
          {QStringLiteral("theme_top_bar_bg"), QStringLiteral("#111a25")},
          {QStringLiteral("theme_top_bar_fg"), QStringLiteral("#eef3f8")},
          {QStringLiteral("theme_tool_menu_bar_bg"), QStringLiteral("#343841")},
          {QStringLiteral("theme_tool_action_bar_fg"), QStringLiteral("#dfe7ef")},
          {QStringLiteral("theme_station_route_bg"), QStringLiteral("#242c39")},
          {QStringLiteral("theme_station_route_fg"), QStringLiteral("#e6edf5")},
          {QStringLiteral("theme_tool_sidebar_bg"), QStringLiteral("#181f29")},
          {QStringLiteral("theme_tool_sidebar_fg"), QStringLiteral("#cfd9e4")},
          {QStringLiteral("theme_status_bar_bg"), QStringLiteral("#1c2431")},
          {QStringLiteral("theme_status_bar_fg"), QStringLiteral("#b9c6d5")},
          {QStringLiteral("theme_accent"), QStringLiteral("#ffb82e")},
      };
      SettingsDialog styledDialog(styledInitial);
      styledDialog.setAnimationEnabled(false);
      styledDialog.show();
      styledDialog.selectPage(QStringLiteral("theme"));
      QApplication::processEvents();
      styledDialog.grab().save(QString::fromLocal8Bit(argv[8]));
      if (argc > 9)
      {
        styledDialog.setCardSize(QSize(920, 640));
        styledDialog.show();
        styledDialog.selectPage(QStringLiteral("theme"));
        QApplication::processEvents();
        styledDialog.grab().save(QString::fromLocal8Bit(argv[9]));
      }
      styledDialog.hide();
    }
    if (argc > 4)
    {
      preview.selectPage(QStringLiteral("basic"));
      QApplication::processEvents();
      preview.grab().save(QString::fromLocal8Bit(argv[4]));
    }
    if (argc > 6)
    {
      // 数字框悬停态：手动发 Enter 触发箭头滑入动画，等动画走完再截图。
      preview.selectPage(QStringLiteral("network"));
      if (auto* tabs =
              preview.findChild<QTabWidget*>(QStringLiteral("settingsNetworkTabs")))
      {
        tabs->setCurrentIndex(0);
      }
      preview.selectNetworkEntry(QStringLiteral("gateway"));
      QApplication::processEvents();
      if (auto* port =
              preview.findChild<AntBaseDoubleSpinBox*>(QStringLiteral("settingsVehiclePort")))
      {
        QEvent enter(QEvent::Enter);
        QApplication::sendEvent(port, &enter);
        QElapsedTimer wait;
        wait.start();
        while (wait.elapsed() < 350)
        {
          QApplication::processEvents(QEventLoop::AllEvents, 20);
        }
        preview.grab().save(QString::fromLocal8Bit(argv[6]));
      }
    }
    if (argc > 7)
    {
      // 下拉展开态：弹层是独立的 Qt::Popup 窗口，需按全局偏移合成到窗口截图上。
      preview.selectPage(QStringLiteral("theme"));
      QApplication::processEvents();
      auto* combo = preview.findChild<AntComboBox*>(QStringLiteral("settingsCanvasMode"));
      if (combo != nullptr)
      {
        combo->setFocus(Qt::OtherFocusReason);
        QApplication::processEvents();
        combo->showPopup();
        QElapsedTimer wait;
        wait.start();
        while (wait.elapsed() < 180)
        {
          QApplication::processEvents(QEventLoop::AllEvents, 20);
        }

        QPixmap shot = preview.grab();
        auto* popup = combo->findChild<QWidget*>(QStringLiteral("antComboBoxPopup"));
        if (popup != nullptr && popup->isVisible())
        {
          const QPoint offset = popup->mapToGlobal(QPoint(0, 0)) -
                                preview.mapToGlobal(QPoint(0, 0));
          QPainter painter(&shot);
          painter.drawPixmap(offset, popup->grab());
          painter.end();
        }
        const QString path = QString::fromLocal8Bit(argv[7]);
        expect(shot.save(path), QStringLiteral("下拉弹层截图保存失败：%1").arg(path));
        combo->hidePopup();
      }
    }
  }

  {
    QWidget host;
    host.setObjectName(QStringLiteral("settingsSmokeHost"));
    host.resize(1200, 800);
    host.show();
    QApplication::processEvents();

    SettingsDialog overlay(initial, &host);
    overlay.setAnimationEnabled(false);
    overlay.show();
    QApplication::processEvents();

    expect(overlay.isOverlayMode(), QStringLiteral("有宿主时设置窗口应进入 overlay 模式"));
    expect(overlay.size() == host.size(),
           QStringLiteral("overlay 设置窗口应铺满宿主客户区"));
    auto* overlayCard = overlay.findChild<QWidget*>(QStringLiteral("antDialogCard"));
    expect(overlayCard != nullptr &&
               qAbs(overlayCard->geometry().center().x() - overlay.rect().center().x()) <= 2 &&
               qAbs(overlayCard->geometry().center().y() - overlay.rect().center().y()) <= 2,
           QStringLiteral("overlay 设置卡片未居中"));

    if (argc > 5)
    {
      QPixmap shot(host.size());
      shot.fill(Qt::transparent);
      host.render(&shot);
      QPainter painter(&shot);
      overlay.render(&painter, QPoint(0, 0));
      painter.end();
      const QString path = QString::fromLocal8Bit(argv[5]);
      expect(shot.save(path), QStringLiteral("overlay 截图保存失败：%1").arg(path));
    }

    overlay.reject();
    QApplication::processEvents();
    expect(!overlay.isVisible(), QStringLiteral("overlay 设置窗口 reject 后应隐藏"));
  }

  {
    QWidget host;
    host.resize(1200, 800);
    host.show();
    QApplication::processEvents();

    SettingsDialog execOverlay(initial, &host);
    QTimer::singleShot(250, &execOverlay, &SettingsDialog::accept);
    const int execResult = execOverlay.exec();
    expect(execResult == QDialog::Accepted,
           QStringLiteral("overlay 设置窗口 exec/accept 应返回 Accepted"));
  }

  if (g_failures > 0)
  {
    std::printf("settings_dialog_smoke: %d 项失败\n", g_failures);
    return 1;
  }
  std::printf("settings_dialog_smoke: OK\n");
  return 0;
}
