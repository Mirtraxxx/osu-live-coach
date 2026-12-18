#pragma once

#include "Color.h"

namespace Lazer {

enum class OverlayColourScheme {
    Red,
    Pink,
    Orange,
    Green,
    Purple,
    Blue,
    Plum,
    Aquamarine,
};

class OverlayColourProvider {
   public:
    explicit OverlayColourProvider(OverlayColourScheme scheme = OverlayColourScheme::Pink);

    Color Colour0() const;
    Color Colour1() const;
    Color Colour2() const;
    Color Colour3() const;
    Color Colour4() const;

    Color Content1() const;
    Color Content2() const;

    Color Light1() const;
    Color Light2() const;
    Color Light3() const;
    Color Light4() const;

    Color Dark1() const;
    Color Dark2() const;
    Color Dark3() const;
    Color Dark4() const;
    Color Dark5() const;
    Color Dark6() const;

    Color Background1() const;
    Color Background2() const;
    Color Background3() const;
    Color Background4() const;
    Color Background5() const;
    Color Background6() const;

    Color Foreground1() const;

    static int getHue(OverlayColourScheme scheme);

   private:
    Color fromHSL(float saturation, float lightness) const;
    int hue{333};
};

}  // namespace Lazer
