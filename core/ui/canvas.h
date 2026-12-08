#pragma once
// Shared Direct2D/DirectWrite drawing primitives, ported from DarkScreen's paint code
// (desktop.cpp at e7dcc31). Geometry is in DIPs; the canvas scales by the window DPI.
#include <windows.h>
#include <d2d1.h>
#include <dwrite.h>
#include <string_view>
#include <winrt/base.h>

namespace ui {

// Placeholder palette: DarkScreen's dark theme with its teal accent, pending Shoji branding.
namespace ink {
inline constexpr UINT32 background = 0x12161c, card = 0x1b222c, cardEdge = 0x65758a, cardHot = 0x2c3742;
inline constexpr UINT32 heading = 0xf3f6fb, title = 0xf2f3f8, supporting = 0xbac8d8, secondary = 0xc4cddc;
inline constexpr UINT32 status = 0xc0c4d0, accent = 0x55d4bd, accentText = 0x80e7d4, focus = 0x91f1df;
inline constexpr UINT32 track = 0x394551, menu = 0x222d39, menuHot = 0x303e4c, idle = 0x737e8c;
// Card and menu edges: a faint stroke, not a frame.
inline constexpr float cardEdgeOpacity = .2f, menuEdgeOpacity = .3f;
}

inline constexpr float panelPadding = 24, cardPadding = 20, cardGap = 16, controlGap = 16, cardRadius = 8;
inline constexpr float buttonRadius = 4;
inline constexpr float actionHeight = 32, sliderInset = 8, choiceGap = 8;
inline constexpr UINT tooltipDelay = 500;
inline constexpr float tooltipGap = 8, tooltipPaddingX = 8, tooltipPaddingY = 4;

bool contains(const D2D1_RECT_F& box, D2D1_POINT_2F point);
UINT32 displayColor(COLORREF color);
D2D1_RECT_F centeredRow(float center, float width, float top, float height = actionHeight);
// Tooltip placement: centered below the anchor, shifted to stay inside `bounds`, flipped above
// when there is no room. Returns an empty rectangle when it cannot fit.
D2D1_RECT_F tooltipBounds(D2D1_RECT_F anchor, D2D1_RECT_F bounds, float width, float height);
// Dark title bar, rounded corners and, where available, the transient acrylic backdrop.
// Returns whether the backdrop is translucent.
bool applyBackdrop(HWND window);

class Canvas {
public:
    Canvas();
    // Starts a frame on `dc` covering `client` (pixels) at `dpi`.
    void begin(HDC dc, const RECT& client, float dpi, bool translucent = false);
    // Ends the frame. Returns false when the target was lost and the caller should redraw.
    bool end();

    void fill(D2D1_RECT_F box, float radius, UINT32 color, float opacity = 1.f);
    void outline(D2D1_RECT_F box, UINT32 color, float opacity, float radius = 8);
    void line(float x1, float y1, float x2, float y2, UINT32 color, float weight);
    void label(std::wstring_view text, IDWriteTextFormat* format, D2D1_RECT_F box, UINT32 color, float opacity = 1.f);
    void focusRing(D2D1_RECT_F box, UINT32 color = ink::focus);
    // Stroked and filled shapes for icons and glyphs.
    void stroke(D2D1_RECT_F box, float radius, UINT32 color, float weight);
    void ellipse(D2D1_POINT_2F center, float radius, UINT32 color, float weight);
    void disc(D2D1_POINT_2F center, float radius, UINT32 color);
    void pushClip(D2D1_RECT_F box, bool antialias = false);
    void popClip();
    // An extra text format in the canvas font family, vertically centered with ellipsis trimming.
    winrt::com_ptr<IDWriteTextFormat> makeFormat(float size, DWRITE_FONT_WEIGHT weight,
        DWRITE_TEXT_ALIGNMENT alignment = DWRITE_TEXT_ALIGNMENT_LEADING) const;
    void toggleSwitch(float x, float y, bool on, bool hot);
    // Text-and-chevron treatment shared by dropdowns and disclosures.
    void chevron(D2D1_RECT_F box, bool open, UINT32 color);
    // Slider track and knob in `box` (which includes sliderInset on both sides).
    // `filled` draws the accent fill and solid knob (Dimming); otherwise a hollow knob (Strength).
    void slider(D2D1_RECT_F box, int value, int maximum, bool on, bool hot, bool filled);
    void swatch(D2D1_POINT_2F center, UINT32 color, bool selected, bool hot);
    void customSwatch(D2D1_POINT_2F center, bool custom, COLORREF color, bool selected, bool hot);
    void powerButton(D2D1_RECT_F box, bool on, bool hot, bool pressed);
    // Flat text button: a tonal fill with no border, bevel or highlight. Hover is a step
    // brighter, pressed a step darker; `primary` uses the accent tone. Draw the focus ring
    // separately.
    void actionButton(D2D1_RECT_F box, std::wstring_view title, bool primary, bool active, bool hot, bool pressed);
    void tooltip(std::wstring_view text, D2D1_RECT_F anchor, D2D1_RECT_F bounds);
    // Width and height of `text` in `format`, in DIPs.
    D2D1_SIZE_F measure(std::wstring_view text, IDWriteTextFormat* format) const;

    winrt::com_ptr<IDWriteTextFormat> text, status, strong, button, heading;

private:
    winrt::com_ptr<ID2D1Factory> d2d;
    winrt::com_ptr<IDWriteFactory> dwrite;
    winrt::com_ptr<IDWriteFontCollection> fonts;
    const wchar_t* family{};
    winrt::com_ptr<ID2D1DCRenderTarget> target;
    winrt::com_ptr<ID2D1SolidColorBrush> brush;
};

// One shared tooltip with a cancellable delay. `item` is any small integer id; -1 is none.
class TooltipTracker {
public:
    TooltipTracker(HWND window, UINT_PTR timer) : window(window), timer(timer) {}
    // Returns true when the visible state changed and the window should redraw.
    bool track(int next);
    bool dismiss();
    // Call on the timer; returns true when the tooltip became visible.
    bool due(ULONGLONG now);
    int item() const { return current; }
    bool visible() const { return shown; }

private:
    HWND window;
    UINT_PTR timer;
    int current{-1};
    ULONGLONG at{};
    bool shown{};
};

}
