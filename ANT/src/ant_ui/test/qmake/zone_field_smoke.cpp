// 临时验证程序：node_group / polygon 字段、polygon 节点排序及名称/子类型校验。
#include "forklift_nav_deploy/json/json_map_service.h"
#include "forklift_nav_deploy/json/json_map_workspace.h"

#include <QCoreApplication>
#include <QJsonObject>
#include <QStringList>
#include <QTemporaryDir>

#include <cstdio>

using namespace forklift_nav::jsonv2;

namespace {
int g_failures = 0;

void check(bool ok, const char* what)
{
    if (!ok) {
        ++g_failures;
        std::printf("FAIL %s\n", what);
    }
}

void checkEq(const QString& actual, const QString& expected, const char* what)
{
    if (actual != expected) {
        ++g_failures;
        std::printf("FAIL %s: actual=[%s] expected=[%s]\n", what,
                    actual.toUtf8().constData(), expected.toUtf8().constData());
    }
}

int nameErrorCount(const QVector<Diagnostic>& diagnostics, const QString& message)
{
    int count = 0;
    for (const Diagnostic& d : diagnostics) {
        if (d.severity == DiagnosticSeverity::Error && d.file == QStringLiteral("zones.json") &&
            d.path.endsWith(QStringLiteral("/name")) && d.message == message) {
            ++count;
        }
    }
    return count;
}
}  // namespace

int main(int argc, char** argv)
{
    QCoreApplication app(argc, argv);
    JsonMapWorkspace workspace;
    workspace.newDocument();
    JsonMapService service(&workspace);

    // 位置刻意不按极角输入：D / B / E / A / C / F。
    QVector<JsonPoint> positions;
    const auto at = [](double x, double y) {
        JsonPoint p;
        p.x = x;
        p.y = y;
        return p;
    };
    positions << at(0, -1) << at(0, 1) << at(2, 0) << at(1, 0) << at(-1, 0) << at(-2, 0);
    QStringList ids;
    check(service.addNodes(1, positions, {}, &ids), "addNodes");
    check(ids.size() == 6, "addNodes id count");
    if (ids.size() != 6) return 1;
    const QString d = ids.at(0), b = ids.at(1), e = ids.at(2), a = ids.at(3),
                  c = ids.at(4), f = ids.at(5);

    // polygon：乱序输入 → 按质心极角排序（同角度按距离，再按 ID）。
    const QStringList polygonInput{d, b, e, a, c, f};
    QString polygonZoneId;
    check(service.createZoneWithNodes(QStringLiteral("多边形区"), QStringLiteral("GENERIC"),
                                      {QStringLiteral("DEADLOCK_AVOID")}, polygonInput,
                                      QStringLiteral("polygon"), &polygonZoneId),
          "create polygon zone with DEADLOCK_AVOID");
    check(service.document().zones.size() == 1, "one zone after polygon create");
    if (service.document().zones.size() != 1) return 1;
    const JsonZone polygonZone = service.document().zones.first();
    check(polygonZone.id == polygonZoneId, "created id");
    check(polygonZone.subTypes == QStringList{QStringLiteral("DEADLOCK_AVOID")},
          "DEADLOCK_AVOID subtype persisted");
    check(polygonZone.members.size() == 1, "polygon member count");
    if (polygonZone.members.size() != 1) return 1;
    checkEq(polygonZone.members.first().type, QStringLiteral("polygon"), "member type polygon");
    const QStringList expectedOrder{a, e, b, c, f, d};
    check(polygonZone.members.first().nodes == expectedOrder, "polygon nodes sorted by angle");

    // 同角度同距离时按 ID 升序：把 G 与 A 放在同一位置，ID 大者在后。
    QStringList tieIds;
    check(service.addNodes(1, QVector<JsonPoint>{at(1, 0)}, {}, &tieIds), "add tie node");
    if (!tieIds.isEmpty()) {
        const QString g = tieIds.first();
        QString tieZoneId;
        check(service.createZoneWithNodes(QStringLiteral("同角同距"), QStringLiteral("GENERIC"), {},
                                          QStringList{d, g, a}, QStringLiteral("polygon"),
                                          &tieZoneId),
              "polygon same-angle-same-distance accepted");
        for (const JsonZone& zone : service.document().zones) {
            if (zone.id != tieZoneId) continue;
            check(zone.members.first().nodes.size() == 3, "tie polygon node count");
            check(zone.members.first().nodes.indexOf(a) < zone.members.first().nodes.indexOf(g),
                  "same angle+distance tie broken by id");
            break;
        }
    }

    // polygon 至少 3 个有效节点（去重后）；非法成员类型拒绝。
    const int zonesBeforeInvalid = service.document().zones.size();
    check(!service.createZoneWithNodes(QStringLiteral("两点多边形"), QStringLiteral("GENERIC"), {},
                                       QStringList{a, b}, QStringLiteral("polygon")),
          "polygon with 2 nodes rejected");
    check(!service.createZoneWithNodes(QStringLiteral("重复两点"), QStringLiteral("GENERIC"), {},
                                       QStringList{a, a, b}, QStringLiteral("polygon")),
          "polygon with 2 unique nodes rejected");
    check(!service.createZoneWithNodes(QStringLiteral("坏成员类型"), QStringLiteral("GENERIC"), {},
                                       QStringList{a, b, c}, QStringLiteral("polyline")),
          "invalid member type rejected");
    check(service.document().zones.size() == zonesBeforeInvalid,
          "rejected creates do not change document");

    // 3 个去重后有效节点即可：重复 ID 被去重。
    QString dedupZoneId;
    check(service.createZoneWithNodes(QStringLiteral("去重三边形"), QStringLiteral("GENERIC"), {},
                                      QStringList{a, b, c, a, c}, QStringLiteral("polygon"),
                                      &dedupZoneId),
          "polygon with 3 unique nodes accepted");
    for (const JsonZone& zone : service.document().zones) {
        if (zone.id == dedupZoneId) {
            check(zone.members.first().nodes.size() == 3, "polygon dedup node count");
            check(zone.members.first().type == QStringLiteral("polygon"), "dedup member type");
        }
    }

    // node_group：默认重载与旧重载都写 node_group；WORKSPACE + WORKSPACE 子类型可创建。
    QString groupZoneId;
    check(service.createZoneWithNodes(QStringLiteral("工作区"), QStringLiteral("WORKSPACE"),
                                      {QStringLiteral("WORKSPACE")}, QStringList{a, b},
                                      &groupZoneId),
          "WORKSPACE/WORKSPACE node_group create");
    for (const JsonZone& zone : service.document().zones) {
        if (zone.id == groupZoneId) {
            checkEq(zone.members.first().type, QStringLiteral("node_group"), "default member type");
            check(zone.subTypes == QStringList{QStringLiteral("WORKSPACE")}, "WORKSPACE subtype");
        }
    }
    QString stagingZoneId;
    check(service.createZoneWithNodes(QStringLiteral("暂存区"), QStringLiteral("WORKSPACE"),
                                      {QStringLiteral("STAGING")}, QStringList{a, b, c},
                                      QStringLiteral("node_group"), &stagingZoneId),
          "WORKSPACE/STAGING create");

    // 验证实际写入 zones.json 的类型和子类型，使用新的工作区排除内存状态影响。
    QTemporaryDir directory;
    QString error;
    JsonMapWorkspace reopened;
    if (!directory.isValid() || !workspace.saveAs(directory.path(), &error) ||
        !reopened.loadDirectory(directory.path(), &error)) {
        std::printf("FAIL zone round trip: %s\n", error.toUtf8().constData());
        return 1;
    }
    check(!reopened.hasErrors(), "reopened zone map passes validation");
    auto checkZone = [&reopened](const QString& id, const QString& type, const QString& subType) {
        for (const auto& zone : reopened.document().zones) {
            if (zone.id != id) continue;
            checkEq(zone.type, type, "reopened zone type");
            check(zone.subTypes == QStringList{subType}, "reopened zone subtype");
            return;
        }
        check(false, "zone missing after reopen");
    };
    checkZone(polygonZoneId, QStringLiteral("GENERIC"), QStringLiteral("DEADLOCK_AVOID"));
    checkZone(groupZoneId, QStringLiteral("WORKSPACE"), QStringLiteral("WORKSPACE"));
    checkZone(stagingZoneId, QStringLiteral("WORKSPACE"), QStringLiteral("STAGING"));
    QString legacyZoneId;
    check(service.createZoneWithNodes(QStringLiteral("旧重载"), QStringLiteral("STORAGE"),
                                      QStringList{a}, &legacyZoneId),
          "legacy overload create");
    for (const JsonZone& zone : service.document().zones) {
        if (zone.id == legacyZoneId) {
            checkEq(zone.members.first().type, QStringLiteral("node_group"),
                    "legacy overload member type");
        }
    }

    // 名称唯一（去除首尾空白比较）。
    const int zonesBeforeDuplicate = service.document().zones.size();
    check(!service.createZoneWithNodes(QStringLiteral("  多边形区  "), QStringLiteral("GENERIC"), {},
                                       QStringList{a, b, c}, QStringLiteral("node_group")),
          "duplicate trimmed name rejected");
    check(!service.createZoneWithNodes(QStringLiteral("   "), QStringLiteral("GENERIC"), {},
                                       QStringList{a}, QStringLiteral("node_group")),
          "whitespace name rejected");
    check(service.document().zones.size() == zonesBeforeDuplicate,
          "duplicate/blank name creates do not change document");

    // 校验器：重复名称（trim 后比较）与空名称错误。
    JsonMapDocument doc = service.document();
    const QString firstName = doc.zones.at(0).name;
    doc.zones[1].name = QStringLiteral("  ") + firstName + QStringLiteral("  ");
    QVector<Diagnostic> diagnostics = JsonMapValidator::validate(JsonMapCodec::encode(doc));
    check(nameErrorCount(diagnostics, QStringLiteral("区域名称不能重复")) >= 1,
          "validator reports duplicate zone name");
    doc = service.document();
    doc.zones[0].name = QStringLiteral("   ");
    diagnostics = JsonMapValidator::validate(JsonMapCodec::encode(doc));
    check(nameErrorCount(diagnostics, QStringLiteral("区域名称不能为空")) >= 1,
          "validator reports empty zone name");
    diagnostics = JsonMapValidator::validate(JsonMapCodec::encode(service.document()));
    check(nameErrorCount(diagnostics, QStringLiteral("区域名称不能为空")) == 0 &&
              nameErrorCount(diagnostics, QStringLiteral("区域名称不能重复")) == 0,
          "valid zone names produce no name errors");

    // polygon 节点去重后不足 3 个时校验器也报错。
    doc = service.document();
    for (JsonZone& zone : doc.zones) {
        if (zone.id != dedupZoneId || zone.members.isEmpty()) continue;
        zone.members[0].nodes = QStringList{a, a, b};
    }
    diagnostics = JsonMapValidator::validate(JsonMapCodec::encode(doc));
    int polygonErrors = 0;
    for (const Diagnostic& d : diagnostics) {
        if (d.severity == DiagnosticSeverity::Error && d.path.endsWith(QStringLiteral("/nodes")) &&
            d.message == QStringLiteral("多边形至少三个节点")) {
            ++polygonErrors;
        }
    }
    check(polygonErrors >= 1, "validator rejects polygon with <3 unique nodes");

    if (g_failures) {
        std::printf("zone_field_smoke: %d failure(s)\n", g_failures);
        return 1;
    }
    std::printf("zone_field_smoke: OK\n");
    return 0;
}
