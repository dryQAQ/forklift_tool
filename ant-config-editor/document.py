"""Configuration values and source-preserving serialization for the two formats."""

import json
import math
from collections.abc import Mapping, MutableSequence
from io import StringIO

from ruamel.yaml import YAML
from ruamel.yaml.comments import CommentedSeq
from ruamel.yaml.scalarstring import DoubleQuotedScalarString
from ruamel.yaml.tokens import BlockEntryToken

from jsonc import Jsonc
from remarks import json_remarks, yaml_remarks


SECTION_NAMES = {
    'bus': '网关监听与文件服务', 'signal_config': '声光配置路径',
    'perception_config': '感知配置路径', 'perception_service_check_mode': '感知服务校验',
    'discovery': '动态话题发现', 'topics': '话题配置',
    'topic_allowlist': '话题白名单', 'publish': '下行发布', 'version': '配置版本',
    'logging': '日志导出', 'protocol': '通信协议', 'display': '显示与主题',
    'teleop': '点动控制', 'deployment': '部署工具',
}

TYPES = ('字符串', '整数', '小数', '布尔值', '空值', '对象', '数组')


def value_type(value):
    for cls, name in ((str, '字符串'), (bool, '布尔值'), (int, '整数'),
                      (float, '小数'), (Mapping, '对象'), (MutableSequence, '数组')):
        if isinstance(value, cls):
            return name
    return '空值' if value is None else 'YAML 值'


def is_container(value):
    return isinstance(value, (Mapping, MutableSequence))


def children(value):
    if isinstance(value, Mapping):
        return value.items()
    if isinstance(value, MutableSequence):
        return enumerate(value)
    return ()


def path_label(path):
    return ' / '.join(str(key) if isinstance(key, str) else f'[{key}]' for key in path) or '配置根目录'


def summary(value):
    if is_container(value):
        label = ''
        if isinstance(value, Mapping):
            for key in ('name', 'topic', 'id', 'tid', 'profile_id'):
                if isinstance(value.get(key), (str, int)):
                    label = f'  ·  {value[key]}'
                    break
        return f'{len(value)} 项{label}'
    if value is None or isinstance(value, bool):
        return json.dumps(value)
    return str(value).replace('\r\n', ' ↵ ').replace('\n', ' ↵ ')


def yaml_codec():
    codec = YAML(typ='rt')
    codec.preserve_quotes = True
    codec.width = 110
    codec.indent(mapping=2, sequence=4, offset=2)
    return codec


def yaml_text(codec, data):
    stream = StringIO()
    codec.dump(data, stream)
    return stream.getvalue()


def load_yaml(codec, source):
    data = codec.load(source)
    prefixes = {}
    for token in yaml_codec().scan(source):
        if isinstance(token, BlockEntryToken) and token.comment and token.comment[1]:
            prefixes[token.start_mark.line] = token.comment[1]

    # A sequence item's inline comment can displace its leading comments when
    # ruamel loads a flow mapping. The scanner still has those original tokens.
    visited = set()

    def attach(value):
        if not is_container(value) or id(value) in visited:
            return
        visited.add(id(value))
        for key, child in children(value):
            if isinstance(value, CommentedSeq) and is_container(child) and child.fa.flow_style():
                slots = value.ca.items.get(key)
                if slots and slots[0] and not slots[1]:
                    line, _ = value.lc.item(key)
                    if line in prefixes:
                        slots[1] = prefixes[line]
            attach(child)

    if prefixes:
        attach(data)
    return data


def text_without_indent(source, indent):
    lines = source.split('\n')
    for index in range(1, len(lines)):
        lines[index] = lines[index].removeprefix(indent)
    return '\n'.join(lines)


class Document:
    NEW_KEY = object()

    def __init__(self, kind, data):
        self.kind = kind
        self.original = data
        self.bom = data.startswith(b'\xef\xbb\xbf')
        self.crlf = b'\r\n' in data and b'\n' not in data.replace(b'\r\n', b'')
        self.codec = yaml_codec() if kind == 'bus.yaml' else None
        self.source = data.decode('utf-8-sig').replace('\r\n', '\n')
        self.parsed = None if self.codec else Jsonc(self.source)
        self.root = load_yaml(self.codec, self.source) if self.codec else self.parsed.root.value
        if not isinstance(self.root, Mapping):
            raise ValueError('配置文件根节点必须是对象。')
        self.dirty = False
        self._remarks = None

    def remarks(self):
        if self._remarks is None:
            if self.codec:
                source = yaml_text(self.codec, self.root) if self.dirty else self.source
                root = yaml_codec().load(source) if self.dirty else self.root
                self._remarks = yaml_remarks(source, root, yaml_codec)
            else:
                self._remarks = json_remarks(self.parsed)
        return self._remarks

    def get(self, path):
        value = self.root
        for key in path:
            value = value[key]
        return value

    def editor_text(self, path):
        value = self.get(path)
        if not is_container(value) and value_type(value) != 'YAML 值':
            return value if isinstance(value, str) else summary(value)
        if self.codec:
            return yaml_text(yaml_codec(), value).rstrip('\n')
        node = self.parsed.node(path)
        entry = self.parsed.node(path[:-1]).entries[path[-1]]
        _, indent = self.parsed.indentation(entry.start)
        return text_without_indent(self.parsed.source[node.start:node.end], indent)

    def parse_edit(self, kind, text):
        if kind == '字符串':
            return DoubleQuotedScalarString(text) if self.codec else text
        if kind == '整数':
            if not text.strip().lstrip('+-').isdecimal():
                raise ValueError('请输入十进制整数。')
            return int(text, 10)
        if kind == '小数':
            value = float(text)
            if not math.isfinite(value):
                raise ValueError('请输入有限数值。')
            return value
        if kind == '布尔值':
            if text.strip().lower() not in ('true', 'false'):
                raise ValueError('布尔值请选择 true 或 false。')
            return text.strip().lower() == 'true'
        if kind == '空值':
            return None
        value = load_yaml(yaml_codec(), text) if self.codec else Jsonc(text).root.value
        if kind in ('对象', '数组') and value_type(value) != kind:
            raise ValueError(f'输入内容必须是{kind}。')
        return value

    def apply(self, parent_path, old_key, new_key, kind, text):
        parent = self.get(parent_path)
        inserting = old_key is self.NEW_KEY
        if isinstance(parent, Mapping):
            if new_key in parent and new_key != old_key:
                raise ValueError(f'字段 {new_key!r} 已存在。')
        elif isinstance(parent, MutableSequence):
            new_key = len(parent) if inserting else old_key
        else:
            raise ValueError('只能向对象或数组添加配置项。')

        old_path = parent_path + (old_key,)
        replace = inserting or kind != value_type(parent[old_key]) or text != self.editor_text(old_path)
        if not replace and new_key == old_key:
            return old_path
        value = self.parse_edit(kind, text) if replace else parent[old_key]
        if self.codec:
            if isinstance(parent, MutableSequence) and inserting:
                parent.append(value)
            elif isinstance(parent, Mapping) and not inserting and new_key != old_key:
                position = list(parent).index(old_key)
                comment = parent.ca.items.pop(old_key, None)
                del parent[old_key]
                parent.insert(position, new_key, value)
                if comment is not None:
                    parent.ca.items[new_key] = comment
            else:
                parent[new_key] = value
        else:
            fragment = None
            if replace:
                if kind in ('对象', '数组'):
                    parsed = Jsonc(text)
                    fragment = text[parsed.root.start:parsed.root.end]
                else:
                    fragment = json.dumps(value, ensure_ascii=False, allow_nan=False)
            if inserting:
                self.set_json(self.parsed.insert(parent_path, new_key, fragment))
            else:
                self.set_json(self.parsed.replace(old_path, new_key, fragment))
        self.dirty = True
        self._remarks = None
        return parent_path + (new_key,)

    def delete(self, path):
        if not path:
            raise ValueError('请选择一个配置项。')
        if self.codec:
            del self.get(path[:-1])[path[-1]]
        else:
            self.set_json(self.parsed.delete(path))
        self.dirty = True
        self._remarks = None

    def set_json(self, parsed):
        self.parsed = parsed
        self.root = parsed.root.value

    def bytes_to_save(self):
        source = yaml_text(self.codec, self.root) if self.codec else self.parsed.source
        if self.crlf:
            source = source.replace('\n', '\r\n')
        encoded = source.encode('utf-8-sig' if self.bom else 'utf-8')
        # Check the serialized file before a disk or SFTP replacement is attempted.
        Document(self.kind, encoded)
        return encoded

    def mark_saved(self, payload):
        self.original = payload
        self.source = payload.decode('utf-8-sig').replace('\r\n', '\n')
        self.dirty = False
