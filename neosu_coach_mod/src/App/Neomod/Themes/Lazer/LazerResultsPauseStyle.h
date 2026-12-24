#pragma once
// Header-only osu!lazer styling helpers for PauseOverlay / FailOverlay (GameplayMenuOverlay).
// Ported from upstream ppy/osu (MIT).

#include "Color.h"
#include "Engine.h"
#include "Font.h"
#include "Graphics.h"

#include <algorithm>
#include <cstdio>
#include <string>
#include <string_view>

namespace LazerResultsPauseStyle {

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
