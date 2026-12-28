/**
 * @file ndt_init_pose.h
 * @brief 车体 NDT 定位初始位姿文件（ndt_init_pose.yaml）的解析与生成
 *
 * 文件结构（与「配置 → 初始化位置」弹窗的两个分组一一对应）：
 *
 * @code
 * position:
 *   x: 9.0
 *   y: 2.0
 *   z: 0.0
 * orientation:
 *   x: 0.0
 *   y: 0.0
 *   z: 0.0
 *   w: 1.0
 * @endcode
 *
 * 解析是严格的：根节点、position/orientation 映射以及 7 个数值缺一不可，
 * 避免在没读懂原文件时把它覆盖掉。生成时保留原文件的其它键；原文格式
 * （注释/缩进）由工具已有的 `editYamlSource()` 尽量保留。
 */
#ifndef ANT_UI_TOOL_NDT_INIT_POSE_H
#define ANT_UI_TOOL_NDT_INIT_POSE_H

#include <QByteArray>
#include <QString>

namespace ant_ui
{
namespace tool
{

/** @brief NDT 初始位姿：位置（米）+ 四元数（x/y/z/w）。 */
struct NdtInitPose
{
  double x{0.0};
  double y{0.0};
  double z{0.0};
  double qx{0.0};
  double qy{0.0};
  double qz{0.0};
  double qw{1.0};
};

/**
 * @brief 校验位姿：所有分量必须是有限数，四元数不能是零范数。
 *
 * 非单位四元数不在这里拒绝：现场有时需要手工输入后被定位程序自行归一化，
 * 弹窗会给出可见警告，但允许保存。
 */
bool validateNdtInitPose(const NdtInitPose& pose, QString* error = nullptr);

/**
 * @brief 解析 ndt_init_pose.yaml。
 *
 * 文件为空、不是 YAML、根节点不是映射、缺少 position/orientation 或任一
 * 数值时返回 false 并写 error。成功时 pose 被完整覆盖。
 */
bool parseNdtInitPoseYaml(const QByteArray& yaml, NdtInitPose* pose,
                          QString* error = nullptr);

/**
 * @brief 由原文件内容生成新的 ndt_init_pose.yaml。
 *
 * @param original 读取到的原文件内容；为空表示文件不存在/空，生成规范结构。
 * @param pose     要写入的位姿。
 * @param result   输出内容（UTF-8）。
 *
 * 原文件存在且可解析时，只更新/补充 position 与 orientation 的值，其它键
 * 原样保留；无法保留原文格式时返回 false，调用方不应覆盖车体文件。
 */
bool buildNdtInitPoseYaml(const QByteArray& original, const NdtInitPose& pose,
                          QByteArray* result, QString* error = nullptr);

/**
 * @brief ndt_init_pose.yaml 的读写位置（车体文件服务 / 本机 HOME）。
 *
 * 「配置 → 初始化位置」弹窗与启动时的车体位姿初始化共用同一套路径规则，
 * 避免两个入口显示或读写到不同文件。
 */
struct NdtInitPoseLocation
{
  /** true = 走车体文件服务；false = 读写本机文件。 */
  bool remote{false};
  /** 界面显示路径：车体为绝对/相对车体路径，本机为本地分隔符绝对路径。 */
  QString displayPath;
  /** 实际请求路径：车体可直接交给 RemoteVehicleFs，本机可直接交给 LocalFs/QFile。 */
  QString requestPath;
};

/**
 * @brief 计算 ndt_init_pose.yaml 的读写位置。
 *
 * 车体侧固定是相对路径 `workspace/param/ndt_init_pose.yaml`：网关 `fs_root`
 * 是 `~/work` 时落到 `~/work/workspace/param/ndt_init_pose.yaml`；旧网关没有
 * 上报 `fs_root` 时按相对路径请求、界面显示 `~/work/...`。未连接车体时读
 * `<HOME>/work/workspace/param/ndt_init_pose.yaml`（ant_ui 跑在车体上时它就是
 * 车体文件；跑在笔记本上时明确是本机文件）。
 *
 * @param fsRoot     网关 pong 上报的车体文件沙箱根；空 = 旧网关未上报。
 * @param remote     true = 车体文件服务，false = 本机 HOME。
 * @param homePath   本机 HOME 覆盖值（测试注入；空 = QDir::homePath()）。
 */
NdtInitPoseLocation resolveNdtInitPoseLocation(const QString& fsRoot, bool remote,
                                               const QString& homePath = QString());

}  // namespace tool
}  // namespace ant_ui

#endif  // ANT_UI_TOOL_NDT_INIT_POSE_H
