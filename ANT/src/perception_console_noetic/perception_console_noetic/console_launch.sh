#!/bin/bash
# 两个启动入口共用；不直接执行。 / Shared by both launch entrypoints; source this file.
# 输入模式、工作区和 roslaunch 参数；完成校验后替换为 roslaunch 进程。
# Inputs: mode, workspace and roslaunch args; replace the process after validation.
console_run() {
  local mode=$1 workspace=$2
  shift 2
  [[ $mode == vehicle || $mode == training ]] || console_die "未知启动模式：$mode"
  local default_config_root config_root config_root_explicit
  local vehicle_model_path vehicle_model_path_explicit
  local robot_model_root robot_model_root_explicit robot_model_path robot_model_path_explicit
  local arg config_choice param_choice selected_config_root selected_param_root
  local -a launch_args
  default_config_root=$HOME/work/workspace/config/perception
  [[ $mode != training ]] || default_config_root=$workspace/../workspace/config/perception
  config_root=${CONSOLE_CONFIG_ROOT:-$default_config_root}
  config_root_explicit=false
  [[ -z ${CONSOLE_CONFIG_ROOT:-} ]] || config_root_explicit=true
  launch_args=()
  vehicle_model_path=
  vehicle_model_path_explicit=false
  robot_model_root=
  robot_model_root_explicit=false
  robot_model_path=
  robot_model_path_explicit=false
  for arg in "$@"; do
    case $arg in
      config_root:=*) config_root=${arg#config_root:=}; config_root_explicit=true ;;
      vehicle_model_path:=*) vehicle_model_path=${arg#vehicle_model_path:=}; vehicle_model_path_explicit=true ;;
      robot_model_root:=*) robot_model_root=${arg#robot_model_root:=}; robot_model_root_explicit=true ;;
      robot_model_path:=*) robot_model_path=${arg#robot_model_path:=}; robot_model_path_explicit=true ;;
      -h|--help)
        local entry=run_console.sh
        [[ $mode != training ]] || entry=run_console_training.sh
        echo "用法：$entry [config_root:=目录] [vehicle_model_path:=文件] [robot_model_root:=目录] [robot_model_path:=URDF文件] [其他 roslaunch 参数]"
        if [[ $mode == vehicle ]]; then
          echo '实车入口不显示菜单；默认配置：$HOME/work/workspace/config/perception，默认车辆参数：$HOME/work/PARAM/vehicle_model.yaml。'
        else
          echo '培训入口在交互终端选择配置和 PARAM；显式参数或 CONSOLE_CONFIG_ROOT 跳过对应选择。'
        fi
        exit 0 ;;
      *) launch_args+=("$arg") ;;
    esac
  done
  if [[ $mode == training && -t 0 ]] && ! $config_root_explicit; then
    while true; do
      echo '请选择控制台配置目录：'
      echo "  1) 工作区默认配置：$workspace/../workspace/config/perception"
      echo "  2) 包内备用配置：$workspace/src/forklift_perception_console/config"
      echo '  3) 自定义配置目录'
      read -r -p '请输入选项 [1/2/3]: ' config_choice ||
        console_die '未收到配置目录选择，启动已取消'
      case $config_choice in
        1) selected_config_root=$workspace/../workspace/config/perception ;;
        2) selected_config_root=$workspace/src/forklift_perception_console/config ;;
        3)
          read -r -p '请输入配置目录路径: ' selected_config_root ||
            console_die '未收到配置目录路径，启动已取消'
          [[ -n $selected_config_root ]] || { echo '目录路径不能为空。' >&2; continue; }
          ;;
        *) echo '请输入 1、2 或 3。' >&2; continue ;;
      esac
      selected_config_root=$(realpath -m -- "$selected_config_root")
      if [[ -d $selected_config_root ]]; then
        config_root=$selected_config_root
        break
      fi
      echo "配置目录不存在：$selected_config_root" >&2
    done
  fi
  [[ -n $config_root ]] || console_die 'config_root 不能为空'
  config_root=$(realpath -m -- "$config_root")
  [[ -d $config_root ]] || console_die "配置目录不存在：$config_root；可使用 config_root:=目录 或 CONSOLE_CONFIG_ROOT"
  console_source_ros
  [[ -r $workspace/devel/setup.bash ]] || console_die "构建环境不存在：$workspace/devel/setup.bash；请先运行 build_console.sh"
  source "$workspace/devel/setup.bash"
  console_require_command python3
  console_require_command roslaunch
  if ! $vehicle_model_path_explicit; then
    if [[ $mode == training && -t 0 ]]; then
      while true; do
        echo '请选择车辆 PARAM 目录：'
        echo "  1) 工作区内置：$workspace/PARAM"
        echo "  2) 用户目录：$HOME/work/PARAM"
        echo '  3) 自定义目录'
        read -r -p '请输入选项 [1/2/3]: ' param_choice ||
          console_die '未收到 PARAM 目录选择，启动已取消'
        case $param_choice in
          1) selected_param_root=$workspace/PARAM; break ;;
          2) selected_param_root=$HOME/work/PARAM; break ;;
          3)
            read -r -p '请输入 PARAM 目录路径: ' selected_param_root ||
              console_die '未收到 PARAM 目录路径，启动已取消'
            [[ -n $selected_param_root ]] || { echo '目录路径不能为空。' >&2; continue; }
            selected_param_root=$(realpath -m -- "$selected_param_root")
            [[ -d $selected_param_root ]] || { echo "目录不存在：$selected_param_root" >&2; continue; }
            break ;;
          *) echo '请输入 1、2 或 3。' >&2 ;;
        esac
      done
    else
      selected_param_root=$HOME/work/PARAM
    fi
    selected_param_root=$(realpath -m -- "$selected_param_root")
    [[ -d $selected_param_root ]] || console_die "PARAM 目录不存在：$selected_param_root；可通过 vehicle_model_path:=文件覆盖"
    vehicle_model_path=$selected_param_root/vehicle_model.yaml
  fi
  [[ -n $vehicle_model_path ]] || console_die 'vehicle_model_path 不能为空'
  vehicle_model_path=$(realpath -m -- "$vehicle_model_path")
  [[ -f $vehicle_model_path && -r $vehicle_model_path ]] || console_die "车辆参数文件不存在或不可读：$vehicle_model_path"
  if ! $robot_model_root_explicit; then
    robot_model_root=$(dirname -- "$vehicle_model_path")
  fi
  [[ -n $robot_model_root ]] || console_die 'robot_model_root 不能为空'
  robot_model_root=$(realpath -m -- "$robot_model_root")
  [[ -d $robot_model_root ]] || console_die "机器人模型目录不存在：$robot_model_root"
  if ! $robot_model_path_explicit; then
    robot_model_path=$robot_model_root/default.urdf
  fi
  [[ -n $robot_model_path ]] || console_die 'robot_model_path 不能为空'
  robot_model_path=$(realpath -m -- "$robot_model_path")
  [[ -f $robot_model_path && -r $robot_model_path ]] || console_die "机器人模型文件不存在或不可读：$robot_model_path；请将 URDF 放入所选 PARAM 目录，或使用 robot_model_path:=文件覆盖"
  launch_args+=("vehicle_model_path:=$vehicle_model_path" "robot_model_root:=$robot_model_root" "robot_model_path:=$robot_model_path")
  export ROS_MASTER_URI=${ROS_MASTER_URI:-http://127.0.0.1:11311}
  if [[ -z ${ROS_IP:-} && -z ${ROS_HOSTNAME:-} ]]; then
    case $ROS_MASTER_URI in
      http://127.0.0.1:*|http://localhost:*|http://127.0.0.1|http://localhost) export ROS_IP=127.0.0.1 ;;
    esac
  fi
  [[ -n ${DISPLAY:-} ]] || console_die '请在桌面终端运行此脚本（需要 DISPLAY）'
  python3 - <<'PY'
import os
import socket
import sys
import xmlrpc.client
socket.setdefaulttimeout(5)
master = os.environ['ROS_MASTER_URI']
try:
    code, msg, state = xmlrpc.client.ServerProxy(master).getSystemState('/console_start_check')
    if code != 1:
        raise RuntimeError(msg)
    nodes = {n for section in state for topic, ns in section for n in ns}
    if '/forklift_perception_console' in nodes:
        sys.exit('已有 /forklift_perception_console 注册，请先正常退出已有控制台。')
except Exception as exc:
    sys.exit('无法检查 ROS master ' + master + '：' + str(exc))
PY
  exec roslaunch forklift_perception_console forklift_perception_console.launch "config_root:=$config_root" "${launch_args[@]}"
}
