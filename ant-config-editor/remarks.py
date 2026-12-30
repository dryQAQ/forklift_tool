"""Associate source comments with the configuration rows they describe."""

import re
from bisect import bisect_left
from collections import defaultdict

from ruamel.yaml.nodes import MappingNode, ScalarNode, SequenceNode
from ruamel.yaml.tokens import BlockEntryToken, CommentToken


NAMED_REMARK = re.compile(r'^\s*(?:[-*] +)?["`]?([A-Za-z_][\w.-]*)["`]?\s*(?:[:：]|=(?!=))\s*(.*)$')
RULE = re.compile(r'^[\s=\-_*]+$')


def clean_lines(lines):
    return [re.sub(r'^={3,}\s*|\s*={3,}$', '', line.strip())
            for line in lines if line.strip() and not RULE.fullmatch(line)]


def named_remarks(lines):
    notes = {}
    current = None
    for line in lines:
        match = NAMED_REMARK.match(line)
        if match:
            current = match.group(1)
            notes[current] = [match.group(2)]
        elif current is not None and line.startswith((' ', '\t')):
            notes[current].append(line)
        else:
            current = None
    return {key: parts for key, parts in notes.items() if clean_lines(parts)}


class SourceRemarks:
    def __init__(self, source, comments, yaml=False):
        self.source = source
        self.comments = sorted(comments)
        self.starts = [comment[0] for comment in self.comments]
        self.yaml = yaml
        self.notes = {}

    def leading(self, start):
        line_start = self.source.rfind('\n', 0, start) + 1
        if self.source[line_start:start].strip():
            return []
        blocks = []
        before = start
        index = bisect_left(self.starts, start)
        while index:
            comment_start, comment_end, lines = self.comments[index - 1]
            gap = self.source[comment_end:before]
            if comment_end > before or gap.strip() or gap.count('\n') > 1:
                break
            comment_line = self.source.rfind('\n', 0, comment_start) + 1
            if self.source[comment_line:comment_start].strip():
                break
            if self.yaml and start - line_start != comment_start - comment_line:
                break
            blocks.append(lines)
            before = comment_start
            index -= 1
        return [line for block in reversed(blocks) for line in block]

    def inline(self, start, limit, delimiters):
        line_end = self.source.find('\n', start)
        stop = len(self.source) if line_end == -1 else line_end
        if limit is not None:
            stop = min(stop, limit)
        lines = []
        for index in range(bisect_left(self.starts, start), len(self.comments)):
            comment_start, comment_end, content = self.comments[index]
            if comment_start >= stop or self.source[start:comment_start].strip(' \t' + delimiters):
                break
            lines.extend(content)
            start = comment_end
        return lines

    def trailing(self, end):
        return self.inline(end, None, ',' if not self.yaml else '') if end is not None else []

    def store(self, path, lines):
        note = '\n'.join(clean_lines(lines))
        if note:
            self.notes[path] = note

    def store_mapping(self, path, inherited, entries, visit):
        hints = named_remarks(inherited)
        for key, _, lines in entries:
            for name, remark in named_remarks(lines).items():
                hints.setdefault(name, remark)
        for key, node, lines in entries:
            note = named_remarks(lines).get(key) or lines or hints.get(key, [])
            self.store(path + (key,), note)
            visit(path + (key,), node, lines or note)


def json_remarks(parsed):
    comments = []
    for match in parsed.comments:
        raw = match.group()
        if raw.startswith('//'):
            lines = [raw[2:].removeprefix(' ')]
        else:
            lines = [re.sub(r'^\s*\* ?', '', line).removeprefix(' ') for line in raw[2:-2].splitlines()]
        comments.append((match.start(), match.end(), lines))
    reader = SourceRemarks(parsed.source, comments)

    def visit(path, node, inherited):
        entries = []
        for entry in node.entries.values():
            lines = reader.leading(entry.start)
            lines += reader.inline(entry.key_end, entry.node.start, ':')
            lines += reader.trailing(entry.node.end)
            entries.append((entry.key, entry.node, lines))
        reader.store_mapping(path, inherited, entries, visit)

    visit((), parsed.root, [])
    return reader.notes


def yaml_comment_tokens(token, source, comments):
    if isinstance(token, (list, tuple)):
        for child in token:
            yaml_comment_tokens(child, source, comments)
    elif isinstance(token, CommentToken):
        first = token.value.find('#')
        if first == -1:
            return
        # The scanner can prefix the text with a newline while its mark points to #.
        offset = token.start_mark.index - first
        for line in token.value.splitlines(keepends=True):
            index = line.find('#')
            start = offset + index
            if index >= 0 and source[start:start + 1] == '#':
                text = line[index + 1:].rstrip('\n').removeprefix(' ')
                comments[start] = (start, start + len(line[index:].rstrip('\n')), [text])
            offset += len(line)


def yaml_remarks(source, root, codec_factory):
    comments = {}
    dashes = defaultdict(list)
    for token in codec_factory().scan(source):
        if isinstance(token, BlockEntryToken):
            mark = token.start_mark
            dashes[mark.column].append(mark.index)
        yaml_comment_tokens(getattr(token, 'comment', None), source, comments)

    reader = SourceRemarks(source, comments.values(), yaml=True)
    composed = codec_factory().compose(source)

    def inline_end(node):
        if isinstance(node, ScalarNode) and node.style not in ('|', '>'):
            return node.end_mark.index
        if isinstance(node, (MappingNode, SequenceNode)) and node.flow_style:
            return node.end_mark.index
        return None

    def visit(path, pair, inherited, ancestors=frozenset()):
        node, data = pair
        if id(node) in ancestors:
            return
        ancestors = ancestors | {id(node)}
        if isinstance(node, MappingNode) and hasattr(data, 'non_merged_items'):
            entries = []
            pairs = ((key, value) for key, value in node.value if key.tag != 'tag:yaml.org,2002:merge')
            for (key_node, child), (key, value) in zip(pairs, data.non_merged_items()):
                lines = reader.leading(key_node.start_mark.index)
                lines += reader.inline(key_node.end_mark.index, child.start_mark.index, ':')
                lines += reader.trailing(inline_end(child))
                entries.append((key, (child, value), lines))
            reader.store_mapping(path, inherited, entries,
                                 lambda child_path, pair, note: visit(child_path, pair, note, ancestors))
        elif isinstance(node, SequenceNode):
            start = node.start_mark
            offsets = dashes[start.column]
            first = bisect_left(offsets, start.index)
            for key, (child, value) in enumerate(zip(node.value, data)):
                if node.flow_style or first + key >= len(offsets):
                    entry_start = child.start_mark.index
                else:
                    entry_start = offsets[first + key]
                lines = reader.leading(entry_start)
                lines += reader.inline(entry_start + 1, child.start_mark.index, '')
                lines += reader.trailing(inline_end(child))
                reader.store(path + (key,), lines)
                visit(path + (key,), (child, value), lines, ancestors)

    visit((), (composed, root), [])
    return reader.notes
