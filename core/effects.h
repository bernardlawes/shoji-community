#pragma once

#include <windows.h>
#include <algorithm>

inline constexpr COLORREF defaultTint = RGB(255, 191, 64);
inline constexpr int maxDim = 90;
inline constexpr int maxTint = 100;

struct Effects {
    bool invert{}, dim{}, tint{};
    int dimPercent{}, tintPercent{};
    COLORREF color{defaultTint};

    Effects effective() const {
        const int dimAmount = dim ? std::clamp(dimPercent, 0, maxDim) : 0;
        const int tintAmount = tint ? std::clamp(tintPercent, 0, maxTint) : 0;
        return {invert, dimAmount != 0, tintAmount != 0, dimAmount, tintAmount,
            tintAmount ? color & 0x00ffffff : defaultTint};
    }

    // These dispatch predicates use the canonical state returned by effective().
    bool anyActive() const { return invert || dim || tint; }
    bool inversionOnly() const { return invert && !dim && !tint; }

    bool operator==(const Effects&) const = default;
};
