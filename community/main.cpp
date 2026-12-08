// Shoji Community entry point. With no arguments: placeholder window until the monitor UI
// lands (proposal step 4). With arguments: a temporary developer command line that runs the
// monitor controller (step 3 testing only; it goes away with the step 4 UI).
#include <windows.h>
#include <cstdio>
#include <cwchar>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include "controller.h"

namespace {
constexpr UINT_PTR displayTimer = 1, deadlineTimer = 2;
constexpr int stopHotkey = 1;
MonitorController* controller{};

LRESULT CALLBACK windowProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam) {
    switch (message) {
    case WM_DISPLAYCHANGE:
        // Topology changes arrive in bursts. Restart once they settle.
        if (controller) SetTimer(window, displayTimer, 500, nullptr);
        return 0;
    case WM_TIMER:
        KillTimer(window, wParam);
        if (wParam == displayTimer && controller) {
            const auto report = controller->restart();
            std::wprintf(L"Display change: stopped %zu (overdue %zu) in %lu ms, now %zu target(s)\n",
                report.stopped, report.overdue, report.elapsedMs, controller->targets().size());
        } else if (wParam == deadlineTimer) {
            DestroyWindow(window);
        }
        return 0;
    case WM_HOTKEY:
        if (wParam == stopHotkey) DestroyWindow(window);
        return 0;
    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(window, message, wParam, lParam);
}

struct DevOptions {
    bool list{};
    std::optional<size_t> monitor;  // 1-based; empty means primary
    bool all{};
    Effects effects{};
    DWORD seconds{10};
};

long parseNumber(const wchar_t* text, long low, long high, int base = 10) {
    wchar_t* end{};
    const long value = std::wcstol(text, &end, base);
    if (!*text || *end || value < low || value > high) throw std::invalid_argument("bad number");
    return value;
}

DevOptions parseDevOptions(int argc, wchar_t** argv) {
    DevOptions options;
    for (int i = 1; i < argc; ++i) {
        const std::wstring_view arg(argv[i]);
        const bool hasValue = i + 1 < argc;
        if (arg == L"--list") options.list = true;
        else if (arg == L"--invert") options.effects.invert = true;
        else if (arg == L"--monitor" && hasValue) {
            const std::wstring_view value(argv[++i]);
            if (value == L"all") options.all = true;
            else options.monitor = size_t(parseNumber(argv[i], 1, 64));
        } else if (arg == L"--dim" && hasValue) {
            options.effects.dim = true;
            options.effects.dimPercent = int(parseNumber(argv[++i], 1, maxDim));
        } else if (arg == L"--tint" && hasValue) {
            // RRGGBB:P
            const std::wstring value(argv[++i]);
            const auto colon = value.find(L':');
            if (colon != 6) throw std::invalid_argument("bad tint");
            const long rgb = parseNumber(value.substr(0, 6).c_str(), 0, 0xffffff, 16);
            options.effects.tint = true;
            options.effects.color = RGB((rgb >> 16) & 255, (rgb >> 8) & 255, rgb & 255);
            options.effects.tintPercent = int(parseNumber(value.c_str() + 7, 1, maxTint));
        } else if (arg == L"--seconds" && hasValue) {
            options.seconds = DWORD(parseNumber(argv[++i], 1, 600));
        } else throw std::invalid_argument("bad option");
    }
    return options;
}

// Output goes to an inherited file or pipe if there is one, else to the parent's console.
void attachConsole() {
    const HANDLE inherited = GetStdHandle(STD_OUTPUT_HANDLE);
    if ((!inherited || inherited == INVALID_HANDLE_VALUE) && AttachConsole(ATTACH_PARENT_PROCESS)) {
        FILE* stream{};
        _wfreopen_s(&stream, L"CONOUT$", L"w", stdout);
        _wfreopen_s(&stream, L"CONOUT$", L"w", stderr);
    }
    setvbuf(stdout, nullptr, _IONBF, 0);
}

int runDev(HINSTANCE instance, int argc, wchar_t** argv) {
    attachConsole();
    DevOptions options;
    try {
        options = parseDevOptions(argc, argv);
    } catch (const std::exception&) {
        std::fwprintf(stderr, L"Usage: ShojiCommunity --list\n"
            L"       ShojiCommunity [--monitor N|all] [--invert] [--dim 1-90] [--tint RRGGBB:1-100] [--seconds 1-600]\n"
            L"Monitors are numbered left to right from 1; default is the primary. Default 10 seconds.\n"
            L"Ctrl+Alt+Q stops early.\n");
        return 2;
    }
    const auto monitors = enumerateMonitors();
    if (options.list) {
        for (size_t i = 0; i < monitors.size(); ++i) {
            const auto& m = monitors[i];
            std::wprintf(L"%zu  %ls  (%ld,%ld)-(%ld,%ld)  %u dpi%ls\n", i + 1, m.deviceName.c_str(),
                m.bounds.left, m.bounds.top, m.bounds.right, m.bounds.bottom, m.dpi,
                m.primary ? L"  primary" : L"");
        }
        return 0;
    }
    if (options.monitor && *options.monitor > monitors.size()) {
        std::fwprintf(stderr, L"There are %zu monitor(s).\n", monitors.size());
        return 2;
    }

    // Hidden top-level window: receives WM_DISPLAYCHANGE, the deadline and the stop hotkey.
    WNDCLASSEXW wc{sizeof(wc)};
    wc.lpfnWndProc = windowProc;
    wc.hInstance = instance;
    wc.lpszClassName = L"ShojiCommunityDev";
    if (!RegisterClassExW(&wc)) return 1;
    HWND window = CreateWindowExW(WS_EX_TOOLWINDOW, wc.lpszClassName, L"Shoji dev", WS_POPUP,
        0, 0, 0, 0, nullptr, nullptr, instance, nullptr);
    if (!window) return 1;
    if (!RegisterHotKey(window, stopHotkey, MOD_CONTROL | MOD_ALT | MOD_NOREPEAT, 'Q'))
        std::fwprintf(stderr, L"Ctrl+Alt+Q is taken; the run ends after %lu s.\n", options.seconds);

    MonitorController monitorController(nullptr);
    controller = &monitorController;
    MonitorSelection selection{options.all};
    if (options.monitor) selection.monitor = identityOf(monitors[*options.monitor - 1]);
    else if (const int primary = primaryMonitor(monitors); primary >= 0)
        selection.monitor = identityOf(monitors[size_t(primary)]);
    monitorController.select(selection);
    monitorController.setEffects(options.effects);
    monitorController.start();
    std::wprintf(L"Running on %zu monitor(s) for %lu s. Ctrl+Alt+Q stops early.\n",
        monitorController.targets().size(), options.seconds);
    SetTimer(window, deadlineTimer, options.seconds * 1000, nullptr);
    MSG message;
    while (GetMessageW(&message, nullptr, 0, 0) > 0) DispatchMessageW(&message);
    const auto report = monitorController.stop();
    controller = nullptr;
    std::wprintf(L"Stopped %zu worker(s) in %lu ms; overdue %zu\n",
        report.stopped, report.elapsedMs, report.overdue);
    return report.overdue ? 3 : 0;
}

int runPlaceholder(HINSTANCE instance, int show) {
    WNDCLASSEXW wc{sizeof(wc)};
    wc.lpfnWndProc = windowProc;
    wc.hInstance = instance;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.lpszClassName = L"ShojiCommunity";
    if (!RegisterClassExW(&wc)) return 1;
    HWND window = CreateWindowExW(0, wc.lpszClassName, L"Shoji", WS_OVERLAPPEDWINDOW,
        CW_USEDEFAULT, CW_USEDEFAULT, 480, 360, nullptr, nullptr, instance, nullptr);
    if (!window) return 1;
    ShowWindow(window, show);
    MSG message;
    while (GetMessageW(&message, nullptr, 0, 0) > 0) {
        TranslateMessage(&message);
        DispatchMessageW(&message);
    }
    return 0;
}
}

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int show) {
    if (!SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2)) return 1;
    int argc{};
    std::unique_ptr<wchar_t*, decltype(&LocalFree)> argv(CommandLineToArgvW(GetCommandLineW(), &argc), &LocalFree);
    if (argv && argc > 1) return runDev(instance, argc, argv.get());
    return runPlaceholder(instance, show);
}
