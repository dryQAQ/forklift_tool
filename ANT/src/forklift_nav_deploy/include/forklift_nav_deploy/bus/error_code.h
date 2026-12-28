/**
 * @file error_code.h
 * @brief 网关侧统一 4 位错误码（与 ant_ui 客户端 error_code.h 保持一致）。
 */
#ifndef FORKLIFT_NAV_DEPLOY_BUS_ERROR_CODE_H
#define FORKLIFT_NAV_DEPLOY_BUS_ERROR_CODE_H

#include <QString>

#include <cstdint>

namespace forklift_nav {
namespace bus {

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

inline int errorCodeValue(ErrorCode code) {
  return static_cast<int>(code);
}

inline QString errorCodeText(ErrorCode code) {
  return QStringLiteral("%1").arg(static_cast<int>(code), 4, 10, QLatin1Char('0'));
}

/** @brief 文件服务字符串错误 -> 4 位码。 */
inline ErrorCode codeForFileError(const QString& error) {
  if (error == QStringLiteral("sandbox-violation")) return ErrorCode::FilePath;
  if (error == QStringLiteral("not-found")) return ErrorCode::FileNotFound;
  if (error == QStringLiteral("checksum-mismatch") ||
      error == QStringLiteral("conflict")) {
    return ErrorCode::FileChecksum;
  }
  if (error == QStringLiteral("interrupted") ||
      error == QStringLiteral("disconnected")) {
    return ErrorCode::FileInterrupted;
  }
  if (error == QStringLiteral("bad-offset") ||
      error == QStringLiteral("chunk-overflow") ||
      error == QStringLiteral("unknown-action")) {
    return ErrorCode::MissingParam;
  }
  if (error == QStringLiteral("fs-not-configured")) return ErrorCode::FileIo;
  return ErrorCode::FileIo;
}

}  // namespace bus
}  // namespace forklift_nav

#endif  // FORKLIFT_NAV_DEPLOY_BUS_ERROR_CODE_H
