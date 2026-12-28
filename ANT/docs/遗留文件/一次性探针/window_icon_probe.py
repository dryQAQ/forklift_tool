"""运行 ant_ui.exe，从窗口本身读回标题栏/任务栏图标，核对它是不是 resources/logo.ico。

为什么用独立脚本：GUI 子进程会继承 PowerShell 的 stdout 管道，工具会一直等管道
关闭（看起来像命令卡住）。这里用 Popen + DEVNULL 起进程，查完图标立刻 Terminate，
不把句柄留在外面。

验证内容：
  1. WM_GETICON（Qt 在 setWindowIcon 时发的就是它）拿 ICON_SMALL / ICON_BIG；
  2. 把 HICON 解成 32bpp 位图，与 :/logo.ico 里对应尺寸的帧逐像素比对；
  3. 结果写 probe/ico_preview/window-icon/{small,big}.png。
"""

import ctypes
import os
import subprocess
import sys
import time
from ctypes import wintypes

from PIL import Image, ImageChops

EXE = 'build-qmake-verify/release/ant_ui.exe'
OUT_DIR = 'probe/ico_preview/window-icon'
WM_GETICON = 0x007F
GCLP_HICON = -14
GCLP_HICONSM = -34
BI_RGB = 0
DIB_RGB_COLORS = 0

user32 = ctypes.WinDLL('user32', use_last_error=True)
gdi32 = ctypes.WinDLL('gdi32', use_last_error=True)

WNDENUMPROC = ctypes.WINFUNCTYPE(wintypes.BOOL, wintypes.HWND, wintypes.LPARAM)

user32.EnumWindows.argtypes = [WNDENUMPROC, wintypes.LPARAM]
user32.EnumWindows.restype = wintypes.BOOL
user32.GetWindowThreadProcessId.argtypes = [wintypes.HWND, ctypes.POINTER(wintypes.DWORD)]
user32.GetWindowThreadProcessId.restype = wintypes.DWORD
user32.IsWindowVisible.argtypes = [wintypes.HWND]
user32.IsWindowVisible.restype = wintypes.BOOL
user32.GetWindowTextLengthW.argtypes = [wintypes.HWND]
user32.GetWindowTextLengthW.restype = ctypes.c_int
user32.SendMessageW.argtypes = [wintypes.HWND, wintypes.UINT, wintypes.WPARAM, wintypes.LPARAM]
user32.SendMessageW.restype = ctypes.c_ssize_t
user32.GetClassLongPtrW.argtypes = [wintypes.HWND, ctypes.c_int]
user32.GetClassLongPtrW.restype = ctypes.c_void_p
user32.GetIconInfo.argtypes = [wintypes.HICON, ctypes.c_void_p]
user32.GetIconInfo.restype = wintypes.BOOL
user32.DestroyIcon.argtypes = [wintypes.HICON]
user32.GetDC.argtypes = [wintypes.HWND]
user32.GetDC.restype = wintypes.HDC
user32.ReleaseDC.argtypes = [wintypes.HWND, wintypes.HDC]
gdi32.GetObjectW.argtypes = [wintypes.HANDLE, ctypes.c_int, ctypes.c_void_p]
gdi32.GetObjectW.restype = ctypes.c_int
gdi32.GetDIBits.argtypes = [wintypes.HDC, wintypes.HBITMAP, wintypes.UINT, wintypes.UINT,
                            ctypes.c_void_p, ctypes.c_void_p, wintypes.UINT]
gdi32.GetDIBits.restype = ctypes.c_int
gdi32.DeleteObject.argtypes = [wintypes.HANDLE]


class BITMAP(ctypes.Structure):
    _fields_ = [('bmType', wintypes.LONG), ('bmWidth', wintypes.LONG),
                ('bmHeight', wintypes.LONG), ('bmWidthBytes', wintypes.LONG),
                ('bmPlanes', wintypes.WORD), ('bmBitsPixel', wintypes.WORD),
                ('bmBits', ctypes.c_void_p)]


class BITMAPINFOHEADER(ctypes.Structure):
    _fields_ = [('biSize', wintypes.DWORD), ('biWidth', wintypes.LONG),
                ('biHeight', wintypes.LONG), ('biPlanes', wintypes.WORD),
                ('biBitCount', wintypes.WORD), ('biCompression', wintypes.DWORD),
                ('biSizeImage', wintypes.DWORD), ('biXPelsPerMeter', wintypes.LONG),
                ('biYPelsPerMeter', wintypes.LONG), ('biClrUsed', wintypes.DWORD),
                ('biClrImportant', wintypes.DWORD)]


class ICONINFO(ctypes.Structure):
    _fields_ = [('fIcon', wintypes.BOOL), ('xHotspot', wintypes.DWORD),
                ('yHotspot', wintypes.DWORD), ('hbmMask', wintypes.HBITMAP),
                ('hbmColor', wintypes.HBITMAP)]


def find_window(pid: int) -> int:
    found = []

    def callback(hwnd, _lparam):
        owner = wintypes.DWORD()
        user32.GetWindowThreadProcessId(hwnd, ctypes.byref(owner))
        if owner.value == pid and user32.IsWindowVisible(hwnd):
            if user32.GetWindowTextLengthW(hwnd) > 0:
                found.append(hwnd)
                return False
        return True

    user32.EnumWindows(WNDENUMPROC(callback), 0)
    return found[0] if found else 0


def hicon_to_image(hicon: int) -> Image.Image | None:
    info = ICONINFO()
    if not user32.GetIconInfo(wintypes.HICON(hicon), ctypes.byref(info)):
        raise OSError(ctypes.get_last_error(), 'GetIconInfo')
    try:
        if not info.hbmColor:
            return None
        bitmap = BITMAP()
        if gdi32.GetObjectW(info.hbmColor, ctypes.sizeof(bitmap), ctypes.byref(bitmap)) == 0:
            raise OSError(ctypes.get_last_error(), 'GetObjectW')
        width, height = bitmap.bmWidth, bitmap.bmHeight
        header = BITMAPINFOHEADER()
        header.biSize = ctypes.sizeof(BITMAPINFOHEADER)
        header.biWidth = width
        header.biHeight = -height  # 负数 = 自上而下
        header.biPlanes = 1
        header.biBitCount = 32
        header.biCompression = BI_RGB
        buffer = ctypes.create_string_buffer(width * height * 4)
        screen = user32.GetDC(None)
        try:
            got = gdi32.GetDIBits(screen, info.hbmColor, 0, height, buffer,
                                  ctypes.byref(header), DIB_RGB_COLORS)
        finally:
            user32.ReleaseDC(None, screen)
        if got != height:
            raise OSError('GetDIBits 返回 %d 行' % got)
        return Image.frombuffer('RGBA', (width, height), buffer, 'raw', 'BGRA', 0, 1).copy()
    finally:
        if info.hbmColor:
            gdi32.DeleteObject(info.hbmColor)
        if info.hbmMask:
            gdi32.DeleteObject(info.hbmMask)


def compare(frame_path: str, size: int, label: str) -> bool:
    ico = Image.open(frame_path)
    ico.size = (size, size)
    expected = ico.convert('RGBA')
    actual = Image.open(f'{OUT_DIR}/{label}.png').convert('RGBA')
    if actual.size != (size, size):
        print(f'  {label}: 取回 {actual.size}，期望 {(size, size)}')
        return False
    if ImageChops.difference(expected, actual).getbbox() is None:
        print(f'  {label}: 与 logo.ico 的 {size}px 帧逐像素一致')
        return True
    print(f'  {label}: 与 logo.ico 的 {size}px 帧不一致')
    return False


def main() -> int:
    os.makedirs(OUT_DIR, exist_ok=True)
    # 和 QtCreator 的 Run 环境一致：Qt 的 bin 在 PATH 上，否则进程根本进不到
    # main()（缺 Qt5Core.dll → 0xC0000135）。HPSocket4C.dll 已由构建拷到 exe 旁。
    paths = [r'D:\Qt5\Qt5.12.8\5.12.8\mingw73_64\bin',
             r'D:\Qt5\Qt5.12.8\Tools\mingw730_64\bin']
    paths.append(os.environ.get('PATH', ''))
    env = dict(os.environ, PATH=';'.join(paths), ANT_UI_EXIT_AFTER_MS='15000')
    proc = subprocess.Popen(
        [EXE, '--listen', '9399'],
        env=env,
        stdin=subprocess.DEVNULL,
        stdout=subprocess.DEVNULL,
        stderr=subprocess.DEVNULL,
        close_fds=True,
    )
    try:
        hwnd = 0
        deadline = time.time() + 40
        while time.time() < deadline and proc.poll() is None:
            hwnd = find_window(proc.pid)
            if hwnd:
                break
            time.sleep(0.25)
        if not hwnd:
            print('没找到窗口：pid=%d exited=%s' % (proc.pid, proc.poll()))
            return 1
        print('窗口句柄 %#x（pid %d）' % (hwnd, proc.pid))

        ok = True
        for label, index, fallback in (('small', 0, GCLP_HICONSM), ('big', 1, GCLP_HICON)):
            hicon = user32.SendMessageW(hwnd, WM_GETICON, index, 0)
            source = 'WM_GETICON'
            if not hicon:
                hicon = user32.GetClassLongPtrW(hwnd, fallback) or 0
                source = 'GetClassLongPtr'
            if not hicon:
                print(f'  {label}: 窗口没有图标')
                ok = False
                continue
            image = hicon_to_image(hicon)
            if image is None:
                print(f'  {label}: HICON 没有彩色位图')
                ok = False
                continue
            image.save(f'{OUT_DIR}/{label}.png')
            print(f'  {label}: {image.width}x{image.height}，来源 {source}')
            ok = compare('resources/logo.ico', image.width, label) and ok
        print('WINDOW_ICON_OK=' + str(ok))
        return 0 if ok else 1
    finally:
        if proc.poll() is None:
            proc.terminate()
        try:
            proc.wait(timeout=10)
        except subprocess.TimeoutExpired:
            proc.kill()


if __name__ == '__main__':
    sys.exit(main())
