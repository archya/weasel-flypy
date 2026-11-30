# -*- coding: utf-8 -*-
"""实测：Raw Input(RIDEV_INPUTSINK) 能否在本窗口非前台时收到键盘事件，
以及 message-only 窗口能否作为 hwndTarget。用于决定"单击 Ctrl"的实现机制。"""
import ctypes
import time
from ctypes import wintypes

u32 = ctypes.windll.user32
k32 = ctypes.windll.kernel32
u32.SetProcessDPIAware()

WM_INPUT = 0x00FF
WM_KEYDOWN, WM_KEYUP, WM_SYSKEYDOWN, WM_SYSKEYUP = 0x0100, 0x0101, 0x0104, 0x0105
RIDEV_INPUTSINK = 0x00000100
HWND_MESSAGE = wintypes.HWND(-3)
LRESULT = ctypes.c_ssize_t

WNDPROC = ctypes.WINFUNCTYPE(LRESULT, wintypes.HWND, ctypes.c_uint,
                             wintypes.WPARAM, wintypes.LPARAM)


class WNDCLASSEXW(ctypes.Structure):
    _fields_ = [("cbSize", ctypes.c_uint), ("style", ctypes.c_uint),
                ("lpfnWndProc", WNDPROC), ("cbClsExtra", ctypes.c_int),
                ("cbWndExtra", ctypes.c_int), ("hInstance", wintypes.HINSTANCE),
                ("hIcon", wintypes.HICON), ("hCursor", wintypes.HANDLE),
                ("hbrBackground", wintypes.HBRUSH),
                ("lpszMenuName", wintypes.LPCWSTR),
                ("lpszClassName", wintypes.LPCWSTR), ("hIconSm", wintypes.HICON)]


class RAWINPUTDEVICE(ctypes.Structure):
    _fields_ = [("usUsagePage", wintypes.USHORT), ("usUsage", wintypes.USHORT),
                ("dwFlags", wintypes.DWORD), ("hwndTarget", wintypes.HWND)]


class RAWINPUTHEADER(ctypes.Structure):
    _fields_ = [("dwType", wintypes.DWORD), ("dwSize", wintypes.DWORD),
                ("hDevice", wintypes.HANDLE), ("wParam", wintypes.WPARAM)]


class RAWKEYBOARD(ctypes.Structure):
    _fields_ = [("MakeCode", wintypes.USHORT), ("Flags", wintypes.USHORT),
                ("Reserved", wintypes.USHORT), ("VKey", wintypes.USHORT),
                ("Message", wintypes.UINT), ("ExtraInformation", wintypes.ULONG)]


class RAWINPUT(ctypes.Structure):
    _fields_ = [("header", RAWINPUTHEADER), ("keyboard", RAWKEYBOARD)]


u32.CreateWindowExW.restype = wintypes.HWND
u32.CreateWindowExW.argtypes = [wintypes.DWORD, wintypes.LPCWSTR,
                                wintypes.LPCWSTR, wintypes.DWORD,
                                ctypes.c_int, ctypes.c_int, ctypes.c_int,
                                ctypes.c_int, wintypes.HWND, wintypes.HMENU,
                                wintypes.HINSTANCE, wintypes.LPVOID]
u32.DefWindowProcW.restype = LRESULT
u32.DefWindowProcW.argtypes = [wintypes.HWND, ctypes.c_uint, wintypes.WPARAM,
                               wintypes.LPARAM]
u32.RegisterRawInputDevices.argtypes = [ctypes.POINTER(RAWINPUTDEVICE),
                                        ctypes.c_uint, ctypes.c_uint]
u32.GetRawInputData.argtypes = [wintypes.HANDLE, ctypes.c_uint,
                                ctypes.c_void_p, ctypes.POINTER(ctypes.c_uint),
                                ctypes.c_uint]
u32.GetRawInputData.restype = ctypes.c_uint

events = []


def wndproc(hwnd, msg, wp, lp):
    if msg == WM_INPUT:
        size = ctypes.c_uint(ctypes.sizeof(RAWINPUT))
        buf = RAWINPUT()
        # RID_INPUT = 0x10000003
        n = u32.GetRawInputData(ctypes.c_void_p(lp), 0x10000003,
                                ctypes.byref(buf), ctypes.byref(size),
                                ctypes.sizeof(RAWINPUTHEADER))
        if n:
            k = buf.keyboard
            events.append((k.VKey, k.Message, k.Flags))
    return u32.DefWindowProcW(hwnd, msg, wp, lp)


proc = WNDPROC(wndproc)
hinst = k32.GetModuleHandleW(None)
cls_name = ctypes.c_wchar_p("RawInputProbeWnd")  # 保持引用，避免临时对象被回收
wc = WNDCLASSEXW()
wc.cbSize = ctypes.sizeof(wc)
wc.style = 0
wc.lpfnWndProc = proc
wc.hInstance = hinst
wc.lpszClassName = cls_name
if not u32.RegisterClassExW(ctypes.byref(wc)):
    print("!! RegisterClassExW 失败 err=%d" % k32.GetLastError())

wnd_normal = u32.CreateWindowExW(0, cls_name, None, 0, 0, 0, 0, 0,
                                 None, None, hinst, None)
wnd_msgonly = u32.CreateWindowExW(0, cls_name, None, 0, 0, 0, 0, 0,
                                  HWND_MESSAGE, None, hinst, None)
print("窗口: normal=%s message-only=%s" % (wnd_normal, wnd_msgonly))


def register(hwnd, label):
    rid = RAWINPUTDEVICE(0x01, 0x06, RIDEV_INPUTSINK, hwnd)
    ok = u32.RegisterRawInputDevices(ctypes.byref(rid), 1, ctypes.sizeof(rid))
    print("  %-14s RIDEV_INPUTSINK -> %s (err=%d)"
          % (label, bool(ok), k32.GetLastError()))
    return bool(ok)


def pump(seconds):
    msg = wintypes.MSG()
    end = time.time() + seconds
    while time.time() < end:
        while u32.PeekMessageW(ctypes.byref(msg), None, 0, 0, 1):
            u32.TranslateMessage(ctypes.byref(msg))
            u32.DispatchMessageW(ctypes.byref(msg))
        time.sleep(0.005)


print("== 注册 raw keyboard ==")
register(wnd_msgonly, "message-only")
register(wnd_normal, "normal隐藏窗")

VK_LCONTROL, KEYUP = 0xA2, 0x0002
print("\n== 先测 message-only（只测它）==")
events.clear()
u32.keybd_event(VK_LCONTROL, 0, 0, 0)
time.sleep(0.05)
u32.keybd_event(VK_LCONTROL, 0, KEYUP, 0)
pump(0.6)
print("  收到 %d 个事件" % len(events))
for vk, m, f in events[:6]:
    name = {WM_KEYDOWN: "KEYDOWN", WM_KEYUP: "KEYUP",
            WM_SYSKEYDOWN: "SYSKEYDOWN", WM_SYSKEYUP: "SYSKEYUP"}.get(m, hex(m))
    print("    vk=%#x msg=%-11s flags=%#x" % (vk, name, f))

# 注销 message-only，改让 normal 窗口独占，再测一次
rid = RAWINPUTDEVICE(0x01, 0x06, 0x00000001, wnd_msgonly)  # RIDEV_REMOVE
u32.RegisterRawInputDevices(ctypes.byref(rid), 1, ctypes.sizeof(rid))
print("\n== 再测 normal 隐藏窗 ==")
events.clear()
u32.keybd_event(VK_LCONTROL, 0, 0, 0)
time.sleep(0.05)
u32.keybd_event(VK_LCONTROL, 0, KEYUP, 0)
pump(0.6)
print("  收到 %d 个事件" % len(events))
for vk, m, f in events[:6]:
    name = {WM_KEYDOWN: "KEYDOWN", WM_KEYUP: "KEYUP",
            WM_SYSKEYDOWN: "SYSKEYDOWN", WM_SYSKEYUP: "SYSKEYUP"}.get(m, hex(m))
    print("    vk=%#x msg=%-11s flags=%#x" % (vk, name, f))
