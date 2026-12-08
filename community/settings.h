#pragma once
#include <windows.h>
#include "effects.h"
#include "monitors.h"

inline constexpr wchar_t settingsKey[] = L"Software\\Shoji\\Community";

// Everything Community remembers between runs. Effects start off so a first launch changes
// nothing on screen until the user turns something on.
struct CommunitySettings {
    bool enabled{true};
    bool allMonitors{};
    MonitorIdentity monitor;  // empty device name = the primary monitor
    Effects effects{false, false, false, 50, 30, defaultTint};

    bool operator==(const CommunitySettings& other) const {
        return enabled == other.enabled && allMonitors == other.allMonitors &&
            monitor.deviceName == other.monitor.deviceName && EqualRect(&monitor.bounds, &other.monitor.bounds) &&
            effects == other.effects;
    }
};

// Missing or invalid values fall back to the defaults; percentages are clamped.
CommunitySettings loadSettings(HKEY root = HKEY_CURRENT_USER, const wchar_t* key = settingsKey);
// DWORD values, plus MonitorDevice as a string. Returns false if any write failed.
bool saveSettings(const CommunitySettings& settings, HKEY root = HKEY_CURRENT_USER,
                  const wchar_t* key = settingsKey);
