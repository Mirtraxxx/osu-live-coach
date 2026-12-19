#pragma once

#include "types.h"

#include <algorithm>
#include <cmath>
#include <span>
#include <vector>

namespace StudioReplayGeometry {

inline constexpr f32 APPROACH_EPSILON_MS = 1.f;
inline constexpr f32 POST_END_FADE_MS = 250.f;

[[nodiscard]] inline f32 safeApproachTime(f32 approachTimeMS) {
    return std::max(APPROACH_EPSILON_MS, approachTimeMS);
}

[[nodiscard]] inline bool visibleInFuture(f64 timeMS, f64 startTimeMS, f32 approachTimeMS) {
    return timeMS >= startTimeMS - (f64)safeApproachTime(approachTimeMS);
}

[[nodiscard]] inline f32 smoothStep(f32 value) {
    const f32 t = std::clamp(value, 0.f, 1.f);
    return t * t * (3.f - 2.f * t);
}

[[nodiscard]] inline f32 approachProgress(f64 timeMS, f64 startTimeMS, f32 approachTimeMS) {
    const f32 window = safeApproachTime(approachTimeMS);
    return (f32)std::clamp((timeMS - (startTimeMS - window)) / window, 0.0, 1.0);
}

[[nodiscard]] inline f32 objectAlpha(f64 timeMS, f64 startTimeMS, f64 endTimeMS, f32 approachTimeMS,
                                     f32 postEndFadeMS = POST_END_FADE_MS) {
    if(timeMS < startTimeMS) {
        if(!visibleInFuture(timeMS, startTimeMS, approachTimeMS)) return 0.f;
        return smoothStep(approachProgress(timeMS, startTimeMS, approachTimeMS));
    }
    if(timeMS <= endTimeMS) return 1.f;
    const f32 fadeTime = std::max(APPROACH_EPSILON_MS, postEndFadeMS);
    const f32 elapsed = (f32)((timeMS - endTimeMS) / fadeTime);
    return 1.f - smoothStep(elapsed);
}

template <typename Transform>
[[nodiscard]] inline std::vector<vec2> transformSliderPoints(std::span<const vec2> rawPoints, vec2 stackOffset,
                                                              Transform &&osuToPixels) {
    std::vector<vec2> transformed;
    transformed.reserve(rawPoints.size());
    for(const vec2 point : rawPoints) {
        transformed.push_back(osuToPixels(vec2{point.x - stackOffset.x, point.y - stackOffset.y}));
    }
    return transformed;
}

[[nodiscard]] inline i32 comboNumberAt(std::span<const i32> comboNumbers, size_t objectIndex) {
    return objectIndex < comboNumbers.size() ? comboNumbers[objectIndex] : 0;
}

struct SliderSpanProgress {
    f32 progress{0.f};
    i32 spanIndex{0};
    bool reversed{false};
};

[[nodiscard]] inline SliderSpanProgress sliderSpanProgress(f64 timeMS, f64 startTimeMS, f64 endTimeMS,
                                                            i32 spanCount) {
    const i32 spans = std::max(1, spanCount);
    if(timeMS <= startTimeMS) return {};

    const bool finalSpan = timeMS >= endTimeMS;
    if(finalSpan) {
        const i32 index = spans - 1;
        const bool reversed = (index & 1) != 0;
        return {reversed ? 0.f : 1.f, index, reversed};
    }

    const f64 duration = endTimeMS - startTimeMS;
    if(duration <= 0.0) return {};

    const f64 elapsedSpans = std::clamp((timeMS - startTimeMS) * (f64)spans / duration, 0.0, (f64)spans);
    const i32 index = std::min((i32)std::floor(elapsedSpans), spans - 1);
    const f32 withinSpan = (f32)(elapsedSpans - index);
    const bool reversed = (index & 1) != 0;
    return {reversed ? 1.f - withinSpan : withinSpan, index, reversed};
}

struct SliderSample {
    vec2 position{0.f, 0.f};
    vec2 direction{0.f, 0.f};
    f32 progress{0.f};
    i32 spanIndex{0};
    bool reversed{false};
};

[[nodiscard]] inline SliderSample samplePolyline(std::span<const vec2> points, f32 progress) {
    SliderSample result;
    result.progress = std::clamp(progress, 0.f, 1.f);
    if(points.empty()) return result;
    result.position = points.front();
    if(points.size() == 1) return result;

    f32 totalLength = 0.f;
    for(size_t i = 1; i < points.size(); ++i) {
        const f32 dx = points[i].x - points[i - 1].x;
        const f32 dy = points[i].y - points[i - 1].y;
        totalLength += std::sqrt(dx * dx + dy * dy);
    }
    if(totalLength <= 0.f) return result;

    f32 remaining = result.progress * totalLength;
    vec2 lastDirection{0.f, 0.f};
    for(size_t i = 0; i + 1 < points.size(); ++i) {
        const vec2 delta{points[i + 1].x - points[i].x, points[i + 1].y - points[i].y};
        const f32 length = std::sqrt(delta.x * delta.x + delta.y * delta.y);
        if(length <= 0.f) continue;
        const f32 inverseLength = 1.f / length;
        lastDirection = vec2{delta.x * inverseLength, delta.y * inverseLength};
        if(remaining <= length || i + 2 == points.size()) {
            const f32 local = std::clamp(remaining / length, 0.f, 1.f);
            result.position = vec2{points[i].x + delta.x * local, points[i].y + delta.y * local};
            result.direction = lastDirection;
            return result;
        }
        remaining -= length;
    }

    result.position = points.back();
    result.direction = lastDirection;
    return result;
}

[[nodiscard]] inline SliderSample sampleSlider(std::span<const vec2> points, f64 timeMS, f64 startTimeMS,
                                                f64 endTimeMS, i32 spanCount) {
    const SliderSpanProgress span = sliderSpanProgress(timeMS, startTimeMS, endTimeMS, spanCount);
    SliderSample sample = samplePolyline(points, span.progress);
    sample.spanIndex = span.spanIndex;
    sample.reversed = span.reversed;
    if(span.reversed) {
        sample.direction.x = -sample.direction.x;
        sample.direction.y = -sample.direction.y;
    }
    return sample;
}

}  // namespace StudioReplayGeometry
