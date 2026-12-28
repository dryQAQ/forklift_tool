#!/usr/bin/env python3
"""协议 v1 全场景示例生成器（仅标准库，不依赖 ROS）。

覆盖：publish / subscribe / add × data / file，四个模块路由，
以及各类非法请求。数据/文件模式写在 content.mode，外层没有 mode。
可打印帧字节或直接发送到 ant_ui 端口。

用法：
    python3 protocol_examples.py --list
    python3 protocol_examples.py --dump publish_battery
    python3 protocol_examples.py --dump-all
    python3 protocol_examples.py --send-all --host 127.0.0.1 --port 9201
    python3 protocol_examples.py --send-invalid --port 9201
"""
import argparse
import json
import socket
import struct
import sys

MAGIC = b"\xAA\x55"
HEADER = struct.Struct(">2sIH")
RESERVED = 0

# name, 期望路由模块, topic, op, mode（仅展示；数据帧放在 content 里）, msg_type, content
CASES = [
    ("publish_battery", "部署工具", "/chassis/battery", "publish", "data",
     "custom_msgs/BatteryState", {"voltage": 48.2, "percent": 86, "charging": False}),
    ("publish_nav_pose", "部署工具", "/nav/current_pose", "publish", "data",
     "geometry_msgs/PoseStamped",
     {"header": {"frame_id": "map"}, "pose": {"position": {"x": 12.4, "y": 6.2, "z": 0.0}}}),
    ("publish_map_file", "部署工具", "/map/current", "publish", "file",
     "nav_msgs/OccupancyGrid", "/tmp/ant_ui_example_map.json"),
    ("publish_calib", "标定工具", "/calib/board", "publish", "data",
     "custom_msgs/CalibBoard",
     {"board_id": "CB-01", "distance": 2.5, "offset_x": 0.01, "offset_y": -0.02}),
    ("publish_calib_file", "标定工具", "/calib/result", "publish", "file",
     "custom_msgs/CalibResult", "/tmp/ant_ui_example_calib.yaml"),
    ("publish_tool1", "工具1", "/tool1/data", "publish", "data",
     "std_msgs/String", {"text": "hello tool1"}),
    ("publish_tool2", "工具2", "/tool2/data", "publish", "data",
     "std_msgs/String", {"text": "hello tool2"}),
    ("publish_unknown_prefix", "部署工具", "/vendor/status", "publish", "data",
     "std_msgs/String", {"text": "unmatched prefix"}),
    ("subscribe_battery", "部署工具", "/chassis/battery", "subscribe", "data",
     "custom_msgs/BatteryState", {}),
    ("subscribe_calib", "标定工具", "/calib/board", "subscribe", "data",
     "custom_msgs/CalibBoard", {}),
    ("subscribe_map", "部署工具", "/map/current", "subscribe", "data",
     "nav_msgs/OccupancyGrid", {}),
    ("add_node", "部署工具", "/map/node", "add", "data",
     "custom_msgs/Node", {"id": "B0007", "type": "pick", "x": 12.4, "y": 6.2, "yaw": 0.0}),
    ("add_route", "部署工具", "/map/route", "add", "data",
     "custom_msgs/Route", {"id": "R-12", "from": "B0007", "to": "B0008"}),
    ("add_file", "工具1", "/tool1/config", "add", "file",
     "custom_msgs/ToolConfig", "/tmp/ant_ui_example_config.json"),
]

# name, 说明, 原始 body（用于构造非法请求）
INVALID_CASES = [
    ("invalid_missing_content", "缺少 content 字段",
     '{"topic":"/chassis/battery","op":"publish",'
     '"msg_type":"custom_msgs/BatteryState"}'),
    ("invalid_topic_no_slash", "topic 缺少前导 /",
     '{"topic":"chassis/battery","op":"publish",'
     '"msg_type":"custom_msgs/BatteryState","content":{"mode":"data"}}'),
    ("invalid_topic_empty", "topic 只有 /",
     '{"topic":"/","op":"publish",'
     '"msg_type":"custom_msgs/BatteryState","content":{"mode":"data"}}'),
    ("invalid_op", "op 不是枚举值",
     '{"topic":"/chassis/battery","op":"delete",'
     '"msg_type":"custom_msgs/BatteryState","content":{"mode":"data"}}'),
    ("invalid_msg_type", "msg_type 缺少 pkg/ 前缀",
     '{"topic":"/chassis/battery","op":"publish",'
     '"msg_type":"BatteryState","content":{"mode":"data"}}'),
    ("invalid_data_string_content", "publish 的 content 不是 object",
     '{"topic":"/chassis/battery","op":"publish",'
     '"msg_type":"custom_msgs/BatteryState","content":"plain string"}'),
    ("invalid_file_missing_filepath", "content.mode=file 但缺少 filepath",
     '{"topic":"/map/current","op":"publish",'
     '"msg_type":"nav_msgs/OccupancyGrid","content":{"mode":"file"}}'),
    ("invalid_file_empty_filepath", "content.mode=file 但 filepath 为空",
     '{"topic":"/map/current","op":"publish",'
     '"msg_type":"nav_msgs/OccupancyGrid","content":{"mode":"file","filepath":"  "}}'),
    ("invalid_not_object", "body 顶层是数组",
     '[{"topic":"/chassis/battery"}]'),
    ("invalid_broken_json", "body 不是合法 JSON",
     '{"topic":"/chassis/battery",'),
]


def compact(payload) -> bytes:
    return json.dumps(payload, ensure_ascii=False, separators=(",", ":")).encode("utf-8")


def build_body(topic, op, mode, msg_type, content) -> bytes:
    if op in ("publish", "add"):
        if mode == "file":
            filepath = content if isinstance(content, str) else (
                content.get("filepath", "") if isinstance(content, dict) else "")
            content_payload = {"mode": "file", "filepath": filepath}
        else:
            content_payload = dict(content) if isinstance(content, dict) else {"value": content}
            content_payload["mode"] = "data"
    else:
        content_payload = content
    return compact(
        {"topic": topic, "op": op, "msg_type": msg_type, "content": content_payload}
    )


def encode(body: bytes, reserved: int = RESERVED) -> bytes:
    return HEADER.pack(MAGIC, len(body), reserved) + body


def find_case(name):
    for case in CASES:
        if case[0] == name:
            return case
    return None


def hex_pretty(data: bytes, per_line: int = 16) -> str:
    lines = []
    for offset in range(0, len(data), per_line):
        chunk = data[offset:offset + per_line]
        lines.append(" ".join(f"{byte:02X}" for byte in chunk))
    return "\n".join(lines)


def print_case(case, show_hex: bool):
    name, module, topic, op, mode, msg_type, content = case
    body = build_body(topic, op, mode, msg_type, content)
    frame = encode(body)
    print(f"### {name}")
    print(f"路由模块 : {module}")
    print(f"body     : {body.decode('utf-8')}")
    print(f"body 长度: {len(body)} (0x{len(body):X})")
    print(f"帧总长   : {len(frame)}")
    print(f"帧头     : {frame[:8].hex(' ').upper()}")
    if show_hex:
        print("整帧 HEX :")
        print(hex_pretty(frame))
    print()


def print_invalid(case, show_hex: bool):
    name, reason, body_text = case
    body = body_text.encode("utf-8")
    frame = encode(body)
    print(f"### {name}")
    print(f"预期结果 : 拒绝（{reason}）")
    print(f"body     : {body_text}")
    print(f"body 长度: {len(body)}")
    print(f"帧总长   : {len(frame)}")
    print(f"帧头     : {frame[:8].hex(' ').upper()}")
    if show_hex:
        print("整帧 HEX :")
        print(hex_pretty(frame))
    print()


def send_frames(frames, host, port):
    sent = 0
    try:
        with socket.create_connection((host, port), timeout=5) as sock:
            for label, frame in frames:
                sock.sendall(frame)
                sent += 1
                print(f"[{sent}] {label} {len(frame)}B", flush=True)
    except OSError as exc:
        print(f"发送失败：{exc}", file=sys.stderr)
        return 1
    return 0


def main() -> int:
    parser = argparse.ArgumentParser(description="协议 v1 全场景示例生成器")
    parser.add_argument("--list", action="store_true", help="列出全部示例")
    parser.add_argument("--dump", metavar="NAME", help="打印一个合法示例的帧")
    parser.add_argument("--dump-invalid", metavar="NAME", help="打印一个非法示例的帧")
    parser.add_argument("--dump-all", action="store_true", help="打印全部合法示例")
    parser.add_argument("--dump-all-invalid", action="store_true", help="打印全部非法示例")
    parser.add_argument("--hex", action="store_true", help="同时输出整帧 HEX")
    parser.add_argument("--send", metavar="NAME", help="发送一个合法示例")
    parser.add_argument("--send-all", action="store_true", help="发送全部合法示例")
    parser.add_argument("--send-invalid", action="store_true", help="发送全部非法示例")
    parser.add_argument("--host", default="127.0.0.1")
    parser.add_argument("--port", type=int, default=9201)
    args = parser.parse_args()

    if args.list:
        print(f"{'名称':28} {'模块':12} op/mode")
        for name, module, topic, op, mode, _, _ in CASES:
            print(f"{name:28} {module:12} {op}/{mode}  {topic}")
        print()
        print("非法用例：")
        for name, reason, _ in INVALID_CASES:
            print(f"{name:28} {reason}")
        return 0

    if args.dump:
        case = find_case(args.dump)
        if case is None:
            print(f"未找到示例：{args.dump}", file=sys.stderr)
            return 2
        print_case(case, args.hex)
        return 0

    if args.dump_invalid:
        for case in INVALID_CASES:
            if case[0] == args.dump_invalid:
                print_invalid(case, args.hex)
                return 0
        print(f"未找到非法示例：{args.dump_invalid}", file=sys.stderr)
        return 2

    if args.dump_all or args.dump_all_invalid:
        if args.dump_all:
            for case in CASES:
                print_case(case, args.hex)
        if args.dump_all_invalid:
            for case in INVALID_CASES:
                print_invalid(case, args.hex)
        return 0

    if args.send or args.send_all or args.send_invalid:
        frames = []
        if args.send:
            case = find_case(args.send)
            if case is None:
                print(f"未找到示例：{args.send}", file=sys.stderr)
                return 2
            name, _, topic, op, mode, msg_type, content = case
            frames.append((name, encode(build_body(topic, op, mode, msg_type, content))))
        if args.send_all:
            for name, _, topic, op, mode, msg_type, content in CASES:
                frames.append((name, encode(build_body(topic, op, mode, msg_type, content))))
        if args.send_invalid:
            for name, _, body_text in INVALID_CASES:
                frames.append((name, encode(body_text.encode("utf-8"))))
        return send_frames(frames, args.host, args.port)

    parser.print_help()
    return 0


if __name__ == "__main__":
    sys.exit(main())
