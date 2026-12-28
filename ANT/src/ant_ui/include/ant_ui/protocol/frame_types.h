/**
 * @file frame_types.h
 * @brief 跨线程传递的帧结构：收帧、已解析业务帧。
 *
 * 只包含值语义类型；不要在结构里放 QWidget/页面指针。
 */
#ifndef ANT_UI_PROTOCOL_FRAME_TYPES_H
#define ANT_UI_PROTOCOL_FRAME_TYPES_H

#include <QByteArray>
#include <QJsonValue>
#include <QString>
#include <QtGlobal>

#include "ant_ui/protocol/topic_router.h"

namespace ant_ui
{
namespace protocol
{

/** @brief 已解析并路由后的业务帧；由 GUI 的模块 Sink 消费。 */
struct UiFrame
{
  QString topic;
  QString op;
  QString msgType;
  QJsonValue content;
  Module module{Module::Debug};
  bool routed{false};
  QString routeNote;
  QString routeError;
  quint16 reserved{0};
  int frameBytes{0};
  qint64 receivedAtMs{0};
  int connectionId{-1};
  bool fromClient{false};
  QString peer;

  qint64 estimatedBytes() const
  {
    return static_cast<qint64>(frameBytes > 0 ? frameBytes : 256) + 128;
  }
};

}  // namespace protocol
}  // namespace ant_ui

#endif  // ANT_UI_PROTOCOL_FRAME_TYPES_H
