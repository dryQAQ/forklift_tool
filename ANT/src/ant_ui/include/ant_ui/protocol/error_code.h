/**
 * @file error_code.h
 * @brief 系统统一 4 位错误码。
 *
 * 0000 成功；1xxx 通用；2xxx 实时；3xxx 文件；4xxx 点云。
 * 线缆上使用整型（QJsonValue::toInt），显示时格式化为 4 位。
 */
#ifndef ANT_UI_PROTOCOL_ERROR_CODE_H
#define ANT_UI_PROTOCOL_ERROR_CODE_H

#include <QString>

#include <cstdint>

namespace ant_ui
{
namespace protocol
{

enum class ErrorCode : std::uint16_t
{
  Success = 0,
  Connection = 1001,
  FrameParse = 1002,
  MissingParam = 1003,
  InvalidMode = 1004,
  Timeout = 1005,
  RealtimeExecution = 2001,
  RealtimeCommand = 2002,
  FilePath = 3001,
  FileNotFound = 3002,
  FileIo = 3003,
  FileChecksum = 3004,
  FileInterrupted = 3005,
  CloudStream = 4001,
  CloudParse = 4002,
  CloudSubscribe = 4003,
};

inline bool isSuccess(ErrorCode code)
{
  return code == ErrorCode::Success;
}

/** @brief 数值形式；0 表示成功。 */
inline std::uint16_t errorCodeValue(ErrorCode code)
{
  return static_cast<std::uint16_t>(code);
}

/** @brief 显示为 4 位：0 -> "0000"，1002 -> "1002"。 */
inline QString errorCodeText(ErrorCode code)
{
  return QStringLiteral("%1").arg(static_cast<int>(code), 4, 10, QLatin1Char('0'));
}

inline QString errorCodeText(std::uint16_t value)
{
  return QStringLiteral("%1").arg(static_cast<int>(value), 4, 10, QLatin1Char('0'));
}

inline QString errorCodeName(ErrorCode code)
{
  switch (code)
  {
    case ErrorCode::Success: return QStringLiteral("成功");
    case ErrorCode::Connection: return QStringLiteral("通用连接异常");
    case ErrorCode::FrameParse: return QStringLiteral("通用帧解析错误");
    case ErrorCode::MissingParam: return QStringLiteral("通用参数缺失");
    case ErrorCode::InvalidMode: return QStringLiteral("通用Mode非法");
    case ErrorCode::Timeout: return QStringLiteral("通用超时");
    case ErrorCode::RealtimeExecution: return QStringLiteral("实时通道异常");
    case ErrorCode::RealtimeCommand: return QStringLiteral("实时指令非法");
    case ErrorCode::FilePath: return QStringLiteral("文件路径异常");
    case ErrorCode::FileNotFound: return QStringLiteral("文件不存在");
    case ErrorCode::FileIo: return QStringLiteral("文件读写失败");
    case ErrorCode::FileChecksum: return QStringLiteral("文件校验失败");
    case ErrorCode::FileInterrupted: return QStringLiteral("文件传输中断");
    case ErrorCode::CloudStream: return QStringLiteral("点云流异常");
    case ErrorCode::CloudParse: return QStringLiteral("点云解析失败");
    case ErrorCode::CloudSubscribe: return QStringLiteral("点云订阅异常");
  }
  return QStringLiteral("未知错误");
}

inline QString errorCodeMessage(ErrorCode code)
{
  return QStringLiteral("[%1] %2").arg(errorCodeText(code), errorCodeName(code));
}

}  // namespace protocol
}  // namespace ant_ui

#endif  // ANT_UI_PROTOCOL_ERROR_CODE_H
