#!/usr/bin/env python3
"""Probe the vehicle gateway's perception-console RPC directly."""
import json
import os
import socket
import struct
import sys
import time
import uuid

HOST = os.environ.get("ANT_VEHICLE_HOST", "192.168.2.111")
PORT = int(os.environ.get("ANT_VEHICLE_PORT", "9100"))
MAGIC = b"\xaa\x55"


class Conn:
    def __init__(self, channel):
        self.sock = socket.create_connection((HOST, PORT), timeout=5)
        self.sock.settimeout(0.25)
        self.channel = channel
        self.buf = b""
        self.conn_meta = None

    def send_body(self, body):
        self.sock.sendall(MAGIC + struct.pack(">I", len(body)) + bytes([self.channel]) + b"\x00" * 9 + body)

    def send_json(self, obj):
        self.send_body(json.dumps(obj, separators=(",", ":")).encode())

    def recv_envs(self, deadline):
        while time.time() < deadline:
            try:
                chunk = self.sock.recv(65536)
            except socket.timeout:
                continue
            if not chunk:
                return
            self.buf += chunk
            while len(self.buf) >= 16:
                length = struct.unpack(">I", self.buf[2:6])[0]
                if len(self.buf) < 16 + length:
                    break
                body = self.buf[16:16 + length]
                self.buf = self.buf[16 + length:]
                try:
                    yield json.loads(body)
                except Exception:
                    pass

    def close(self):
        self.sock.close()


def main():
    c = Conn(2)
    # ping first to see capabilities (responds on channel 2)
    c.send_json({"topic": "/ant_ui/link", "op": "ping", "msg_type": "ant_ui/Ping",
                 "content": {"seq": 1, "ts_ms": int(time.time() * 1000)}})
    deadline = time.time() + 5
    for env in c.recv_envs(deadline):
        if env.get("op") == "pong":
            caps = env.get("content", {}).get("capabilities")
            print("CAPS:", caps)
            break
    else:
        print("no pong")
        return

    def rpc(method, params=None, wait=5.0):
        rid = "probe-" + uuid.uuid4().hex[:12]
        content = {"kind": "request", "protocol": 1, "id": rid, "method": method,
                   "params": params or {}}
        env = {"topic": "/ant_ui/perception/rpc", "op": "subscribe",
               "msg_type": "ant_ui/Perception", "content": content}
        c.send_json(env)
        end = time.time() + wait
        while time.time() < end:
            for got in c.recv_envs(end):
                topic = got.get("topic")
                gc = got.get("content", {})
                if got.get("op") in ("subscribe", "perception") and isinstance(gc, dict) and gc.get("id") == rid:
                    print("\nREPLY", method, "->", json.dumps(gc, ensure_ascii=False)[:3000])
                    return gc
        print("\nNO REPLY", method)
        return None

    rpc("hello", {"protocol": 1, "model_schema": 2, "client": "ant_ui",
                  "features": ["runtime-read", "runtime-write", "cloud-preview", "local-training"]})
    rpc("list_suites")
    rpc("get_effective")
    rpc("get_state")
    c.close()


if __name__ == "__main__":
    main()
