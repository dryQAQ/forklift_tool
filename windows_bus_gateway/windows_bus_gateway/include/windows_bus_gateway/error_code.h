/**
 * @file error_code.h
 * @brief 系统统一 4 位错误码（与 ant_ui/protocol/error_code.h 同一套数值）。
 *
 * 0000 成功；1xxx 通用；2xxx 实时；3xxx 文件；4xxx 点云。
 * 线缆上以整型字段 `code` 下发，显示时格式化为 4 位。
 */
#ifndef WINDOWS_BUS_GATEWAY_ERROR_CODE_H
#define WINDOWS_BUS_GATEWAY_ERROR_CODE_H

#include <cstdint>

namespace busgw {

enum class ErrorCode : std::uint16_t {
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

/** @brief 数值形式；0 表示成功。 */
inline std::uint16_t errorCodeValue(ErrorCode code) {
  return static_cast<std::uint16_t>(code);
}

}  // namespace busgw

#endif  // WINDOWS_BUS_GATEWAY_ERROR_CODE_H
