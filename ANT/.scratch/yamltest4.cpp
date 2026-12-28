#include <yaml-cpp/yaml.h>
#include <cstdio>
int main() {
  for (int variant = 0; variant < 6; ++variant) {
    YAML::Node root = YAML::Load("single_line: {left: {enabled: true, fusion_enabled: true}}\n");
    YAML::Node single = root["single_line"];
    YAML::Node candidate = single["left"];
    YAML::Node t = candidate;
    if (variant == 0) { t["enabled"] = true; t["fusion_enabled"] = false; }
    if (variant == 1) { t["fusion_enabled"] = false; t["enabled"] = true; }
    if (variant == 2) { t["enabled"] = false; t["fusion_enabled"] = false; }
    if (variant == 3) { candidate["enabled"] = true; candidate["fusion_enabled"] = false; }
    if (variant == 4) { t["enabled"] = true; candidate["fusion_enabled"] = false; }
    if (variant == 5) { t["enabled"] = true; YAML::Node again = single["left"]; again["fusion_enabled"] = false; }
    std::printf("variant %d: enabled=%d fusion=%d\n", variant,
      root["single_line"]["left"]["enabled"].as<bool>() ? 1 : 0,
      root["single_line"]["left"]["fusion_enabled"].as<bool>() ? 1 : 0);
  }
  return 0;
}
