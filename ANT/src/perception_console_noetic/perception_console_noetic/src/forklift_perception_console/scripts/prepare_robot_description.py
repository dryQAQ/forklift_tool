#!/usr/bin/env python3
"""Expand a Console-local URDF without changing its visual geometry or pose.

展开本地 xacro，校验资源路径，严格保留 URDF 的 origin/rpy/scale。
Only stdout contains URDF, for roslaunch's /robot_description_console parameter.
"""
import math
import os
from pathlib import Path
import shutil
import subprocess
import sys
import urllib.parse
import xml.etree.ElementTree as ET

import rospkg
from urdf_parser_py.urdf import URDF


def resolve_mesh(filename, model, param_root):
    """Resolve a local mesh URI; return its absolute readable path.

    解析相对、file 或 package 路径；旧容器 PARAM 路径只在本地不存在时映射。
    """
    parsed = urllib.parse.urlparse(filename)
    if parsed.scheme == "package":
        if not parsed.netloc:
            raise ValueError("package mesh URI 缺少包名：%s" % filename)
        package = Path(rospkg.RosPack().get_path(parsed.netloc))
        resolved = package / urllib.parse.unquote(parsed.path).lstrip("/")
    elif parsed.scheme == "file":
        if parsed.netloc not in ("", "localhost"):
            raise ValueError("file mesh URI 必须指向本机：%s" % filename)
        resolved = Path(urllib.parse.unquote(parsed.path))
        if not resolved.is_absolute():
            resolved = model.parent / resolved
        if not resolved.is_file():
            try:
                relative = resolved.relative_to("/home/autoware/work/PARAM")
            except ValueError:
                pass
            else:
                resolved = param_root / relative
    elif parsed.scheme:
        raise ValueError("当前 Console 要求本地 mesh 资源：%s" % filename)
    else:
        resolved = Path(filename)
        if not resolved.is_absolute():
            resolved = model.parent / resolved
    resolved = resolved.resolve()
    if not resolved.is_file() or not os.access(str(resolved), os.R_OK):
        raise ValueError("mesh 文件不存在或不可读：%s -> %s" % (filename, resolved))
    return resolved


def validate_urdf(xml):
    """Check the URDF parser and link tree before RViz starts; return the XML root.

    启动前校验 URDF 和 link 树，不重写任何几何、材质或变换。
    """
    root = ET.fromstring(xml)
    if root.tag != "robot" or not root.get("name", "").strip():
        raise ValueError("URDF 根节点必须是带 name 的 robot")
    model = URDF.from_xml_string(xml)
    link_names = [link.name for link in model.links]
    joint_names = [joint.name for joint in model.joints]
    if not link_names or len(set(link_names)) != len(link_names):
        raise ValueError("URDF link 为空或名称重复")
    if len(set(joint_names)) != len(joint_names):
        raise ValueError("URDF joint 名称重复")
    children = set()
    for joint in model.joints:
        if joint.parent not in model.link_map or joint.child not in model.link_map:
            raise ValueError("URDF joint %s 引用了不存在的 link" % joint.name)
        if joint.child in children:
            raise ValueError("URDF link %s 存在多个父 joint" % joint.child)
        children.add(joint.child)
    first = model.get_root()
    visited = set()
    pending = [first]
    while pending:
        link = pending.pop()
        if link in visited:
            raise ValueError("URDF link 树存在环")
        visited.add(link)
        pending.extend(child for _, child in model.child_map.get(link, []))
    if len(visited) != len(link_names):
        raise ValueError("URDF link 树未连通或存在环")
    for element, attributes in (("origin", ("xyz", "rpy")), ("mesh", ("scale",))):
        for item in root.iter(element):
            for attribute in attributes:
                if attribute not in item.attrib:
                    continue
                values = [float(value) for value in item.get(attribute).split()]
                if len(values) != 3 or not all(math.isfinite(value) for value in values):
                    raise ValueError("URDF %s.%s 必须包含三个有限数值" % (element, attribute))
    return root


def prepare_description(model, param_root):
    """Expand the input file and normalize mesh URIs; return valid URDF text.

    输入模型与 PARAM 目录，返回供 RobotModel 使用的 URDF；不读取车辆 YAML。
    """
    model = Path(model).expanduser().resolve()
    param_root = Path(param_root).expanduser().resolve()
    if not param_root.is_dir() or not os.access(str(param_root), os.R_OK | os.X_OK):
        raise ValueError("PARAM 目录不存在或不可读：%s" % param_root)
    if not model.is_file() or not os.access(str(model), os.R_OK):
        raise ValueError("车辆模型文件不存在或不可读：%s" % model)
    xacro = shutil.which("xacro")
    if not xacro:
        raise ValueError("找不到 xacro 命令；请先 source 对应 ROS 环境")
    result = subprocess.run(
        [xacro, str(model), "param_root:=" + str(param_root)],
        stdout=subprocess.PIPE, stderr=subprocess.PIPE,
        universal_newlines=True, check=False)
    if result.returncode:
        raise ValueError("无法展开模型 %s：%s" % (
            model, result.stderr.strip() or "xacro 返回状态 %d" % result.returncode))
    try:
        root = validate_urdf(result.stdout)
    except Exception as error:
        raise ValueError("无效 URDF（%s）：%s" % (model, error)) from error
    for mesh in root.iter("mesh"):
        filename = mesh.get("filename", "").strip()
        if not filename:
            raise ValueError("URDF mesh filename 为空：%s" % model)
        mesh.set("filename", resolve_mesh(filename, model, param_root).as_uri())
    return ET.tostring(root, encoding="unicode")


def main():
    """Print only prepared XML on success; report startup failures on stderr.

    成功返回 0 并输出 XML；失败返回 1，roslaunch 不启动 Console。
    """
    if len(sys.argv) != 3:
        print("用法：prepare_robot_description.py MODEL_PATH PARAM_ROOT", file=sys.stderr)
        return 1
    try:
        description = prepare_description(sys.argv[1], sys.argv[2])
    except Exception as error:
        print("Console 车辆模型校验失败：%s" % error, file=sys.stderr)
        return 1
    sys.stdout.write(description)
    return 0


if __name__ == "__main__":
    sys.exit(main())
