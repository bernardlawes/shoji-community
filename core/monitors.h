#pragma once
#include <windows.h>
#include <string>
#include <vector>

struct MonitorInfo {
    HMONITOR handle{};
    std::wstring deviceName;  // e.g. \\.\DISPLAY1
    RECT bounds{};            // physical screen pixels
    UINT dpi{96};             // effective DPI
    bool primary{};
};

// What a saved selection remembers. HMONITOR values do not survive topology changes.
struct MonitorIdentity {
    std::wstring deviceName;
    RECT bounds{};
};

// Current monitors, sorted left to right, then top to bottom.
std::vector<MonitorInfo> enumerateMonitors();

MonitorIdentity identityOf(const MonitorInfo& monitor);

// Index of the monitor with the same device name and bounds, else the same device name,
// else -1. The caller decides the fallback (normally the primary monitor).
int matchMonitor(const std::vector<MonitorInfo>& monitors, const MonitorIdentity& identity);

// Index of the primary monitor, else 0 for a nonempty list, else -1.
int primaryMonitor(const std::vector<MonitorInfo>& monitors);
