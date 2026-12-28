/**
 * @file vehicle_image.h
 * @brief 车体 PNG 显示模式：配置解析、图片加载与屏幕放置（不含 GL，可单测）
 *
 * `ant_ui.json` 的 display.vehicle_display_mode 选择车体显示方式：
 *   - stl：用车体文件导入的 STL 模型（旧行为）；
 *   - png：用 display.vehicle_image 指定的图片贴地显示（**默认**，内置
 *     `resources/agv-6.png`，qrc 路径 `:/agv-6.png`）。
 *
 * 本模块只做纯逻辑：
 *   - 配置文本 → 类型化配置（非法值回退默认并给出告警文本）；
 *   - 图片路径解析与解码（qrc / 绝对路径 / 相对程序目录）；
 *   - 图片像素坐标 → 屏幕逻辑像素的放置变换（锚点对位姿、车头朝向、按长度缩放，
 *     可叠加旋转与车体坐标偏移）；
 *   - base_link 预览点的屏幕位置（PNG/STL 共用的位姿参考点）。
 * 相机/投影来自 view::Camera，因此不需要 GL，也不打开窗口。
 */
#ifndef ANT_UI_VIEW_VEHICLE_IMAGE_H
#define ANT_UI_VIEW_VEHICLE_IMAGE_H

#include <QImage>
#include <QPointF>
#include <QSize>
#include <QString>
#include <QTransform>

#include <optional>

#include "ant_ui/view/camera.h"

namespace ant_ui
{
namespace view
{

/** @brief 车体显示方式（对应 display.vehicle_display_mode）。 */
enum class VehicleDisplayMode
{
  /** @brief 用车体文件导入的 STL 模型（旧行为）。 */
  Stl,
  /** @brief 用 display.vehicle_image 指定的图片贴地显示（默认）。 */
  Png,
};

/** @brief 车体图片显示配置；缺省即「图片 + 内置资源 + 2 m」。 */
struct VehicleImageConfig
{
  VehicleDisplayMode mode{VehicleDisplayMode::Png};
  /** @brief 已去空白的图片路径；空值已回退默认。 */
  QString imagePath{QStringLiteral(":/agv-6.png")};
  /** @brief 图片沿车头方向（图片 X 轴）的世界长度，米。 */
  double lengthMeters{2.0};
};

/** @brief 默认图片世界长度（与旧「方块+箭头」图标 2.0 m 对齐）。 */
constexpr double kVehicleImageDefaultLengthMeters = 2.0;
/** @brief 图片世界长度允许范围（米）；越界回退默认。 */
constexpr double kVehicleImageMinLengthMeters = 0.2;
constexpr double kVehicleImageMaxLengthMeters = 20.0;

/** @brief 车体 PNG 图标的显示微调；默认全 0（使用锚点、图标正向）。 */
struct VehicleImageAdjust
{
  /** @brief 相对车头方向的额外旋转（度，正 = 画面上顺时针）。 */
  double rotationDeg{0.0};
  /** @brief 相对车体坐标的偏移：沿车头方向为正，单位米。 */
  double offsetForwardMeters{0.0};
  /** @brief 相对车体坐标的偏移：沿车体左侧为正，单位米。 */
  double offsetLeftMeters{0.0};
};

/** @brief 图标调整面板的旋转步长（度）与移动步长（米）。 */
constexpr double kVehicleIconRotateStepDegrees = 5.0;
constexpr double kVehicleIconMoveStepMeters = 0.05;

/**
 * @brief 图片默认锚点（归一化图片坐标，左上角 0,0、右下角 1,1）。
 *
 * 内置 `:/agv-6.png` 显示前已旋转 180°，其两叉臂黑色标记中点在显示图中的
 * 位置约为 `(0.8, 0.5)`；让该点对齐 base_link。自定义图片沿用图片中心，
 * 这样旧行为不受影响，用户可通过图标调整面板修正。
 */
QPointF vehicleImageDefaultAnchorNormalized(const QString& path);

/**
 * @brief 解析显示模式。
 *
 * 只有 `stl`（忽略大小写/空白）是 STL；`png` 以及空串/未知值都按 PNG 处理
 * （默认图片显示）。未知值的告警由 makeVehicleImageConfig 统一给出。
 */
VehicleDisplayMode parseVehicleDisplayMode(const QString& text);

/**
 * @brief 由配置文本构造显示配置（纯函数，便于单测）。
 *
 * @param modeText    display.vehicle_display_mode 的原文
 * @param imagePath   display.vehicle_image 的原文
 * @param lengthText  display.vehicle_image_length_m 的原文
 * @param warning     非空时写入被回退字段的中文说明（逗号分隔）；全部合法时清空
 */
VehicleImageConfig makeVehicleImageConfig(const QString& modeText, const QString& imagePath,
                                          const QString& lengthText, QString* warning = nullptr);

/**
 * @brief 读取车体图片。
 *
 * 查找顺序：原样（qrc `:/...` / 绝对路径 / 当前目录相对路径）→ 程序目录下的
 * 同名相对路径。失败时返回空图并给出中文原因。
 */
QImage loadVehicleImage(const QString& path, QString* error = nullptr);

/**
 * @brief 画布显示前的图片方向修正。
 *
 * 内置 `agv-6.png`（`:/agv-6.png` / `qrc:/agv-6.png`）的叉子在图片左侧，
 * 画布约定图片 X 轴 + 方向为车头，所以先旋转 180° 再显示；用户自定义图片
 * 原样返回。
 */
QImage orientVehicleImageForDisplay(const QImage& image, const QString& path);

/**
 * @brief 计算「图片像素坐标 → 屏幕逻辑像素」的放置变换（图片中心落在位姿上）。
 *
 * 兼容旧调用的便捷重载，等价于锚点 (0.5,0.5) 且不做额外旋转/偏移。新代码应使用
 * 下面的锚点重载，默认内置图需要把黑色标记中点而不是图片中心对齐 base_link。
 *
 * @return 输入非法（空图、长度非正/非有限、位姿/偏航非有限）或变换不可逆时
 *         返回 false，调用方应跳过绘制。
 */
bool vehicleImageScreenTransform(const Camera& camera, const QSize& imageSize, double poseX,
                                 double poseY, double yawRadians, double lengthMeters,
                                 QTransform* transform);

/**
 * @brief 带锚点与显示微调的放置变换。
 *
 * 语义：
 *   - 图片内的 `anchorNormalized` 点落在车体位姿上，再按车体朝向叠加
 *     `adjust.offsetForwardMeters` / `offsetLeftMeters`（base_link 本身不动）；
 *   - 图片相对车头旋转 `adjust.rotationDeg`（正值 = 画面上顺时针）；已做显示方向
 *     修正的图片 X 轴对应车头方向，图片宽度映射为 lengthMeters，高度按宽高比；
 *   - 旋转围绕锚点进行；正交俯视是精确的旋转+缩放，透视视角用落点局部投影的
 *     一阶近似（图标不做地面梯形透视，作为俯视图标显示）。
 *
 * @return 输入非法（空图、长度非正/非有限、位姿/偏航/锚点/微调含非有限值）或
 *         变换不可逆时返回 false，调用方应跳过绘制。
 */
bool vehicleImageScreenTransform(const Camera& camera, const QSize& imageSize, double poseX,
                                 double poseY, double yawRadians, double lengthMeters,
                                 const QPointF& anchorNormalized,
                                 const VehicleImageAdjust& adjust, QTransform* transform);

/** @brief base_link 中心预览点默认直径（逻辑像素）。 */
constexpr int kVehicleCenterDotDefaultDiameterPx = 8;
/** @brief 允许的直径范围（逻辑像素）；0 = 不显示，越界/非整数按默认值处理。 */
constexpr int kVehicleCenterDotMinDiameterPx = 1;
constexpr int kVehicleCenterDotMaxDiameterPx = 40;
/** @brief base_link 中心预览点填充色的不透明度（0–255，约 55%）。 */
constexpr int kVehicleCenterDotAlpha = 140;

/** @brief base_link 中心预览点配置（display.vehicle_center_dot_size）。 */
struct VehicleCenterDotConfig
{
  /** @brief 直径（逻辑像素）；0 = 不显示。固定屏幕大小，不随地图缩放变化。 */
  int diameterPx{kVehicleCenterDotDefaultDiameterPx};
};

/**
 * @brief 解析 display.vehicle_center_dot_size。
 *
 * 不写/空串 = 默认 8；`0` = 不显示；1–40 之外的整数或非整数回退默认，
 * 并在 warning 里给出中文原因（与 display.vehicle_image_length_m 同一处理方式）。
 */
VehicleCenterDotConfig makeVehicleCenterDotConfig(const QString& sizeText,
                                                  QString* warning = nullptr);

/**
 * @brief 计算 base_link 中心预览点的屏幕位置（逻辑像素）。
 *
 * 车体显示（PNG 图片中心 / STL 轮组锚点或普通网格居中 / 方块+箭头）都以车体位姿为 base_link 原点，
 * 画布用这个位置叠加半透明红点，便于确认 base_link 究竟在哪。
 * 投影只调用 `Camera::worldToScreen`，正交俯视的平面旋转与透视视角自动一致。
 *
 * @return 位姿非有限值（NaN/inf）或投影结果非有限时返回 `std::nullopt`（不画点）。
 */
std::optional<QPointF> vehicleCenterDotScreenPos(const Camera& camera, double poseX,
                                                 double poseY);

/** @brief 配置键名（与 ant_ui.json 的 display 段一致）。 */
QString vehicleDisplayModeConfigKey();
QString vehicleImageConfigKey();
QString vehicleImageLengthConfigKey();
/** @brief base_link 中心预览点直径（逻辑像素）的配置键名。 */
QString vehicleCenterDotSizeConfigKey();

}  // namespace view
}  // namespace ant_ui

#endif  // ANT_UI_VIEW_VEHICLE_IMAGE_H
