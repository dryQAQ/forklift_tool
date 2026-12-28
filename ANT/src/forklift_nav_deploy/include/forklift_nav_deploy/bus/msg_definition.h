/**
 * @file msg_definition.h
 * @brief 解析 ROS .msg 定义文本（含依赖块），供通用解码使用
 */
#ifndef FORKLIFT_NAV_DEPLOY_BUS_MSG_DEFINITION_H
#define FORKLIFT_NAV_DEPLOY_BUS_MSG_DEFINITION_H

#include <string>
#include <unordered_map>
#include <vector>

namespace forklift_nav {
namespace bus {

struct MsgField {
  std::string type;          // 已解析为 "pkg/Type" 或内建类型
  std::string name;
  bool isArray{false};
  int arrayLength{-1};       // -1 表示变长数组
};

class MsgDefinition {
 public:
  /**
   * @brief 解析 ShapeShifter 提供的拼接定义文本。
   * @param text 形如 "float64 x\n==...==\nMSG: geometry_msgs/Point\n..."
   * @param rootType 根消息类型（"pkg/Type"）
   */
  static bool parse(const std::string& text, const std::string& rootType,
                    MsgDefinition* out, std::string* error);

  const std::vector<MsgField>* fieldsOf(const std::string& type) const;
  bool contains(const std::string& type) const;
  std::size_t typeCount() const { return types_.size(); }

 private:
  std::unordered_map<std::string, std::vector<MsgField>> types_;
};

/** @brief 是否为 ROS 内建基础类型。 */
bool isBuiltinType(const std::string& type);

}  // namespace bus
}  // namespace forklift_nav

#endif  // FORKLIFT_NAV_DEPLOY_BUS_MSG_DEFINITION_H
