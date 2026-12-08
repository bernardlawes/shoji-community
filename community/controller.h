#pragma once
#include <windows.h>
#include <memory>
#include <vector>
#include "capture.h"
#include "monitors.h"

// Community targeting: one monitor or all of them, with one shared effects configuration.
struct MonitorSelection {
    bool all{};
    MonitorIdentity monitor;  // used when !all; an unmatched identity falls back to the primary
};

struct StopReport {
    size_t stopped{}, overdue{};
    DWORD elapsedMs{};
};

// Owns one capture worker thread (core runOverlay) per selected monitor. Call from one
// thread, normally the UI thread. Stopping is bounded: a worker that misses the deadline is
// logged and detached, keeping its own handles and the effects snapshot alive until it exits.
class MonitorController {
public:
    explicit MonitorController(HWND controls = nullptr, DWORD stopDeadlineMs = 3000);
    ~MonitorController();
    MonitorController(const MonitorController&) = delete;
    MonitorController& operator=(const MonitorController&) = delete;

    void select(const MonitorSelection& next) { selection = next; }
    void setEffects(const Effects& effects);
    // Enumerates monitors, resolves the selection and starts the workers.
    void start();
    StopReport stop();
    // For WM_DISPLAYCHANGE (debounced by the caller): stop, re-enumerate, re-resolve, start.
    StopReport restart();
    // True once every worker has started capture; false on timeout or a worker failure.
    bool waitStarted(DWORD timeoutMs) const;

    const std::vector<MonitorInfo>& monitors() const { return current; }
    const std::vector<MonitorInfo>& targets() const { return active; }

private:
    struct Worker;
    HWND controls;
    DWORD deadline;
    MonitorSelection selection;
    std::shared_ptr<EffectUpdates> updates;
    std::vector<MonitorInfo> current, active;
    std::vector<std::shared_ptr<Worker>> workers;
};
