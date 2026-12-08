// ShojiMonitorTest: monitor enumeration, identity matching and controller lifecycle.
// Effects stay neutral, so overlays are never shown. Windows may draw its capture border
// around each monitor while a capture session is open. Exits non-zero on any failure.
#include "controller.h"
#include "monitors.h"

#include <psapi.h>
#include <algorithm>
#include <cstdio>
#include <exception>
#include <set>

namespace {
int failures{};

void check(bool ok, const wchar_t* what) {
    if (ok) return;
    ++failures;
    std::fwprintf(stderr, L"FAIL: %ls\n", what);
}

struct Resources {
    DWORD user{}, gdi{}, handles{};
    SIZE_T workingSet{};

    static Resources now() {
        Resources r;
        r.user = GetGuiResources(GetCurrentProcess(), GR_USEROBJECTS);
        r.gdi = GetGuiResources(GetCurrentProcess(), GR_GDIOBJECTS);
        GetProcessHandleCount(GetCurrentProcess(), &r.handles);
        PROCESS_MEMORY_COUNTERS memory{};
        if (GetProcessMemoryInfo(GetCurrentProcess(), &memory, sizeof(memory))) r.workingSet = memory.WorkingSetSize;
        return r;
    }
};

void testEnumeration(const std::vector<MonitorInfo>& monitors) {
    std::wprintf(L"Monitors: %zu\n", monitors.size());
    for (size_t i = 0; i < monitors.size(); ++i) {
        const auto& m = monitors[i];
        std::wprintf(L"  %zu  %ls  (%ld,%ld)-(%ld,%ld)  %u dpi%ls\n", i + 1, m.deviceName.c_str(),
            m.bounds.left, m.bounds.top, m.bounds.right, m.bounds.bottom, m.dpi, m.primary ? L"  primary" : L"");
    }
    check(!monitors.empty(), L"at least one monitor");
    check(std::count_if(monitors.begin(), monitors.end(), [](auto& m) { return m.primary; }) == 1,
        L"exactly one primary monitor");
    std::set<std::wstring> names;
    for (const auto& m : monitors) {
        MONITORINFO info{};
        info.cbSize = sizeof(info);
        check(GetMonitorInfoW(m.handle, &info) && EqualRect(&info.rcMonitor, &m.bounds), L"handle matches bounds");
        check(!IsRectEmpty(&m.bounds), L"nonempty bounds");
        check(m.dpi >= 96 && m.dpi <= 960, L"plausible DPI");
        check(!m.deviceName.empty(), L"device name");
        names.insert(m.deviceName);
    }
    check(names.size() == monitors.size(), L"unique device names");
    check(std::is_sorted(monitors.begin(), monitors.end(), [](auto& a, auto& b) {
        return a.bounds.left < b.bounds.left || (a.bounds.left == b.bounds.left && a.bounds.top < b.bounds.top); }),
        L"sorted left to right");
    for (size_t i = 0; i < monitors.size(); ++i)
        check(matchMonitor(monitors, identityOf(monitors[i])) == int(i), L"live identity round-trips");
    check(primaryMonitor(monitors) >= 0 && monitors[size_t(primaryMonitor(monitors))].primary, L"primary index");
}

void testMatcher() {
    const std::vector<MonitorInfo> list{
        {nullptr, L"\\\\.\\DISPLAY1", {0, 0, 1920, 1080}, 96, true},
        {nullptr, L"\\\\.\\DISPLAY2", {1920, 0, 4480, 1440}, 144, false}};
    check(matchMonitor(list, {L"\\\\.\\DISPLAY2", {1920, 0, 4480, 1440}}) == 1, L"matcher: exact");
    check(matchMonitor(list, {L"\\\\.\\DISPLAY2", {-2560, 0, 0, 1440}}) == 1, L"matcher: moved bounds");
    check(matchMonitor(list, {L"\\\\.\\DISPLAY3", {1920, 0, 4480, 1440}}) == -1, L"matcher: missing device");
    check(matchMonitor(list, {L"\\\\.\\DISPLAY9", {0, 0, 1920, 1080}}) == -1, L"matcher: same bounds, other device");
    check(matchMonitor({}, {L"\\\\.\\DISPLAY1", {0, 0, 1920, 1080}}) == -1, L"matcher: empty list");
    // Exact wins over an earlier same-name entry (a duplicate name should not occur, but be deterministic).
    const std::vector<MonitorInfo> duplicate{
        {nullptr, L"\\\\.\\DISPLAY1", {0, 0, 800, 600}},
        {nullptr, L"\\\\.\\DISPLAY1", {0, 0, 1920, 1080}}};
    check(matchMonitor(duplicate, {L"\\\\.\\DISPLAY1", {0, 0, 1920, 1080}}) == 1, L"matcher: exact before name");
    check(primaryMonitor(list) == 0 && primaryMonitor({}) == -1, L"primaryMonitor");
    std::wprintf(L"Identity matcher cases passed\n");
}

void testLifecycle(size_t monitorCount) {
    MonitorController controller(nullptr, 3000);
    controller.select({true});
    controller.setEffects({});
    DWORD longestStop{};
    unsigned cycles{};
    const auto cycle = [&](bool restart) {
        if (restart) {
            const auto report = controller.restart();
            check(report.overdue == 0, L"restart: no overdue worker");
        } else {
            controller.start();
        }
        check(controller.targets().size() == monitorCount, L"one worker per monitor");
        check(controller.waitStarted(10000), L"every worker started capture");
        controller.setEffects({});  // exercise the changed event with neutral effects
        const auto report = controller.stop();
        check(report.overdue == 0 && report.stopped == monitorCount, L"every worker stopped within the deadline");
        longestStop = std::max(longestStop, report.elapsedMs);
        ++cycles;
    };
    // Warm up: D3D, WinRT and window-class registration are process-lifetime allocations.
    for (int i = 0; i < 3; ++i) cycle(false);
    const auto before = Resources::now();
    for (int i = 0; i < 50; ++i) cycle(false);
    // Restart path (as WM_DISPLAYCHANGE drives it).
    controller.start();
    controller.waitStarted(10000);
    cycle(true);
    const auto after = Resources::now();
    std::wprintf(L"Lifecycle: %u start/stop cycles x %zu monitor(s), longest stop %lu ms\n",
        cycles, monitorCount, longestStop);
    std::wprintf(L"Baseline -> after: USER %lu -> %lu, GDI %lu -> %lu, handles %lu -> %lu, working set %.1f -> %.1f MiB\n",
        before.user, after.user, before.gdi, after.gdi, before.handles, after.handles,
        before.workingSet / 1048576.0, after.workingSet / 1048576.0);
    check(after.user <= before.user + 2, L"USER objects return to baseline");
    check(after.gdi <= before.gdi + 2, L"GDI objects return to baseline");
    // Windows keeps one kernel handle per GraphicsCaptureItem::CreateForMonitor call and one per
    // capture session, even on one thread with no events (measured on build 26300). Allow
    // exactly that per worker start, and fail on anything beyond it.
    const DWORD workerStarts = DWORD(52 * monitorCount);  // 50 cycles, then start + restart
    std::wprintf(L"Kernel handle growth %ld for %lu worker starts (Windows capture allowance %lu)\n",
        long(after.handles) - long(before.handles), workerStarts, 2 * workerStarts);
    check(after.handles <= before.handles + 2 * workerStarts + 16, L"kernel handles: no growth beyond the WGC allowance");
    check(after.workingSet <= before.workingSet + 32 * 1048576, L"working set returns to baseline");
}
}

int wmain() try {
    setvbuf(stdout, nullptr, _IONBF, 0);
    if (!SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2)) winrt::throw_last_error();
    const auto monitors = enumerateMonitors();
    testEnumeration(monitors);
    testMatcher();
    testLifecycle(monitors.size());
    std::wprintf(failures ? L"ShojiMonitorTest FAILED (%d)\n" : L"ShojiMonitorTest passed\n", failures);
    return failures ? 1 : 0;
} catch (const winrt::hresult_error& error) {
    std::fwprintf(stderr, L"Windows error 0x%08X: %ls\n",
        static_cast<unsigned>(error.code().value), error.message().c_str());
    return 1;
} catch (const std::exception& error) {
    std::fprintf(stderr, "%s\n", error.what());
    return 1;
}
