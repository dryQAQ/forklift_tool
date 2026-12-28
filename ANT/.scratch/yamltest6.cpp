#include <yaml-cpp/yaml.h>
#include <cstdio>
#include <string>
int main() {
  for (int variant = 0; variant < 5; ++variant) {
    YAML::Node root = YAML::Load("single_line: {left: {enabled: true, fusion_enabled: true}, right: {enabled: true}}\n");
    YAML::Node single = root["single_line"];
    std::string key = "left";
    YAML::Node target;
    if (variant == 1) { bool b = (bool)target; (void)b; }
    if (variant == 2) { bool b = !target; (void)b; }
    if (variant == 0) { YAML::Node candidate = single[key]; target = candidate; }
    if (variant == 1 || variant == 2) { YAML::Node candidate = single[key]; target = candidate; }
    if (variant == 3) { const YAML::Node cs = single; const YAML::Node candidate = cs[key]; if (candidate && candidate.IsMap()) target = candidate; }
    if (variant == 4) { const YAML::Node cs = single; YAML::Node candidate = cs[key]; target = candidate; }
    target["fusion_enabled"] = false;
    std::printf("variant %d: single.left.fusion=%d\n", variant,
      root["single_line"]["left"]["fusion_enabled"].as<bool>() ? 1 : 0);
  }
  return 0;
}
