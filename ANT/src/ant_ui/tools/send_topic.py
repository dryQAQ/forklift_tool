#!/usr/bin/env python3
"""按协议 v1 向 ant_ui 发送话题数据（仅标准库）。

帧格式（大端）：magic AA 55 | body_length uint32 | reserved uint16(0) | JSON body
数据/文件模式放在 content.mode；外层没有 mode。
"""
import argparse
import json
import socket
import struct
import sys
import time

MAGIC = b"\xAA\x55"
HEADER = struct.Struct(">2sIH")


def encode(body: bytes, reserved: int = 0) -> bytes:
    return HEADER.pack(MAGIC, len(body), reserved) + body


def build_body(topic: str, op: str, msg_type: str, content):
    return json.dumps(
        {"topic": topic, "op": op, "msg_type": msg_type, "content": content},
        ensure_ascii=False,
        separators=(",", ":"),
    ).encode("utf-8")


def main() -> int:
    parser = argparse.ArgumentParser(description="向 ant_ui 发送协议 v1 帧")
    parser.add_argument("--host", default="127.0.0.1")
    parser.add_argument("--port", type=int, default=9201)
    parser.add_argument("--topic", default="/chassis/battery")
    parser.add_argument("--op", default="publish", choices=["publish", "subscribe", "add"])
    parser.add_argument("--mode", default="data", choices=["data", "file"])
    parser.add_argument("--msg-type", dest="msg_type", default="custom_msgs/BatteryState")
    parser.add_argument("--json", dest="json_text", default='{"voltage":48.2,"percent":86}')
    parser.add_argument("--content", dest="content_path", help="mode=file 时的文件路径")
    parser.add_argument("--interval", type=float, default=0.0, help="重复发送间隔（秒）")
    parser.add_argument("--count", type=int, default=1, help="发送次数，0 表示不限")
    args = parser.parse_args()

    if args.mode == "file":
        if not args.content_path:
            parser.error("mode=file 需要 --content <路径>")
        if args.op == "subscribe":
            parser.error("subscribe 帧没有 mode/filepath")
        content = {"mode": "file", "filepath": args.content_path}
    else:
        try:
            content = json.loads(args.json_text)
        except json.JSONDecodeError as exc:
            parser.error(f"--json 解析失败：{exc}")
        if args.op in ("publish", "add"):
            if not isinstance(content, dict):
                parser.error("publish/add 的 content 必须是 JSON object（mode 放在 content 里）")
            content = dict(content)
            content["mode"] = "data"

    body = build_body(args.topic, args.op, args.msg_type, content)
    frame = encode(body)

    try:
        with socket.create_connection((args.host, args.port), timeout=5) as sock:
            print(f"已连接 {args.host}:{args.port}，帧大小 {len(frame)} 字节", flush=True)
            sent = 0
            while args.count == 0 or sent < args.count:
                sock.sendall(frame)
                sent += 1
                print(f"[{sent}] {args.topic} {args.op}/{args.mode} {len(body)}B", flush=True)
                if args.interval > 0 and (args.count == 0 or sent < args.count):
                    time.sleep(args.interval)
    except OSError as exc:
        print(f"发送失败：{exc}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
