#pragma once
// Notification-area icon, start with Windows, and the single-instance handoff, shared by both
// apps. Call from the UI thread that owns the window.
#include <windows.h>
#include <shellapi.h>
#include <string>

namespace tray {

// Tray menu commands, returned by Icon::showMenu.
enum Command : UINT { cmdNone = 0, cmdOpen = 1, cmdToggleEffects, cmdStartup, cmdExit };

// Callback message the icon sends to its window (lParam: the mouse message, NOTIFYICON_VERSION_4).
inline constexpr UINT callbackMessage = WM_APP + 0x51;

class Icon {
public:
    // `darkIcon` / `lightIcon`: icon resources for dark and light taskbars.
    Icon(HWND window, HINSTANCE instance, UINT darkIcon, UINT lightIcon, const wchar_t* tip);
    ~Icon();
    Icon(const Icon&) = delete;
    Icon& operator=(const Icon&) = delete;

    // Adds the icon (again after Explorer restarts). Returns false if the shell refused.
    bool show();
    void hide();
    bool shown() const { return added; }
    // For WM_SETTINGCHANGE, WM_DPICHANGED and the TaskbarCreated message: re-picks the icon for
    // the taskbar theme and DPI, re-adding it when Explorer restarted.
    void refresh(bool readd = false);
    bool isTaskbarCreated(UINT message) const { return taskbarCreated && message == taskbarCreated; }
    // Shows a quiet notification from the icon (info icon, no sound, held during quiet hours).
    // Returns false when the icon is not shown or the shell refused.
    bool notify(const wchar_t* title, const wchar_t* text) const;
    // Shows the tray menu at the cursor and returns the chosen command.
    Command showMenu(bool effectsOn, bool startupOn) const;

private:
    HICON load(bool light) const;
    NOTIFYICONDATAW data() const;
    HWND window;
    HINSTANCE instance;
    UINT darkIcon, lightIcon, taskbarCreated;
    std::wstring tip;
    HICON current{};
    bool added{};
};

// True when the taskbar uses the light theme.
bool lightTaskbar();

// Start with Windows: a value under HKCU\...\CurrentVersion\Run that starts this executable
// with `startupArgument` (hidden, in the tray).
inline constexpr wchar_t startupArgument[] = L"--startup";
bool startupEnabled(const wchar_t* valueName);
bool setStartup(const wchar_t* valueName, bool enabled);

// Single instance: returns false when another instance already holds `mutexName`, after asking
// its window (`windowClass`) to show itself. The mutex lives until the process exits.
bool claimInstance(const wchar_t* mutexName, const wchar_t* windowClass);
// The message a second instance posts to the running window to bring it forward.
UINT showRequestMessage();
// Restores, shows and activates a window hidden in the tray or minimized.
void bringForward(HWND window);

}
