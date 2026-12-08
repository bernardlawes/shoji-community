#pragma once
// Shoji Community's single window: power, monitor selection and the three basic effects.
// Window-independent so layout, hit-testing and state changes can be checked offscreen.
#include <windows.h>
#include <array>
#include <string>
#include <vector>
#include "canvas.h"
#include "monitors.h"
#include "settings.h"

namespace community {

inline constexpr int maxListedMonitors = 8;

enum Control {
    none = -1, power, monitorSelect, monitorAll, monitorFirst,
    invertEffect = monitorFirst + maxListedMonitors, dimEffect, dimSlider, tintEffect,
    amber, red, green, blue, customColor, tintSlider, controlCount
};

struct TintPreset {
    const wchar_t* name;
    COLORREF color;
};
inline constexpr std::array presets{TintPreset{L"Amber", defaultTint}, TintPreset{L"Red", RGB(255, 80, 80)},
    TintPreset{L"Green", RGB(76, 201, 108)}, TintPreset{L"Blue", RGB(76, 143, 255)}};

inline constexpr float defaultWidth = 480, minimumWidth = 420;

struct ViewLayout {
    std::array<D2D1_RECT_F, controlCount> controls{};
    D2D1_RECT_F heading{}, state{}, status{}, monitorCard{}, invertCard{}, dimCard{}, tintCard{};
    D2D1_RECT_F tintPalette{}, tintHeading{}, menu{};
    float contentHeight{};
};

// What a state change affects. The window saves settings and updates the workers to match.
enum Change : unsigned { unchanged = 0, repaint = 1, effectsChanged = 2, selectionChanged = 4, pickColor = 8 };

class View {
public:
    CommunitySettings settings;
    std::vector<MonitorInfo> monitors;
    size_t activeTargets{};
    bool menuOpen{}, keyboardFocus{}, hasFocus{}, customTint{};
    Control hovered{none}, pressed{none}, focused{power};
    std::wstring status;

    ViewLayout layout(float width) const;
    Control hit(const ViewLayout& boxes, D2D1_POINT_2F point) const;
    bool available(Control control) const;
    std::wstring_view tooltipText(Control control) const;

    unsigned activate(Control control);
    unsigned setSlider(Control control, int value);
    unsigned dragSlider(const ViewLayout& boxes, Control control, float x);
    unsigned keyDown(WPARAM key, bool shift);
    unsigned closeMenu();
    // Applies a color chosen in the custom color dialog.
    unsigned chooseCustom(COLORREF color);

    // Index in `monitors` of the selected monitor (the primary when the saved one is gone).
    int selectedMonitor() const;
    std::wstring monitorLabel(int index) const;
    std::wstring selectionLabel() const;
    const wchar_t* colorName() const;

    // `tooltipArea`: where a tooltip may appear (DIPs, client coordinates).
    void paint(ui::Canvas& canvas, const ViewLayout& boxes, int tooltipItem, D2D1_RECT_F tooltipArea) const;

private:
    static bool isPreset(Control control) { return control >= amber && control <= blue; }
    static bool isSlider(Control control) { return control == dimSlider || control == tintSlider; }
    int sliderValue(Control control) const;
    int sliderMax(Control control) const;
};

}
