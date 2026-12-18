#pragma once

#include "Color.h"
#include "Engine.h"
#include "Font.h"
#include "Graphics.h"
#include "Osu.h"
#include "ResourceManager.h"
#include "Themes/Lazer/LazerToolbar.h"
#include "Themes/Lazer/OsuColour.h"
#include "VertexArrayObject.h"

#include <algorithm>
#include <cstdio>
#include <string>
#include <string_view>

namespace Lazer::SongSelectStyle {

inline constexpr float FOOTER_HEIGHT = 50.0f;
inline constexpr float SHEAR_OFFSET = 12.0f;

inline Color topFilterBarBg() { return rgba(0x1C212A, 0.92f); }
inline Color titleWedgeBg() { return rgba(0x1C212A, 0.90f); }
inline Color detailsWedgeBg() { return rgba(0x242A36, 0.92f); }
inline Color footerBg() { return rgb(0x222026); }
inline Color dividerColor() { return rgba(0xFFFFFF, 0.08f); }

inline Color carouselCardBg(bool hovered, bool selected) {
    if(selected) return rgb(0x382848);
    if(hovered) return rgb(0x2E3748);
    return rgb(0x232936);
}

inline Color scoreCardBg(bool hovered) { return hovered ? rgb(0x2A3242) : rgb(0x202633); }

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

inline void drawShearedParallelogram(float x, float y, float w, float h, float shear, Color color) {
    auto vao = VertexArrayObject::temp(DrawPrimitive::TRIANGLES);
    const vec2 tl{x + shear, y};
    const vec2 tr{x + w + shear, y};
    const vec2 br{x + w, y + h};
    const vec2 bl{x, y + h};

    vao->addVertex(tl.x, tl.y, 0.0f);
    vao->addColor(color);
    vao->addVertex(tr.x, tr.y, 0.0f);
    vao->addColor(color);
    vao->addVertex(br.x, br.y, 0.0f);
    vao->addColor(color);

    vao->addVertex(tl.x, tl.y, 0.0f);
    vao->addColor(color);
    vao->addVertex(br.x, br.y, 0.0f);
    vao->addColor(color);
    vao->addVertex(bl.x, bl.y, 0.0f);
    vao->addColor(color);

    g->drawVAO(vao.get());
}

inline void drawTopFilterBar(float screenWidth, float barHeight) {
    const float y = LazerToolbar::HEIGHT;
    g->setColor(topFilterBarBg());
    g->fillRectf(0.0f, y, screenWidth, barHeight);
    g->setColor(dividerColor());
    g->fillRectf(0.0f, y + barHeight - 1.0f, screenWidth, 1.0f);
}

inline void drawStatBar(McFont* font, std::string_view label, float value, float maxValue, float x, float y, float w,
                        Color barColor) {
    const float labelW = 28.0f;
    const float valW = 36.0f;
    const float barX = x + labelW;
    const float barW = std::max(20.0f, w - labelW - valW);
    const float barH = 5.0f;
    const float barY = y + 6.0f;
    const float pct = std::clamp(value / std::max(0.01f, maxValue), 0.0f, 1.0f);

    drawScaledText(font, label, x, y, 0.72f, rgb(0xB8C2D4));

    g->setColor(rgba(0xFFFFFF, 0.12f));
    g->fillRectf(barX, barY, barW, barH);
    g->setColor(barColor);
    g->fillRectf(barX, barY, barW * pct, barH);

    char buf[16];
    std::snprintf(buf, sizeof(buf), "%.1f", value);
    drawScaledText(font, buf, barX + barW + 6.0f, y, 0.72f, rgb(0xE8EEF8));
}

inline void drawTitleWedge(McFont* font, std::string_view title, std::string_view artist, std::string_view creator,
                           double stars, float cs, float ar, float od, float hp, float x, float y, float w, float h) {
    // Main sheared wedge background
    drawShearedParallelogram(x - 16.0f, y, w + 16.0f, h * 0.56f, -SHEAR_OFFSET, titleWedgeBg());
    // Details area below
    drawShearedParallelogram(x - 16.0f, y + h * 0.56f + 4.0f, w + 6.0f, h * 0.44f - 4.0f, -SHEAR_OFFSET,
                             detailsWedgeBg());

    // Star rating badge pill
    const Color starColor = Lazer::OsuColour::ForStarDifficulty(stars);
    const float pillX = x + 10.0f;
    const float pillY = y + 8.0f;
    const float pillW = 62.0f;
    const float pillH = 20.0f;
    drawShearedParallelogram(pillX, pillY, pillW, pillH, 5.0f, starColor);

    char starBuf[24];
    std::snprintf(starBuf, sizeof(starBuf), "%.2f *", stars);
    drawScaledText(font, starBuf, pillX + 10.0f, pillY + 2.0f, 0.75f, rgb(0x141820));

    // Title & Artist
    drawScaledText(font, title, pillX + pillW + 12.0f, y + 6.0f, 1.0f, rgb(0xFFFFFF));
    std::string sub = std::string(artist);
    if(!creator.empty()) {
        sub += " // mapped by ";
        sub += creator;
    }
    drawScaledText(font, sub, pillX, y + 32.0f, 0.78f, rgb(0xB8C2D4));

    // CS / AR / OD / HP bars
    const float statsY = y + h * 0.56f + 10.0f;
    const float colW = (w - 36.0f) * 0.5f;
    drawStatBar(font, "CS", cs, 10.0f, x + 10.0f, statsY, colW, rgb(0x66CCFF));
    drawStatBar(font, "AR", ar, 10.0f, x + 20.0f + colW, statsY, colW, rgb(0xFF66AB));
    drawStatBar(font, "OD", od, 10.0f, x + 10.0f, statsY + 18.0f, colW, rgb(0x88B300));
    drawStatBar(font, "HP", hp, 10.0f, x + 20.0f + colW, statsY + 18.0f, colW, rgb(0xFFCC22));
}

inline void drawCarouselCard(float x, float y, float w, float h, bool hovered, bool selected, double stars,
                             bool isDifficulty) {
    const Color bg = carouselCardBg(hovered, selected);
    const Color accent = stars > 0.0 ? Lazer::OsuColour::ForStarDifficulty(stars) : rgb(0x66CCFF);

    g->setColor(bg);
    g->fillRectf(x, y, w, h);

    // Left accent stripe
    g->setColor(accent);
    g->fillRectf(x, y, isDifficulty ? 5.0f : 4.0f, h);

    if(selected) {
        g->setColor(rgb(0xFF66AB));
        g->fillRectf(x, y, w, 2.0f);
        g->fillRectf(x, y + h - 2.0f, w, 2.0f);
    } else {
        g->setColor(dividerColor());
        g->fillRectf(x, y + h - 1.0f, w, 1.0f);
    }
}

inline Color gradeColor(std::string_view grade) {
    if(grade == "SS" || grade == "XH" || grade == "X") return rgb(0xFFDD55);
    if(grade == "S" || grade == "SH") return rgb(0xFFAA22);
    if(grade == "A") return rgb(0x88B300);
    if(grade == "B") return rgb(0x66CCFF);
    if(grade == "C") return rgb(0xAA66FF);
    return rgb(0xFF5555);
}

inline void drawScoreCard(McFont* font, float x, float y, float w, float h, bool hovered, std::string_view grade) {
    g->setColor(scoreCardBg(hovered));
    g->fillRectf(x, y, w, h);

    g->setColor(dividerColor());
    g->fillRectf(x, y + h - 1.0f, w, 1.0f);

    if(!grade.empty()) {
        const Color gc = gradeColor(grade);
        const float badgeW = 32.0f;
        const float badgeH = std::max(18.0f, h - 10.0f);
        drawShearedParallelogram(x + 8.0f, y + (h - badgeH) * 0.5f, badgeW, badgeH, 4.0f, gc);
        drawScaledText(font, grade, x + 15.0f, y + (h - badgeH) * 0.5f + 2.0f, 0.78f, rgb(0x141820));
    }
}

inline void drawFooterBar(float screenWidth, float screenHeight) {
    const float y = screenHeight - FOOTER_HEIGHT;
    g->setColor(footerBg());
    g->fillRectf(0.0f, y, screenWidth, FOOTER_HEIGHT);
    g->setColor(rgba(0xFFFFFF, 0.10f));
    g->fillRectf(0.0f, y, screenWidth, 1.0f);
}

inline void drawFooterButton(McFont* font, std::string_view label, float x, float y, float w, float h, Color accent,
                             bool hovered) {
    const Color fill = hovered ? Color(accent).setA(1.0f) : Color(accent).setA(0.85f);
    drawShearedParallelogram(x, y + 4.0f, w, h - 8.0f, 8.0f, fill);
    drawScaledText(font, label, x + 16.0f, y + (h - font->getHeight() * 0.85f) * 0.5f, 0.85f, rgb(0xFFFFFF));
}

}  // namespace Lazer::SongSelectStyle
