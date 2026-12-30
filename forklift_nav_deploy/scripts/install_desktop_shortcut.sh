#!/usr/bin/env bash
set -euo pipefail

APP_ID="forklift-nav-editor"
DESKTOP_NAME="部署工具"
SCRIPT_DIR="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)"

usage() {
    printf '用法：%s [--remove]\n' "$0"
    printf '安装或移除当前用户的桌面及应用程序菜单快捷方式。\n'
}

if [[ "${1:-}" == "--help" || "${1:-}" == "-h" ]]; then
    usage
    exit 0
fi

if [[ $# -gt 1 || ( $# -eq 1 && "$1" != "--remove" ) ]]; then
    usage >&2
    exit 2
fi

if [[ -z "${HOME:-}" || ! -d "$HOME" ]]; then
    printf '无法确定当前用户的主目录，不能安装桌面快捷方式。\n' >&2
    exit 1
fi

if [[ -f "$SCRIPT_DIR/../config/desktop_shortcut.yaml" ]]; then
    PACKAGE_ROOT="$(cd -- "$SCRIPT_DIR/.." && pwd)"
    WORKSPACE_ROOT="$(cd -- "$PACKAGE_ROOT/../.." && pwd)"
    CONFIG_SOURCE="$PACKAGE_ROOT/config/desktop_shortcut.yaml"
    ICON_SOURCE="$PACKAGE_ROOT/icons/ant_ranger.jpg"
    LAUNCHER="$SCRIPT_DIR/launch_editor.sh"
elif [[ -f "$SCRIPT_DIR/../../share/forklift_nav_deploy/config/desktop_shortcut.yaml" ]]; then
    PACKAGE_ROOT="$(cd -- "$SCRIPT_DIR/../../share/forklift_nav_deploy" && pwd)"
    CONFIG_SOURCE="$PACKAGE_ROOT/config/desktop_shortcut.yaml"
    ICON_SOURCE="$PACKAGE_ROOT/icons/ant_ranger.jpg"
    LAUNCHER="$SCRIPT_DIR/launch_editor.sh"
    WORKSPACE_ROOT=""
    for candidate in "$SCRIPT_DIR/../../../../" "$SCRIPT_DIR/../../../"; do
        candidate="$(cd -- "$candidate" 2>/dev/null && pwd)" || continue
        if [[ -f "$candidate/install/setup.bash" || -f "$candidate/devel/setup.bash" || -f "$candidate/setup.bash" ]]; then
            WORKSPACE_ROOT="$candidate"
            break
        fi
    done
    if [[ -z "$WORKSPACE_ROOT" ]]; then
        WORKSPACE_ROOT="$(cd -- "$SCRIPT_DIR/../../.." && pwd)"
        if [[ -d "$WORKSPACE_ROOT/forklift_nav_deploy/share/forklift_nav_deploy" ]]; then
            WORKSPACE_ROOT="$(cd -- "$WORKSPACE_ROOT/.." && pwd)"
        fi
    fi
else
    printf '找不到 desktop_shortcut.yaml。请从源码工作区运行此脚本，或先安装 forklift_nav_deploy。\n' >&2
    exit 1
fi

CONFIG_DIR="$HOME/.config/forklift_nav_deploy"
CONFIG_FILE="$CONFIG_DIR/desktop_shortcut.yaml"
APPLICATIONS_DIR="${XDG_DATA_HOME:-$HOME/.local/share}/applications"
if command -v xdg-user-dir >/dev/null 2>&1; then
    DESKTOP_DIR="$(xdg-user-dir DESKTOP 2>/dev/null || true)"
fi
DESKTOP_DIR="${DESKTOP_DIR:-$HOME/Desktop}"
if [[ "$DESKTOP_DIR" != /* ]]; then
    DESKTOP_DIR="$HOME/$DESKTOP_DIR"
fi

APPLICATION_ENTRY="$APPLICATIONS_DIR/$APP_ID.desktop"
DESKTOP_ENTRY="$DESKTOP_DIR/$APP_ID.desktop"

remove_shortcut() {
    local entry
    for entry in "$APPLICATION_ENTRY" "$DESKTOP_ENTRY"; do
        if [[ -e "$entry" ]]; then
            if ! grep -Fq 'X-ForkliftNavDeploy-Shortcut=true' "$entry"; then
                printf '为避免删除非本程序的文件，拒绝移除：%s\n' "$entry" >&2
                exit 1
            fi
            rm -- "$entry"
            printf '已移除：%s\n' "$entry"
        fi
    done
}

if [[ "${1:-}" == "--remove" ]]; then
    remove_shortcut
    exit 0
fi

[[ -x "$LAUNCHER" ]] || {
    printf '启动脚本不存在或不可执行：%s\n' "$LAUNCHER" >&2
    exit 1
}
[[ -f "$CONFIG_SOURCE" ]] || {
    printf '图标配置模板不存在：%s\n' "$CONFIG_SOURCE" >&2
    exit 1
}
[[ -f "$ICON_SOURCE" ]] || {
    printf '图标资源不存在：%s\n' "$ICON_SOURCE" >&2
    exit 1
}

mkdir -p -- "$CONFIG_DIR"
if [[ ! -f "$CONFIG_FILE" ]]; then
    install -m 644 -- "$CONFIG_SOURCE" "$CONFIG_FILE"
fi
install -m 644 -- "$ICON_SOURCE" "$CONFIG_DIR/ant_ranger.jpg"

icon_relative_path="$(
    python3 - "$CONFIG_FILE" <<'PY'
import re
import sys

values = []
with open(sys.argv[1], encoding="utf-8") as config:
    for line in config:
        match = re.fullmatch(
            r"\s*icon_path\s*:\s*(?:\"([^\"]*)\"|'([^']*)'|([^#\s]+))\s*(?:#.*)?",
            line.rstrip("\n"),
        )
        if match:
            values.append(next(value for value in match.groups() if value is not None))

if len(values) != 1 or not values[0]:
    raise SystemExit("配置文件必须且只能包含一个非空 icon_path")
print(values[0])
PY
)" || {
    printf '无法读取图标配置：%s\n' "$CONFIG_FILE" >&2
    exit 1
}

if [[ "$icon_relative_path" == "~/.config/forklift_nav_deploy/ant_ranger.png" ]]; then
    icon_relative_path="~/.config/forklift_nav_deploy/ant_ranger.jpg"
    python3 - "$CONFIG_FILE" <<'PY'
import sys

path = sys.argv[1]
with open(path, encoding="utf-8") as config:
    lines = config.readlines()
with open(path, "w", encoding="utf-8") as config:
    for line in lines:
        config.write(line.replace(
            "~/.config/forklift_nav_deploy/ant_ranger.png",
            "~/.config/forklift_nav_deploy/ant_ranger.jpg",
        ))
PY
fi

if [[ "$icon_relative_path" == "~" ]]; then
    icon_path="$HOME"
elif [[ "$icon_relative_path" == "~/"* ]]; then
    icon_path="$HOME/${icon_relative_path:2}"
elif [[ "$icon_relative_path" = /* ]]; then
    icon_path="$icon_relative_path"
else
    icon_path="$WORKSPACE_ROOT/$icon_relative_path"
fi
if ! icon_path="$(realpath -e -- "$icon_path")"; then
    printf '配置的图标文件不存在：%s\n' "$icon_path" >&2
    exit 1
fi

for entry in "$APPLICATION_ENTRY" "$DESKTOP_ENTRY"; do
    if [[ -e "$entry" ]] && ! grep -Fq 'X-ForkliftNavDeploy-Shortcut=true' "$entry"; then
        printf '为避免覆盖非本程序的文件，拒绝安装：%s\n' "$entry" >&2
        exit 1
    fi
done

desktop_exec="$(python3 - "$LAUNCHER" <<'PY'
import sys

path = sys.argv[1]
escaped = (
    path.replace("\\", "\\\\")
    .replace('"', '\\"')
    .replace("$", "\\$")
    .replace("`", "\\`")
    .replace("%", "%%")
)
print(f'"{escaped}"')
PY
)"

write_entry() {
    local entry="$1"
    local temporary
    mkdir -p -- "$(dirname -- "$entry")"
    temporary="$(mktemp "${entry}.tmp.XXXXXX")"
    cat > "$temporary" <<EOF
[Desktop Entry]
Type=Application
Version=1.0
Name=$DESKTOP_NAME
Comment=启动部署工具
Exec=$desktop_exec
Icon=$icon_path
Terminal=true
Categories=Utility;
StartupNotify=true
X-ForkliftNavDeploy-Shortcut=true
EOF
    chmod 755 "$temporary"
    mv -f -- "$temporary" "$entry"
}

write_entry "$APPLICATION_ENTRY"
write_entry "$DESKTOP_ENTRY"
if command -v gio >/dev/null 2>&1; then
    if ! gio set -t string "$DESKTOP_ENTRY" metadata::trusted true; then
        printf '警告：无法将桌面快捷方式标记为可信，请在桌面文件上右键并选择“允许启动”。\n' >&2
    fi
else
    printf '警告：未找到 gio，桌面快捷方式可能需要右键选择“允许启动”。\n' >&2
fi
printf '已创建应用程序菜单快捷方式：%s\n' "$APPLICATION_ENTRY"
printf '已创建桌面快捷方式：%s\n' "$DESKTOP_ENTRY"
printf '图标：%s\n' "$icon_path"
