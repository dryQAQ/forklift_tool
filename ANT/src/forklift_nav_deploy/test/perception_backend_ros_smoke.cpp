#include "forklift_nav_deploy/bus/perception_bridge.h"
#include "forklift_nav_deploy/bus/ros_perception_backend.h"

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QThread>

#include <ros/ros.h>

#include <cstdio>

using namespace forklift_nav::bus;

namespace
{

int failures = 0;
void check(bool condition, const char* text)
{
  if (condition) std::printf("ok: %s\n", text);
  else
  {
    ++failures;
    std::fprintf(stderr, "FAIL: %s\n", text);
  }
}

struct Sent
{
  quint64 conn{0};
  int channel{0};
  QJsonObject content;
};

QJsonObject outer(const QJsonObject& content)
{
  QJsonObject object;
  object.insert(QStringLiteral("topic"), QStringLiteral("/ant_ui/perception/rpc"));
  object.insert(QStringLiteral("op"), QStringLiteral("subscribe"));
  object.insert(QStringLiteral("msg_type"), QStringLiteral("ant_ui/Perception"));
  object.insert(QStringLiteral("content"), content);
  return object;
}

QJsonObject request(const QString& id, const QString& method, const QJsonObject& params = {})
{
  QJsonObject content;
  content.insert(QStringLiteral("kind"), QStringLiteral("request"));
  content.insert(QStringLiteral("protocol"), 1);
  content.insert(QStringLiteral("id"), id);
  content.insert(QStringLiteral("method"), method);
  content.insert(QStringLiteral("params"), params);
  return content;
}

const Sent* findResponse(const QVector<Sent>& frames, const QString& id)
{
  for (int i = frames.size() - 1; i >= 0; --i)
  {
    if (frames.at(i).content.value(QStringLiteral("id")).toString() == id) return &frames.at(i);
  }
  return nullptr;
}

bool waitFor(const QVector<Sent>& frames, const QString& id, int milliseconds)
{
  QElapsedTimer timer;
  timer.start();
  while (timer.elapsed() < milliseconds)
  {
    if (findResponse(frames, id) != nullptr) return true;
    QCoreApplication::processEvents(QEventLoop::AllEvents, 30);
    QThread::msleep(10);
  }
  return findResponse(frames, id) != nullptr;
}

bool waitForEvent(const QVector<Sent>& frames, const QString& type, const QString& target,
                  int milliseconds)
{
  QElapsedTimer timer;
  timer.start();
  while (timer.elapsed() < milliseconds)
  {
    for (const Sent& frame : frames)
    {
      if (frame.content.value(QStringLiteral("kind")).toString() == QStringLiteral("event") &&
          frame.content.value(QStringLiteral("type")).toString() == type &&
          frame.content.value(QStringLiteral("target_revision")).toString() == target)
        return true;
    }
    QCoreApplication::processEvents(QEventLoop::AllEvents, 30);
    QThread::msleep(10);
  }
  return false;
}

}  // namespace

int main(int argc, char** argv)
{
  QCoreApplication application(argc, argv);
  const bool fakeServices = qEnvironmentVariableIsSet("ANT_ROS_FAKE_SERVICES");
  if (fakeServices)
    ros::init(argc, argv, "ant_perception_backend_smoke");
  else
    ros::init(argc, argv, "ant_perception_backend_smoke", ros::init_options::AnonymousName);

  RosPerceptionBackend backend;
  PerceptionBridge bridge(&backend);
  QVector<Sent> sent;
  bridge.setSender([&sent](quint64 conn, int channel, const QByteArray& body) {
    Sent item;
    item.conn = conn;
    item.channel = channel;
    const QJsonDocument document = QJsonDocument::fromJson(body);
    item.content = document.isObject()
                       ? document.object().value(QStringLiteral("content")).toObject()
                       : QJsonObject();
    sent.append(item);
  });
  backend.attach(&bridge);
  bridge.setEnabled(true);

  if (!fakeServices)
  {
    check(backend.startupError().isEmpty(), "ROS 后端在真实 Master 下创建成功");
    check(!backend.ready(), "车体没有感知 Business 服务时后端不就绪");
    check(!bridge.enabled(), "没有原 Business 服务时不对外宣告桥接能力");
    bridge.handleFrame(5, 2, outer(request(QStringLiteral("hello-none"), QStringLiteral("hello"))));
    QCoreApplication::processEvents(QEventLoop::AllEvents, 50);
    QThread::msleep(100);
    check(findResponse(sent, QStringLiteral("hello-none")) == nullptr,
          "未就绪时不处理 hello，客户端不会收到半套会话");
    bridge.setEnabled(false);
    backend.shutdown();
    std::printf("\nperception_backend_ros_smoke(no-services): %s\n",
                failures == 0 ? "PASS" : "FAIL");
    return failures == 0 ? 0 : 1;
  }

  // 原 Business 服务可能晚于网关联调启动：后台探测到齐后后端应自动就绪。
  QElapsedTimer readyTimer;
  readyTimer.start();
  while (!backend.ready() && readyTimer.elapsed() < 6000)
  {
    QCoreApplication::processEvents(QEventLoop::AllEvents, 30);
    QThread::msleep(20);
  }
  check(backend.ready(), "假 Business 服务启动后 ROS 后端自动就绪");
  check(bridge.enabled(), "桥接核心启用");

  bridge.handleFrame(5, 2, outer(request(QStringLiteral("hello-1"), QStringLiteral("hello"))));
  const Sent* hello = findResponse(sent, QStringLiteral("hello-1"));
  const QJsonObject helloResult = hello != nullptr
                                      ? hello->content.value(QStringLiteral("result")).toObject()
                                      : QJsonObject();
  const QString token = helloResult.value(QStringLiteral("channel_token")).toString();
  const QJsonArray features = helloResult.value(QStringLiteral("features")).toArray();
  check(!token.isEmpty() && helloResult.value(QStringLiteral("protocol")).toInt() == 1,
        "真实后端 hello 成功并签发通道令牌");
  check(features.contains(QStringLiteral("runtime-read")) &&
            features.contains(QStringLiteral("runtime-write")) &&
            features.contains(QStringLiteral("admin-session")) &&
            features.contains(QStringLiteral("cloud-preview")),
        "hello 声明读取、写入、管理员会话与显示能力");

  if (fakeServices)
  {
    auto send = [&](const QString& id, const QString& method,
                    const QJsonObject& params = QJsonObject()) {
      bridge.handleFrame(5, 2, outer(request(id, method, params)));
      waitFor(sent, id, 3500);
      return findResponse(sent, id);
    };
    bool hasConfig = false;
    QJsonObject config;
    for (int attempt = 0; attempt < 30 && !hasConfig; ++attempt)
    {
      const QString id = QStringLiteral("eff-%1").arg(attempt);
      const Sent* response = send(id, QStringLiteral("get_effective"));
      QJsonObject result = response != nullptr
                               ? response->content.value(QStringLiteral("result")).toObject()
                               : QJsonObject();
      hasConfig = result.value(QStringLiteral("complete")).toBool(false);
      if (hasConfig)
        config = result.value(QStringLiteral("config")).toObject();
      else
        QThread::msleep(150);
    }
    check(hasConfig, "假 Business 发布三路同 revision 快照后 get_effective 完成");

    const Sent* state = send(QStringLiteral("state-s"), QStringLiteral("get_state"));
    QJsonObject stateResult = state != nullptr
                                  ? state->content.value(QStringLiteral("result")).toObject()
                                  : QJsonObject();
    check(stateResult.value(QStringLiteral("gate")).toObject()
              .value(QStringLiteral("idle")).toBool(),
          "真实 /vehicle/complete_status 回调使空闲门控为真");

    const Sent* list = send(QStringLiteral("list-s"), QStringLiteral("list_suites"));
    const QJsonArray suites = list != nullptr
                                  ? list->content.value(QStringLiteral("result")).toObject()
                                        .value(QStringLiteral("suites")).toArray()
                                  : QJsonArray();
    check(suites.size() == 1 &&
              suites.at(0).toObject().value(QStringLiteral("id")).toString() ==
                  QStringLiteral("demo_suite"),
          "真实 list_profiles 服务代理返回套件");

    const Sent* suite = send(QStringLiteral("suite-s"), QStringLiteral("get_suite"),
                             QJsonObject{{QStringLiteral("suite_id"), QStringLiteral("demo_suite")},
                                         {QStringLiteral("version"), 1},
                                         {QStringLiteral("is_template"), false}});
    QJsonObject suiteResult = suite != nullptr
                                  ? suite->content.value(QStringLiteral("result")).toObject()
                                  : QJsonObject();
    config = suiteResult.value(QStringLiteral("config")).toObject(config);
    check(!config.isEmpty(), "真实 get_profile 服务代理返回可编辑配置");
    const QJsonObject firstGroup =
        config.value(QStringLiteral("directions")).toArray().at(0).toObject()
            .value(QStringLiteral("groups")).toArray().at(0).toObject();
    check(firstGroup.value(QStringLiteral("enabled")).isBool() &&
              firstGroup.value(QStringLiteral("stop_boxes")).toArray().at(0).toObject()
                  .value(QStringLiteral("enabled")).isBool() &&
              config.value(QStringLiteral("sensors")).toArray().at(0).toObject()
                  .value(QStringLiteral("enabled")).isBool(),
          "ROS uint8 布尔值被正确投影为 JSON bool，客户端可以严格解析");

    QJsonObject unlockParams;
    unlockParams.insert(QStringLiteral("password"), QStringLiteral("test-password"));
    const Sent* unlock = send(QStringLiteral("unlock-s"), QStringLiteral("admin.unlock"),
                              unlockParams);
    QJsonObject unlockResult = unlock != nullptr
                                   ? unlock->content.value(QStringLiteral("result")).toObject()
                                   : QJsonObject();
    const QString adminToken = unlockResult.value(QStringLiteral("editing_token")).toString();
    check(!adminToken.isEmpty(),
          "假 Business 场景下管理员解锁成功（车端不读取 perception_admin_password，"
          "密码由 ANT 本机配置校验）");

    QJsonObject displayParams;
    displayParams.insert(QStringLiteral("channel_token"), token);
    displayParams.insert(QStringLiteral("session_id"), QStringLiteral("s-show"));
    displayParams.insert(QStringLiteral("display_generation"), QStringLiteral("g-show"));
    displayParams.insert(QStringLiteral("mode"), QStringLiteral("follow"));
    displayParams.insert(QStringLiteral("show_intrusions"), true);
    displayParams.insert(QStringLiteral("show_calibration"), false);
    displayParams.insert(QStringLiteral("config_revision"), QStringLiteral("20"));
    bridge.handleFrame(6, 3, outer(request(QStringLiteral("display-s"),
                                              QStringLiteral("display.open"), displayParams)));
    check(waitFor(sent, QStringLiteral("display-s"), 2500) &&
              findResponse(sent, QStringLiteral("display-s"))
                  ->content.value(QStringLiteral("ok")).toBool(),
          "有运行快照时通道 3 显示会话可成功打开");

    if (!config.isEmpty() && !adminToken.isEmpty())
    {
      QJsonArray directions = config.value(QStringLiteral("directions")).toArray();
      QJsonObject direction = directions.at(0).toObject();
      QJsonArray groups = direction.value(QStringLiteral("groups")).toArray();
      QJsonObject group = groups.at(0).toObject();
      QJsonArray boxes = group.value(QStringLiteral("decel_boxes")).toArray();
      QJsonObject box = boxes.at(0).toObject();
      box.insert(QStringLiteral("center_x"), 1.8);
      boxes.replace(0, box);
      group.insert(QStringLiteral("decel_boxes"), boxes);
      groups.replace(0, group);
      direction.insert(QStringLiteral("groups"), groups);
      directions.replace(0, direction);
      config.insert(QStringLiteral("directions"), directions);

      QJsonObject applyParams;
      applyParams.insert(QStringLiteral("base_revision"), QStringLiteral("20"));
      applyParams.insert(QStringLiteral("config"), config);
      applyParams.insert(QStringLiteral("admin_token"), adminToken);
      const Sent* apply = send(QStringLiteral("apply-s"), QStringLiteral("apply_config"),
                               applyParams);
      QJsonObject applyResult = apply != nullptr
                                    ? apply->content.value(QStringLiteral("result")).toObject()
                                    : QJsonObject();
      check(applyResult.value(QStringLiteral("accepted")).toBool() &&
                applyResult.value(QStringLiteral("target_revision")).toString() ==
                    QStringLiteral("21"),
            "真实 apply_config 服务被后端以完整快照合并后调用并返回目标 revision");
      check(waitForEvent(sent, QStringLiteral("apply_confirmation"), QStringLiteral("21"), 4000),
            "假 Business 发布 revision 21 快照后后端广播该目标的三节点确认事件");

      const Sent* unlockAgain = send(QStringLiteral("unlock-s2"),
                                      QStringLiteral("admin.unlock"), unlockParams);
      const QString adminToken2 =
          unlockAgain != nullptr
              ? unlockAgain->content.value(QStringLiteral("result")).toObject()
                    .value(QStringLiteral("editing_token")).toString()
              : QString();
      check(!adminToken2.isEmpty(), "应用成功后需要重新解锁管理员会话");

      config.insert(QStringLiteral("config_revision"), QStringLiteral("21"));
      QJsonObject suiteInfo = config.value(QStringLiteral("suite")).toObject();
      suiteInfo.insert(QStringLiteral("version"), 1);
      suiteInfo.insert(QStringLiteral("revision"), QStringLiteral("21"));
      QJsonObject saveParams;
      saveParams.insert(QStringLiteral("create"), false);
      saveParams.insert(QStringLiteral("suite"), suiteInfo);
      saveParams.insert(QStringLiteral("config"), config);
      saveParams.insert(QStringLiteral("admin_token"), adminToken2);
      const Sent* save = send(QStringLiteral("save-s"), QStringLiteral("save_suite"),
                              saveParams);
      check(save != nullptr &&
                save->content.value(QStringLiteral("ok")).toBool() &&
                save->content.value(QStringLiteral("result")).toObject()
                        .value(QStringLiteral("accepted")).toBool(),
            "真实 save_suite 服务返回新版本");

      QJsonObject deleteParams;
      deleteParams.insert(QStringLiteral("suite_id"), QStringLiteral("demo_suite"));
      deleteParams.insert(QStringLiteral("version"), 1);
      deleteParams.insert(QStringLiteral("admin_token"), adminToken2);
      const Sent* removed = send(QStringLiteral("delete-s"),
                                 QStringLiteral("delete_suite"), deleteParams);
      if (removed != nullptr &&
          !removed->content.value(QStringLiteral("result")).toObject()
               .value(QStringLiteral("accepted")).toBool())
        std::fprintf(stderr, "delete response: %s\n",
                     QJsonDocument(removed->content).toJson(QJsonDocument::Compact).constData());
      check(removed != nullptr &&
                removed->content.value(QStringLiteral("result")).toObject()
                    .value(QStringLiteral("accepted")).toBool() &&
                removed->content.value(QStringLiteral("result")).toObject()
                        .value(QStringLiteral("route_mappings_removed")).toInt() == 2,
            "真实 delete_profile 服务返回删除结果和路线映射数量");
    }

    bridge.connectionClosed(5);
    bridge.setEnabled(false);
    backend.shutdown();
    std::printf("\nperception_backend_ros_smoke(fake-services): %s\n",
                failures == 0 ? "PASS" : "FAIL");
    return failures == 0 ? 0 : 1;
  }

  bridge.handleFrame(5, 2, outer(request(QStringLiteral("state-1"), QStringLiteral("get_state"))));
  waitFor(sent, QStringLiteral("state-1"), 1500);
  const Sent* state = findResponse(sent, QStringLiteral("state-1"));
  const QJsonArray indicators =
      state != nullptr ? state->content.value(QStringLiteral("result")).toObject()
                             .value(QStringLiteral("indicators")).toArray()
                       : QJsonArray();
  check(indicators.size() == 8, "get_state 返回八项状态灯初始快照");
  bool allUnknown = indicators.size() == 8;
  for (const QJsonValue& value : indicators)
    allUnknown = allUnknown && value.toObject().value(QStringLiteral("level")).toString() ==
                                  QStringLiteral("unknown");
  check(allUnknown, "没有实时状态数据时八项灯均为 unknown");

  bridge.handleFrame(5, 2, outer(request(QStringLiteral("effective-1"),
                                             QStringLiteral("get_effective"))));
  waitFor(sent, QStringLiteral("effective-1"), 1500);
  const Sent* effective = findResponse(sent, QStringLiteral("effective-1"));
  check(effective != nullptr &&
            effective->content.value(QStringLiteral("result")).toObject()
                    .value(QStringLiteral("complete")).toBool() == false,
        "没有三路快照时有效配置返回 complete=false");

  QJsonObject unlockParams;
  unlockParams.insert(QStringLiteral("password"), QStringLiteral("unused"));
  bridge.handleFrame(5, 2, outer(request(QStringLiteral("unlock-1"),
                                             QStringLiteral("admin.unlock"), unlockParams)));
  waitFor(sent, QStringLiteral("unlock-1"), 1500);
  const Sent* unlock = findResponse(sent, QStringLiteral("unlock-1"));
  check(unlock != nullptr && unlock->content.value(QStringLiteral("ok")).toBool() == false &&
            unlock->content.value(QStringLiteral("error")).toObject()
                    .value(QStringLiteral("code")).toString() == QStringLiteral("write-gated"),
        "没有新鲜空闲车辆状态时管理员解锁被服务端拒绝");

  QJsonObject displayParams;
  displayParams.insert(QStringLiteral("channel_token"), token);
  displayParams.insert(QStringLiteral("session_id"), QStringLiteral("s-1"));
  displayParams.insert(QStringLiteral("display_generation"), QStringLiteral("g-1"));
  displayParams.insert(QStringLiteral("mode"), QStringLiteral("follow"));
  displayParams.insert(QStringLiteral("show_intrusions"), true);
  displayParams.insert(QStringLiteral("show_calibration"), false);
  displayParams.insert(QStringLiteral("config_revision"), QStringLiteral("1"));
  bridge.handleFrame(6, 3, outer(request(QStringLiteral("display-1"),
                                             QStringLiteral("display.open"), displayParams)));
  check(waitFor(sent, QStringLiteral("display-1"), 2500),
        "显示请求经通道 3 进入真实后端并收到响应");
  const Sent* display = findResponse(sent, QStringLiteral("display-1"));
  check(display != nullptr && display->channel == 3 &&
            display->content.value(QStringLiteral("ok")).toBool() == false,
        "没有 Filter 快照时显示请求被拒绝而不是假装空云");

  bridge.handleFrame(5, 2, outer(request(QStringLiteral("list-1"),
                                             QStringLiteral("list_suites"))));
  check(waitFor(sent, QStringLiteral("list-1"), 3000),
        "无服务的列表请求仍会回到主线程完成，不悬挂客户端");
  const Sent* list = findResponse(sent, QStringLiteral("list-1"));
  check(list != nullptr && list->content.value(QStringLiteral("ok")).toBool() == false &&
            list->content.value(QStringLiteral("error")).toObject()
                    .value(QStringLiteral("code")).toString() ==
                QStringLiteral("service-unavailable"),
        "原服务不可用时返回稳定错误码");

  bridge.connectionClosed(5);
  bridge.setEnabled(false);
  backend.shutdown();
  std::printf("\nperception_backend_ros_smoke: %s\n", failures == 0 ? "PASS" : "FAIL");
  return failures == 0 ? 0 : 1;
}
