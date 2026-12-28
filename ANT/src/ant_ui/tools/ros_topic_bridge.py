#!/usr/bin/env python3
"""ROS 话题 → ant_ui 协议 TCP 桥接（隔离层 + 适配层）。

ant_ui 不直接连接 ROS master；本脚本订阅指定话题，把消息适配成协议 v1
JSON body，再通过 TCP 发给 ant_ui（或任意同协议接收端）。

帧格式（大端）：
    帧头识别 2 字节 AA 55 | body 长度 4 字节 | 预留 2 字节 | JSON body

body：
    {"topic": "/chassis/battery", "op": "publish",
     "msg_type": "custom_msgs/BatteryState",
     "content": {"mode": "data", ...}}

用法：
    rosrun ant_ui ros_topic_bridge.py \
        --topic /chassis/battery:custom_msgs/BatteryState \
        --topic /perception/objects:custom_msgs/ObjectArray \
        --host 127.0.0.1 --port 9201
"""
import argparse
import base64
import json
import socket
import struct
import sys
import threading
import time

import rospy
from roslib.message import get_message_class

MAGIC = b"\xAA\x55"
HEADER = struct.Struct(">2sIH")
MAX_RECONNECT_DELAY = 5.0


def encode_frame(body: bytes, reserved: int = 0) -> bytes:
    return HEADER.pack(MAGIC, len(body), reserved & 0xFFFF) + body


def to_jsonable(value):
    """把 ROS 消息递归转换为可 JSON 序列化的结构。"""
    if value is None or isinstance(value, (bool, int, float, str)):
        return value
    if isinstance(value, (bytes, bytearray)):
        return {"__bytes_base64__": base64.b64encode(bytes(value)).decode("ascii")}
    if hasattr(value, "secs") and hasattr(value, "nsecs"):
        return {"secs": int(value.secs), "nsecs": int(value.nsecs)}
    if isinstance(value, (list, tuple)):
        return [to_jsonable(item) for item in value]
    if hasattr(value, "tolist"):
        return to_jsonable(value.tolist())
    if hasattr(value, "__slots__") and hasattr(value, "_slot_types"):
        result = {}
        for slot in value.__slots__:
            if slot == "_connection_header":
                continue
            try:
                result[slot] = to_jsonable(getattr(value, slot))
            except AttributeError:
                continue
        return result
    return str(value)


class FrameSender:
    """按需建立 TCP 连接，断线后指数退避重连。"""

    def __init__(self, host: str, port: int):
        self._host = host
        self._port = port
        self._socket = None
        self._lock = threading.Lock()
        self._next_retry = 0.0
        self._delay = 0.2

    def _connect_locked(self) -> bool:
        now = time.monotonic()
        if now < self._next_retry:
            return False
        try:
            sock = socket.create_connection((self._host, self._port), timeout=3)
            sock.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
            self._socket = sock
            self._delay = 0.2
            rospy.loginfo("已连接 %s:%d", self._host, self._port)
            return True
        except OSError as exc:
            self._next_retry = now + self._delay
            self._delay = min(self._delay * 2, MAX_RECONNECT_DELAY)
            rospy.logwarn_throttle(5.0, "连接 %s:%d 失败：%s", self._host, self._port, exc)
            return False

    def send(self, frame: bytes) -> bool:
        with self._lock:
            if self._socket is None and not self._connect_locked():
                return False
            try:
                self._socket.sendall(frame)
            except OSError as exc:
                rospy.logwarn("发送失败，将重连：%s", exc)
                try:
                    self._socket.close()
                except OSError:
                    pass
                self._socket = None
                self._next_retry = time.monotonic() + 0.2
                return False
            return True

    def close(self):
        with self._lock:
            if self._socket is not None:
                try:
                    self._socket.close()
                except OSError:
                    pass
                self._socket = None


def parse_topic_spec(text: str):
    """解析 '/topic:pkg/Type' 或 '/topic'（后者尝试从 ROS master 推断）。"""
    if ":" in text:
        topic, msg_type = text.split(":", 1)
        topic = topic.strip()
        msg_type = msg_type.strip()
        if not topic or not msg_type:
            raise argparse.ArgumentTypeError(f"话题参数无效：{text}")
        return topic, msg_type
    topic = text.strip()
    if not topic:
        raise argparse.ArgumentTypeError("话题不能为空")
    return topic, None


def infer_msg_type(topic: str):
    try:
        return rospy.get_param(rospy.resolve_name(topic) + "/type", None)
    except Exception:  # noqa: BLE001 - master 不可用时按推断失败处理
        return None


def main() -> int:
    parser = argparse.ArgumentParser(description="ROS 话题 → 协议 TCP 桥接")
    parser.add_argument("--host", default="127.0.0.1", help="ant_ui 监听地址")
    parser.add_argument("--port", type=int, default=9201, help="ant_ui 监听端口")
    parser.add_argument("--topic", action="append", default=[],
                        type=parse_topic_spec, metavar="/topic:pkg/Type",
                        help="可重复；省略 :pkg/Type 时尝试从 master 推断")
    parser.add_argument("--topics-file", help="JSON 文件：[{\"topic\":…,\"msg_type\":…}]")
    parser.add_argument("--op", default="publish", choices=["publish", "subscribe", "add"])
    parser.add_argument("--mode", default="data", choices=["data", "file"])
    parser.add_argument("--queue-size", type=int, default=10)
    parser.add_argument("--reserved", type=int, default=0, help="帧头预留字段")
    args = parser.parse_args()

    specs = list(args.topic)
    if args.topics_file:
        with open(args.topics_file, "r", encoding="utf-8") as handle:
            for entry in json.load(handle):
                specs.append((entry["topic"], entry.get("msg_type")))
    if not specs:
        parser.error("至少需要一个 --topic 或 --topics-file")

    rospy.init_node("ant_ui_topic_bridge", anonymous=True)
    sender = FrameSender(args.host, args.port)
    subscriptions = []

    for topic, msg_type in specs:
        if msg_type is None:
            msg_type = infer_msg_type(topic)
        if not msg_type:
            rospy.logerr("无法确定 %s 的消息类型，请写成 %s:pkg/Type", topic, topic)
            return 2
        message_class = get_message_class(msg_type)
        if message_class is None:
            rospy.logerr("无法加载消息类型 %s", msg_type)
            return 2

        def callback(message, _topic=topic, _type=msg_type):
            content = to_jsonable(message)
            if not isinstance(content, dict):
                content = {"value": content}
            content = dict(content)
            if args.op != "subscribe":
                content["mode"] = args.mode
                if args.mode == "file":
                    filepath = content.get("filepath") or content.get("data")
                    if not isinstance(filepath, str) or not filepath.strip():
                        rospy.logwarn("mode=file 需要消息里有 filepath 字段，已跳过")
                        return
                    content = {"mode": "file", "filepath": filepath.strip()}
            body = json.dumps(
                {
                    "topic": _topic,
                    "op": args.op,
                    "msg_type": _type,
                    "content": content,
                },
                ensure_ascii=False,
                separators=(",", ":"),
            ).encode("utf-8")
            sender.send(encode_frame(body, args.reserved))

        subscriptions.append(
            rospy.Subscriber(topic, message_class, callback, queue_size=args.queue_size))
        rospy.loginfo("订阅 %s (%s)", topic, msg_type)

    rospy.loginfo("桥接就绪：TCP %s:%d，%d 个话题", args.host, args.port, len(subscriptions))
    try:
        rospy.spin()
    except KeyboardInterrupt:
        pass
    finally:
        sender.close()
    return 0


if __name__ == "__main__":
    sys.exit(main())
