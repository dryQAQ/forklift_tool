/**
 * @file twist_command.h
 * @brief 下行 geometry_msgs/TwistStamped 的 JSON 内容解析（不依赖 ROS）。
 *
 * 网关收到 `op:"publish"` 后，先用这里的纯函数校验并取出六个速度分量，
 * 再由 RosBridge 组 ROS 消息。这样 JSON 规则可以在 Windows 上单独测试。
 */
#ifndef WINDOWS_BUS_GATEWAY_TWIST_COMMAND_H
#define WINDOWS_BUS_GATEWAY_TWIST_COMMAND_H

#include <QJsonObject>
#include <QString>

#include <string>

namespace busgw {

struct TwistCommand {
  double linearX{0.0};
  double linearY{0.0};
  double linearZ{0.0};
  double angularX{0.0};
  double angularY{0.0};
  double angularZ{0.0};
  std::string frameId;
};

/**
 * @brief 解析 `content`（TwistStamped 同形 JSON）。
 *
 * 约定：
 * - `content.twist` 必须是对象；`linear`/`angular` 可省略（缺省 0），
 *   出现时必须是对象，轴向值必须是有限数值；
 * - `content.header.frame_id` 非空时优先，否则用 defaultFrameId；
 * - `content.header.stamp` 不采用，发布时由网关填当前时间。
 *
 * @return false 时 error 为可直接回给客户端/日志的原因。
 */
bool parseTwistStampedContent(const QJsonObject& content,
                              const std::string& defaultFrameId,
                              TwistCommand* command, QString* error);

}  // namespace busgw

#endif  // WINDOWS_BUS_GATEWAY_TWIST_COMMAND_H
