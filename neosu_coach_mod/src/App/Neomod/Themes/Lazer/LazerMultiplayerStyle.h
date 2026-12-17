#pragma once

#include "Color.h"
#include "Engine.h"
#include "Font.h"
#include "Graphics.h"
#include "Osu.h"
#include "ResourceManager.h"
#include "Themes/Lazer/LazerToolbar.h"

#include <string>
#include <string_view>

namespace Lazer::MultiplayerStyle {

inline constexpr float LOUNGE_HEADER_HEIGHT = 68.0f;
inline constexpr float MATCH_HEADER_HEIGHT = 64.0f;
inline constexpr float CARD_ACCENT_WIDTH = 4.0f;
inline constexpr float SLOT_CARD_HEIGHT = 48.0f;

// Slot state kinds for drawSlotCard
inline constexpr int SLOT_STATE_NOT_READY = 0;
inline constexpr int SLOT_STATE_READY = 1;
inline constexpr int SLOT_STATE_PLAYING = 2;

inline Color loungeHeaderBg() { return rgb(0x1C212A); }
inline Color loungeListBg() { return rgba(0x141820, 0.94f); }
inline Color matchHeaderBg() { return rgb(0x202632); }
inline Color matchPanelBg() { return rgba(0x1C212A, 0.92f); }
inline Color cardBg(bool hovered) { return hovered ? rgb(0x2D3644) : rgb(0x242B36); }
inline Color slotCardBg() { return rgb(0x2B313E); }
inline Color dividerColor() { return rgba(0xFFFFFF, 0.08f); }

inline Color accentBlue() { return rgb(0x66CCFF); }
inline Color accentGreen() { return rgb(0x88B300); }
inline Color accentPink() { return rgb(0xFF66AB); }
inline Color accentAmber() { return rgb(0xFFCC22); }

inline void drawScaledText(McFont* font, std::string_view text, float x, float y, float scale, Color color) {
    if(font == nullptr || text.empty()) return;
    g->pushTransform();
    g->scale(scale, scale);
    g->translate(x, y);
    g->setColor(color);
    g->drawString(font, text);
    g->popTransform();
}

inline void drawLoungeHeader(float w, float /*h*/, float dpiScale) {
    const float top = LazerToolbar::HEIGHT;
    const float headerH = LOUNGE_HEADER_HEIGHT * dpiScale;

    g->setColor(loungeHeaderBg());
    g->fillRectf(0.0f, top, w, headerH);

    g->setColor(dividerColor());
    g->fillRectf(0.0f, top + headerH - 1.0f, w, 1.0f);

    const float padX = 28.0f * dpiScale;
    const float titleScale = 0.50f * dpiScale;
    const float subScale = 0.78f * dpiScale;

    drawScaledText(osu->getTitleFont(), "Multiplayer", padX, top + 36.0f * dpiScale, titleScale, rgb(0xFFFFFF));
    drawScaledText(osu->getSubTitleFont(), "lounge", padX + 2.0f * dpiScale, top + 56.0f * dpiScale, subScale,
                   accentBlue());
}

inline void drawRoomCard(float x, float y, float w, float h, bool hasPassword, bool hovered) {
    g->setColor(cardBg(hovered));
    g->fillRectf(x, y, w, h);

    g->setColor(hasPassword ? accentPink() : accentBlue());
    g->fillRectf(x, y, CARD_ACCENT_WIDTH, h);

    g->setColor(dividerColor());
    g->fillRectf(x, y + h - 1.0f, w, 1.0f);
}

inline void drawMatchHeader(float w, float /*h*/, float dpiScale, std::string_view roomName,
                             std::string_view statusText) {
    const float top = LazerToolbar::HEIGHT;
    const float headerH = MATCH_HEADER_HEIGHT * dpiScale;

    g->setColor(matchHeaderBg());
    g->fillRectf(0.0f, top, w, headerH);

    g->setColor(dividerColor());
    g->fillRectf(0.0f, top + headerH - 1.0f, w, 1.0f);

    const float padX = 28.0f * dpiScale;
    const float titleScale = 0.45f * dpiScale;
    const float subScale = 0.75f * dpiScale;

    drawScaledText(osu->getTitleFont(), roomName.empty() ? "Multiplayer Match" : roomName, padX,
                   top + 34.0f * dpiScale, titleScale, rgb(0xFFFFFF));
    if(!statusText.empty()) {
        drawScaledText(osu->getSubTitleFont(), statusText, padX + 2.0f * dpiScale, top + 53.0f * dpiScale, subScale,
                       accentBlue());
    }
}

inline void drawSlotCard(float x, float y, float w, float h, int stateKind) {
    g->setColor(slotCardBg());
    g->fillRectf(x, y, w, h);

    Color barColor = accentAmber();
    if(stateKind == SLOT_STATE_READY) {
        barColor = accentGreen();
    } else if(stateKind == SLOT_STATE_PLAYING) {
        barColor = accentBlue();
    }

    g->setColor(barColor);
    g->fillRectf(x, y, CARD_ACCENT_WIDTH, h);

    g->setColor(dividerColor());
    g->fillRectf(x, y + h - 1.0f, w, 1.0f);
}

}  // namespace Lazer::MultiplayerStyle
