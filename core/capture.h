#pragma once
#include <windows.h>
#include <mutex>
#include "effects.h"
#include "gpu.h"
#include "pixels.h"
#include <winrt/Windows.Graphics.Capture.h>

inline constexpr wchar_t effectOverlayClass[] = L"ShojiEffectOverlay";

// What one capture worker covers: a monitor, and the screen-coordinate rectangle inside it
// that receives effects. An empty crop means the whole monitor.
struct CaptureTarget {
    HMONITOR monitor{};
    RECT crop{};
};

// One shared effects snapshot, read by every worker under a short lock. The controller
// updates `current` and then signals each worker's `changed` event.
struct EffectUpdates {
    std::mutex mutex;
    Effects current{true};
};

// Captures the target with Windows Graphics Capture, applies the current effects on the GPU
// and presents them in a capture-excluded overlay until `stop` is signaled or the capture
// item closes. `controls` is an optional topmost window the overlay stays beneath.
// `started`, if given, is signaled once the overlay exists and capture has started.
void live(Device& gpu, Pixels& pixels, const CaptureTarget& target, HANDLE stop,
          HANDLE changed, EffectUpdates& updates, HWND controls = nullptr,
          HANDLE started = nullptr);

// Worker thread entry: sets up the apartment, device and shaders, then runs live().
void runOverlay(const CaptureTarget& target, HANDLE stop, HANDLE changed,
                EffectUpdates& updates, HWND controls = nullptr, HANDLE started = nullptr);

// Turns off the yellow border Windows draws around a captured window or monitor, where the OS
// allows it (Windows 11 and Windows 10 version 2104 and later). Elsewhere it does nothing and the
// border stays. Call on an MTA thread before StartCapture: the first call asks for borderless
// access, which unpackaged desktop apps are granted without a prompt.
void hideCaptureBorder(const winrt::Windows::Graphics::Capture::GraphicsCaptureSession& session);
