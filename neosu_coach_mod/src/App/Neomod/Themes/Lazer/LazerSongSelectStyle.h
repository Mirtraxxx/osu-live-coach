#pragma once

#include "Color.h"
#include "Engine.h"
#include "Font.h"
#include "Graphics.h"
#include "Shader.h"
#include "Matrices.h"
#include "Osu.h"
#include "Image.h"
#include "ResourceManager.h"
#include "Themes/Lazer/LazerToolbar.h"
#include "Themes/Lazer/OsuColour.h"
#include "VertexArrayObject.h"
#include "Icons.h"
#include "Themes/Lazer/OverlayColourProvider.h"
#include "UniString.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <fmt/format.h>
#include <cstdio>
#include <string>
#include <string_view>

namespace Lazer::SongSelectStyle {

// ScreenFooter.cs: HEIGHT 50; ScreenFooterButton 116x75; ScreenBackButton width 240; spacing 7; edge margin 12.
inline constexpr float FOOTER_HEIGHT = 50.0f;
inline constexpr float FOOTER_BUTTON_WIDTH = 116.0f;
inline constexpr float FOOTER_BUTTON_HEIGHT = 75.0f;
inline constexpr float FOOTER_BACK_WIDTH = 240.0f;
inline constexpr float FOOTER_SPACING = 7.0f;
inline constexpr float SCREEN_EDGE_MARGIN = 12.0f;
inline constexpr float SHEAR_X = 0.2f;  // OsuGame.SHEAR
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

inline Color scoreCardBg(bool hovered) { return hovered ? rgba(0x21232E, .90f) : rgba(0x16171F, .84f); }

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

    if(shear != 0.f && h > 0.f) {
        const float aa = 1.25f * std::hypot(h, shear) / h;
        const Color clear = rgba(color.r, color.g, color.b, 0.f);
        const auto fringe = [&](vec2 a, vec2 b, float dx) {
            const vec2 offset{dx, 0.f};
            const auto vertex = [&](vec2 p, Color c) {
                vao->addVertex(p.x, p.y, 0.f);
                vao->addColor(c);
            };
            vertex(a, color); vertex(b, color); vertex(b + offset, clear);
            vertex(a, color); vertex(b + offset, clear); vertex(a + offset, clear);
        };
        fringe(tl, bl, -aa);
        fringe(tr, br, aa);
    }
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
    const float fontH = font->getHeight();
    float scale = height / fontH;

    // Fixed-size direct-mapped cache for short strings (zero heap allocs, exact byte verification):
    // avoids scanning UTF-8 + glyph metrics twice (getStringWidth + getStringInkBounds) every frame.
    struct CellMetricsSlot {
        const McFont *font{nullptr};
        float fontH{0.f};
        u8 len{0};
        bool hasInk{false};
        float width{0.f};
        float inkMid{0.f};
        char chars[64]{};
    };
    static std::array<CellMetricsSlot, 256> s_metricsCache{};
    const auto lookupMetrics = [&](std::string_view sv, float &outW, float &outInkMid, bool &outHasInk) {
        if(sv.size() <= 64) {
            size_t h = reinterpret_cast<uintptr_t>(font) * 11400714819323198485ULL;
            for(unsigned char ch : sv) h = (h ^ ch) * 1099511628211ULL;
            CellMetricsSlot &slot = s_metricsCache[h & 255u];
            if(slot.font == font && slot.fontH == fontH && slot.len == sv.size() &&
               std::memcmp(slot.chars, sv.data(), sv.size()) == 0) {
                outW = slot.width;
                outInkMid = slot.inkMid;
                outHasInk = slot.hasInk;
                return;
            }
            outW = font->getStringWidth(sv);
            const auto ink = font->getStringInkBounds(sv);
            outHasInk = ink.has_value();
            outInkMid = ink ? (ink->top + ink->bottom) * .5f : 0.f;
            slot.font = font;
            slot.fontH = fontH;
            slot.len = static_cast<u8>(sv.size());
            slot.hasInk = outHasInk;
            slot.width = outW;
            slot.inkMid = outInkMid;
            std::memcpy(slot.chars, sv.data(), sv.size());
            return;
        }
        outW = font->getStringWidth(sv);
        const auto ink = font->getStringInkBounds(sv);
        outHasInk = ink.has_value();
        outInkMid = ink ? (ink->top + ink->bottom) * .5f : 0.f;
    };

    float natural = 0.f, inkMid = 0.f;
    bool hasInk = false;
    lookupMetrics(text, natural, inkMid, hasInk);
    if(natural <= 0.f) return;
    scale = std::max(scale * .80f, std::min(scale, width / natural));
    std::string shortened;
    float drawnNatural = natural;
    if(natural * scale > width) {
        shortened = font->ellipsize(std::string(text), width / scale);
        text = shortened;
        lookupMetrics(text, drawnNatural, inkMid, hasInk);
    }
    if(right) x += width - drawnNatural * scale;
    if(!hasInk) return;
    const float baseline = cy - inkMid * scale;
    drawScaledText(font, text, x, baseline - fontH * scale, scale, color);
}

inline void drawRoundedSheared(float x, float y, float w, float h, float radius, float shear, Color fill,
                               float shadow = 0.f, Color tint = Colors::BLACK, float tintAmt = 0.f,
                               float tintAxis = 0.f, const Image *tex = nullptr, float grad = 1.f);

inline void drawTitleWedge(McFont* font, std::string_view title, std::string_view artist, std::string_view creator,
                           std::string_view difficulty, double stars, float cs, float ar, float od, float hp,
                           float x, float y, float w, float h, std::string_view timing, std::string_view bpm,
                           int circles, int sliders, int spinners) {
    if(w <= 0.f || h <= 0.f) return;
    auto *semi = osu->getLazerFontSemi();
    const float pad = w * .024f, left = x + pad, available = w - 2.f * pad - h * .20f;
    const float split = h * .595f;
    const Color accent = Lazer::OsuColour::ForStarDifficulty(stars);
    // Screen-space vertices keep the slope identical on DX11, GL and Vulkan.
    const float taper = std::min(.19f * h, .30f * w);
    const auto rightEdge = [&](float localY) { return x + w - taper * localY / h; };
    const float radius = std::min(h * .053f, (w - taper) * .25f);
    const vec2 bend{rightEdge(h), y + h};
    const vec2 beforeBend{rightEdge(h - radius), y + h - radius};
    const vec2 afterBend{bend.x - radius, bend.y};
    const auto panel = [&](float top, Color color) {
        auto vao = VertexArrayObject::temp(DrawPrimitive::TRIANGLES);
        const vec2 anchor{x, y + top};
        const auto vertex = [&](vec2 point, Color c) {
            vao->addVertex(point.x, point.y, 0.f);
            vao->addColor(c);
        };
        std::vector<vec2> contour;
        contour.reserve(10);
        contour.push_back(vec2{rightEdge(top), y + top});
        contour.push_back(beforeBend);
        for(int i = 1; i <= 6; ++i) {
            const float t = static_cast<float>(i) / 6.f, a = 1.f - t;
            contour.push_back(beforeBend * (a * a) + bend * (2.f * a * t) + afterBend * (t * t));
        }
        for(size_t i = 1; i < contour.size(); ++i) {
            vertex(anchor, color);
            vertex(contour[i - 1], color);
            vertex(contour[i], color);
        }
        vertex(anchor, color);
        vertex(contour.back(), color);
        vertex(vec2(x, y + h), color);

        // 1.35px outward alpha-feathered fringe along the slanted right contour and
        // bottom bend so DX11/GL/Vulkan render a smooth anti-aliased edge.
        constexpr float aa = 1.35f;
        const Color clear = argb(0.f, color.Rf(), color.Gf(), color.Bf());
        for(size_t i = 1; i < contour.size(); ++i) {
            const vec2 p0 = contour[i - 1];
            const vec2 p1 = contour[i];
            const vec2 d = p1 - p0;
            const float len = std::hypot(d.x, d.y);
            if(len <= 0.001f) continue;
            // For a clockwise contour going down-left, outward normal is (dy, -dx)/len -> wait: (d.y, -d.x) points right/down!
            vec2 n{d.y / len, -d.x / len};
            if(n.x < 0.f && n.y < 0.f) n = -n;
            const vec2 q0 = p0 + n * aa;
            const vec2 q1 = p1 + n * aa;
            vertex(p0, color);
            vertex(q0, clear);
            vertex(q1, clear);
            vertex(p0, color);
            vertex(q1, clear);
            vertex(p1, color);
        }
        // Bottom horizontal edge feather
        vertex(afterBend, color);
        vertex(afterBend + vec2{0.f, aa}, clear);
        vertex(vec2(x, y + h + aa), clear);
        vertex(afterBend, color);
        vertex(vec2(x, y + h + aa), clear);
        vertex(vec2(x, y + h), color);

        g->drawVAO(vao.get());
    };
    panel(-1.f, rgba(0x28272D, .91f));
    panel(split, rgba(0x202426, .94f));
    drawCell(font, title, left, y + h * .238f, available, h * .109f, Colors::WHITE);
    drawCell(semi, artist, left, y + h * .366f, available, h * .064f, rgb(0xF2F1F1));
    const auto metric = [&](char32_t icon, std::string_view text, float mx, float mw) {
        const std::string glyph = UniString::to_utf8(std::u32string_view{&icon, 1});
        drawCell(osu->getFontIcons(), glyph, mx, y + h * .497f, h * .064f, h * .057f, rgb(0xCCD8DB));
        drawCell(semi, text, mx + h * .077f, y + h * .497f, mw - h * .077f, h * .061f, rgb(0xCCD8DB));
    };
    metric(Icons::CIRCLE, timing, left, h * .37f);
    metric(Icons::TACHOMETER, bpm, left + h * .41f, available - h * .41f);
    const float badge = h * .26f, badgeH = h * .094f;
    drawRoundedSheared(left, y + h * .623f, badge, badgeH, badgeH * .5f, 0.f, accent);
    drawCell(semi, fmt::format("* {:.2f}", stars), left + badge * .14f, y + h * .67f, badge * .76f,
             h * .054f, rgb(0x17171B));
    drawCell(font, fmt::format("{} mapped by {}", difficulty, creator), left + badge + h * .032f,
             y + h * .67f, available - badge - h * .04f, h * .058f, accent);
    const float col = available / 7.25f;
    const float objects = std::max(1, circles + sliders + spinners);
    // Batch all 14 stat-bar rectangles into 1 draw call instead of 14 fillRectf calls
    {
        auto barsVao = VertexArrayObject::temp(DrawPrimitive::TRIANGLES);
        const auto addRect = [&](float rx, float ry, float rw, float rh, Color c) {
            if(rw <= 0.f || rh <= 0.f) return;
            barsVao->addVertex(rx, ry, 0.f); barsVao->addColor(c);
            barsVao->addVertex(rx + rw, ry, 0.f); barsVao->addColor(c);
            barsVao->addVertex(rx + rw, ry + rh, 0.f); barsVao->addColor(c);
            barsVao->addVertex(rx, ry, 0.f); barsVao->addColor(c);
            barsVao->addVertex(rx + rw, ry + rh, 0.f); barsVao->addColor(c);
            barsVao->addVertex(rx, ry + rh, 0.f); barsVao->addColor(c);
        };
        const float barFracs[7] = {circles / objects, sliders / objects, spinners / objects,
                                   cs / 10.f,         ar / 10.f,         od / 10.f,         hp / 10.f};
        const float barY = y + h * .782f;
        for(int idx = 0; idx < 7; ++idx) {
            const float sx = left + col * (idx + (idx >= 3 ? .25f : 0.f));
            addRect(sx, barY, col * .90f, 1.5f, rgb(0x111719));
            addRect(sx, barY, col * .90f * std::clamp(barFracs[idx], 0.f, 1.f), 1.5f, accent);
        }
        g->drawVAO(barsVao.get());
    }
    const auto stat = [&](int index, const char *label, float value) {
        const float sx = left + col * (index + (index >= 3 ? .25f : 0.f));
        drawCell(semi, label, sx, y + h * .834f, col * .95f, h * .049f, rgb(0xD3E0E4));
        drawCell(font, fmt::format("{:.4g}", value), sx, y + h * .911f, col * .95f, h * .052f, Colors::WHITE);
    };
    stat(0, "Circles", circles);
    stat(1, "Sliders", sliders);
    stat(2, "Spinners", spinners);
    stat(3, "Circle Size", cs);
    stat(4, "Approach Rate", ar);
    stat(5, "Accuracy", od);
    stat(6, "HP Drain", hp);
}

inline void appendAALine(VertexArrayObject *vao, vec2 a, vec2 b, float thickness, Color color, float aa = 1.f) {
    const vec2 d = b - a;
    const float len = std::hypot(d.x, d.y);
    if(len <= 0.001f || thickness <= 0.f) return;
    const vec2 n{-d.y / len, d.x / len};
    const float half = thickness * .5f;
    const Color clear = argb(0.f, color.Rf(), color.Gf(), color.Bf());
    auto strip = [&](vec2 o0, Color c0, vec2 o1, Color c1) {
        vao->addVertex(a.x + o0.x, a.y + o0.y, 0.f); vao->addColor(c0);
        vao->addVertex(b.x + o0.x, b.y + o0.y, 0.f); vao->addColor(c0);
        vao->addVertex(b.x + o1.x, b.y + o1.y, 0.f); vao->addColor(c1);
        vao->addVertex(a.x + o0.x, a.y + o0.y, 0.f); vao->addColor(c0);
        vao->addVertex(b.x + o1.x, b.y + o1.y, 0.f); vao->addColor(c1);
        vao->addVertex(a.x + o1.x, a.y + o1.y, 0.f); vao->addColor(c1);
    };
    strip(n * -(half + aa), clear, n * -half, color);
    strip(n * -half, color, n * half, color);
    strip(n * half, color, n * (half + aa), clear);
}

inline void drawAALine(vec2 a, vec2 b, float thickness, Color color, float aa = 1.f) {
    if(thickness <= 0.f) return;
    auto vao = VertexArrayObject::temp(DrawPrimitive::TRIANGLES);
    appendAALine(vao.get(), a, b, thickness, color, aa);
    if(!vao->getVertices().empty()) g->drawVAO(vao.get());
}

inline void drawAARing(vec2 center, float radius, float thickness, Color color, int segs = 48, float aa = 1.f) {
    if(radius <= 0.f || thickness <= 0.f || segs < 8) return;
    const float rIn = std::max(0.f, radius - thickness * .5f);
    const float rOut = radius + thickness * .5f;
    const Color clear = argb(0.f, color.Rf(), color.Gf(), color.Bf());
    auto vao = VertexArrayObject::temp(DrawPrimitive::TRIANGLES);
    auto band = [&](float r0, Color c0, float r1, Color c1, float cs0, float sn0, float cs1, float sn1) {
        vao->addVertex(center.x + cs0 * r0, center.y + sn0 * r0, 0.f); vao->addColor(c0);
        vao->addVertex(center.x + cs0 * r1, center.y + sn0 * r1, 0.f); vao->addColor(c1);
        vao->addVertex(center.x + cs1 * r1, center.y + sn1 * r1, 0.f); vao->addColor(c1);
        vao->addVertex(center.x + cs0 * r0, center.y + sn0 * r0, 0.f); vao->addColor(c0);
        vao->addVertex(center.x + cs1 * r1, center.y + sn1 * r1, 0.f); vao->addColor(c1);
        vao->addVertex(center.x + cs1 * r0, center.y + sn1 * r0, 0.f); vao->addColor(c0);
    };
    for(int i = 0; i < segs; ++i) {
        const float a0 = static_cast<float>(i) * 6.28318530718f / segs;
        const float a1 = static_cast<float>(i + 1) * 6.28318530718f / segs;
        const float cs0 = std::cos(a0), sn0 = std::sin(a0);
        const float cs1 = std::cos(a1), sn1 = std::sin(a1);
        if(rIn > aa) band(rIn - aa, clear, rIn, color, cs0, sn0, cs1, sn1);
        band(rIn, color, rOut, color, cs0, sn0, cs1, sn1);
        band(rOut, color, rOut + aa, clear, cs0, sn0, cs1, sn1);
    }
    g->drawVAO(vao.get());
}

inline void drawCarouselArtwork(float x, float y, float w, float h, float radius, float shear,
                                const Image *art, bool selected, bool hovered, const Color *outline = nullptr) {
    // Native textured geometry keeps artwork independent of the optional SDF shader and its sampler binding.
    const float ratio = (w / h) / (static_cast<float>(art->getWidth()) / art->getHeight());
    const float cropU = std::min(1.f, ratio), cropV = std::min(1.f, 1.f / ratio);
    const float r = std::min(radius, std::min(w, h) * .5f);
    constexpr int segments = 8;
    constexpr float quarterTurn = 1.57079632679f;
    constexpr float aa = 1.25f;
    auto vao = VertexArrayObject::temp(DrawPrimitive::TRIANGLES);
    const auto vertex = [&](vec2 p, float alpha = 1.f) {
        const float u = std::clamp(p.x / w, 0.f, 1.f);
        const float v = std::clamp(p.y / h, 0.f, 1.f);
        const float dark = selected ? .51f : .40f;
        const float light = selected ? .97f : (hovered ? .90f : .79f);
        const float luma = dark + (light - dark) * u;
        vao->addVertex(x + p.x + shear * p.y, y + p.y, 0.f);
        vao->addColor(argb(alpha, luma, luma, luma));
        vao->addTexcoord(.5f + (u - .5f) * cropU, .5f + (v - .5f) * cropV);
    };
    const auto edge = [&](int i, float expansion = 0.f) {
        // A shared corner center keeps the artwork and outline on the exact same contour.
        const vec2 centers[]{{w - r, r}, {w - r, h - r}, {r, h - r}, {r, r}};
        const int corner = i / (segments + 1);
        const float angle = (corner - 1 + static_cast<float>(i % (segments + 1)) / segments) * quarterTurn;
        return centers[corner] + vec2(std::cos(angle), std::sin(angle)) * (r + expansion);
    };
    constexpr int count = 4 * (segments + 1);
    for(int i = 0; i < count; ++i) {
        const int next = (i + 1) % count;
        const vec2 p0 = edge(i), p1 = edge(next);
        vertex(vec2(w * .5f, h * .5f));
        vertex(p0);
        vertex(p1);
        // 1.25px outward vertex-alpha feather removes staircase aliasing on slanted card edges and corners.
        const vec2 o0 = edge(i, aa), o1 = edge(next, aa);
        vertex(p0, 1.f);
        vertex(o0, 0.f);
        vertex(o1, 0.f);
        vertex(p0, 1.f);
        vertex(o1, 0.f);
        vertex(p1, 1.f);
    }
    art->bind();
    g->drawVAO(vao.get());
    art->unbind();
    if(outline) {
        auto ring = VertexArrayObject::temp(DrawPrimitive::TRIANGLES);
        const Color solid = *outline;
        const Color clear = argb(0.f, solid.Rf(), solid.Gf(), solid.Bf());
        const auto ringVertex = [&](vec2 p, Color c) {
            ring->addVertex(x + p.x + shear * p.y, y + p.y, 0.f);
            ring->addColor(c);
        };
        auto addBand = [&](int i, int next, float r0, Color c0, float r1, Color c1) {
            ringVertex(edge(i, r0), c0);
            ringVertex(edge(i, r1), c1);
            ringVertex(edge(next, r1), c1);
            ringVertex(edge(i, r0), c0);
            ringVertex(edge(next, r1), c1);
            ringVertex(edge(next, r0), c0);
        };
        for(int i = 0; i < count; ++i) {
            const int next = (i + 1) % count;
            addBand(i, next, -aa, clear, 0.f, solid);
            addBand(i, next, 0.f, solid, 1.f, solid);
            addBand(i, next, 1.f, solid, 1.f + aa, clear);
        }
        g->drawVAO(ring.get());
    }
}

inline void drawCarouselCard(float x, float y, float w, float h, bool hovered, bool selected, double stars,
                             bool isDifficulty, const Image *tex = nullptr, bool emphasizeArtwork = false) {
    if(w <= 0.f || h <= 0.f) return;
    constexpr float cardShear = .075f;
    const float dpi = Osu::getUIScale();
    const float radius = std::min(7.f * dpi, h * .13f);
    const Color accent = selected ? rgb(0xEAE0F5) : Lazer::OsuColour::ForStarDifficulty(stars);
    const bool hasArtwork = tex && tex->isReady() && tex->getWidth() > 0 && tex->getHeight() > 0;
    const bool useArtworkOutline = selected && !isDifficulty && hasArtwork;
    if(selected && !useArtworkOutline) {
        const float outline = isDifficulty ? std::clamp(2.f * dpi, 1.f, 2.25f) : 1.f;
        drawRoundedSheared(x - outline, y - outline, w + 2.f * outline, h + 2.f * outline,
                           radius + outline, cardShear, accent);
    }
    if(hasArtwork) {
        drawCarouselArtwork(x, y, w, h, radius, cardShear, tex, selected || emphasizeArtwork, hovered,
                            useArtworkOutline ? &accent : nullptr);
    } else {
        const Color fill = isDifficulty ? (selected ? rgb(0x51485F) : (hovered ? rgb(0x494059) : rgb(0x383344)))
                                        : (selected ? rgb(0x354B56) : (hovered ? rgb(0x394650) : rgb(0x303A42)));
        drawRoundedSheared(x, y, w, h, radius, cardShear, fill);
    }
    if(isDifficulty && w > 4.f * h) {
        // Small outline triangles stay inside the text-free right edge and never compete with the star badge.
        // Batched into 1 draw call instead of 9 separate drawAALine calls.
        const Color triColor = rgba(0xD9BDF9, selected ? 0x2B : 0x21);
        const float stroke = std::max(1.f, dpi);
        auto triVao = VertexArrayObject::temp(DrawPrimitive::TRIANGLES);
        for(int i = 0; i < 3; ++i) {
            const float cx = std::min(x + w, static_cast<float>(osu->getVirtScreenWidth())) - h * (.50f + i * .66f);
            const float cy = y + h * (.40f + .16f * (i % 2));
            const float a = h * (.18f + .035f * i);
            const vec2 p0{cx, cy - a}, p1{cx + a, cy + a}, p2{cx - a, cy + a};
            appendAALine(triVao.get(), p0, p1, stroke, triColor, .85f);
            appendAALine(triVao.get(), p1, p2, stroke, triColor, .85f);
            appendAALine(triVao.get(), p2, p0, stroke, triColor, .85f);
        }
        g->drawVAO(triVao.get());
    }
    if(isDifficulty) {
        const float pad = std::min(4.f * dpi, h * .08f);
        const float railW = std::min((selected ? 4.f : 2.f) * dpi, h * .06f);
        drawRoundedSheared(x + pad + cardShear * pad, y + pad, railW, h - pad * 2.f, railW * .5f,
                          cardShear, accent);
        if(selected && h >= 35.f) {
            const float cx = x + .17f * h, cy = y + .5f * h, a = std::min(.045f * h, 4.f * dpi);
            const float stroke = std::max(1.25f, 1.35f * dpi);
            auto chevVao = VertexArrayObject::temp(DrawPrimitive::TRIANGLES);
            appendAALine(chevVao.get(), vec2{cx - a, cy - a}, vec2{cx + a, cy}, stroke, Colors::WHITE, .85f);
            appendAALine(chevVao.get(), vec2{cx + a, cy}, vec2{cx - a, cy + a}, stroke, Colors::WHITE, .85f);
            g->drawVAO(chevVao.get());
        }
    }
}

inline void drawMapText(vec2 pos, vec2 size, std::string_view title, std::string_view artist,
                        std::string_view difficulty, std::string_view creator, float stars, bool nested) {
    const float h = size.y;
    const float x = pos.x + .28f * h;
    const float w = std::min(pos.x + size.x, static_cast<float>(osu->getVirtScreenWidth())) - x - .24f * h;
    if(w <= 0.f || h <= 0.f) return;
    auto *bold = osu->getLazerFontBold();
    auto *body = osu->getLazerFont();
    drawCell(bold, nested ? difficulty : title, x, pos.y + h * (nested ? .32f : .27f), w,
             h * (nested ? .31f : .245f), Colors::WHITE);
    if(!nested) drawCell(body, artist, x, pos.y + h * .54f, w, h * .17f, rgb(0xE2E9EE));

    const float cy = pos.y + h * (nested ? .71f : .79f);
    float detailX = x;
    if(stars > 0.f) {
        const float badgeW = std::min(h * (nested ? .94f : .72f), w);
        const float badgeH = h * (nested ? .29f : .23f);
        const Color accent = Lazer::OsuColour::ForStarDifficulty(stars);
        const bool darkText = accent.r * 3 + accent.g * 6 + accent.b > 1400;
        g->setColor(accent);
        g->fillRectf(Graphics::FillRectOptions{.x = x, .y = cy - badgeH * .5f, .width = badgeW, .height = badgeH,
                                              .cornerRadius = badgeH * .35f});
        drawCell(bold, fmt::format("* {:.2f}", stars), x + badgeW * .10f, cy, badgeW * .80f, badgeH * .64f,
                 darkText ? rgb(0x151920) : Colors::WHITE);
        detailX += badgeW + h * .12f;
    }
    if(!nested) {
        drawCell(body, difficulty, detailX, cy, x + w - detailX, h * .17f, rgb(0xD2DDE4));
    } else if(!creator.empty()) {
        drawCell(body, fmt::format("mapped by {}", creator), detailX, cy, x + w - detailX, h * .22f, rgb(0xE0DCEA));
    }
}

inline Color gradeColor(std::string_view grade) {
    if(grade == "SS" || grade == "XH" || grade == "SH") return rgb(0xE6F0FA);
    if(grade == "S" || grade == "X") return rgb(0xFFDA33);
    if(grade == "A") return rgb(0x9BE810);
    if(grade == "B") return rgb(0x44BBFF);
    if(grade == "C") return rgb(0xFF8A38);
    return rgb(0xFF5252);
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

// ScreenFooter background: a single Background5 box, full width.
inline void drawFooterBar(float screenWidth, float screenHeight) {
    Lazer::OverlayColourProvider cp{Lazer::OverlayColourScheme::Blue};
    const float y = screenHeight - FOOTER_HEIGHT;
    g->setColor(cp.Background5());
    g->fillRectf(0.0f, y, screenWidth, FOOTER_HEIGHT);
}

// Color4.Lighten: blend toward white.
inline Color lighten(Color c, float f) {
    const auto mix = [f](float v) { return v + (1.f - v) * f; };
    const auto byte = [](float v) { return static_cast<u8>(v * 255.f + 0.5f); };
    return rgb(byte(mix(c.Rf())), byte(mix(c.Gf())), byte(mix(c.Bf())));
}

// Sheared slab: bottom edge shifted right by SHEAR_X * h (framework shear, mirrored through the helper).
inline void drawShearedSlab(float x, float y, float w, float h, Color fill) {
    drawShearedParallelogram(x + SHEAR_X * h, y, w, h, -SHEAR_X * h, fill);
}

// Rounded + sheared slab with optional soft shadow, via the roundedshear SDF shader.
inline void drawRoundedSheared(float x, float y, float w, float h, float radius, float shear, Color fill,
                               float shadow, Color tint, float tintAmt, float tintAxis, const Image *tex,
                               float grad) {
    if(w <= 0.f || h <= 0.f) return;

    static Shader *s_roundedShearShader = nullptr;
    if(!s_roundedShearShader) s_roundedShearShader = resourceManager->createShaderAuto("roundedshear");
    Shader *shader = s_roundedShearShader;
    if(!shader || !shader->isReady()) {
        drawShearedParallelogram(x + shear * h, y, w, h, -shear * h, fill);
        return;
    }
    // Leave room for the outside half of the shader's smoothstep even without a shadow.
    const float pad = std::max(1.25f, shadow);
    const float padX = std::abs(shear) * h + pad;
    const float padY = pad;
    const McRect bounds{x - padX, y - padY, w + 2.f * padX, h + 2.f * padY};
    const vec2 mn = g->getSmoothClipMin(bounds);
    const vec2 sz = bounds.getSize();
    shader->enable();
    shader->setUniform2f("rect_min", mn.x, mn.y);
    shader->setUniform2f("rect_max", mn.x + sz.x, mn.y + sz.y);
    shader->setUniform2f("u_size", sz.x, sz.y);
    shader->setUniform2f("u_inset", padX, padY);
    shader->setUniform1f("u_radius", radius);
    shader->setUniform1f("u_shear", shear);
    shader->setUniform1f("u_shadow", shadow > 0.f ? 1.f : 0.f);
    shader->setUniform1f("u_tex", tex ? 1.f : 0.f);
    shader->setUniform3f("u_tint", tint.Rf(), tint.Gf(), tint.Bf());
    shader->setUniform1f("u_tintAmt", tintAmt);
    shader->setUniform1f("u_tintAxis", tintAxis);
    shader->setUniform1f("u_grad", grad);
    if(tex) {
        tex->bind();
    }
    shader->setUniform4f("col", fill);
    shader->setMVP(g->getMVP());
    float u0 = 0.f, u1 = 1.f, v0 = 0.f, v1 = 1.f;
    if(tex && tex->getWidth() > 0 && tex->getHeight() > 0) {
        // Map UVs through the unpadded card, with a centered cover crop instead of a stretched thumbnail.
        const float artAspect = static_cast<float>(tex->getWidth()) / tex->getHeight();
        const float cardAspect = w / h;
        const float cropX = std::min(1.f, cardAspect / artAspect);
        const float cropY = std::min(1.f, artAspect / cardAspect);
        const float midX = (w + shear * h) * .5f;
        u0 = .5f + (-padX - midX) / w * cropX;
        u1 = .5f + (w + padX - midX) / w * cropX;
        v0 = .5f + (-padY / h - .5f) * cropY;
        v1 = .5f + ((h + padY) / h - .5f) * cropY;
    }
    auto vao = VertexArrayObject::temp(DrawPrimitive::TRIANGLE_STRIP);
    vao->addVertex(bounds.getX(), bounds.getY(), 0.0f);
    vao->addColor(Colors::WHITE);
    vao->addTexcoord(u0, v0);
    vao->addVertex(bounds.getX(), bounds.getY() + sz.y, 0.0f);
    vao->addColor(Colors::WHITE);
    vao->addTexcoord(u0, v1);
    vao->addVertex(bounds.getX() + sz.x, bounds.getY(), 0.0f);
    vao->addColor(Colors::WHITE);
    vao->addTexcoord(u1, v0);
    vao->addVertex(bounds.getX() + sz.x, bounds.getY() + sz.y, 0.0f);
    vao->addColor(Colors::WHITE);
    vao->addTexcoord(u1, v1);
    g->drawVAO(vao.get());
    shader->disable();
}

// ScreenBackButton: ShearedButton 240x50, #DE31AE fill with #FF86DD 2px border, chevron-left + "Back".
inline void drawBackButton(McFont* font, float x, float y, float w, float h, bool hovered) {
    Color dark = rgb(0xDE31AE), light = rgb(0xFF86DD);
    if(hovered) {
        dark = lighten(dark, .2f);
        light = lighten(light, .2f);
    }
    drawRoundedSheared(x, y, w, h, 7.f, SHEAR_X, light);
    drawRoundedSheared(x + 2.f, y + 2.f, w - 4.f, h - 4.f, 5.f, SHEAR_X, dark);
    const float dpi = Osu::getUIScale();
    static const std::string glyph = UniString::to_utf8(std::u32string_view{&Icons::CHEVRON_LEFT, 1});
    const float iw = 17.f * dpi;
    const float tw = font->getStringWidth("Back") * (17.f * dpi / font->getHeight());
    const float sx = x + w * .5f - (iw + 20.f * dpi + tw) * .5f - 10.f * dpi;
    drawCell(osu->getFontIcons(), glyph, sx, y + h * .5f, iw, iw, Colors::WHITE);
    drawCell(font, "Back", sx + iw + 20.f * dpi, y + h * .5f, tw, 17.f * dpi, Colors::WHITE);
}

// ScreenFooterButton: 116x75 sheared slab, Background3 (lightened on hover), icon over label, accent bar.
inline void drawFooterSlabButton(McFont* font, McFont* iconFont, std::u32string_view glyph, std::string_view label,
                                 Color accent, float x, float y, float w, float h, bool hovered) {
    Lazer::OverlayColourProvider cp{Lazer::OverlayColourScheme::Blue};
    Color bg = cp.Background3();
    if(hovered) bg = lighten(bg, .2f);
    drawRoundedSheared(x, y, w, h, 10.f, SHEAR_X, bg, 0.f, accent, 1.f);
    const float dpi = Osu::getUIScale();
    const std::string gstr = UniString::to_utf8(glyph);
    const float sIcon = x + w * .5f + SHEAR_X * (18.f * dpi);
    const float sLbl = sIcon;
    drawCell(iconFont, gstr, sIcon - 8.f * dpi, y + 18.f * dpi, 16.f * dpi, 16.f * dpi, accent);
    const float lscale = (16.f * dpi) / font->getHeight();
    drawCell(font, label, sLbl - font->getStringWidth(label) * lscale * .5f, y + 43.f * dpi, w * .76f, 16.f * dpi,
             cp.Content1());
    g->setColor(accent);
    g->fillRectf(Graphics::FillRectOptions{.x = x + w * .5f + SHEAR_X * (h - 12.5f * dpi) - 50.f * dpi,
                                           .y = y + h - 12.5f * dpi,
                                           .width = 100.f * dpi, .height = 5.f * dpi, .cornerRadius = 3.f});
}

// Sheared dropdown/toggle pill: dark translucent slab, dim prefix + bright value + optional chevron.
inline void drawShearedPill(McFont* font, float x, float y, float w, float h, std::string_view prefix,
                            std::string_view value, bool hovered, bool chevron = true) {
    if(!font || w <= 0.f || h <= 0.f) return;
    const float cut = h * .20f, pad = std::min(h * .36f, w * .10f), cy = y + h * .5f, th = h * .39f;
    const float innerW = std::max(0.f, w - 2.f * pad);
    drawRoundedSheared(x, y, w, h, h * .22f, SHEAR_X, (hovered ? rgb(0x2E383A) : rgb(0x202628)));
    auto *prefixFont = osu->getLazerFontSemi();
    const float prefixPad = std::min(h * .21f, w * .06f);
    const float prefixTextW = prefixFont->getStringWidth(prefix) * th / std::max(1.f, prefixFont->getHeight());
    const float prefixW = prefix.empty() ? 0.f : std::min(w * .49f, prefixTextW + 2.f * prefixPad);
    if(prefixW > 0.f) {
        drawRoundedSheared(x, y, prefixW, h, h * .22f, SHEAR_X, (hovered ? rgb(0x495458) : rgb(0x364044)));
        drawCell(prefixFont, prefix, x + cut * .5f + prefixPad, cy, prefixW - 2.f * prefixPad + .5f, th, Colors::WHITE);
    }
    const float iconW = chevron ? std::min(h * .30f, w * .12f) : 0.f;
    const float valueX = x + cut * .5f + pad + prefixW;
    drawCell(font, value, valueX, cy, innerW - prefixW - (chevron ? iconW + pad * .55f : 0.f), th, Colors::WHITE);
    if(chevron) {
        static const std::string glyph = UniString::to_utf8(std::u32string_view{&Icons::CHEVRON_DOWN, 1});
        drawCell(osu->getFontIcons(), glyph, x + cut * .5f + w - pad - iconW, cy, iconW, iconW, Colors::WHITE);
    }
}

inline void drawStarRatingRow(float x, float y, float w, float h, float lo, float hi, bool showConverts,
                              bool hoverConverts) {
    if(w <= 0.f || h <= 0.f) return;
    auto *semi = osu->getLazerFontSemi();
    const float labelW = std::min(w * .20f, h * 3.0f), convW = std::min(w * .23f, h * 4.35f);
    const float gap = std::min(h * .18f, w * .018f), knob = std::min(h * 1.12f, w * .085f);
    const float trackX = x + labelW, trackW = w - labelW - convW - gap;
    const float cy = y + h * .5f, cut = h * .20f;
    drawRoundedSheared(x, y, labelW, h, h * .20f, SHEAR_X, rgb(0x333E40));
    drawCell(semi, "Star Rating", x + h * .45f, cy, labelW - h * .68f, h * .40f, Colors::WHITE);
    drawRoundedSheared(trackX, y, trackW, h, h * .17f, SHEAR_X, rgb(0x55C5F0));
    static constexpr Color stops[] = {rgb(0x315780), rgb(0x5EBBA6), rgb(0xADB963), rgb(0xBF6571),
                                      rgb(0x67548C), rgb(0x353666), rgb(0x252629)};
    if(trackW > 2.f * knob + 2.f) {
        const float gx = trackX + knob * .55f, gw = trackW - knob * 1.10f;
        const float py = y + 1.5f, ph = std::max(0.f, h - 3.f), ps = ph * .20f;
        auto gradient = VertexArrayObject::temp(DrawPrimitive::TRIANGLES);
        const auto vertex = [&](float vx, float vy, Color col) { gradient->addVertex(vx, vy, 0.f); gradient->addColor(col); };
        for(int i = 0; i < 6; ++i) {
            const float a = gx + gw * (i / 6.f), b = gx + gw * ((i + 1) / 6.f);
            vertex(a + ps, py, stops[i]); vertex(b + ps, py, stops[i + 1]); vertex(b, py + ph, stops[i + 1]);
            vertex(a + ps, py, stops[i]); vertex(b, py + ph, stops[i + 1]); vertex(a, py + ph, stops[i]);
        }
        g->drawVAO(gradient.get());
    }
    drawRoundedSheared(trackX + 1.f, y + 1.f, knob, h - 2.f, h * .14f, SHEAR_X, rgb(0x458DE8));
    drawRoundedSheared(trackX + trackW - knob - 1.f, y + 1.f, knob, h - 2.f, h * .14f, SHEAR_X, rgb(0x35383D));
    drawCell(semi, fmt::format("{:.1f}", lo), trackX + cut * .55f + knob * .18f, cy, knob * .72f, h * .40f, rgb(0x121B27));
    const std::string cap = hi >= 99.f ? "\u221E" : fmt::format("{:.1f}", hi);
    drawCell(semi, cap, trackX + trackW - knob + cut * .55f + knob * .19f, cy, knob * .66f, h * .40f, Colors::WHITE);
    const float convertX = x + w - convW;
    drawRoundedSheared(convertX, y, convW, h, h * .21f, SHEAR_X,
                       (hoverConverts ? rgb(0x90DEF9) : (showConverts ? rgb(0x78D5F7) : rgb(0x65C9EF))));
    drawCell(osu->getLazerFont(), "Show converts", convertX + h * .61f, cy, convW - h * .86f, h * .38f, rgb(0x18242A));
}

inline void drawGroupHeader(float x, float y, float w, float h, std::string_view title, int count) {
    const float dpi = Osu::getUIScale();
    constexpr float groupShear = .075f;
    w = std::min(w, osu->getVirtScreenWidth() - x - groupShear * h);
    if(w <= 0.f || h <= 0.f) return;
    drawRoundedSheared(x, y, w, h, std::min(7.f * dpi, h * .12f), groupShear, rgb(0x35464C), 1.25f * dpi);
    const float pad = std::min(5.f * dpi, h * .10f);
    drawRoundedSheared(x + pad + groupShear * pad, y + pad, 3.f * dpi, h - pad * 2.f, 1.5f * dpi,
                       groupShear, rgb(0x58D2E6));

    // Quiet geometric detail on the trailing side, clear of the label.
    if(w > h * 3.f) {
        auto triangles = VertexArrayObject::temp(DrawPrimitive::TRIANGLES);
        for(int i = 0; i < 3; ++i) {
            const float px = x + w - h * (2.55f - .49f * i);
            const float py = y + h * (i % 2 == 0 ? .23f : .39f);
            const float s = h * .37f;
            const Color c = rgba(0x89BCBC, i == 1 ? .11f : .07f);
            const Color clear = argb(0.f, c.Rf(), c.Gf(), c.Bf());
            const vec2 p0{px, py + s}, p1{px + s * .53f, py}, p2{px + s, py + s};
            const vec2 center{(p0.x + p1.x + p2.x) / 3.f, (p0.y + p1.y + p2.y) / 3.f};
            const auto pushOut = [&](vec2 p, float aa = 1.f) {
                const vec2 d = p - center;
                const float len = std::max(1.f, std::hypot(d.x, d.y));
                return p + d * (aa / len);
            };
            const vec2 q0 = pushOut(p0), q1 = pushOut(p1), q2 = pushOut(p2);
            for(const vec2 point : {p0, p1, p2}) {
                triangles->addVertex(point.x, point.y, 0.f);
                triangles->addColor(c);
            }
            const std::array<std::pair<std::pair<vec2, vec2>, std::pair<vec2, vec2>>, 3> edges{{
                {{p0, p1}, {q0, q1}}, {{p1, p2}, {q1, q2}}, {{p2, p0}, {q2, q0}},
            }};
            for(const auto &[inner, outer] : edges) {
                triangles->addVertex(inner.first.x, inner.first.y, 0.f); triangles->addColor(c);
                triangles->addVertex(outer.first.x, outer.first.y, 0.f); triangles->addColor(clear);
                triangles->addVertex(outer.second.x, outer.second.y, 0.f); triangles->addColor(clear);
                triangles->addVertex(inner.first.x, inner.first.y, 0.f); triangles->addColor(c);
                triangles->addVertex(outer.second.x, outer.second.y, 0.f); triangles->addColor(clear);
                triangles->addVertex(inner.second.x, inner.second.y, 0.f); triangles->addColor(c);
            }
        }
        g->drawVAO(triangles.get());
    }

    static const std::string glyph = UniString::to_utf8(std::u32string_view{&Icons::CHEVRON_DOWN, 1});
    const float cx = x + h * .36f;
    const float cy = y + h * .5f;
    const float titleX = x + h * .72f;
    const float badgeW = std::min(h * .78f, w * .22f);
    const float badgeH = h * .38f;
    const float badgeX = x + w - badgeW - h * .22f;
    drawCell(osu->getFontIcons(), glyph, cx, cy, h * .26f, h * .24f, rgb(0xABD2D8));
    drawCell(osu->getLazerFontSemi(), title, titleX, cy, badgeX - titleX - h * .16f, h * .34f, Colors::WHITE);
    if(badgeX > titleX) {
        g->setColor(rgb(0x26363D));
        g->fillRectf(Graphics::FillRectOptions{.x = badgeX, .y = cy - badgeH * .5f, .width = badgeW,
                                              .height = badgeH, .cornerRadius = badgeH * .38f});
        const std::string label = fmt::format("{:d}", count);
        auto *font = osu->getLazerFontBold();
        const float textWidth = font && font->getHeight() > 0.f
                                    ? std::min(badgeW * .84f, font->getStringWidth(label) * h * .20f / font->getHeight())
                                    : 0.f;
        drawCell(font, label, badgeX + (badgeW - textWidth) * .5f, cy, textWidth, h * .20f, rgb(0xDBEDF0));
    }
}

inline void drawSearchIconBox(float x, float y, float h) {
    g->setColor(rgba(0x3A464E, 0.9f));
    g->fillRectf(Graphics::FillRectOptions{.x=x, .y=y, .width=h, .height=h, .cornerRadius=7.f});
    const float cx = x + h*.42f, cy = y + h*.42f, r = h*.17f;
    const float stroke = std::max(1.25f, h * .045f);
    drawAARing(vec2{cx, cy}, r, stroke, Colors::WHITE, 40, .8f);
    drawAALine(vec2{cx + r*.72f, cy + r*.72f}, vec2{cx + r*1.45f, cy + r*1.45f}, stroke, Colors::WHITE, .8f);
}

}  // namespace Lazer::SongSelectStyle
