#include "ant_ui/perception/perception_controller.h"
#include "ant_ui/perception/perception_local_store.h"
#include "ant_ui/perception/perception_protocol.h"
#include "ant_ui/perception/perception_types.h"
#include "ant_ui/storage/remote_fs.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>

#include <cstdio>

using namespace ant_ui::perception;

namespace
{

int g_failures = 0;

void check(bool condition, const QString& text)
{
  if (!condition)
  {
    ++g_failures;
    std::fprintf(stderr, "FAIL: %s\n", text.toUtf8().constData());
  }
  else
  {
    std::printf("ok: %s\n", text.toUtf8().constData());
  }
}

struct Request
{
  QString method;
  QString id;
  QJsonObject params;
  int channel{0};
};

QJsonObject envelopeContent(const QByteArray& frame)
{
  const QJsonDocument document = QJsonDocument::fromJson(frame);
  if (!document.isObject())
  {
    return QJsonObject();
  }
  QJsonObject content;
  QString error;
  if (!extractPerceptionContent(document.object(), &content, &error))
  {
    return QJsonObject();
  }
  return content;
}

}  // namespace

int main(int argc, char** argv)
{
  QCoreApplication application(argc, argv);

  // 1. 模型无损往返、校验与 64 位 revision 字符串。
  PerceptionConfig example = makeTrainingExample();
  example.configRevision = QStringLiteral("18446744073709551615");
  example.suite.revision = QStringLiteral("suite-64");
  check(configToJson(example).value(QStringLiteral("config_revision")).isString(),
        QStringLiteral("大 revision 必须保持字符串"));
  PerceptionConfig decoded;
  QString error;
  check(configFromJson(configToJson(example), &decoded, &error),
        QStringLiteral("训练示例可无损写回并解析：%1").arg(error));
  check(configToJson(example) == configToJson(decoded), QStringLiteral("配置 JSON 往返完全一致"));
  check(validateConfig(example).isEmpty(), QStringLiteral("训练示例通过阻断校验"));
  check(configWarnings(example).isEmpty(), QStringLiteral("字段完整的示例没有额外提醒"));
  PerceptionConfig warningExample = example;
  warningExample.directions[0].groups[0].stopBoxes.clear();
  check(!configWarnings(warningExample).isEmpty(),
        QStringLiteral("缺少停车框只产生非阻断提醒"));
  check(validateConfig(warningExample).isEmpty(),
        QStringLiteral("缺少停车框不会阻断保存"));
  PerceptionConfig invalid = example;
  invalid.directions[0].groups[0].stopBoxes[0].length = 0.0;
  check(!validateConfig(invalid).isEmpty(), QStringLiteral("零长度框被阻断"));
  invalid = example;
  invalid.directions[0].groups[0].cloudSource = QStringLiteral("not_a_sensor");
  check(!validateConfig(invalid).isEmpty(), QStringLiteral("未知点云来源被阻断"));
  invalid = example;
  invalid.suite.id.clear();
  check(!configFromJson(configToJson(invalid), &decoded, &error) &&
            error.contains(invalid.suite.name) && error.contains(QStringLiteral("id 为空")),
        QStringLiteral("套件 id 为空时，配置读取错误包含套件名称"));

  // 2. 控制消息分片、重组与篡改拒绝。
  QJsonObject large;
  large.insert(QStringLiteral("kind"), QStringLiteral("request"));
  large.insert(QStringLiteral("protocol"), kPerceptionProtocol);
  large.insert(QStringLiteral("id"), QStringLiteral("chunk-test"));
  large.insert(QStringLiteral("method"), QStringLiteral("echo"));
  large.insert(QStringLiteral("payload"), QString(12000, QLatin1Char('x')));
  QVector<QByteArray> frames;
  check(encodeContentFrames(large, &frames, &error, 2048),
        QStringLiteral("大控制消息可在 2 KiB 帧内分片：%1").arg(error));
  check(frames.size() > 1, QStringLiteral("确实产生了多个分片"));
  bool allWithinLimit = true;
  ChunkAssembler assembler;
  QJsonObject complete;
  for (int i = 0; i < frames.size(); ++i)
  {
    allWithinLimit = allWithinLimit && frames.at(i).size() <= 2048;
    const QJsonObject part = envelopeContent(frames.at(i));
    const ChunkAssembler::Result result = assembler.accept(part, &complete, &error);
    if (i + 1 < frames.size())
    {
      check(result == ChunkAssembler::Result::NeedMore,
            QStringLiteral("分片 %1 尚未收全").arg(i));
    }
    else
    {
      check(result == ChunkAssembler::Result::Complete,
            QStringLiteral("最后一片到达后完成重组：%1").arg(error));
    }
  }
  check(allWithinLimit, QStringLiteral("所有分片不超过请求的帧上限"));
  check(complete.value(QStringLiteral("payload")).toString() ==
            large.value(QStringLiteral("payload")).toString(),
        QStringLiteral("重组内容与原文一致"));

  if (frames.size() > 1)
  {
    ChunkAssembler tamperAssembler;
    QJsonObject part = envelopeContent(frames.at(0));
    part.insert(QStringLiteral("data"), QString::fromLatin1(QByteArray("AAAA").toBase64()));
    check(tamperAssembler.accept(part, &complete, &error) ==
              ChunkAssembler::Result::NeedMore,
          QStringLiteral("单个被篡改分片先进入待重组"));
    bool rejects = false;
    for (int i = 1; i < frames.size(); ++i)
    {
      const ChunkAssembler::Result result =
          tamperAssembler.accept(envelopeContent(frames.at(i)), &complete, &error);
      if (result == ChunkAssembler::Result::Error)
      {
        rejects = true;
        break;
      }
    }
    check(rejects, QStringLiteral("分片篡改在最终摘要校验时被拒绝"));
  }

  // 3. 显示点云二进制帧。
  CloudPacket cloud;
  cloud.sessionId = QStringLiteral("session");
  cloud.displayGeneration = QStringLiteral("generation-1");
  cloud.configRevision = QStringLiteral("42");
  cloud.validForMs = 750;
  cloud.seq = 99;
  cloud.points = {{1.25f, -2.5f, 0.75f}, {0.0f, 0.0f, 0.0f}};
  QByteArray cloudBody;
  check(encodeCloudPacket(cloud, &cloudBody, &error),
        QStringLiteral("显示点云可编码：%1").arg(error));
  CloudPacket decodedCloud;
  check(decodeCloudPacket(cloudBody, &decodedCloud, &error),
        QStringLiteral("显示点云可解码：%1").arg(error));
  check(decodedCloud.points.size() == 2 && decodedCloud.seq == 99 &&
            decodedCloud.displayGeneration == cloud.displayGeneration &&
            decodedCloud.validForMs == cloud.validForMs,
        QStringLiteral("点云元数据和点数往返一致"));
  QByteArray badCloud = cloudBody;
  badCloud[0] = 'X';
  check(!decodeCloudPacket(badCloud, &decodedCloud, &error),
        QStringLiteral("错误魔数的点云帧被拒绝"));

  // 4. 会话状态机。记录页面交给网关的请求，再注入响应/事件。
  PerceptionController controller;
  QVector<Request> requests;
  QObject::connect(&controller, &PerceptionController::sendFramesRequested,
                   [&requests](const QVector<QByteArray>& sent, int channel) {
                     for (const QByteArray& frame : sent)
                     {
                       const QJsonDocument document = QJsonDocument::fromJson(frame);
                       if (!document.isObject())
                       {
                         continue;
                       }
                       Request request;
                       const QJsonObject content = document.object()
                                                       .value(QStringLiteral("content"))
                                                       .toObject();
                       request.method = content.value(QStringLiteral("method")).toString();
                       request.id = content.value(QStringLiteral("id")).toString();
                       request.params = content.value(QStringLiteral("params")).toObject();
                       request.channel = channel;
                       requests.append(request);
                     }
                   });
  auto takeRequest = [&requests](const QString& method) {
    for (int i = 0; i < requests.size(); ++i)
    {
      if (requests.at(i).method == method)
      {
        return requests.takeAt(i);
      }
    }
    return Request();
  };
  auto respond = [&controller](const QString& id, const QJsonObject& result) {
    controller.handleGatewayFrame(
        wrapPerceptionEnvelope(makeResponseContent(id, result)));
  };
  auto event = [&controller](const QString& type, const QJsonObject& payload) {
    QJsonObject content = payload;
    content.insert(QStringLiteral("kind"), QStringLiteral("event"));
    content.insert(QStringLiteral("protocol"), kPerceptionProtocol);
    content.insert(QStringLiteral("type"), type);
    controller.handleGatewayFrame(wrapPerceptionEnvelope(content));
  };
  controller.setGatewayConnected(true);
  QJsonObject pong;
  pong.insert(QStringLiteral("capabilities"),
              QJsonArray() << QStringLiteral("perception-console"));
  controller.setGatewayPong(pong);
  Request hello = takeRequest(QStringLiteral("hello"));
  check(!hello.id.isEmpty(), QStringLiteral("pong 声明能力后才发 hello"));
  check(hello.channel == 2, QStringLiteral("感知控制 hello 走通道 2"));
  if (!hello.id.isEmpty())
  {
    QJsonArray features;
    features << QStringLiteral("runtime-read") << QStringLiteral("runtime-write")
             << QStringLiteral("cloud-preview") << QStringLiteral("admin-session");
    QJsonObject helloResult;
    helloResult.insert(QStringLiteral("protocol"), kPerceptionProtocol);
    helloResult.insert(QStringLiteral("model_schema"), kPerceptionModelSchema);
    helloResult.insert(QStringLiteral("gateway_version"), QStringLiteral("test-gateway"));
    helloResult.insert(QStringLiteral("channel_token"), QStringLiteral("test-channel-token"));
    helloResult.insert(QStringLiteral("features"), features);
    helloResult.insert(QStringLiteral("display"), displaySettingsToJson(DisplaySettings()));
    respond(hello.id, helloResult);
  }
  check(controller.isReady(), QStringLiteral("hello 成功后才进入 Ready"));
  Request list = takeRequest(QStringLiteral("list_suites"));
  Request effective = takeRequest(QStringLiteral("get_effective"));
  Request state = takeRequest(QStringLiteral("get_state"));
  check(!list.id.isEmpty() && !effective.id.isEmpty() && !state.id.isEmpty(),
        QStringLiteral("握手后请求套件、有效配置与车辆状态"));
  check(list.channel == 2 && effective.channel == 2 && state.channel == 2,
        QStringLiteral("感知读取请求全部走通道 2"));
  SuiteInfo listed;
  listed.id = example.suite.id;
  listed.name = example.suite.name;
  listed.version = example.suite.version;
  listed.suiteKind = QStringLiteral("base");
  QJsonObject listResult;
  listResult.insert(QStringLiteral("suites"),
                    QJsonArray() << suiteInfoToJson(listed));
  listResult.insert(QStringLiteral("templates"), QJsonArray());
  respond(list.id, listResult);
  QJsonObject effectiveResult;
  effectiveResult.insert(QStringLiteral("complete"), true);
  effectiveResult.insert(QStringLiteral("config_revision"), example.configRevision);
  invalid = example;
  invalid.suite.id = QStringLiteral("1-invalid-suite");
  effectiveResult.insert(QStringLiteral("config"), configToJson(invalid));
  respond(effective.id, effectiveResult);
  check(!controller.hasCompleteEffectiveConfig() &&
            controller.effectiveReason().contains(invalid.suite.name) &&
            controller.effectiveReason().contains(invalid.suite.id),
        QStringLiteral("有效配置读取失败时，页面提示包含不可用套件的名称和 id"));

  controller.refresh();
  respond(takeRequest(QStringLiteral("list_suites")).id, listResult);
  effective = takeRequest(QStringLiteral("get_effective"));
  effectiveResult.insert(QStringLiteral("config"), configToJson(example));
  respond(effective.id, effectiveResult);
  QJsonObject gate;
  gate.insert(QStringLiteral("received"), true);
  gate.insert(QStringLiteral("idle"), true);
  gate.insert(QStringLiteral("text"), QStringLiteral("测试空闲"));
  gate.insert(QStringLiteral("valid_for_ms"), 5000);
  QJsonObject stateResult;
  stateResult.insert(QStringLiteral("gate"), gate);
  stateResult.insert(QStringLiteral("indicators"), QJsonArray());
  respond(state.id, stateResult);
  respond(takeRequest(QStringLiteral("get_state")).id, stateResult);
  check(controller.hasCompleteEffectiveConfig(), QStringLiteral("有效配置完整后才可见"));
  check(!controller.canEditRuntime(),
        QStringLiteral("车端声明管理员会话时，未解锁不能进入编辑"));
  check(!controller.requestAdminUnlock(QStringLiteral("test-password")),
        QStringLiteral("默认管理员密码为 1，其他密码在本地被拒绝"));
  check(controller.lastError().contains(QStringLiteral("管理员密码不正确")),
        QStringLiteral("本地密码错误给出明确提示"));
  check(takeRequest(QStringLiteral("admin.unlock")).id.isEmpty(),
        QStringLiteral("本地密码错误不发送 admin.unlock 请求"));
  controller.setAdminPassword(QStringLiteral("test-password"));
  check(controller.requestAdminUnlock(QStringLiteral("test-password")),
        QStringLiteral("已解锁管理员会话请求"));
  Request unlock = takeRequest(QStringLiteral("admin.unlock"));
  check(!unlock.id.isEmpty() && unlock.channel == 2,
        QStringLiteral("管理员解锁请求走通道 2"));
  check(!unlock.id.isEmpty() &&
            unlock.params.value(QStringLiteral("password")).toString() ==
                QStringLiteral("test-password"),
        QStringLiteral("解锁请求只在专用 RPC 中携带密码"));
  respond(unlock.id, QJsonObject{{QStringLiteral("editing_token"),
                                  QStringLiteral("admin-token-1")},
                                 {QStringLiteral("valid_for_ms"), 300000}});
  check(controller.isAdminUnlocked() && controller.canEditRuntime(),
        QStringLiteral("拿到服务端令牌且车辆空闲后才允许编辑"));

  check(controller.requestEditOfSuite(listed), QStringLiteral("请求打开套件编辑"));
  Request getSuite = takeRequest(QStringLiteral("get_suite"));
  QJsonObject getSuiteResult;
  getSuiteResult.insert(QStringLiteral("config"), configToJson(example));
  respond(getSuite.id, getSuiteResult);
  check(controller.mode() == ConsoleMode::Edit && controller.isDraftDirty() == false &&
            controller.activeSuite().id == example.suite.id,
        QStringLiteral("读取套件后进入运行编辑并获得基线"));
  QVector<SuiteInfo> createdSuites;
  QObject::connect(&controller, &PerceptionController::runtimeSuiteCreated, &controller,
                   [&createdSuites](const SuiteInfo& suite) { createdSuites.append(suite); });
  const QString newSuiteId = QStringLiteral("outdoor_low_speed");
  check(controller.saveDraftAsNew(newSuiteId, newSuiteId, QString(), false),
        QStringLiteral("请求车端另存为"));
  const Request saveAs = takeRequest(QStringLiteral("save_suite"));
  check(saveAs.params.value(QStringLiteral("create")).toBool(),
        QStringLiteral("另存为请求创建新套件"));
  SuiteInfo savedSuite = example.suite;
  savedSuite.id = newSuiteId;
  savedSuite.version = 2;
  respond(saveAs.id, {{QStringLiteral("accepted"), true},
                      {QStringLiteral("suite"), suiteInfoToJson(savedSuite)}});
  check(createdSuites.size() == 1 && createdSuites.front().id == newSuiteId &&
            createdSuites.front().version == 2 && controller.activeSuite().id == example.suite.id,
        QStringLiteral("注册信号使用车端实际保存的版本并保留编辑基线"));
  controller.setIntrusionDisplayEnabled(true);
  Request displayOpen = takeRequest(QStringLiteral("display.open"));
  check(!displayOpen.id.isEmpty() && displayOpen.channel == 3,
        QStringLiteral("显示会话必须从通道 3 发起，避免三连接无会话标识的歧义"));
  check(displayOpen.params.value(QStringLiteral("channel_token")).toString() ==
            QStringLiteral("test-channel-token"),
        QStringLiteral("通道 3 显示请求携带 hello 签发的通道令牌"));
  respond(displayOpen.id,
          QJsonObject{{QStringLiteral("opened"), true}});

  PerceptionConfig draft = controller.draftConfig();
  draft.directions[0].groups[0].decelBoxes[0].centerX += 0.25;
  check(controller.setDraftConfig(draft), QStringLiteral("编辑草稿被接受"));
  check(controller.isDraftDirty(), QStringLiteral("草稿变化后标记为未提交"));
  check(controller.applyDraft(), QStringLiteral("可以提交校验通过的草稿"));
  Request apply = takeRequest(QStringLiteral("apply_config"));
  check(apply.channel == 2, QStringLiteral("感知写入请求走通道 2"));
  check(apply.params.value(QStringLiteral("base_revision")).toString() ==
            example.configRevision,
        QStringLiteral("提交携带不透明字符串基线 revision"));
  check(apply.params.value(QStringLiteral("admin_token")).toString() ==
            QStringLiteral("admin-token-1"),
        QStringLiteral("写入请求携带服务端签发的管理员令牌"));
  QJsonObject accepted;
  accepted.insert(QStringLiteral("accepted"), true);
  accepted.insert(QStringLiteral("target_revision"), QStringLiteral("43"));
  // 车端三节点快照可能先于服务应答到达。提前确认必须先暂存，等服务把目标
  // revision 带回来后才能核对并完成，不能在确认事件处直接丢弃。
  event(QStringLiteral("apply_confirmation"),
        QJsonObject{{QStringLiteral("confirmed"), true},
                    {QStringLiteral("target_revision"), QStringLiteral("43")}});
  check(controller.isWaitingForApply(), QStringLiteral("提前到达的确认不会绕开服务应答"));
  respond(apply.id, accepted);
  check(!controller.isWaitingForApply() && !controller.isDraftDirty() &&
            controller.baselineConfig().configRevision == QStringLiteral("43"),
        QStringLiteral("服务应答带回同一目标后，提前到达的三节点确认完成基线更新"));
  check(!controller.isAdminUnlocked(),
        QStringLiteral("应用确认后编辑权限必须重新解锁"));

  // 视图模式/写入门控在车辆退出空闲时立刻使编辑基线失效。
  event(QStringLiteral("vehicle_gate"),
        QJsonObject{{QStringLiteral("gate"),
                     QJsonObject{{QStringLiteral("received"), true},
                                 {QStringLiteral("idle"), false},
                                 {QStringLiteral("text"), QStringLiteral("车辆执行任务中")},
                                 {QStringLiteral("valid_for_ms"), 5000}}}});
  check(controller.isDraftStale() && !controller.canEditRuntime(),
        QStringLiteral("车辆非空闲立即锁定草稿"));
  event(QStringLiteral("vehicle_gate"), QJsonObject{{QStringLiteral("gate"), gate}});
  check(controller.isDraftStale() && !controller.canApplyDraft(),
        QStringLiteral("恢复空闲不会自动解除过时基线，必须重新读取"));

  // 训练模式永远是本地路径，不发送任何运行请求。
  controller.leaveEdit();
  const int beforeTraining = requests.size();
  check(controller.startTrainingExample(), QStringLiteral("可进入离线训练"));
  draft = controller.draftConfig();
  draft.suite.description += QStringLiteral(" 本地修改");
  check(controller.setDraftConfig(draft), QStringLiteral("训练草稿可编辑"));
  check(requests.size() == beforeTraining, QStringLiteral("训练编辑不会产生运行请求"));
  check(!controller.applyDraft(), QStringLiteral("训练模式不能调用运行提交"));
  check(requests.size() == beforeTraining, QStringLiteral("被拒绝的提交也没有发出请求"));
  check(requests.size() == beforeTraining, QStringLiteral("训练没有隐式网络写"));

  // 5. 本地仓库：只写指定目录，失败不留下半写文件。
  QTemporaryDir temporary(QDir::current().filePath(QStringLiteral("perception-smoke-XXXXXX")));
  check(temporary.isValid(), QStringLiteral("临时训练目录可用"));
  if (temporary.isValid())
  {
    PerceptionLocalStore store(temporary.path());
    PerceptionConfig local = makeTrainingExample();
    local.suite.id = QStringLiteral("local_roundtrip");
    local.suite.name = QStringLiteral("本地往返");
    check(store.save(local, &error), QStringLiteral("本地训练套件可原子保存：%1").arg(error));
    QVector<SuiteInfo> localList;
    check(store.list(&localList, &error) && localList.size() == 1 &&
              localList.at(0).id == local.suite.id,
          QStringLiteral("本地列表能读回保存的套件"));
    PerceptionConfig loaded;
    check(store.load(local.suite.id, &loaded, &error) &&
              loaded.suite.name == local.suite.name &&
              loaded.configRevision == QStringLiteral("local"),
          QStringLiteral("本地套件读回一致且不会伪造成车端 revision"));
    check(!store.load(QStringLiteral("../escape"), &loaded, &error),
          QStringLiteral("本地存储拒绝路径穿越 id"));
  }

  // 5b. 同一训练套件仓库可切换到车体文件系统：读写、列表、删除均走 IRemoteFs，
  //     不触发运行配置 RPC；车体 revision 不冒充 local。
  QTemporaryDir vehicleRoot(QDir::current().filePath(QStringLiteral("perception-vehicle-XXXXXX")));
  check(vehicleRoot.isValid(), QStringLiteral("临时车体文件根目录可用"));
  if (vehicleRoot.isValid())
  {
    ant_ui::view::LocalFs vehicleFs(vehicleRoot.path());
    PerceptionLocalStore vehicleStore =
        PerceptionLocalStore::remote(&vehicleFs, QStringLiteral("perception-training"));
    PerceptionConfig vehicleConfig = makeTrainingExample();
    vehicleConfig.suite.id = QStringLiteral("vehicle_roundtrip");
    vehicleConfig.suite.name = QStringLiteral("车体往返");
    check(vehicleStore.isRemote(), QStringLiteral("车体训练仓库标记为车体来源"));
    check(vehicleStore.save(vehicleConfig, &error),
          QStringLiteral("车体训练套件可保存到车体文件系统：%1").arg(error));
    check(QFileInfo::exists(QDir(vehicleRoot.path())
                                .filePath(QStringLiteral("perception-training/vehicle_roundtrip.json"))),
          QStringLiteral("车体训练套件位于 fs_root/perception-training/<id>.json"));
    QVector<SuiteInfo> vehicleList;
    check(vehicleStore.list(&vehicleList, &error) && vehicleList.size() == 1 &&
              vehicleList.at(0).id == vehicleConfig.suite.id,
          QStringLiteral("车体训练仓库可列出刚保存的套件"));
    PerceptionConfig vehicleLoaded;
    check(vehicleStore.load(vehicleConfig.suite.id, &vehicleLoaded, &error) &&
              vehicleLoaded.suite.name == vehicleConfig.suite.name &&
              vehicleLoaded.configRevision == QStringLiteral("vehicle"),
          QStringLiteral("车体训练套件读回一致并标记车体来源"));
    check(vehicleStore.remove(vehicleConfig.suite.id, &error) &&
              !vehicleFs.exists(QStringLiteral("perception-training/vehicle_roundtrip.json")),
          QStringLiteral("车体训练套件可通过文件协议删除"));
    PerceptionLocalStore unavailable = PerceptionLocalStore::remote(nullptr);
    check(!unavailable.save(vehicleConfig, &error),
          QStringLiteral("未注入车体文件系统时拒绝写入车体训练目录"));
  }

  // 6. 服务错误响应不把等待状态误报为成功。
  PerceptionController errorController;
  QVector<Request> errorRequests;
  QObject::connect(&errorController, &PerceptionController::sendFramesRequested,
                   [&errorRequests](const QVector<QByteArray>& sent, int) {
                     for (const QByteArray& frame : sent)
                     {
                       const QJsonDocument document = QJsonDocument::fromJson(frame);
                       if (!document.isObject())
                       {
                         continue;
                       }
                       Request request;
                       const QJsonObject content =
                           document.object().value(QStringLiteral("content")).toObject();
                       request.method = content.value(QStringLiteral("method")).toString();
                       request.id = content.value(QStringLiteral("id")).toString();
                       errorRequests.append(request);
                     }
                   });
  errorController.setGatewayConnected(true);
  errorController.setGatewayPong(pong);
  errorRequests.clear();
  QJsonObject failed = makeErrorContent(QStringLiteral("missing"), QStringLiteral("not-ready"),
                                        QStringLiteral("服务暂时不可用"));
  errorController.handleGatewayFrame(wrapPerceptionEnvelope(failed));
  check(errorController.linkState() == LinkState::Handshaking,
        QStringLiteral("未知 id 的迟到错误不改变当前会话状态"));

  // 7. 原 Business 服务不在运行时，list_suites 的 service-unavailable 要降级为
  //    可读的“感知服务不可用”，且不能每个 pong 都重新 hello/list_suites 刷屏。
  PerceptionController unavailableController;
  QVector<Request> unavailableRequests;
  QString unavailableNotice;
  QObject::connect(&unavailableController, &PerceptionController::sendFramesRequested,
                   [&unavailableRequests](const QVector<QByteArray>& sent, int) {
                     for (const QByteArray& frame : sent)
                     {
                       const QJsonDocument document = QJsonDocument::fromJson(frame);
                       const QJsonObject content =
                           document.object().value(QStringLiteral("content")).toObject();
                       Request request;
                       request.method = content.value(QStringLiteral("method")).toString();
                       request.id = content.value(QStringLiteral("id")).toString();
                       unavailableRequests.append(request);
                     }
                   });
  QObject::connect(&unavailableController, &PerceptionController::notice,
                   [&unavailableNotice](const QString&, const QString& message) {
                     unavailableNotice = message;
                   });
  auto takeUnavailable = [&unavailableRequests](const QString& method) {
    for (int i = 0; i < unavailableRequests.size(); ++i)
    {
      if (unavailableRequests.at(i).method == method)
      {
        return unavailableRequests.takeAt(i);
      }
    }
    return Request();
  };
  unavailableController.setGatewayConnected(true);
  unavailableController.setGatewayPong(pong);
  Request unavailableHello = takeUnavailable(QStringLiteral("hello"));
  check(!unavailableHello.id.isEmpty(), QStringLiteral("服务不可用场景先正常发起 hello"));
  QJsonArray unavailableFeatures;
  unavailableFeatures << QStringLiteral("runtime-read") << QStringLiteral("runtime-write");
  QJsonObject unavailableHelloResult;
  unavailableHelloResult.insert(QStringLiteral("protocol"), kPerceptionProtocol);
  unavailableHelloResult.insert(QStringLiteral("model_schema"), kPerceptionModelSchema);
  unavailableHelloResult.insert(QStringLiteral("gateway_version"), QStringLiteral("test-gateway"));
  unavailableHelloResult.insert(QStringLiteral("channel_token"), QStringLiteral("test-channel-token"));
  unavailableHelloResult.insert(QStringLiteral("features"), unavailableFeatures);
  unavailableHelloResult.insert(QStringLiteral("display"), displaySettingsToJson(DisplaySettings()));
  unavailableController.handleGatewayFrame(wrapPerceptionEnvelope(
      makeResponseContent(unavailableHello.id, unavailableHelloResult)));
  Request unavailableList = takeUnavailable(QStringLiteral("list_suites"));
  check(!unavailableList.id.isEmpty(), QStringLiteral("hello 成功后读取套件列表"));
  unavailableController.handleGatewayFrame(wrapPerceptionEnvelope(makeErrorContent(
      unavailableList.id, QStringLiteral("service-unavailable"),
      QStringLiteral("服务不可用: /forklift_perception/list_profiles"))));
  check(unavailableController.linkState() == LinkState::Unsupported &&
            !unavailableController.isReady(),
        QStringLiteral("原 Business 服务不可用时链路从已连接降级，不能继续显示已连接"));
  check(unavailableController.linkDetail().contains(QStringLiteral("车体感知服务当前不可用")) &&
            unavailableNotice.contains(QStringLiteral("车体感知服务当前不可用")),
        QStringLiteral("服务不可用转换成可读提示，而不是只显示裸服务名和错误码"));
  check(!unavailableNotice.contains(QStringLiteral("service-unavailable")),
        QStringLiteral("降级提示不把内部错误码当成用户文案"));
  const int requestsAfterFailure = unavailableRequests.size();
  unavailableController.setGatewayPong(pong);
  check(unavailableRequests.size() == requestsAfterFailure &&
            unavailableController.linkState() == LinkState::Unsupported,
        QStringLiteral("服务不可用后不会因每个 pong 立即重新握手"));
  unavailableController.refresh();
  check(unavailableController.linkState() == LinkState::Handshaking &&
            !takeUnavailable(QStringLiteral("hello")).id.isEmpty(),
        QStringLiteral("手动刷新可在服务不可用后重新发起握手"));

  // 8. 旧网关兼容：通道 2 的 hello 被 wrong-channel 明确拒绝后，本会话改从
  //    通道 1 重新 hello，后续控制请求沿用通道 1。
  PerceptionController legacyController;
  QVector<Request> legacyRequests;
  QObject::connect(&legacyController, &PerceptionController::sendFramesRequested,
                   [&legacyRequests](const QVector<QByteArray>& sent, int channel) {
                     for (const QByteArray& frame : sent)
                     {
                       const QJsonDocument document = QJsonDocument::fromJson(frame);
                       if (!document.isObject())
                       {
                         continue;
                       }
                       Request request;
                       const QJsonObject content =
                           document.object().value(QStringLiteral("content")).toObject();
                       request.method = content.value(QStringLiteral("method")).toString();
                       request.id = content.value(QStringLiteral("id")).toString();
                       request.channel = channel;
                       legacyRequests.append(request);
                     }
                   });
  auto takeLegacyRequest = [&legacyRequests](const QString& method) {
    for (int i = 0; i < legacyRequests.size(); ++i)
    {
      if (legacyRequests.at(i).method == method)
      {
        return legacyRequests.takeAt(i);
      }
    }
    return Request();
  };
  legacyController.setGatewayConnected(true);
  legacyController.setGatewayPong(pong);
  Request legacyHello2 = takeLegacyRequest(QStringLiteral("hello"));
  check(!legacyHello2.id.isEmpty() && legacyHello2.channel == 2,
        QStringLiteral("旧网关兼容前仍优先尝试通道 2 的 hello"));
  legacyController.handleGatewayFrame(wrapPerceptionEnvelope(makeErrorContent(
      legacyHello2.id, QStringLiteral("wrong-channel"),
      QStringLiteral("hello 只能通过通道 1 发送"))));
  Request legacyHello1 = takeLegacyRequest(QStringLiteral("hello"));
  check(!legacyHello1.id.isEmpty() && legacyHello1.channel == 1 &&
            legacyHello1.id != legacyHello2.id,
        QStringLiteral("旧网关拒绝通道 2 后自动改走通道 1 重新 hello"));
  legacyController.handleGatewayFrame(wrapPerceptionEnvelope(
      makeResponseContent(legacyHello1.id, unavailableHelloResult)));
  check(legacyController.isReady(),
        QStringLiteral("通道 1 兼容 hello 成功后进入 Ready"));
  Request legacyList = takeLegacyRequest(QStringLiteral("list_suites"));
  Request legacyEffective = takeLegacyRequest(QStringLiteral("get_effective"));
  Request legacyState = takeLegacyRequest(QStringLiteral("get_state"));
  check(!legacyList.id.isEmpty() && legacyList.channel == 1 &&
            legacyEffective.channel == 1 && legacyState.channel == 1,
        QStringLiteral("旧网关会话的后续感知控制请求沿用通道 1"));

  PerceptionController missingController;
  missingController.setGatewayConnected(true);
  QJsonObject noCapabilityPong;
  noCapabilityPong.insert(QStringLiteral("capabilities"), QJsonArray());
  missingController.setGatewayPong(noCapabilityPong);
  check(!missingController.isReady() &&
            missingController.linkDetail().contains(QStringLiteral("车体感知服务未运行")),
        QStringLiteral("网关未宣告能力时说明感知服务未运行，而不是停在等待文案"));

  std::printf("\nperception_contract_smoke: %s\n",
              g_failures == 0 ? "PASS" : "FAIL");
  return g_failures == 0 ? 0 : 1;
}
