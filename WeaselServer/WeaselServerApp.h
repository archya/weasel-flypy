#pragma once

#include "resource.h"
#include <resource.h>
#include <WeaselIPC.h>
#include <WeaselUI.h>
#include <RimeWithWeasel.h>
#include <WeaselUtility.h>
#include <filesystem>
#include <functional>
#include <memory>
#include <thread>
#include <winsparkle.h>

#include "WeaselTrayIcon.h"

namespace fs = std::filesystem;

class WeaselServerApp {
 public:
  static bool execute(const fs::path& cmd, const std::wstring& args) {
    return (uintptr_t)ShellExecuteW(NULL, NULL, cmd.c_str(), args.c_str(), NULL,
                                    SW_SHOWNORMAL) > 32;
  }

  static bool explore(const fs::path& path) {
    std::wstring quoted_path(L"\"" + path.wstring() + L"\"");
    return (uintptr_t)ShellExecuteW(NULL, L"explore", quoted_path.c_str(), NULL,
                                    NULL, SW_SHOWNORMAL) > 32;
  }

  static bool open(const fs::path& path) {
    return (uintptr_t)ShellExecuteW(NULL, L"open", path.c_str(), NULL, NULL,
                                    SW_SHOWNORMAL) > 32;
  }

  // 在 detached 线程弹模态信息框，并临时把本线程输入队列附加到前台线程，
  // 使 MessageBoxW 内部的 SetForegroundWindow 能成功 → 弹窗自动置前并获得焦点，
  // 无需用户去任务栏点出来。AttachThreadInput 失败只是退回"在后台"，不会更糟；
  // MessageBoxW 返回后必定 Attach(FALSE) 解除，无附加残留、无句柄/线程泄漏。
  static void ShowInfoBoxInForeground(const std::wstring& text,
                                      const std::wstring& caption) {
    std::thread([text, caption]() {
      HWND fg = ::GetForegroundWindow();
      DWORD fgTid = fg ? GetWindowThreadProcessId(fg, nullptr) : 0;
      DWORD myTid = GetCurrentThreadId();
      if (fgTid && fgTid != myTid) AttachThreadInput(myTid, fgTid, TRUE);
      ::MessageBoxW(NULL, text.c_str(), caption.c_str(), MB_OK | MB_ICONINFORMATION);
      if (fgTid && fgTid != myTid) AttachThreadInput(myTid, fgTid, FALSE);
    }).detach();
  }

  static bool check_update() {
    // [network disabled] 网络功能已禁用，手动"检查更新"仅弹窗提示，不再联网
    ShowInfoBoxInForeground(L"网络功能已禁用", L"小狼毫");
    return true;
  }

  static fs::path install_dir() {
    WCHAR exe_path[MAX_PATH] = {0};
    GetModuleFileNameW(GetModuleHandle(NULL), exe_path, _countof(exe_path));
    return fs::path(exe_path).remove_filename();
  }

 public:
  WeaselServerApp();
  ~WeaselServerApp();
  int Run();

 protected:
  void SetupMenuHandlers();

  weasel::Server m_server;
  weasel::UI m_ui;
  WeaselTrayIcon tray_icon;
  std::unique_ptr<RimeWithWeaselHandler> m_handler;
};
