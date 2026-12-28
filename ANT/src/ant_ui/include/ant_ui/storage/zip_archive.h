/**
 * @file zip_archive.h
 * @brief ZIP 归档读写（地图压缩包）：内存打包 / 白名单解包 / 目录打包
 *
 * 部署工具页从「六个 JSON 目录」改为「一个 .zip」后，本机与车体两侧都只落盘
 * 一个压缩包。实现基于 Qt 自带的 QZipReader / QZipWriter（QtGui 私有头，
 * Qt 5.12.8 的 Qt5Gui.dll 已导出这些符号），但本模块**不把私有 API 暴露给调用方**：
 * 外部只看到 QByteArray / QHash 与中文字符串错误。
 *
 * 约定：
 *   - zip 内六个 JSON **平铺**（meta.json / nodes.json / edges.json /
 *     bindings.json / zones.json / landmarks.json），不带目录前缀；
 *   - 读取按 **basename** 匹配，兼容 zip 内 `folder/meta.json` 与 Windows
 *     生成的路径分隔符；
 *   - 解包只写白名单文件名（不按 zip 内路径落盘），防止 zip-slip；
 *   - 所有失败都返回 false 并给出中文原因，绝不抛异常。
 *
 * 构建要求：需要 Qt 私有头（CMake: Qt5Gui_PRIVATE_INCLUDE_DIRS；
 * qmake: `QT += gui-private`；Ubuntu 包: qtbase5-private-dev）。
 */
#ifndef ANT_UI_STORAGE_ZIP_ARCHIVE_H
#define ANT_UI_STORAGE_ZIP_ARCHIVE_H

#include <QByteArray>
#include <QHash>
#include <QList>
#include <QString>
#include <QStringList>

namespace ant_ui
{
namespace storage
{

/** @brief 单个压缩包条目：名字（正斜杠相对路径）与内容。 */
struct ZipEntry
{
  QString name;
  QByteArray data;
};

/** @brief 单条目未压缩上限（64 MiB）：超过视为异常地图，拒绝读写。 */
constexpr qint64 kZipMaxEntryBytes = 64LL * 1024 * 1024;
/** @brief 全部条目解压后总大小上限（256 MiB）。 */
constexpr qint64 kZipMaxTotalBytes = 256LL * 1024 * 1024;
/** @brief zip 文件本身大小上限（256 MiB）。 */
constexpr qint64 kZipMaxArchiveBytes = 256LL * 1024 * 1024;

/**
 * @brief 校验一个 zip 条目名是否可安全写入。
 *
 * 拒绝：空名、绝对路径、Windows 盘符、`..` 路径段、反斜杠、结尾斜杠、控制字符。
 * @param name   待校验的条目名（正斜杠分隔的相对路径）。
 * @param error  失败原因（可为空）。
 */
bool isValidZipEntryName(const QString& name, QString* error = nullptr);

/**
 * @brief 在内存中生成一个 zip 压缩包。
 *
 * @param entries 条目列表（名字 + 内容）；名字非法或重复时报错。
 * @param out     输出压缩包字节；失败时清空。
 * @param error   失败原因（可为空）。
 */
bool writeZipArchive(const QList<ZipEntry>& entries, QByteArray* out,
                     QString* error = nullptr);

/**
 * @brief 解出 zip 里白名单条目的内容（不落盘）。
 *
 * 按 basename 匹配：`meta.json` 与 `folder/meta.json` 都算命中。
 * @param bytes          zip 文件字节。
 * @param requiredNames  必需的文件名（basename），如 meta.json / nodes.json。
 * @param optionalNames  可选的文件名（basename）。
 * @param out            命中结果：basename → 内容（只含命中项）。
 * @param error          失败原因（可为空）。
 */
bool readZipArchiveEntries(const QByteArray& bytes, const QStringList& requiredNames,
                           const QStringList& optionalNames, QHash<QString, QByteArray>* out,
                           QString* error = nullptr);

/**
 * @brief 从目录读取指定文件名并打包成一个 zip（保存地图用）。
 *
 * 所有名字都必须存在；缺一个就报错，避免生成不完整的地图压缩包。
 *
 * @param directory 暂存目录（六个 JSON 所在处）。
 * @param names     要打包的文件名（按顺序写入）。
 * @param out       输出压缩包字节；失败时清空。
 * @param error     失败原因（可为空）。
 */
bool zipFilesFromDirectory(const QString& directory, const QStringList& names, QByteArray* out,
                           QString* error = nullptr);

/**
 * @brief 把 zip 里的白名单文件解压到目录（只写白名单文件名）。
 *
 * 先清掉目标目录里同名的旧文件，再逐个用 QSaveFile 原子写入；zip 内的目录
 * 层级一律丢弃（防 zip-slip，也不会写到目标目录之外）。
 *
 * @param bytes         zip 文件字节。
 * @param requiredNames 必需文件名（basename）。
 * @param optionalNames 可选文件名（basename）。
 * @param destination   目标目录（不存在时自动创建）。
 * @param error         失败原因（可为空）。
 */
bool extractZipArchiveEntries(const QByteArray& bytes, const QStringList& requiredNames,
                              const QStringList& optionalNames, const QString& destination,
                              QString* error = nullptr);

/**
 * @brief 读取树形 zip：保留全部文件的相对路径与显式目录条目。
 *
 * 与白名单地图 API 不同，本函数不按 basename 匹配，只接受可安全落盘的
 * 相对路径（复用 isValidZipEntryName 规则）；目录会去掉结尾斜杠后返回。
 * 符号链接、重复路径、越界路径和超过既有大小上限的归档一律拒绝。
 *
 * @param bytes        zip 字节。
 * @param files        输出：文件条目 name（正斜杠相对路径）+ data。
 * @param directories  输出：目录名（无结尾斜杠，仅显式目录条目）。
 * @param error        失败原因（可为空）。
 */
bool readZipArchiveTree(const QByteArray& bytes, QList<ZipEntry>* files,
                        QStringList* directories, QString* error = nullptr);

/**
 * @brief 把树形文件/目录写成 zip，保留目录层级并写入显式空目录条目。
 *
 * 文件条目名与目录名共用同一套安全与去重校验；总大小上限与
 * writeZipArchive 一致。文件可输出到内存，由调用方负责原子落盘。
 */
bool writeZipArchiveTree(const QList<ZipEntry>& files, const QStringList& directories,
                         QByteArray* out, QString* error = nullptr);

}  // namespace storage
}  // namespace ant_ui

#endif  // ANT_UI_STORAGE_ZIP_ARCHIVE_H
