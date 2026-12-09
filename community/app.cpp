#include "app.h"

#include <windowsx.h>
#include <commdlg.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <memory>
#include <string_view>
#include "controller.h"
#include "view.h"
#include "resource.h"
#include "tray.h"

namespace community {
namespace {
constexpr wchar_t windowClass[] = L"ShojiCommunity";
constexpr DWORD windowStyle = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;
constexpr UINT_PTR tooltipTimer = 1, displayTimer = 2;
constexpr wchar_t instanceMutex[] = L"Local\\Shoji.Community.Instance", startupValue[] = L"Shoji Community";

struct App {
    HWND window{};
    View view;
    std::unique_ptr<ui::Canvas> canvas;
    std::unique_ptr<ui::TooltipTracker> tooltip;
    std::unique_ptr<MonitorController> controller;
    std::unique_ptr<tray::Icon> trayIcon;
    std::array<COLORREF, 16> customColors{};
    bool translucent{}, running{};

    float dpi() const { return static_cast<float>(GetDpiForWindow(window)); }
    ViewLayout layout() const { return view.layout(clientWidth()); }
    float clientWidth() const {
        RECT client{};
        GetClientRect(window, &client);
        return client.right * 96 / dpi();
    }
    D2D1_POINT_2F pointer(LPARAM coordinate) const {
        return D2D1::Point2F(GET_X_LPARAM(coordinate) * 96.f / dpi(), GET_Y_LPARAM(coordinate) * 96.f / dpi());
    }
    void redraw() const { InvalidateRect(window, nullptr, FALSE); }

    // Window size that fits the content at the current DPI.
    SIZE windowSize(UINT windowDpi) const {
        const auto boxes = view.layout(defaultWidth);
        RECT rect{0, 0, MulDiv(int(defaultWidth), windowDpi, 96), MulDiv(int(std::ceil(boxes.contentHeight)), windowDpi, 96)};
        AdjustWindowRectExForDpi(&rect, windowStyle, FALSE, 0, windowDpi);
        return {rect.right - rect.left, rect.bottom - rect.top};
    }

    MonitorSelection selection() const {
        MonitorSelection result{view.settings.allMonitors};
        const int index = view.selectedMonitor();
        if (index >= 0) result.monitor = identityOf(view.monitors[size_t(index)]);
        return result;
    }

    // Starts, stops or retargets the workers to match the settings. Workers run only while
    // effects are enabled and at least one effect is active, so idle Shoji captures nothing.
    void apply(bool selectionChanged) {
        const bool wanted = view.settings.enabled && view.settings.effects.effective().anyActive();
        controller->setEffects(view.settings.effects);
        controller->select(selection());
        if (wanted && (!running || selectionChanged)) {
            controller->start();
            running = true;
        } else if (!wanted && running) {
            controller->stop();
            running = false;
        }
        view.activeTargets = running ? controller->targets().size() : 0;
    }

    void handle(unsigned change) {
        if (change & pickColor) {
            CHOOSECOLORW dialog{sizeof(dialog)};
            dialog.hwndOwner = window;
            dialog.rgbResult = view.settings.effects.color;
            dialog.lpCustColors = customColors.data();
            dialog.Flags = CC_RGBINIT | CC_FULLOPEN;
            if (ChooseColorW(&dialog)) change |= view.chooseCustom(dialog.rgbResult);
            else if (CommDlgExtendedError()) view.status = L"Could not open the color picker.";
            change |= repaint;
        }
        if (change & (effectsChanged | selectionChanged)) {
            view.status = saveSettings(view.settings) ? L"" : L"Could not save settings.";
            apply((change & selectionChanged) != 0);
        }
        if (change) redraw();
    }

    void refreshMonitors() {
        view.monitors = enumerateMonitors();
        view.closeMenu();
        if (running) {
            controller->select(selection());
            controller->restart();
            view.activeTargets = controller->targets().size();
        }
        redraw();
    }

    void paint(HDC dc) {
        RECT client{};
        GetClientRect(window, &client);
        if (IsRectEmpty(&client)) return;
        const auto boxes = layout();
        const float scale = 96.f / dpi();
        auto area = D2D1::RectF(1, 1, client.right * scale - 1, client.bottom * scale - 1);
        MONITORINFO monitor{sizeof(monitor)};
        POINT origin{};
        if (ClientToScreen(window, &origin) &&
            GetMonitorInfoW(MonitorFromWindow(window, MONITOR_DEFAULTTONEAREST), &monitor)) {
            area.left = std::max(area.left, (monitor.rcWork.left - origin.x) * scale);
            area.top = std::max(area.top, (monitor.rcWork.top - origin.y) * scale);
            area.right = std::min(area.right, (monitor.rcWork.right - origin.x) * scale);
            area.bottom = std::min(area.bottom, (monitor.rcWork.bottom - origin.y) * scale);
        }
        view.hasFocus = GetFocus() == window;
        canvas->begin(dc, client, dpi(), translucent);
        view.paint(*canvas, boxes, tooltip->visible() ? tooltip->item() : none, area);
        if (!canvas->end()) redraw();
    }

    void trayEvent(UINT event) {
        switch (event) {
        case WM_LBUTTONUP:
        case NIN_SELECT:
        case NIN_KEYSELECT:
            tray::bringForward(window);
            break;
        case WM_CONTEXTMENU:
            switch (trayIcon->showMenu(view.settings.enabled, tray::startupEnabled(startupValue))) {
            case tray::cmdOpen: tray::bringForward(window); break;
            case tray::cmdToggleEffects: handle(view.activate(power)); break;
            case tray::cmdStartup:
                if (!tray::setStartup(startupValue, !tray::startupEnabled(startupValue))) {
                    view.status = L"Could not change Start with Windows.";
                    redraw();
                }
                break;
            case tray::cmdExit: PostMessageW(window, WM_CLOSE, 0, 0); break;
            default: break;
            }
            break;
        }
    }

    void trackTooltip(Control control) {
        if (view.pressed != none || view.tooltipText(control).empty()) control = none;
        if (tooltip->track(control)) redraw();
    }
};

LRESULT CALLBACK windowProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam) {
    if (message == WM_NCCREATE) {
        const auto app = static_cast<App*>(reinterpret_cast<const CREATESTRUCTW*>(lParam)->lpCreateParams);
        app->window = window;
        SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(app));
    }
    const auto app = reinterpret_cast<App*>(GetWindowLongPtrW(window, GWLP_USERDATA));
    if (!app) return DefWindowProcW(window, message, wParam, lParam);
    try {
        switch (message) {
        case WM_CREATE:
            app->translucent = ui::applyBackdrop(window);
            app->canvas = std::make_unique<ui::Canvas>();
            app->tooltip = std::make_unique<ui::TooltipTracker>(window, tooltipTimer);
            app->controller = std::make_unique<MonitorController>(window);
            app->apply(true);
            app->trayIcon = std::make_unique<tray::Icon>(window, reinterpret_cast<const CREATESTRUCTW*>(lParam)->hInstance,
                IDI_TRAY_DARK, IDI_TRAY_LIGHT, L"Shoji Community");
            app->trayIcon->show();
            return 0;
        case tray::callbackMessage:
            app->trayEvent(LOWORD(lParam));
            return 0;
        case WM_SYSCOMMAND:
            // The close button and Alt+F4 hide to the tray; Exit is in the tray menu.
            if ((wParam & 0xfff0) == SC_CLOSE && app->trayIcon && app->trayIcon->shown()) {
                app->tooltip->dismiss();
                app->view.closeMenu();
                ShowWindow(window, SW_HIDE);
                return 0;
            }
            break;
        case WM_SETTINGCHANGE:
            if (lParam && std::wstring_view(reinterpret_cast<const wchar_t*>(lParam)) == L"ImmersiveColorSet")
                app->trayIcon->refresh();
            break;
        case WM_DPICHANGED: {
            const auto size = app->windowSize(HIWORD(wParam));
            const auto suggested = reinterpret_cast<const RECT*>(lParam);
            SetWindowPos(window, nullptr, suggested->left, suggested->top, size.cx, size.cy,
                SWP_NOACTIVATE | SWP_NOZORDER);
            app->redraw();
            return 0;
        }
        case WM_DISPLAYCHANGE:
            // Topology changes arrive in bursts. Re-enumerate once they settle.
            SetTimer(window, displayTimer, 500, nullptr);
            return 0;
        case WM_TIMER:
            if (wParam == tooltipTimer) {
                if (app->tooltip->due(GetTickCount64())) app->redraw();
            } else if (wParam == displayTimer) {
                KillTimer(window, displayTimer);
                app->refreshMonitors();
                app->trayIcon->refresh();
            }
            return 0;
        case WM_DWMCOMPOSITIONCHANGED:
            app->translucent = ui::applyBackdrop(window);
            app->redraw();
            return 0;
        case WM_ERASEBKGND:
            return 1;
        case WM_PAINT: {
            PAINTSTRUCT paint{};
            BeginPaint(window, &paint);
            try {
                app->paint(paint.hdc);
            } catch (...) {
                EndPaint(window, &paint);
                throw;
            }
            EndPaint(window, &paint);
            return 0;
        }
        case WM_ACTIVATE:
            if (LOWORD(wParam) == WA_INACTIVE) {
                app->view.hovered = none;
                if (app->tooltip->dismiss()) app->redraw();
            }
            break;
        case WM_KILLFOCUS:
            app->tooltip->dismiss();
            app->view.closeMenu();
            [[fallthrough]];
        case WM_SETFOCUS:
            app->redraw();
            return 0;
        case WM_KEYDOWN:
            if (app->tooltip->dismiss()) app->redraw();
            app->handle(app->view.keyDown(wParam, GetKeyState(VK_SHIFT) < 0));
            app->trackTooltip(app->view.focused);
            return 0;
        case WM_MOUSEMOVE: {
            TRACKMOUSEEVENT track{sizeof(track), TME_LEAVE, window, 0};
            TrackMouseEvent(&track);
            const auto boxes = app->layout();
            const auto point = app->pointer(lParam);
            if (app->view.pressed == dimSlider || app->view.pressed == tintSlider)
                app->handle(app->view.dragSlider(boxes, app->view.pressed, point.x));
            const auto control = app->view.hit(boxes, point);
            app->trackTooltip(control);
            if (control != app->view.hovered) {
                app->view.hovered = control;
                app->redraw();
            }
            return 0;
        }
        case WM_MOUSELEAVE:
            app->view.hovered = none;
            app->tooltip->dismiss();
            app->redraw();
            return 0;
        case WM_LBUTTONDOWN:
        case WM_LBUTTONDBLCLK: {
            app->tooltip->dismiss();
            const auto boxes = app->layout();
            const auto point = app->pointer(lParam);
            const auto control = app->view.hit(boxes, point);
            if (app->view.menuOpen && control != monitorSelect && !ui::contains(boxes.menu, point))
                app->view.closeMenu();
            SetFocus(window);
            app->view.keyboardFocus = false;
            if (app->view.available(control)) {
                app->view.focused = control;
                app->view.pressed = app->view.hovered = control;
                SetCapture(window);
                if (control == dimSlider || control == tintSlider)
                    app->handle(app->view.dragSlider(boxes, control, point.x));
            }
            app->redraw();
            return 0;
        }
        case WM_LBUTTONUP: {
            const auto pressed = app->view.pressed;
            const auto boxes = app->layout();
            const auto point = app->pointer(lParam);
            if (pressed == dimSlider || pressed == tintSlider)
                app->handle(app->view.dragSlider(boxes, pressed, point.x));
            app->view.pressed = none;
            if (GetCapture() == window) ReleaseCapture();
            if (pressed != none && app->view.hit(boxes, point) == pressed) app->handle(app->view.activate(pressed));
            app->redraw();
            return 0;
        }
        case WM_CAPTURECHANGED:
            app->view.pressed = none;
            app->redraw();
            return 0;
        case WM_CLOSE:
            app->tooltip->dismiss();
            app->controller->stop();
            app->running = false;
            DestroyWindow(window);
            return 0;
        case WM_DESTROY:
            app->trayIcon.reset();
            KillTimer(window, tooltipTimer);
            KillTimer(window, displayTimer);
            PostQuitMessage(0);
            return 0;
        default:
            if (message == tray::showRequestMessage()) {
                tray::bringForward(window);
                return 0;
            }
            if (app->trayIcon && app->trayIcon->isTaskbarCreated(message)) {
                app->trayIcon->refresh(true);
                return 0;
            }
            break;
        }
    } catch (...) {
        if (message == WM_CREATE) return -1;
        if (message == WM_PAINT) return 0;
        app->view.status = L"Shoji could not complete the operation.";
        app->redraw();
        return 0;
    }
    return DefWindowProcW(window, message, wParam, lParam);
}
}

int runApp(HINSTANCE instance, int show, bool hidden) {
    if (!tray::claimInstance(instanceMutex, windowClass)) return 0;
    App app;
    app.view.settings = loadSettings();
    app.view.monitors = enumerateMonitors();
    WNDCLASSEXW wc{sizeof(wc)};
    wc.style = CS_DBLCLKS;
    wc.lpfnWndProc = windowProc;
    wc.hInstance = instance;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hIcon = static_cast<HICON>(LoadImageW(instance, MAKEINTRESOURCEW(IDI_SHOJI), IMAGE_ICON,
        GetSystemMetrics(SM_CXICON), GetSystemMetrics(SM_CYICON), LR_DEFAULTCOLOR));
    wc.hIconSm = static_cast<HICON>(LoadImageW(instance, MAKEINTRESOURCEW(IDI_SHOJI), IMAGE_ICON,
        GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), LR_DEFAULTCOLOR));
    wc.lpszClassName = windowClass;
    if (!RegisterClassExW(&wc)) return 1;
    // Create at the default DPI size, then fit to the DPI of the monitor it opened on.
    HWND window = CreateWindowExW(0, windowClass, L"Shoji", windowStyle, CW_USEDEFAULT, CW_USEDEFAULT,
        100, 100, nullptr, nullptr, instance, &app);
    if (!window) return 1;
    const auto size = app.windowSize(GetDpiForWindow(window));
    SetWindowPos(window, nullptr, 0, 0, size.cx, size.cy, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
    // Start hidden only when the tray icon is there to bring the window back.
    if (!hidden || !app.trayIcon || !app.trayIcon->shown()) ShowWindow(window, hidden ? SW_SHOWNORMAL : show);
    MSG message;
    while (GetMessageW(&message, nullptr, 0, 0) > 0) {
        TranslateMessage(&message);
        DispatchMessageW(&message);
    }
    return 0;
}

}
