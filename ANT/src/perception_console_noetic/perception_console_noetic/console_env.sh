#!/bin/bash
# Shared by the build and launch entrypoints; source after resolving their paths.
console_die() { echo "错误：$*" >&2; exit 1; }
console_require_command() {
  command -v "$1" >/dev/null 2>&1 || console_die "找不到必要命令：$1（PATH=$PATH）"
}
console_clean_environment() {
  local entry=$1
  shift
  if [[ ${1:-} == --clean-environment ]]; then return; fi
  local account account_home key
  account=$(id -un)
  account_home=$(getent passwd "$(id -u)" | cut -d: -f6)
  [[ -n $account_home ]] || console_die "无法获取当前执行用户的主目录"
  local -a retained=()
  # for key in DISPLAY XAUTHORITY XDG_RUNTIME_DIR DBUS_SESSION_BUS_ADDRESS LANG LC_ALL LIBGL_ALWAYS_SOFTWARE CONSOLE_ROS_SETUP CONSOLE_INTERFACE_INSTALL_ROOT CONSOLE_CONFIG_ROOT PCL_DIR ROS_MASTER_URI ROS_IP ROS_HOSTNAME; do
  for key in DISPLAY XAUTHORITY XDG_RUNTIME_DIR DBUS_SESSION_BUS_ADDRESS LANG LC_ALL QT_IM_MODULE GTK_IM_MODULE XMODIFIERS LIBGL_ALWAYS_SOFTWARE CONSOLE_ROS_SETUP CONSOLE_INTERFACE_INSTALL_ROOT CONSOLE_CONFIG_ROOT PCL_DIR ROS_MASTER_URI ROS_IP ROS_HOSTNAME; do
    if [[ -v $key ]]; then retained+=("$key=${!key}"); fi
  done
  exec env -i "HOME=$account_home" "USER=$account" "LOGNAME=$account" \
    PATH=/usr/bin:/bin LANG=C.UTF-8 "${retained[@]}" \
    /bin/bash --noprofile --norc "$entry" --clean-environment "$@"
}
console_source_ros() {
  local setup=${CONSOLE_ROS_SETUP:-/opt/ros/noetic/setup.bash}
  [[ -r $setup ]] || console_die "ROS 环境脚本不存在或不可读：$setup；可设置 CONSOLE_ROS_SETUP"
  source "$setup"
  if [[ ${ROS_DISTRO:-} != noetic ]]; then
    console_die "ROS 环境发行版不匹配：需要 noetic，当前为 ${ROS_DISTRO:-未识别}；请不要加载 Melodic 环境"
  fi
}
