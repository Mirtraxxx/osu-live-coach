#include "Themes/Lazer/OverlayColourProvider.h"

#include <algorithm>
#include <cmath>

namespace Lazer {

OverlayColourProvider::OverlayColourProvider(OverlayColourScheme scheme) : hue(getHue(scheme)) {}

int OverlayColourProvider::getHue(OverlayColourScheme scheme) {
    switch(scheme) {
        case OverlayColourScheme::Red: return 0;
        case OverlayColourScheme::Pink: return 333;
        case OverlayColourScheme::Orange: return 25;
        case OverlayColourScheme::Green: return 125;
        case OverlayColourScheme::Purple: return 255;
        case OverlayColourScheme::Blue: return 200;
        case OverlayColourScheme::Plum: return 320;
        case OverlayColourScheme::Aquamarine: return 165;
    }
    return 333;
}

Color OverlayColourProvider::fromHSL(float saturation, float lightness) const {
    const float h = static_cast<float>(this->hue) / 360.0f;
    const float s = std::clamp(saturation, 0.0f, 1.0f);
    const float l = std::clamp(lightness, 0.0f, 1.0f);

    if(s <= 0.0001f) {
        const u8 v = static_cast<u8>(l * 255.0f + 0.5f);
        return rgb(v, v, v);
    }

    auto hue2rgb = [](float p, float q, float t) {
        if(t < 0.0f) t += 1.0f;
        if(t > 1.0f) t -= 1.0f;
        if(t < 1.0f / 6.0f) return p + (q - p) * 6.0f * t;
        if(t < 1.0f / 2.0f) return q;
        if(t < 2.0f / 3.0f) return p + (q - p) * (2.0f / 3.0f - t) * 6.0f;
        return p;
    };

    const float q = l < 0.5f ? l * (1.0f + s) : l + s - l * s;
    const float p = 2.0f * l - q;
    const u8 r = static_cast<u8>(hue2rgb(p, q, h + 1.0f / 3.0f) * 255.0f + 0.5f);
    const u8 g = static_cast<u8>(hue2rgb(p, q, h) * 255.0f + 0.5f);
    const u8 b = static_cast<u8>(hue2rgb(p, q, h - 1.0f / 3.0f) * 255.0f + 0.5f);
    return rgb(r, g, b);
}

Color OverlayColourProvider::Colour0() const { return fromHSL(1.0f, 0.8f); }
Color OverlayColourProvider::Colour1() const { return fromHSL(1.0f, 0.7f); }
Color OverlayColourProvider::Colour2() const { return fromHSL(0.8f, 0.6f); }
Color OverlayColourProvider::Colour3() const { return fromHSL(0.6f, 0.5f); }
Color OverlayColourProvider::Colour4() const { return fromHSL(0.4f, 0.3f); }

Color OverlayColourProvider::Content1() const { return fromHSL(0.4f, 1.0f); }
Color OverlayColourProvider::Content2() const { return fromHSL(0.4f, 0.9f); }

Color OverlayColourProvider::Light1() const { return fromHSL(0.4f, 0.8f); }
Color OverlayColourProvider::Light2() const { return fromHSL(0.4f, 0.75f); }
Color OverlayColourProvider::Light3() const { return fromHSL(0.4f, 0.7f); }
Color OverlayColourProvider::Light4() const { return fromHSL(0.4f, 0.5f); }

Color OverlayColourProvider::Dark1() const { return fromHSL(0.2f, 0.35f); }
Color OverlayColourProvider::Dark2() const { return fromHSL(0.2f, 0.3f); }
Color OverlayColourProvider::Dark3() const { return fromHSL(0.2f, 0.25f); }
Color OverlayColourProvider::Dark4() const { return fromHSL(0.2f, 0.2f); }
Color OverlayColourProvider::Dark5() const { return fromHSL(0.2f, 0.15f); }
Color OverlayColourProvider::Dark6() const { return fromHSL(0.2f, 0.1f); }

Color OverlayColourProvider::Background1() const { return fromHSL(0.1f, 0.4f); }
Color OverlayColourProvider::Background2() const { return fromHSL(0.1f, 0.3f); }
Color OverlayColourProvider::Background3() const { return fromHSL(0.1f, 0.25f); }
Color OverlayColourProvider::Background4() const { return fromHSL(0.1f, 0.2f); }
Color OverlayColourProvider::Background5() const { return fromHSL(0.1f, 0.15f); }
Color OverlayColourProvider::Background6() const { return fromHSL(0.1f, 0.1f); }

Color OverlayColourProvider::Foreground1() const { return fromHSL(0.1f, 0.6f); }

}  // namespace Lazer
