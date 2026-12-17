#pragma once
// Header-only osu!lazer styling helpers for RankingScreen (ResultsScreen + ScorePanel)
// and PauseOverlay / FailOverlay (GameplayMenuOverlay).

#include "Color.h"
#include "Engine.h"
#include "Font.h"
#include "Graphics.h"
#include "Osu.h"
#include "Themes/Lazer/LazerToolbar.h"
#include "VertexArrayObject.h"

#include <algorithm>
#include <cstdio>
#include <string>
#include <string_view>

namespace LazerResultsPauseStyle {

inline Color getGradeColor(int gradeIndex) {
    // ScoreGrade: XH=0, SH=1, X=2, S=3, A=4, B=5, C=6, D=7, F=8, N=9
    switch(gradeIndex) {
        case 0:
        case 2:
            return rgb(0xFFCC22);  // SS / X: gold
        case 1:
        case 3:
            return rgb(0xFFAA00);  // S: amber
        case 4:
            return rgb(0x88B300);  // A: green
        case 5:
            return rgb(0x66CCFF);  // B: blue
        case 6:
            return rgb(0xAA66FF);  // C: purple
        default:
            return rgb(0xFF4455);  // D / F: red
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

inline void drawResultsHeader(McFont *titleFont, McFont *subFont, std::string_view title,
                              std::string_view artistMapperDiff, std::string_view playerAndDate,
                              float screenW, float dpiScale) {
    const float topY = LazerToolbar::HEIGHT;
    const float headerH = 74.0f * dpiScale;

    // Dark translucent beatmap banner
    g->setColor(rgba(0x1C212A, 0.90f));
    g->fillRectf(0.0f, topY, screenW, headerH);

    // Subtle bottom accent line
    g->setColor(rgba(0x66CCFF, 0.35f));
    g->fillRectf(0.0f, topY + headerH - 2.0f, screenW, 2.0f);

    const float padX = 28.0f * dpiScale;
    if(titleFont) {
        drawScaledText(titleFont, title, padX, topY + 34.0f * dpiScale, 0.48f * dpiScale, rgb(0xFFFFFF));
    }
    if(subFont) {
        drawScaledText(subFont, artistMapperDiff, padX, topY + 58.0f * dpiScale, 0.72f * dpiScale, rgb(0xB8C2D1));
        if(!playerAndDate.empty()) {
            const float metaW = subFont->getStringWidth(playerAndDate) * 0.72f * dpiScale;
            drawScaledText(subFont, playerAndDate, screenW - padX - metaW, topY + 48.0f * dpiScale, 0.72f * dpiScale,
                           rgb(0x8E9BAE));
        }
    }
}

inline void drawStatPill(McFont *font, std::string_view label, std::string_view value, float x, float y,
                         float w, float h, Color accent, float dpiScale) {
    g->setColor(rgba(0x16141D, 0.92f));
    g->fillRectf(x, y, w, h);

    g->setColor(accent);
    g->fillRectf(x, y, 4.0f * dpiScale, h);

    if(font) {
        drawScaledText(font, label, x + 12.0f * dpiScale, y + 18.0f * dpiScale, 0.62f, rgb(0x9EA8B8));
        drawScaledText(font, value, x + 12.0f * dpiScale, y + h - 10.0f * dpiScale, 0.82f, rgb(0xFFFFFF));
    }
}

inline void drawScorePanelCard(McFont *titleFont, McFont *subFont, float cardX, float cardY, float cardW,
                               float cardH, int gradeIndex, unsigned long long score, float accuracy,
                               int maxCombo, int n300, int n100, int n50, int nMiss, float pp,
                               float unstableRate, float dpiScale) {
    const Color gradeCol = getGradeColor(gradeIndex);
    const char *gradeStr = getGradeText(gradeIndex);

    // Drop shadow
    g->setColor(rgba(0x000000, 0.45f));
    g->fillRectf(cardX + 4.0f * dpiScale, cardY + 6.0f * dpiScale, cardW, cardH);

    // Elevated dark card
    g->setColor(rgb(0x24212E));
    g->fillRectf(cardX, cardY, cardW, cardH);

    // Top grade accent bar
    g->setColor(gradeCol);
    g->fillRectf(cardX, cardY, cardW, 5.0f * dpiScale);

    const float pad = 24.0f * dpiScale;

    // Grade badge box
    const float badgeSize = 86.0f * dpiScale;
    const float badgeX = cardX + pad;
    const float badgeY = cardY + pad + 4.0f * dpiScale;
    g->setColor(rgba(0x16141D, 0.90f));
    g->fillRectf(badgeX, badgeY, badgeSize, badgeSize);
    g->setColor(gradeCol);
    g->fillRectf(badgeX, badgeY + badgeSize - 4.0f * dpiScale, badgeSize, 4.0f * dpiScale);

    if(titleFont) {
        const float gScale = 0.92f * dpiScale;
        const float gw = titleFont->getStringWidth(gradeStr) * gScale;
        drawScaledText(titleFont, gradeStr, badgeX + (badgeSize - gw) * 0.5f,
                       badgeY + badgeSize * 0.68f, gScale, gradeCol);
    }

    // Total score + PP pill
    char scoreBuf[64];
    std::snprintf(scoreBuf, sizeof(scoreBuf), "%llu", score);
    if(titleFont) {
        drawScaledText(titleFont, scoreBuf, badgeX + badgeSize + 20.0f * dpiScale,
                       badgeY + 40.0f * dpiScale, 0.62f * dpiScale, rgb(0xFFFFFF));
    }

    // PP pill
    if(pp > 0.0f) {
        char ppBuf[32];
        std::snprintf(ppBuf, sizeof(ppBuf), "%.0f pp", pp);
        const float ppW = 104.0f * dpiScale;
        const float ppH = 30.0f * dpiScale;
        const float ppX = cardX + cardW - pad - ppW;
        const float ppY = badgeY + 8.0f * dpiScale;
        g->setColor(rgb(0xFF66AB));
        g->fillRectf(ppX, ppY, ppW, ppH);
        if(subFont) {
            const float pw = subFont->getStringWidth(ppBuf) * 0.78f;
            drawScaledText(subFont, ppBuf, ppX + (ppW - pw) * 0.5f, ppY + 21.0f * dpiScale, 0.78f,
                           rgb(0xFFFFFF));
        }
    }

    // Accuracy & Max Combo
    char accBuf[32];
    std::snprintf(accBuf, sizeof(accBuf), "%.2f%%", accuracy);
    char comboBuf[32];
    std::snprintf(comboBuf, sizeof(comboBuf), "%dx", maxCombo);

    if(subFont) {
        drawScaledText(subFont, "ACCURACY", badgeX + badgeSize + 20.0f * dpiScale,
                       badgeY + 66.0f * dpiScale, 0.58f, rgb(0x9EA8B8));
        drawScaledText(subFont, accBuf, badgeX + badgeSize + 20.0f * dpiScale,
                       badgeY + 86.0f * dpiScale, 0.85f, rgb(0x66CCFF));

        drawScaledText(subFont, "MAX COMBO", badgeX + badgeSize + 150.0f * dpiScale,
                       badgeY + 66.0f * dpiScale, 0.58f, rgb(0x9EA8B8));
        drawScaledText(subFont, comboBuf, badgeX + badgeSize + 150.0f * dpiScale,
                       badgeY + 86.0f * dpiScale, 0.85f, rgb(0xFFCC22));
    }

    // 300 / 100 / 50 / Miss pills
    const float pillsY = badgeY + badgeSize + 22.0f * dpiScale;
    const float gap = 10.0f * dpiScale;
    const float pillW = (cardW - pad * 2.0f - gap * 3.0f) / 4.0f;
    const float pillH = 48.0f * dpiScale;

    char b300[24], b100[24], b50[24], bMiss[24];
    std::snprintf(b300, sizeof(b300), "%d", n300);
    std::snprintf(b100, sizeof(b100), "%d", n100);
    std::snprintf(b50, sizeof(b50), "%d", n50);
    std::snprintf(bMiss, sizeof(bMiss), "%d", nMiss);

    drawStatPill(subFont, "300", b300, cardX + pad, pillsY, pillW, pillH, rgb(0x66CCFF), dpiScale);
    drawStatPill(subFont, "100", b100, cardX + pad + (pillW + gap), pillsY, pillW, pillH, rgb(0x88B300), dpiScale);
    drawStatPill(subFont, "50", b50, cardX + pad + (pillW + gap) * 2.0f, pillsY, pillW, pillH, rgb(0xFFCC22), dpiScale);
    drawStatPill(subFont, "MISS", bMiss, cardX + pad + (pillW + gap) * 3.0f, pillsY, pillW, pillH, rgb(0xFF4455),
                 dpiScale);

    // Unstable Rate bar
    const float urY = pillsY + pillH + 18.0f * dpiScale;
    const float urH = 28.0f * dpiScale;
    g->setColor(rgba(0x16141D, 0.85f));
    g->fillRectf(cardX + pad, urY, cardW - pad * 2.0f, urH);
    if(subFont) {
        char urBuf[48];
        std::snprintf(urBuf, sizeof(urBuf), "Unstable Rate: %.2f", unstableRate);
        drawScaledText(subFont, urBuf, cardX + pad + 12.0f * dpiScale, urY + 20.0f * dpiScale, 0.68f,
                       rgb(0xB8C2D1));
    }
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
        std::snprintf(retryBuf, sizeof(retryBuf), "You have retried %d times", retries);
        const float scale = 0.75f;
        const float rw = subFont->getStringWidth(retryBuf) * scale;
        drawScaledText(subFont, retryBuf, (screenW - rw) * 0.5f, topY + 34.0f * dpiScale, scale,
                       rgba(0xB8C2D1, alpha));
    }
}

inline void drawPauseButton(McFont *font, std::string_view label, float x, float y, float w, float h,
                            Color accent, bool hovered, float alpha, float dpiScale) {
    // Drop shadow
    g->setColor(rgba(0x000000, 0.40f * alpha));
    g->fillRectf(x + 2.0f * dpiScale, y + 4.0f * dpiScale, w, h);

    // Base pill body
    Color body = hovered ? rgb(0x322E40) : rgb(0x24212E);
    body.setA(alpha);
    g->setColor(body);
    g->fillRectf(x, y, w, h);

    // Left accent bar
    Color bar = accent;
    bar.setA(alpha);
    g->setColor(bar);
    g->fillRectf(x, y, (hovered ? 10.0f : 6.0f) * dpiScale, h);

    if(font) {
        const float scale = 0.85f;
        const float tw = font->getStringWidth(label) * scale;
        drawScaledText(font, label, x + (w - tw) * 0.5f, y + h * 0.62f, scale, rgba(0xFFFFFF, alpha));
    }
}

}  // namespace LazerResultsPauseStyle
