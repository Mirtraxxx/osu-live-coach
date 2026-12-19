#pragma once

#include "Color.h"
#include "UIButton.h"
#include "Themes/ThemeManager.h"
#include <algorithm>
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
inline Color matchPanelBg() { return rgba(0x181B26, 0.96f); }
inline Color cardBg(bool hovered) { return hovered ? rgb(0x2D3644) : rgb(0x242B36); }
inline Color slotCardBg() { return rgb(0x2B313E); }
inline Color dividerColor() { return rgba(0xFFFFFF, 0.08f); }

inline Color accentBlue() { return rgb(0x66CCFF); }
inline Color accentGreen() { return rgb(0x238966); }
inline Color accentPink() { return rgb(0xBC4078); }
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

inline void rounded(float x, float y, float w, float h, Color color, float radius) {
    g->setColor(color);
    g->fillRectf(Graphics::FillRectOptions{.x=x, .y=y, .width=w, .height=h, .cornerRadius=radius});
}

class MatchButton final : public UIButton {
   public:
    using UIButton::UIButton;
    void draw() override {
        if(!ThemeManager::isLazer() || is_loading) return UIButton::draw();
        if(!bVisible || !bVisible2) return;
        const auto pos = getPos(), size = getSize();
        rounded(pos.x, pos.y, size.x, size.y,
                Colors::scale(tint, !bEnabled ? .55f : isMouseInside() ? 1.2f : 1.f), 7.f * Osu::getUIScale());
        drawText();
    }
    Color tint = rgb(0x36516A);
};

inline void tintButton(UIButton *button, Color color) {
    if(auto *match = dynamic_cast<MatchButton *>(button)) match->tint = color;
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
    rounded(x, y, w, h, cardBg(hovered), 10.f * Osu::getUIScale());

    g->setColor(hasPassword ? accentPink() : accentBlue());
    g->fillRectf(x, y + 8.f, CARD_ACCENT_WIDTH, h - 16.f);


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
    auto *title = osu->getTitleFont();
    auto *meta = engine->getDefaultFont();
    const float titleScale = 25.f * dpiScale / title->getHeight();
    const float subScale = 15.f * dpiScale / meta->getHeight();
    const float statusW = meta->getStringWidth(statusText) * subScale;
    const auto name = title->ellipsize(std::string(roomName.empty() ? "Multiplayer Match" : roomName),
                                       std::max(1.f, w - 3 * padX - statusW) / titleScale);
    drawScaledText(title, name, padX, top + 43.f * dpiScale, titleScale, Colors::WHITE);
    drawScaledText(meta, statusText, w - padX - statusW, top + 38.f * dpiScale, subScale, accentBlue());
}

inline void drawSlotCard(float x, float y, float w, float h, int stateKind) {
    rounded(x, y, w, h, slotCardBg(), 9.f * Osu::getUIScale());

    Color barColor = accentAmber();
    if(stateKind == SLOT_STATE_READY) {
        barColor = accentGreen();
    } else if(stateKind == SLOT_STATE_PLAYING) {
        barColor = accentBlue();
    }

    g->setColor(barColor);
    g->fillRectf(x, y + 8.f, CARD_ACCENT_WIDTH, h - 16.f);


}

}  // namespace Lazer::MultiplayerStyle
