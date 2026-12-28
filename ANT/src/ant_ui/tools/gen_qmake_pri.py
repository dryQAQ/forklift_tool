#!/usr/bin/env python3
"""从 CMake 源清单生成 qmake 的 ant_ui_tool.pri。

存在的唯一理由：工具可移植层的源文件清单只能有一份事实来源。
CMake 构建用 cmake/ToolSources.cmake，QtCreator 的 qmake kit 用本脚本
生成的 ant_ui_tool.pri；两边不一致时，最先坏的就是"同一份源码两套构建"。

用法：
    python3 tools/gen_qmake_pri.py            # 生成/更新 ant_ui_tool.pri
    python3 tools/gen_qmake_pri.py --check     # 只校验是否与生成结果一致
"""

from __future__ import annotations

import argparse
import re
import sys
from pathlib import Path

PKG_DIR = Path(__file__).resolve().parent.parent
TOOL_SOURCES_CMAKE = PKG_DIR / "cmake" / "ToolSources.cmake"
CMAKELISTS = PKG_DIR / "CMakeLists.txt"
OUTPUT = PKG_DIR / "ant_ui_tool.pri"

# 只映射这两个根：其余路径（本仓库内）直接写相对 ant_ui 的 $$PWD 路径。
ROOT_MAP = {
    "${ANT_UI_TOOL_ROOT}": "$$ANT_UI_TOOL_ROOT",
    "${ANT_UI_TOOL_SHIM_ROOT}": "$$PWD/shims/tool_shim",
}

PATH_RE = re.compile(r"\$\{(ANT_UI_TOOL_ROOT|ANT_UI_TOOL_SHIM_ROOT)\}/[^\s)]+")


def extract_block(text: str, header: str) -> str:
    """取出 `header ... )` 的括号内容（按括号配对，忽略字符串里的括号）。"""
    start = text.find(header)
    if start < 0:
        return ""
    i = start + len(header)
    depth = 1
    chars: list[str] = []
    while i < len(text):
        ch = text[i]
        if ch == "(":
            depth += 1
        elif ch == ")":
            depth -= 1
            if depth == 0:
                break
        chars.append(ch)
        i += 1
    return "".join(chars)


def collect(block: str) -> list[str]:
    result: list[str] = []
    for match in PATH_RE.finditer(block):
        raw = match.group(0)
        converted = raw
        for cmake_var, qmake_var in ROOT_MAP.items():
            converted = converted.replace(cmake_var, qmake_var)
        if converted not in result:
            result.append(converted)
    return result


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--check", action="store_true",
                        help="只校验输出是否为最新，不写文件")
    args = parser.parse_args()

    tool_text = TOOL_SOURCES_CMAKE.read_text(encoding="utf-8")
    cmake_text = CMAKELISTS.read_text(encoding="utf-8")

    sources = collect(extract_block(tool_text, "set(ANT_UI_TOOL_PORTABLE_SOURCES"))
    sources += collect(extract_block(tool_text, "list(APPEND ANT_UI_TOOL_PORTABLE_SOURCES"))
    headers = collect(extract_block(tool_text, "set(ANT_UI_TOOL_PORTABLE_HEADERS"))
    posix = collect(extract_block(cmake_text, "set(ANT_UI_TOOL_POSIX_ONLY_SOURCES"))
    posix += collect(extract_block(cmake_text, "list(REMOVE_ITEM ANT_UI_TOOL_PORTABLE_HEADERS"))

    posix_sources = [p for p in posix if p.endswith(".cpp")]
    posix_headers = [p for p in posix if p.endswith(".h")]

    def unique(items: list[str]) -> list[str]:
        seen: set[str] = set()
        out: list[str] = []
        for item in items:
            if item not in seen:
                seen.add(item)
                out.append(item)
        return out

    sources = unique([s for s in sources if s.endswith(".cpp")])
    headers = unique([h for h in headers if h.endswith(".h")])

    lines = [
        "# 自动生成的文件，请勿手改。",
        "# 生成器：tools/gen_qmake_pri.py（数据源：cmake/ToolSources.cmake + CMakeLists.txt）",
        "# 重新生成：python3 tools/gen_qmake_pri.py",
        "",
        "# .pro 里已设置 ANT_UI_TOOL_ROOT（默认 $$PWD/../forklift_nav_deploy）。",
        "",
        "ANT_UI_TOOL_PORTABLE_SOURCES += \\",
    ]
    lines += [f"    {item} \\" for item in sources]
    lines.append("")
    lines.append("ANT_UI_TOOL_PORTABLE_HEADERS += \\")
    lines += [f"    {item} \\" for item in headers]
    lines.append("")
    lines.append("# Windows 下这些实现要用桩替换（POSIX 管道 / st_mtim），在 .pro 里清除。")
    lines.append("ANT_UI_TOOL_POSIX_SOURCES += \\")
    lines += [f"    {item} \\" for item in posix_sources]
    lines.append("")
    lines.append("ANT_UI_TOOL_POSIX_HEADERS += \\")
    lines += [f"    {item} \\" for item in posix_headers]
    lines.append("")

    content = "\n".join(lines)
    if args.check:
        current = OUTPUT.read_text(encoding="utf-8") if OUTPUT.exists() else ""
        if current != content:
            print(f"{OUTPUT.name} 与生成结果不一致，请运行 python3 tools/gen_qmake_pri.py",
                  file=sys.stderr)
            return 1
        print(f"{OUTPUT.name} 已是最新")
        return 0

    OUTPUT.write_text(content, encoding="utf-8")
    print(f"已写入 {OUTPUT.relative_to(PKG_DIR)}："
          f"{len(sources)} 个源文件 / {len(headers)} 个头文件 / "
          f"{len(posix_sources) + len(posix_headers)} 个 Windows 排除项")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
