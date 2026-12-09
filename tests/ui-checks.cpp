// ShojiUiTest: offscreen checks for the Community window. Nothing is shown on screen.
// Layout at 96 and 144 DPI, hit-testing, view state changes and keyboard order, settings
// round-trip through a temporary HKCU key (deleted afterwards), and offscreen rendering.
// Usage: ShojiUiTest [png-output-folder]. Exits non-zero on any failure.
#include "settings.h"
#include "view.h"

#include <wincodec.h>
#include <cstdio>
#include <exception>
#include <set>
#include <string>
#include <vector>

using namespace community;

namespace {
int failures{};

void check(bool ok, const std::wstring& what) {
    if (ok) return;
    ++failures;
    std::fwprintf(stderr, L"FAIL: %ls\n", what.c_str());
}

std::vector<MonitorInfo> sampleMonitors(int count) {
    std::vector<MonitorInfo> list;
    for (int i = 0; i < count; ++i)
        list.push_back({nullptr, L"\\\\.\\DISPLAY" + std::to_wstring(i + 1),
            {i * 1920, 0, (i + 1) * 1920, 1080}, 96, i == 0});
    return list;
}

bool overlaps(const D2D1_RECT_F& a, const D2D1_RECT_F& b) {
    return a.left < b.right && b.left < a.right && a.top < b.bottom && b.top < a.bottom;
}

D2D1_POINT_2F center(const D2D1_RECT_F& box) {
    return D2D1::Point2F((box.left + box.right) / 2, (box.top + box.bottom) / 2);
}

void testLayout(View view, UINT dpi) {
    const std::wstring at = L" at " + std::to_wstring(dpi) + L" dpi";
    for (const bool open : {false, true}) {
        view.menuOpen = open;
        const auto boxes = view.layout(defaultWidth);
        const int height = MulDiv(int(std::ceil(boxes.contentHeight)), dpi, 96);
        const int width = MulDiv(int(defaultWidth), dpi, 96);
        for (int a = power; a < controlCount; ++a) {
            if (!view.available(Control(a))) continue;
            const auto box = boxes.controls[a];
            const std::wstring name = L"control " + std::to_wstring(a) + at + (open ? L" (menu open)" : L"");
            check(box.left >= 0 && box.right <= defaultWidth && box.top >= 0 && box.bottom <= boxes.contentHeight,
                name + L" inside the window");
            check(box.right - box.left >= 24 && box.bottom - box.top >= 24, name + L" at least 24 DIP");
            // A click at the control's center, in physical pixels, must reach that control.
            const auto middle = center(box);
            const int px = int(middle.x * dpi / 96), py = int(middle.y * dpi / 96);
            check(px < width && py < height, name + L" center inside client pixels");
            const auto back = D2D1::Point2F(px * 96.f / dpi, py * 96.f / dpi);
            const bool covered = open && (a < monitorAll || a >= invertEffect) && ui::contains(boxes.menu, back);
            check(view.hit(boxes, back) == (covered ? view.hit(boxes, back) : a), name + L" hit by its center");
            if (covered) check(view.hit(boxes, back) == none || (view.hit(boxes, back) >= monitorAll &&
                view.hit(boxes, back) < invertEffect), name + L" under the open menu goes to the menu");
            for (int b = a + 1; b < controlCount; ++b) {
                if (!view.available(Control(b))) continue;
                const bool menuItem = a >= monitorAll && a < invertEffect, otherMenu = b >= monitorAll && b < invertEffect;
                if (menuItem != otherMenu) continue;  // the open menu sits above the cards by design
                check(!overlaps(box, boxes.controls[b]), name + L" overlaps control " + std::to_wstring(b));
            }
        }
        check(view.hit(boxes, D2D1::Point2F(2, 2)) == none, L"empty corner hits nothing" + at);
        check(view.hit(boxes, D2D1::Point2F(defaultWidth / 2, boxes.status.top + 4)) == none, L"status line hits nothing" + at);
    }
}

void testBehavior() {
    View view;
    view.monitors = sampleMonitors(2);
    check(view.selectedMonitor() == 0, L"no saved monitor selects the primary");
    check(view.selectionLabel().find(L"primary") != std::wstring::npos, L"selection label names the primary");

    check(view.activate(invertEffect) & effectsChanged, L"invert toggles");
    check(view.settings.effects.invert, L"invert on");
    view.activate(dimEffect);
    view.activate(tintEffect);
    check(view.settings.effects.dim && view.settings.effects.tint, L"dim and tint on");
    check(view.activate(red) & effectsChanged, L"preset changes color");
    check(view.settings.effects.color == presets[1].color && std::wstring(view.colorName()) == L"Red", L"red preset");
    check(view.activate(customColor) == pickColor, L"custom swatch asks the window for a color");
    view.chooseCustom(presets[0].color);
    check(std::wstring(view.colorName()) == L"Custom", L"a custom pick stays custom even if it equals a preset");
    view.activate(amber);
    check(std::wstring(view.colorName()) == L"Amber", L"choosing a preset leaves custom");
    view.setSlider(dimSlider, 500);
    check(view.settings.effects.dimPercent == maxDim, L"dim slider clamps to 90");
    view.setSlider(tintSlider, -5);
    check(view.settings.effects.tintPercent == 0, L"strength slider clamps to 0");
    const auto boxes = view.layout(defaultWidth);
    view.dragSlider(boxes, tintSlider, boxes.controls[tintSlider].right);
    check(view.settings.effects.tintPercent == maxTint, L"dragging past the end gives 100%");
    view.dragSlider(boxes, dimSlider, center(boxes.controls[dimSlider]).x);
    check(view.settings.effects.dimPercent == 45, L"dragging to the middle gives 45% dim");
    check(view.activate(power) & effectsChanged && !view.settings.enabled, L"power toggles off");
    view.activate(power);

    // Monitor menu by keyboard: open, move to monitor 2, choose.
    view.focused = monitorSelect;
    view.keyDown(VK_DOWN, false);
    check(view.menuOpen && view.focused == monitorFirst, L"arrow opens the menu on the selected monitor");
    view.keyDown(VK_DOWN, false);
    const auto change = view.keyDown(VK_RETURN, false);
    check((change & selectionChanged) && !view.menuOpen, L"Enter chooses a monitor and closes the menu");
    check(!view.settings.allMonitors && view.settings.monitor.deviceName == L"\\\\.\\DISPLAY2", L"monitor 2 selected");
    view.activate(monitorSelect);
    check(view.activate(monitorAll) & selectionChanged && view.settings.allMonitors, L"All monitors selected");
    view.activate(monitorSelect);
    check(view.keyDown(VK_ESCAPE, false) == repaint && !view.menuOpen, L"Escape closes the menu");

    // Tab order: one stop per control, presets as a single radio stop.
    view.focused = power;
    std::vector<Control> order;
    for (int i = 0; i < 10; ++i) {
        view.keyDown(VK_TAB, false);
        order.push_back(view.focused);
    }
    const std::vector<Control> expected{monitorSelect, invertEffect, dimEffect, dimSlider, tintEffect,
        amber, customColor, tintSlider, power, monitorSelect};
    check(order == expected, L"Tab order");
    view.focused = amber;
    view.keyDown(VK_RIGHT, false);
    check(view.focused == red && view.settings.effects.color == presets[1].color, L"arrow keys move within presets");

    View many;
    many.monitors = sampleMonitors(10);
    many.menuOpen = true;
    const auto menu = many.layout(defaultWidth).menu;
    check(many.available(Control(monitorFirst + maxListedMonitors - 1)) &&
        menu.bottom - menu.top == 8 + ui::actionHeight * (1 + maxListedMonitors), L"menu lists All plus at most 8 monitors");
    std::wprintf(L"View behavior checks passed\n");
}

void testSettings() {
    const std::wstring key = L"Software\\Shoji\\Test-" + std::to_wstring(GetCurrentProcessId()) + L"-" +
        std::to_wstring(GetTickCount64());
    const auto cleanup = [&] { RegDeleteTreeW(HKEY_CURRENT_USER, key.c_str()); };
    cleanup();
    check(loadSettings(HKEY_CURRENT_USER, key.c_str()) == CommunitySettings{}, L"missing key loads defaults");
    CommunitySettings saved;
    saved.enabled = false;
    saved.allMonitors = true;
    saved.monitor = {L"\\\\.\\DISPLAY2", {-794, -1440, 2646, 0}};
    saved.effects = {true, true, true, 70, 45, RGB(12, 34, 56)};
    check(saveSettings(saved, HKEY_CURRENT_USER, key.c_str()), L"save succeeds");
    check(loadSettings(HKEY_CURRENT_USER, key.c_str()) == saved, L"settings round-trip (negative bounds included)");
    const auto put = [&](const wchar_t* name, DWORD value) {
        RegSetKeyValueW(HKEY_CURRENT_USER, key.c_str(), name, REG_DWORD, &value, sizeof(value));
    };
    put(L"DimPercent", 500);
    put(L"TintPercent", 0xffffffff);
    put(L"TintColor", 0x01000000);
    put(L"Invert", 7);
    const auto clamped = loadSettings(HKEY_CURRENT_USER, key.c_str());
    check(clamped.effects.dimPercent == maxDim, L"DimPercent 500 clamps to 90");
    check(clamped.effects.tintPercent == 0, L"TintPercent -1 clamps to 0");
    check(clamped.effects.color == defaultTint, L"invalid TintColor falls back to amber");
    check(!clamped.effects.invert, L"Invert 7 falls back to off");
    check(clamped.effects.dim && clamped.allMonitors, L"valid values survive alongside invalid ones");
    cleanup();
    HKEY probe{};
    const bool gone = RegOpenKeyExW(HKEY_CURRENT_USER, key.c_str(), 0, KEY_READ, &probe) == ERROR_FILE_NOT_FOUND;
    if (probe) RegCloseKey(probe);
    check(gone, L"temporary key removed");
    std::wprintf(L"Settings round-trip checks passed (temporary key removed)\n");
}

void savePng(const std::wstring& path, const void* pixels, UINT width, UINT height) {
    winrt::com_ptr<IWICImagingFactory> factory;
    winrt::check_hresult(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
        IID_PPV_ARGS(factory.put())));
    winrt::com_ptr<IWICStream> stream;
    winrt::check_hresult(factory->CreateStream(stream.put()));
    winrt::check_hresult(stream->InitializeFromFilename(path.c_str(), GENERIC_WRITE));
    winrt::com_ptr<IWICBitmapEncoder> encoder;
    winrt::check_hresult(factory->CreateEncoder(GUID_ContainerFormatPng, nullptr, encoder.put()));
    winrt::check_hresult(encoder->Initialize(stream.get(), WICBitmapEncoderNoCache));
    winrt::com_ptr<IWICBitmapFrameEncode> frame;
    winrt::check_hresult(encoder->CreateNewFrame(frame.put(), nullptr));
    winrt::check_hresult(frame->Initialize(nullptr));
    winrt::check_hresult(frame->SetSize(width, height));
    WICPixelFormatGUID format = GUID_WICPixelFormat32bppBGRA;
    winrt::check_hresult(frame->SetPixelFormat(&format));
    winrt::check_hresult(frame->WritePixels(height, width * 4, width * height * 4,
        static_cast<BYTE*>(const_cast<void*>(pixels))));
    winrt::check_hresult(frame->Commit());
    winrt::check_hresult(encoder->Commit());
}

void testRendering(const std::wstring& folder) {
    ui::Canvas canvas;
    struct Scene {
        const wchar_t* name;
        View view;
        int tooltip;
    };
    View plain;
    plain.monitors = sampleMonitors(2);
    View busy = plain;
    busy.settings.effects = {true, true, true, 40, 30, RGB(255, 80, 80)};
    busy.activeTargets = 2;
    View menu = plain;
    menu.menuOpen = true;
    menu.hovered = Control(monitorFirst + 1);
    View focus = busy;
    focus.keyboardFocus = focus.hasFocus = true;
    focus.focused = dimSlider;
    focus.hovered = green;
    const Scene scenes[]{{L"default", plain, none}, {L"effects-on", busy, none},
        {L"monitor-menu", menu, none}, {L"focus-tooltip", focus, green}};
    for (const UINT dpi : {96u, 144u}) {
        for (const auto& scene : scenes) {
            const auto boxes = scene.view.layout(defaultWidth);
            const UINT width = MulDiv(int(defaultWidth), dpi, 96), height = MulDiv(int(std::ceil(boxes.contentHeight)), dpi, 96);
            BITMAPINFO info{};
            info.bmiHeader = {sizeof(BITMAPINFOHEADER), LONG(width), -LONG(height), 1, 32, BI_RGB};
            void* bits{};
            const HDC dc = CreateCompatibleDC(nullptr);
            const HBITMAP bitmap = CreateDIBSection(dc, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
            const auto previous = SelectObject(dc, bitmap);
            const RECT client{0, 0, LONG(width), LONG(height)};
            canvas.begin(dc, client, float(dpi));
            scene.view.paint(canvas, boxes, scene.tooltip, D2D1::RectF(1, 1, defaultWidth - 1, boxes.contentHeight - 1));
            const bool ok = canvas.end();
            GdiFlush();
            std::set<UINT> colors;
            const auto pixels = static_cast<const UINT*>(bits);
            for (size_t i = 0; i < size_t(width) * height; i += 7) colors.insert(pixels[i] | 0xff000000);
            const std::wstring name = std::wstring(scene.name) + L"-" + std::to_wstring(dpi);
            check(ok && colors.size() > 20, L"render " + name);
            if (!folder.empty()) {
                // DC targets leave alpha undefined; the window background is opaque.
                std::vector<UINT> opaque(pixels, pixels + size_t(width) * height);
                for (auto& pixel : opaque) pixel |= 0xff000000;
                savePng(folder + L"\\shoji-community-" + name + L".png", opaque.data(), width, height);
            }
            SelectObject(dc, previous);
            DeleteObject(bitmap);
            DeleteDC(dc);
        }
    }
    std::wprintf(L"Offscreen rendering passed: 4 scenes at 96 and 144 dpi%ls\n",
        folder.empty() ? L"" : (L", PNGs in " + folder).c_str());
}
}

int wmain(int argc, wchar_t** argv) try {
    setvbuf(stdout, nullptr, _IONBF, 0);
    if (!SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2)) winrt::throw_last_error();
    winrt::init_apartment(winrt::apartment_type::single_threaded);
    View view;
    view.monitors = sampleMonitors(3);
    for (const UINT dpi : {96u, 144u}) testLayout(view, dpi);
    std::wprintf(L"Layout and hit-testing checks passed at 96 and 144 dpi\n");
    check(ui::shade(ui::ink::card, 0) == ui::ink::card && ui::shade(0xffffff, .1f) == 0xffffff &&
        ui::shade(0x808080, -1) == 0, L"shade keeps a color at zero and clamps lightness");
    const UINT32 rest = ui::shade(ui::ink::card, ui::buttonRest), hot = ui::shade(ui::ink::card, ui::buttonHot),
        down = ui::shade(ui::ink::card, ui::buttonDown);
    const auto sum = [](UINT32 c) { return ((c >> 16) & 0xff) + ((c >> 8) & 0xff) + (c & 0xff); };
    check(sum(down) < sum(ui::ink::card) && sum(ui::ink::card) < sum(rest) && sum(rest) < sum(hot) &&
        (rest & 0xff) > ((rest >> 16) & 0xff), L"button tones step from the card colour and keep its hue");
    testBehavior();
    testSettings();
    testRendering(argc > 1 ? argv[1] : L"");
    std::wprintf(failures ? L"ShojiUiTest FAILED (%d)\n" : L"ShojiUiTest passed\n", failures);
    return failures ? 1 : 0;
} catch (const winrt::hresult_error& error) {
    std::fwprintf(stderr, L"Windows error 0x%08X: %ls\n",
        static_cast<unsigned>(error.code().value), error.message().c_str());
    return 1;
} catch (const std::exception& error) {
    std::fprintf(stderr, "%s\n", error.what());
    return 1;
}
