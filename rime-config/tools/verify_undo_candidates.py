"""验收：Alt+` 撤回在"有候选框 / 无候选框"两条分支下注入的按键序列。

造一个与 WeaselPanel 同特征的可见窗口（类名 ATL: 前缀 + LAYERED|TOOLWINDOW|
TOPMOST|NOACTIVATE），把它置为前台；装 WH_KEYBOARD_LL 记录注入键，模拟 Alt+`。
  - 窗口可见  -> 应出现 VK_ESCAPE（先清候选框）
  - 窗口隐藏  -> 不应出现 VK_ESCAPE（直接撤回，不注入无谓的 Esc）
"""
import ctypes
import sys
import time
from ctypes import wintypes

u32 = ctypes.WinDLL("user32", use_last_error=True)
k32 = ctypes.WinDLL("kernel32", use_last_error=True)

VK_MENU, VK_OEM_3, VK_ESCAPE, VK_LEFT, VK_DELETE = 0x12, 0xC0, 0x1B, 0x25, 0x2E
KEYUP = 0x0002
WM_KEYDOWN, WM_KEYUP = 0x0100, 0x0101
WH_KEYBOARD_LL, HC_ACTION = 13, 0
WM_QUIT = 0x0012
WS_POPUP = 0x80000000
EX_MASK = 0x00080000 | 0x00000080 | 0x00000008 | 0x08000000  # LAYERED|TOOLWINDOW|TOPMOST|NOACTIVATE

# LRESULT / LPARAM 在 64 位下是指针宽度，用 c_ssize_t，不能用 c_long
WNDPROC = ctypes.WINFUNCTYPE(ctypes.c_ssize_t, ctypes.c_void_p, wintypes.UINT,
                             wintypes.WPARAM, ctypes.c_ssize_t)
HOOKPROC = ctypes.WINFUNCTYPE(ctypes.c_ssize_t, ctypes.c_int,
                              ctypes.c_ssize_t, ctypes.c_ssize_t)


class WNDCLASSEXW(ctypes.Structure):
    _fields_ = [("cbSize", wintypes.UINT), ("style", wintypes.UINT),
                ("lpfnWndProc", WNDPROC), ("cbClsExtra", ctypes.c_int),
                ("cbWndExtra", ctypes.c_int), ("hInstance", wintypes.HINSTANCE),
                ("hIcon", wintypes.HICON), ("hCursor", wintypes.HANDLE),
                ("hbrBackground", wintypes.HBRUSH),
                ("lpszMenuName", wintypes.LPCWSTR),
                ("lpszClassName", wintypes.LPCWSTR), ("hIconSm", wintypes.HICON)]


class KBDLLHOOKSTRUCT(ctypes.Structure):
    _fields_ = [("vkCode", wintypes.DWORD), ("scanCode", wintypes.DWORD),
                ("flags", wintypes.DWORD), ("time", wintypes.DWORD),
                ("dwExtraInfo", ctypes.c_void_p)]


class MSG(ctypes.Structure):
    _fields_ = [("hwnd", wintypes.HWND), ("message", wintypes.UINT),
                ("wParam", wintypes.WPARAM), ("lParam", wintypes.LPARAM),
                ("time", wintypes.DWORD), ("pt", wintypes.POINT)]


def wndproc(hwnd, msg, wp, lp):
    return u32.DefWindowProcW(hwnd, msg, wp, lp)


wndproc_cb = WNDPROC(wndproc)
events = []


def hookproc(code, wp, lp):
    if code == HC_ACTION:
        st = ctypes.cast(lp, ctypes.POINTER(KBDLLHOOKSTRUCT)).contents
        # Alt 按住时系统发的是 WM_SYSKEYUP(0x105)/WM_SYSKEYDOWN(0x104)，
        # 只判断 0x101 会把 SYSKEYUP 误记成按下
        direction = "UP" if wp in (WM_KEYUP, 0x0105) else "DOWN"
        events.append((time.time(), st.vkCode, direction,
                       bool(st.flags & 0x10)))  # LLKHF_INJECTED
    return u32.CallNextHookEx(None, code, wp, lp)


hookproc_cb = HOOKPROC(hookproc)

# ctypes 默认把函数返回值当 c_int、句柄参数当 32 位整数，在 64 位 Windows 上会
# 把 >2^31 的 HWND/HINSTANCE 截断或抛 OverflowError，这里把用到的原型全部声明清楚。
u32.CreateWindowExW.argtypes = [wintypes.DWORD, wintypes.LPCWSTR, wintypes.LPCWSTR,
                                wintypes.DWORD, ctypes.c_int, ctypes.c_int,
                                ctypes.c_int, ctypes.c_int, ctypes.c_void_p,
                                ctypes.c_void_p, ctypes.c_void_p, ctypes.c_void_p]
u32.CreateWindowExW.restype = ctypes.c_void_p
u32.RegisterClassExW.argtypes = [ctypes.POINTER(WNDCLASSEXW)]
u32.RegisterClassExW.restype = ctypes.c_ushort       # ATOM
u32.GetForegroundWindow.restype = ctypes.c_void_p
u32.GetWindowThreadProcessId.argtypes = [ctypes.c_void_p,
                                         ctypes.POINTER(wintypes.DWORD)]
u32.GetWindowThreadProcessId.restype = wintypes.DWORD
u32.GetWindowLongW.argtypes = [ctypes.c_void_p, ctypes.c_int]
u32.GetWindowLongW.restype = wintypes.LONG
u32.GetClassNameW.argtypes = [ctypes.c_void_p, wintypes.LPWSTR, ctypes.c_int]
u32.GetWindowRect.argtypes = [ctypes.c_void_p, ctypes.POINTER(wintypes.RECT)]
u32.IsWindowVisible.argtypes = [ctypes.c_void_p]
u32.IsWindow.argtypes = [ctypes.c_void_p]
u32.ShowWindow.argtypes = [ctypes.c_void_p, ctypes.c_int]
u32.SetForegroundWindow.argtypes = [ctypes.c_void_p]
u32.DestroyWindow.argtypes = [ctypes.c_void_p]
u32.AttachThreadInput.argtypes = [wintypes.DWORD, wintypes.DWORD, wintypes.BOOL]
u32.DefWindowProcW.argtypes = [ctypes.c_void_p, wintypes.UINT,
                               ctypes.c_ssize_t, ctypes.c_ssize_t]
u32.DefWindowProcW.restype = ctypes.c_ssize_t
u32.SetWindowsHookExW.argtypes = [ctypes.c_int, HOOKPROC, ctypes.c_void_p,
                                  wintypes.DWORD]
u32.SetWindowsHookExW.restype = ctypes.c_void_p
u32.UnhookWindowsHookEx.argtypes = [ctypes.c_void_p]
u32.CallNextHookEx.argtypes = [ctypes.c_void_p, ctypes.c_int,
                               ctypes.c_ssize_t, ctypes.c_ssize_t]
u32.CallNextHookEx.restype = ctypes.c_ssize_t
u32.PeekMessageW.argtypes = [ctypes.POINTER(MSG), ctypes.c_void_p,
                             wintypes.UINT, wintypes.UINT, wintypes.UINT]
u32.TranslateMessage.argtypes = [ctypes.POINTER(MSG)]
u32.DispatchMessageW.argtypes = [ctypes.POINTER(MSG)]
u32.keybd_event.argtypes = [wintypes.BYTE, wintypes.BYTE, wintypes.DWORD,
                            ctypes.c_size_t]
k32.GetModuleHandleW.argtypes = [wintypes.LPCWSTR]
k32.GetModuleHandleW.restype = ctypes.c_void_p
k32.GetCurrentThreadId.restype = wintypes.DWORD


def pump(seconds):
    """泵消息，让低级键盘钩子回调有机会执行。"""
    end = time.time() + seconds
    msg = MSG()
    while time.time() < end:
        while u32.PeekMessageW(ctypes.byref(msg), None, 0, 0, 0x0001):  # PM_REMOVE
            if msg.message == WM_QUIT:
                return
            u32.TranslateMessage(ctypes.byref(msg))
            u32.DispatchMessageW(ctypes.byref(msg))
        time.sleep(0.008)


def tap_alt_backquote():
    u32.keybd_event(VK_MENU, 0, 0, 0)
    time.sleep(0.03)
    u32.keybd_event(VK_OEM_3, 0, 0, 0)
    time.sleep(0.06)
    u32.keybd_event(VK_OEM_3, 0, KEYUP, 0)
    u32.keybd_event(VK_MENU, 0, KEYUP, 0)


# 窗口类结构必须全程存活：WNDCLASSEX 里存的是类名指针，注册后系统仍会引用
CLASS_NAME = ctypes.c_wchar_p("ATL:00007FF7DEADBEEF")  # 与 WTL 生成的类名同形
WC = WNDCLASSEXW()
WC.cbSize = ctypes.sizeof(WC)
WC.lpfnWndProc = wndproc_cb
WC.hInstance = k32.GetModuleHandleW(None)
WC.lpszClassName = CLASS_NAME


def make_fake_panel():
    if not u32.RegisterClassExW(ctypes.byref(WC)):
        raise RuntimeError("RegisterClassExW failed: %d" % ctypes.get_last_error())
    hwnd = u32.CreateWindowExW(EX_MASK, CLASS_NAME, "fake-weasel-panel",
                               WS_POPUP, 300, 200, 220, 80, None, None,
                               WC.hInstance, None)
    if not hwnd:
        raise RuntimeError("CreateWindowExW failed: %d" % ctypes.get_last_error())
    return hwnd


def force_foreground(hwnd):
    fg = u32.GetForegroundWindow()
    fg_tid = u32.GetWindowThreadProcessId(fg, None)
    my_tid = k32.GetCurrentThreadId()
    u32.AttachThreadInput(my_tid, fg_tid, True)
    u32.ShowWindow(hwnd, 5)  # SW_SHOW
    u32.SetForegroundWindow(hwnd)
    u32.AttachThreadInput(my_tid, fg_tid, False)
    pump(0.25)
    return u32.GetForegroundWindow() == hwnd


def summarize(tag, evs):
    injected = [e for e in evs if e[3]]  # 只看合成键
    esc = [e for e in injected if e[1] == VK_ESCAPE and e[2] == "DOWN"]
    lefts = sum(1 for e in injected if e[1] == VK_LEFT and e[2] == "DOWN")
    dels = sum(1 for e in injected if e[1] == VK_DELETE and e[2] == "DOWN")
    names = {VK_ESCAPE: "Esc", VK_LEFT: "Left", VK_DELETE: "Del",
             VK_MENU: "Alt", VK_OEM_3: "`", 0xA4: "LMENU", 0xA5: "RMENU",
             0xA2: "LCONTROL", 0xA3: "RCONTROL", 0x10: "Shift"}
    seq = [names.get(vk, hex(vk))
           for _, vk, direction, _ in injected if direction == "DOWN"]
    print("  %-18s 注入键(DOWN) = %s" % (tag, ",".join(seq) if seq else "(无)"))
    print("  %-18s Esc=%d  Left=%d  Delete=%d" % ("", len(esc), lefts, dels))
    return len(esc), lefts, dels


def main():
    original_fg = u32.GetForegroundWindow()
    hwnd = make_fake_panel()
    hook = u32.SetWindowsHookExW(WH_KEYBOARD_LL, hookproc_cb, None, 0)
    if not hook:
        print("!! SetWindowsHookExW 失败，无法验收")
        sys.exit(2)
    print("钩子已安装；假面板 hwnd=%#x" % hwnd)

    ok_fg = force_foreground(hwnd)
    print("假面板是否置为前台:", ok_fg,
          " 前台 hwnd=%#x" % (u32.GetForegroundWindow() or 0))
    if not ok_fg:
        print("!! 无法把假面板置为前台，验收前置条件不成立")
        u32.UnhookWindowsHookEx(hook)
        sys.exit(3)

    # --- 场景 A：候选框可见 ---
    events.clear()
    pump(0.2)
    tap_alt_backquote()
    pump(1.0)
    a = summarize("A 有候选框", list(events))

    # --- 场景 B：隐藏面板（前台 pid 仍是本进程，但没有可见面板）---
    u32.ShowWindow(hwnd, 0)  # SW_HIDE
    pump(0.3)
    events.clear()
    tap_alt_backquote()
    pump(1.0)
    b = summarize("B 无候选框", list(events))

    u32.UnhookWindowsHookEx(hook)
    # 恢复用户原本的前台窗口（假面板已被隐藏）
    if original_fg and u32.IsWindow(original_fg):
        u32.SetForegroundWindow(original_fg)
    u32.DestroyWindow(hwnd)
    print()
    print("== 判定 ==")
    ok_a = a[0] >= 1          # 有候选框 -> 注入了 Esc
    ok_b = b[0] == 0          # 无候选框 -> 没有注入 Esc
    print("  A 先清候选框（出现 Esc）:", ok_a)
    print("  B 直接撤回（无 Esc）    :", ok_b)
    if ok_a and ok_b:
        print("  => 通过：两条分支都符合预期")
        return 0
    print("  => 未通过（见上）")
    return 1


if __name__ == "__main__":
    sys.exit(main())
