#!/usr/bin/env python3
"""把商标源图生成 Windows 应用图标：resources/logo.ico 与 resources/logo.png。

为什么不能直接放设计稿导出的 .ico：常见导出是「单帧 PNG 套 ICO 壳」的非方形图
（本仓库最初就是 256×188 的一帧 PNG），GDI+/资源管理器读不了，标题栏、任务栏和
资源管理器里要么发糊要么空白。Windows 需要的是**方形、多尺寸**图标：

  * 16/20/24/32/40/48/64/96 用 32bpp DIB 帧 —— 老 API、GDI+、资源管理器、
    Qt 的 imageformats/qico.dll 都认；
  * 256 用 PNG 帧 —— Vista 起的标准做法，体积比 256×256 的 DIB 小一个数量级。

用法：
    python3 tools/gen_app_icon.py                  # 由 resources/logo.png 重新生成 logo.ico
    python3 tools/gen_app_icon.py 新logo.png       # 换图：写回 resources/logo.png 与 logo.ico

源图不必是正方形：按内容不裁切地贴到正方形画布中央，留白取源图边缘主色
（源图带透明则留透明）。resources/logo.png 就是这个方形化后的正方形版本，同时
作为 imageformats/qico.dll 缺失时窗口图标的兜底（见 include/ant_ui/ui/app_icon.h）。
源图本来就是正方形时直接沿用，不重排、不补底色，透明圆角原样保留。

换完图标后 qmake 的 RC 规则只依赖 resources/ant_ui.rc、不依赖 .ico，windres 不会
自己重跑；脚本最后 touch 一下 ant_ui.rc，让下一次 make 重新编译 exe 图标资源。

依赖 Pillow：`python3 -m pip install pillow`（只在换图时用到，构建本身不需要）。
"""

from __future__ import annotations

import argparse
import os
import struct
import sys
from collections import Counter
from io import BytesIO
from pathlib import Path

from PIL import Image

# Pillow 9.1 把重采样常量挪到了 Image.Resampling；老版本仍用 Image.LANCZOS。
try:
    RESAMPLE = Image.Resampling.LANCZOS
except AttributeError:  # pragma: no cover - 兼容老 Pillow
    RESAMPLE = Image.LANCZOS

PKG_DIR = Path(__file__).resolve().parent.parent
RES_DIR = PKG_DIR / "resources"
ICO_PATH = RES_DIR / "logo.ico"
PNG_PATH = RES_DIR / "logo.png"
RC_PATH = RES_DIR / "ant_ui.rc"

# 资源管理器 / 任务栏 / 标题栏实际用到的槽位。128 不是标准槽位（大图标是 96、
# 超大图标是 256），不带它省 60 KB。
SIZES = (16, 20, 24, 32, 40, 48, 64, 96, 256)
DIB_MAX = 96  # 大于这个尺寸的帧压缩成 PNG


def load_largest(path: Path) -> Image.Image:
    """读位图；多帧 ICO 取面积最大的一帧，避免拿到 16×16 的帧放大。"""
    with Image.open(path) as im:
        index = 0
        area = -1
        for frame_index in range(getattr(im, "n_frames", 1)):
            im.seek(frame_index)
            frame_area = im.size[0] * im.size[1]
            if frame_area > area:
                area = frame_area
                index = frame_index
        im.seek(index)
        return im.convert("RGBA")


def edge_color(im: Image.Image) -> tuple[int, int, int, int]:
    """取源图边缘的主色当留白颜色；边缘过半是透明的则留透明。"""
    width, height = im.size
    pixels = im.load()
    coords = [(x, 0) for x in range(width)] + [(x, height - 1) for x in range(width)]
    coords += [(0, y) for y in range(1, height - 1)]
    coords += [(width - 1, y) for y in range(1, height - 1)]
    samples = [pixels[c] for c in coords]
    opaque = [s for s in samples if s[3] >= 8]
    if len(opaque) * 2 < len(samples):
        return (0, 0, 0, 0)

    # 导出图边缘常有 1~2 级色差：先量化到 8 级取众数，再用同一桶里的样本平均，
    # 这样纯白底得到 255,255,255，而不是被抗锯齿像素拉灰。
    def bucket(color: tuple[int, int, int, int]) -> tuple[int, int, int]:
        return (color[0] // 8, color[1] // 8, color[2] // 8)

    top = Counter(bucket(s) for s in opaque).most_common(1)[0][0]
    same = [s for s in opaque if bucket(s) == top]
    count = len(same)
    return (
        round(sum(s[0] for s in same) / count),
        round(sum(s[1] for s in same) / count),
        round(sum(s[2] for s in same) / count),
        255,
    )


def to_square(im: Image.Image) -> Image.Image:
    """不裁切地把图贴到正方形画布中央；已经正方形时原样保留透明边角。"""
    if im.width == im.height:
        return im
    side = max(im.size)
    canvas = Image.new("RGBA", (side, side), edge_color(im))
    canvas.alpha_composite(im, ((side - im.width) // 2, (side - im.height) // 2))
    return canvas


def dib_frame(frame: Image.Image) -> bytes:
    """一帧 32bpp DIB：BITMAPINFOHEADER + 自下而上的 BGRA + 1bpp AND 掩码。"""
    width, height = frame.size
    pixels = frame.load()
    header = struct.pack(
        "<IiiHHIIiiII", 40, width, height * 2, 1, 32, 0, width * height * 4, 0, 0, 0, 0
    )
    mask_stride = ((width + 31) // 32) * 4
    xor = bytearray(width * 4 * height)
    mask = bytearray(mask_stride * height)
    for row in range(height):
        y = height - 1 - row
        xor_base = row * width * 4
        mask_base = row * mask_stride
        for x in range(width):
            r, g, b, a = pixels[x, y]
            offset = xor_base + x * 4
            xor[offset] = b
            xor[offset + 1] = g
            xor[offset + 2] = r
            xor[offset + 3] = a
            if a < 128:
                mask[mask_base + (x >> 3)] |= 0x80 >> (x & 7)
    return header + bytes(xor) + bytes(mask)


def png_frame(frame: Image.Image) -> bytes:
    buffer = BytesIO()
    frame.save(buffer, format="PNG", optimize=True)
    return buffer.getvalue()


def write_ico(canvas: Image.Image, path: Path, sizes: tuple[int, ...]) -> None:
    """写 ICO：小尺寸 DIB 帧 + 256 PNG 帧。"""
    frames: list[tuple[int, bytes]] = []
    for size in sizes:
        frame = canvas if canvas.size == (size, size) else canvas.resize(
            (size, size), RESAMPLE
        )
        frames.append((size, png_frame(frame) if size > DIB_MAX else dib_frame(frame)))

    header_size = 6 + 16 * len(frames)
    directory = bytearray(struct.pack("<HHH", 0, 1, len(frames)))
    offset = header_size
    for size, data in frames:
        # ICO 里 0 表示 256；bReserved 必须为 0，wPlanes 按惯例写 1。
        dim = size if size < 256 else 0
        directory += struct.pack("<BBBBHHII", dim, dim, 0, 0, 1, 32, len(data), offset)
        offset += len(data)
    path.write_bytes(bytes(directory) + b"".join(data for _, data in frames))


def main(argv: list[str]) -> int:
    parser = argparse.ArgumentParser(
        description="由商标源图生成 Windows 应用图标（resources/logo.ico + logo.png）"
    )
    parser.add_argument(
        "source",
        nargs="?",
        default=str(PNG_PATH),
        help="源图路径（PNG/ICO/BMP/JPEG，默认 resources/logo.png）",
    )
    args = parser.parse_args(argv)

    source = Path(args.source)
    if not source.is_file():
        print(f"源图不存在：{source}", file=sys.stderr)
        return 1

    canvas = to_square(load_largest(source))
    canvas.save(PNG_PATH, optimize=True)
    write_ico(canvas, ICO_PATH, SIZES)

    if RC_PATH.exists():
        # qmake 的 RC 规则只依赖 .rc：touch 一下才会重新编译 exe 图标资源。
        os.utime(RC_PATH)

    print(f"源图 : {source}")
    print(f"方形 : {canvas.width}×{canvas.height}（留白 {canvas.getpixel((0, 0))}）")
    print(f"PNG  : {PNG_PATH.relative_to(PKG_DIR)}  {PNG_PATH.stat().st_size} 字节")
    print(f"ICO  : {ICO_PATH.relative_to(PKG_DIR)}  {ICO_PATH.stat().st_size} 字节")
    print(f"帧   : 16~{DIB_MAX} 用 DIB，" + f"{SIZES[-1]} 用 PNG；尺寸 {list(SIZES)}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main(sys.argv[1:]))
