#!/usr/bin/env python3
"""协议 v1 跨语言黄金样例：Python 侧验证。

与 `test/protocol_interop_test.cpp` 读同一份 `test/data/protocol_golden.json`：
  - 编码 → 必须与样例 frame_hex 逐字节相同
  - 解码样例帧 → body 必须与样例 body 完全相同

用法：python3 tools/test_protocol_interop.py
退出码：0 通过，1 失败（可直接接进 CI 或 pre-commit）
"""
import json
import os
import struct
import sys

MAGIC = b"\xAA\x55"
HEADER = struct.Struct(">2sIH")
MAX_BODY = 4 * 1024 * 1024

GOLDEN = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "test", "data",
                      "protocol_golden.json")


def encode(body: bytes, reserved: int = 0) -> bytes:
    return HEADER.pack(MAGIC, len(body), reserved & 0xFFFF) + body


def decode_one(raw: bytes):
    """返回 (frames, rest)。与 C++ FrameDecoder 的语义保持一致。"""
    frames = []
    offset = 0
    while True:
        if len(raw) - offset < 8:
            break
        magic = raw[offset:offset + 2]
        if magic != MAGIC:
            # 向后寻找下一个 AA 55 重新对齐
            index = raw.find(MAGIC, offset + 1)
            if index < 0:
                offset = len(raw)
                break
            offset = index
            continue
        (_, length, reserved) = HEADER.unpack_from(raw, offset)
        if length > MAX_BODY:
            raise ValueError("PAYLOAD_TOO_LARGE")
        end = offset + 8 + length
        if end > len(raw):
            break
        body = raw[offset + 8:end]
        frames.append({"body": body.decode("utf-8"), "reserved": reserved})
        offset = end
    return frames, raw[offset:]


def load_cases():
    with open(GOLDEN, "r", encoding="utf-8") as handle:
        return json.load(handle)


def main() -> int:
    failures = []

    try:
        cases = load_cases()
    except OSError as exc:
        print(f"FAIL 无法读取 {GOLDEN}: {exc}")
        return 1

    if not cases:
        print("FAIL 样例为空")
        return 1

    for case in cases:
        name = case["name"]
        body = case["body"].encode("utf-8")
        reserved = case.get("reserved", 0)
        expected_hex = case["frame_hex"].upper()

        from_hex = bytes.fromhex(expected_hex)

        # 1) 编码一致
        encoded = encode(body, reserved)
        if encoded.hex().upper() != expected_hex:
            failures.append(f"{name}: 编码不一致（python={encoded.hex().upper()[:32]}…）")
            continue

        # 2) 解码一致
        frames, rest = decode_one(from_hex)
        if len(frames) != 1:
            failures.append(f"{name}: 解码出 {len(frames)} 帧，期望 1 帧")
            continue
        if frames[0]["body"] != case["body"]:
            failures.append(f"{name}: body 不一致")
        if frames[0]["reserved"] != reserved:
            failures.append(f"{name}: reserved 不一致 {frames[0]['reserved']} != {reserved}")
        if rest:
            failures.append(f"{name}: 解码后仍剩余 {len(rest)} 字节")

    # 3) 逐字节喂入（模拟最坏 TCP 分片）
    if cases:
        raw = bytes.fromhex(cases[0]["frame_hex"])
        buffer = b""
        collected = []
        for index in range(len(raw)):
            buffer += raw[index:index + 1]
            frames, buffer = decode_one(buffer)
            collected.extend(frames)
        if len(collected) != 1 or collected[0]["body"] != cases[0]["body"]:
            failures.append("逐字节喂入：结果与整帧喂入不一致")

    # 4) 垃圾字节重同步
    if cases:
        raw = b"\x01\x02\xAA\x00garbage" + bytes.fromhex(cases[0]["frame_hex"])
        frames, _ = decode_one(raw)
        if len(frames) != 1 or frames[0]["body"] != cases[0]["body"]:
            failures.append("垃圾字节重同步失败")

    # 5) 超长帧必须报错
    try:
        decode_one(b"\xAA\x55" + struct.pack(">IH", MAX_BODY + 1, 0))
        failures.append("超长帧未被拒绝")
    except ValueError as exc:
        if "PAYLOAD_TOO_LARGE" not in str(exc):
            failures.append(f"超长帧错误码不对：{exc}")

    if failures:
        for item in failures:
            print(f"FAIL {item}")
        return 1

    print(f"OK  {len(cases)} 个黄金样例通过（编码 / 解码 / 分片 / 重同步 / 超长）")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
