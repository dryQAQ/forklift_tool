#!/usr/bin/env python3
"""生成协议 v1 的跨语言黄金样例（C++ 与 Python 共用一份 JSON）。

用法：
    python3 tools/gen_protocol_golden.py > test/data/protocol_golden.json

输出结构：
[
  {"name": "...", "body": "<原始 JSON 文本>", "reserved": 0,
   "frame_hex": "AA55....", "note": "..."}
]

为什么用"共享样例"而不是各自断言：
两套实现对同一字节序列的期望必须一致；任何一方改动格式，样例就会失配，
比"两边各自写测试、都通过但互不兼容"可靠得多。
"""
import json
import struct

MAGIC = b"\xAA\x55"
HEADER = struct.Struct(">2sIH")


def encode(body: bytes, reserved: int = 0) -> bytes:
    return HEADER.pack(MAGIC, len(body), reserved) + body


def body_json(payload: dict) -> bytes:
    return json.dumps(payload, ensure_ascii=False, separators=(",", ":")).encode("utf-8")


CASES = []


def add(name, payload, reserved=0, note=""):
    body = body_json(payload)
    CASES.append({
        "name": name,
        "body": body.decode("utf-8"),
        "reserved": reserved,
        "frame_hex": encode(body, reserved).hex().upper(),
        "note": note,
    })


add("minimal", {
    "topic": "/chassis/battery",
    "op": "publish",
    "msg_type": "custom_msgs/BatteryState",
    "content": {"mode": "data", "voltage": 48.2, "percent": 86},
}, note="最小可用 body：四个外层字段 + content.mode=data")

add("utf8-chinese", {
    "topic": "/map/current",
    "op": "add",
    "msg_type": "ant_ui/MapMeta",
    "content": {"mode": "data", "name": "A区仓库", "note": "库位16"},
}, note="中文必须按 UTF-8 传输，长度按字节数")

add("empty-content", {
    "topic": "/ant_ui/link",
    "op": "subscribe",
    "msg_type": "ant_ui/Subscribe",
    "content": {},
}, note="控制帧没有外层 mode；空对象 content")

add("file-path", {
    "topic": "/map/current",
    "op": "add",
    "msg_type": "ant_ui/MapFile",
    "content": {"mode": "file", "filepath": "/home/robot/work/MAPS/a.map"},
}, note="文件模式：content.mode=file + content.filepath（车体路径）")

add("reserved-nonzero", {
    "topic": "/nav/pose",
    "op": "publish",
    "msg_type": "geometry_msgs/PoseStamped",
    "content": {"mode": "data", "x": 1.0, "y": 2.0, "yaw": 0.5},
}, reserved=7, note="reserved 非 0 时接收端必须原样回显（预留字段）")

add("ping", {
    "topic": "/ant_ui/link",
    "op": "ping",
    "msg_type": "ant_ui/Ping",
    "content": {"seq": 12, "ts_ms": 1731900000123},
}, note="v1.1 心跳")

add("pong", {
    "topic": "/ant_ui/link",
    "op": "pong",
    "msg_type": "ant_ui/Pong",
    "content": {"seq": 12, "ts_ms": 1731900000126, "rx_frames": 10231, "dropped": 0},
}, note="v1.1 心跳应答（带链路统计）")

add("subscribe-control", {
    "topic": "/ant_ui/link",
    "op": "subscribe",
    "msg_type": "ant_ui/Subscribe",
    "content": {"topics": ["/task/state/vehicle", "/current_pose"], "rate_hz": {"*": 5}},
}, note="v1.1 订阅控制")

# 4 MiB 边界不放进共享样例：hex 会让仓库多出 8 MB，
# 且长度上限由两端各自的内存内测试覆盖（见 protocol_test.cpp / test_protocol_interop.py）。


def main():
    print(json.dumps(CASES, ensure_ascii=False, indent=1))


if __name__ == "__main__":
    main()
