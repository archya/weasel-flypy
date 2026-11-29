#pragma once
#include <windows.h>
#include <deque>
#include <vector>
#include "../WeaselStats/WeaselStats.h"  // A7：撤回时记入纠错统计

// 撤回功能：上屏字符数栈（进程内全局单例，跨所有窗口/会话共享）
// 第一步：Record() 在每次上屏时压入字符数与提交时的前台线程。
// 第二步：UndoLast() 由撤回热键调用，校验窗口后模拟退格删除最近一次上屏文本。
//
// 删除方式：键盘注入（← 左移 N 次定位光标 + VK_DELETE 前向删 N 次）。
//   适用：记事本 / LibreOffice Writer / 多数标准 EDIT 类编辑控件（已实测）。
//   不适用：Chromium 的 contentEditable（如 WorkBuddy 聊天框）——它过滤 SendInput 合成键，
//   且无 ValuePattern 供 UI Automation 改写，两条路都走不通（已确认，故不在本功能范围）。
#pragma comment(lib, "user32.lib")

struct WeaselUndoItem {
    int charCount;  // 上屏字符数（UTF-16 单元数，与 VK_DELETE 发送次数一致）
    int codePointCount;  // 上屏码点数（代理对算 1，与 WeaselStats::Add 同口径；撤回时计更正字符数）
    DWORD threadId; // 提交时的前台线程，撤回时用于校验窗口，避免误删别处
    DWORD processId; // 提交时的前台进程，进程变化则清空旧栈（按进程 id 丢弃旧栈）
};

class WeaselUndo {
public:
    static WeaselUndo& instance() {
        static WeaselUndo inst;
        return inst;
    }

    // 第一步：记录一次上屏，压入栈（不区分中/英/数/符，全部记录）
    void Record(const std::wstring& text) {
        DWORD tid = 0, pid = 0;
        HWND fg = ::GetForegroundWindow();
        if (fg) tid = ::GetWindowThreadProcessId(fg, &pid);
        // 按前台进程 id 丢弃旧栈：进程变化（切到别的程序/窗口）则清空，
        // 使栈内只剩当前进程的项，避免跨窗口/跨程序误删。
        if (!m_items.empty() && m_items.back().processId != pid) {
            m_items.clear();
        }
        int cp = 0;
        for (size_t i = 0; i < text.size();) {
            wchar_t w = text[i];
            if (w >= 0xD800 && w <= 0xDBFF && i + 1 < text.size() &&
                text[i + 1] >= 0xDC00 && text[i + 1] <= 0xDFFF)
                i += 2;  // 代理对 = 1 个码点
            else
                i += 1;
            ++cp;
        }
        m_items.push_back({static_cast<int>(text.length()), cp, tid, pid});
        while (m_items.size() > kMaxItems) m_items.pop_front();
    }

    // 第二步（撤回热键调用）：弹栈顶，校验前台窗口后模拟退格删除。
    // clear_candidates_first：调用方检测到候选框开着时置 true，在撤回键之前插入一次 Esc。
    //   Esc 由 TSF 走正常按键链路（librime editor 绑定 XK_Escape -> CancelComposition
    //   -> ctx->Clear()），引擎清组字的同时客户端的 composition / 候选窗一并消失。
    //   只在服务端调 clear_composition 不行：inline_preedit 的组字文本由 TSF 客户端
    //   持有，引擎状态变了客户端那半边也不会自己消失。
    //   Esc 必须和撤回键放在同一次 SendInput 里：Esc 的 keydown 由前台线程同步处理完
    //   之后才会取走方向键/删除键，撤回才不会落在组字态上（组字态下 ← 是移动组字
    //   光标、Delete 会被 IME 吃掉，正是本次要修的乱删现象）。
    bool UndoLast(bool clear_candidates_first = false) {
        // 先中和触发热键的修饰键（Alt/` 物理仍按住）：否则目标程序会收到
        // "Alt+Left（浏览器后退等）/ Alt+Delete / Alt+Esc（切换窗口）"，
        // 移动、删除与清候选全部失效。仅发 keyup（不补 keydown），用户松手时
        // 系统会补真实 keyup，状态自洽。
        std::vector<INPUT> inputs;
        inputs.reserve(16);
        {
            INPUT u = {0};
            u.type = INPUT_KEYBOARD;
            u.ki.dwFlags = KEYEVENTF_KEYUP;
            u.ki.wVk = VK_LCONTROL; inputs.push_back(u);
            u.ki.wVk = VK_RCONTROL; inputs.push_back(u);
            u.ki.wVk = VK_LMENU;    inputs.push_back(u);
            u.ki.wVk = VK_RMENU;    inputs.push_back(u);
            u.ki.wVk = VK_OEM_3;    inputs.push_back(u);
        }
        if (clear_candidates_first) {
            INPUT esc = {0};
            esc.type = INPUT_KEYBOARD;
            esc.ki.wVk = VK_ESCAPE;
            inputs.push_back(esc);
            INPUT escUp = esc;
            escUp.ki.dwFlags = KEYEVENTF_KEYUP;
            inputs.push_back(escUp);
        }
        // 即使没有可撤回项 / 窗口校验失败，也要把候选框清掉 —— 用户按键的意图
        // 至少包含"取消当前输入"。这几条早退路径原先不注入任何键。
        const auto send_prefix = [&inputs]() {
            ::SendInput(static_cast<UINT>(inputs.size()), inputs.data(),
                        sizeof(INPUT));
        };

        if (m_items.empty()) {
            if (clear_candidates_first) send_prefix();
            return false;
        }
        const WeaselUndoItem& top = m_items.back();
        DWORD curThread = 0;
        HWND fg = ::GetForegroundWindow();
        if (fg) curThread = ::GetWindowThreadProcessId(fg, nullptr);
        // 跨窗口（线程不一致）则拒绝撤回，防止误删其他程序的内容
        if (top.threadId != 0 && top.threadId != curThread) {
            if (clear_candidates_first) send_prefix();
            return false;
        }
        int n = top.charCount;
        int corrected = top.codePointCount;  // A7：撤回 = 更正了这段（码点口径，与 Add 对称）
        m_items.pop_back();
        if (n <= 0) {
            if (clear_candidates_first) send_prefix();
            return true;
        }
        WeaselStats::instance().Correct(corrected);  // A7：记入纠错统计（Correct 自加锁，热键线程调用安全）

        // 找真正的焦点控件：部分程序的编辑框是子窗口、可能在另一线程，
        // 仅附顶层窗口线程时注入的键到不了实际编辑框。用 GetGUIThreadInfo 取焦点控件，
        // 把 SendInput 发到它所在线程，提升命中率。
        HWND targetWnd = fg;
        DWORD targetThread = curThread;
        GUITHREADINFO gti = { sizeof(gti) };
        if (curThread != 0 && ::GetGUIThreadInfo(curThread, &gti) && gti.hwndFocus) {
            targetWnd = gti.hwndFocus;
            targetThread = ::GetWindowThreadProcessId(targetWnd, nullptr);
        }

        // 附加到目标线程，使 SendInput 被当作前台输入（提升跨程序可靠性）
        DWORD myThread = ::GetCurrentThreadId();
        BOOL attached = FALSE;
        if (targetThread != 0 && targetThread != myThread)
            attached = ::AttachThreadInput(myThread, targetThread, TRUE);

        // 撤回删除：先 ← 左移 N 次把光标移到已上屏文本开头，再 VK_DELETE 前向删 N 次。
        // 不用 Shift 选区（合成 Shift 在部分程序不生效，变成“只移动不选择”，退格误删前字）；
        // 不用 VK_BACK（后向）：Backspace 在中文 IME 态会被当“整句撤销”多吃字符。
        // 热键为 Alt+`（无 Ctrl，故 Ctrl+Alt+Del 的 SAS 不会触发），VK_DELETE 可安全使用。
        // inputs 里已有"中和修饰键 (+ 清候选框的 Esc)"前缀，这里只追加撤回键。
        // 全部放在同一次 SendInput 里，保证前台线程按序处理。
        inputs.reserve(inputs.size() + static_cast<size_t>(n) * 4);

        // 左移 N 次：仅移动光标，IME 不插手，光标精确停在已上屏文本开头
        for (int i = 0; i < n; ++i) {
            INPUT leftDown = {0};
            leftDown.type = INPUT_KEYBOARD;
            leftDown.ki.wVk = VK_LEFT;
            leftDown.ki.dwFlags = 0;
            inputs.push_back(leftDown);
            INPUT leftUp = leftDown;
            leftUp.ki.dwFlags = KEYEVENTF_KEYUP;
            inputs.push_back(leftUp);
        }
        // 前向删除 N 次：已上屏文本此刻在光标右侧，Delete 删之（不触发 SAS、不被 IME 整句撤销）
        for (int i = 0; i < n; ++i) {
            INPUT delDown = {0};
            delDown.type = INPUT_KEYBOARD;
            delDown.ki.wVk = VK_DELETE;
            delDown.ki.dwFlags = 0;
            inputs.push_back(delDown);
            INPUT delUp = delDown;
            delUp.ki.dwFlags = KEYEVENTF_KEYUP;
            inputs.push_back(delUp);
        }

        ::SendInput(static_cast<UINT>(inputs.size()), inputs.data(), sizeof(INPUT));

        if (attached) ::AttachThreadInput(myThread, curThread, FALSE);
        return true;
    }

    size_t size() const { return m_items.size(); }

private:
    WeaselUndo() = default;
    WeaselUndo(const WeaselUndo&) = delete;
    WeaselUndo& operator=(const WeaselUndo&) = delete;

    static const size_t kMaxItems = 200;
    std::deque<WeaselUndoItem> m_items;
};
