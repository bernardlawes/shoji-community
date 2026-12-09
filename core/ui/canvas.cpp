#include "canvas.h"

#include <dwmapi.h>
#include <algorithm>
#include <cmath>

namespace ui {

bool contains(const D2D1_RECT_F& box, D2D1_POINT_2F point) {
    return point.x >= box.left && point.x < box.right &&
        point.y >= box.top && point.y < box.bottom;
}

UINT32 displayColor(COLORREF color) {
    return (UINT32(GetRValue(color)) << 16) | (UINT32(GetGValue(color)) << 8) | GetBValue(color);
}

UINT32 shade(UINT32 color, float delta) {
    const float r = ((color >> 16) & 0xff) / 255.f, g = ((color >> 8) & 0xff) / 255.f, b = (color & 0xff) / 255.f;
    const float high = std::max({r, g, b}), low = std::min({r, g, b}), span = high - low;
    const float lightness = (high + low) / 2;
    const float saturation = span == 0 ? 0 : span / (1 - std::fabs(2 * lightness - 1));
    float hue = 0;
    if (span > 0) {
        if (high == r) hue = std::fmod((g - b) / span + 6, 6.f);
        else if (high == g) hue = (b - r) / span + 2;
        else hue = (r - g) / span + 4;
    }
    const float l = std::clamp(lightness + delta, 0.f, 1.f);
    const float chroma = (1 - std::fabs(2 * l - 1)) * saturation;
    const float x = chroma * (1 - std::fabs(std::fmod(hue, 2.f) - 1));
    const float m = l - chroma / 2;
    float rgb[3]{};
    const int sector = static_cast<int>(hue) % 6;
    const float table[6][3]{{chroma, x, 0}, {x, chroma, 0}, {0, chroma, x}, {0, x, chroma}, {x, 0, chroma}, {chroma, 0, x}};
    for (int i = 0; i < 3; ++i) rgb[i] = table[sector][i] + m;
    const auto byte = [](float v) { return static_cast<UINT32>(std::lround(std::clamp(v, 0.f, 1.f) * 255)); };
    return (byte(rgb[0]) << 16) | (byte(rgb[1]) << 8) | byte(rgb[2]);
}

D2D1_RECT_F centeredRow(float center, float width, float top, float height) {
    return D2D1::RectF(center - width / 2, top, center + width / 2, top + height);
}

D2D1_RECT_F tooltipBounds(D2D1_RECT_F anchor, D2D1_RECT_F bounds, float width, float height) {
    if (width > bounds.right - bounds.left || height > bounds.bottom - bounds.top ||
        anchor.left < bounds.left || anchor.right > bounds.right ||
        anchor.top < bounds.top || anchor.bottom > bounds.bottom) return {};
    const float left = std::clamp((anchor.left + anchor.right - width) / 2,
        bounds.left, bounds.right - width);
    float top = anchor.bottom + tooltipGap;
    if (top + height > bounds.bottom) top = anchor.top - tooltipGap - height;
    if (top < bounds.top || top + height > bounds.bottom) return {};
    return D2D1::RectF(left, top, left + width, top + height);
}

bool applyBackdrop(HWND window) {
    const BOOL dark = TRUE;
    const COLORREF caption = RGB(20, 23, 30);
    const DWM_WINDOW_CORNER_PREFERENCE corners = DWMWCP_ROUND;
    const DWM_SYSTEMBACKDROP_TYPE backdrop = DWMSBT_TRANSIENTWINDOW;
    DwmSetWindowAttribute(window, DWMWA_USE_IMMERSIVE_DARK_MODE, &dark, sizeof(dark));
    DwmSetWindowAttribute(window, DWMWA_CAPTION_COLOR, &caption, sizeof(caption));
    DwmSetWindowAttribute(window, DWMWA_WINDOW_CORNER_PREFERENCE, &corners, sizeof(corners));
    const MARGINS glass{-1, -1, -1, -1};
    const bool acrylic = SUCCEEDED(DwmSetWindowAttribute(window, DWMWA_SYSTEMBACKDROP_TYPE, &backdrop, sizeof(backdrop))) &&
        SUCCEEDED(DwmExtendFrameIntoClientArea(window, &glass));
    if (!acrylic) {
        const DWM_SYSTEMBACKDROP_TYPE solid = DWMSBT_NONE;
        const MARGINS frame{};
        DwmSetWindowAttribute(window, DWMWA_SYSTEMBACKDROP_TYPE, &solid, sizeof(solid));
        DwmExtendFrameIntoClientArea(window, &frame);
    }
    return acrylic;
}

Canvas::Canvas() {
    winrt::check_hresult(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, d2d.put()));
    winrt::check_hresult(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
        reinterpret_cast<IUnknown**>(dwrite.put())));
    winrt::check_hresult(dwrite->GetSystemFontCollection(fonts.put()));
    BOOL found{};
    UINT32 index{};
    winrt::check_hresult(fonts->FindFamilyName(L"Segoe UI Variable", &index, &found));
    family = found ? L"Segoe UI Variable" : L"Segoe UI";
    text = makeFormat(14, DWRITE_FONT_WEIGHT_NORMAL);
    button = makeFormat(14, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_TEXT_ALIGNMENT_CENTER);
    status = makeFormat(12, DWRITE_FONT_WEIGHT_NORMAL);
    heading = makeFormat(25, DWRITE_FONT_WEIGHT_SEMI_BOLD);
    strong = makeFormat(14, DWRITE_FONT_WEIGHT_SEMI_BOLD);
}

winrt::com_ptr<IDWriteTextFormat> Canvas::makeFormat(float size, DWRITE_FONT_WEIGHT weight,
                                                      DWRITE_TEXT_ALIGNMENT alignment) const {
    winrt::com_ptr<IDWriteTextFormat> output;
    winrt::check_hresult(dwrite->CreateTextFormat(family, fonts.get(), weight, DWRITE_FONT_STYLE_NORMAL,
        DWRITE_FONT_STRETCH_NORMAL, size, L"", output.put()));
    output->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    output->SetTextAlignment(alignment);
    output->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
    winrt::com_ptr<IDWriteInlineObject> ellipsis;
    winrt::check_hresult(dwrite->CreateEllipsisTrimmingSign(output.get(), ellipsis.put()));
    const DWRITE_TRIMMING trimming{DWRITE_TRIMMING_GRANULARITY_CHARACTER, 0, 0};
    output->SetTrimming(&trimming, ellipsis.get());
    return output;
}

void Canvas::begin(HDC dc, const RECT& client, float dpi, bool translucent) {
    if (!target) {
        const auto properties = D2D1::RenderTargetProperties(D2D1_RENDER_TARGET_TYPE_DEFAULT,
            D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED));
        winrt::check_hresult(d2d->CreateDCRenderTarget(&properties, target.put()));
    }
    if (!brush) winrt::check_hresult(target->CreateSolidColorBrush(D2D1::ColorF(0), brush.put()));
    winrt::check_hresult(target->BindDC(dc, &client));
    target->SetDpi(dpi, dpi);
    target->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
    target->BeginDraw();
    // Tint the full client area so bright content behind acrylic stays subdued.
    target->Clear(D2D1::ColorF(ink::background, translucent ? .93f : 1.f));
}

bool Canvas::end() {
    const auto result = target->EndDraw();
    if (result == D2DERR_RECREATE_TARGET) {
        brush = nullptr;
        target = nullptr;
        return false;
    }
    winrt::check_hresult(result);
    return true;
}

void Canvas::fill(D2D1_RECT_F box, float radius, UINT32 color, float opacity) {
    brush->SetColor(D2D1::ColorF(color, opacity));
    target->FillRoundedRectangle(D2D1::RoundedRect(box, radius, radius), brush.get());
}

void Canvas::outline(D2D1_RECT_F box, UINT32 color, float opacity, float radius) {
    brush->SetColor(D2D1::ColorF(color, opacity));
    target->DrawRoundedRectangle(D2D1::RoundedRect(box, radius, radius), brush.get());
}

void Canvas::line(float x1, float y1, float x2, float y2, UINT32 color, float weight) {
    brush->SetColor(D2D1::ColorF(color));
    target->DrawLine(D2D1::Point2F(x1, y1), D2D1::Point2F(x2, y2), brush.get(), weight);
}

void Canvas::label(std::wstring_view value, IDWriteTextFormat* format, D2D1_RECT_F box, UINT32 color, float opacity) {
    brush->SetColor(D2D1::ColorF(color, opacity));
    target->DrawTextW(value.data(), static_cast<UINT32>(value.size()), format, box, brush.get(),
        D2D1_DRAW_TEXT_OPTIONS_CLIP);
}

void Canvas::focusRing(D2D1_RECT_F box, UINT32 color, float radius) {
    outline(D2D1::RectF(box.left + 2, box.top + 2, box.right - 2, box.bottom - 2), color, 1, radius);
}

void Canvas::stroke(D2D1_RECT_F box, float radius, UINT32 color, float weight) {
    brush->SetColor(D2D1::ColorF(color));
    target->DrawRoundedRectangle(D2D1::RoundedRect(box, radius, radius), brush.get(), weight);
}

void Canvas::ellipse(D2D1_POINT_2F center, float radius, UINT32 color, float weight) {
    brush->SetColor(D2D1::ColorF(color));
    target->DrawEllipse(D2D1::Ellipse(center, radius, radius), brush.get(), weight);
}

void Canvas::disc(D2D1_POINT_2F center, float radius, UINT32 color) {
    brush->SetColor(D2D1::ColorF(color));
    target->FillEllipse(D2D1::Ellipse(center, radius, radius), brush.get());
}

void Canvas::pushClip(D2D1_RECT_F box, bool antialias) {
    target->PushAxisAlignedClip(box, antialias ? D2D1_ANTIALIAS_MODE_PER_PRIMITIVE : D2D1_ANTIALIAS_MODE_ALIASED);
}

void Canvas::popClip() { target->PopAxisAlignedClip(); }

void Canvas::toggleSwitch(float x, float y, bool on, bool hot) {
    const UINT32 trackInk = on ? (hot ? 0x66dfc7 : 0x40bba7) : (hot ? 0x566373 : 0x3a4553);
    fill(D2D1::RectF(x - 21, y - 11, x + 21, y + 11), 11, trackInk, 1);
    const float knob = x + (on ? 10 : -10);
    fill(D2D1::RectF(knob - 8, y - 8, knob + 8, y + 8), 8, 0xf0f7fb, 1);
}

void Canvas::chevron(D2D1_RECT_F box, bool open, UINT32 color) {
    const float y = (box.top + box.bottom) / 2;
    const float dy = open ? -3.f : 3.f;
    line(box.right - 22, y - dy, box.right - 16, y + dy, color, 1.6f);
    line(box.right - 16, y + dy, box.right - 10, y - dy, color, 1.6f);
}

void Canvas::slider(D2D1_RECT_F box, int value, int maximum, bool on, bool hot, bool filled) {
    const float left = box.left + sliderInset, right = box.right - sliderInset;
    const float y = (box.top + box.bottom) / 2;
    const float x = left + (right - left) * value / maximum;
    const UINT32 accentInk = on ? ink::accent : 0x8795a5;
    fill(D2D1::RectF(left, y - 2, right, y + 2), 2, ink::track, 1);
    if (value && filled) fill(D2D1::RectF(left, y - 2, x, y + 2), 2, accentInk, 1);
    const float radius = hot ? 8.f : 7.f;
    if (!filled) {
        fill(D2D1::RectF(x - radius, y - radius, x + radius, y + radius), radius, ink::card, 1);
        brush->SetColor(D2D1::ColorF(on ? 0x8193a9 : 0x536171));
        target->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(x, y), radius, radius), brush.get(), 1.2f);
    } else {
        fill(D2D1::RectF(x - radius, y - radius, x + radius, y + radius), radius, on ? 0xf0f6fb : 0x8795a5, 1);
    }
}

void Canvas::swatch(D2D1_POINT_2F center, UINT32 color, bool selected, bool hot) {
    brush->SetColor(D2D1::ColorF(color));
    target->FillEllipse(D2D1::Ellipse(center, 11, 11), brush.get());
    if (selected || hot) {
        brush->SetColor(D2D1::ColorF(selected ? ink::accent : 0xa4afbf));
        target->DrawEllipse(D2D1::Ellipse(center, 13.5f, 13.5f), brush.get(), 1.3f);
    }
}

void Canvas::customSwatch(D2D1_POINT_2F center, bool custom, COLORREF color, bool selected, bool hot) {
    swatch(center, custom ? displayColor(color) : 0x303d4b, selected, hot);
    const UINT32 plus = custom ? 0x151b22 : 0xf2f3f8;
    if (custom) {
        brush->SetColor(D2D1::ColorF(0xf2f3f8));
        target->FillEllipse(D2D1::Ellipse(center, 7, 7), brush.get());
    }
    line(center.x - 4, center.y, center.x + 4, center.y, plus, 1.5f);
    line(center.x, center.y - 4, center.x, center.y + 4, plus, 1.5f);
}

void Canvas::powerButton(D2D1_RECT_F box, bool on, bool hot, bool pressed) {
    const float x = (box.left + box.right) / 2, y = (box.top + box.bottom) / 2;
    if (hot || pressed) fill(box, 8, pressed ? 0x303d4b : 0x242e3a, 1);
    const UINT32 glyph = on ? 0x65cbb0 : 0xa4afbf;
    brush->SetColor(D2D1::ColorF(glyph));
    target->PushAxisAlignedClip(D2D1::RectF(box.left, y - 4, box.right, box.bottom), D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
    target->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(x, y + 1), 7, 7), brush.get(), 1.6f);
    target->PopAxisAlignedClip();
    line(x, y - 10, x, y - 2, glyph, 1.6f);
}

void Canvas::actionButton(D2D1_RECT_F box, std::wstring_view title, bool primary, bool active, bool hot,
                          bool pressed, ButtonGlyph glyph) {
    const bool down = active && hot && pressed;
    const bool lit = active && hot && !pressed;
    const float step = down ? buttonDown : lit ? buttonHot : buttonRest;
    const UINT32 surface = primary ? shade(ink::primaryButton, step - buttonRest) : shade(ink::card, step);
    fill(box, buttonRadius, surface, active ? 1.f : .5f);
    const UINT32 textInk = !active ? ink::buttonTextIdle : primary ? ink::buttonTextPrimary : ink::buttonText;
    const D2D1_RECT_F inner = D2D1::RectF(box.left + buttonPadding, box.top, box.right - buttonPadding, box.bottom);
    if (glyph == ButtonGlyph::none) {
        label(title, button.get(), inner, textInk);
        return;
    }
    // Center the glyph and label together as one group.
    const float textWidth = std::ceil(measure(title, button.get()).width);
    const float group = buttonGlyph + buttonGlyphGap + textWidth;
    const float start = std::max(inner.left, (box.left + box.right - group) / 2);
    const float x = start + buttonGlyph / 2, y = (box.top + box.bottom) / 2, arm = buttonGlyph / 2 - 1;
    line(x - arm, y, x + arm, y, textInk, buttonGlyphStroke);
    line(x, y - arm, x, y + arm, textInk, buttonGlyphStroke);
    const float textLeft = start + buttonGlyph + buttonGlyphGap;
    label(title, button.get(), D2D1::RectF(textLeft, box.top, std::min(inner.right, textLeft + textWidth + 1), box.bottom), textInk);
}

D2D1_SIZE_F Canvas::measure(std::wstring_view value, IDWriteTextFormat* format) const {
    winrt::com_ptr<IDWriteTextLayout> layout;
    winrt::check_hresult(dwrite->CreateTextLayout(value.data(), static_cast<UINT32>(value.size()),
        format, 512, 64, layout.put()));
    DWRITE_TEXT_METRICS metrics{};
    winrt::check_hresult(layout->GetMetrics(&metrics));
    return {metrics.width, metrics.height};
}

void Canvas::tooltip(std::wstring_view value, D2D1_RECT_F anchor, D2D1_RECT_F bounds) {
    const auto size = measure(value, status.get());
    const auto tip = tooltipBounds(anchor, bounds, std::ceil(size.width) + 2 * tooltipPaddingX,
        std::ceil(size.height) + 2 * tooltipPaddingY);
    if (tip.right <= tip.left) return;
    fill(tip, 4, 0x2b2b2b, 1);
    brush->SetColor(D2D1::ColorF(0x404040));
    target->DrawRoundedRectangle(D2D1::RoundedRect(
        D2D1::RectF(tip.left + .5f, tip.top + .5f, tip.right - .5f, tip.bottom - .5f), 3.5f, 3.5f), brush.get(), 1);
    label(value, status.get(), D2D1::RectF(tip.left + tooltipPaddingX, tip.top + tooltipPaddingY,
        tip.right - tooltipPaddingX, tip.bottom - tooltipPaddingY), 0xd6d6d6);
}

bool TooltipTracker::dismiss() {
    if (at) KillTimer(window, timer);
    at = 0;
    current = -1;
    const bool changed = shown;
    shown = false;
    return changed;
}

bool TooltipTracker::track(int next) {
    if (current == next) return false;
    const bool changed = dismiss();
    if (next >= 0 && SetTimer(window, timer, tooltipDelay, nullptr)) {
        current = next;
        at = GetTickCount64() + tooltipDelay;
    }
    return changed;
}

bool TooltipTracker::due(ULONGLONG now) {
    if (!at || now < at) return false;
    KillTimer(window, timer);
    at = 0;
    shown = current >= 0;
    return shown;
}

}
