#!/usr/bin/env python3
"""探测网关的下行发布：按协议帧发一条 publish，把网关回的 status 打出来。

用途：**不启动 ant_ui、不碰 ROS**，单独确认

  1. 网关到底有没有接受 `/twist_deploy` + `warehouse_msgs/KeyboardControl`；
  2. 现场实际生效的 bus.yaml 是哪一份（拒绝原因里会写网关声明的类型，
     例如「网关声明 geometry_msgs/TwistStamped」= 用户级覆盖文件还没改）。

判定口径（与网关实现一致）：

  - 收到 `state=publish-rejected` → 被判失败，`error` 里写明原因；
  - 收到 `state=published`         → String 话题成功（该类逐条回执）；
  - 什么都收不到，只有 pong        → **点动话题视为已接受**：网关对
    KeyboardControl/TwistStamped 成功时不回帧（否则 20 Hz 会把客户端日志刷爆），
    失败才回 `publish-rejected`。这是设计如此，不是掉线。

帧格式（默认 v1，8 字节头）：AA 55 | body 长度 uint32 大端 | 预留 uint16 | JSON body
`--frame v2` 时用 16 字节头：AA 55 | 长度 uint32 | channel 1 字节 | 预留 9 字节。

用法：
    python3 tools/probe_publish.py --host 192.168.1.15
    python3 tools/probe_publish.py --host 192.168.1.15 --vx 1.26 --steer-deg 90
    python3 tools/probe_publish.py --host 192.168.1.15 --type geometry_msgs/TwistStamped
    python3 tools/probe_publish.py --host 192.168.1.15 --type std_msgs/String --topic /ant_ui/command
"""
import argparse
import json
import math
import socket
import struct
import sys
import time

MAGIC = b"\xAA\x55"
HEADER_V1 = struct.Struct(">2sIH")           # 2 + 4 + 2 = 8
HEADER_V2_PREFIX = struct.Struct(">2sI")     # 2 + 4，之后 1 字节 channel + 9 字节预留

SUPPORTED_TYPES = (
    "warehouse_msgs/KeyboardControl",
    "geometry_msgs/TwistStamped",
    "std_msgs/String",
)


def encode_v1(body: bytes, reserved: int = 0) -> bytes:
    return HEADER_V1.pack(MAGIC, len(body), reserved & 0xFFFF) + body


def encode_v2(body: bytes, channel: int = 1) -> bytes:
    return (HEADER_V2_PREFIX.pack(MAGIC, len(body)) + bytes([channel & 0xFF])
            + b"\x00" * 9 + body)


def build_content(args) -> dict:
    """按消息类型组 content；结构与 ant_ui 的 TeleopEncoder 输出逐字段对齐。"""
    steer_rad = math.radians(args.steer_deg)
    if args.type == "warehouse_msgs/KeyboardControl":
        return {
            # 传输层 mode：data/file/cloud，不能与消息自身的 mode 平铺。
            "mode": "data",
            "msg": {
                "header": {"frame_id": args.frame_id},
                "twist": {
                    "linear": {"x": args.vx, "y": 0.0, "z": 0.0},
                    "angular": {"x": 0.0, "y": 0.0, "z": steer_rad},
                },
                "mode": args.mode,
                "lift": args.lift,
                "tilt": args.tilt,
                "lift_speed_percent": args.lift_percent,
                "tilt_speed_percent": args.tilt_percent,
            },
        }
    if args.type == "geometry_msgs/TwistStamped":
        content = {
            "header": {"frame_id": args.frame_id},
            "twist": {
                "linear": {"x": args.vx, "y": 0.0, "z": 0.0},
                "angular": {"x": 0.0, "y": 0.0, "z": steer_rad},
            },
        }
        if args.frame == "v2":
            content["mode"] = "data"
        return content
    # std_msgs/String：网关取 content.data
    return {"data": args.data, "mode": "data"}


def build_body(args) -> bytes:
    return json.dumps(
        {
            "topic": args.topic,
            "op": "publish",
            "msg_type": args.type,
            "content": build_content(args),
        },
        ensure_ascii=False,
        separators=(",", ":"),
    ).encode("utf-8")


def ping_body(seq: int) -> bytes:
    return json.dumps(
        {
            "topic": "/ant_ui/link",
            "op": "ping",
            "msg_type": "ant_ui/Ping",
            "content": {"seq": seq, "ts_ms": int(time.time() * 1000)},
        },
        separators=(",", ":"),
    ).encode("utf-8")


def decode_frames(buffer: bytes, header_size: int):
    """从接收缓冲里切出完整帧，返回 (帧列表, 剩余字节)。"""
    frames = []
    while True:
        if len(buffer) < header_size:
            return frames, buffer
        if buffer[:2] != MAGIC:
            return frames, b""
        (length,) = struct.unpack(">I", buffer[2:6])
        if len(buffer) < header_size + length:
            return frames, buffer
        body = buffer[header_size:header_size + length]
        frames.append(body)
        buffer = buffer[header_size + length:]


def summarize(kind: str, body: bytes) -> str:
    try:
        envelope = json.loads(body.decode("utf-8"))
    except (UnicodeDecodeError, json.JSONDecodeError):
        return f"{kind} <非 JSON，{len(body)} 字节> {body[:120]!r}"
    if not isinstance(envelope, dict):
        return f"{kind} <非对象> {body[:120]!r}"

    op = envelope.get("op", "?")
    topic = envelope.get("topic", "?")
    content = envelope.get("content") or {}
    if not isinstance(content, dict):
        content = {}

    if op == "pong":
        caps = ",".join(str(c) for c in content.get("capabilities") or [])
        topics = content.get("topics") or []
        return (f"pong  topic={topic}  capabilities=[{caps}]  "
                f"topics={len(topics)}  clients={content.get('clients')}")

    if op in ("status", "publish"):
        state = content.get("state", "?")
        error = content.get("error", "")
        line = f"status  state={state}"
        if error:
            line += f"  error={error}"
        return line

    return f"{op}  topic={topic}  content={json.dumps(content, ensure_ascii=False)[:200]}"


def main() -> int:
    parser = argparse.ArgumentParser(
        description="探测网关下行发布（不依赖 ant_ui / ROS）",
        formatter_class=argparse.ArgumentDefaultsHelpFormatter)
    parser.add_argument("--host", default="127.0.0.1", help="车体网关地址")
    parser.add_argument("--port", type=int, default=9100, help="车体网关端口")
    parser.add_argument("--topic", default="/twist_deploy", help="目标话题")
    parser.add_argument("--type", default=SUPPORTED_TYPES[0], choices=SUPPORTED_TYPES,
                        help="消息类型（必须与 bus.yaml 的 publish 段一致）")
    parser.add_argument("--frame", default="v1", choices=["v1", "v2"], help="帧格式版本")
    parser.add_argument("--hz", type=float, default=20.0, help="发送频率")
    parser.add_argument("--count", type=int, default=5, help="发送帧数")
    parser.add_argument("--wait", type=float, default=1.0,
                        help="发完后继续等回帧的秒数")
    parser.add_argument("--vx", type=float, default=0.0, help="linear.x（km/h）")
    parser.add_argument("--steer-deg", type=float, default=0.0, help="转向角（度）")
    parser.add_argument("--mode", type=int, default=1, choices=[0, 1],
                        help="KeyboardControl.mode：0 停用 / 1 控制中")
    parser.add_argument("--lift", type=int, default=2, choices=[0, 1, 2],
                        help="lift：0 下降 / 1 上升 / 2 保持")
    parser.add_argument("--tilt", type=int, default=3, choices=[0, 1, 2, 3],
                        help="tilt：0 前倾 / 1 后倾 / 2 回零 / 3 停止")
    parser.add_argument("--lift-percent", type=int, default=50, help="起升泵速 0–100")
    parser.add_argument("--tilt-percent", type=int, default=50, help="倾斜泵速 0–100")
    parser.add_argument("--frame-id", default="base_link", help="header.frame_id")
    parser.add_argument("--data", default="probe", help="std_msgs/String 的 content.data")
    parser.add_argument("--no-ping", action="store_true", help="跳过开头的 ping 握手")
    args = parser.parse_args()

    body = build_body(args)
    encode = encode_v1 if args.frame == "v1" else encode_v2
    header_size = 8 if args.frame == "v1" else 16

    print(f"目标 {args.host}:{args.port}  帧 {args.frame}  "
          f"{args.topic} <{args.type}>  {args.hz:g} Hz × {args.count}")
    print(f"body({len(body)}B): {body.decode('utf-8')}")

    try:
        sock = socket.create_connection((args.host, args.port), timeout=5)
    except OSError as exc:
        print(f"\n连接失败：{exc}", file=sys.stderr)
        return 1

    sock.settimeout(0.2)
    replies = []
    buffer = b""

    def pump(deadline: float) -> None:
        nonlocal buffer
        while time.time() < deadline:
            try:
                chunk = sock.recv(65536)
            except socket.timeout:
                continue
            except OSError:
                return
            if not chunk:
                return
            buffer += chunk
            frames, buffer = decode_frames(buffer, header_size)
            for frame in frames:
                replies.append(frame)
                print("  ← " + summarize("", frame))

    if not args.no_ping:
        sock.sendall(encode(ping_body(1)))
        pump(time.time() + 1.0)

    interval = 1.0 / args.hz if args.hz > 0 else 0.0
    for index in range(max(1, args.count)):
        try:
            sock.sendall(encode(body))
        except OSError as exc:
            print(f"\n发送失败（第 {index + 1} 帧）：{exc}", file=sys.stderr)
            sock.close()
            return 1
        pump(time.time() + min(interval, 0.05))
        if interval > 0.05:
            time.sleep(interval - 0.05)

    pump(time.time() + args.wait)
    sock.close()

    print("\n=== 判定 ===")
    rejected = [r for r in replies if b'"publish-rejected"' in r]
    published = [r for r in replies if b'"published"' in r]
    if rejected:
        print(f"被拒绝（{len(rejected)} 次）。看上面 error：")
        print("  · 「未在 bus.yaml 的 publish 段声明」→ 生效的不是你要的那份配置")
        print("  · 「类型不匹配：请求 X，网关声明 Y」→ 网关的类型与 --type 不一致")
        print("  · 「未声明为 warehouse_msgs/KeyboardControl」→ 发布器没建起来（热更新后？）")
        return 2
    if published:
        print(f"已接受并回执（{len(published)} 次）：网关侧通。")
        return 0

    print("没有收到任何 status。对 KeyboardControl/TwistStamped 这表示**已接受**：")
    print("  网关只在失败时回 publish-rejected，成功不回帧（避免 20 Hz 刷日志）。")
    print("下一步在车体确认接收端：rostopic hz /twist_deploy 应看到与 --hz 一致的频率。")
    return 0


if __name__ == "__main__":
    sys.exit(main())
