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
    return std::clamp(PANEL_WIDTH_BASE * dpiScale, 480.0f, screenW * 0.52f);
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
    McFont *titleFont = osu->getTitleFont();
    McFont *subFont = osu->getSubTitleFont();

    if(titleFont != nullptr) {
        const float titleScale = 0.52f * dpiScale;
        g->setColor(rgb(0xFFFFFF));
        g->pushTransform();
        g->scale(titleScale, titleScale);
        g->translate(x + padX, y + 38.0f * dpiScale);
        g->drawString(titleFont, "Settings");
        g->popTransform();
    }

    if(subFont != nullptr) {
        const float subScale = 0.78f * dpiScale;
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
    const float pillW = std::max(40.0f, w - padX * 2.0f);
    const float pillH = 28.0f * dpiScale;

    g->setColor(rgb(0x15131A));
    g->fillRectf(pillX, pillY, pillW, pillH);

    const bool hasQuery = !searchQuery.empty();
    g->setColor(hasQuery ? rgba(0xFF66AB, 0.55f) : rgba(0xFFFFFF, 0.12f));
    g->drawRectf(pillX, pillY, pillW, pillH);

    if(subFont != nullptr) {
        const float queryScale = 0.78f * dpiScale;
        g->setColor(hasQuery ? rgb(0xFFFFFF) : rgb(0x7E7690));
        const std::string display = hasQuery ? std::string(searchQuery) : std::string("type to search...");
        g->pushTransform();
        g->scale(queryScale, queryScale);
        g->translate(pillX + 10.0f * dpiScale, pillY + (pillH + subFont->getHeight() * queryScale) * 0.5f - 1.0f);
        g->drawString(subFont, display);
        g->popTransform();
    }
}

}  // namespace LazerSettingsStyle
