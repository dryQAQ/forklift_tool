/**
 * @file file_payload.h
 * @brief 文件路径载荷的读取与展示（content.mode=file）
 *
 * 支持两种 content 形态：
 *   - 路径字符串：接收方按路径读取（仅同机可用，兼容旧协议）
 *   - {name, data(base64)}：内容随帧传输，**跨机器可用**（推荐）
 *
 * 读取/解码失败不应导致连接断开，调用方把 error 显示到日志即可。
 */
#ifndef ANT_UI_PROTOCOL_FILE_PAYLOAD_H
#define ANT_UI_PROTOCOL_FILE_PAYLOAD_H

#include <QByteArray>
#include <QString>

namespace ant_ui
{
namespace protocol
{

struct FileLoadResult
{
  bool ok{false};
  QString error;
  qint64 size{0};
  bool truncated{false};
  QByteArray data;
};

/** @brief 读取文件；超过 maxBytes 时只取前缀并置 truncated。 */
FileLoadResult readPayloadFile(const QString& path, qint64 maxBytes);

/**
 * @brief 解码内联 base64 载荷（跨机器部署的推荐方式）。
 *
 * 内容随帧传输，不依赖接收方的文件系统，因此笔记本连接远端车体时同样可用。
 */
FileLoadResult decodeInlinePayload(const QString& name, const QString& base64, qint64 maxBytes);

/** @brief 把读取结果渲染成便于在调试台展示的文本。 */
QString describeFilePayload(const QString& path, const FileLoadResult& result);

}  // namespace protocol
}  // namespace ant_ui

#endif  // ANT_UI_PROTOCOL_FILE_PAYLOAD_H
