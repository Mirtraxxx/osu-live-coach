// Ported from ppy/osu-framework (Copyright (c) ppy Pty Ltd, MIT licence).
// Copyright (c) 2026, WH, All rights reserved.
#pragma once

#include <cstdint>

namespace Lazer::UI {

// Order mirrors osu-framework/osu.Framework/Graphics/Easing.cs:11-46.
enum class LazerEasing : std::uint8_t {
    None,
    Out,
    In,
    InQuad,
    OutQuad,
    InOutQuad,
    InCubic,
    OutCubic,
    InOutCubic,
    InQuart,
    OutQuart,
    InOutQuart,
    InQuint,
    OutQuint,
    InOutQuint,
    InSine,
    OutSine,
    InOutSine,
    InExpo,
    OutExpo,
    InOutExpo,
    InCirc,
    OutCirc,
    InOutCirc,
    InElastic,
    OutElastic,
    OutElasticHalf,
    OutElasticQuarter,
    InOutElastic,
    InBack,
    OutBack,
    InOutBack,
    InBounce,
    OutBounce,
    InOutBounce,
    OutPow10,
};

// Formulas and branch order mirror osu-framework/osu.Framework/Graphics/Transforms/DefaultEasingFunction.cs:12-185.
// Inputs and intermediate values stay double precision, and easing output is intentionally not clamped.
[[nodiscard]] double applyLazerEasing(LazerEasing easing, double time) noexcept;

}  // namespace Lazer::UI
