#include "controller.h"

#include <cstdio>
#include <exception>
#include <thread>

struct MonitorController::Worker {
    winrt::handle stop{CreateEventW(nullptr, TRUE, FALSE, nullptr)};
    winrt::handle changed{CreateEventW(nullptr, FALSE, FALSE, nullptr)};
    winrt::handle started{CreateEventW(nullptr, TRUE, FALSE, nullptr)};
    winrt::handle done{CreateEventW(nullptr, TRUE, FALSE, nullptr)};
    std::wstring device;
    std::thread thread;

    Worker() {
        if (!stop || !changed || !started || !done) winrt::throw_last_error();
    }
};

MonitorController::MonitorController(HWND controlsWindow, DWORD stopDeadlineMs)
    : controls(controlsWindow), deadline(stopDeadlineMs), updates(std::make_shared<EffectUpdates>()) {
    updates->current = {};
}

MonitorController::~MonitorController() {
    stop();
}

void MonitorController::setEffects(const Effects& effects) {
    {
        std::lock_guard lock(updates->mutex);
        updates->current = effects;
    }
    for (const auto& worker : workers) SetEvent(worker->changed.get());
}

void MonitorController::start() {
    if (!workers.empty()) stop();
    current = enumerateMonitors();
    active.clear();
    if (selection.all) {
        active = current;
    } else {
        int index = matchMonitor(current, selection.monitor);
        if (index < 0) index = primaryMonitor(current);
        if (index >= 0) active.push_back(current[size_t(index)]);
    }
    for (const auto& monitor : active) {
        auto worker = std::make_shared<Worker>();
        worker->device = monitor.deviceName;
        const CaptureTarget target{monitor.handle, {}};
        // The thread keeps the worker and the effects snapshot alive, so a detached
        // (overdue) worker never touches freed state.
        worker->thread = std::thread([worker, shared = updates, target, window = controls] {
            try {
                runOverlay(target, worker->stop.get(), worker->changed.get(), *shared, window,
                    worker->started.get());
            } catch (const winrt::hresult_error& error) {
                std::fwprintf(stderr, L"Worker %ls: Windows error 0x%08X: %ls\n", worker->device.c_str(),
                    static_cast<unsigned>(error.code().value), error.message().c_str());
            } catch (const std::exception& error) {
                std::fwprintf(stderr, L"Worker %ls: %hs\n", worker->device.c_str(), error.what());
            }
            SetEvent(worker->done.get());
        });
        workers.push_back(std::move(worker));
    }
}

StopReport MonitorController::stop() {
    StopReport report;
    const auto begin = GetTickCount64();
    for (const auto& worker : workers) SetEvent(worker->stop.get());
    for (const auto& worker : workers) {
        const auto elapsed = GetTickCount64() - begin;
        const DWORD remaining = elapsed >= deadline ? 0 : DWORD(deadline - elapsed);
        if (WaitForSingleObject(worker->done.get(), remaining) == WAIT_OBJECT_0) {
            worker->thread.join();
            ++report.stopped;
        } else {
            std::fwprintf(stderr, L"Worker %ls did not stop within %lu ms; detached\n",
                worker->device.c_str(), deadline);
            worker->thread.detach();
            ++report.overdue;
        }
    }
    report.elapsedMs = DWORD(GetTickCount64() - begin);
    workers.clear();
    active.clear();
    return report;
}

StopReport MonitorController::restart() {
    const auto report = stop();
    start();
    return report;
}

bool MonitorController::waitStarted(DWORD timeoutMs) const {
    const auto begin = GetTickCount64();
    for (const auto& worker : workers) {
        const auto elapsed = GetTickCount64() - begin;
        const DWORD remaining = elapsed >= timeoutMs ? 0 : DWORD(timeoutMs - elapsed);
        const HANDLE events[]{worker->started.get(), worker->done.get()};
        // Timed out, or the worker exited before starting.
        if (WaitForMultipleObjects(2, events, FALSE, remaining) != WAIT_OBJECT_0) return false;
    }
    return true;
}
