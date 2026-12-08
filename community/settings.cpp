#include "settings.h"

#include <algorithm>
#include <optional>

#pragma comment(lib, "advapi32.lib")

namespace {
std::optional<DWORD> readDword(HKEY root, const wchar_t* key, const wchar_t* name) {
    DWORD value{}, size = sizeof(value);
    if (RegGetValueW(root, key, name, RRF_RT_REG_DWORD, nullptr, &value, &size) != ERROR_SUCCESS)
        return std::nullopt;
    return value;
}

bool readBool(HKEY root, const wchar_t* key, const wchar_t* name, bool fallback) {
    const auto value = readDword(root, key, name);
    return value && *value <= 1 ? *value == 1 : fallback;
}

int readPercent(HKEY root, const wchar_t* key, const wchar_t* name, int fallback, int maximum) {
    const auto value = readDword(root, key, name);
    return value ? std::clamp(static_cast<int>(*value), 0, maximum) : fallback;
}

bool writeDword(HKEY root, const wchar_t* key, const wchar_t* name, DWORD value) {
    return RegSetKeyValueW(root, key, name, REG_DWORD, &value, sizeof(value)) == ERROR_SUCCESS;
}
}

CommunitySettings loadSettings(HKEY root, const wchar_t* key) {
    CommunitySettings settings;
    const CommunitySettings defaults;
    settings.enabled = readBool(root, key, L"Enabled", defaults.enabled);
    settings.allMonitors = readBool(root, key, L"AllMonitors", defaults.allMonitors);
    wchar_t device[64]{};
    DWORD size = sizeof(device);
    if (RegGetValueW(root, key, L"MonitorDevice", RRF_RT_REG_SZ, nullptr, device, &size) == ERROR_SUCCESS) {
        const auto left = readDword(root, key, L"MonitorLeft"), top = readDword(root, key, L"MonitorTop");
        const auto right = readDword(root, key, L"MonitorRight"), bottom = readDword(root, key, L"MonitorBottom");
        RECT bounds{};
        if (left && top && right && bottom)
            bounds = {LONG(*left), LONG(*top), LONG(*right), LONG(*bottom)};
        // A name without plausible bounds still matches by name; bounds only refine it.
        if (IsRectEmpty(&bounds)) bounds = {};
        settings.monitor = {device, bounds};
    }
    auto& effects = settings.effects;
    effects.invert = readBool(root, key, L"Invert", defaults.effects.invert);
    effects.dim = readBool(root, key, L"Dim", defaults.effects.dim);
    effects.dimPercent = readPercent(root, key, L"DimPercent", defaults.effects.dimPercent, maxDim);
    effects.tint = readBool(root, key, L"Tint", defaults.effects.tint);
    effects.tintPercent = readPercent(root, key, L"TintPercent", defaults.effects.tintPercent, maxTint);
    const auto color = readDword(root, key, L"TintColor");
    effects.color = color && *color <= 0xffffff ? COLORREF(*color) : defaults.effects.color;
    return settings;
}

bool saveSettings(const CommunitySettings& settings, HKEY root, const wchar_t* key) {
    bool ok = writeDword(root, key, L"Enabled", settings.enabled);
    ok &= writeDword(root, key, L"AllMonitors", settings.allMonitors);
    const auto& device = settings.monitor.deviceName;
    ok &= RegSetKeyValueW(root, key, L"MonitorDevice", REG_SZ, device.c_str(),
        DWORD((device.size() + 1) * sizeof(wchar_t))) == ERROR_SUCCESS;
    const auto& bounds = settings.monitor.bounds;
    ok &= writeDword(root, key, L"MonitorLeft", DWORD(bounds.left));
    ok &= writeDword(root, key, L"MonitorTop", DWORD(bounds.top));
    ok &= writeDword(root, key, L"MonitorRight", DWORD(bounds.right));
    ok &= writeDword(root, key, L"MonitorBottom", DWORD(bounds.bottom));
    const auto& effects = settings.effects;
    ok &= writeDword(root, key, L"Invert", effects.invert);
    ok &= writeDword(root, key, L"Dim", effects.dim);
    ok &= writeDword(root, key, L"DimPercent", DWORD(std::clamp(effects.dimPercent, 0, maxDim)));
    ok &= writeDword(root, key, L"Tint", effects.tint);
    ok &= writeDword(root, key, L"TintPercent", DWORD(std::clamp(effects.tintPercent, 0, maxTint)));
    ok &= writeDword(root, key, L"TintColor", effects.color & 0x00ffffff);
    return ok;
}
