#include "forklift_nav_deploy/bus/generic_decoder.h"

#include <QJsonArray>
#include <QJsonValue>
#include <QString>

#include <cstdint>
#include <cstring>
#include <vector>

namespace forklift_nav {
namespace bus {
namespace {

constexpr std::size_t kMaxArrayElements = 1000000;
constexpr std::size_t kMaxStringBytes = 16u * 1024u * 1024u;
constexpr int kMaxDepth = 32;

class Cursor {
 public:
  Cursor(const char* data, std::size_t size) : data_(data), size_(size) {}

  bool read(void* target, std::size_t bytes) {
    if (offset_ + bytes > size_) return false;
    std::memcpy(target, data_ + offset_, bytes);
    offset_ += bytes;
    return true;
  }

  template <typename T>
  bool readNumber(T* value) {
    return read(value, sizeof(T));
  }

  bool readBool(bool* value) {
    std::uint8_t raw = 0;
    if (!read(&raw, 1)) return false;
    *value = raw != 0;
    return true;
  }

  std::size_t remaining() const { return size_ - offset_; }
  std::size_t offset() const { return offset_; }
  void skip(std::size_t bytes) { offset_ += bytes; }

 private:
  const char* data_;
  std::size_t size_;
  std::size_t offset_{0};
};

std::size_t builtinSize(const std::string& type) {
  if (type == "bool" || type == "int8" || type == "uint8" || type == "byte" ||
      type == "char") {
    return 1;
  }
  if (type == "int16" || type == "uint16") return 2;
  if (type == "int32" || type == "uint32" || type == "float32") return 4;
  if (type == "int64" || type == "uint64" || type == "float64") return 8;
  if (type == "time" || type == "duration") return 8;
  return 0;  // string / 复合类型
}

bool decodeBuiltin(const std::string& type, Cursor* cursor, QJsonValue* out,
                   std::string* error) {
  if (type == "bool") {
    bool value = false;
    if (!cursor->readBool(&value)) return false;
    *out = value;
    return true;
  }
  if (type == "int8") {
    std::int8_t value = 0;
    if (!cursor->readNumber(&value)) return false;
    *out = static_cast<int>(value);
    return true;
  }
  if (type == "uint8" || type == "byte" || type == "char") {
    std::uint8_t value = 0;
    if (!cursor->readNumber(&value)) return false;
    *out = static_cast<int>(value);
    return true;
  }
  if (type == "int16") {
    std::int16_t value = 0;
    if (!cursor->readNumber(&value)) return false;
    *out = static_cast<int>(value);
    return true;
  }
  if (type == "uint16") {
    std::uint16_t value = 0;
    if (!cursor->readNumber(&value)) return false;
    *out = static_cast<int>(value);
    return true;
  }
  if (type == "int32") {
    std::int32_t value = 0;
    if (!cursor->readNumber(&value)) return false;
    *out = static_cast<double>(value);
    return true;
  }
  if (type == "uint32") {
    std::uint32_t value = 0;
    if (!cursor->readNumber(&value)) return false;
    *out = static_cast<double>(value);
    return true;
  }
  if (type == "int64") {
    std::int64_t value = 0;
    if (!cursor->readNumber(&value)) return false;
    // 超出 JSON 安全整数范围时降级为字符串，避免精度丢失。
    if (value > 9007199254740991LL || value < -9007199254740991LL) {
      *out = QString::number(static_cast<qlonglong>(value));
    } else {
      *out = static_cast<double>(value);
    }
    return true;
  }
  if (type == "uint64") {
    std::uint64_t value = 0;
    if (!cursor->readNumber(&value)) return false;
    if (value > 9007199254740991ULL) {
      *out = QString::number(static_cast<qulonglong>(value));
    } else {
      *out = static_cast<double>(value);
    }
    return true;
  }
  if (type == "float32") {
    float value = 0;
    if (!cursor->readNumber(&value)) return false;
    *out = static_cast<double>(value);
    return true;
  }
  if (type == "float64") {
    double value = 0;
    if (!cursor->readNumber(&value)) return false;
    *out = value;
    return true;
  }
  if (type == "time" || type == "duration") {
    std::uint32_t sec = 0;
    std::uint32_t nsec = 0;
    if (!cursor->readNumber(&sec) || !cursor->readNumber(&nsec)) return false;
    QJsonObject object;
    object.insert(QStringLiteral("sec"), static_cast<double>(sec));
    object.insert(QStringLiteral("nsec"), static_cast<double>(nsec));
    *out = object;
    return true;
  }
  if (type == "string" || type == "wstring") {
    std::uint32_t length = 0;
    if (!cursor->readNumber(&length)) return false;
    if (length > kMaxStringBytes || length > cursor->remaining()) {
      if (error) *error = "字符串长度越界";
      return false;
    }
    std::string text(length, '\0');
    if (length > 0 && !cursor->read(&text[0], length)) return false;
    if (type == "wstring") {
      *out = QString::fromUtf16(reinterpret_cast<const char16_t*>(text.data()),
                                static_cast<int>(length / 2));
    } else {
      *out = QString::fromUtf8(text.data(), static_cast<int>(length));
    }
    return true;
  }
  if (error) *error = "不支持的内建类型 " + type;
  return false;
}

bool decodeMessage(const MsgDefinition& definition, const std::string& type,
                   Cursor* cursor, QJsonObject* out, std::string* error,
                   int depth);

bool decodeValue(const MsgDefinition& definition, const MsgField& field,
                 Cursor* cursor, QJsonValue* out, std::string* error, int depth);

bool decodeArray(const MsgDefinition& definition, const MsgField& field,
                 Cursor* cursor, QJsonArray* out, std::string* error, int depth) {
  std::size_t count = 0;
  if (field.arrayLength >= 0) {
    count = static_cast<std::size_t>(field.arrayLength);
  } else {
    std::uint32_t length = 0;
    if (!cursor->readNumber(&length)) return false;
    count = length;
  }
  if (count > kMaxArrayElements) {
    if (error) *error = "数组元素过多：" + std::to_string(count);
    return false;
  }

  // 内建定长元素可先校验剩余字节，避免逐元素失败信息含糊。
  const std::size_t elementSize = builtinSize(field.type);
  if (elementSize > 0 && count * elementSize > cursor->remaining()) {
    if (error) *error = "数组字节不足";
    return false;
  }

  for (std::size_t i = 0; i < count; ++i) {
    MsgField element = field;
    element.isArray = false;
    element.arrayLength = -1;
    QJsonValue value;
    if (!decodeValue(definition, element, cursor, &value, error, depth)) {
      if (error && error->empty()) *error = "数组元素解码失败";
      return false;
    }
    out->append(value);
  }
  return true;
}

bool decodeValue(const MsgDefinition& definition, const MsgField& field,
                 Cursor* cursor, QJsonValue* out, std::string* error, int depth) {
  if (field.isArray) {
    QJsonArray array;
    if (!decodeArray(definition, field, cursor, &array, error, depth)) return false;
    *out = array;
    return true;
  }
  if (isBuiltinType(field.type)) {
    return decodeBuiltin(field.type, cursor, out, error);
  }
  QJsonObject object;
  if (!decodeMessage(definition, field.type, cursor, &object, error, depth + 1)) {
    return false;
  }
  *out = object;
  return true;
}

bool decodeMessage(const MsgDefinition& definition, const std::string& type,
                   Cursor* cursor, QJsonObject* out, std::string* error,
                   int depth) {
  if (depth > kMaxDepth) {
    if (error) *error = "消息嵌套过深";
    return false;
  }

  const std::vector<MsgField>* fields = definition.fieldsOf(type);
  std::vector<MsgField> synthesized;
  if (fields == nullptr && type == "std_msgs/Header") {
    synthesized = {
        {"uint32", "seq", false, -1},
        {"time", "stamp", false, -1},
        {"string", "frame_id", false, -1},
    };
    fields = &synthesized;
  }
  if (fields == nullptr) {
    if (error) *error = "定义中缺少类型 " + type;
    return false;
  }

  for (const auto& field : *fields) {
    QJsonValue value;
    if (!decodeValue(definition, field, cursor, &value, error, depth)) {
      if (error && error->empty()) *error = "字段解码失败：" + field.name;
      return false;
    }
    out->insert(QString::fromStdString(field.name), value);
  }
  return true;
}

}  // namespace

GenericDecoder::GenericDecoder(MsgDefinition definition)
    : definition_(std::move(definition)) {}

bool GenericDecoder::decode(const std::string& type, const char* data,
                            std::size_t size, QJsonObject* out,
                            std::string* error) const {
  if (out == nullptr) return false;
  if (error != nullptr) error->clear();
  Cursor cursor(data, size);
  QJsonObject object;
  if (!decodeMessage(definition_, type, &cursor, &object, error, 0)) return false;
  *out = object;
  return true;
}

}  // namespace bus
}  // namespace forklift_nav
