#include "monitors.h"

#include <shellscalingapi.h>
#include <algorithm>

namespace {
BOOL CALLBACK collect(HMONITOR monitor, HDC, LPRECT, LPARAM parameter) {
    auto& list = *reinterpret_cast<std::vector<MonitorInfo>*>(parameter);
    MONITORINFOEXW info{};
    info.cbSize = sizeof(info);
    if (!GetMonitorInfoW(monitor, &info)) return TRUE;
    UINT dpiX = 96, dpiY = 96;
    if (FAILED(GetDpiForMonitor(monitor, MDT_EFFECTIVE_DPI, &dpiX, &dpiY))) dpiX = 96;
    list.push_back({monitor, info.szDevice, info.rcMonitor, dpiX,
        (info.dwFlags & MONITORINFOF_PRIMARY) != 0});
    return TRUE;
}
}

std::vector<MonitorInfo> enumerateMonitors() {
    std::vector<MonitorInfo> list;
    EnumDisplayMonitors(nullptr, nullptr, collect, reinterpret_cast<LPARAM>(&list));
    std::sort(list.begin(), list.end(), [](const MonitorInfo& a, const MonitorInfo& b) {
        if (a.bounds.left != b.bounds.left) return a.bounds.left < b.bounds.left;
        return a.bounds.top < b.bounds.top;
    });
    return list;
}

MonitorIdentity identityOf(const MonitorInfo& monitor) {
    return {monitor.deviceName, monitor.bounds};
}

int matchMonitor(const std::vector<MonitorInfo>& monitors, const MonitorIdentity& identity) {
    for (size_t i = 0; i < monitors.size(); ++i)
        if (monitors[i].deviceName == identity.deviceName && EqualRect(&monitors[i].bounds, &identity.bounds))
            return int(i);
    for (size_t i = 0; i < monitors.size(); ++i)
        if (monitors[i].deviceName == identity.deviceName) return int(i);
    return -1;
}

int primaryMonitor(const std::vector<MonitorInfo>& monitors) {
    for (size_t i = 0; i < monitors.size(); ++i)
        if (monitors[i].primary) return int(i);
    return monitors.empty() ? -1 : 0;
}
