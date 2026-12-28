#!/usr/bin/env python3
"""Validate local ROS interface sources against an external install space."""
import argparse
import re
import sys
from pathlib import Path

PACKAGES = (
    "autoware_msgs",
    "forklift_perception_business",
    "forklift_3d_protection",
    "op_trajectory_evaluator_v2",
    "warehouse_msgs",
)
# 部分镜像只放行明确列出的接口；其余四包仍严格比较全集。
# Limit partial mirrors to an explicit allowlist; compare the other four packages strictly.
PARTIAL_PACKAGE_INTERFACES = {
    "warehouse_msgs": frozenset({"msg:warehouse_msgs/OrderState"}),
}
MD5_RE = re.compile(r"_md5sum\s*=\s*['\"]([0-9a-f]{32})['\"]")


def validate_partial_sources(source_root):
    """检查必需镜像源码；缺少时抛错。 / Reject missing required mirror sources."""
    for interfaces in PARTIAL_PACKAGE_INTERFACES.values():
        for key in interfaces:
            kind, name = key.split(":", 1)
            package, interface = name.split("/", 1)
            path = source_root / package / kind / (interface + "." + kind)
            if not path.is_file():
                raise RuntimeError("必需的本地接口源码不存在：%s" % path)


def local_md5s(source_root):
    """输入源码根目录，返回接口 MD5。 / Compute MD5s from a source root."""
    validate_partial_sources(source_root)
    try:
        import genmsg
        import genmsg.gentools
        import genmsg.msg_loader
        import rospkg
    except ImportError as exc:
        raise RuntimeError("无法加载 genmsg/rospkg，请先 source /opt/ros/noetic/setup.bash: %s" % exc)
    ctx = genmsg.MsgContext.create_default()
    paths = {p: [str(Path(rospkg.RosPack().get_path(p)) / "msg")] for p in rospkg.RosPack().list()}
    for package in PACKAGES:
        package_root = source_root / package
        paths[package] = [str(package_root / "msg")]
    result = {}
    for package in PACKAGES:
        package_root = source_root / package
        for kind, directory, suffix in (("msg", package_root / "msg", ".msg"), ("srv", package_root / "srv", ".srv")):
            for path in sorted(directory.glob("*" + suffix)):
                name = package + "/" + path.stem
                if kind == "msg":
                    spec = genmsg.msg_loader.load_msg_by_type(ctx, name, paths)
                else:
                    spec = genmsg.msg_loader.load_srv_from_file(ctx, str(path), name)
                genmsg.msg_loader.load_depends(ctx, spec, paths)
                result[kind + ":" + name] = genmsg.gentools.compute_md5(ctx, spec)
    return result


def installed_md5s(install_root):
    """读取生成接口，返回 MD5 和错误项。 / Read generated MD5s and artifact errors."""
    result = {}
    missing = []
    for package in PACKAGES:
        package_root = install_root / package
        python_roots = sorted(package_root.glob("lib/python*/site-packages") , reverse=True)
        if not python_roots:
            missing.append(package + " (Python generated artifacts missing)")
            continue
        site = python_roots[0] / package
        for kind, suffix in (("msg", "msg"), ("srv", "srv")):
            directory = site / kind
            if not directory.is_dir():
                continue
            for path in sorted(directory.glob("_*.py")):
                if path.name == "__init__.py":
                    continue
                key = kind + ":" + package + "/" + path.stem[1:]
                allowed = PARTIAL_PACKAGE_INTERFACES.get(package)
                if allowed is not None and key not in allowed:
                    continue
                matches = MD5_RE.findall(path.read_text(errors="replace"))
                if not matches:
                    missing.append(str(path))
                    continue
                # Message files have one md5; generated service files end with the service md5.
                result[key] = matches[-1]
    return result, missing


def compare_interfaces(local, installed):
    """返回缺失/不匹配及多余接口。 / Return missing/mismatched and extra interfaces."""
    bad = []
    for key, expected in sorted(local.items()):
        actual = installed.get(key)
        if actual is None:
            bad.append((key, expected, "缺少"))
        elif actual != expected:
            bad.append((key, expected, actual))
    extras = sorted(set(installed) - set(local))
    return bad, extras


def main():
    """解析校验路径并返回退出码。 / Validate supplied roots and return an exit status."""
    parser = argparse.ArgumentParser(description="校验本地接口源码与 autoware.ai/install 生成产物的 MD5")
    parser.add_argument("--source-root", required=True, type=Path)
    parser.add_argument("--install-root", required=True, type=Path)
    args = parser.parse_args()
    for package in PACKAGES:
        if not (args.source_root / package / "package.xml").is_file():
            parser.error("本地接口包不存在：%s" % (args.source_root / package))
        if not (args.install_root / package).is_dir():
            parser.error("外部安装包不存在：%s" % (args.install_root / package))
    try:
        local = local_md5s(args.source_root)
        installed, missing = installed_md5s(args.install_root)
    except RuntimeError as exc:
        print("接口校验失败：%s" % exc, file=sys.stderr)
        return 2
    bad, extras = compare_interfaces(local, installed)
    if missing or bad or extras:
        print("接口源码与外部产物不一致：", file=sys.stderr)
        for item in missing:
            print("  缺少产物：%s" % item, file=sys.stderr)
        for key, expected, actual in bad:
            print("  %s: 本地=%s 外部=%s" % (key, expected, actual), file=sys.stderr)
        for key in extras:
            print("  外部多余产物：%s" % key, file=sys.stderr)
        return 1
    print("接口校验通过：%d 个消息/服务与 %s 一致" % (len(local), args.install_root))
    return 0


if __name__ == "__main__":
    sys.exit(main())
