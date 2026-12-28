#include <yaml-cpp/yaml.h>
#include <cstdio>
#include <string>
int main() {
  YAML::Node root = YAML::Load(
      "multiline:\n"
      "  main: {enabled: true, fusion_enabled: true}\n"
      "  top: {enabled: true, fusion_enabled: true}\n"
      "single_line: {left: {enabled: true, fusion_enabled: true}, right: {enabled: true}}\n");
  YAML::Node multiline = root["multiline"];
  YAML::Node single = root["single_line"];
  for (const char *id : {"main", "top", "left", "right"}) {
    std::string key(id);
    YAML::Node target;
    if (multiline && multiline.IsMap()) {
      const YAML::Node cm = multiline;
      const YAML::Node candidate = cm[key];
      std::printf("%s in multiline: %d map=%d\n", id, candidate ? 1 : 0, candidate ? (candidate.IsMap() ? 1 : 0) : -1);
      if (candidate && candidate.IsMap()) target = candidate;
    }
    if (!target && single && single.IsMap()) {
      const YAML::Node cs = single;
      const YAML::Node candidate = cs[key];
      std::printf("%s in single: %d map=%d\n", id, candidate ? 1 : 0, candidate ? (candidate.IsMap() ? 1 : 0) : -1);
      if (candidate && candidate.IsMap()) target = candidate;
    }
    std::printf("%s target? %d\n", id, target ? 1 : 0);
    if (target) {
      target["fusion_enabled"] = false;
      std::printf("after set %s: target=%d single.left=%d root.left=%d\n", id,
                  target["fusion_enabled"].as<bool>() ? 1 : 0,
                  single["left"]["fusion_enabled"].as<bool>() ? 1 : 0,
                  root["single_line"]["left"]["fusion_enabled"].as<bool>() ? 1 : 0);
    }
  }
  std::printf("left fusion: %d\n", root["single_line"]["left"]["fusion_enabled"].as<bool>() ? 1 : 0);
  YAML::Emitter e;
  e << root;
  std::printf("%s\n", e.c_str());
  return 0;
}
