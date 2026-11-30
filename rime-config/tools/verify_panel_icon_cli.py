# -*- coding: utf-8 -*-
"""可靠性优先的面板验收：从屏幕 DC 抓取面板矩形像素（分层窗口会被合成到屏幕），
用 /ascii /nascii 强制设定状态，并加入"提示消失后再抓一次"的对照组，
以确证抓到的是面板自身像素而不是桌面背景。"""
import ctypes
import hashlib
import os
import subprocess
import sys
import time
from ctypes import wintypes

u32 = ctypes.windll.user32
g32 = ctypes.windll.gdi32
k32 = ctypes.windll.kernel32
u32.SetProcessDPIAware()

# 仓库根：本脚本位于 weasel/rime-config/tools/，上溯三级即 weasel/。可用 WEASEL_EXE 覆盖。
_REPO = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
EXE = os.environ.get("WEASEL_EXE", os.path.join(_REPO, "output", "WeaselServer.exe"))
GWL_EXSTYLE, WS_EX_LAYERED = -20, 0x00080000
PQLI = 0x1000
SRCCOPY = 0x00CC0020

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
    print("!! 未找到面板窗口：WeaselServer 没在运行")
    sys.exit(2)
panel = panels[0]
print("面板 hwnd=%#x" % panel)


class BIH(ctypes.Structure):
    _fields_ = [("biSize", wintypes.DWORD), ("biWidth", wintypes.LONG),
                ("biHeight", wintypes.LONG), ("biPlanes", wintypes.WORD),
                ("biBitCount", wintypes.WORD), ("biCompression", wintypes.DWORD),
                ("biSizeImage", wintypes.DWORD), ("biXPelsPerMeter", wintypes.LONG),
                ("biYPelsPerMeter", wintypes.LONG), ("biClrUsed", wintypes.DWORD),
                ("biClrImportant", wintypes.DWORD)]


def grab_screen(rect):
    x, y, w, h = rect
    screen = u32.GetDC(0)
    mdc = g32.CreateCompatibleDC(screen)
    bmp = g32.CreateCompatibleBitmap(screen, w, h)
    old = g32.SelectObject(mdc, bmp)
    ok = g32.BitBlt(mdc, 0, 0, w, h, screen, x, y, SRCCOPY)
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
    rs = sum(d[i + 2] for i in range(0, len(d), 4)) // max(len(d) // 4, 1)
    gs = sum(d[i + 1] for i in range(0, len(d), 4)) // max(len(d) // 4, 1)
    bs = sum(d[i] for i in range(0, len(d), 4)) // max(len(d) // 4, 1)
    return hashlib.sha1(d).hexdigest()[:12], (rs, gs, bs), bool(ok)


def rect_of():
    r = wintypes.RECT()
    u32.GetWindowRect(panel, ctypes.byref(r))
    return (r.left, r.top, max(r.right - r.left, 1), max(r.bottom - r.top, 1))


def probe(tag):
    rc = rect_of()
    hh, mean, ok = grab_screen(rc)
    vis = bool(u32.IsWindowVisible(panel))
    print("  %-26s rect=%-20s visible=%-5s 平均RGB=%-16s hash=%s"
          % (tag, rc, vis, mean, hh))
    return hh, rc, vis


def set_mode(cmd):
    subprocess.run([EXE, cmd], timeout=10)


print("\n== A. 设为中文，连续两次抓取（稳定性对照）==")
set_mode("/nascii")
time.sleep(0.25)
a1, rc1, _ = probe("中文 提示期 #1")
time.sleep(0.15)
a2, rc2, _ = probe("中文 提示期 #2")
print("\n== B. 等提示消失后再抓（证明抓到的是面板像素，不是桌面）==")
time.sleep(1.4)
b1, rc3, _ = probe("提示已消失")

print("\n== C. 切到英文 ==")
set_mode("/ascii")
time.sleep(0.25)
c1, rc4, _ = probe("英文 提示期")

print("\n== D. 切回中文 ==")
set_mode("/nascii")
time.sleep(0.25)
d1, rc5, _ = probe("中文 提示期")

print("\n== 判定 ==")
print("  中文两次是否一致 :", a1 == a2)
print("  提示期 vs 消失期是否不同（对照有效）:", a1 != b1)
print("  中文 vs 英文是否不同（核心）:", a1 != c1)
print("  切回中文是否与初始中文一致:", a1 == d1)
if a1 == a2 and a1 != b1 and a1 != c1 and a1 == d1:
    print("  => 通过：面板内容严格跟随中/英状态变化")
elif a1 == c1:
    print("  => 未通过：中/英两种状态下面板内容完全相同，图标没有随状态更新")
else:
    print("  => 结论不完整，需人工复核（上面各行的布尔值）")
