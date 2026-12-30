#!/usr/bin/env bash
set -uo pipefail

SCRIPT_DIR="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)"

if [[ -f "$SCRIPT_DIR/../launch/forklift_nav_editor.launch" ]]; then
    PACKAGE_ROOT="$(cd -- "$SCRIPT_DIR/.." && pwd)"
    WORKSPACE_ROOT="$(cd -- "$PACKAGE_ROOT/../.." && pwd)"
else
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
    fi
fi

pause_before_exit() {
    if [[ -t 0 ]]; then
        printf '\n按回车键关闭此窗口...'
        read -r _ || true
    fi
}

fail() {
    printf '叉车导航地图编辑器启动失败：%s\n' "$1" >&2
    pause_before_exit
    exit 1
}

if [[ -n "${ROS_SETUP:-}" ]]; then
    [[ -f "$ROS_SETUP" ]] || fail "ROS_SETUP 指向的文件不存在：$ROS_SETUP"
    set +u
    source "$ROS_SETUP"
    setup_status=$?
    set -u
    [[ "$setup_status" -eq 0 ]] || fail "无法加载 ROS 环境：$ROS_SETUP"
else
    ros_environment_loaded=0
    ros_distros=()
    if [[ -n "${ROS_DISTRO:-}" ]]; then
        ros_distros+=("$ROS_DISTRO")
    fi
    ros_distros+=(noetic melodic)

    for distro in "${ros_distros[@]}"; do
        ros_setup="/opt/ros/$distro/setup.bash"
        if [[ -f "$ros_setup" ]]; then
            set +u
            source "$ros_setup"
            setup_status=$?
            set -u
            [[ "$setup_status" -eq 0 ]] || fail "无法加载 ROS 环境：$ros_setup"
            ros_environment_loaded=1
            break
        fi
    done

    if [[ "$ros_environment_loaded" -ne 1 ]]; then
        fail "未找到 ROS 环境。请安装 ROS Noetic/Melodic，或设置 ROS_SETUP 指向 setup.bash。"
    fi
fi

workspace_environment_loaded=0
for workspace_setup in \
    "$WORKSPACE_ROOT/devel/setup.bash" \
    "$WORKSPACE_ROOT/install/setup.bash" \
    "$WORKSPACE_ROOT/setup.bash"; do
    if [[ -f "$workspace_setup" ]]; then
        set +u
        source "$workspace_setup"
        setup_status=$?
        set -u
        [[ "$setup_status" -eq 0 ]] || fail "无法加载工作区环境：$workspace_setup"
        workspace_environment_loaded=1
        break
    fi
done

if ! command -v roslaunch >/dev/null 2>&1; then
    fail "当前环境中找不到 roslaunch。请检查 ROS 安装及工作区 setup.bash。"
fi

if [[ "$workspace_environment_loaded" -ne 1 ]] && ! rospack find forklift_nav_deploy >/dev/null 2>&1; then
    fail "找不到 forklift_nav_deploy ROS 包。请先构建工作区，并确认 devel/setup.bash 或 install/setup.bash 存在。"
fi

printf '正在启动叉车导航地图编辑器...\n'
roslaunch forklift_nav_deploy forklift_nav_editor.launch
status=$?

if [[ "$status" -ne 0 ]]; then
    printf '编辑器已退出，状态码：%s\n' "$status" >&2
else
    printf '编辑器已退出。\n'
fi

pause_before_exit
exit "$status"
