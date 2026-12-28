/**
 * @file vehicle_model_state.h
 * @brief 车体显示模型的「记住 / 恢复」状态（QSettings 记录 + 缓存校验）
 *
 * 客户端从车体导入 `.stl` 后，把「车体相对路径 + 本地缓存路径 + 文件名」记到
 * QSettings；下次启动直接按缓存恢复，不再依赖工具侧 `editor/vehicleModelFile`
 * 的本机路径（现场换了机器/目录后那条路径经常已经失效）。
 *
 * 约定：
 * - 车体路径一律是 `fs_root` 相对路径（如 `PARAM/叉车01.STL`），与文件服务一致；
 * - 本地缓存是内容寻址的 `vehicle-files/vehicle-<sha256 前 24 位>.stl`；
 * - 本模块不访问网络，也不解析 STL，只做记录与路径规则，便于单测。
 */
#ifndef ANT_UI_VIEW_VEHICLE_MODEL_STATE_H
#define ANT_UI_VIEW_VEHICLE_MODEL_STATE_H

#include <QString>

class QSettings;

namespace ant_ui
{
namespace view
{

/**
 * @brief 上一次成功导入的车体模型。
 *
 * 三个字段都可能为空：空记录表示「从未导入过」，调用方据此跳过恢复。
 */
struct VehicleModelRecord
{
  /** @brief 车体文件路径（fs_root 相对），如 `PARAM/叉车01.STL`。 */
  QString remotePath;
  /** @brief 本地缓存路径；缓存被清理后允许为空（保留 remotePath 供重新导入定位）。 */
  QString localPath;
  /** @brief 原始文件名（`叉车01.STL`），只用于提示与日志。 */
  QString displayName;
};

/** @brief 读取记录；缺失的键按空串处理，不校验本地缓存是否还存在。 */
VehicleModelRecord loadVehicleModelRecord(QSettings& settings);

/** @brief 写入记录并 sync()，尽量降低导入后立即崩溃丢记录的概率。 */
void saveVehicleModelRecord(QSettings& settings, const VehicleModelRecord& record);

/** @brief 清空三个键（例如换了车体、准备重新导入）。 */
void clearVehicleModelRecord(QSettings& settings);

/** @brief 本地缓存是否可用：非空、是普通文件且大小大于 0。 */
bool isUsableVehicleModelCache(const QString& localPath);

/**
 * @brief 规范化车体相对子目录（与文件浏览器同一套规则）。
 *
 * 去掉首尾空白与多余分隔符、丢弃 `.` / 空段；含 `..`、反斜杠或绝对路径时
 * 返回空串（调用方回退到默认目录），避免把失效的旧值带到请求里。
 */
QString normalizeVehicleSubdirectory(const QString& raw);

/**
 * @brief 模型导入对话框的初始目录。
 *
 * 优先用上次记住的模型目录；为空/非法时回退到车体统一布局的 `PARAM`
 * （车体 `bus.yaml` 的 `fs_root` 覆盖 `~/work` 时，相对路径就是 `PARAM`）。
 */
QString vehicleModelInitialDirectory(const QString& rememberedDirectory);

/** @brief 从车体文件路径取所在目录：`PARAM/叉车01.STL` → `PARAM`；无目录返回空。 */
QString vehicleModelDirectoryOf(const QString& remotePath);

}  // namespace view
}  // namespace ant_ui

#endif  // ANT_UI_VIEW_VEHICLE_MODEL_STATE_H
