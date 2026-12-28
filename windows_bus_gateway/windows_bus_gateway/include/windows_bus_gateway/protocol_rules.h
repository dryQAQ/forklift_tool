/**
 * @file protocol_rules.h
 * @brief v2 业务帧的通道/模式规则（header-only，便于单测）。
 *
 * 规则来源：docs/网关输入输出说明.md §4.2 与 ANT 仓库的协议规范。
 *   - 只有 v1 连接或 v2 channel 1 承载话题数据；
 *   - v2 的 publish/add 必须带 content.mode，且与帧头 channel 一致
 *     （data→1、file→2、cloud→3）。
 *
 * 网关自身推送的话题数据帧不经过这里：它们固定走 channel 1，且不改写
 * 车体消息的 content（mode 只作为载荷语义由客户端解释）。
 */
#ifndef WINDOWS_BUS_GATEWAY_PROTOCOL_RULES_H
#define WINDOWS_BUS_GATEWAY_PROTOCOL_RULES_H

#include <QJsonObject>
#include <QString>

#include <string>

#include "windows_bus_gateway/frame.h"

namespace busgw {

/**
 * @brief 校验 v2 业务帧（publish/add）的 content.mode。
 *
 * @return 空串表示通过；否则返回可直接放进 status.state 的原因：
 *         `missing-mode` / `invalid-mode` / `mode-channel-mismatch`。
 */
inline std::string validateV2BusinessMode(Channel channel, const QJsonObject& content) {
  const QString mode = content.value(QStringLiteral("mode")).toString().trimmed();
  if (mode.isEmpty()) return "missing-mode";

  int expected = 0;
  if (mode == QStringLiteral("data")) {
    expected = static_cast<int>(Channel::Realtime);
  } else if (mode == QStringLiteral("file")) {
    expected = static_cast<int>(Channel::File);
  } else if (mode == QStringLiteral("cloud")) {
    expected = static_cast<int>(Channel::Cloud);
  } else {
    return "invalid-mode";
  }

  if (expected != static_cast<int>(channel)) return "mode-channel-mismatch";
  return {};
}

/**
 * @brief 该连接是否承载话题数据。
 *
 * 未绑定（首帧还没到）不承载；v1 承载；v2 只有 channel 1 承载。
 */
inline bool channelCarriesTopicData(ProtocolVersion version, Channel channel,
                                    bool metaKnown) {
  if (!metaKnown) return false;
  return version == ProtocolVersion::V1 || channel == Channel::Realtime;
}

}  // namespace busgw

#endif  // WINDOWS_BUS_GATEWAY_PROTOCOL_RULES_H
