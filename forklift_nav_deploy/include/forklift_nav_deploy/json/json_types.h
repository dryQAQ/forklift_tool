#ifndef FORKLIFT_NAV_DEPLOY_JSON_TYPES_H
#define FORKLIFT_NAV_DEPLOY_JSON_TYPES_H

#include <QJsonObject>
#include <QMap>
#include <QString>
#include <QStringList>
#include <QUuid>
#include <QVector>

namespace forklift_nav {
namespace jsonv2 {

enum class DiagnosticSeverity { Warning, Error };

struct Diagnostic {
    DiagnosticSeverity severity = DiagnosticSeverity::Error;
    QString file;
    QString path;
    QString message;
};

// 只用于六文件 I/O、协议校验和未知字段往返，不作为编辑期权威状态。
struct JsonBundle {
    QMap<QString, QJsonObject> roots;
    QVector<QUuid> bindingRowIds;
    QStringList missingFiles;

    bool operator==(const JsonBundle& other) const {
        return roots == other.roots && missingFiles == other.missingFiles;
    }
    bool operator!=(const JsonBundle& other) const { return !(*this == other); }
};

}  // namespace jsonv2
}  // namespace forklift_nav

#endif
