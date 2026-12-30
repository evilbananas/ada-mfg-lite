// Waits for Windows to report a change in a folder, then runs a PowerShell script.
// It uses no CPU in between. mfg-update-check.ps1 -Install sets it up.
//
//   mfg-update-check.exe <folder> <script>
//
// The script gets the folder as -Models. It also runs once at the start, and exits
// with 2 when a file is still downloading.
#include <windows.h>

#include <shellapi.h>

#include <string>

namespace {

constexpr DWORD kSettle = 10'000;  // ms without another change before the script runs
constexpr DWORD kRetry = 30'000;
constexpr int kRetries = 20;
constexpr DWORD kStillDownloading = 2;

DWORD Run(std::wstring command) {
  STARTUPINFOW startup = {sizeof(startup)};
  PROCESS_INFORMATION process = {};
  // The lowest priority, which check.exe inherits. Downloads can start with a game.
  if (!CreateProcessW(nullptr, command.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW | IDLE_PRIORITY_CLASS, nullptr,
                      nullptr, &startup, &process)) {
    return GetLastError();
  }
  WaitForSingleObject(process.hProcess, INFINITE);
  DWORD code = 1;
  GetExitCodeProcess(process.hProcess, &code);
  CloseHandle(process.hThread);
  CloseHandle(process.hProcess);
  return code;
}

}  // namespace

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) {
  int count = 0;
  wchar_t** arguments = CommandLineToArgvW(GetCommandLineW(), &count);
  if (arguments == nullptr || count != 3) return 1;
  const std::wstring folder = arguments[1];
  const std::wstring command = L"powershell.exe -NoProfile -ExecutionPolicy Bypass -File \"" + std::wstring(arguments[2]) +
                               L"\" -Models \"" + folder + L"\"";

  for (;;) {
    // Names only. NVIDIA's log is in this folder too, and games write to it.
    const HANDLE change = FindFirstChangeNotificationW(folder.c_str(), TRUE,
                                                       FILE_NOTIFY_CHANGE_FILE_NAME | FILE_NOTIFY_CHANGE_DIR_NAME);
    if (change == INVALID_HANDLE_VALUE) {
      Sleep(60'000);  // a driver install can remove the folder for a while
      continue;
    }
    // Changes made while the script runs are kept for the next wait.
    bool watching = true;
    while (watching) {
      for (int i = 0; Run(command) == kStillDownloading && i < kRetries; ++i) Sleep(kRetry);
      DWORD wait = INFINITE;
      while (watching && WaitForSingleObject(change, wait) == WAIT_OBJECT_0) {
        watching = FindNextChangeNotification(change) != FALSE;
        wait = kSettle;
      }
    }
    FindCloseChangeNotification(change);
  }
}