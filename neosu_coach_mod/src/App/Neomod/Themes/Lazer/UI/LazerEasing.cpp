// Ported from ppy/osu-framework (Copyright (c) ppy Pty Ltd, MIT licence).
// Copyright (c) 2026, WH, All rights reserved.
#include "LazerEasing.h"

#include <cmath>

namespace Lazer::UI {
namespace {
constexpr double elasticConst = 2.0 * 3.141592653589793238462643383279502884 / 0.3;
constexpr double elasticConst2 = 0.3 / 4.0;
constexpr double backConst = 1.70158;
constexpr double backConst2 = backConst * 1.525;
constexpr double bounceConst = 1.0 / 2.75;
const double expoOffset = std::pow(2.0, -10.0);
const double elasticOffsetFull = std::pow(2.0, -11.0);
const double elasticOffsetHalf = std::pow(2.0, -10.0) * std::sin((0.5 - elasticConst2) * elasticConst);
const double elasticOffsetQuarter = std::pow(2.0, -10.0) * std::sin((0.25 - elasticConst2) * elasticConst);
const double inOutElasticOffset = std::pow(2.0, -10.0) *
                                  std::sin((1.0 - elasticConst2 * 1.5) * elasticConst / 1.5);
}  // namespace

double applyLazerEasing(LazerEasing easing, double time) noexcept {
    switch(easing) {
        default: return time;

        case LazerEasing::In:
        case LazerEasing::InQuad: return time * time;

        case LazerEasing::Out:
        case LazerEasing::OutQuad: return time * (2.0 - time);

        case LazerEasing::InOutQuad:
            if(time < 0.5) return time * time * 2.0;
            --time;
            return time * time * -2.0 + 1.0;

        case LazerEasing::InCubic: return time * time * time;

        case LazerEasing::OutCubic:
            --time;
            return time * time * time + 1.0;

        case LazerEasing::InOutCubic:
            if(time < 0.5) return time * time * time * 4.0;
            --time;
            return time * time * time * 4.0 + 1.0;

        case LazerEasing::InQuart: return time * time * time * time;

        case LazerEasing::OutQuart:
            --time;
            return 1.0 - time * time * time * time;

        case LazerEasing::InOutQuart:
            if(time < 0.5) return time * time * time * time * 8.0;
            --time;
            return time * time * time * time * -8.0 + 1.0;

        case LazerEasing::InQuint: return time * time * time * time * time;

        case LazerEasing::OutQuint:
            --time;
            return time * time * time * time * time + 1.0;

        case LazerEasing::InOutQuint:
            if(time < 0.5) return time * time * time * time * time * 16.0;
            --time;
            return time * time * time * time * time * 16.0 + 1.0;

        case LazerEasing::InSine: return 1.0 - std::cos(time * 3.141592653589793238462643383279502884 * 0.5);
        case LazerEasing::OutSine: return std::sin(time * 3.141592653589793238462643383279502884 * 0.5);
        case LazerEasing::InOutSine:
            return 0.5 - 0.5 * std::cos(3.141592653589793238462643383279502884 * time);

        case LazerEasing::InExpo:
            return std::pow(2.0, 10.0 * (time - 1.0)) + expoOffset * (time - 1.0);
        case LazerEasing::OutExpo:
            return -std::pow(2.0, -10.0 * time) + 1.0 + expoOffset * time;
        case LazerEasing::InOutExpo:
            if(time < 0.5)
                return 0.5 * (std::pow(2.0, 20.0 * time - 10.0) + expoOffset * (2.0 * time - 1.0));
            return 1.0 - 0.5 * (std::pow(2.0, -20.0 * time + 10.0) + expoOffset * (-2.0 * time + 1.0));

        case LazerEasing::InCirc: return 1.0 - std::sqrt(1.0 - time * time);
        case LazerEasing::OutCirc:
            --time;
            return std::sqrt(1.0 - time * time);
        case LazerEasing::InOutCirc:
            time *= 2.0;
            if(time < 1.0) return 0.5 - 0.5 * std::sqrt(1.0 - time * time);
            time -= 2.0;
            return 0.5 * std::sqrt(1.0 - time * time) + 0.5;

        case LazerEasing::InElastic:
            return -std::pow(2.0, -10.0 + 10.0 * time) * std::sin((1.0 - elasticConst2 - time) * elasticConst) +
                   elasticOffsetFull * (1.0 - time);
        case LazerEasing::OutElastic:
            return std::pow(2.0, -10.0 * time) * std::sin((time - elasticConst2) * elasticConst) + 1.0 -
                   elasticOffsetFull * time;
        case LazerEasing::OutElasticHalf:
            return std::pow(2.0, -10.0 * time) * std::sin((0.5 * time - elasticConst2) * elasticConst) + 1.0 -
                   elasticOffsetHalf * time;
        case LazerEasing::OutElasticQuarter:
            return std::pow(2.0, -10.0 * time) * std::sin((0.25 * time - elasticConst2) * elasticConst) + 1.0 -
                   elasticOffsetQuarter * time;
        case LazerEasing::InOutElastic:
            time *= 2.0;
            if(time < 1.0) {
                return -0.5 * (std::pow(2.0, -10.0 + 10.0 * time) *
                                   std::sin((1.0 - elasticConst2 * 1.5 - time) * elasticConst / 1.5) -
                               inOutElasticOffset * (1.0 - time));
            }
            --time;
            return 0.5 * (std::pow(2.0, -10.0 * time) *
                              std::sin((time - elasticConst2 * 1.5) * elasticConst / 1.5) -
                          inOutElasticOffset * time) +
                   1.0;

        case LazerEasing::InBack:
            return time * time * ((backConst + 1.0) * time - backConst);
        case LazerEasing::OutBack:
            --time;
            return time * time * ((backConst + 1.0) * time + backConst) + 1.0;
        case LazerEasing::InOutBack:
            time *= 2.0;
            if(time < 1.0) return 0.5 * time * time * ((backConst2 + 1.0) * time - backConst2);
            time -= 2.0;
            return 0.5 * (time * time * ((backConst2 + 1.0) * time + backConst2) + 2.0);

        case LazerEasing::InBounce:
            time = 1.0 - time;
            if(time < bounceConst) return 1.0 - 7.5625 * time * time;
            if(time < 2.0 * bounceConst) {
                time -= 1.5 * bounceConst;
                return 1.0 - (7.5625 * time * time + 0.75);
            }
            if(time < 2.5 * bounceConst) {
                time -= 2.25 * bounceConst;
                return 1.0 - (7.5625 * time * time + 0.9375);
            }
            time -= 2.625 * bounceConst;
            return 1.0 - (7.5625 * time * time + 0.984375);

        case LazerEasing::OutBounce:
            if(time < bounceConst) return 7.5625 * time * time;
            if(time < 2.0 * bounceConst) {
                time -= 1.5 * bounceConst;
                return 7.5625 * time * time + 0.75;
            }
            if(time < 2.5 * bounceConst) {
                time -= 2.25 * bounceConst;
                return 7.5625 * time * time + 0.9375;
            }
            time -= 2.625 * bounceConst;
            return 7.5625 * time * time + 0.984375;

        case LazerEasing::InOutBounce:
            if(time < 0.5) return 0.5 - 0.5 * applyLazerEasing(LazerEasing::OutBounce, 1.0 - time * 2.0);
            return applyLazerEasing(LazerEasing::OutBounce, (time - 0.5) * 2.0) * 0.5 + 0.5;

        case LazerEasing::OutPow10:
            --time;
            return time * std::pow(time, 10.0) + 1.0;
    }
}

}  // namespace Lazer::UI
