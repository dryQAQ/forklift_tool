#!/bin/bash
set -e
script_path=$(readlink -f -- "${BASH_SOURCE[0]}")
workspace=$(dirname -- "$script_path")
source "$workspace/console_env.sh"
console_clean_environment "$script_path" "$@"
shift
check_interfaces=false
install_check=
container=
remote_setup=
while (($#)); do
  case $1 in
    --check-interfaces) check_interfaces=true; shift ;;
    --with-install-check|--skip-install-check)
      [[ -z $install_check ]] || console_die '只能指定一个 install 接口校验选项'
      if [[ $1 == --with-install-check ]]; then install_check=yes; else install_check=no; fi
      shift ;;
    --container|--remote-setup)
      (($# >= 2)) && [[ -n $2 && $2 != --* ]] || console_die "$1 需要一个值"
      case $1 in
        --container) container=$2 ;;
        --remote-setup) remote_setup=$2 ;;
      esac
      shift 2 ;;
    -h|--help)
      echo '用法：build_console.sh [--with-install-check|--skip-install-check] [--check-interfaces --container NAME --remote-setup /path/to/setup.bash]'
      echo '交互终端将询问是否校验 autoware.ai/install；无交互运行必须指定其中一个 install 校验选项。'
      exit 0 ;;
    *) console_die "未知参数：$1" ;;
  esac
done
if $check_interfaces; then
  [[ -n $container && -n $remote_setup ]] || console_die '接口检查需要 --container 和 --remote-setup'
  [[ $remote_setup == /* ]] || console_die '--remote-setup 必须为容器内的绝对路径'
  console_require_command docker
elif [[ -n $container || -n $remote_setup ]]; then
  console_die '--container 和 --remote-setup 需要配合 --check-interfaces'
fi
console_source_ros
console_require_command catkin_make
console_require_command python3
if [[ -t 0 ]]; then
  [[ -z $install_check ]] || console_die '交互终端必须输入选择；请移除 install 接口校验参数'
  while true; do
    read -r -p '是否校验 autoware.ai/install 接口产物？[y/n] ' install_check ||
      console_die '未收到选择，构建已取消'
    case $install_check in
      y|Y) install_check=yes; break ;;
      n|N) install_check=no; break ;;
      *) echo '请输入 y 或 n。' >&2 ;;
    esac
  done
else
  [[ -n $install_check ]] || console_die '无交互终端必须指定 --with-install-check 或 --skip-install-check'
fi
if [[ $install_check == yes ]]; then
  install_root=${CONSOLE_INTERFACE_INSTALL_ROOT:-$workspace/../autoware.ai/install}
  install_root=$(realpath -m -- "$install_root")
  [[ -d $install_root ]] || console_die "接口产物目录不存在：$install_root；可设置 CONSOLE_INTERFACE_INSTALL_ROOT"
  python3 "$workspace/validate_interface_artifacts.py" \
    --source-root "$workspace/src" \
    --install-root "$install_root"
fi
python_executable=$(command -v python3)
cmake_args=(-DCMAKE_BUILD_TYPE=Release "-DPYTHON_EXECUTABLE=$python_executable" -DCATKIN_ENABLE_TESTING=OFF)
if [[ -n ${PCL_DIR:-} ]]; then
  pcl_dir=$(realpath -m -- "$PCL_DIR")
  [[ -d $pcl_dir ]] || console_die "PCL_DIR 目录不存在：$pcl_dir"
  cmake_args+=("-DPCL_DIR=$pcl_dir")
fi
cd -- "$workspace"
catkin_make -j2 -l2 "${cmake_args[@]}"
if $check_interfaces; then
  [[ -r $workspace/devel/setup.bash ]] || console_die "构建环境脚本不存在：$workspace/devel/setup.bash"
  source "$workspace/devel/setup.bash"
  "$python_executable" "$workspace/check_interfaces.py" --container "$container" --remote-setup "$remote_setup"
fi
