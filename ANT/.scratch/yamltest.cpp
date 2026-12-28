#include <yaml-cpp/yaml.h>
#include <cstdio>
int main() {
  YAML::Node root = YAML::Load("single_line: {left: {enabled: true, fusion_enabled: true}, right: {enabled: true}}\n");
  YAML::Node single = root["single_line"];
  YAML::Node target;
  YAML::Node candidate = single["left"];
  target = candidate;
  target["fusion_enabled"] = false;
  std::printf("after target assign: %d\n", root["single_line"]["left"]["fusion_enabled"].as<bool>() ? 1 : 0);
  single["left"]["fusion_enabled"] = false;
  std::printf("after direct assign: %d\n", root["single_line"]["left"]["fusion_enabled"].as<bool>() ? 1 : 0);
  YAML::Node empty;
  std::printf("default bool=%d valid=%d\n", empty ? 1 : 0, empty.IsDefined() ? 1 : 0);
  YAML::Node root2 = YAML::Load("multiline: {main: {enabled: true}}\n");
  YAML::Node candidate2 = root2["multiline"]["main"];
  YAML::Node target2;
  target2 = candidate2;
  target2["enabled"] = false;
  std::printf("block/flow map: %d\n", root2["multiline"]["main"]["enabled"].as<bool>() ? 1 : 0);
  return 0;
}
