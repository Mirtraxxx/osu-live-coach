#pragma once

#include "Color.h"
#include "Engine.h"
#include "Font.h"
#include "Graphics.h"
#include "Themes/Lazer/LazerToolbar.h"
#include "VertexArrayObject.h"

#include <algorithm>
#include <cstdio>
#include <string_view>

namespace Lazer::ModSelectStyle {

inline constexpr float HEADER_HEIGHT = 76.0f;

inline Color overlayBg() { return rgba(0x1B1822, 0.96f); }
inline Color headerBg() { return rgb(0x221E2B); }
inline Color customisationCardBg() { return rgb(0x24202D); }
inline Color dividerColor() { return rgba(0xFFFFFF, 0.08f); }

inline Color categoryColor(int colIndex) {
    switch(colIndex) {
        case 0:
            return rgb(0x88B300);  // Difficulty Reduction
        case 1:
            return rgb(0xFF6666);  // Difficulty Increase
        case 2:
            return rgb(0x66CCFF);  // Automation
        default:
            return rgb(0xAA66FF);  // Conversion / Fun
    }
}

inline std::string_view categoryTitle(int colIndex) {
    switch(colIndex) {
        case 0:
            return "Difficulty Reduction";
        case 1:
            return "Difficulty Increase";
        case 2:
            return "Automation";
        default:
            return "Conversion";
    }
}

inline void drawScaledText(McFont* font, std::string_view text, float x, float y, float scale, Color color) {
    if(font == nullptr || text.empty()) return;
    g->setColor(color);
    g->pushTransform();
    {
        g->scale(scale, scale);
        g->translate(x, y + font->getHeight() * scale);
        g->drawString(font, text);
    }
    g->popTransform();
}

inline void drawOverlayBackdrop(float screenWidth, float screenHeight, float anim) {
    const float top = LazerToolbar::HEIGHT;
    g->setColor(Color(overlayBg()).setA(anim));
    g->fillRectf(0.0f, top, screenWidth, screenHeight - top);
}

inline void drawHeader(McFont* font, float screenWidth, float multiplier, float anim) {
    const float y = LazerToolbar::HEIGHT;
    g->setColor(Color(headerBg()).setA(anim));
    g->fillRectf(0.0f, y, screenWidth, HEADER_HEIGHT);
    g->setColor(Color(dividerColor()).setA(0.08f * anim));
    g->fillRectf(0.0f, y + HEADER_HEIGHT - 1.0f, screenWidth, 1.0f);

    drawScaledText(font, "Mod Select", 28.0f, y + 12.0f, 1.35f, rgba(0xFFFFFF, anim));
    drawScaledText(font, "Mods provide different ways to enjoy gameplay.", 28.0f, y + 44.0f, 0.85f,
                   rgba(0xB8B0C8, anim));

    // Score multiplier pill
    char multBuf[32];
    std::snprintf(multBuf, sizeof(multBuf), "%.2fx", multiplier);
    const Color multColor = multiplier > 1.01f ? rgb(0xFF66AB) : (multiplier < 0.99f ? rgb(0x66CCFF) : rgb(0x888496));
    const float pillW = 92.0f;
    const float pillH = 30.0f;
    const float pillX = screenWidth - pillW - 28.0f;
    const float pillY = y + (HEADER_HEIGHT - pillH) * 0.5f;

    g->setColor(Color(multColor).setA(0.22f * anim));
    g->fillRectf(pillX, pillY, pillW, pillH);
    g->setColor(Color(multColor).setA(anim));
    g->fillRectf(pillX, pillY, 4.0f, pillH);
    drawScaledText(font, multBuf, pillX + 18.0f, pillY + 6.0f, 0.95f, Color(multColor).setA(anim));
}

inline void drawCategoryColumnBackdrop(McFont* font, int colIndex, float x, float y, float w, float h, float anim) {
    const Color cat = categoryColor(colIndex);
    g->setColor(Color(cat).setA(0.08f * anim));
    g->fillRectf(Graphics::FillRectOptions{.x = x, .y = y, .width = w, .height = h,
                                          .cornerRadius = std::min(6.f, w * .10f)});
    g->setColor(Color(cat).setA(0.85f * anim));
    g->fillRectf(x, y, w, 3.0f);
    const auto title = categoryTitle(colIndex);
    if(font == nullptr || w <= 16.f) return;
    const float scale = std::min(.82f, (w - 16.f) / std::max(1.f, font->getStringWidth(title)));
    drawScaledText(font, title, x + 8.f, y + 8.f, scale, Color(cat).setA(anim));
}

inline void drawCustomisationPanel(McFont* font, float x, float y, float w, float h, float anim) {
    if(w <= 0.f || h <= 0.f) return;
    g->setColor(Color(customisationCardBg()).setA(0.95f * anim));
    g->fillRectf(Graphics::FillRectOptions{.x = x, .y = y, .width = w, .height = h,
                                          .cornerRadius = std::min(8.f, w * .10f)});
    g->setColor(rgba(0xFF66AB, 0.85f * anim));
    g->fillRectf(x, y + 7.f, std::min(4.f, w * .08f), std::max(0.f, h - 14.f));
    constexpr std::string_view title = "Mod Customisation";
    if(font == nullptr || w <= 28.f) return;
    const float scale = std::min(.95f, (w - 28.f) / std::max(1.f, font->getStringWidth(title)));
    drawScaledText(font, title, x + 14.f, y + 10.f, scale, rgba(0xFFFFFF, anim));
}

}  // namespace Lazer::ModSelectStyle
