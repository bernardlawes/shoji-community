#include "view.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace community {
using namespace ui;

namespace {
D2D1_RECT_F row(float left, float right, float top, float height = actionHeight) {
    return D2D1::RectF(left, top, right, top + height);
}
}

ViewLayout View::layout(float width) const {
    ViewLayout boxes;
    const float left = panelPadding, right = width - panelPadding;
    const float innerLeft = left + cardPadding, innerRight = right - cardPadding;
    boxes.heading = D2D1::RectF(left, 12, right, 52);
    boxes.state = D2D1::RectF(right - 106, 12, right - 48, 52);
    boxes.controls[power] = D2D1::RectF(right - 38, 13, right, 51);

    float y = 68;
    boxes.monitorCard = D2D1::RectF(left, y, right, y + 64);
    boxes.controls[monitorSelect] = row(innerRight - 250, innerRight, y + 16);
    y = boxes.monitorCard.bottom + cardGap;

    boxes.controls[invertEffect] = row(innerLeft, innerRight, y + cardPadding);
    boxes.invertCard = D2D1::RectF(left, y, right, boxes.controls[invertEffect].bottom + cardPadding);
    y = boxes.invertCard.bottom + cardGap;

    boxes.controls[dimEffect] = row(innerLeft, innerRight, y + cardPadding);
    boxes.controls[dimSlider] = row(innerLeft, innerRight - 48, boxes.controls[dimEffect].bottom + controlGap);
    boxes.dimCard = D2D1::RectF(left, y, right, boxes.controls[dimSlider].bottom + cardPadding);
    y = boxes.dimCard.bottom + cardGap;

    // Color Tint follows the approved reference: header, color row with swatches, strength.
    constexpr float tintPadding = 14;
    boxes.controls[tintEffect] = row(innerLeft, innerRight, y + tintPadding, 38);
    float inner = boxes.controls[tintEffect].bottom + 6 + controlGap;
    boxes.tintPalette = D2D1::RectF(innerLeft, inner, innerRight - 180, inner + 36);
    for (int swatch = 0; swatch <= static_cast<int>(presets.size()); ++swatch) {
        const float x = innerRight - (5 - swatch) * 36;
        boxes.controls[amber + swatch] = D2D1::RectF(x, inner, x + 36, inner + 36);
    }
    inner += 36 + controlGap;
    boxes.tintHeading = D2D1::RectF(innerLeft, inner, innerRight, inner + 23);
    inner += 23;
    boxes.controls[tintSlider] = D2D1::RectF(innerLeft - sliderInset, inner, innerRight + sliderInset, inner + 30);
    boxes.tintCard = D2D1::RectF(left, y, right, inner + 30 + tintPadding);

    boxes.status = D2D1::RectF(left, boxes.tintCard.bottom + 8, right, boxes.tintCard.bottom + 32);
    boxes.contentHeight = boxes.status.bottom + 8;

    if (menuOpen) {
        const auto trigger = boxes.controls[monitorSelect];
        const int items = 1 + static_cast<int>(std::min<size_t>(monitors.size(), maxListedMonitors));
        boxes.menu = D2D1::RectF(trigger.left, trigger.bottom + 4, trigger.right,
            trigger.bottom + 4 + 8 + actionHeight * items);
        for (int index = 0; index < items; ++index)
            boxes.controls[monitorAll + index] = row(trigger.left + 4, trigger.right - 4,
                boxes.menu.top + 4 + actionHeight * index);
    }
    return boxes;
}

bool View::available(Control control) const {
    if (control <= none || control >= controlCount) return false;
    if (control == monitorAll) return menuOpen;
    if (control > monitorAll && control < invertEffect)
        return menuOpen && control - monitorFirst < static_cast<int>(std::min<size_t>(monitors.size(), maxListedMonitors));
    return true;
}

Control View::hit(const ViewLayout& boxes, D2D1_POINT_2F point) const {
    if (menuOpen && contains(boxes.menu, point)) {
        for (int control = monitorAll; control < invertEffect; ++control)
            if (available(Control(control)) && contains(boxes.controls[control], point)) return Control(control);
        return none;
    }
    for (int control = power; control < controlCount; ++control) {
        if (control >= monitorAll && control < invertEffect) continue;
        if (contains(boxes.controls[control], point)) return Control(control);
    }
    return none;
}

std::wstring_view View::tooltipText(Control control) const {
    if (!available(control)) return {};
    if (control == power) return settings.enabled ? L"Disable effects" : L"Enable effects";
    if (isPreset(control)) return presets[control - amber].name;
    if (control == customColor) return L"Choose custom color";
    return {};
}

int View::selectedMonitor() const {
    const int index = matchMonitor(monitors, settings.monitor);
    return index >= 0 ? index : primaryMonitor(monitors);
}

std::wstring View::monitorLabel(int index) const {
    if (index < 0 || index >= static_cast<int>(monitors.size())) return L"No monitor";
    const auto& bounds = monitors[size_t(index)].bounds;
    wchar_t text[64]{};
    std::swprintf(text, std::size(text), L"%d · %ld × %ld%ls", index + 1, bounds.right - bounds.left,
        bounds.bottom - bounds.top, monitors[size_t(index)].primary ? L" · primary" : L"");
    return text;
}

std::wstring View::selectionLabel() const {
    return settings.allMonitors ? L"All monitors" : monitorLabel(selectedMonitor());
}

const wchar_t* View::colorName() const {
    if (!customTint)
        for (const auto& preset : presets)
            if (preset.color == settings.effects.color) return preset.name;
    return L"Custom";
}

int View::sliderValue(Control control) const {
    return control == dimSlider ? settings.effects.dimPercent : settings.effects.tintPercent;
}

int View::sliderMax(Control control) const {
    return control == dimSlider ? maxDim : maxTint;
}

unsigned View::closeMenu() {
    if (!menuOpen) return unchanged;
    menuOpen = false;
    if (focused >= monitorAll && focused < invertEffect) focused = monitorSelect;
    return repaint;
}

unsigned View::activate(Control control) {
    if (!available(control)) return unchanged;
    auto& effects = settings.effects;
    switch (control) {
    case power: settings.enabled = !settings.enabled; return repaint | effectsChanged;
    case monitorSelect:
        if (menuOpen) return closeMenu();
        menuOpen = true;
        focused = settings.allMonitors ? monitorAll : Control(monitorFirst + std::max(0, selectedMonitor()));
        return repaint;
    case monitorAll:
        closeMenu();
        focused = monitorSelect;
        if (settings.allMonitors) return repaint;
        settings.allMonitors = true;
        return repaint | selectionChanged;
    case invertEffect: effects.invert = !effects.invert; return repaint | effectsChanged;
    case dimEffect: effects.dim = !effects.dim; return repaint | effectsChanged;
    case tintEffect: effects.tint = !effects.tint; return repaint | effectsChanged;
    case customColor: return pickColor;
    case dimSlider: case tintSlider: return unchanged;
    default: break;
    }
    if (isPreset(control)) {
        const auto color = presets[control - amber].color;
        if (effects.color == color && !customTint) return repaint;
        effects.color = color;
        customTint = false;
        return repaint | effectsChanged;
    }
    // A monitor in the open menu.
    const auto& monitor = monitors[size_t(control - monitorFirst)];
    closeMenu();
    focused = monitorSelect;
    const auto identity = identityOf(monitor);
    if (!settings.allMonitors && settings.monitor.deviceName == identity.deviceName &&
        EqualRect(&settings.monitor.bounds, &identity.bounds)) return repaint;
    settings.allMonitors = false;
    settings.monitor = identity;
    return repaint | selectionChanged;
}

unsigned View::chooseCustom(COLORREF color) {
    customTint = true;
    settings.effects.color = color & 0x00ffffff;
    return repaint | effectsChanged;
}

unsigned View::setSlider(Control control, int value) {
    value = std::clamp(value, 0, sliderMax(control));
    auto& current = control == dimSlider ? settings.effects.dimPercent : settings.effects.tintPercent;
    if (current == value) return unchanged;
    current = value;
    return repaint | effectsChanged;
}

unsigned View::dragSlider(const ViewLayout& boxes, Control control, float x) {
    const auto box = boxes.controls[control];
    const float fraction = std::clamp((x - box.left - sliderInset) /
        (box.right - box.left - 2 * sliderInset), 0.f, 1.f);
    return setSlider(control, static_cast<int>(std::lround(fraction * sliderMax(control))));
}

unsigned View::keyDown(WPARAM key, bool shift) {
    keyboardFocus = true;
    if (menuOpen) {
        const int last = monitorFirst + static_cast<int>(std::min<size_t>(monitors.size(), maxListedMonitors)) - 1;
        switch (key) {
        case VK_UP: focused = Control(std::max(int(monitorAll), focused - 1)); return repaint;
        case VK_DOWN: focused = Control(std::min(last, focused + 1)); return repaint;
        case VK_HOME: focused = monitorAll; return repaint;
        case VK_END: focused = Control(last); return repaint;
        case VK_ESCAPE: return closeMenu();
        case VK_TAB: closeMenu(); break;
        case VK_RETURN: case VK_SPACE: return activate(focused);
        }
    } else if (focused == monitorSelect && (key == VK_UP || key == VK_DOWN)) {
        return activate(monitorSelect);
    }
    if (isPreset(focused) && (key == VK_LEFT || key == VK_UP || key == VK_RIGHT || key == VK_DOWN)) {
        const int count = static_cast<int>(presets.size());
        const int step = key == VK_LEFT || key == VK_UP ? -1 : 1;
        focused = Control(amber + (focused - amber + step + count) % count);
        return activate(focused) | repaint;
    }
    if (isSlider(focused)) {
        switch (key) {
        case VK_LEFT: case VK_DOWN: return setSlider(focused, sliderValue(focused) - 1) | repaint;
        case VK_RIGHT: case VK_UP: return setSlider(focused, sliderValue(focused) + 1) | repaint;
        case VK_HOME: return setSlider(focused, 0) | repaint;
        case VK_END: return setSlider(focused, sliderMax(focused)) | repaint;
        }
    }
    switch (key) {
    case VK_RETURN: case VK_SPACE: return activate(focused) | repaint;
    case VK_TAB: {
        // Presets form one radio group: Tab stops only on the selected one.
        const auto match = std::find_if(presets.begin(), presets.end(),
            [&](const auto& preset) { return !customTint && preset.color == settings.effects.color; });
        const auto radioStop = match == presets.end() ? amber : Control(amber + (match - presets.begin()));
        const int direction = shift ? -1 : 1;
        do {
            focused = Control((focused + direction + controlCount) % controlCount);
        } while (!available(focused) || (isPreset(focused) && focused != radioStop));
        return repaint;
    }
    }
    return repaint;
}

void View::paint(Canvas& canvas, const ViewLayout& boxes, int tooltipItem, D2D1_RECT_F tooltipArea) const {
    const auto& effects = settings.effects;
    const auto focusRing = [&](Control control, UINT32 color = ink::focus) {
        if (keyboardFocus && hasFocus && focused == control && available(control))
            canvas.focusRing(boxes.controls[control], color);
    };
    const auto card = [&](D2D1_RECT_F box) {
        canvas.fill(box, cardRadius, ink::card, 1);
        canvas.outline(D2D1::RectF(box.left + .5f, box.top + .5f, box.right - .5f, box.bottom - .5f),
            ink::cardEdge, ink::cardEdgeOpacity, cardRadius);
    };
    const auto switchRow = [&](Control control, std::wstring_view title, bool on) {
        const auto box = boxes.controls[control];
        const float y = (box.top + box.bottom) / 2;
        const bool hot = hovered == control;
        if (hot) canvas.fill(box, 8, ink::cardHot, pressed == control ? .95f : .65f);
        canvas.toggleSwitch(box.right - 24, y, on, hot);
        canvas.label(title, canvas.strong.get(), D2D1::RectF(box.left + 5, box.top, box.right - 57, box.bottom), ink::title);
        focusRing(control);
    };

    // Header: product name, overlay state and the power toggle.
    canvas.label(L"Shoji", canvas.heading.get(),
        D2D1::RectF(boxes.heading.left, boxes.heading.top, boxes.state.left - 20, boxes.heading.bottom), ink::heading);
    const auto stateBox = boxes.state;
    const float stateY = (stateBox.top + stateBox.bottom) / 2;
    canvas.fill(D2D1::RectF(stateBox.left, stateY - 3.5f, stateBox.left + 7, stateY + 3.5f), 3.5f,
        activeTargets ? ink::accent : ink::idle, 1);
    canvas.label(!settings.enabled ? L"Inactive" : activeTargets ? L"Active" : L"Idle", canvas.status.get(),
        D2D1::RectF(stateBox.left + 13, stateBox.top, stateBox.right, stateBox.bottom), ink::secondary);
    canvas.powerButton(boxes.controls[power], settings.enabled, hovered == power, pressed == power);
    focusRing(power, ink::secondary);

    // Monitor selection: a dropdown, since there are usually three or more choices.
    card(boxes.monitorCard);
    const auto trigger = boxes.controls[monitorSelect];
    canvas.label(L"Monitor", canvas.strong.get(), D2D1::RectF(boxes.monitorCard.left + cardPadding + 5,
        trigger.top, trigger.left - choiceGap, trigger.bottom), ink::title);
    {
        const bool hot = hovered == monitorSelect || pressed == monitorSelect;
        const UINT32 color = hot ? ink::focus : 0xbdcbdc;
        canvas.text->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_TRAILING);
        canvas.label(selectionLabel(), canvas.text.get(),
            D2D1::RectF(trigger.left, trigger.top, trigger.right - 28, trigger.bottom), color);
        canvas.text->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
        canvas.chevron(trigger, menuOpen, color);
        focusRing(monitorSelect);
    }

    card(boxes.invertCard);
    switchRow(invertEffect, L"RGB inversion", effects.invert);

    card(boxes.dimCard);
    switchRow(dimEffect, L"Dimming", effects.dim);
    {
        const auto box = boxes.controls[dimSlider];
        const bool hot = hovered == dimSlider || pressed == dimSlider;
        canvas.slider(box, effects.dimPercent, maxDim, effects.dim, hot, true);
        focusRing(dimSlider, ink::secondary);
        canvas.label(std::to_wstring(effects.dimPercent) + L"%", canvas.button.get(),
            D2D1::RectF(box.right, box.top, box.right + 48, box.bottom), effects.dim ? ink::accentText : ink::supporting);
    }

    card(boxes.tintCard);
    {
        const auto tint = boxes.controls[tintEffect];
        canvas.toggleSwitch(tint.right - 24, (tint.top + tint.bottom) / 2, effects.tint, hovered == tintEffect);
        canvas.label(L"Color Tint", canvas.strong.get(), D2D1::RectF(tint.left, tint.top, tint.right - 57, tint.top + 20), ink::title);
        canvas.label(L"Overlay a color on the screen", canvas.status.get(),
            D2D1::RectF(tint.left, tint.top + 19, tint.right - 57, tint.bottom), ink::supporting);
        focusRing(tintEffect);
        const auto palette = boxes.tintPalette;
        const float y = (palette.top + palette.bottom) / 2;
        canvas.line(palette.left, palette.top - controlGap, boxes.tintHeading.right, palette.top - controlGap, ink::track, 1);
        canvas.label(L"Color", canvas.text.get(), palette, ink::supporting);
        const bool custom = customTint || std::none_of(presets.begin(), presets.end(),
            [&](const auto& preset) { return preset.color == effects.color; });
        wchar_t customLabel[24]{};
        std::swprintf(customLabel, std::size(customLabel), L"Custom #%06X", displayColor(effects.color));
        canvas.label(custom ? std::wstring_view(customLabel) : std::wstring_view(colorName()), canvas.strong.get(),
            D2D1::RectF(palette.left + 43, palette.top, palette.right, palette.bottom), ink::title);
        for (int index = 0; index <= static_cast<int>(presets.size()); ++index) {
            const auto control = Control(amber + index);
            const auto box = boxes.controls[control];
            const auto center = D2D1::Point2F((box.left + box.right) / 2, y);
            if (control == customColor)
                canvas.customSwatch(center, custom, effects.color, custom, hovered == control);
            else
                canvas.swatch(center, displayColor(presets[index].color),
                    !custom && effects.color == presets[index].color, hovered == control);
            focusRing(control, ink::secondary);
        }
        const auto heading = boxes.tintHeading;
        canvas.label(L"Strength", canvas.text.get(), heading, ink::supporting);
        canvas.strong->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_TRAILING);
        canvas.label(std::to_wstring(effects.tintPercent) + L"%", canvas.strong.get(), heading,
            effects.tint ? ink::title : ink::supporting);
        canvas.strong->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
        canvas.slider(boxes.controls[tintSlider], effects.tintPercent, maxTint, effects.tint,
            hovered == tintSlider || pressed == tintSlider, false);
        focusRing(tintSlider, ink::secondary);
    }

    if (!status.empty()) canvas.label(status, canvas.status.get(), boxes.status, ink::status);

    if (menuOpen) {
        canvas.fill(boxes.menu, 8, ink::menu, 1);
        canvas.outline(boxes.menu, ink::cardEdge, ink::menuEdgeOpacity);
        const int selected = settings.allMonitors ? monitorAll : monitorFirst + selectedMonitor();
        for (int control = monitorAll; control < invertEffect; ++control) {
            if (!available(Control(control))) continue;
            const auto box = boxes.controls[control];
            if (hovered == control || (keyboardFocus && focused == control)) canvas.fill(box, 6, ink::menuHot, 1);
            canvas.label(control == monitorAll ? std::wstring(L"All monitors") : monitorLabel(control - monitorFirst),
                canvas.status.get(), D2D1::RectF(box.left + 8, box.top, box.right - 8, box.bottom),
                control == selected ? ink::focus : 0xe9edf4);
        }
    }

    const auto tip = tooltipText(Control(tooltipItem));
    if (!tip.empty()) {
        const auto anchor = boxes.controls[tooltipItem];
        const auto center = D2D1::Point2F((anchor.left + anchor.right) / 2, (anchor.top + anchor.bottom) / 2);
        if (hit(boxes, center) == tooltipItem) canvas.tooltip(tip, anchor, tooltipArea);
    }
}

}
