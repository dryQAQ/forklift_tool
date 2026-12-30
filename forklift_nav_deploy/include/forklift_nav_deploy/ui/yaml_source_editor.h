#ifndef FORKLIFT_NAV_DEPLOY_YAML_SOURCE_EDITOR_H
#define FORKLIFT_NAV_DEPLOY_YAML_SOURCE_EDITOR_H

#include <QByteArray>
#include <QString>
#include <yaml-cpp/yaml.h>

namespace forklift_nav {

bool editYamlSource(const QByteArray& source, const YAML::Node& target,
                    QByteArray* result, QString* error);

}  // namespace forklift_nav

#endif
