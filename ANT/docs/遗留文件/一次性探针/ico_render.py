"""把 resources/logo.ico 的各档尺寸渲染成对照表，用于肉眼检查小尺寸可读性。

输出 probe/ico_preview/contact-sheet.png：每档图标按 8 倍最近邻放大，分白底/深底
两行，避免放大插值掩盖小尺寸的真实像素效果。
"""

import os

from PIL import Image

SIZES = (16, 20, 24, 32, 40, 48, 64, 96)
ZOOM = 8
PAD = 8
OUT = 'probe/ico_preview/contact-sheet.png'

os.makedirs('probe/ico_preview', exist_ok=True)

ico = Image.open('resources/logo.ico')
frames = {}
for size in SIZES + (256,):
    ico.size = (size, size)  # Pillow 的 ICO：设置 size 选帧
    frames[size] = ico.convert('RGBA')

gaps = len(SIZES)
cell_w = max(s * ZOOM for s in SIZES) + PAD
sheet_w = sum(s * ZOOM + PAD for s in SIZES) + PAD
sheet_h = 2 * (max(SIZES) * ZOOM + PAD * 2) + PAD
sheet = Image.new('RGBA', (sheet_w, sheet_h), (240, 240, 240, 255))

x = PAD
for size in SIZES:
    frame = frames[size].resize((size * ZOOM, size * ZOOM), Image.NEAREST)
    # 上排白底，下排深底（模拟深色主题标题栏/任务栏）
    for row, bg in ((0, (255, 255, 255, 255)), (1, (32, 32, 32, 255))):
        cell = Image.new('RGBA', (size * ZOOM, size * ZOOM), bg)
        cell.alpha_composite(frame)
        y = PAD + row * (max(SIZES) * ZOOM + PAD * 2)
        sheet.alpha_composite(cell, (x, y))
    x += size * ZOOM + PAD

sheet.convert('RGB').save(OUT)
print(f'{OUT}: {sheet.width}x{sheet.height}')

# 另外导出 1x 实际像素尺寸，便于核对“真实观感”
for size in SIZES:
    frames[size].save(f'probe/ico_preview/frame-{size}.png')
frames[256].save('probe/ico_preview/frame-256.png')
print('frames saved')
