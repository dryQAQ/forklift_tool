#include <yaml-cpp/yaml.h>
#include <cstdio>
int main() {
  for (int variant = 0; variant < 4; ++variant) {
    YAML::Node root = YAML::Load(
        "multiline:\n"
        "  main: {enabled: true, fusion_enabled: true}\n"
        "  top: {enabled: true, fusion_enabled: true}\n"
        "single_line: {left: {enabled: true, fusion_enabled: true}, right: {enabled: true}}\n");
    YAML::Node multiline = root["multiline"];
    YAML::Node single = root["single_line"];
    if (variant >= 1) {
      YAML::Node candidate = multiline["main"];
      YAML::Node t = candidate;
      t["enabled"] = false;
      t["fusion_enabled"] = false;
    }
    if (variant >= 2) {
      const YAML::Node cm = multiline;
      YAML::Node zombie = cm["left"];
      (void)zombie.IsDefined();
    }
    if (variant >= 3) {
      const YAML::Node cs = single;
      YAML::Node candidate = cs["left"];
      YAML::Node t;
      t = candidate;
      t["enabled"] = true;
      t["fusion_enabled"] = false;
    }
    std::printf("variant %d: main.enabled=%d left.enabled=%d left.fusion=%d\n", variant,
      root["multiline"]["main"]["enabled"].as<bool>() ? 1 : 0,
      root["single_line"]["left"]["enabled"].as<bool>() ? 1 : 0,
      root["single_line"]["left"]["fusion_enabled"].as<bool>() ? 1 : 0);
  }
  return 0;
}
