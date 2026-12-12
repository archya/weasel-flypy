#include "stdafx.h"
#include "WeaselServerApp.h"
#include <atomic>
#include <cstdio>
#include <cwchar>
#include <filesystem>
#include <string>
#include <vector>
#include "../WeaselUndo/WeaselUndo.h"
#include "../WeaselStats/WeaselStats.h"

static const UINT kWeaselUndoHotkeyId = 1;
static const UINT kWeaselStatsTimerId = 2;  // 输入统计：30s 落盘定时器
static const UINT kWeaselSwapHotkeyId = 3;  // 撤换：Ctrl+Alt+H
static const UINT kWeaselSwapDelayTimerId = 4;  // 撤换：等修饰键松开的轮询（20ms）
static const int kSwapMaxPolls = 150;           // 20ms × 150 = 3s 超时放弃

// —— 全局中英切换：单击 Ctrl（Raw Input）——
// 走命名管道触发，原因是：server 的 pipe 线程持 g_api_mutex 串行处理请求，
// 若在消息线程同步等待响应，而 pipe 线程处理中又要回调 UI/托盘（回到消息线程），
// 两边就会互等；放到独立线程发送即可完全避开。
static void RequestToggleAscii() {
  std::thread([]() {
    weasel::Client client;
    if (client.Connect())
      client.TrayCommand(ID_WEASELTRAY_TOGGLE_ASCII);
  }).detach();
}

// —— 单击 Ctrl 的判定（对齐 librime ascii_composer 的语义，阈值放宽）——
// 按下 Ctrl 后若在 kAsciiTapMaxMs 内直接松开、且中间没有按下别的键，才算"单击"；
// 期间按了其它键（Ctrl+C / Ctrl+V / 本机的 Ctrl+/ 等）即取消，因此不会与组合键冲突。
// 阈值比 librime 的 500ms 宽松：松键稍慢时 500ms 会表现为"按了没反应"。
// 状态只在消息线程访问（WM_INPUT 由消息循环派发），无需加锁。
static const DWORD kAsciiTapMaxMs = 1000;
static bool g_ctrl_down = false;   // Ctrl 当前是否按下（用于识别自动重复）
static bool g_ctrl_dirty = false;  // 本次按下期间是否按过别的键/同时按着别的修饰键
static DWORD g_ctrl_tick = 0;      // 本次按下的时刻

static bool OtherModifierDown() {
  return (::GetAsyncKeyState(VK_SHIFT) & 0x8000) ||
         (::GetAsyncKeyState(VK_MENU) & 0x8000) ||
         (::GetAsyncKeyState(VK_LWIN) & 0x8000) ||
         (::GetAsyncKeyState(VK_RWIN) & 0x8000);
}

static void HandleRawInput(LPARAM lParam) {
  RAWINPUT raw = {0};
  UINT size = sizeof(raw);
  if (::GetRawInputData((HRAWINPUT)lParam, RID_INPUT, &raw, &size,
                        sizeof(RAWINPUTHEADER)) == (UINT)-1)
    return;
  if (raw.header.dwType != RIM_TYPEKEYBOARD)
    return;
  const RAWKEYBOARD& kb = raw.data.keyboard;
  if (kb.VKey == 0xFF)  // 部分键盘发出的伪键，忽略
    return;
  const bool is_up = (kb.Flags & RI_KEY_BREAK) != 0;
  // 不同键盘/驱动上报的 Ctrl 虚拟键码可能是通用码 VK_CONTROL，也可能是左右专用码，
  // 两者都接受（左右 Ctrl 行为一致，与原先 switch_key 里 L/R 同值的设定相同）。
  const bool is_ctrl = (kb.VKey == VK_CONTROL || kb.VKey == VK_LCONTROL ||
                        kb.VKey == VK_RCONTROL);
  if (is_ctrl) {
    if (is_up) {
      if (g_ctrl_down) {
        g_ctrl_down = false;
        // 单击 = 按下后阈值内松开、期间没按过别的键、且当时没有同时按着别的修饰键
        if (!g_ctrl_dirty && ::GetTickCount() - g_ctrl_tick <= kAsciiTapMaxMs)
          RequestToggleAscii();  // 单击 Ctrl → 全局中英切换
      }
    } else if (!g_ctrl_down) {
      // 只在"已确认松开 → 再次按下"时开启新一轮；按住不放产生的自动重复不会走到
      // 这里，所以长按后松手不会误切。若某次抬起事件丢失导致状态残留，也会在下一次
      // 按下时被重新计时（自愈，最多损失一次点击）。
      g_ctrl_down = true;
      g_ctrl_tick = ::GetTickCount();
      g_ctrl_dirty = OtherModifierDown();
    }
  } else if (!is_up && g_ctrl_down) {
    g_ctrl_dirty = true;  // 期间按了别的键 → 本次不是单击（Ctrl+C / Ctrl+/ 等）
  }
}

// —— 撤回热键：判断"当前是否有候选框" ——
// 候选窗不是服务端那个面板：WeaselTSF/CandidateList.cpp 在前台应用进程里自己
// UI::Create 了一份 UI/WeaselPanel（服务端的 m_ui 只画状态提示与托盘图标）。
// 因此按前台进程 pid 过滤顶层窗口，找"可见的小狼毫面板"。
// 面板类名由 WTL 动态生成（实测 "ATL:00007FF746D40E20"，含模块地址，各进程不同），
// 不能硬编码类名；改用稳定的窗口特征：WS_EX_LAYERED|TOOLWINDOW|TOPMOST|NOACTIVATE，
// 且类名以 "ATL:" 开头、矩形非空、窗口可见。实测这组特征全系统只有小狼毫面板满足。
// 万一判据在某些应用里失效，最多退化为"没检测到 -> 直接撤回"（即原行为），不会更糟。
static const DWORD kWeaselPanelExStyle =
    WS_EX_LAYERED | WS_EX_TOOLWINDOW | WS_EX_TOPMOST |
    0x08000000L;  // WS_EX_NOACTIVATE（直接写数值，避免旧 SDK 未定义）

struct CandidateWindowProbe {
  DWORD foreground_pid;
  bool found;
};

static BOOL CALLBACK FindCandidateWindowProc(HWND hwnd, LPARAM lParam) {
  auto* probe = reinterpret_cast<CandidateWindowProbe*>(lParam);
  if (!::IsWindowVisible(hwnd))
    return TRUE;
  DWORD pid = 0;
  ::GetWindowThreadProcessId(hwnd, &pid);
  if (pid != probe->foreground_pid)
    return TRUE;
  const DWORD ex = static_cast<DWORD>(::GetWindowLongW(hwnd, GWL_EXSTYLE));
  if ((ex & kWeaselPanelExStyle) != kWeaselPanelExStyle)
    return TRUE;
  wchar_t cls[32] = {0};
  if (::GetClassNameW(hwnd, cls, 32) < 4 || cls[0] != L'A' ||
      cls[1] != L'T' || cls[2] != L'L' || cls[3] != L':')
    return TRUE;
  RECT rc = {0};
  ::GetWindowRect(hwnd, &rc);
  if (rc.right <= rc.left || rc.bottom <= rc.top)
    return TRUE;
  probe->found = true;
  return FALSE;  // 找到一个即可
}

static bool HasVisibleCandidateWindow() {
  HWND fg = ::GetForegroundWindow();
  if (!fg)
    return false;
  DWORD pid = 0;
  ::GetWindowThreadProcessId(fg, &pid);
  if (!pid)
    return false;
  CandidateWindowProbe probe = {pid, false};
  ::EnumWindows(FindCandidateWindowProc, reinterpret_cast<LPARAM>(&probe));
  return probe.found;
}

// —— 撤换功能：撤回键之后补一次 VK_SELECT 探针 ——
// 与 CandidateList.cpp 候选点击用的完全同一机制：TSF 收到该键后同步问 server，
// server 的 _Respond 才有机会把待上屏变量以 commit= 回写、由 DoEditSession 插入应用。
// 必须排在撤回键之后、且单独一次 SendInput：前台线程消息队列 FIFO，每个键的
// _ProcessKeyEvent 都同步等 server 响应，故探针的 _Respond 必在撤回全部完成之后。
static void InjectSwapProbeKey() {
  INPUT inputs[2] = {0};
  inputs[0].type = INPUT_KEYBOARD;
  inputs[0].ki.wVk = VK_SELECT;
  inputs[1].type = INPUT_KEYBOARD;
  inputs[1].ki.wVk = VK_SELECT;
  inputs[1].ki.dwFlags = KEYEVENTF_KEYUP;
  ::SendInput(2, inputs, sizeof(INPUT));
}

// 撤换只在消息线程访问这两个状态（WM_HOTKEY / WM_TIMER 由同一消息循环派发）。
static bool g_swap_pending = false;
static int g_swap_polls = 0;

static void DoSwap() {
  // 一次上屏只给撤换一次机会：闸门用掉后完全不动作，绝不能再退化成普通撤回，
  // 否则撤回栈里更早的上屏项会被连续热键逐个删掉（换完再按 = 又撤回一个词）。
  // 上屏后插入过其它透传字符时同样拒绝，光标已不紧邻上屏文本，撤回会删错位置。
  if (!WeaselUndo::instance().ConsumeSwapChance())
    return;
  // 先撤回（保留待上屏变量），成功且变量有效才注入探针键。
  // 变量为空时零额外按键、零额外 IPC（本次上屏没有可换的候选）。
  bool undone = WeaselUndo::instance().UndoLast(
      HasVisibleCandidateWindow(), /*preserve_swap=*/true);
  if (undone && WeaselUndo::instance().ArmSwap())
    InjectSwapProbeKey();
}

static LRESULT CALLBACK WeaselUndoHotkeyWndProc(HWND hwnd, UINT msg,
                                                WPARAM wParam, LPARAM lParam) {
  if (msg == WM_HOTKEY) {
    if (wParam == kWeaselUndoHotkeyId) {
      // 有候选框 -> 先清候选框再撤回；没有 -> 直接撤回（不向应用注入无谓的 Esc）。
      // 清空与撤回在同一批 SendInput 里由 UndoLast 完成，保证 Esc 先被 TSF 处理完。
      WeaselUndo::instance().UndoLast(HasVisibleCandidateWindow());
    } else if (wParam == kWeaselSwapHotkeyId) {
      // 不能立刻撤回：此刻物理 Ctrl+Alt 仍按住，撤回键注入的 VK_DELETE 会被
      // Winlogon / 键盘驱动层当成 SAS（Ctrl+Alt+Del）弹出安全界面。
      // UndoLast 的中和前缀只发 keyup，改的是逻辑键盘状态、松不开物理键，挡不住。
      // 故这里只置 pending，等 Ctrl/Alt 真的松开后再由定时器执行 DoSwap()。
      g_swap_pending = true;
      g_swap_polls = 0;
      ::SetTimer(hwnd, kWeaselSwapDelayTimerId, 20, NULL);
    }
    return 0;
  }
  if (msg == WM_INPUT) {
    // 全局中英切换的按键来源（RAWINPUT 打在注册时指定的本窗口上，
    // 与前台窗口无关）。已处理本消息，按 MSDN 要求返回 0。
    HandleRawInput(lParam);
    return 0;
  }
  if (msg == WM_TIMER) {
    if (wParam == kWeaselStatsTimerId) {
      WeaselStats::instance().Flush();  // 输入统计：每 30s 落盘（dirty 才写）
      return 0;
    }
    if (wParam == kWeaselSwapDelayTimerId) {
      // 20ms 一拍，直到 Ctrl/Alt 的物理按下位清零；3s 仍不松手就放弃本次撤换
      // （变量与撤回栈都不动，用户松手后重新按热键即可）。
      if (!g_swap_pending || ++g_swap_polls > kSwapMaxPolls) {
        ::KillTimer(hwnd, kWeaselSwapDelayTimerId);
        g_swap_pending = false;
        return 0;
      }
      // 延迟期间没有向系统注入过任何键，GetAsyncKeyState 反映真实物理状态；
      // 同文件 OtherModifierDown() 用的是同一通道，已实测可靠。
      if ((::GetAsyncKeyState(VK_CONTROL) & 0x8000) ||
          (::GetAsyncKeyState(VK_MENU) & 0x8000))
        return 0;
      ::KillTimer(hwnd, kWeaselSwapDelayTimerId);
      g_swap_pending = false;
      DoSwap();
      return 0;
    }
    return 0;
  }
  return ::DefWindowProcW(hwnd, msg, wParam, lParam);
}

// —— 输入统计·删除指定时段数据（按日期；今日精确到小时，历史日整日）——
// 菜单点击 → detached 线程弹输入对话框 → 校验起止小时（0~23，含首尾）→
// WeaselStats::DeleteHourRange → Flush → 结果弹窗。
// 对话框模板在运行时拼装（DLGTEMPLATE），不改 .rc 对话框资源、不需多语言资源块；
// 文本与「输入统计」汇总弹窗一致，固定简体中文。

struct StatsDeleteCtx {
  std::string date;      // 归一化后的 YYYY-MM-DD
  int hour_begin = -1;
  int hour_end = -1;
  bool reset_speed = true;
  bool confirmed = false;
};

// 归一化日期输入 → "YYYY-MM-DD"。允许的写法（宽容但校验范围）：
//   2026-12-05 / 2026/12/5 / 2026.12.05 / 20261205 / 12-05（自动补当年）
// 返回 false 表示格式或日期非法（月份 1~12、日 1~31 且不超过当月天数）。
static bool NormalizeDateInput(const std::wstring& in, std::string& out) {
  std::wstring s;
  for (wchar_t c : in) {
    if (c == L' ' || c == L'\t') continue;
    s.push_back(c);
  }
  if (s.empty()) return false;
  auto is_digit = [](wchar_t c) { return c >= L'0' && c <= L'9'; };

  int y = 0, m = 0, d = 0;
  size_t sep = s.find_first_not_of(L"0123456789");
  if (sep == std::wstring::npos) {
    // 纯数字：YYYYMMDD（8 位）或 MMDD（4 位，当年）
    int v = 0;
    for (wchar_t c : s) {
      if (!is_digit(c)) return false;
      v = v * 10 + (c - L'0');
      if (v > 99999999) return false;
    }
    if (s.size() == 8) {
      y = v / 10000;
      m = (v / 100) % 100;
      d = v % 100;
    } else if (s.size() == 4) {
      SYSTEMTIME st;
      ::GetLocalTime(&st);
      y = st.wYear;
      m = v / 100;
      d = v % 100;
    } else {
      return false;
    }
  } else {
    // 带分隔符：统一按非数字切分
    std::vector<int> parts;
    std::wstring cur;
    for (wchar_t c : s) {
      if (is_digit(c)) {
        cur.push_back(c);
      } else if (c == L'-' || c == L'/' || c == L'.') {
        if (cur.empty()) return false;
        parts.push_back(std::stoi(cur));
        cur.clear();
      } else {
        return false;
      }
    }
    if (cur.empty()) return false;
    parts.push_back(std::stoi(cur));
    if (parts.size() == 3) {
      y = parts[0];
      m = parts[1];
      d = parts[2];
    } else if (parts.size() == 2) {  // M-D → 当年
      SYSTEMTIME st;
      ::GetLocalTime(&st);
      y = st.wYear;
      m = parts[0];
      d = parts[1];
    } else {
      return false;
    }
  }

  if (y < 2000 || y > 2100 || m < 1 || m > 12 || d < 1 || d > 31) return false;
  static const int kDays[12] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
  int dim = kDays[m - 1];
  bool leap = (y % 4 == 0 && y % 100 != 0) || (y % 400 == 0);
  if (m == 2 && leap) dim = 29;
  if (d > dim) return false;

  char buf[16];
  snprintf(buf, sizeof(buf), "%04d-%02d-%02d", y, m, d);
  out = buf;
  return true;
}

// 今日日期字符串（与落盘 date 字段同格式），用于对话框预填。
static std::string TodayDateStr() {
  SYSTEMTIME st;
  ::GetLocalTime(&st);
  char buf[16];
  snprintf(buf, sizeof(buf), "%04d-%02d-%02d", st.wYear, st.wMonth, st.wDay);
  return std::string(buf);
}

// UTF-8/ASCII → wide（仅用于日期这类纯数字串）。
static std::wstring ToWide(const std::string& s) {
  int n = ::MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, nullptr, 0);
  if (n <= 1) return std::wstring();
  std::wstring out(static_cast<size_t>(n - 1), L'\0');
  ::MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, &out[0], n);
  return out;
}

// 读取小时输入框：留空 → def；非 0~23 整数 → false。
static bool ParseOptionalHour(HWND hdlg, int id, int def, int& out) {
  wchar_t buf[32] = {0};
  ::GetDlgItemTextW(hdlg, id, buf, 32);
  bool empty = true;
  for (const wchar_t* p = buf; *p; ++p) {
    if (*p != L' ' && *p != L'\t') {
      empty = false;
      break;
    }
  }
  if (empty) {
    out = def;
    return true;
  }
  int v = 0;
  if (swscanf_s(buf, L"%d", &v) != 1 || v < 0 || v > 23) return false;
  out = v;
  return true;
}

// 流式写入 DLGTEMPLATE：本质是按布局规则排布的 WORD 序列（DWORD 对齐）。
class DialogTemplateStream {
 public:
  std::vector<WORD>& words;
  explicit DialogTemplateStream(std::vector<WORD>& w) : words(w) {}
  void Word(WORD v) { words.push_back(v); }
  void Dword(DWORD v) {
    Word(LOWORD(v));
    Word(HIWORD(v));
  }
  void Str(const wchar_t* s) {
    do {
      Word(static_cast<WORD>(*s));
    } while (*s++);
  }
  // 追加一个控件；class 用 0xFFFF + 原子序号（0x0080 BUTTON / 0x0081 EDIT /
  // 0x0082 STATIC），title 为内联字符串（可为空串）。
  // 布局严格照 DLGITEMTEMPLATE 规范：style/exStyle(各 DWORD) + x,y,cx,cy + id +
  // class(0xFFFF+序号) + title(含结尾 NUL) + cbCreationData(WORD) + 对齐填充。
  // 两个易错点（曾导致 CreateDialogIndirectParamW 静默返回 NULL）：
  //   1) 标题后的 cbCreationData 必须写一个 0，漏了会用下一个控件的 style 低字
  //      当时长解析，控件之间错位；单控件读越界侥幸成功，≥2 个必失败。
  //   2) 对齐单位是 4 字节（word 下标为偶数），不是 4 个 word（8 字节）——多补的
  //      填充同样会让解析器错位。
  void Item(DWORD style, int x, int y, int cx, int cy, WORD id, WORD cls,
            const wchar_t* title) {
    while (words.size() & 0x1) Word(0);  // 4 字节（DWORD）对齐
    Dword(style);
    Dword(0);  // dwExtendedStyle
    Word(static_cast<WORD>(x));
    Word(static_cast<WORD>(y));
    Word(static_cast<WORD>(cx));
    Word(static_cast<WORD>(cy));
    Word(id);
    Word(0xFFFF);
    Word(cls);
    Str(title);
    Word(0);  // cbCreationData：无附加创建数据
  }
};

static void BuildStatsDeleteTemplate(std::vector<WORD>& w) {
  DialogTemplateStream t(w);
  t.Dword(WS_POPUP | WS_CAPTION | WS_SYSMENU | DS_MODALFRAME | DS_CENTER |
          DS_SETFONT);
  t.Dword(0);  // dwExtendedStyle
  t.Word(10);  // 控件数
  t.Word(10);
  t.Word(10);
  t.Word(180);
  t.Word(128);  // x y cx cy（DLU，DS_CENTER 生效时 x/y 仅占位）
  t.Word(0);    // 菜单：无
  t.Word(0);    // 类：默认对话框类
  t.Str(L"删除指定时段的输入数据");
  t.Word(9);
  t.Str(L"Microsoft YaHei UI");  // DS_SETFONT 字体
  t.Item(WS_CHILD | WS_VISIBLE, 10, 10, 76, 9, 0, 0x0082,
         L"日期 (YYYY-MM-DD)：");
  t.Item(WS_CHILD | WS_VISIBLE | WS_BORDER | WS_TABSTOP | WS_GROUP |
             ES_AUTOHSCROLL,
         90, 8, 60, 13, 1004, 0x0081, L"");
  t.Item(WS_CHILD | WS_VISIBLE, 10, 30, 76, 9, 0, 0x0082, L"开始小时 (0~23)：");
  t.Item(WS_CHILD | WS_VISIBLE | WS_BORDER | WS_TABSTOP | ES_AUTOHSCROLL, 90,
         28, 30, 13, 1001, 0x0081, L"");
  t.Item(WS_CHILD | WS_VISIBLE, 10, 50, 76, 9, 0, 0x0082, L"结束小时 (0~23)：");
  t.Item(WS_CHILD | WS_VISIBLE | WS_BORDER | WS_TABSTOP | ES_AUTOHSCROLL, 90,
         48, 30, 13, 1002, 0x0081, L"");
  t.Item(WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_AUTOCHECKBOX, 10, 68, 162, 10,
         1003, 0x0080, L"同时清零今日最快速度");
  t.Item(WS_CHILD | WS_VISIBLE, 10, 82, 166, 20, 0, 0x0082,
         L"历史日期无小时明细，将整日删除。\n小时段仅对今日生效。");
  t.Item(WS_CHILD | WS_VISIBLE | WS_TABSTOP | WS_GROUP | BS_DEFPUSHBUTTON, 36,
         106, 50, 14, IDOK, 0x0080, L"确定");
  t.Item(WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON, 96, 106, 50, 14, IDCANCEL,
         0x0080, L"取消");
}

static INT_PTR CALLBACK StatsDeleteDlgProc(HWND hdlg, UINT msg, WPARAM wparam,
                                           LPARAM lparam) {
  switch (msg) {
    case WM_INITDIALOG: {
      ::SetWindowLongPtrW(hdlg, GWLP_USERDATA, static_cast<LONG_PTR>(lparam));
      ::SendDlgItemMessageW(hdlg, 1003, BM_SETCHECK, BST_CHECKED, 0);
      // 预填：日期=今日，小时段=0~23（留空也按整日处理）
      std::wstring today = ToWide(TodayDateStr());
      ::SetDlgItemTextW(hdlg, 1004, today.c_str());
      ::SetDlgItemTextW(hdlg, 1001, L"0");
      ::SetDlgItemTextW(hdlg, 1002, L"23");
      ::SetFocus(::GetDlgItem(hdlg, 1004));
      return FALSE;  // 焦点已自行设置
    }
    case WM_COMMAND: {
      const WORD id = LOWORD(wparam);
      if (id != IDOK && id != IDCANCEL)
        break;
      auto* ctx = reinterpret_cast<StatsDeleteCtx*>(
          ::GetWindowLongPtrW(hdlg, GWLP_USERDATA));
      if (id == IDOK) {
        wchar_t buf[32] = {0};
        // 1) 日期
        ::GetDlgItemTextW(hdlg, 1004, buf, 32);
        std::string date;
        if (!NormalizeDateInput(buf, date)) {
          ::MessageBoxW(hdlg,
                        L"日期格式无法识别，请用 YYYY-MM-DD（如 2026-12-05），\n"
                        L"也接受 2026/12/5、20261205、12-05（自动补当年）。",
                        L"输入有误", MB_OK | MB_ICONWARNING);
          ::SetFocus(::GetDlgItem(hdlg, 1004));
          return TRUE;
        }
        // 2) 小时段：留空 = 全时段（开始 0 / 结束 23）
        int hb = 0, he = 23;
        if (!ParseOptionalHour(hdlg, 1001, 0, hb)) {
          ::MessageBoxW(hdlg, L"开始小时须为 0~23 的整数（留空表示 0）。",
                        L"输入有误", MB_OK | MB_ICONWARNING);
          ::SetFocus(::GetDlgItem(hdlg, 1001));
          return TRUE;
        }
        if (!ParseOptionalHour(hdlg, 1002, 23, he)) {
          ::MessageBoxW(hdlg, L"结束小时须为 0~23 的整数（留空表示 23）。",
                        L"输入有误", MB_OK | MB_ICONWARNING);
          ::SetFocus(::GetDlgItem(hdlg, 1002));
          return TRUE;
        }
        if (hb > he) {
          int t = hb;
          hb = he;
          he = t;  // 倒序输入自动交换
        }
        ctx->date = date;
        ctx->hour_begin = hb;
        ctx->hour_end = he;
        ctx->reset_speed = ::SendDlgItemMessageW(hdlg, 1003, BM_GETCHECK, 0,
                                                 0) == BST_CHECKED;
        ctx->confirmed = true;
      }
      ::EndDialog(hdlg, id);
      return TRUE;
    }
    case WM_CLOSE:
      ::EndDialog(hdlg, IDCANCEL);
      return TRUE;
  }
  return FALSE;
}

WeaselServerApp::WeaselServerApp()
    : m_handler(std::make_unique<RimeWithWeaselHandler>(&m_ui)),
      tray_icon(m_ui) {
  // m_handler.reset(new RimeWithWeaselHandler(&m_ui));
  m_server.SetRequestHandler(m_handler.get());
  SetupMenuHandlers();
}

WeaselServerApp::~WeaselServerApp() {}

int WeaselServerApp::Run() {
  if (!m_server.Start())
    return -1;

  // [network disabled] 已关闭 WinSparkle 自动更新检查（不联网）
  // win_sparkle_set_appcast_url("http://localhost:8000/weasel/update/appcast.xml");
  // win_sparkle_set_registry_path("Software\\Rime\\Weasel\\Updates");
  // if (GetThreadUILanguage() ==
  //     MAKELANGID(LANG_CHINESE, SUBLANG_CHINESE_TRADITIONAL))
  //   win_sparkle_set_lang("zh-TW");
  // else if (GetThreadUILanguage() ==
  //          MAKELANGID(LANG_CHINESE, SUBLANG_CHINESE_SIMPLIFIED))
  //   win_sparkle_set_lang("zh-CN");
  // else
  //   win_sparkle_set_lang("en");
  // win_sparkle_init();
  m_ui.Create(m_server.GetHWnd());

  m_handler->Initialize();
  m_handler->OnUpdateUI([this]() { tray_icon.RequestRefresh(); });

  tray_icon.Create(m_server.GetHWnd());
  m_server.SetTrayRefreshCallback([this]() { tray_icon.ApplyRefresh(); });
  tray_icon.RequestRefresh();

  // —— 撤回热键 Alt+` / 撤换热键 Ctrl+Alt+H；全局中英切换用 Raw Input 监听"单击 Ctrl" ——
  // 建隐藏 message-only 窗口，由下方 m_server.Run() 的 WTL 消息循环泵送
  // WM_HOTKEY / WM_INPUT。Alt 非 SAS 组合，安全可用；message-only 窗口同样可以
  // 作为 Raw Input 的 hwndTarget（已实测收到 WM_INPUT）。
  WNDCLASSEXW wc = {sizeof(wc)};
  wc.lpfnWndProc = WeaselUndoHotkeyWndProc;
  wc.hInstance = ::GetModuleHandle(NULL);
  wc.lpszClassName = L"WeaselUndoHotkeyWnd";
  ::RegisterClassExW(&wc);
  HWND hotkey_wnd = ::CreateWindowExW(0, wc.lpszClassName, NULL, 0,
                                      0, 0, 0, 0, HWND_MESSAGE, NULL,
                                      wc.hInstance, NULL);
  if (hotkey_wnd) {
    ::RegisterHotKey(hotkey_wnd, kWeaselUndoHotkeyId,
                     MOD_ALT, VK_OEM_3);
    // 注册本身不是 SAS（只有 Ctrl+Alt+Del 是），但撤回键注入 VK_DELETE 时
    // 若物理 Ctrl+Alt 仍按住会被合成 SAS；故 WM_HOTKEY 分支延迟到松手再执行。
    ::RegisterHotKey(hotkey_wnd, kWeaselSwapHotkeyId,
                     MOD_CONTROL | MOD_ALT, 'H');
    ::SetTimer(hotkey_wnd, kWeaselStatsTimerId, 30000, NULL);  // 输入统计：30s 落盘
    // 全局中英切换：单击 Ctrl。这里刻意不用 RegisterHotKey —— 它表达不了"单独点一下
    // 修饰键"，而且会独占组合键、屏蔽其它程序对该组合的使用（原先占用 Ctrl+Alt+/ 就
    // 有此副作用）。Raw Input 不吞键、不给按键路径加延迟（WM_INPUT 是投递到本窗口
    // 消息队列的，不像低级键盘钩子那样在系统输入路径上同步回调），窗口非前台也能收到。
    RAWINPUTDEVICE rid = {0x01, 0x06, RIDEV_INPUTSINK, hotkey_wnd};
    if (!::RegisterRawInputDevices(&rid, 1, sizeof(rid)))
      ::OutputDebugStringW(L"[WeaselServer] RegisterRawInputDevices failed\n");
  }

  int ret = m_server.Run();

  // 输入统计：服务退出前落盘（确保最后 30s 窗口内数据不丢）
  WeaselStats::instance().Flush();

  // 清理热键、Raw Input 注册与隐藏窗口
  if (hotkey_wnd) {
    ::UnregisterHotKey(hotkey_wnd, kWeaselUndoHotkeyId);
    ::UnregisterHotKey(hotkey_wnd, kWeaselSwapHotkeyId);
    // 注销 Raw Input（RIDEV_REMOVE 要求 hwndTarget 为 NULL）
    RAWINPUTDEVICE rid_remove = {0x01, 0x06, RIDEV_REMOVE, NULL};
    ::RegisterRawInputDevices(&rid_remove, 1, sizeof(rid_remove));
    ::DestroyWindow(hotkey_wnd);
  }
  ::UnregisterClassW(wc.lpszClassName, wc.hInstance);

  tray_icon.DisableRefresh();
  m_handler->Finalize();
  m_ui.Destroy();
  tray_icon.RemoveIcon();
  // win_sparkle_cleanup();  // [network disabled]

  return ret;
}

void WeaselServerApp::SetupMenuHandlers() {
  std::filesystem::path dir = install_dir();
  m_server.AddMenuHandler(ID_WEASELTRAY_QUIT,
                          [this] { return m_server.Stop() == 0; });
  m_server.AddMenuHandler(ID_WEASELTRAY_DEPLOY,
                          std::bind(execute, dir / L"WeaselDeployer.exe",
                                    std::wstring(L"/deploy")));
  m_server.AddMenuHandler(
      ID_WEASELTRAY_SETTINGS,
      std::bind(execute, dir / L"WeaselDeployer.exe", std::wstring()));
  m_server.AddMenuHandler(
      ID_WEASELTRAY_DICT_MANAGEMENT,
      std::bind(execute, dir / L"WeaselDeployer.exe", std::wstring(L"/dict")));
  m_server.AddMenuHandler(
      ID_WEASELTRAY_SYNC,
      std::bind(execute, dir / L"WeaselDeployer.exe", std::wstring(L"/sync")));
  m_server.AddMenuHandler(ID_WEASELTRAY_WIKI,
                          std::bind(open, L"https://rime.im/docs/"));
  m_server.AddMenuHandler(ID_WEASELTRAY_HOMEPAGE,
                          std::bind(open, L"https://rime.im/"));
  m_server.AddMenuHandler(ID_WEASELTRAY_FORUM,
                          std::bind(open, L"https://rime.im/discuss/"));
  m_server.AddMenuHandler(ID_WEASELTRAY_CHECKUPDATE, check_update);
  m_server.AddMenuHandler(ID_WEASELTRAY_INSTALLDIR, std::bind(explore, dir));
  m_server.AddMenuHandler(ID_WEASELTRAY_USERCONFIG,
                          std::bind(explore, WeaselUserDataPath()));
  m_server.AddMenuHandler(ID_WEASELTRAY_LOGDIR,
                          std::bind(explore, WeaselLogPath()));
  // B2：托盘菜单「输入统计」→ 显示今日汇总
  // 复用 check_update() 的「std::thread(...).detach()」模式：把模态 MessageBoxW 放到独立 detached 线程，
  // 回调立即 return true，使 WeaselServer 的 IPC/RPC 线程与 UI 主循环不被模态框阻塞，
  // 从而避免语言栏宿主进程（explorer / 前台 app）在用户关窗前一直等待 IPC 应答而卡顿。
  // ShowInfoBoxInForeground 额外把本线程输入队列附加到前台线程，使弹窗自动置前并获得焦点。
  m_server.AddMenuHandler(ID_WEASELTRAY_STATS, []() {
    WeaselStats::Snapshot snap;
    WeaselStats::instance().SnapshotCurrent(snap);
    std::wstring msg = L"小狼毫输入统计（今日 ";
    msg += std::wstring(snap.date.begin(), snap.date.end());
    msg += L"）\n────────────────\n";
    msg += L"总录入字数 : " + std::to_wstring(snap.total) + L"\n";
    msg += L"  汉字 " + std::to_wstring(snap.chinese) +
           L"  英文 " + std::to_wstring(snap.english) +
           L"  数字 " + std::to_wstring(snap.digit) +
           L"  标点 " + std::to_wstring(snap.punct) +
           L"  其他 " + std::to_wstring(snap.other) + L"\n";
    msg += L"净录入字数 : " + std::to_wstring(snap.netTotal) +
           L"  （更正 " + std::to_wstring(snap.correctedChars) + L" 字）\n";
    msg += L"最快速度   : 全部 " + std::to_wstring(snap.maxSpeed) +
           L" | 仅汉字 " + std::to_wstring(snap.maxSpeedChinese) + L" （字/分）\n";
    msg += L"最快净速度 : 全字符 " + std::to_wstring(snap.maxSpeedNet) +
           L" | 汉字 " + std::to_wstring(snap.maxSpeedNetCn) + L" （字/分）\n";
    int peak = 0;
    for (int h = 0; h < 24; ++h) if (snap.hourly[h] > peak) peak = snap.hourly[h];
    msg += L"时段峰值   : " + std::to_wstring(peak) + L" 字/小时";
    WeaselServerApp::ShowInfoBoxInForeground(msg, L"输入统计");
    return true;
  });
  // 删除指定时段数据（按日期选择；今日可精确到小时，历史日只有日级聚合）：
  // detached 线程 + AttachThreadInput 同款
  // 模式弹输入对话框，不阻塞 IPC/RPC 线程；确认后改内存态并立即 Flush 落盘。
  m_server.AddMenuHandler(ID_WEASELTRAY_STATS_DELETE, []() {
    std::thread([]() {
      static std::atomic<bool> dialog_open{false};  // 防重复点击叠出多个对话框
      if (dialog_open.exchange(true))
        return;
      HWND fg = ::GetForegroundWindow();
      DWORD fg_tid = fg ? ::GetWindowThreadProcessId(fg, nullptr) : 0;
      DWORD my_tid = ::GetCurrentThreadId();
      if (fg_tid && fg_tid != my_tid) ::AttachThreadInput(my_tid, fg_tid, TRUE);
      std::vector<WORD> tpl_words;
      BuildStatsDeleteTemplate(tpl_words);
      StatsDeleteCtx ctx;
      ::DialogBoxIndirectParamW(
          ::GetModuleHandle(nullptr),
          reinterpret_cast<LPCDLGTEMPLATE>(tpl_words.data()), nullptr,
          StatsDeleteDlgProc, reinterpret_cast<LPARAM>(&ctx));
      if (fg_tid && fg_tid != my_tid) ::AttachThreadInput(my_tid, fg_tid, FALSE);
      dialog_open = false;
      if (!ctx.confirmed)
        return;
      const WeaselStats::DeleteResult r = WeaselStats::instance().DeleteByDate(
          ctx.date, ctx.hour_begin, ctx.hour_end, ctx.reset_speed);
      WeaselStats::instance().Flush();
      WeaselStats::Snapshot snap;
      WeaselStats::instance().SnapshotCurrent(snap);
      const std::wstring wdate = ToWide(ctx.date);
      const bool is_today = (ctx.date == TodayDateStr());
      wchar_t range[32];
      swprintf_s(range, L"%02d:00~%02d:59", ctx.hour_begin, ctx.hour_end);
      std::wstring msg;
      if (!r.found) {
        msg = wdate + L" 没有输入记录，未做修改。";
        // 顺手列出最近有记录的日期，避免用户瞎猜
        std::vector<std::string> dates = WeaselStats::instance().HistoryDates();
        if (!dates.empty()) {
          msg += L"\n────────────────\n最近有记录的日期（最新 5 天）：";
          size_t shown = 0;
          for (size_t i = dates.size(); i > 0 && shown < 5; --i, ++shown)
            msg += L"\n  " + ToWide(dates[i - 1]);
        }
        msg += L"\n今日（" + ToWide(TodayDateStr()) + L"）已有记录：" +
               std::to_wstring(snap.total) + L" 码点";
      } else if (r.whole_day && !is_today) {
        msg = L"已删除 " + wdate + L" 整日数据。\n────────────────\n";
        msg += L"删除码点数 : " + std::to_wstring(r.removed) + L"\n";
        msg += L"（该日只有日级统计、没有小时分布，故整日删除）";
      } else if (r.removed <= 0) {
        msg = wdate + L" " + range + L" 没有输入记录，未做修改。";
      } else {
        msg = L"已删除 " + wdate + L" " + range + L" 的输入数据。\n────────────────\n";
        msg += L"删除码点数 : " + std::to_wstring(r.removed) + L"\n";
        msg += L"当日总录入 : " + std::to_wstring(r.old_total) + L" → " +
               std::to_wstring(r.new_total) + L"\n";
        msg += L"当日净录入 : " + std::to_wstring(snap.netTotal) + L"\n";
        if (ctx.reset_speed)
          msg += L"当日最快速度已清零（正常打字后重新累计）";
      }
      WeaselServerApp::ShowInfoBoxInForeground(msg, L"输入统计");
    }).detach();
    return true;
  });
}
