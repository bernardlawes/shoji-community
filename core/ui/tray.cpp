#include "tray.h"

#include <shellscalingapi.h>
#include <cwchar>

namespace tray {
namespace {
constexpr UINT iconId = 1;
constexpr wchar_t runKey[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";

std::wstring startupCommand() {
    std::wstring path(MAX_PATH, L'\0');
    for (;;) {
        const DWORD length = GetModuleFileNameW(nullptr, path.data(), DWORD(path.size()));
        if (!length) return {};
        if (length < path.size()) {
            path.resize(length);
            break;
        }
        path.resize(path.size() * 2);
    }
    return L"\"" + path + L"\" " + startupArgument;
}
}

Icon::Icon(HWND window, HINSTANCE instance, UINT darkIcon, UINT lightIcon, const wchar_t* tip)
    : window(window), instance(instance), darkIcon(darkIcon), lightIcon(lightIcon),
      taskbarCreated(RegisterWindowMessageW(L"TaskbarCreated")), tip(tip) {
    // Explorer runs at medium integrity; let its restart message through to an elevated Shoji.
    if (taskbarCreated) ChangeWindowMessageFilterEx(window, taskbarCreated, MSGFLT_ALLOW, nullptr);
}

Icon::~Icon() {
    hide();
    if (current) DestroyIcon(current);
}

HICON Icon::load(bool light) const {
    // The notification area sits on the primary monitor's taskbar: size for its DPI.
    UINT dpiX = 96, dpiY = 96;
    GetDpiForMonitor(MonitorFromPoint({0, 0}, MONITOR_DEFAULTTOPRIMARY), MDT_EFFECTIVE_DPI, &dpiX, &dpiY);
    const int size = GetSystemMetricsForDpi(SM_CXSMICON, dpiX);
    return static_cast<HICON>(LoadImageW(instance, MAKEINTRESOURCEW(light ? lightIcon : darkIcon),
        IMAGE_ICON, size, size, LR_DEFAULTCOLOR));
}

NOTIFYICONDATAW Icon::data() const {
    NOTIFYICONDATAW icon{sizeof(icon)};
    icon.hWnd = window;
    icon.uID = iconId;
    icon.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP | NIF_SHOWTIP;
    icon.uCallbackMessage = callbackMessage;
    icon.hIcon = current;
    wcsncpy_s(icon.szTip, tip.c_str(), _TRUNCATE);
    return icon;
}

bool Icon::show() {
    if (!current) current = load(lightTaskbar());
    auto icon = data();
    if (added) return Shell_NotifyIconW(NIM_MODIFY, &icon) != FALSE;
    if (!Shell_NotifyIconW(NIM_ADD, &icon)) {
        // A stale entry from a crashed run can block the add; replace it.
        Shell_NotifyIconW(NIM_DELETE, &icon);
        if (!Shell_NotifyIconW(NIM_ADD, &icon)) return false;
    }
    icon.uVersion = NOTIFYICON_VERSION_4;
    Shell_NotifyIconW(NIM_SETVERSION, &icon);
    added = true;
    return true;
}

bool Icon::notify(const wchar_t* title, const wchar_t* text) const {
    if (!added) return false;
    auto icon = data();
    icon.uFlags |= NIF_INFO;
    icon.dwInfoFlags = NIIF_INFO | NIIF_NOSOUND | NIIF_RESPECT_QUIET_TIME;
    wcsncpy_s(icon.szInfoTitle, title, _TRUNCATE);
    wcsncpy_s(icon.szInfo, text, _TRUNCATE);
    return Shell_NotifyIconW(NIM_MODIFY, &icon) != FALSE;
}

void Icon::hide() {
    if (!added) return;
    auto icon = data();
    Shell_NotifyIconW(NIM_DELETE, &icon);
    added = false;
}

void Icon::refresh(bool readd) {
    const HICON next = load(lightTaskbar());
    if (next) {
        if (current) DestroyIcon(current);
        current = next;
    }
    if (readd) added = false;
    show();
}

Command Icon::showMenu(bool effectsOn, bool startupOn) const {
    HMENU menu = CreatePopupMenu();
    if (!menu) return cmdNone;
    AppendMenuW(menu, MF_STRING, cmdOpen, L"Open Shoji");
    AppendMenuW(menu, MF_STRING | (effectsOn ? MF_CHECKED : MF_UNCHECKED), cmdToggleEffects, L"Effects on");
    AppendMenuW(menu, MF_STRING | (startupOn ? MF_CHECKED : MF_UNCHECKED), cmdStartup, L"Start with Windows");
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, cmdExit, L"Exit");
    SetMenuDefaultItem(menu, cmdOpen, FALSE);
    POINT cursor{};
    GetCursorPos(&cursor);
    // The menu closes on an outside click only if its owner is the foreground window.
    SetForegroundWindow(window);
    const UINT flags = TPM_RETURNCMD | TPM_NONOTIFY | TPM_RIGHTBUTTON |
        (GetSystemMetrics(SM_MENUDROPALIGNMENT) ? TPM_RIGHTALIGN : TPM_LEFTALIGN);
    const auto chosen = static_cast<Command>(TrackPopupMenuEx(menu, flags, cursor.x, cursor.y, window, nullptr));
    PostMessageW(window, WM_NULL, 0, 0);
    DestroyMenu(menu);
    return chosen;
}

bool lightTaskbar() {
    DWORD value{}, size = sizeof(value);
    return RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
        L"SystemUsesLightTheme", RRF_RT_REG_DWORD, nullptr, &value, &size) == ERROR_SUCCESS && value;
}

bool startupEnabled(const wchar_t* valueName) {
    DWORD size{};
    if (RegGetValueW(HKEY_CURRENT_USER, runKey, valueName, RRF_RT_REG_SZ, nullptr, nullptr, &size) != ERROR_SUCCESS)
        return false;
    std::wstring value(size / sizeof(wchar_t), L'\0');
    if (RegGetValueW(HKEY_CURRENT_USER, runKey, valueName, RRF_RT_REG_SZ, nullptr, value.data(), &size) != ERROR_SUCCESS)
        return false;
    value.resize(wcslen(value.c_str()));
    // Only an entry that starts this executable counts; a moved exe shows as off.
    return _wcsicmp(value.c_str(), startupCommand().c_str()) == 0;
}

bool setStartup(const wchar_t* valueName, bool enabled) {
    HKEY key{};
    if (RegCreateKeyExW(HKEY_CURRENT_USER, runKey, 0, nullptr, 0, KEY_SET_VALUE, nullptr, &key, nullptr) != ERROR_SUCCESS)
        return false;
    LSTATUS result;
    if (enabled) {
        const auto command = startupCommand();
        result = command.empty() ? ERROR_INVALID_DATA : RegSetValueExW(key, valueName, 0, REG_SZ,
            reinterpret_cast<const BYTE*>(command.c_str()), DWORD((command.size() + 1) * sizeof(wchar_t)));
    } else {
        result = RegDeleteValueW(key, valueName);
        if (result == ERROR_FILE_NOT_FOUND) result = ERROR_SUCCESS;
    }
    RegCloseKey(key);
    return result == ERROR_SUCCESS;
}

UINT showRequestMessage() {
    static const UINT message = RegisterWindowMessageW(L"Shoji.ShowWindow");
    return message;
}

bool claimInstance(const wchar_t* mutexName, const wchar_t* windowClass) {
    // Deliberately never closed: the mutex marks this process as the running instance.
    const HANDLE mutex = CreateMutexW(nullptr, FALSE, mutexName);
    if (!mutex || GetLastError() != ERROR_ALREADY_EXISTS) return true;
    CloseHandle(mutex);
    // The running instance may still be creating its window; give it a moment.
    for (int attempt = 0; attempt < 20; ++attempt) {
        if (const HWND running = FindWindowW(windowClass, nullptr)) {
            DWORD process{};
            GetWindowThreadProcessId(running, &process);
            AllowSetForegroundWindow(process);
            PostMessageW(running, showRequestMessage(), 0, 0);
            break;
        }
        Sleep(100);
    }
    return false;
}

void bringForward(HWND window) {
    if (IsIconic(window)) ShowWindow(window, SW_RESTORE);
    else ShowWindow(window, SW_SHOW);
    SetForegroundWindow(window);
}

}
