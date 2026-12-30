#include "forklift_nav_deploy/ui/yaml_source_editor.h"
#include "forklift_nav_deploy/ui/yaml_value_utils.h"

#include <yaml.h>
#include <QList>
#include <algorithm>
#include <vector>

namespace forklift_nav {
namespace {

QByteArray emitNode(const YAML::Node& node, bool flow = true,
                    yaml_scalar_style_t style = YAML_PLAIN_SCALAR_STYLE) {
  YAML::Emitter emitter;
  emitter.SetIndent(2);
  if (flow) emitter << YAML::Flow;
  if (node.IsScalar() && (node.Scalar() == "~" || node.Scalar() == "null" ||
      node.Scalar() == "Null" || node.Scalar() == "NULL")) {
    emitter << YAML::DoubleQuoted << node.Scalar();
  } else if (node.IsScalar() && (style == YAML_DOUBLE_QUOTED_SCALAR_STYLE ||
      style == YAML_LITERAL_SCALAR_STYLE || style == YAML_FOLDED_SCALAR_STYLE ||
      node.Scalar().find('\n') != std::string::npos)) {
    emitter << YAML::DoubleQuoted << node.Scalar();
  } else if (node.IsScalar() && style == YAML_SINGLE_QUOTED_SCALAR_STYLE) {
    emitter << YAML::SingleQuoted << node.Scalar();
  } else {
    emitter << node;
  }
  if (!emitter.good()) throw std::runtime_error(emitter.GetLastError());
  return QByteArray(emitter.c_str());
}

QByteArray emitEntry(const YAML::Node& key, const YAML::Node& value, bool flow) {
  YAML::Node entry(YAML::NodeType::Map);
  entry[key] = YAML::Clone(value);
  const QByteArray bytes = emitNode(entry, flow);
  return flow ? bytes.mid(1, bytes.size() - 2) : bytes;
}

struct Edit {
  int start;
  int end;
  QByteArray replacement;
};

class SourceEditor {
public:
  explicit SourceEditor(const QByteArray& source) : source_(source) {
    // libyaml marks count Unicode code points, while QByteArray offsets count bytes.
    const int initial = source.startsWith(QByteArray::fromHex("efbbbf")) ? 3 : 0;
    for (int i = initial; i < source.size(); ++i)
      if ((static_cast<unsigned char>(source[i]) & 0xc0) != 0x80) offsets_.push_back(i);
    offsets_.push_back(source.size());
    newline_ = source.contains("\r\n") ? QByteArray("\r\n") : QByteArray("\n");
    yaml_parser_t parser;
    if (!yaml_parser_initialize(&parser)) throw std::runtime_error("Cannot initialize YAML parser");
    yaml_parser_set_input_string(&parser, reinterpret_cast<const unsigned char*>(source.constData()), source.size());
    const bool loaded = yaml_parser_load(&parser, &document_);
    const QString problem = loaded ? QString() : QString::fromUtf8(parser.problem ? parser.problem : "YAML parse failed");
    yaml_parser_delete(&parser);
    if (!loaded) throw std::runtime_error(problem.toStdString());
    if (!yaml_parser_initialize(&parser)) {
      yaml_document_delete(&document_);
      throw std::runtime_error("Cannot initialize YAML scanner");
    }
    yaml_parser_set_input_string(&parser, reinterpret_cast<const unsigned char*>(source.constData()), source.size());
    bool complete = false;
    while (!complete) {
      yaml_token_t token;
      if (!yaml_parser_scan(&parser, &token)) {
        yaml_parser_delete(&parser);
        yaml_document_delete(&document_);
        throw std::runtime_error("Cannot scan YAML source tokens");
      }
      if (token.type == YAML_FLOW_ENTRY_TOKEN) commas_.push_back(offset(token.start_mark));
      complete = token.type == YAML_STREAM_END_TOKEN;
      yaml_token_delete(&token);
    }
    yaml_parser_delete(&parser);
  }
  ~SourceEditor() { yaml_document_delete(&document_); }

  QByteArray apply(const YAML::Node& old, const YAML::Node& target) {
    edit(yaml_document_get_root_node(&document_), old, target);
    std::sort(edits_.begin(), edits_.end(), [](const Edit& a, const Edit& b) {
      return a.start == b.start ? a.end < b.end : a.start < b.start;
    });
    QByteArray result;
    int consumed = 0;
    for (const auto& change : edits_) {
      if (change.start < consumed || change.end < change.start || change.end > source_.size())
        throw std::runtime_error("Overlapping YAML source edits");
      result += source_.mid(consumed, change.start - consumed);
      result += change.replacement;
      consumed = change.end;
    }
    return result + source_.mid(consumed);
  }

private:
  yaml_node_t* node(int id) { return yaml_document_get_node(&document_, id); }
  int offset(const yaml_mark_t& mark) const { return offsets_.at(mark.index); }
  int lineStart(int position) const { return source_.lastIndexOf('\n', position - 1) + 1; }
  int lineEnd(int position) const {
    const int newline = source_.indexOf('\n', position);
    return newline < 0 ? source_.size() : newline + 1;
  }
  int separator(int start, int end) const {
    const auto comma = std::lower_bound(commas_.begin(), commas_.end(), start);
    return comma != commas_.end() && *comma < end ? *comma : -1;
  }
  int contentEnd(yaml_node_t* value) {
    if (value->type == YAML_MAPPING_NODE && value->data.mapping.style == YAML_BLOCK_MAPPING_STYLE &&
        value->data.mapping.pairs.start != value->data.mapping.pairs.top)
      return contentEnd(node((value->data.mapping.pairs.top - 1)->value));
    if (value->type == YAML_SEQUENCE_NODE && value->data.sequence.style == YAML_BLOCK_SEQUENCE_STYLE &&
        value->data.sequence.items.start != value->data.sequence.items.top)
      return contentEnd(node(*(value->data.sequence.items.top - 1)));
    return offset(value->end_mark);
  }
  std::string keyText(yaml_node_t* key) {
    if (key->type != YAML_SCALAR_NODE) throw std::runtime_error("Complex YAML keys are not supported");
    return std::string(reinterpret_cast<const char*>(key->data.scalar.value), key->data.scalar.length);
  }
  YAML::Node find(const YAML::Node& map, const std::string& key) {
    for (const auto& entry : map)
      if (entry.first.IsScalar() && entry.first.Scalar() == key) return entry.second;
    return YAML::Node(YAML::NodeType::Undefined);
  }
  void edit(yaml_node_t* sourceNode, const YAML::Node& old, const YAML::Node& target) {
    if (yamlValuesEqual(old, target)) return;
    if (!sourceNode) throw std::runtime_error("Missing YAML source location");
    if (old.IsMap() && target.IsMap() && sourceNode->type == YAML_MAPPING_NODE) {
      editMap(sourceNode, old, target);
    } else if (old.IsSequence() && target.IsSequence() && old.size() == target.size() &&
               sourceNode->type == YAML_SEQUENCE_NODE) {
      auto* item = sourceNode->data.sequence.items.start;
      for (std::size_t i = 0; i < old.size(); ++i) edit(node(item[i]), old[i], target[i]);
    } else if ((old.IsScalar() || old.IsNull()) && (target.IsScalar() || target.IsNull()) &&
               sourceNode->type == YAML_SCALAR_NODE) {
      const int start = offset(sourceNode->start_mark), end = offset(sourceNode->end_mark);
      const auto style = sourceNode->data.scalar.style;
      QByteArray replacement = emitNode(target, true, style);
      if (style == YAML_LITERAL_SCALAR_STYLE || style == YAML_FOLDED_SCALAR_STYLE) {
        const QByteArray original = source_.mid(start, end - start);
        const int headerEnd = original.indexOf('\n');
        int indicatorEnd = 1;
        while (indicatorEnd < original.size() &&
               (original[indicatorEnd] == '+' || original[indicatorEnd] == '-' ||
                (original[indicatorEnd] >= '0' && original[indicatorEnd] <= '9'))) ++indicatorEnd;
        if (headerEnd >= 0) {
          int headerContentEnd = headerEnd;
          if (headerContentEnd > 0 && original[headerContentEnd - 1] == '\r') --headerContentEnd;
          replacement += original.mid(indicatorEnd, headerContentEnd - indicatorEnd);
        }
        int tail = original.size();
        while (tail > 0 && (original[tail - 1] == '\n' || original[tail - 1] == '\r' ||
                           original[tail - 1] == ' ' || original[tail - 1] == '\t')) --tail;
        replacement += original.mid(tail);
      }
      edits_.push_back({start, end, replacement});
    } else {
      throw std::runtime_error("Cannot preserve formatting for this YAML structure change");
    }
  }
  void editMap(yaml_node_t* map, const YAML::Node& old, const YAML::Node& target) {
    auto* begin = map->data.mapping.pairs.start;
    const int count = static_cast<int>(map->data.mapping.pairs.top - begin);
    const bool flow = map->data.mapping.style == YAML_FLOW_MAPPING_STYLE;
    std::vector<bool> removed(count, false);
    bool anyKept = false;
    for (int i = 0; i < count; ++i) {
      const std::string key = keyText(node(begin[i].key));
      const YAML::Node next = find(target, key);
      removed[i] = !next.IsDefined();
      if (!removed[i]) {
        anyKept = true;
        edit(node(begin[i].value), find(old, key), next);
      }
    }
    for (int i = 0; i < count; ++i) {
      if (!removed[i]) continue;
      const int keyStart = offset(node(begin[i].key)->start_mark);
      const int valueEnd = contentEnd(node(begin[i].value));
      if (flow) {
        edits_.push_back({keyStart, valueEnd, {}});
      } else {
        const int start = lineStart(keyStart);
        const int end = valueEnd > start && source_[valueEnd - 1] == '\n' ? valueEnd : lineEnd(valueEnd);
        const QByteArray suffix = source_.mid(valueEnd, end - valueEnd);
        const int comment = suffix.indexOf('#');
        // Keep a removed entry's trailing comment as a standalone comment.
        const QByteArray retained = comment >= 0 ? source_.mid(start, keyStart - start) + suffix.mid(comment) : QByteArray();
        edits_.push_back({start, end, retained});
      }
    }
    if (flow) {
      // Remove separators alongside deleted entries, retaining surrounding whitespace/comments.
      for (int i = 0; i + 1 < count; ++i) {
        bool retainedOnLeft = false;
        for (int j = 0; j <= i; ++j) retainedOnLeft = retainedOnLeft || !removed[j];
        if (!removed[i + 1] && retainedOnLeft) continue;
        const int start = contentEnd(node(begin[i].value));
        const int end = offset(node(begin[i + 1].key)->start_mark);
        const int comma = separator(start, end);
        if (comma < 0) throw std::runtime_error("Cannot locate YAML mapping separator");
        edits_.push_back({comma, comma + 1, {}});
      }
    }
    const int trailingComma = flow && count
        ? separator(contentEnd(node(begin[count - 1].value)), offset(map->end_mark) - 1) : -1;
    if (trailingComma >= 0 && !anyKept) edits_.push_back({trailingComma, trailingComma + 1, {}});
    QByteArray added;
    for (const auto& entry : target) {
      if (!entry.first.IsScalar()) throw std::runtime_error("Complex YAML keys are not supported");
      if (find(old, entry.first.Scalar()).IsDefined()) continue;
      if (flow) {
        if (!added.isEmpty() || (anyKept && trailingComma < 0)) added += ", ";
        else if (anyKept) added += ' ';
        added += emitEntry(entry.first, entry.second, true);
      } else {
        const int indent = count ? node(begin[0].key)->start_mark.column : 2;
        const QList<QByteArray> lines = emitEntry(entry.first, entry.second, false).split('\n');
        for (const auto& line : lines) added += QByteArray(indent, ' ') + line + newline_;
      }
    }
    if (!added.isEmpty()) {
      const int position = flow ? offset(map->end_mark) - 1
          : count ? lineEnd(contentEnd(node(begin[count - 1].value)) - 1) : offset(map->end_mark);
      if (!flow && position > 0 && source_[position - 1] != '\n') added.prepend(newline_);
      edits_.push_back({position, position, added});
    }
  }

  const QByteArray& source_;
  QByteArray newline_;
  yaml_document_t document_{};
  std::vector<int> offsets_;
  std::vector<int> commas_;
  std::vector<Edit> edits_;
};

}  // namespace

bool editYamlSource(const QByteArray& source, const YAML::Node& target,
                    QByteArray* result, QString* error) {
  try {
    const YAML::Node old = YAML::Load(source.toStdString());
    SourceEditor editor(source);
    const QByteArray changed = editor.apply(old, target);
    if (!yamlValuesEqual(YAML::Load(changed.toStdString()), target))
      throw std::runtime_error("Saved YAML differs from the requested configuration");
    *result = changed;
    return true;
  } catch (const std::exception& exception) {
    *error = QStringLiteral("无法保留配置原文格式，未写入文件：%1").arg(QString::fromUtf8(exception.what()));
    return false;
  }
}

}  // namespace forklift_nav
