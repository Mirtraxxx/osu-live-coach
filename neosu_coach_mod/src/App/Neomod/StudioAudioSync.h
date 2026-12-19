#pragma once

#include "types.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace StudioAudioSync {

inline f32 computeStudioAudioRate(f32 playbackSpeed, f32 clockRate) {
    constexpr f32 MIN_RATE = 0.05f;
    constexpr f32 MAX_RATE = 50.0f;
    if(!std::isfinite(playbackSpeed) || !std::isfinite(clockRate) || playbackSpeed <= 0.f || clockRate <= 0.f) {
        return MIN_RATE;
    }

    const f64 rate = static_cast<f64>(playbackSpeed) * static_cast<f64>(clockRate);
    return static_cast<f32>(std::clamp(rate, static_cast<f64>(MIN_RATE), static_cast<f64>(MAX_RATE)));
}

inline i32 chartTimeToAudioPosMS(f64 chartTimeMS, i32 mapOffsetMS) {
    if(!std::isfinite(chartTimeMS)) return 0;

    const f64 minChartMS = static_cast<f64>(std::numeric_limits<i32>::min()) + mapOffsetMS - 1.0;
    const f64 maxChartMS = static_cast<f64>(std::numeric_limits<i32>::max()) + mapOffsetMS + 1.0;
    const auto chartMS = std::llround(std::clamp(chartTimeMS, minChartMS, maxChartMS));
    const auto audioMS = chartMS - static_cast<long long>(mapOffsetMS);
    return static_cast<i32>(std::clamp(audioMS, static_cast<long long>(std::numeric_limits<i32>::min()),
                                        static_cast<long long>(std::numeric_limits<i32>::max())));
}

inline bool shouldResyncStudioAudio(f64 chartTimeMS, f64 audioTimeMS, i32 mapOffsetMS, f64 thresholdMS = 60.0) {
    if(!std::isfinite(chartTimeMS) || !std::isfinite(audioTimeMS) || !std::isfinite(thresholdMS)) return true;
    return std::abs(chartTimeMS - (audioTimeMS + static_cast<f64>(mapOffsetMS))) > thresholdMS;
}

}  // namespace StudioAudioSync
