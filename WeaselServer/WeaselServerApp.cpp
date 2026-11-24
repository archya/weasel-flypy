#include "stdafx.h"
#include "WeaselServerApp.h"
#include <filesystem>
#include <string>
#include <vector>
#include "../WeaselUndo/WeaselUndo.h"
#include "../WeaselStats/WeaselStats.h"

// —— 撤回功能：全局热键（Alt+`，撤回最近一次上屏）——
// 右 Ctrl+` 实测：WorkBuddy 仍不动（Chromium 渲染进程线程边界问题），且单 Ctrl 误触 IME 中英文切换；
// 故回到 Alt+`。Alt+Delete 非 SAS（SAS 需 Ctrl+Alt+Del），VK_DELETE 仍安全可用。
static const UINT kWeaselUndoHotkeyId = 1;
static const UINT kWeaselStatsTimerId = 2;  // 输入统计：30s 落盘定时器
static const UINT kWeaselAsciiHotkeyId = 3;  // 全局中英切换：Ctrl+Alt+/

// —— 全局中英切换：Ctrl+Alt+/（VK_OEM_2）——
// RegisterHotKey 是系统级热键，不依赖焦点是否落在文本框，因此可在桌面/资源管理器
// 列表等"没有输入上下文"的地方切换；配合 weasel.yaml 的 global_ascii: true，
// 一次切换会广播到所有会话（见 RimeWithWeaselHandler::ToggleGlobalAsciiMode）。
// 这里走命名管道触发，原因是：server 的 pipe 线程持 g_api_mutex 串行处理请求，
// 若在消息线程同步等待响应，而 pipe 线程处理中又要回调 UI/托盘（回到消息线程），
// 两边就会互等；放到独立线程发送即可完全避开。
static void RequestToggleAscii() {
  std::thread([]() {
    weasel::Client client;
    if (client.Connect())
      client.TrayCommand(ID_WEASELTRAY_TOGGLE_ASCII);
  }).detach();
}

static LRESULT CALLBACK WeaselUndoHotkeyWndProc(HWND hwnd, UINT msg,
                                                WPARAM wParam, LPARAM lParam) {
  if (msg == WM_HOTKEY) {
    if (wParam == kWeaselUndoHotkeyId) {
      WeaselUndo::instance().UndoLast();  // 撤回最近一次上屏：弹栈+线程校验+模拟退格
    } else if (wParam == kWeaselAsciiHotkeyId) {
      RequestToggleAscii();  // 全局中英切换
    }
    return 0;
  }
  if (msg == WM_TIMER) {
    if (wParam == kWeaselStatsTimerId) {
      WeaselStats::instance().Flush();  // 输入统计：每 30s 落盘（dirty 才写）
    }
    return 0;
  }
  return ::DefWindowProcW(hwnd, msg, wParam, lParam);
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

  // —— 撤回功能：建隐藏 message-only 窗口并注册全局热键（Alt+`，撤回最近一次上屏）——
  // 同一线程创建的窗口由下方 m_server.Run() 的 WTL 消息循环泵送 WM_HOTKEY。
  WNDCLASSEXW wc = {sizeof(wc)};
  wc.lpfnWndProc = WeaselUndoHotkeyWndProc;
  wc.hInstance = ::GetModuleHandle(NULL);
  wc.lpszClassName = L"WeaselUndoHotkeyWnd";
  ::RegisterClassExW(&wc);
  HWND hotkey_wnd = ::CreateWindowExW(0, wc.lpszClassName, NULL, 0,
                                      0, 0, 0, 0, HWND_MESSAGE, NULL,
                                      wc.hInstance, NULL);
  // 撤回热键：Alt+`（VK_OEM_3）。右 Ctrl+` 实测 WorkBuddy 仍不动（渲染进程线程边界），
  // 且单 Ctrl 误触 IME 中英文切换，故回退到 Alt+`。Alt 非 SAS 组合，VK_DELETE 安全可用。
  if (hotkey_wnd) {
    ::RegisterHotKey(hotkey_wnd, kWeaselUndoHotkeyId,
                     MOD_ALT, VK_OEM_3);
    // 全局中英切换：Ctrl+Alt+/（不依赖焦点；Ctrl+Alt 组合极少被应用占用）
    ::RegisterHotKey(hotkey_wnd, kWeaselAsciiHotkeyId,
                     MOD_CONTROL | MOD_ALT, VK_OEM_2);
    ::SetTimer(hotkey_wnd, kWeaselStatsTimerId, 30000, NULL);  // 输入统计：30s 落盘
  }

  int ret = m_server.Run();

  // 输入统计：服务退出前落盘（确保最后 30s 窗口内数据不丢）
  WeaselStats::instance().Flush();

  // 清理热键与隐藏窗口
  if (hotkey_wnd) {
    ::UnregisterHotKey(hotkey_wnd, kWeaselUndoHotkeyId);
    ::UnregisterHotKey(hotkey_wnd, kWeaselAsciiHotkeyId);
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
}
