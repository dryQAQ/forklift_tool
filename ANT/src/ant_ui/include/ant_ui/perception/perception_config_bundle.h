/**
 * @file perception_config_bundle.h
 * @brief 感知配置目录（~/work/workspace/config/perception）的配置包打包/恢复。
 *
 * 管理的是整个目录，而不是离线训练套件的单文件仓库：
 *   - 导出 zip 的顶层固定是 perception/ 目录（zip 文件名由用户自命名），所有
 *     条目都带 perception/ 前缀，解压后得到 perception/ 配置目录并保留
 *     profiles/、templates/、calibration/ 等层级；
 *   - 导入来源可以是 zip 字节，也可以是整个感知配置文件夹；旧的不带
 *     perception/ 前缀的平铺 zip 仍可导入；
 *   - 导入先完整校验配置包，再在同级 staging 目录写入并整体换入；任一步失败
 *     都保留原目录；
 *   - 只操作传入的 IRemoteFs（车体 RemoteVehicleFs 或本机 LocalFs），
 *     不调用 ROS 的 apply_config/save_suite 服务。
 */
#ifndef ANT_UI_PERCEPTION_PERCEPTION_CONFIG_BUNDLE_H
#define ANT_UI_PERCEPTION_PERCEPTION_CONFIG_BUNDLE_H

#include <QByteArray>
#include <QString>

namespace ant_ui
{
namespace view
{
class IRemoteFs;
}
namespace perception
{

/** @brief 感知配置包里必须具备的根文件。 */
extern const char kPerceptionConfigBundleRuntimeFile[];

/**
 * @brief 把 directory 整个目录打成 zip 字节。
 *
 * directory 可以直接是含 runtime.yaml 的 perception 配置目录；也可以是包含
 * perception/ 子目录的父目录（例如解压配置包后的桌面、workspace/config 等）。
 * 选父目录时只打包其中整个 perception 目录（或其唯一一个含 runtime.yaml 的
 * 子目录），同级的其它文件/目录不会进入 zip。目录不存在、为空、缺少
 * runtime.yaml 或任一文件读失败都返回 false 并给出中文原因；失败时不产生
 * 半成品归档。__MACOSX/、.DS_Store、Thumbs.db 及名称含「复件」的条目会被忽略。
 *
 * 生成的 zip 顶层固定为 perception/：所有文件/目录条目都带 perception/ 前缀
 * （如 perception/runtime.yaml、perception/profiles/<id>/...），解压后得到
 * 一个 perception 配置文件夹。
 */
bool exportPerceptionConfigDirectory(view::IRemoteFs* fs, const QString& directory,
                                     QByteArray* archive, QString* error = nullptr);

/**
 * @brief 按导出时的同一规则解析所选感知配置文件夹的实际根目录。
 *
 * directory 含 runtime.yaml 时就是它本身；否则在下一层找名为 perception 的
 * 子目录，或唯一含 runtime.yaml 的子目录。找不到时原样返回（交给后续校验报错）。
 * 只查询目录，不读写配置内容。
 */
QString resolvePerceptionConfigDirectory(view::IRemoteFs* fs, const QString& directory);

/**
 * @brief 用 zip 整个替换 directory。
 *
 * zip 采用 export 生成的根级布局（也接受所有条目位于单一 perception/ 下的
 * 归档）；缺少 runtime.yaml、越界路径、重复条目、符号链接或超限归档一律拒绝。
 * 先在同级 .perception-import-<uuid> 写完整 staging，再通过 rename 换入；
 * 失败时回滚旧目录并清理 staging。
 *
 * 成功返回 true；若成功但清理旧目录备份失败，error 里会写入提醒，调用方
 * 仍应按成功处理（备份保留在原目录同级）。
 */
bool importPerceptionConfigDirectory(view::IRemoteFs* fs, const QString& directory,
                                     const QByteArray& archive, QString* error = nullptr);

/**
 * @brief 把配置包 zip 的内容原地解压到本机 directory（不重命名、不交换目录）。
 *
 * 用于本机 ZIP 导入：把压缩包内的 perception 配置解压到压缩包同级的 perception
 * 目录，随后直接采用该目录。zip 布局校验与 importPerceptionConfigDirectory
 * 相同（可带 perception/ 顶层前缀，也兼容旧平铺包）；directory 不存在时会创建。
 * 先完整校验归档，再创建包内目录、覆盖同名文件，并删除归档里没有的旧文件/目录。
 * 与整目录 rename 交换不同，不要求旧目录可被重命名。
 */
bool extractPerceptionConfigDirectoryInPlace(const QString& directory, const QByteArray& archive,
                                             QString* error = nullptr);

/**
 * @brief 从整个文件夹导入并替换 directory。
 *
 * sourceDirectory 是直接包含 runtime.yaml 的感知配置目录，或是只包含
 * perception/ 子目录的父目录（与导入 perception/... 布局的 zip 相同）。
 * 先通过 exportPerceptionConfigDirectory 完整读取并校验源文件夹，再走
 * importPerceptionConfigDirectory 的暂存、整目录替换与失败回滚流程。
 *
 * 源文件夹与目标目录可以是同一个目录：归档在替换开始前已经全部读入内存。
 * 源目录为空、缺少 runtime.yaml、含越界/超限条目或读取失败时返回 false，
 * 目标目录不会改动。
 */
bool importPerceptionConfigDirectoryFromFolder(view::IRemoteFs* sourceFs,
                                               const QString& sourceDirectory,
                                               view::IRemoteFs* targetFs,
                                               const QString& targetDirectory,
                                               QString* error = nullptr);

}  // namespace perception
}  // namespace ant_ui

#endif  // ANT_UI_PERCEPTION_PERCEPTION_CONFIG_BUNDLE_H
