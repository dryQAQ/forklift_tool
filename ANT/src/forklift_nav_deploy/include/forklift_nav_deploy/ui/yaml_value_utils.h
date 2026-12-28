#ifndef FORKLIFT_NAV_DEPLOY_YAML_VALUE_UTILS_H
#define FORKLIFT_NAV_DEPLOY_YAML_VALUE_UTILS_H

#include <yaml-cpp/yaml.h>

namespace forklift_nav {

enum class YamlConfigKind { Raw, SignalOutputs, StateConstraints };

bool yamlValuesEqual(const YAML::Node& left, const YAML::Node& right,
                     YamlConfigKind kind = YamlConfigKind::Raw) noexcept;
YAML::Node preserveUnchangedYamlScalars(const YAML::Node& original, const YAML::Node& edited,
                                       YamlConfigKind kind);

}  // namespace forklift_nav

#endif
