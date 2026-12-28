#!/usr/bin/env python3
"""Probe vehicle gateway frames for envelope msg_type / payload _type."""
import json
import os
import socket
import struct
import sys
import time

HOST = os.environ.get("ANT_VEHICLE_HOST", "192.168.2.111")
PORT = int(os.environ.get("ANT_VEHICLE_PORT", "9100"))
MAGIC = b"\xaa\x55"


def main():
    target = sys.argv[1] if len(sys.argv) > 1 else "/forklift_perception/operating_condition_status"
    seconds = float(sys.argv[2]) if len(sys.argv) > 2 else 8.0
    sock = socket.create_connection((HOST, PORT), timeout=5)
    sock.settimeout(0.5)

    def send(obj, channel=1):
        body = json.dumps(obj, separators=(",", ":")).encode()
        sock.sendall(MAGIC + struct.pack(">I", len(body)) + bytes([channel]) + b"\x00" * 9 + body)

    send({"topic": "/ant_ui/link", "op": "ping", "msg_type": "ant_ui/Ping",
          "content": {"seq": 1, "ts_ms": int(time.time() * 1000)}})

    buf = b""
    end = time.time() + seconds
    seen = {}
    samples = {}
    while time.time() < end:
        try:
            chunk = sock.recv(65536)
        except socket.timeout:
            continue
        if not chunk:
            break
        buf += chunk
        while len(buf) >= 16:
            length = struct.unpack(">I", buf[2:6])[0]
            if len(buf) < 16 + length:
                break
            body = buf[16:16 + length]
            buf = buf[16 + length:]
            try:
                env = json.loads(body)
            except Exception:
                continue
            op = env.get("op")
            if op == "pong":
                print("pong capabilities:", env.get("content", {}).get("capabilities"))
                continue
            if op != "publish":
                continue
            topic = env.get("topic")
            key = (topic, env.get("msg_type"))
            seen[key] = seen.get(key, 0) + 1
            if topic == target and topic not in samples:
                samples[topic] = (env.get("msg_type"), body[:4000])
    for (topic, mt), n in sorted(seen.items()):
        print("%5d  %-70s  msg_type=%s" % (n, topic, mt))
    for topic, (mt, snippet) in samples.items():
        print("\nSAMPLE", topic, "envelope msg_type=", mt)
        print(snippet.decode("utf-8", "replace"))
    sock.close()


if __name__ == "__main__":
    main()
