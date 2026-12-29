/**
 * @file generic_decoder.h
 * @brief 按 .msg 定义把 ROS 原始序列化字节解码为 JSON
 */
#ifndef WINDOWS_BUS_GATEWAY_GENERIC_DECODER_H
#define WINDOWS_BUS_GATEWAY_GENERIC_DECODER_H

#include <QJsonObject>

#include <string>

#include "windows_bus_gateway/msg_definition.h"

namespace busgw {

class GenericDecoder {
 public:
  explicit GenericDecoder(MsgDefinition definition);

  /**
   * @brief 解码一条完整消息。
   * @return false 时 error 给出原因（未知类型/字节不足/长度异常）
   */
  bool decode(const std::string& type, const char* data, std::size_t size,
              QJsonObject* out, std::string* error) const;

  const MsgDefinition& definition() const { return definition_; }

 private:
  MsgDefinition definition_;
};

}  // namespace busgw

#endif  // WINDOWS_BUS_GATEWAY_GENERIC_DECODER_H
