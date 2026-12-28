#!/bin/bash
set -e
script_path=$(readlink -f -- "${BASH_SOURCE[0]}")
workspace=$(dirname -- "$script_path")
source "$workspace/console_env.sh"
console_clean_environment "$script_path" "$@"
shift
source "$workspace/console_launch.sh"
# 实车入口始终无菜单。 / The vehicle entrypoint never prompts for selection.
console_run vehicle "$workspace" "$@"
