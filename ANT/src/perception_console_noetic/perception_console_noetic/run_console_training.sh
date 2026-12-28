#!/bin/bash
set -e
script_path=$(readlink -f -- "${BASH_SOURCE[0]}")
workspace=$(dirname -- "$script_path")
source "$workspace/console_env.sh"
console_clean_environment "$script_path" "$@"
shift
source "$workspace/console_launch.sh"
# 培训入口保留本地配置与 PARAM 选择。 / Training retains local configuration and PARAM menus.
console_run training "$workspace" "$@"
