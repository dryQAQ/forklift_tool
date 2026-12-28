#include "ant_ui/teleop/teleop_encoder.h"

#include <QJsonDocument>
#include <QJsonObject>

namespace ant_ui
{
namespace teleop
{

QByteArray TeleopEncoder::encode(const TeleopCommand& command, const TeleopLimits& limits,
                                 std::uint8_t mode)
{
  QJsonObject linear;
  // 内部 TeleopCommand.vx 是 m/s；KeyboardControl 接口约定 linear.x 用 km/h。
  linear.insert(QStringLiteral("x"), command.vx * kKmhPerMps);
  linear.insert(QStringLiteral("y"), 0.0);
  linear.insert(QStringLiteral("z"), 0.0);

  QJsonObject angular;
  angular.insert(QStringLiteral("x"), 0.0);
  angular.insert(QStringLiteral("y"), 0.0);
  // angular.z 是转向角（rad），不是角速度。
  angular.insert(QStringLiteral("z"), command.steeringAngleRad);

  QJsonObject twist;
  twist.insert(QStringLiteral("linear"), linear);
  twist.insert(QStringLiteral("angular"), angular);

  QJsonObject header;
  header.insert(QStringLiteral("frame_id"), limits.frameId);

  QJsonObject message;
  message.insert(QStringLiteral("header"), header);
  message.insert(QStringLiteral("twist"), twist);
  message.insert(QStringLiteral("mode"), static_cast<int>(mode));
  message.insert(QStringLiteral("lift"), static_cast<int>(command.lift));
  message.insert(QStringLiteral("tilt"), static_cast<int>(command.tilt));
  message.insert(QStringLiteral("lift_speed_percent"),
                 static_cast<int>(command.liftSpeedPercent));
  message.insert(QStringLiteral("tilt_speed_percent"),
                 static_cast<int>(command.tiltSpeedPercent));

  QJsonObject content;
  // 传输层 mode：data/file/cloud，不能与消息字段 mode 平铺。
  content.insert(QStringLiteral("mode"), QStringLiteral("data"));
  content.insert(QStringLiteral("msg"), message);

  QJsonObject body;
  body.insert(QStringLiteral("topic"), limits.topic);
  body.insert(QStringLiteral("op"), QStringLiteral("publish"));
  body.insert(QStringLiteral("msg_type"), limits.msgType);
  body.insert(QStringLiteral("content"), content);

  return QJsonDocument(body).toJson(QJsonDocument::Compact);
}

}  // namespace teleop
}  // namespace ant_ui
