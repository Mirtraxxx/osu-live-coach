#pragma once

#include "Color.h"
#include "Engine.h"
#include "Font.h"
#include "Graphics.h"
#include "Osu.h"
#include "Themes/Lazer/LazerToolbar.h"

#include <algorithm>
#include <string>
#include <string_view>

namespace LazerSettingsStyle {

inline constexpr float SIDEBAR_WIDTH_BASE = 64.0f;
inline constexpr float HEADER_HEIGHT_BASE = 112.0f;
inline constexpr float PANEL_WIDTH_BASE = 540.0f;
inline constexpr float INDICATOR_WIDTH = 3.5f;

inline float getSidebarWidth(float dpiScale) {
    return SIDEBAR_WIDTH_BASE * dpiScale;
}

inline float getHeaderHeight(float dpiScale) {
    return HEADER_HEIGHT_BASE * dpiScale;
}

inline float getPanelWidth(float dpiScale, float screenW) {
    const float available = std::max(0.0f, screenW - getSidebarWidth(dpiScale));
    const float upper = std::min(available, std::max(screenW * 0.52f, std::min(available, 320.0f * dpiScale)));
    return std::clamp(PANEL_WIDTH_BASE * dpiScale, std::min(480.0f, upper), upper);
}

inline void drawBackdropScrim(float anim, float screenW, float screenH) {
    const float topY = LazerToolbar::HEIGHT;
    g->setColor(rgba(0x000000, 0.48f * std::clamp(anim, 0.0f, 1.0f)));
    g->fillRectf(0.0f, topY, screenW, std::max(0.0f, screenH - topY));
}

inline void drawCategoryButton(float x, float y, float w, float h, bool active, bool hovered,
                               const std::string &iconText, McFont *font) {
    if(active) {
        g->setColor(rgb(0x2D2838));
        g->fillRectf(x, y, w, h);
    } else if(hovered) {
        g->setColor(rgb(0x262230));
        g->fillRectf(x, y, w, h);
    }

    if(active) {
        g->setColor(rgb(0xFF66AB));
        g->fillRectf(x, y + 6.0f, INDICATOR_WIDTH, std::max(0.0f, h - 12.0f));
    } else if(hovered) {
        g->setColor(rgba(0xFF66AB, 0.45f));
        g->fillRectf(x, y + 8.0f, INDICATOR_WIDTH, std::max(0.0f, h - 16.0f));
    }

    if(font != nullptr && !iconText.empty()) {
        g->setColor((active || hovered) ? rgb(0xFFFFFF) : rgb(0x9E96B0));
        const float textW = font->getStringWidth(iconText);
        const float textH = font->getHeight();
        g->pushTransform();
        g->translate(x + (w - textW) * 0.5f, y + (h + textH) * 0.5f);
        g->drawString(font, iconText);
        g->popTransform();
    }
}

inline void drawHeader(float x, float y, float w, float h, float dpiScale, std::string_view searchQuery) {
    g->setColor(rgb(0x221E29));
    g->fillRectf(x, y, w, h);

    // Subtle 1px bottom separator
    g->setColor(rgba(0xFFFFFF, 0.08f));
    g->fillRectf(x, y + h - 1.0f, w, 1.0f);

    const float padX = 20.0f * dpiScale;
    const float innerWidth = std::max(0.f, w - 2.f * padX);
    if(innerWidth <= 0.f) return;
    McFont *titleFont = osu->getTitleFont();
    McFont *subFont = osu->getSubTitleFont();

    if(titleFont != nullptr) {
        const float titleScale = std::min(0.52f * dpiScale, innerWidth /
            std::max(1.f, titleFont->getStringWidth("Settings")));
        g->setColor(rgb(0xFFFFFF));
        g->pushTransform();
        g->scale(titleScale, titleScale);
        g->translate(x + padX, y + 38.0f * dpiScale);
        g->drawString(titleFont, "Settings");
        g->popTransform();
    }

    if(subFont != nullptr) {
        const float subScale = std::min(0.78f * dpiScale, innerWidth /
            std::max(1.f, subFont->getStringWidth("change the way osu! behaves")));
        g->setColor(rgb(0xB8B0C8));
        g->pushTransform();
        g->scale(subScale, subScale);
        g->translate(x + padX, y + 60.0f * dpiScale);
        g->drawString(subFont, "change the way osu! behaves");
        g->popTransform();
    }

    // Search bar pill
    const float pillX = x + padX;
    const float pillY = y + h - 38.0f * dpiScale;
    const float pillW = innerWidth;
    const float pillH = 28.0f * dpiScale;

    const bool hasQuery = !searchQuery.empty();
    if(pillW <= 2.0f || pillH <= 2.0f) return;
    const float radius = std::min({8.0f * dpiScale, pillW * 0.5f, pillH * 0.5f});
    g->setColor(hasQuery ? rgb(0x784359) : rgb(0x433F49));
    g->fillRectf(Graphics::FillRectOptions{.x = pillX, .y = pillY, .width = pillW, .height = pillH,
                                          .cornerRadius = radius});
    g->setColor(rgb(0x15131A));
    g->fillRectf(Graphics::FillRectOptions{.x = pillX + 1.0f, .y = pillY + 1.0f, .width = pillW - 2.0f,
                                          .height = pillH - 2.0f, .cornerRadius = std::max(0.0f, radius - 1.0f)});

    if(subFont != nullptr) {
        const std::string_view display = hasQuery ? searchQuery : "type to search...";
        const float textPad = 10.0f * dpiScale;
        const float queryScale = std::min(0.78f * dpiScale, (pillW - 2.0f * textPad) /
                                                           std::max(1.0f, subFont->getStringWidth(display)));
        if(queryScale <= 0.0f) return;
        g->setColor(hasQuery ? rgb(0xFFFFFF) : rgb(0xA39AB2));
        g->pushTransform();
        g->scale(queryScale, queryScale);
        g->translate(pillX + textPad, pillY + (pillH + subFont->getHeight() * queryScale) * 0.5f - 1.0f);
        g->drawString(subFont, display);
        g->popTransform();
    }
}

}  // namespace LazerSettingsStyle
