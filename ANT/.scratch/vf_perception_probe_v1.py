#!/usr/bin/env python3
"""Probe perception RPC over a v1 (8-byte-header) connection, like ant_ui after v1 fallback."""
import json
import os
import socket
import struct
import time
import uuid

HOST = os.environ.get("ANT_VEHICLE_HOST", "192.168.2.111")
PORT = int(os.environ.get("ANT_VEHICLE_PORT", "9100"))
MAGIC = b"\xaa\x55"


def main():
    sock = socket.create_connection((HOST, PORT), timeout=5)
    sock.settimeout(0.25)
    buf = b""

    def send(obj):
        body = json.dumps(obj, separators=(",", ":")).encode()
        sock.sendall(MAGIC + struct.pack(">I", len(body)) + b"\x00\x00" + body)

    def next_envs(end):
        nonlocal buf
        while time.time() < end:
            try:
                chunk = sock.recv(65536)
            except socket.timeout:
                continue
            if not chunk:
                return
            buf += chunk
            while len(buf) >= 8:
                length = struct.unpack(">I", buf[2:6])[0]
                # v1 detection: byte 6 == 0 - our own connection is v1
                if len(buf) < 8 + length:
                    break
                body = buf[8:8 + length]
                buf = buf[8 + length:]
                try:
                    yield json.loads(body)
                except Exception:
                    pass

    send({"topic": "/ant_ui/link", "op": "ping", "msg_type": "ant_ui/Ping",
          "content": {"seq": 1, "ts_ms": int(time.time() * 1000)}})
    for e in next_envs(time.time() + 5):
        if e.get("op") == "pong":
            print("v1 CAPS:", e.get("content", {}).get("capabilities"))
            break

    rid = "v1probe-" + uuid.uuid4().hex[:8]
    send({"topic": "/ant_ui/perception/rpc", "op": "subscribe", "msg_type": "ant_ui/Perception",
          "content": {"kind": "request", "protocol": 1, "id": rid, "method": "hello",
                      "params": {"protocol": 1, "model_schema": 2, "client": "ant_ui",
                                 "features": ["runtime-read", "runtime-write", "cloud-preview"]}}})
    end = time.time() + 4
    for e in next_envs(end):
        c = e.get("content", {})
        if isinstance(c, dict) and c.get("id") == rid:
            print("v1 HELLO REPLY:", json.dumps(c, ensure_ascii=False)[:1500])
            return
    print("v1 HELLO: no reply")
    sock.close()


if __name__ == "__main__":
    main()
