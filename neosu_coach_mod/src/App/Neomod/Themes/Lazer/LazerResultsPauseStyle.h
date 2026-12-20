#pragma once
// Header-only osu!lazer styling helpers for RankingScreen (ResultsScreen + ScorePanel)
// and PauseOverlay / FailOverlay (GameplayMenuOverlay).
//
// Ported from upstream ppy/osu (MIT): Screens/Ranking/ScorePanel.cs, ResultsScreen.cs,
// Expanded/ExpandedPanelMiddleContent.cs, Expanded/Accuracy/AccuracyCircle.cs,
// Expanded/Statistics/StatisticDisplay.cs, Graphics/OsuColour.cs.

#include "Color.h"
#include "Engine.h"
#include "Themes/Lazer/OsuColour.h"
#include "Font.h"
#include "Graphics.h"
#include "Icons.h"
#include "UniString.h"
#include "Osu.h"
#include "Themes/Lazer/LazerToolbar.h"
#include "VertexArrayObject.h"

#include <algorithm>
#include <cmath>
#include <fmt/format.h>
#include <cstdio>
#include <string>
#include <string_view>

namespace LazerResultsPauseStyle {

// Upstream ScorePanel.cs: EXPANDED_WIDTH 360, expanded_height 586, EXPANDED_TOP_LAYER_HEIGHT 53,
// corner radius 20 (exponent 2.5), top gradient #444->#333, middle gradient #555->#333.
inline constexpr float PANEL_WIDTH = 360.0f;
inline constexpr float PANEL_HEIGHT = 586.0f;
inline constexpr float TOP_LAYER_HEIGHT = 53.0f;
inline constexpr float PANEL_CORNER_RADIUS = 20.0f;

// Upstream ResultsScreen.cs: bottom panel is a full-width #333 bar of TwoLayerButton.SIZE_EXTENDED.Y (50)
// holding centred buttons (Retry/ReplayDownload 300 wide, spacing 5).
inline constexpr float FOOTER_HEIGHT = 50.0f;
inline constexpr float FOOTER_BUTTON_WIDTH = 300.0f;
inline constexpr float FOOTER_BUTTON_GAP = 5.0f;

// Upstream OsuColour.cs ForRank / ForHitResult.
inline Color rankColor(int gradeIndex) {
    switch(gradeIndex) {
        case 0:  // XH
        case 2:  // X
            return rgb(0xDE31AE);
        case 1:  // SH
        case 3:  // S
            return rgb(0x02B5C3);
        case 4:  // A
            return rgb(0x88DA20);
        case 5:  // B
            return rgb(0xE3B130);
        case 6:  // C
            return rgb(0xFF8E5D);
        default:  // D / F
            return rgb(0xFF5A5A);
    }
}

inline Color hitColor(int index) {
    switch(index) {
        case 0:  return rgb(0x66CCFF);  // 300 (Great)
        case 1:  return rgb(0x88B300);  // 100 (Ok)
        case 2:  return rgb(0xFFCC22);  // 50 (Meh)
        default: return rgb(0xED1121);  // Miss
    }
}

inline const char *getGradeText(int gradeIndex) {
    switch(gradeIndex) {
        case 0:
        case 2:
            return "SS";
        case 1:
        case 3:
            return "S";
        case 4:
            return "A";
        case 5:
            return "B";
        case 6:
            return "C";
        case 7:
            return "D";
        default:
            return "F";
    }
}

inline void drawScaledText(McFont *font, std::string_view text, float x, float y, float scale, Color color) {
    if(!font || text.empty()) return;
    g->setColor(color);
    g->pushTransform();
    {
        g->scale(scale, scale);
        g->translate(x, y);
        g->drawString(font, text);
    }
    g->popTransform();
}

// Vertical gradient (upstream ColourInfo.GradientVertical) as stacked strips.
inline void drawRoundedGradient(float x, float y, float w, float h, Color top, Color bottom, float radius) {
    g->setColor(top);
    g->fillRectf(Graphics::FillRectOptions{.x = x, .y = y, .width = w, .height = h, .cornerRadius = radius});
    const int strips = 16;
    for(int i = 1; i < strips; ++i) {
        const float t = float(i) / float(strips - 1);
        Color c = rgb(static_cast<u8>(top.r + (bottom.r - top.r) * t), static_cast<u8>(top.g + (bottom.g - top.g) * t),
                      static_cast<u8>(top.b + (bottom.b - top.b) * t));
        c.setA(top.a + (bottom.a - top.a) * t);
        g->setColor(c);
        g->fillRectf(x, y + h * float(i) / strips, w, h / strips + 0.5f);
    }
}

// Upstream AccuracyCircle.cs: CircularProgress ring (accuracy fill) with the rank letter in the middle.
inline void drawAccuracyRing(float cx, float cy, float radius, float thickness, float accuracy, Color fill,
                             Color track) {
    const int segments = 72;
    auto vao = VertexArrayObject::temp(DrawPrimitive::TRIANGLES);
    const float rInner = radius - thickness;
    const float twoPi = 6.28318530718f;
    for(int i = 0; i < segments; ++i) {
        const float a0 = -1.5707963f + twoPi * float(i) / segments;
        const float a1 = -1.5707963f + twoPi * float(i + 1) / segments;
        const Color col = float(i) / segments < accuracy ? fill : track;
        const vec2 p0{cx + std::cos(a0) * rInner, cy + std::sin(a0) * rInner};
        const vec2 p1{cx + std::cos(a0) * radius, cy + std::sin(a0) * radius};
        const vec2 p2{cx + std::cos(a1) * radius, cy + std::sin(a1) * radius};
        const vec2 p3{cx + std::cos(a1) * rInner, cy + std::sin(a1) * rInner};
        vao->addVertex(p0.x, p0.y, 0.0f);
        vao->addColor(col);
        vao->addVertex(p1.x, p1.y, 0.0f);
        vao->addColor(col);
        vao->addVertex(p2.x, p2.y, 0.0f);
        vao->addColor(col);
        vao->addVertex(p0.x, p0.y, 0.0f);
        vao->addColor(col);
        vao->addVertex(p2.x, p2.y, 0.0f);
        vao->addColor(col);
        vao->addVertex(p3.x, p3.y, 0.0f);
        vao->addColor(col);
    }
    g->drawVAO(vao.get());
}

// All dimensions below are in the panel design space (360x586), including the extruded top layer.
struct ResultsLayout {
    float scale, x, y, mainWidth;
    float uiScale, sideMargin, sideWidth, footerY;
    explicit ResultsLayout(bool /*studio*/) {
        const float sw = osu->getVirtScreenWidth(), sh = osu->getVirtScreenHeight();
        uiScale = std::max(.15f, std::min(sw / 1280.f, sh / 1080.f));
        footerY = sh - 70.f * uiScale;
        const float available = std::max(1.f, footerY - LazerToolbar::HEIGHT);
        scale = std::min({sw * .48f / PANEL_WIDTH, sh / 810.f, available / (PANEL_HEIGHT + 72.f)});
        x = (sw - PANEL_WIDTH * scale) * .5f;
        y = LazerToolbar::HEIGHT + (available - PANEL_HEIGHT * scale) * .5f + 14.f * scale;
        mainWidth = PANEL_WIDTH;
        sideMargin = 24.f * uiScale;
        sideWidth = std::max(0.f, std::min(344.f * uiScale, x - 2.f * sideMargin));
    }

    void box(float left, float top, float w, float h, Color color, float radius = 0.f) const {
        g->setColor(color);
        g->fillRectf(Graphics::FillRectOptions{.x = x + left * scale, .y = y + top * scale,
            .width = w * scale, .height = h * scale, .cornerRadius = radius * scale});
    }

    void gradient(float left, float top, float w, float h, Color topCol, Color bottomCol, float radius = 0.f) const {
        drawRoundedGradient(x + left * scale, y + top * scale, w * scale, h * scale, topCol, bottomCol,
                            radius * scale);
    }

    void text(McFont *font, std::string_view value, float left, float cy, float width, float height,
              Color color, float align = 0.f) const {
        if(!font || value.empty() || width <= 0.f || height <= 0.f || font->getHeight() <= 0.f) return;
        const float factor = height * scale / font->getHeight();
        const auto label = font->ellipsize(std::string(value), width * scale / factor);
        const float offset = (width * scale - font->getStringWidth(label) * factor) * align;
        drawScaledText(font, label, x + left * scale + offset, y + (cy + height * .5f) * scale, factor, color);
    }

    void fitted(McFont *font, std::string_view label, float cx, float cy, float width, float height, Color color) const {
        if(!font || label.empty() || font->getHeight() <= 0) return;
        const float factor = scale * std::min(height / font->getHeight(), width / std::max(1.f, font->getStringWidth(label)));
        drawScaledText(font, label, x + cx * scale - font->getStringWidth(label) * factor * .5f,
                       y + cy * scale + font->getHeight() * factor * .5f, factor, color);
    }

    void textCentered(McFont *font, std::string_view value, float cy, float height, Color color) const {
        text(font, value, 12.f, cy, mainWidth - 24.f, height, color, .5f);
    }
};

// Upstream ExpandedPanelMiddleContent.cs arrangement, top to bottom:
// metadata, accuracy circle (230 high), total score counter, stars+mods row, difficulty name,
// then statistic pills (accuracy/combo/pp) and hit-result pills.
inline void drawScorePanelCard(const ResultsLayout &r, McFont *displayFont, std::string_view title, std::string_view artist,
                               std::string_view creator, std::string_view difficultyName, float stars,
                               std::string_view player, std::string_view mods, int gradeIndex,
                               unsigned long long score, float accuracy, int maxCombo, int n300, int n100,
                               int n50, int nMiss, float pp, float unstableRate, int maxPossibleCombo = -1) {
    const Color accent = rankColor(gradeIndex);
    const Color muted = rgb(0xBBC3D1);
    auto *bold = osu->getLazerFontBold();
    auto *body = osu->getLazerFont();
    auto *large = displayFont && displayFont->isReady() ? displayFont : osu->getTitleFont();

    // Solid rounded layers avoid overpainting the corners with gradient strips.
    r.box(0, 0, r.mainWidth, PANEL_HEIGHT, rgba(0x393747, .94f), 24.f);
    r.box(1, 1, r.mainWidth - 2.f, PANEL_HEIGHT - 2.f, rgba(0x201E29, .98f), 23.f);

    // Keep the existing generic avatar, floating over the top edge.
    r.box(r.mainWidth * .5f - 35.f, -31.f, 70.f, 70.f, rgb(0x484054), 24.f);
    r.box(r.mainWidth * .5f - 33.f, -29.f, 66.f, 66.f, rgb(0x302A3D), 22.f);
    const char32_t userIcon = Icons::USER;
    r.textCentered(osu->getFontIcons(), UniString::to_utf8(std::u32string_view{&userIcon, 1}), 4.f, 25.f, muted);
    r.textCentered(bold, player, 64.f, 16.f, Colors::WHITE);

    // Metadata block.
    r.textCentered(bold, title, 94.f, 18.f, Colors::WHITE);
    r.textCentered(body, artist, 114.f, 13.f, muted);

    // Accuracy circle with the rank letter in the middle.
    r.box(r.mainWidth * .5f - 85.f, 150.f, 170.f, 170.f, rgb(0x181721), 85.f);
    drawAccuracyRing(r.x + r.mainWidth * .5f * r.scale, r.y + 235.f * r.scale, 90.f * r.scale, 5.f * r.scale,
                     std::clamp(accuracy / 100.f, 0.f, 1.f), accent, rgba(0xFFFFFF, 0.12f));
    const std::string_view grade = getGradeText(gradeIndex);
    if(large && large->getHeight() > 0.f) {
        if(const auto ink = large->getStringInkBounds(grade)) {
            const float scale = 60.f * r.scale / large->getHeight();
            drawScaledText(large, grade, r.x + r.mainWidth * .5f * r.scale - (ink->left + ink->right) * scale * .5f,
                           r.y + 235.f * r.scale - (ink->top + ink->bottom) * scale * .5f, scale, accent);
        } else {
            r.textCentered(large, grade, 235.f, 60.f, accent);
        }
    }

    // Total score counter (N0 formatting).
    std::string digits = std::to_string(score);
    for(int i = (int)digits.size() - 3; i > 0; i -= 3) digits.insert(i, 1, ',');
    r.fitted(large, digits, 180.f, 358.f, 326.f, 36.f, Colors::WHITE);

    // Stars + mods row (StarRatingDisplay + ModDisplay).
    const Color starCol = Lazer::OsuColour::ForStarDifficulty(stars);
    const float badgeW = stars > 0.f ? 68.f : 0.f;
    const float gap = badgeW && !mods.empty() ? 8.f : 0.f;
    const float modsW = mods.empty() ? 0.f : std::min(220.f, bold->getStringWidth(mods) * 14.f / std::max(1.f, bold->getHeight()));
    const float rowLeft = (r.mainWidth - badgeW - gap - modsW) * .5f;
    if(stars > 0.f) {
        r.box(rowLeft, 385.f, badgeW, 20.f, starCol, 5.f);
        r.fitted(bold, fmt::format("{:.2f}*", stars), rowLeft + badgeW * .5f, 395.f, badgeW - 8.f, 13.f,
                 (starCol.r * 3 + starCol.g * 6 + starCol.b > 1400) ? rgb(0x222222) : Colors::WHITE);
    }
    r.text(bold, mods, rowLeft + badgeW + gap, 395.f, modsW, 14.f, Colors::WHITE);

    // Difficulty name + mapper.
    r.textCentered(bold, difficultyName, 420.f, 16.f, Colors::WHITE);
    if(!creator.empty()) r.textCentered(body, "mapped by " + std::string(creator), 438.f, 12.f, muted);

    // Statistic pills: header pill (12 high, #222, 12 semibold uppercase) over the value.
    const auto pill = [&](float cx, std::string_view header, std::string_view value) {
        const float w = 100.f;
        r.box(cx - w * .5f, 456.f, w, 12.f, rgb(0x222222), 6.f);
        r.fitted(bold, header, cx, 462.f, w - 8.f, 9.f, Colors::WHITE);
        r.fitted(bold, value, cx, 482.f, w, 15.f, Colors::WHITE);
    };
    pill(70.f, "ACCURACY", fmt::format("{:.2f}%", accuracy));
    pill(180.f, "COMBO", maxPossibleCombo >= 0 ? fmt::format("{} ({})", maxCombo, maxPossibleCombo)
                                              : fmt::format("{}x", maxCombo));
    pill(290.f, "PERFORMANCE", pp > 0 ? fmt::format("{:.0f} pp", pp) : "--");

    const auto hitPill = [&](float cx, int index, std::string_view label, int count) {
        const float w = 76.f;
        r.box(cx - w * .5f, 502.f, w, 12.f, rgb(0x222222), 6.f);
        r.fitted(bold, label, cx, 508.f, w - 8.f, 9.f, hitColor(index));
        r.fitted(bold, std::to_string(count), cx, 528.f, w, 15.f, Colors::WHITE);
    };
    hitPill(60.f, 0, "GREAT", n300);
    hitPill(140.f, 1, "OKAY", n100);
    hitPill(220.f, 2, "MEH", n50);
    hitPill(300.f, 3, "MISS", nMiss);

    // Coach extras (unstable rate), kept as one muted line.
    if(unstableRate > 0.f) r.textCentered(body, fmt::format("unstable rate {:.2f}", unstableRate), 556.f, 12.f, muted);
}

inline void drawPauseBackdrop(bool isFail, float screenW, float screenH, float alpha) {
    if(isFail) {
        g->setColor(rgba(0x280B12, 0.85f * alpha));
    } else {
        g->setColor(rgba(0x0F0C14, 0.80f * alpha));
    }
    g->fillRectf(0.0f, 0.0f, screenW, screenH);
}

inline void drawPauseHeader(McFont *titleFont, McFont *subFont, bool isFail, int retries, float screenW,
                            float topY, float alpha, float dpiScale) {
    const char *headerText = isFail ? "failed" : "paused";
    const Color headerCol = isFail ? rgba(0xFF4455, alpha) : rgba(0x66CCFF, alpha);

    if(titleFont) {
        const float scale = 0.85f * dpiScale;
        const float tw = titleFont->getStringWidth(headerText) * scale;
        drawScaledText(titleFont, headerText, (screenW - tw) * 0.5f, topY, scale, headerCol);
    }

    if(subFont) {
        char retryBuf[64];
        std::snprintf(retryBuf, sizeof(retryBuf), "%d %s", retries, retries == 1 ? "retry" : "retries");
        const float scale = 0.75f;
        const float rw = subFont->getStringWidth(retryBuf) * scale;
        drawScaledText(subFont, retryBuf, (screenW - rw) * 0.5f, topY + 34.0f * dpiScale, scale,
                       rgba(0xB8C2D1, alpha));
    }
}

inline void drawPauseButton(McFont *font, std::string_view label, float x, float y, float w, float h,
                            Color accent, bool hovered, float alpha, float dpiScale) {
    const float radius = std::min(14.0f * dpiScale, h * 0.22f);
    g->setColor(rgba(0x000000, 0.40f * alpha));
    g->fillRectf(Graphics::FillRectOptions{.x = x, .y = y + 4.0f * dpiScale, .width = w, .height = h,
                                          .cornerRadius = radius});

    // Base pill body
    Color body = hovered ? rgb(0x322E40) : rgb(0x24212E);
    body.setA(alpha);
    g->setColor(body);
    g->fillRectf(Graphics::FillRectOptions{.x = x, .y = y, .width = w, .height = h, .cornerRadius = radius});

    const float markerW = std::min((hovered ? 8.0f : 6.0f) * dpiScale, w * 0.08f);
    Color bar = accent;
    bar.setA(alpha);
    g->setColor(bar);
    g->fillRectf(Graphics::FillRectOptions{.x = x + radius, .y = y + h * 0.20f, .width = markerW,
                                          .height = h * 0.60f, .cornerRadius = markerW * 0.5f});

    if(font) {
        const float scale = std::min(1.25f * dpiScale, h * 0.42f / std::max(1.0f, font->getHeight()));
        const float tw = font->getStringWidth(label) * scale;
        const float baseline = y + (h + font->getHeight() * scale) * 0.5f;
        drawScaledText(font, label, x + (w - tw) * 0.5f, baseline, scale, rgba(0xFFFFFF, alpha));
    }
}

}  // namespace LazerResultsPauseStyle