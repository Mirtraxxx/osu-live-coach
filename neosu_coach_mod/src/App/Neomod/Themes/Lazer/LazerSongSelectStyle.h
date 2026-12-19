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
#include <fmt/format.h>
#include <cstdio>
#include <string>
#include <string_view>

namespace Lazer::SongSelectStyle {

inline constexpr float FOOTER_HEIGHT = 68.0f;
inline constexpr float SHEAR_OFFSET = 12.0f;

inline Color topFilterBarBg() { return rgb(0x1C212A); }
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
    drawShearedParallelogram(screenWidth * .52f, y, screenWidth * .48f, barHeight, barHeight * .16f,
                             rgba(0x1C2428, .92f));
}

// All cells use a shared vertical centre and stay within their allocated column.
inline void drawCell(McFont* font, std::string_view text, float x, float cy, float width, float height,
                     Color color, bool right = false) {
    if(!font || text.empty() || width <= 0.f || height <= 0.f || font->getHeight() <= 0) return;
    float scale = height / font->getHeight();
    const float natural = font->getStringWidth(text);
    if(natural <= 0.f) return;
    scale = std::max(scale * .80f, std::min(scale, width / natural));
    std::string shortened;
    if(natural * scale > width) {
        shortened = font->ellipsize(std::string(text), width / scale);
        text = shortened;
    }
    if(right) x += width - font->getStringWidth(text) * scale;
    drawScaledText(font, text, x, cy - font->getHeight() * scale * .5f, scale, color);
}

inline void drawTitleWedge(McFont* font, std::string_view title, std::string_view artist, std::string_view creator,
                           std::string_view difficulty, double stars, float cs, float ar, float od, float hp,
                           float x, float y, float w, float h, std::string_view timing,
                           int circles, int sliders, int spinners) {
    auto *bold = osu->getSongBrowserFontBold();
    const float pad = .026f * w;
    const float shear = h * .18f;
    const Color accent = Lazer::OsuColour::ForStarDifficulty(stars);
    drawShearedParallelogram(x - shear, y, w + shear, h, shear, rgba(0x202629, .86f));
    drawShearedParallelogram(x - shear, y + h*.57f, w + shear, h*.43f, shear*.43f, rgba(0x1C2022, .88f));
    const float left = x + pad, available = w - 2*pad - shear;
    drawCell(bold, title, left, y+h*.145f, available, h*.118f, Colors::WHITE);
    drawCell(font, artist, left, y+h*.29f, available, h*.068f, rgb(0xE5EDF0));
    drawCell(font, timing, left, y+h*.455f, available, h*.063f, rgb(0xC3D6DC));
    const float badge = std::min(available*.21f, h*.31f);
    g->setColor(accent);
    g->fillRectf(Graphics::FillRectOptions{.x=left, .y=y+h*.61f, .width=badge, .height=h*.104f, .cornerRadius=h*.052f});
    drawCell(bold, fmt::format("* {:.2f}", stars), left+badge*.12f, y+h*.662f, badge*.8f, h*.056f, rgb(0x161920));
    drawCell(font, fmt::format("{}   mapped by {}", difficulty, creator), left+badge+pad*.5f, y+h*.662f,
             available-badge-pad*.5f, h*.063f, Colors::WHITE);
    const float col = available / 7.25f;
    const auto stat = [&](int index, const char *label, float value, float fraction) {
        const float sx = left + col*(index + (index >= 3 ? .25f : 0.f));
        g->setColor(rgb(0x101516));
        g->fillRectf(sx, y+h*.765f, col*.9f, 2.f);
        g->setColor(accent);
        g->fillRectf(sx, y+h*.765f, col*.9f*std::clamp(fraction,0.f,1.f), 2.f);
        drawCell(font, label, sx, y+h*.831f, col*.94f, h*.048f, rgb(0xCBDCDF));
        drawCell(font, fmt::format("{:.4g}", value), sx, y+h*.913f, col*.94f, h*.056f, Colors::WHITE);
    };
    const float objects = std::max(1, circles + sliders + spinners);
    stat(0, "Circles", circles, circles/objects);
    stat(1, "Sliders", sliders, sliders/objects);
    stat(2, "Spinners", spinners, spinners/objects);
    stat(3, "Circle Size", cs, cs/10.f);
    stat(4, "Approach Rate", ar, ar/10.f);
    stat(5, "Accuracy", od, od/10.f);
    stat(6, "HP Drain", hp, hp/10.f);
}

inline void drawCarouselCard(float x, float y, float w, float h, bool hovered, bool selected, double stars,
                             bool isDifficulty) {
    const Color accent = Lazer::OsuColour::ForStarDifficulty(stars);
    g->setColor(isDifficulty ? (selected ? rgb(0x56506B) : rgb(0x34303E)) : rgba(0x0E121A, hovered ? .33f : .55f));
    g->fillRectf(Graphics::FillRectOptions{.x=x, .y=y+1, .width=w, .height=h-2, .cornerRadius=h*.11f});
    if(selected || isDifficulty) {
        g->setColor(isDifficulty ? accent : Colors::WHITE);
        g->fillRectf(x, y+2, selected ? 10.f : 4.f, h-4);
        if(selected) {
            g->fillRectf(x+4, y+1, w-4, 2.f);
            g->fillRectf(x+4, y+h-3, w-4, 2.f);
        }
    }
}

inline void drawMapText(vec2 pos, vec2 size, std::string_view title, std::string_view artist,
                        std::string_view difficulty, std::string_view creator, float stars, bool nested) {
    const float h = size.y, x = pos.x + .32f*h;
    const float w = std::min(size.x, osu->getVirtScreenWidth()-pos.x) - .65f*h;
    auto *bold = osu->getSongBrowserFontBold();
    auto *body = osu->getSongBrowserFont();
    drawCell(bold, nested ? difficulty : title, x, pos.y+h*.25f, w, h*.215f, Colors::WHITE);
    if(!nested) drawCell(body, artist, x, pos.y+h*.53f, w, h*.16f, Colors::WHITE);
    const float cy = pos.y + h*(nested ? .65f : .8f);
    if(stars > 0.f) {
        g->setColor(Lazer::OsuColour::ForStarDifficulty(stars));
        g->fillRectf(Graphics::FillRectOptions{.x=x, .y=cy-h*.106f, .width=h*.82f, .height=h*.212f, .cornerRadius=h*.1f});
        drawCell(bold, fmt::format("* {:.2f}",stars), x+h*.07f, cy, h*.7f, h*.13f, rgb(0x131820));
    }
    drawCell(body, nested ? fmt::format("mapped by {}",creator) : std::string(difficulty),
             x+h*.91f, cy, w-h*.91f, h*.14f, rgb(0xE1DBEB));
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
    const bool back = label == "Back";
    const Color fill = back ? (hovered ? rgb(0xFA58B9) : rgb(0xDB309B)) : (hovered ? rgb(0x53646B) : rgb(0x364349));
    drawShearedParallelogram(x, y + 4.0f, w, h - 8.0f, 8.0f, fill);
    const float scale = std::min(h*.24f / font->getHeight(), (w-10.f)/std::max(1.f,font->getStringWidth(label)));
    drawScaledText(font, label, x+4.f+(w-font->getStringWidth(label)*scale)*.5f,
                   y+(h-font->getHeight()*scale)*.5f, scale, Colors::WHITE);
    if(!back) drawShearedParallelogram(x, y+h-7.f, w, 3.f, 1.f, accent);
}

}  // namespace Lazer::SongSelectStyle
