#!/usr/bin/env python3
"""Read-only probe for the ANT vehicle gateway (v2, channel File)."""
import argparse
import base64
import json
import os
import socket
import struct
import sys
import time

HOST = os.environ.get("ANT_VEHICLE_HOST", "192.168.2.184")
PORT = int(os.environ.get("ANT_VEHICLE_PORT", "9100"))
MAGIC = b"\xaa\x55"


class Gateway:
    def __init__(self, host=HOST, port=PORT):
        self.sock = socket.create_connection((host, port), timeout=5)
        self.sock.settimeout(0.3)
        self.buf = b""
        self.rid = int(time.time()) % 10000

    def send(self, obj, channel=1):
        body = json.dumps(obj, separators=(",", ":")).encode()
        self.sock.sendall(MAGIC + struct.pack(">I", len(body)) + bytes([channel]) + b"\x00" * 9 + body)

    def _recv_until(self, predicate, timeout=5.0):
        end = time.time() + timeout
        while time.time() < end:
            try:
                chunk = self.sock.recv(65536)
            except socket.timeout:
                continue
            if not chunk:
                break
            self.buf += chunk
            while len(self.buf) >= 16:
                length = struct.unpack(">I", self.buf[2:6])[0]
                if len(self.buf) < 16 + length:
                    break
                frame = self.buf[16:16 + length]
                self.buf = self.buf[16 + length:]
                try:
                    env = json.loads(frame)
                except Exception:
                    continue
                if predicate(env):
                    return env
            # 点云/话题帧可能持续进来，只要还没到等待的响应就继续。
            if time.time() >= end:
                break
        return None

    def request(self, content, timeout=8.0):
        self.rid += 1
        rid = self.rid
        full = dict(content)
        full["request_id"] = rid
        self.send({"topic": "/ant_ui/fs", "op": "fs", "msg_type": "ant_ui/FsRequest",
                   "content": full})
        env = self._recv_until(
            lambda e: e.get("op") == "fs" and e.get("content", {}).get("request_id") == rid,
            timeout)
        if env is None:
            raise TimeoutError("no fs response for request %d" % rid)
        return env["content"]

    def ping(self, timeout=5.0):
        self.send({"topic": "/ant_ui/link", "op": "ping", "msg_type": "ant_ui/Ping",
                   "content": {"seq": 1, "ts_ms": int(time.time() * 1000)}})
        env = self._recv_until(lambda e: e.get("op") == "pong", timeout)
        if env is None:
            raise TimeoutError("no pong")
        return env["content"]

    def list(self, path=""):
        c = self.request({"action": "list", "path": path})
        if not c.get("ok"):
            raise RuntimeError("list failed: %s" % c)
        return c.get("entries", [])

    def read(self, path, limit=256 * 1024 * 1024):
        out = bytearray()
        offset = 0
        total = None
        while len(out) < limit:
            c = self.request({"action": "read", "path": path, "offset": offset,
                              "length": 262144})
            if not c.get("ok"):
                raise RuntimeError("read failed: %s" % c)
            data = base64.b64decode(c.get("data", ""))
            out.extend(data)
            offset += len(data)
            if total is None:
                for key in ("total", "size"):
                    if isinstance(c.get(key), (int, float)):
                        total = int(c[key])
                        break
            if not data or (total is not None and offset >= total):
                break
        return bytes(out)

    def close(self):
        self.sock.close()


def main():
    p = argparse.ArgumentParser()
    p.add_argument("action", choices=["ping", "list", "read"])
    p.add_argument("path", nargs="?", default="")
    p.add_argument("--out")
    args = p.parse_args()
    g = Gateway()
    try:
        if args.action == "ping":
            print(json.dumps(g.ping(), ensure_ascii=False, indent=2))
        elif args.action == "list":
            for entry in g.list(args.path):
                print(("D " if entry.get("dir") else "F ") + entry.get("name", ""),
                      entry.get("size"), entry.get("mtime_ms"))
        else:
            data = g.read(args.path)
            if args.out:
                with open(args.out, "wb") as fp:
                    fp.write(data)
                print("wrote", len(data), "bytes to", args.out)
            else:
                sys.stdout.buffer.write(data)
    finally:
        g.close()


if __name__ == "__main__":
    main()
