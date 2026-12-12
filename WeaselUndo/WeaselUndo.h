#pragma once
#include <windows.h>
#include <deque>
#include <string>
#include <vector>
#include <mutex>
#include "../WeaselStats/WeaselStats.h"  // A7：撤回时记入纠错统计

// 撤回功能：上屏字符数栈（进程内全局单例，跨所有窗口/会话共享）
// 第一步：Record() 在每次上屏时压入字符数与提交时的前台线程。
// 第二步：UndoLast() 由撤回热键调用，校验窗口后模拟退格删除最近一次上屏文本。
//
// 「刚输入空格」：半角/西文态下空格不走 get_commit（Rime 不吃键，TSF 放行、
// 应用直接插入字符），栈里收不到；全角态则由 punctuator 以 commit 上屏一个 U+3000。
// 两种来源统一记为 m_pendingSpace，撤回时把「空格 + 它之前那次上屏」一起删掉，
// 否则光标停在空格之后，←×N + Delete×N 会删掉上屏文本的后 N 个字符外加空格，
// 留下这个词的开头（例：「你好 」撤回 2 次得到「你」）。
// 栈与空格状态被「pipe 线程（Record/Note*）」和「消息线程（UndoLast）」同时访问，
// 故统一用 m_mtx 保护；SendInput 在锁外执行。
//
// 「撤换」= 撤回 + 上屏另一候选：每次上屏算出 m_swapText（一选->二选、二选->一选、
// 标点一选->二选+同符号；其余情况为空），热键先撤回再把它以 commit= 交给 TSF 上屏。
// 变量消费后即清；替换上屏以【新文本长度】重新压入撤回栈（原项已被 UndoLast 弹掉），
// 使 Alt+` 能按新长度准确撤回；但不重新开放撤换机会（不做「一次上屏重复多次按」）。
// m_swapAvailable 是「最近一次上屏尚未被撤换/撤回处理」的一次性闸门：一次上屏只给
// 撤换热键一次机会，用掉后热键完全不动作。否则栈里更早的上屏项会被连续热键逐个撤回。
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
    // 纯空格（半角空格 / 全角空格 U+3000）不单独占一格栈：它只是「刚输入空格」，
    // 撤回时和它之前那次上屏一起删；单独撤回一个空格对用户没有意义。
    // reopen_swap：正常上屏重新开放一次撤换机会；撤换的替换上屏传 false，
    //   否则换完又能再换（连按）。替换文本按自己的长度压栈，Alt+` 才能准确删掉它。
    void Record(const std::wstring& text, bool reopen_swap = true) {
        std::lock_guard<std::mutex> lk(m_mtx);
        DWORD tid = 0, pid = 0;
        HWND fg = ::GetForegroundWindow();
        if (fg) tid = ::GetWindowThreadProcessId(fg, &pid);
        if (IsSpaceOnly(text)) {
            NoteSpaceLocked(tid, pid);
            return;
        }
        // 按前台进程 id 丢弃旧栈：进程变化（切到别的程序/窗口）则清空，
        // 使栈内只剩当前进程的项，避免跨窗口/跨程序误删。
        if (!m_items.empty() && m_items.back().processId != pid) {
            m_items.clear();
            m_pendingSpace = false;
            m_textAfterCommit = false;
            m_swapAvailable = false;    // 换了程序，旧上屏不给撤换机会
            ClearSwapLocked();  // 换了程序，旧候选不该再被撤换上来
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
        // 新的上屏之后，光标重新紧邻上屏文本；之前的空格不再「刚刚输入」。
        m_pendingSpace = false;
        m_textAfterCommit = false;
        m_swapAvailable = reopen_swap;  // 替换上屏不重开撤换机会（避免连按）
    }

    // Rime 未处理的空格（TSF 放行、应用直接插入）：记为「刚输入空格」。
    // 幂等很关键：TSF 的 OnTestKeyDown / OnKeyDown 可能对同一次物理按键
    // 各送一次 ProcessKeyEvent；重复调用只置位，不累加删除长度，
    // 宁可少删一个空格，也不能多删一个字符（多删会吃掉上屏文本之前的内容）。
    void NotePassThroughSpace() {
        std::lock_guard<std::mutex> lk(m_mtx);
        DWORD tid = 0, pid = 0;
        HWND fg = ::GetForegroundWindow();
        if (fg) tid = ::GetWindowThreadProcessId(fg, &pid);
        NoteSpaceLocked(tid, pid);
    }

    // 上屏之后又有透传字符插入 / 光标被移动：空格不再紧邻上屏文本，
    // 撤回时不能把它算进去，否则会删错位置。状态持续到下一次上屏（Record）。
    void NotePassThroughOther() {
        std::lock_guard<std::mutex> lk(m_mtx);
        m_pendingSpace = false;
        m_textAfterCommit = true;
    }

    // 第二步（撤回热键调用）：弹栈顶，校验前台窗口后模拟退格删除。
    // 若「刚输入空格」成立且窗口一致，删除长度 = 最近一次上屏字符数 + 1（那个空格）。
    // 栈为空时最多只删掉这一个空格；窗口不一致则一律不合并，退回原来的单次撤回。
    // preserve_swap：撤换热键置 true，撤回成功后保留待上屏变量供随后 ArmSwap 使用；
    //   普通 Alt+` 撤回用默认 false，撤完即清，避免旧变量被下一次热键误上屏。
    // clear_candidates_first：调用方检测到候选框开着时置 true，在撤回键之前插入一次 Esc。
    //   Esc 由 TSF 走正常按键链路（librime editor 绑定 XK_Escape -> CancelComposition
    //   -> ctx->Clear()），引擎清组字的同时客户端的 composition / 候选窗一并消失。
    //   只在服务端调 clear_composition 不行：inline_preedit 的组字文本由 TSF 客户端
    //   持有，引擎状态变了客户端那半边也不会自己消失。
    //   Esc 必须和撤回键放在同一次 SendInput 里：Esc 的 keydown 由前台线程同步处理完
    //   之后才会取走方向键/删除键，撤回才不会落在组字态上（组字态下 ← 是移动组字
    //   光标、Delete 会被 IME 吃掉，正是本次要修的乱删现象）。
    bool UndoLast(bool clear_candidates_first = false,
                  bool preserve_swap = false) {
        // 先中和触发热键的修饰键（Alt/` 或 Ctrl+Alt+H 物理仍按住）：否则目标程序会收到
        // "Alt+Left（浏览器后退等）/ Alt+Delete / Alt+Esc（切换窗口）"，
        // 移动、删除与清候选全部失效，随后注入的 VK_SELECT 探针也会带上 Ctrl+Alt。
        // 仅发 keyup（不补 keydown），用户松手时系统会补真实 keyup，状态自洽。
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
            u.ki.wVk = 'H';         inputs.push_back(u);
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

        DWORD curThread = 0;
        HWND fg = ::GetForegroundWindow();
        if (fg) curThread = ::GetWindowThreadProcessId(fg, nullptr);

        int n = 0;
        int corrected = 0;
        bool ok = false;
        {
            std::lock_guard<std::mutex> lk(m_mtx);
            if (!preserve_swap) {
                // Alt+` 已把最近一次上屏撤回，撤换热键不该再拿它（或更早的项）动手。
                ClearSwapLocked();
                m_swapAvailable = false;
            }
            // 只有「同一前台线程」+「上屏后没插过别的透传字符」才合并空格。
            // 这两个条件任一不满足都退化成改动前的单次撤回，不会更糟。
            const bool merge_space = m_pendingSpace &&
                                     m_pendingSpaceThread == curThread &&
                                     !m_textAfterCommit;
            m_pendingSpace = false;
            if (!m_items.empty()) {
                const WeaselUndoItem& top = m_items.back();
                // 跨窗口（线程不一致）则拒绝撤回，防止误删其他程序的内容
                if (top.threadId == 0 || top.threadId == curThread) {
                    n = top.charCount;
                    corrected = top.codePointCount;  // A7：码点口径，与 Add 对称
                    if (merge_space) {
                        n += 1;        // 那个空格：1 个 UTF-16 单元
                        corrected += 1; // 空格此前已由统计的 ascii 透传分支 Add 过
                    }
                    m_items.pop_back();
                    m_textAfterCommit = false;  // 删完后光标重新紧邻上一次上屏
                    ok = true;
                }
            }
            if (!ok && merge_space) {
                // 没有可撤回的上屏（或被跨窗口拒绝）：至少把刚输入的空格删掉。
                n = 1;
                corrected = 1;
                ok = true;
            }
        }
        if (!ok) {
            // 撤回没成功（栈空 / 跨窗口）：待上屏文本作废，热键退化成什么都不上屏。
            {
                std::lock_guard<std::mutex> lk(m_mtx);
                ClearSwapLocked();
                m_swapAvailable = false;
            }
            if (clear_candidates_first) send_prefix();
            return false;
        }
        if (n <= 0) {
            {
                std::lock_guard<std::mutex> lk(m_mtx);
                ClearSwapLocked();
                m_swapAvailable = false;
            }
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
        // VK_DELETE 只有在「物理 Ctrl+Alt 没按住」时才安全：Alt+` 是无 Ctrl 热键，
        // SAS 不成立；Ctrl+Alt+H 撤换则由 WeaselServerApp 延迟到修饰键松开后才
        // 调本函数，否则注入 Delete 会被 Winlogon/键盘驱动层合成 Ctrl+Alt+Del。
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
        // 前向删除 N 次：已上屏文本此刻在光标右侧，Delete 删之（修饰键已松开，不触发 SAS；不被 IME 整句撤销）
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

    size_t size() const {
        std::lock_guard<std::mutex> lk(m_mtx);
        return m_items.size();
    }

    // —— 撤换功能：待上屏变量 ——
    // 每次上屏由 RimeWithWeaselHandler::_UpdateSwapText 重算：
    //   一选上屏 -> 二选；二选上屏 -> 一选；标点一选 -> 二选+相应符号；
    //   自动一选 / 纯标点 / 其它候选 / 鼠标点候选 -> 空串。
    // 空串时热键只撤回、不上屏。变量由 pipe 线程写、消息线程读，复用 m_mtx；
    // 顺带记住采集时的前台线程供热键校验窗口。新上屏会作废旧 pending。
    void SetSwapText(const std::wstring& text) {
        std::lock_guard<std::mutex> lk(m_mtx);
        ClearSwapLocked();
        m_swapText = text;
        m_swapThread = 0;
        if (!text.empty()) {
            HWND fg = ::GetForegroundWindow();
            if (fg) {
                DWORD pid = 0;
                // GetWindowThreadProcessId 的【返回值】才是线程 ID；
                // 第二参数输出的是进程 ID。ArmSwap() 用线程 ID 校验窗口，
                // 若把 pid 存进来，两者数值几乎必然不等 -> ArmSwap 恒失败，
                // 撤换退化成「只撤回、不上屏」。
                m_swapThread = ::GetWindowThreadProcessId(fg, &pid);
            }
        }
    }

    // 上屏之后确实插入/删除过文本：变量失效。
    // 注意不能挂在 NotePassThroughOther() 上——撤回热键注入的 ←/Delete 与
    // VK_SELECT 探针键也走那里，会误把待上屏文本抹掉。
    void InvalidateSwapText() {
        std::lock_guard<std::mutex> lk(m_mtx);
        ClearSwapLocked();
    }

    // 撤换热键入口：一次性消费「最近一次上屏」的撤换机会。
    // 用掉后（或本就没有机会）一律返回 false，调用方应完全不动作：
    // 不能再退回 UndoLast() 普通撤回，否则撤回栈里更早的上屏项会被连续热键逐个删掉
    // （表现为「换完再按会撤回」「7 次上屏连按 = 1 次撤换 + 6 次撤回」）。
    // 上屏后又插入过其它透传字符时也拒绝：光标已不紧邻上屏文本，撤回会删错位置。
    // 新的普通上屏由 Record()（reopen_swap=true）重新置位；替换上屏传 false 不重开，
    // Alt+` 普通撤回也会把机会作废。
    bool ConsumeSwapChance() {
        std::lock_guard<std::mutex> lk(m_mtx);
        const bool ok = m_swapAvailable && !m_textAfterCommit;
        m_swapAvailable = false;
        if (!ok) ClearSwapLocked();
        return ok;
    }

    // 热键线程：撤回成功后「武装」待上屏文本，返回是否值得注入探针键。
    // 变量为空或换了窗口则清空并返回 false（零额外按键，等同普通撤回）。
    bool ArmSwap() {
        std::lock_guard<std::mutex> lk(m_mtx);
        m_swapPending = false;
        if (m_swapText.empty()) return false;
        DWORD cur = 0;
        HWND fg = ::GetForegroundWindow();
        if (fg) cur = ::GetWindowThreadProcessId(fg, nullptr);
        if (m_swapThread != 0 && m_swapThread != cur) {
            ClearSwapLocked();
            return false;
        }
        m_swapPending = true;
        return true;
    }

    // pipe 线程：只有 VK_SELECT 探针键对应的 _Respond 调用。取完即清，
    // 使 OnTestKeyDown / OnKeyDown 可能对同一次物理键的双发保持幂等。
    std::wstring TakeSwapCommit() {
        std::lock_guard<std::mutex> lk(m_mtx);
        if (!m_swapPending) return std::wstring();
        m_swapPending = false;
        std::wstring text;
        text.swap(m_swapText);
        m_swapThread = 0;
        return text;
    }

private:
    // 调用方须已持有 m_mtx。
    void ClearSwapLocked() {
        m_swapText.clear();
        m_swapThread = 0;
        m_swapPending = false;
    }

    WeaselUndo() = default;
    WeaselUndo(const WeaselUndo&) = delete;
    WeaselUndo& operator=(const WeaselUndo&) = delete;

    // 只认「空格字符」，不认词库里含空格的词条（那种是正常上屏，照旧压栈）。
    static bool IsSpaceOnly(const std::wstring& text) {
        if (text.empty()) return false;
        for (wchar_t w : text)
            if (w != L' ' && w != 0x3000) return false;  // 0x3000 = 全角空格
        return true;
    }

    // 调用方须已持有 m_mtx。
    void NoteSpaceLocked(DWORD tid, DWORD pid) {
        if (!m_items.empty() && m_items.back().processId != pid) {
            m_items.clear();
            m_textAfterCommit = false;
            m_swapAvailable = false;
            ClearSwapLocked();
        }
        // 上屏之后插入过其它字符（如西文态下打了几个字母）：空格已不紧邻上屏文本。
        if (m_textAfterCommit) return;
        if (m_pendingSpace && m_pendingSpaceThread != tid)
            m_pendingSpace = false;  // 换了窗口，旧空格不算
        m_pendingSpace = true;
        m_pendingSpaceThread = tid;
    }

    static const size_t kMaxItems = 200;
    mutable std::mutex m_mtx;
    std::deque<WeaselUndoItem> m_items;
    bool m_pendingSpace = false;        // 最近一次输入是不是「紧接上屏之后的空格」
    DWORD m_pendingSpaceThread = 0;     // 该空格所在前台线程，撤回时校验
    bool m_textAfterCommit = false;     // 上屏之后是否插入过别的透传字符
    std::wstring m_swapText;            // 撤换：下一次热键应上屏的文本（空 = 不上屏）
    DWORD m_swapThread = 0;             // 该文本采集时的前台线程
    bool m_swapPending = false;         // 已撤回、等探针键取走文本
    bool m_swapAvailable = false;       // 最近一次上屏尚未被撤换/撤回处理（一次性闸门）
};
