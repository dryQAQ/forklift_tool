"""Read ANT's commented JSON and edit only the affected source ranges."""

import json
import math
import re
from dataclasses import dataclass, field


TRIVIA = re.compile(r"(?:[ \t\r\n]+|//[^\r\n]*|/\*[\s\S]*?\*/)*")
COMMENT = re.compile(r"//[^\r\n]*|/\*[\s\S]*?\*/")
DECODER = json.JSONDecoder()


@dataclass
class Entry:
    key: str | int
    start: int
    key_end: int
    node: 'Node'
    comma: int | None = None


@dataclass
class Node:
    start: int
    end: int
    value: object
    entries: dict = field(default_factory=dict)


class Jsonc:
    def __init__(self, source):
        self.source = source
        self.pos = 0
        self.comments = []
        self.root = self.parse_value(depth=0)
        if self.peek():
            self.fail('值后存在多余内容')

    def fail(self, message):
        line = self.source.count('\n', 0, self.pos) + 1
        column = self.pos - self.source.rfind('\n', 0, self.pos)
        raise ValueError(f'JSON 第 {line} 行，第 {column} 列：{message}')

    def peek(self):
        end = TRIVIA.match(self.source, self.pos).end()
        self.comments.extend(COMMENT.finditer(self.source, self.pos, end))
        self.pos = end
        return self.source[self.pos:self.pos + 1]

    def scalar(self):
        try:
            value, end = DECODER.raw_decode(self.source, self.pos)
        except ValueError:
            self.fail('需要有效的 JSON 值')
        if isinstance(value, float) and not math.isfinite(value):
            self.fail('需要有限数值')
        self.pos = end
        return value

    def parse_value(self, depth):
        if depth > 128:
            self.fail('嵌套超过 128 层')
        token = self.peek()
        start = self.pos
        if token not in ('{', '['):
            value = self.scalar()
            return Node(start, self.pos, value)

        is_object = token == '{'
        close = '}' if is_object else ']'
        value = {} if is_object else []
        entries = {}
        self.pos += 1
        if self.peek() == close:
            self.pos += 1
            return Node(start, self.pos, value, entries)

        while True:
            token = self.peek()
            entry_start = self.pos
            key = len(entries)
            key_end = entry_start
            if is_object:
                if token != '"':
                    self.fail('需要双引号包围的字段名')
                key = self.scalar()
                key_end = self.pos
                if key in entries:
                    self.fail(f'字段重名 {key!r}')
                if self.peek() != ':':
                    self.fail('字段名之后缺少冒号')
                self.pos += 1

            node = self.parse_value(depth + 1)
            entry = Entry(key, entry_start, key_end, node)
            entries[key] = entry
            if is_object:
                value[key] = node.value
            else:
                value.append(node.value)

            token = self.peek()
            if token == close:
                self.pos += 1
                return Node(start, self.pos, value, entries)
            if token != ',':
                self.fail(f'需要逗号或 {close}')
            entry.comma = self.pos
            self.pos += 1

    def node(self, path):
        node = self.root
        for key in path:
            node = node.entries[key].node
        return node

    def indentation(self, offset):
        line_start = self.source.rfind('\n', 0, offset) + 1
        prefix = self.source[line_start:offset]
        return line_start, prefix[:len(prefix) - len(prefix.lstrip(' \t'))]

    def indentation_unit(self):
        for entry in self.root.entries.values():
            line_start, indent = self.indentation(entry.start)
            if indent and line_start + len(indent) == entry.start:
                return indent
        return '  '

    def align(self, fragment, indent):
        return ('\n' + indent).join(fragment.split('\n'))

    def replace(self, path, key, fragment):
        entry = self.node(path[:-1]).entries[path[-1]]
        changes = []
        if key != entry.key:
            changes.append((entry.start, entry.key_end, json.dumps(key, ensure_ascii=False)))
        if fragment is not None:
            _, indent = self.indentation(entry.start)
            changes.append((entry.node.start, entry.node.end, self.align(fragment, indent)))
        return self.splice(changes)

    def insert(self, parent, key, fragment):
        node = self.node(parent)
        close = node.end - 1
        line_start, indent = self.indentation(close)
        multiline = line_start > node.start and line_start + len(indent) == close
        last = next(reversed(node.entries.values()), None)
        prefix = json.dumps(key, ensure_ascii=False) + ': ' if isinstance(node.value, dict) else ''

        changes = []
        if multiline:
            child_indent = indent + self.indentation_unit()
            if last is not None:
                child_line, existing_indent = self.indentation(last.start)
                if child_line + len(existing_indent) == last.start:
                    child_indent = existing_indent
                changes.append((last.node.end, last.node.end, ','))
            text = child_indent + prefix + self.align(fragment, child_indent) + '\n'
            changes.append((line_start, line_start, text))
        else:
            text = prefix + self.align(fragment, indent)
            if last is None:
                changes.append((close, close, text))
            elif last.node.end == close:
                changes.append((close, close, ', ' + text))
            else:
                changes.append((last.node.end, last.node.end, ','))
                space = '' if self.source[close - 1].isspace() else ' '
                changes.append((close, close, space + text))
        return self.splice(changes)

    def delete(self, path):
        entries = self.node(path[:-1]).entries
        entry = entries[path[-1]]
        changes = [(entry.start, entry.node.end, '')]
        if entry.comma is not None:
            changes.append((entry.comma, entry.comma + 1, ''))
        else:
            previous = None
            for other in entries.values():
                if other is entry:
                    break
                previous = other
            if previous is not None:
                changes.append((previous.comma, previous.comma + 1, ''))
        return self.splice(changes)

    def splice(self, changes):
        source = self.source
        for start, end, fragment in sorted(changes, reverse=True):
            source = source[:start] + fragment + source[end:]
        return Jsonc(source)
