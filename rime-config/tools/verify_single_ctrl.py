# -*- coding: utf-8 -*-
"""「单击 Ctrl」全局中英切换的完整验收（不依赖日志、不依赖托盘图标）：
以 CLI 命令作基线证明提示链路可用，再逐项验证：
  tap Ctrl        -> 应切换（中/英图标交替）
  Ctrl+A          -> 不应切换
  长按 Ctrl 1.4s  -> 不应切换
  Ctrl+Shift      -> 不应切换
  再 tap Ctrl     -> 应切换（并借此证明上面三项确实没有翻转状态）
"""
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
PQLI, SRCCOPY = 0x1000, 0x00CC0020
VK_LCONTROL, VK_SHIFT, VK_A, VK_OEM_2, KEYUP = 0xA2, 0x10, 0x41, 0xBF, 0x0002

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


# 服务启动后会先跑一次部署（维护期间不响应切换、面板也可能尚未就绪），所以要轮询等待
panel = None
for attempt in range(30):
    panels.clear()
    u32.EnumWindows(WNDENUMPROC(enum_cb), 0)
    if panels:
        panel = panels[0]
        break
    if attempt % 5 == 0:
        print("  等待面板窗口就绪… (%ds)" % (attempt * 2))
    time.sleep(2)
if panel is None:
    print("!! 未找到面板窗口：WeaselServer 没在运行或仍在维护中")
    sys.exit(2)
print("面板 hwnd=%#x" % panel)
time.sleep(3)  # 再稳一下，避开维护收尾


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
    vis = bool(u32.IsWindowVisible(panel))
    kind = ("英文" if mean[0] > mean[2] + 8 else "中文") if vis else ""
    return hashlib.sha1(d).hexdigest()[:10], mean, vis, kind


def report(tag):
    hh, mean, vis, kind = grab()
    print("  %-26s visible=%-5s RGB=%-16s hash=%-11s %s"
          % (tag, vis, mean, hh, kind))
    time.sleep(1.5)
    return {"vis": vis, "kind": kind, "hash": hh}


def key(vk, up=False):
    u32.keybd_event(vk, 0, KEYUP if up else 0, 0)


def tap_ctrl():
    key(VK_LCONTROL)
    time.sleep(0.06)
    key(VK_LCONTROL, True)


def ctrl_with(other):
    key(VK_LCONTROL)
    time.sleep(0.05)
    key(other)
    time.sleep(0.05)
    key(other, True)
    time.sleep(0.05)
    key(VK_LCONTROL, True)


def hold_ctrl(sec):
    key(VK_LCONTROL)
    time.sleep(sec)
    key(VK_LCONTROL, True)


def cli(cmd):
    subprocess.run([EXE, cmd], timeout=10)


def after(action, tag):
    action()
    time.sleep(0.30)
    return report(tag)


print("\n== 0. 基线：CLI 设为中文（证明提示链路可用）==")
cli("/nascii")
time.sleep(0.30)
base = report("CLI /nascii")

print("\n== 1. 单击 Ctrl 应切换 ==")
t1 = after(tap_ctrl, "tap #1")
t2 = after(tap_ctrl, "tap #2")

print("\n== 2. 组合键/长按不应切换 ==")
n1 = after(lambda: ctrl_with(VK_A), "Ctrl+A")
n2 = after(lambda: hold_ctrl(1.4), "长按 Ctrl 1.4s")
n3 = after(lambda: ctrl_with(VK_SHIFT), "Ctrl+Shift")
n4 = after(lambda: ctrl_with(VK_OEM_2), "Ctrl+/（本机热键）")

print("\n== 3. 再单击一次 Ctrl 应切换（并反证上面确实没翻转）==")
t3 = after(tap_ctrl, "tap #3")

print("\n== 4. 收尾：CLI 设回中文 ==")
cli("/nascii")
time.sleep(0.30)
report("CLI /nascii（收尾）")

print("\n== 判定 ==")
ok_base = base["vis"] and base["kind"] == "中文"
ok_taps = all(t["vis"] for t in (t1, t2, t3))
ok_alt = (t1["kind"] == "英文" and t2["kind"] == "中文" and t3["kind"] == "英文")
ok_neg = not any(n["vis"] for n in (n1, n2, n3, n4))
print("  基线 CLI 正常:", ok_base)
print("  三次单击都弹出提示:", ok_taps, [t["kind"] for t in (t1, t2, t3)])
print("  三次提示严格交替 英/中/英:", ok_alt)
print("  组合键与长按均未误触:", ok_neg,
      ["%s:%s" % (lab, n["vis"]) for lab, n in
       zip(("Ctrl+A", "长按", "Ctrl+Shift", "Ctrl+/"), (n1, n2, n3, n4))])
if ok_base and ok_taps and ok_alt and ok_neg:
    print("  => 全部通过：单击 Ctrl 生效，组合键/长按不误触")
else:
    print("  => 有未通过项")
