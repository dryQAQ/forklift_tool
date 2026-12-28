/**
 * @file settings_dialog.h
 * @brief 全局「设置」窗口：左侧分页（基础设置/网络/主题/关于）+ 右侧内容。
 *
 * 纯界面层：只负责编辑与校验，不读 QSettings、不写配置文件。主窗口通过
 * SettingsInitial 注入当前值，用户点「保存」后由 values() 取回，落盘与生效方式
 * （监听立即重启、主题保存后立即应用、启动项下次启动生效）由 MainWindow 决定。
 * 主题页的字体/字号与界面配色只编辑注入值，写回 ant_ui.json 由 MainWindow +
 * protocol/config_edit 完成，保持本对话框无文件 IO。点云颜色同样只编辑注入值，写 QSettings 由
 * MainWindow 完成（注入值是当前生效色；只有改动点云颜色时才写本机覆盖键）。
 * 站点名标签颜色同理：只编辑注入值，保存时由 MainWindow 写 param/label_color 覆盖键。
 *
 * 「网络」页参考 Roboshop「高级配置」网络界面的“横向标签 + 左侧列表 + 右侧参数
 * 面板 + 底部状态条”结构，但只覆盖本项目真实具备的能力：
 *   - 车体网关连接目标（TCP 客户端）与本机监听端点；
 *   - 本机网卡只读列表/详情（IP、掩码、MAC、类型、状态）；
 *   - 车体链路状态（RTT/抖动/协议/能力/客户端）。
 * 不提供车体网卡写入、DHCP/静态切换、WiFi 扫描、CPU/内存/温度等本协议不支持的
 * 功能；车体（SRC）网卡 IP 仍需在车体侧修改。
 */
#ifndef ANT_UI_UI_SETTINGS_DIALOG_H
#define ANT_UI_UI_SETTINGS_DIALOG_H

#include <QColor>
#include <QMap>
#include <QString>
#include <QStringList>
#include <QVector>

#include <functional>

#include "ant_ui/ui/ant_dialog.h"

class QCheckBox;
class QDoubleSpinBox;
class QFrame;
class QHideEvent;
class QLabel;
class QLineEdit;
class QListWidget;
class QPushButton;
class QStackedWidget;
class QTableWidget;
class QTabWidget;
class QTimer;
class QWidget;

namespace ant_ui
{
namespace ui
{

class AntComboBox;

/** @brief 「基础设置」里启动页下拉的一项；key 是 display.pages 的稳定 key。 */
struct SettingsPageEntry
{
  QString key;
  QString title;
};

/**
 * @brief 打开/刷新设置窗口时从主窗口取到的一帧链路状态（只读展示）。
 *
 * 由 MainWindow::settingsLinkSnapshot() 生成；对话框按 1 s 周期重新取，
 * 不反过来操作链路。
 */
struct SettingsLinkSnapshot
{
  bool connected{false};
  bool autoReconnect{false};
  /** @brief "host:port"；未配置时为空。 */
  QString endpoint;
  /** @brief 正常 / 延迟升高 / 链路中断 / 等待心跳 / 已连接（心跳关闭）/ 未连接。 */
  QString linkState;
  /** @brief v2 三连接 / v1 单连接。 */
  QString protocol;
  /** @brief 网关能力位摘要，例如「文件服务 · 动态订阅」；无 pong 时为「—」。 */
  QString capabilities;
  qint64 rttMs{-1};
  qint64 maxRttMs{-1};
  qint64 jitterMs{-1};
  bool listening{false};
  /** @brief describeEndpoint() 的文案（已含「监听 …」/「未监听」）。 */
  QString listenState;
  /** @brief 监听端点的短文案（bind:port），底部状态条用。 */
  QString listenEndpoint;
  /** @brief 已连接的服务端客户端（"host:port"），用于本机监听详情。 */
  QStringList serverPeers;
};

/** @brief 打开设置窗口时注入的当前值（只读初始数据）。 */
struct SettingsInitial
{
  QString startPageKey;
  bool autoConnect{false};
  QString listenAddress;
  int listenPort{9201};
  QString vehicleHost;
  int vehiclePort{9100};

  /** @brief 当前生效的画布底色（可能来自 QSettings 覆盖）。 */
  QString canvasBackground;
  /** @brief ant_ui.json 的 display.canvas_background（用于「跟随配置文件」）。 */
  QString canvasBackgroundConfig;
  bool canvasOverridden{false};

  /** @brief 当前配置的界面字体族；空 = 跟随系统（display.font_family 第一个候选）。 */
  QString fontFamily;
  /** @brief 当前配置的界面字号（磅）；0 = 保留各控件原有字号层级。 */
  int fontSize{0};
  /** @brief 当前生效的界面配色（key = display.theme_*，value = #rrggbb/#aarrggbb）。 */
  QMap<QString, QString> themeColors;
  /** @brief 字体设置的保存目标；可能尚不存在（保存时新建）。 */
  QString fontConfigPath;

  /** @brief 画布站点名标签文字颜色（#rrggbb）；空 = 默认 #396059。 */
  QString labelColor;

  // ---- 需求 7/8：站点/路线图元样式（“地图画布”分区）----
  /** @brief 站点球颜色（#rrggbb）；空 = 默认 #396059。 */
  QString stationColor;
  /** @brief 路线基色（#rrggbb）；空 = 默认 #7A7F7B。 */
  QString routeColor;
  /** @brief 路线线宽（米）；<=0 = 内置默认 0.024（0.20 × 站点直径）。 */
  double lineWidth{0.0};
  /** @brief 站点名标签是否加粗（display.station_label_bold，默认 true）。 */
  bool stationLabelBold{true};

  /** @brief 点云着色方式：single / gradient / auto；空 = 默认 single（#55aaff）。 */
  QString pointColorMode;
  /** @brief 单色模式的点颜色（#rrggbb）；空 = 默认 #55aaff。 */
  QString pointColor;
  /** @brief 高度渐变低处颜色（#rrggbb）；空 = 按画布底色取种子色。 */
  QString pointColorLow;
  /** @brief 高度渐变高处颜色（#rrggbb）；空 = 按画布底色取种子色。 */
  QString pointColorHigh;

  QString configPath;
  QString dataRoot;
  QString applicationName;
  QString qtVersion;
  QString platformName;
  /** @brief 车体可访问的本机 IPv4（用于在网卡表里标注「对外地址」）。 */
  QString recommendedLocalIp;

  QVector<SettingsPageEntry> startPages;
  SettingsLinkSnapshot link;
  /** @brief 可选的实时状态来源；为空时只显示注入的那一帧快照。 */
  std::function<SettingsLinkSnapshot()> linkProvider;
};

/** @brief 用户点「保存」后由主窗口落盘的编辑结果。 */
struct SettingsValues
{
  QString startPageKey;
  bool autoConnect{false};
  QString listenAddress;
  int listenPort{9201};
  QString vehicleHost;
  int vehiclePort{9100};
  /** @brief true = 跟随 ant_ui.json，不写本机覆盖值。 */
  bool canvasFollowConfig{false};
  /** @brief 规范化后的 "#rrggbb"；canvasFollowConfig=true 时忽略。 */
  QString canvasBackground;

  /** @brief 保存到 ant_ui.json display.font_family；空 = 跟随系统。 */
  QString fontFamily;
  /** @brief 保存到 ant_ui.json display.font_size；0 = 保留各控件字号层级。 */
  int fontSize{0};
  /** @brief 要保存到 ant_ui.json display.theme_* 的界面配色。 */
  QMap<QString, QString> themeColors;

  /** @brief 画布站点名标签文字颜色（#rrggbb）；默认 #396059。 */
  QString labelColor{QStringLiteral("#396059")};

  // ---- 需求 7/8：站点/路线图元样式 ----
  /** @brief 站点球颜色；默认 #396059。 */
  QString stationColor{QStringLiteral("#396059")};
  /** @brief 路线基色；默认 #7A7F7B。 */
  QString routeColor{QStringLiteral("#7A7F7B")};
  /** @brief 路线线宽（米）；默认 0.024。 */
  double lineWidth{0.024};
  /** @brief 站点名标签是否加粗；默认 true。 */
  bool stationLabelBold{true};

  /** @brief 点云着色方式：single（默认）/ gradient / auto。 */
  QString pointColorMode{QStringLiteral("single")};
  /** @brief 单色模式的点颜色；默认 #55aaff。 */
  QString pointColor{QStringLiteral("#55aaff")};
  /** @brief 高度渐变低处颜色。 */
  QString pointColorLow;
  /** @brief 高度渐变高处颜色。 */
  QString pointColorHigh;
};

class SettingsDialog final : public AntDialog
{
  Q_OBJECT

public:
  explicit SettingsDialog(const SettingsInitial& initial, QWidget* parent = nullptr);

  /** @brief 当前表单的编辑结果（不依赖 accept；测试也可直接读）。 */
  SettingsValues values() const;

  /** @brief 定位到某一页：basic / network / theme / about。 */
  void selectPage(const QString& key);

  /** @brief 网络页定位：gateway（车体网关）/ listen（本机监听）。 */
  void selectNetworkEntry(const QString& key);

  /**
   * @brief 保存校验：自动连接但未填车体网关地址时阻止关闭并跳到网络页。
   *
   * 覆写为 public：测试与其他对话框一样可直接调用 accept()。
   */
  void accept() override;

signals:
  /** @brief 网络页「连接」：主窗口负责实际连接与持久化车体网关地址。 */
  void connectRequested(const QString& host, int port);
  /** @brief 网络页「断开」：主窗口调用 disconnectFromVehicle()。 */
  void disconnectRequested();
  /** @brief 预览主题页正在编辑的区域配色。 */
  void themeColorsEdited(const QMap<QString, QColor>& colors);

protected:
  void hideEvent(QHideEvent* event) override;

private:
  /** @brief 本机网卡表的一行（只读枚举结果）。 */
  struct AdapterRow
  {
    QString name;
    QString typeText;
    QString ipv4Text;
    QString netmaskText;
    QString macText;
    QString stateText;
    bool recommended{false};
  };

  QWidget* buildBasicPage();
  QWidget* buildNetworkPage();
  QWidget* buildThemePage();
  QWidget* buildAboutPage();
  QWidget* buildScrollPage(QWidget* content);
  QWidget* buildConnectionTab();
  QWidget* buildAdapterTab();
  QWidget* buildGatewayEditor();
  QWidget* buildListenEditor();

  /** @brief 从 linkProvider 取一帧（没有则沿用注入值）并刷新网络页展示。 */
  void refreshLinkSnapshot();
  void refreshAdapters();
  void applyAdapterSelection(int row);
  void updateCanvasPreview();
  /** @brief 按当前着色方式刷新颜色按钮可用状态与色块。 */
  void updatePointColorControls();
  /** @brief 当前下拉选中的点云着色方式（single / gradient / auto）。 */
  QString currentPointColorModeKey() const;
  void setGatewayError(const QString& text);
  void clearGatewayError();
  void onConnectClicked();
  void selectConnectionRow(int row);
  QColor currentCanvasColor() const;

  SettingsInitial initial_;
  SettingsLinkSnapshot link_;

  QListWidget* nav_{nullptr};
  QStackedWidget* pages_{nullptr};

  // ---- 基础设置 ----
  AntComboBox* startPageCombo_{nullptr};
  QLabel* configPathLabel_{nullptr};
  QLabel* dataRootLabel_{nullptr};

  // ---- 网络 ----
  QTabWidget* networkTabs_{nullptr};
  QTableWidget* connectionTable_{nullptr};
  QPushButton* networkRefreshButton_{nullptr};
  QStackedWidget* connectionEditors_{nullptr};
  QLineEdit* vehicleHostEdit_{nullptr};
  QDoubleSpinBox* vehiclePortSpin_{nullptr};
  QCheckBox* autoConnectCheck_{nullptr};
  QLabel* gatewayErrorLabel_{nullptr};
  QLabel* gatewayLiveLabel_{nullptr};
  QPushButton* connectButton_{nullptr};
  QPushButton* disconnectButton_{nullptr};
  QLineEdit* listenAddressEdit_{nullptr};
  QDoubleSpinBox* listenPortSpin_{nullptr};
  QLabel* listenStateLabel_{nullptr};
  QTableWidget* adapterTable_{nullptr};
  QPushButton* adapterRefreshButton_{nullptr};
  QLabel* adapterNameLabel_{nullptr};
  QLabel* adapterTypeLabel_{nullptr};
  QLabel* adapterMacLabel_{nullptr};
  QLabel* adapterIpv4Label_{nullptr};
  QLabel* adapterMaskLabel_{nullptr};
  QLabel* adapterStateLabel_{nullptr};
  QLabel* linkStatusLabel_{nullptr};
  QLabel* listenStatusLabel_{nullptr};
  QTimer* statusTimer_{nullptr};
  QVector<AdapterRow> adapterRows_;

  // ---- 主题：界面字体 ----
  AntComboBox* fontFamilyCombo_{nullptr};
  QDoubleSpinBox* fontSizeSpin_{nullptr};
  QLabel* fontConfigPathLabel_{nullptr};

  // ---- 主题：界面配色 ----
  QMap<QString, QPushButton*> themeColorButtons_;
  QMap<QString, QColor> themeColors_;

  // ---- 主题：地图画布 ----
  AntComboBox* canvasModeCombo_{nullptr};
  QPushButton* canvasColorButton_{nullptr};
  QPushButton* labelColorButton_{nullptr};
  // 需求 7/8：站点颜色、路线颜色、路线线宽、站点名称加粗。
  QPushButton* stationColorButton_{nullptr};
  QPushButton* routeColorButton_{nullptr};
  QDoubleSpinBox* lineWidthSpin_{nullptr};
  QCheckBox* stationLabelBoldCheck_{nullptr};
  QColor stationColor_;
  QColor routeColor_;
  QFrame* canvasPreviewFrame_{nullptr};
  QLabel* canvasPreviewTitle_{nullptr};
  QWidget* canvasPreviewWidget_{nullptr};
  QLabel* canvasChipLow_{nullptr};
  QLabel* canvasChipHigh_{nullptr};
  QLabel* canvasChipSelection_{nullptr};
  QLabel* canvasChipLabel_{nullptr};
  QLabel* canvasChipStation_{nullptr};
  QLabel* canvasChipRoute_{nullptr};
  QLabel* canvasLegendLowLabel_{nullptr};
  QLabel* canvasLegendHighLabel_{nullptr};
  QWidget* canvasLegendHighItem_{nullptr};
  QColor canvasColor_;
  QColor labelColor_;

  // ---- 主题：点云颜色 ----
  AntComboBox* pointColorModeCombo_{nullptr};
  QPushButton* pointColorButton_{nullptr};
  QPushButton* pointLowColorButton_{nullptr};
  QPushButton* pointHighColorButton_{nullptr};
  QLabel* pointModeHint_{nullptr};
  QColor pointColor_;
  QColor pointLowColor_;
  QColor pointHighColor_;

  // ---- 底部 ----
  QPushButton* cancelButton_{nullptr};
  QPushButton* saveButton_{nullptr};
};

}  // namespace ui
}  // namespace ant_ui

#endif  // ANT_UI_UI_SETTINGS_DIALOG_H
