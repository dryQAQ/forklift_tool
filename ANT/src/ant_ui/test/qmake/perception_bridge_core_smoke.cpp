#include "forklift_nav_deploy/bus/perception_bridge.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

#include <cstdio>

using namespace forklift_nav::bus;

namespace
{

int failures = 0;

void check(bool condition, const char* text)
{
  if (condition)
  {
    std::printf("ok: %s\n", text);
  }
  else
  {
    ++failures;
    std::fprintf(stderr, "FAIL: %s\n", text);
  }
}

struct Sent
{
  quint64 connId{0};
  int channel{0};
  QByteArray body;
  QJsonObject content;
};

struct FakeBackend final : PerceptionBackend
{
  bool readyValue{true};
  QVector<PerceptionRequest> requests;

  bool ready() const override { return readyValue; }
  QJsonObject helloResult() const override
  {
    QJsonObject object;
    object.insert(QStringLiteral("protocol"), 1);
    object.insert(QStringLiteral("model_schema"), 2);
    object.insert(QStringLiteral("gateway_version"), QStringLiteral("fake"));
    object.insert(QStringLiteral("features"),
                  QJsonArray() << QStringLiteral("runtime-write")
                               << QStringLiteral("cloud-preview"));
    return object;
  }
  void request(const PerceptionRequest& request) override { requests.append(request); }
  void connectionClosed(quint64) override {}
};

QJsonObject envelope(const QJsonObject& content,
                     const QString& op = QStringLiteral("subscribe"))
{
  QJsonObject outer;
  outer.insert(QStringLiteral("topic"), QStringLiteral("/ant_ui/perception/rpc"));
  outer.insert(QStringLiteral("op"), op);
  outer.insert(QStringLiteral("msg_type"), QStringLiteral("ant_ui/Perception"));
  outer.insert(QStringLiteral("content"), content);
  return outer;
}

QJsonObject requestContent(const QString& id, const QString& method,
                           const QJsonObject& params = QJsonObject(), int channel = 1)
{
  Q_UNUSED(channel)
  QJsonObject content;
  content.insert(QStringLiteral("kind"), QStringLiteral("request"));
  content.insert(QStringLiteral("protocol"), 1);
  content.insert(QStringLiteral("id"), id);
  content.insert(QStringLiteral("method"), method);
  content.insert(QStringLiteral("params"), params);
  return content;
}

QJsonObject contentFrom(const QByteArray& body)
{
  const QJsonDocument document = QJsonDocument::fromJson(body);
  return document.isObject() ? document.object().value(QStringLiteral("content")).toObject()
                             : QJsonObject();
}

}  // namespace

int main(int argc, char** argv)
{
  QCoreApplication application(argc, argv);
  FakeBackend backend;
  PerceptionBridge bridge(&backend);
  QVector<Sent> sent;
  bridge.setSender([&sent](quint64 connId, int channel, const QByteArray& body) {
    Sent item;
    item.connId = connId;
    item.channel = channel;
    item.body = body;
    item.content = contentFrom(body);
    sent.append(item);
  });
  bridge.setEnabled(true);
  check(bridge.enabled(), "fake backend ready 时桥接可用");

  const quint64 legacyConn = 101;
  const quint64 controlConn = 202;
  const quint64 cloudConn = 303;
  bridge.handleFrame(controlConn, 2,
                     envelope(requestContent(QStringLiteral("hello-1"),
                                             QStringLiteral("hello"))));
  check(sent.size() == 1 && sent.at(0).channel == 2 &&
            sent.at(0).content.value(QStringLiteral("ok")).toBool(),
        "hello 已改在通道 2 返回成功响应");
  check(QJsonDocument::fromJson(sent.at(0).body).object().value(QStringLiteral("op")).toString() ==
            QStringLiteral("subscribe"),
        "感知控制帧与响应使用 op=subscribe");
  const QJsonObject helloResult =
      sent.at(0).content.value(QStringLiteral("result")).toObject();
  const QString token = helloResult.value(QStringLiteral("channel_token")).toString();
  check(helloResult.value(QStringLiteral("protocol")).toInt() == 1 && !token.isEmpty(),
        "hello 响应包含协议版本和一次性通道令牌");
  bridge.broadcastEvent(
      QJsonObject{{QStringLiteral("type"), QStringLiteral("vehicle_gate")}});
  check(sent.last().channel == 2 &&
            sent.last().content.value(QStringLiteral("kind")).toString() ==
                QStringLiteral("event"),
        "hello 后的感知事件走通道 2 会话连接");

  bridge.handleFrame(controlConn, 2,
                     envelope(requestContent(QStringLiteral("list-1"),
                                             QStringLiteral("list_suites"))));
  check(backend.requests.size() == 1 && backend.requests.at(0).id == QStringLiteral("list-1") &&
            backend.requests.at(0).channel == 2,
        "握手后的普通请求交给后端，并带原 request id");
  bridge.complete(controlConn, QStringLiteral("list-1"),
                  QJsonObject{{QStringLiteral("suites"), QJsonArray()}});
  check(sent.last().channel == 2 &&
            sent.last().content.value(QStringLiteral("id")).toString() ==
                QStringLiteral("list-1") &&
            sent.last().content.value(QStringLiteral("ok")).toBool(),
        "后端完成请求后，响应沿原通道和原 id 返回");

  // 不携带有效令牌的通道 3 请求必须在进入后端前被拒绝。
  bridge.handleFrame(cloudConn, 3,
                     envelope(requestContent(QStringLiteral("display-bad"),
                                             QStringLiteral("display.open"))));
  check(backend.requests.size() == 1 &&
            sent.last().content.value(QStringLiteral("ok")).toBool() == false &&
            sent.last().content.value(QStringLiteral("error"))
                    .toObject().value(QStringLiteral("code")).toString() ==
                QStringLiteral("display-token-invalid"),
        "通道 3 未携带有效显示令牌时不会进入后端");

  QJsonObject displayParams;
  displayParams.insert(QStringLiteral("channel_token"), token);
  displayParams.insert(QStringLiteral("session_id"), QStringLiteral("session-a"));
  displayParams.insert(QStringLiteral("display_generation"), QStringLiteral("generation-a"));
  displayParams.insert(QStringLiteral("mode"), QStringLiteral("follow"));
  bridge.handleFrame(cloudConn, 3,
                     envelope(requestContent(QStringLiteral("display-1"),
                                             QStringLiteral("display.open"), displayParams)));
  check(backend.requests.size() == 2 && backend.requests.last().channel == 3,
        "带令牌的 display.open 由通道 3 进入后端");
  bridge.complete(cloudConn, QStringLiteral("display-1"),
                  QJsonObject{{QStringLiteral("opened"), true}});
  check(sent.last().channel == 3 && sent.last().connId == cloudConn,
        "显示响应只回到发起 display.open 的通道 3 连接");
  check(bridge.sendCloud(cloudConn, QByteArray("ANTPC1\r\npayload")),
        "已绑定令牌的通道 3 可以发送二进制点云");
  check(sent.last().channel == 3 && sent.last().body.startsWith("ANTPC1\r\n"),
        "点云帧原样走通道 3，不套 JSON");
  check(!bridge.sendCloud(999, QByteArray("ANTPC1\r\npayload")),
        "未绑定令牌的连接不能发送点云");

  bridge.handleFrame(controlConn, 2,
                     envelope(requestContent(QStringLiteral("display-wrong"),
                                             QStringLiteral("display.open"), displayParams)));
  check(sent.last().channel == 2 &&
            sent.last().content.value(QStringLiteral("error"))
                    .toObject().value(QStringLiteral("code")).toString() ==
                QStringLiteral("wrong-channel"),
        "显示会话从感知控制通道 2 发起同样会被拒绝");
  bridge.handleFrame(cloudConn, 3,
                     envelope(requestContent(QStringLiteral("apply-wrong"),
                                             QStringLiteral("apply_config"))));
  check(sent.last().content.value(QStringLiteral("error"))
                .toObject().value(QStringLiteral("code")).toString() ==
            QStringLiteral("wrong-channel"),
        "普通写请求不能从通道 3 绕过");

  // 同一 request id 尚未完成时再次到达，不重复调用原服务。
  bridge.handleFrame(controlConn, 2,
                     envelope(requestContent(QStringLiteral("apply-1"),
                                             QStringLiteral("apply_config"))));
  const int beforeDuplicate = backend.requests.size();
  bridge.handleFrame(controlConn, 2,
                     envelope(requestContent(QStringLiteral("apply-1"),
                                             QStringLiteral("apply_config"))));
  check(backend.requests.size() == beforeDuplicate &&
            sent.last().content.value(QStringLiteral("error"))
                    .toObject().value(QStringLiteral("code")).toString() ==
                QStringLiteral("duplicate-request"),
        "处理中相同 request id 不会重复进入后端");
  bridge.fail(controlConn, QStringLiteral("apply-1"), QStringLiteral("stale-revision"),
              QStringLiteral("基线已变化"));
  check(sent.last().content.value(QStringLiteral("ok")).toBool() == false,
        "后端拒绝时原样返回错误响应");

  // 超过实时帧上限的请求必须能经分片到后端；响应也支持大消息分片。
  QJsonObject largeParams;
  largeParams.insert(QStringLiteral("payload"), QString(70000, QLatin1Char('x')));
  const QJsonObject largeContent = requestContent(QStringLiteral("large-1"),
                                                 QStringLiteral("save_suite"), largeParams);
  const QByteArray raw = QJsonDocument(largeContent).toJson(QJsonDocument::Compact);
  const QByteArray sha = QCryptographicHash::hash(raw, QCryptographicHash::Sha256).toHex();
  const int chunkBytes = 20000;
  const int count = (raw.size() + chunkBytes - 1) / chunkBytes;
  for (int i = 0; i < count; ++i)
  {
    QJsonObject chunk;
    chunk.insert(QStringLiteral("kind"), QStringLiteral("chunk"));
    chunk.insert(QStringLiteral("protocol"), 1);
    chunk.insert(QStringLiteral("id"), QStringLiteral("large-1"));
    chunk.insert(QStringLiteral("index"), i);
    chunk.insert(QStringLiteral("count"), count);
    chunk.insert(QStringLiteral("total_bytes"), raw.size());
    chunk.insert(QStringLiteral("sha256"), QString::fromLatin1(sha));
    chunk.insert(QStringLiteral("inner_kind"), QStringLiteral("request"));
    chunk.insert(QStringLiteral("data"),
                 QString::fromLatin1(raw.mid(i * chunkBytes, chunkBytes).toBase64()));
    bridge.handleFrame(controlConn, 2, envelope(chunk));
  }
  check(backend.requests.size() == beforeDuplicate + 1 &&
            backend.requests.last().id == QStringLiteral("large-1") &&
            backend.requests.last().params.value(QStringLiteral("payload")).toString().size() ==
                70000,
        "大请求按分片重组后才进入后端");

  QJsonObject largeResult;
  largeResult.insert(QStringLiteral("message"), QString(90000, QLatin1Char('y')));
  bridge.complete(controlConn, QStringLiteral("large-1"), largeResult);
  // 收集这次响应的所有分片并按客户端相同规则重组。
  QVector<QJsonObject> parts;
  for (int i = sent.size() - 1; i >= 0; --i)
  {
    if (sent.at(i).content.value(QStringLiteral("kind")).toString() == QStringLiteral("chunk"))
      parts.prepend(sent.at(i).content);
    else if (sent.at(i).content.value(QStringLiteral("id")).toString() ==
             QStringLiteral("large-1"))
      break;
  }
  QByteArray joined;
  for (const QJsonObject& part : parts)
    joined.append(QByteArray::fromBase64(
        part.value(QStringLiteral("data")).toString().toLatin1()));
  const QJsonDocument joinedDocument = QJsonDocument::fromJson(joined);
  check(parts.size() >= 2 && joinedDocument.isObject() &&
            joinedDocument.object().value(QStringLiteral("result")).toObject()
                    .value(QStringLiteral("message")).toString().size() == 90000,
        "大响应同样按客户端可重组的分片格式发出");

  // 新网关同时兼容旧 ant_ui：通道 1 的感知控制仍被接受，响应/事件沿
  // 完成 hello 的那条控制通道返回。
  bridge.handleFrame(legacyConn, 1,
                     envelope(requestContent(QStringLiteral("hello-legacy"),
                                             QStringLiteral("hello"))));
  check(sent.last().connId == legacyConn && sent.last().channel == 1 &&
            sent.last().content.value(QStringLiteral("ok")).toBool(),
        "旧客户端仍可通过通道 1 完成 hello");
  const QString legacyToken =
      sent.last().content.value(QStringLiteral("result")).toObject()
          .value(QStringLiteral("channel_token")).toString();
  check(!legacyToken.isEmpty(), "旧通道 1 会话也签发独立通道令牌");
  bridge.broadcastEvent(
      QJsonObject{{QStringLiteral("type"), QStringLiteral("vehicle_gate")}});
  bool legacyEvent = false;
  bool newEvent = false;
  for (const Sent& item : sent)
  {
    if (item.content.value(QStringLiteral("kind")).toString() != QStringLiteral("event"))
      continue;
    if (item.connId == legacyConn && item.channel == 1) legacyEvent = true;
    if (item.connId == controlConn && item.channel == 2) newEvent = true;
  }
  check(legacyEvent && newEvent, "事件沿各会话 hello 的控制通道返回（1/2）");
  bridge.handleFrame(legacyConn, 1,
                     envelope(requestContent(QStringLiteral("legacy-state"),
                                             QStringLiteral("get_state"))));
  check(backend.requests.last().connId == legacyConn &&
            backend.requests.last().channel == 1,
        "旧客户端通道 1 的后续请求照常进入后端");
  bridge.fail(legacyConn, QStringLiteral("legacy-state"), QStringLiteral("not-implemented"),
              QStringLiteral("test"));
  check(sent.last().connId == legacyConn && sent.last().channel == 1 &&
            sent.last().content.value(QStringLiteral("ok")).toBool() == false,
        "旧通道 1 会话的错误响应沿通道 1 返回");

  bridge.connectionClosed(controlConn);
  check(!bridge.sendCloud(cloudConn, QByteArray("ANTPC1\r\npayload")),
        "通道 2 会话关闭后，其令牌绑定的通道 3 不能继续收云");
  bridge.connectionClosed(cloudConn);
  bridge.connectionClosed(legacyConn);

  // 旧版客户端的 op=perception 控制帧仍兼容，避免升级期间的新网关连不上旧 ant_ui。
  const quint64 oldOpConn = 909;
  bridge.handleFrame(oldOpConn, 2,
                     envelope(requestContent(QStringLiteral("hello-old-op"),
                                             QStringLiteral("hello")),
                              QStringLiteral("perception")));
  check(sent.last().connId == oldOpConn && sent.last().channel == 2 &&
            sent.last().content.value(QStringLiteral("ok")).toBool(),
        "旧 op=perception 的 hello 仍被接受");
  bridge.connectionClosed(oldOpConn);

  std::printf("\nperception_bridge_core_smoke: %s\n", failures == 0 ? "PASS" : "FAIL");
  return failures == 0 ? 0 : 1;
}
