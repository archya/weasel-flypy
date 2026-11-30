# -*- coding: utf-8 -*-
"""热键路径验收：模拟按 Ctrl+Alt+/，用屏幕抓取面板矩形像素做哈希，
检查每次按键后面板图标是否交替变化。"""
import ctypes
import hashlib
import os
import time
from ctypes import wintypes

u32 = ctypes.windll.user32
g32 = ctypes.windll.gdi32
k32 = ctypes.windll.kernel32
u32.SetProcessDPIAware()

GWL_EXSTYLE, WS_EX_LAYERED = -20, 0x00080000
PQLI, SRCCOPY = 0x1000, 0x00CC0020

panels = []
WNDENUMPROC = ctypes.WINFUNCTYPE(wintypes.BOOL, wintypes.HWND, wintypes.LPARAM)


def enum_cb(hwnd, lparam):
    pid = wintypes.DWORD()
    u32.GetWindowThreadProcessId(hwnd, ctypes.byref(pid))
    h = k32.OpenProcess(PQLI, False, pid.value)
    if h:
        buf = ctypes.create_unicode_buffer(1024)
        size = wintypes.DWORD(1024)
        if k32.QueryFullProcessImageNameW(h, 0, buf, ctypes.byref(size)):
            if (os.path.basename(buf.value).lower() == "weaselserver.exe" and
                    u32.GetWindowLongW(hwnd, GWL_EXSTYLE) & WS_EX_LAYERED):
                panels.append(hwnd)
        k32.CloseHandle(h)
    return True


u32.EnumWindows(WNDENUMPROC(enum_cb), 0)
if not panels:
    print("!! 未找到面板窗口")
    raise SystemExit(2)
panel = panels[0]
print("面板 hwnd=%#x" % panel)


class BIH(ctypes.Structure):
    _fields_ = [("biSize", wintypes.DWORD), ("biWidth", wintypes.LONG),
                ("biHeight", wintypes.LONG), ("biPlanes", wintypes.WORD),
                ("biBitCount", wintypes.WORD), ("biCompression", wintypes.DWORD),
                ("biSizeImage", wintypes.DWORD), ("biXPelsPerMeter", wintypes.LONG),
                ("biYPelsPerMeter", wintypes.LONG), ("biClrUsed", wintypes.DWORD),
                ("biClrImportant", wintypes.DWORD)]


def grab():
    r = wintypes.RECT()
    u32.GetWindowRect(panel, ctypes.byref(r))
    x, y = r.left, r.top
    w, h = max(r.right - r.left, 1), max(r.bottom - r.top, 1)
    screen = u32.GetDC(0)
    mdc = g32.CreateCompatibleDC(screen)
    bmp = g32.CreateCompatibleBitmap(screen, w, h)
    old = g32.SelectObject(mdc, bmp)
    g32.BitBlt(mdc, 0, 0, w, h, screen, x, y, SRCCOPY)
    bi = BIH()
    bi.biSize = ctypes.sizeof(bi)
    bi.biWidth, bi.biHeight, bi.biPlanes, bi.biBitCount = w, -h, 1, 32
    buf = ctypes.create_string_buffer(w * h * 4)
    g32.GetDIBits(mdc, bmp, 0, h, buf, ctypes.byref(bi), 0)
    g32.SelectObject(mdc, old)
    g32.DeleteObject(bmp)
    g32.DeleteDC(mdc)
    u32.ReleaseDC(0, screen)
    d = buf.raw
    mean = tuple(sum(d[i + k] for i in range(0, len(d), 4)) // max(len(d) // 4, 1)
                 for k in (2, 1, 0))
    return (hashlib.sha1(d).hexdigest()[:12], mean,
            bool(u32.IsWindowVisible(panel)), (x, y, w, h))


VK_CONTROL, VK_MENU, VK_OEM_2, KEYUP = 0x11, 0x12, 0xBF, 0x0002


def press():
    u32.keybd_event(VK_CONTROL, 0, 0, 0)
    u32.keybd_event(VK_MENU, 0, 0, 0)
    u32.keybd_event(VK_OEM_2, 0, 0, 0)
    time.sleep(0.05)
    u32.keybd_event(VK_OEM_2, 0, KEYUP, 0)
    u32.keybd_event(VK_MENU, 0, KEYUP, 0)
    u32.keybd_event(VK_CONTROL, 0, KEYUP, 0)


print("\n== 按 5 次 Ctrl+Alt+/ ==")
seq = []
for i in range(5):
    press()
    time.sleep(0.25)
    hh, mean, vis, rc = grab()
    seq.append(hh)
    print("  第%d次: hash=%s 平均RGB=%-16s visible=%-5s rect=%s"
          % (i + 1, hh, mean, vis, rc))
    time.sleep(1.35)

print("\n== 判定 ==")
print("  序列:", seq)
ok = all(seq[i] != seq[i + 1] for i in range(len(seq) - 1))
back = len(seq) >= 3 and seq[0] == seq[2] and seq[1] == seq[3] if len(seq) >= 4 else None
print("  相邻两次都不同（每次按键图标都变）:", ok)
print("  呈两值交替:", back)
if ok:
    print("  => 通过：热键每次按键面板图标都跟着变")
else:
    same = [(i + 1, i + 2) for i in range(len(seq) - 1) if seq[i] == seq[i + 1]]
    print("  => 未通过：以下相邻两次按键面板内容相同（第 %s 次之间）" % same)
