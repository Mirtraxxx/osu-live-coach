#pragma once
// Geometry and value maths of the lazer mod selection screen. No engine globals, so it can be tested alone.

#include "Color.h"
#include "Rect.h"
#include "types.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>
#include <optional>
#include <span>

namespace Lazer::ModSelectMath {

// ---- speed ring: 270 degrees, angles in radians clockwise from the top (the gap is at the bottom)

inline constexpr f32 RING_MIN_SPEED = .5f;
inline constexpr f32 RING_MAX_SPEED = 2.5f;
inline constexpr f32 RING_SWEEP = 1.5f * std::numbers::pi_v<f32>;

// speeds outside of the ring pin the knob to an end
[[nodiscard]] inline f32 speedToAngle(f32 speed) {
    const f32 t = (std::clamp(speed, RING_MIN_SPEED, RING_MAX_SPEED) - RING_MIN_SPEED) /
                  (RING_MAX_SPEED - RING_MIN_SPEED);
    return (t - .5f) * RING_SWEEP;
}

// previous: the speed of the drag so far, so that crossing the gap stays at the end it came from.
// Leave it out for the press that starts a drag.
[[nodiscard]] inline f32 angleToSpeed(f32 angle, std::optional<f32> previous = std::nullopt) {
    const f32 a = std::remainder(angle, 2.f * std::numbers::pi_v<f32>);
    const bool gap = std::abs(a) > RING_SWEEP * .5f;
    f32 speed = RING_MIN_SPEED + (std::clamp(a / RING_SWEEP, -.5f, .5f) + .5f) * (RING_MAX_SPEED - RING_MIN_SPEED);
    if(previous) {
        const f32 last = std::clamp(*previous, RING_MIN_SPEED, RING_MAX_SPEED);
        const f32 half = (RING_MAX_SPEED - RING_MIN_SPEED) * .5f;
        if(gap || std::abs(speed - last) > half) {
            speed = last >= RING_MIN_SPEED + half ? RING_MAX_SPEED : RING_MIN_SPEED;
        }
    }
    return speed;
}

// steps of 0.01, catching a saved preset that is close
[[nodiscard]] inline f32 snapSpeed(f32 speed, std::span<const f32> presets) {
    f32 best = std::round(speed * 100.f) / 100.f;
    f32 distance = .012f;
    for(const f32 preset : presets) {
        if(std::abs(preset - speed) < distance) {
            distance = std::abs(preset - speed);
            best = preset;
        }
    }
    return best;
}

[[nodiscard]] inline Color speedColour(f32 speed) {
    struct Stop {
        f32 at;
        std::array<f32, 3> c;
    };
    static constexpr std::array<Stop, 9> STOPS{{
        {.5f, {66, 112, 236}},
        {.75f, {66, 144, 251}},
        {1.f, {79, 192, 255}},
        {1.15f, {124, 255, 79}},
        {1.25f, {246, 240, 92}},
        {1.4f, {255, 128, 104}},
        {1.6f, {255, 78, 111}},
        {2.f, {198, 69, 184}},
        {2.5f, {140, 80, 220}},
    }};
    size_t i = 1;
    while(i < STOPS.size() - 1 && speed > STOPS[i].at) ++i;
    const Stop &a = STOPS[i - 1], &b = STOPS[i];
    const f32 t = std::clamp((speed - a.at) / (b.at - a.at), 0.f, 1.f);
    const auto channel = [&](int k) { return static_cast<u8>(std::lerp(a.c[k], b.c[k], t) + .5f); };
    return rgb(channel(0), channel(1), channel(2));
}

// ---- the beat pulse: the played part of the ring leaves it, once a beat

inline constexpr f32 WAVE_SCALE = 1.11f;
inline constexpr f32 WAVE_OPACITY = .55f;

struct Wave {
    f32 scale, opacity;
};

// phase: 0 on the beat, up to 1 at the next
[[nodiscard]] inline Wave beatWave(f32 phase) {
    const f32 left = 1.f - std::clamp(phase, 0.f, 1.f);
    const f32 out = 1.f - left * left;  // eases out
    return {std::lerp(1.f, WAVE_SCALE, out), WAVE_OPACITY * (1.f - out)};
}

// ---- stat boxes: dragging up raises the value, 20 design pixels are 1.0

inline constexpr f32 DRAG_PIXELS_PER_UNIT = 20.f;
inline constexpr f32 STAT_MAX = 12.5f;

[[nodiscard]] inline f32 dragValue(f32 start, f32 designPixelsUp, bool fine) {
    const f32 steps = fine ? 100.f : 10.f;
    return std::clamp(std::round((start + designPixelsUp / DRAG_PIXELS_PER_UNIT) * steps) / steps, 0.f, STAT_MAX);
}

// ---- layout, in screen pixels. Sizes are of the 1280x720 design.

inline constexpr f32 SHEAR = .2f;  // the top is this much of the height further right than the bottom
inline constexpr f32 TOOLBAR_HEIGHT = 40.f;

inline constexpr size_t ROWS = 3;
inline constexpr size_t STATS = 6;  // BPM, length, CS, AR, OD, HP
inline constexpr size_t MAX_CHIPS = 12;

// Sheared shapes are given as the box before shearing about its centre, like a CSS skew.
// With gridOnly (a room which only lets mods be chosen) the stats, slab and ring are empty.
struct Layout {
    f32 unit;  // screen pixels per design pixel
    f32 width, height;
    bool gridOnly;

    vec2 title;                    // top left
    std::array<McRect, ROWS> rows;  // start off screen on the left
    McRect statRow;
    std::array<McRect, STATS> stats;
    McRect slab;
    vec2 ringCenter;
    f32 ringRadius;  // of the middle of the track
    f32 ringStroke, knobRadius, labelRadius;

    f32 chipAxis;    // x the chips are centred on
    McRect plus;     // does not move with the number of chips

    McRect footerBar, back, reset, experimental, done;
};

[[nodiscard]] inline Layout computeLayout(f32 sw, f32 sh, f32 uiScale, bool gridOnly) {
    Layout l{};
    const f32 area = std::max(1.f, sh - TOOLBAR_HEIGHT);
    const f32 u = std::min(sw / 1280.f, area / 692.f) * std::min(1.f, uiScale);
    l.unit = u;
    l.width = sw;
    l.height = sh;
    l.gridOnly = gridOnly;

    // spare height centres the block; the design has a toolbar of 28
    const f32 top = TOOLBAR_HEIGHT + std::max(0.f, area - 692.f * u) * .5f;
    const auto y = [&](f32 design) { return top + (design - 28.f) * u; };
    const auto right = [&](f32 design) { return sw - (1280.f - design) * u; };  // hugging the right edge

    l.title = {40.f * u, y(44.f)};

    // rows end 12 before the slab, along the same slant
    const auto row = [&](f32 rowY, f32 h) {
        const f32 end = 690.f - 12.f - SHEAR * (rowY + h * .5f - 357.f);
        return McRect{-60.f * u, y(rowY), (end + 60.f) * u, h * u};
    };
    l.rows = {row(108.f, 126.f), row(244.f, 126.f), row(380.f, 126.f)};

    const f32 footerY = sh - 54.f * u;
    l.footerBar = {0.f, sh - 36.f * u, sw, 36.f * u};
    l.back = {18.f * u, sh - 54.f * u, 214.f * u, 46.f * u};
    l.reset = {262.f * u, footerY, 128.f * u, 54.f * u};
    l.experimental = {396.f * u, footerY, 128.f * u, 54.f * u};
    l.done = {right(1092.f), footerY, 170.f * u, 46.f * u};

    if(gridOnly) return l;

    l.statRow = row(516.f, 90.f);
    for(size_t i = 0; i < STATS; ++i) {
        l.stats[i] = {(44.f + 97.f * (f32)i) * u, y(531.f), 88.f * u, 60.f * u};
    }
    l.slab = {right(690.f), y(108.f), 526.f * u, 498.f * u};
    l.ringCenter = {right(940.f), y(348.f)};
    l.ringRadius = 180.f * u;
    l.ringStroke = 26.f * u;
    l.knobRadius = 21.f * u;
    l.labelRadius = 146.f * u;
    l.chipAxis = l.ringCenter.x;
    l.plus = {right(1138.f), y(526.f), 30.f * u, 36.f * u};
    return l;
}

// The mod buttons of a row: a hexagon of 88x65 centred at the top, the name below.
[[nodiscard]] inline McRect modCell(const Layout &l, size_t row, size_t index) {
    return {(34.f + 108.f * (f32)index) * l.unit, l.rows[row].getY() + 27.f * l.unit, 100.f * l.unit, 86.f * l.unit};
}

struct ChipLayout {
    std::array<McRect, MAX_CHIPS> chips;
    size_t count;
    f32 textSize;
    bool suffix;  // whether the "x" fits
};

// centred on the ring, shrinking so that they never reach the "+"
[[nodiscard]] inline ChipLayout layoutChips(const Layout &l, size_t count) {
    ChipLayout out{};
    out.count = std::min(count, MAX_CHIPS);
    if(out.count == 0 || l.gridOnly) {
        out.count = 0;
        return out;
    }
    const f32 u = l.unit, n = (f32)out.count;
    const f32 gap = (out.count > 8 ? 3.f : 6.f) * u;
    const f32 half = l.plus.getX() - 6.f * u - l.chipAxis;
    const f32 w = std::min(52.f * u, (2.f * half - gap * (n - 1.f)) / n);
    f32 x = l.chipAxis - (w * n + gap * (n - 1.f)) * .5f;
    for(size_t i = 0; i < out.count; ++i, x += w + gap) {
        out.chips[i] = {x, l.plus.getY(), w, l.plus.getHeight()};
    }
    out.textSize = (out.count > 8 ? 12.f : 15.f) * u;
    out.suffix = w >= 38.f * u;
    return out;
}

}  // namespace Lazer::ModSelectMath
