#include "forklift_nav_deploy/bus/msg_definition.h"

#include <algorithm>
#include <cctype>
#include <sstream>

namespace forklift_nav {
namespace bus {
namespace {

const char* const kBuiltins[] = {
    "bool", "int8", "uint8", "int16", "uint16", "int32", "uint32",
    "int64", "uint64", "float32", "float64", "string", "time", "duration",
    "byte", "char", "wstring"};

std::string trim(const std::string& text) {
  const auto begin = text.find_first_not_of(" \t\r\n");
  if (begin == std::string::npos) return {};
  const auto end = text.find_last_not_of(" \t\r\n");
  return text.substr(begin, end - begin + 1);
}

bool isSeparator(const std::string& line) {
  const std::string trimmed = trim(line);
  if (trimmed.size() < 8) return false;
  return std::all_of(trimmed.begin(), trimmed.end(),
                     [](char c) { return c == '='; });
}

/** @brief 去掉行内注释；定义文本中的 # 只会出现在注释位置。 */
std::string stripComment(const std::string& line) {
  const auto hash = line.find('#');
  return hash == std::string::npos ? line : line.substr(0, hash);
}

std::string packageOf(const std::string& type) {
  const auto slash = type.find('/');
  return slash == std::string::npos ? std::string() : type.substr(0, slash);
}

bool parseFieldLine(const std::string& line, const std::string& package,
                    MsgField* field) {
  std::istringstream stream(line);
  std::string typeToken;
  std::string nameToken;
  if (!(stream >> typeToken >> nameToken)) return false;

  // 常量行（NAME=value）没有独立 name token，直接跳过。
  if (typeToken.find('=') != std::string::npos || nameToken.find('=') != std::string::npos) {
    return false;
  }

  bool isArray = false;
  int arrayLength = -1;
  const auto bracket = typeToken.find('[');
  if (bracket != std::string::npos) {
    isArray = true;
    const auto close = typeToken.find(']', bracket);
    if (close == std::string::npos) return false;
    const std::string inside = typeToken.substr(bracket + 1, close - bracket - 1);
    if (!inside.empty()) {
      try {
        arrayLength = std::stoi(inside);
      } catch (const std::exception&) {
        return false;
      }
      if (arrayLength < 0) return false;
    }
    typeToken = typeToken.substr(0, bracket);
  }

  if (typeToken == "Header") {
    typeToken = "std_msgs/Header";
  } else if (typeToken.find('/') == std::string::npos && !isBuiltinType(typeToken)) {
    if (package.empty()) return false;
    typeToken = package + "/" + typeToken;
  }

  field->type = typeToken;
  field->name = nameToken;
  field->isArray = isArray;
  field->arrayLength = arrayLength;
  return true;
}

}  // namespace

bool isBuiltinType(const std::string& type) {
  for (const char* builtin : kBuiltins) {
    if (type == builtin) return true;
  }
  return false;
}

bool MsgDefinition::parse(const std::string& text, const std::string& rootType,
                          MsgDefinition* out, std::string* error) {
  if (out == nullptr) return false;
  out->types_.clear();

  std::string currentType = rootType;
  std::string currentPackage = packageOf(rootType);
  std::vector<MsgField> currentFields;

  auto flush = [&]() {
    if (!currentType.empty()) out->types_[currentType] = currentFields;
    currentFields.clear();
  };

  std::istringstream stream(text);
  std::string rawLine;
  while (std::getline(stream, rawLine)) {
    if (isSeparator(rawLine)) {
      flush();
      currentType.clear();
      currentPackage.clear();
      continue;
    }
    const std::string line = trim(stripComment(rawLine));
    if (line.empty()) continue;

    if (line.rfind("MSG:", 0) == 0) {
      const std::string declared = trim(line.substr(4));
      if (declared.empty()) {
        if (error) *error = "MSG: 行缺少类型名";
        return false;
      }
      currentType = declared;
      currentPackage = packageOf(declared);
      continue;
    }

    // 常量行（NAME=value）不参与序列化，直接跳过。
    if (line.find('=') != std::string::npos) continue;

    MsgField field;
    if (!parseFieldLine(line, currentPackage, &field)) {
      // 这里若静默跳过，字段布局就会与字节流错位，后续字段全部解错，
      // 因此必须让解析失败，而不是“尽力而为”。
      if (error) *error = "无法解析字段定义：" + line;
      return false;
    }
    currentFields.push_back(std::move(field));
  }
  flush();

  if (out->types_.find(rootType) == out->types_.end()) {
    if (error) *error = "定义文本中不存在根类型 " + rootType;
    return false;
  }
  return true;
}

const std::vector<MsgField>* MsgDefinition::fieldsOf(const std::string& type) const {
  const auto it = types_.find(type);
  return it == types_.end() ? nullptr : &it->second;
}

bool MsgDefinition::contains(const std::string& type) const {
  return types_.find(type) != types_.end();
}

}  // namespace bus
}  // namespace forklift_nav
