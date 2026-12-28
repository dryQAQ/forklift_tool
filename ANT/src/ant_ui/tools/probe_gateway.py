"""探测车体网关 9100 端口：v1 / v2 帧是否被接受、握手后是否被关闭。

用法： python tools/probe_gateway.py [host] [port]
不改动任何文件，只做只读探测。
"""
import json
import socket
import struct
import sys
import time

HOST = sys.argv[1] if len(sys.argv) > 1 else "192.168.1.15"
PORT = int(sys.argv[2]) if len(sys.argv) > 2 else 9100
MAGIC = b"\xAA\x55"


def ping_body(seq=1):
    return json.dumps(
        {
            "topic": "/ant_ui/link",
            "op": "ping",
            "msg_type": "ant_ui/Ping",
            "content": {"seq": seq, "ts_ms": int(time.time() * 1000)},
        },
        separators=(",", ":"),
    ).encode()


def frame_v1(body):
    return MAGIC + struct.pack(">IH", len(body), 0) + body


def frame_v2(body, channel=1):
    return MAGIC + struct.pack(">I", len(body)) + bytes([channel]) + b"\x00" * 9


def describe(data):
    if not data:
        return "<empty>"
    if len(data) >= 8 and data[:2] == MAGIC:
        length = struct.unpack(">I", data[2:6])[0]
        return (
            f"frame magic ok, length={length}, byte6={data[6]}, byte7={data[7]}, "
            f"reserved_rest_zero={all(b == 0 for b in data[7:16]) if len(data) >= 16 else 'n/a'}, "
            f"body={data[16 if len(data) >= 16 and data[6] in (1, 2, 3) else 8:][:400]!r}"
        )
    return f"raw {data[:200]!r}"


def run_case(name, payload=None, hold_s=0.0, wait_s=3.0):
    print(f"\n=== {name} ===")
    started = time.time()
    sock = socket.create_connection((HOST, PORT), timeout=5)
    sock.settimeout(0.5)
    print(f"  TCP 已连接 {HOST}:{PORT}")
    if payload is not None:
        sock.sendall(payload)
        print(f"  已发送 {len(payload)} 字节: {describe(payload)}")
    if hold_s:
        time.sleep(hold_s)
    closed_by_peer = False
    received = b""
    deadline = started + wait_s
    while time.time() < deadline:
        try:
            chunk = sock.recv(65536)
        except socket.timeout:
            continue
        except OSError as exc:
            print(f"  recv 异常: {exc}")
            closed_by_peer = True
            break
        if not chunk:
            closed_by_peer = True
            print(f"  对端关闭连接（{time.time() - started:.2f}s 后）")
            break
        received += chunk
        print(f"  收到 {len(chunk)} 字节（累计 {len(received)}）")
    if received:
        print("  响应内容:", describe(received))
    else:
        print("  没有收到任何数据")
    try:
        sock.close()
    except OSError:
        pass
    print(f"  对端主动关闭={closed_by_peer}")
    return received, closed_by_peer


def main():
    print(f"探测目标 {HOST}:{PORT}")
    run_case("A. 只建连、不发任何数据（4 s）", payload=None, wait_s=4.0)
    run_case("B. v1 帧 ping", payload=frame_v1(ping_body(11)), wait_s=3.0)
    run_case("C. v2 帧 ping（channel 1）", payload=frame_v2(ping_body(22)), wait_s=3.0)


if __name__ == "__main__":
    main()
