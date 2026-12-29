#pragma once

#include "Color.h"

namespace Lazer {

class OsuColour {
   public:
    static constexpr Color Gray(float brightness) {
        const u8 v = static_cast<u8>(brightness * 255.0f + 0.5f);
        return rgb(v, v, v);
    }

    static constexpr Color Gray(u8 amt) { return rgb(amt, amt, amt); }

    static Color ForStarDifficulty(double starDifficulty);

    // Brand & Accent
    static inline constexpr Color PinkLighter = rgb(255, 211, 232);
    static inline constexpr Color PinkLight = rgb(255, 134, 190);
    static inline constexpr Color Pink = rgb(255, 102, 171);
    static inline constexpr Color PinkDark = rgb(204, 82, 137);
    static inline constexpr Color PinkDarker = rgb(127, 51, 86);
    static inline constexpr Color Carmine = rgb(0xFF, 0x05, 0x42);

    static inline constexpr Color PurpleLighter = rgb(238, 211, 255);
    static inline constexpr Color PurpleLight = rgb(196, 134, 255);
    static inline constexpr Color Purple = rgb(136, 102, 204);
    static inline constexpr Color PurpleDark = rgb(109, 82, 163);
    static inline constexpr Color PurpleDarker = rgb(68, 51, 102);

    static inline constexpr Color BlueLighter = rgb(221, 255, 255);
    static inline constexpr Color BlueLight = rgb(170, 238, 255);
    static inline constexpr Color Blue = rgb(102, 204, 255);
    static inline constexpr Color BlueDark = rgb(68, 170, 221);
    static inline constexpr Color BlueDarker = rgb(34, 102, 136);

    static inline constexpr Color GreenLighter = rgb(238, 255, 204);
    static inline constexpr Color GreenLight = rgb(179, 217, 68);
    static inline constexpr Color Green = rgb(136, 179, 0);
    static inline constexpr Color GreenDark = rgb(102, 136, 0);
    static inline constexpr Color GreenDarker = rgb(68, 85, 0);

    static inline constexpr Color YellowLighter = rgb(255, 255, 204);
    static inline constexpr Color YellowLight = rgb(255, 238, 102);
    static inline constexpr Color Yellow = rgb(255, 204, 34);
    static inline constexpr Color YellowDark = rgb(221, 170, 0);
    static inline constexpr Color YellowDarker = rgb(136, 102, 0);

    static inline constexpr Color RedLighter = rgb(255, 237, 237);
    static inline constexpr Color RedLight = rgb(255, 130, 130);
    static inline constexpr Color Red = rgb(237, 17, 33);
    static inline constexpr Color RedDark = rgb(186, 0, 17);
    static inline constexpr Color RedDarker = rgb(127, 0, 11);

    static inline constexpr Color Gray0 = rgb(0x00, 0x00, 0x00);
    static inline constexpr Color Gray1 = rgb(0x11, 0x11, 0x11);
    static inline constexpr Color Gray2 = rgb(0x22, 0x22, 0x22);
    static inline constexpr Color Gray3 = rgb(0x33, 0x33, 0x33);
    static inline constexpr Color Gray4 = rgb(0x44, 0x44, 0x44);
    static inline constexpr Color Gray5 = rgb(0x55, 0x55, 0x55);
    static inline constexpr Color Gray6 = rgb(0x66, 0x66, 0x66);
    static inline constexpr Color Gray7 = rgb(0x77, 0x77, 0x77);
    static inline constexpr Color Gray8 = rgb(0x88, 0x88, 0x88);
    static inline constexpr Color Gray9 = rgb(0x99, 0x99, 0x99);
    static inline constexpr Color GrayA = rgb(0xAA, 0xAA, 0xAA);
    static inline constexpr Color GrayB = rgb(0xBB, 0xBB, 0xBB);
    static inline constexpr Color GrayC = rgb(0xCC, 0xCC, 0xCC);
    static inline constexpr Color GrayD = rgb(0xDD, 0xDD, 0xDD);
    static inline constexpr Color GrayE = rgb(0xEE, 0xEE, 0xEE);
    static inline constexpr Color GrayF = rgb(0xFF, 0xFF, 0xFF);
};

}  // namespace Lazer
