#pragma once

#include <QString>
#include <yaml-cpp/yaml.h>

namespace forklift_nav {

bool validateSignalOutputs(const YAML::Node& signal, QString* error);
bool validateSignalConfiguration(const YAML::Node& signal, const YAML::Node& constraints,
                                 QString* error);

}  // namespace forklift_nav
