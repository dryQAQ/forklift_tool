import struct
import sys

path = sys.argv[1] if len(sys.argv) > 1 else 'resources/logo.ico'
data = open(path, 'rb').read()
reserved, itype, count = struct.unpack_from('<HHH', data, 0)
print(f'{path}: reserved={reserved} type={itype} count={count} bytes={len(data)}')
ok = True
for i in range(count):
    off = 6 + i * 16
    w, h, colorcount, res, planes, bitcount, size, offset = struct.unpack_from('<BBBBHHII', data, off)
    payload = data[offset:offset + size]
    sig = payload[:8]
    kind = 'PNG' if sig == b'\x89PNG\r\n\x1a\n' else 'DIB'
    print(f'  entry {i}: w={w or 256} h={h or 256} bpp={bitcount} planes={planes} '
          f'reserved={res} bytes={size} kind={kind}')
    if kind == 'DIB':
        bi_size, bi_w, bi_h, bi_planes, bi_bpp, bi_comp, bi_sizeimage = struct.unpack_from('<IiiHHII', payload, 0)
        mask_stride = ((bi_w + 31) // 32) * 4
        expect = 40 + bi_w * (bi_h // 2) * 4 + mask_stride * (bi_h // 2)
        print(f'      BITMAPINFOHEADER size={bi_size} w={bi_w} h={bi_h} planes={bi_planes} '
              f'bpp={bi_bpp} comp={bi_comp} bytes={len(payload)} expected={expect}')
        ok = ok and bi_size == 40 and bi_w == bi_h // 2 and bi_bpp == 32 and len(payload) >= expect
    else:
        ok = ok and (w or 256) == 256 and (h or 256) == 256
print('STRUCTURE_OK' if ok else 'STRUCTURE_BAD')
