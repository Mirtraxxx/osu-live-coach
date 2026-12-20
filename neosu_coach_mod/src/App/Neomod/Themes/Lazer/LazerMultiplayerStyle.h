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
#include "Themes/Lazer/LazerSongSelectStyle.h"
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

// Reuse the same cool charcoal-slate + cyan tokens as Song Select.
inline Color loungeHeaderBg() { return rgba(0x14191E, 0.96f); }
inline Color loungeListBg() { return rgba(0x171C24, 0.92f); }
inline Color matchHeaderBg() { return rgba(0x14191E, 0.96f); }
inline Color matchPanelBg() { return rgba(0x171C24, 0.94f); }
inline Color cardBg(bool hovered) { return hovered ? rgba(0x30454C, 0.90f) : rgba(0x232A2C, 0.86f); }
inline Color slotCardBg() { return rgba(0x232A2C, 0.88f); }
inline Color dividerColor() { return rgba(0xCBD9E8, 0.12f); }

inline Color accentBlue() { return rgb(0x68CCF4); }
inline Color accentCyanBorder() { return rgb(0x58BBD6); }
inline Color accentGreen() { return rgb(0x2B8A6B); }
inline Color accentPink() { return rgb(0xB8476E); }
inline Color accentAmber() { return rgb(0xFBBF24); }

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
    if(w <= 0.f || h <= 0.f) return;
    g->setColor(color);
    g->fillRectf(Graphics::FillRectOptions{.x = x, .y = y, .width = w, .height = h,
                                          .cornerRadius = std::min(radius, std::min(w, h) * .5f)});
}

class MatchButton : public UIButton {
   public:
    using UIButton::UIButton;
    void draw() override {
        if(!ThemeManager::isLazer() || is_loading) return UIButton::draw();
        if(!bVisible || !bVisible2) return;
        const auto pos = getPos(), size = getSize();
        if(size.x <= 1.f || size.y <= 1.f) return;
        const float u = Osu::getUIScale();
        const float shear = std::min(Lazer::SongSelectStyle::SHEAR_X, size.x * 0.25f / size.y);
        const float width = std::max(1.f, size.x - shear * size.y);
        const float radius = std::min(7.f * u, std::min(width, size.y) * 0.40f);
        const bool hovered = bEnabled && isMouseInside();
        const Color fill = Colors::scale(tint, !bEnabled ? .55f : hovered ? 1.18f : 1.f);
        const Color border = hovered ? accentBlue()
                                     : (bEnabled ? Lazer::SongSelectStyle::lighten(tint, .28f)
                                                 : rgba(0x465458, .55f));
        Lazer::SongSelectStyle::drawRoundedSheared(pos.x, pos.y, width, size.y, radius, shear, border);
        Lazer::SongSelectStyle::drawRoundedSheared(pos.x + 1.f + shear, pos.y + 1.f, std::max(1.f, width - 2.f),
                                                   std::max(1.f, size.y - 2.f), std::max(0.f, radius - 1.f),
                                                   shear, fill);
        McFont *font = osu->getLazerFontSemi() ? osu->getLazerFontSemi() : engine->getDefaultFont();
        if(font && !sText.empty()) {
            const float textH = std::clamp(size.y * 0.42f, 11.f * u, 16.f * u);
            const float pad = 10.f * u;
            const float avail = std::max(1.f, width - 2.f * pad);
            const float measured = font->getStringWidth(sText) * textH / std::max(1.f, (float)font->getHeight());
            const float drawW = std::min(avail, measured);
            Lazer::SongSelectStyle::drawCell(font, sText,
                                             pos.x + (width + shear * size.y - drawW) * 0.5f,
                                             pos.y + size.y * 0.5f, drawW, textH,
                                             bEnabled ? rgb(0xE8EFF4) : rgb(0xA6B4C0));
        }
    }
    Color tint = rgb(0x30454C);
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
    McFont *title = osu->getLazerFontBold() ? osu->getLazerFontBold() : osu->getTitleFont();
    McFont *sub = osu->getLazerFontSemi() ? osu->getLazerFontSemi() : osu->getSubTitleFont();
    const float titleH = 26.f * dpiScale;
    const float subH = 14.f * dpiScale;
    Lazer::SongSelectStyle::drawCell(title, "Multiplayer", padX, top + 27.f * dpiScale,
                                     w * 0.5f, titleH, rgb(0xE8EFF4));
    Lazer::SongSelectStyle::drawCell(sub, "lounge", padX + 1.f * dpiScale, top + 49.f * dpiScale,
                                     w * 0.3f, subH, accentBlue());
    g->setColor(accentCyanBorder());
    g->fillRectf(padX, top + headerH - 2.f * dpiScale, 76.f * dpiScale, 2.f * dpiScale);
}

inline void drawRoomCard(float x, float y, float w, float h, bool hasPassword, bool hovered) {
    const float unit = Osu::getUIScale();
    constexpr float cardShear = 0.075f;
    const float radius = std::min(9.f * unit, h * 0.16f);
    const float bodyW = std::max(1.f, w - cardShear * h);
    const float stripW = 14.f * unit;
    // Two-layer cool slate glass echoing Song Select's scoreboard.
    Lazer::SongSelectStyle::drawRoundedSheared(x, y, bodyW, h, radius, cardShear,
                                               hovered ? rgba(0x3A4E56, 0.72f) : rgba(0x283238, 0.62f));
    Lazer::SongSelectStyle::drawRoundedSheared(x + stripW, y, std::max(1.f, bodyW - stripW), h, radius, cardShear,
                                               hovered ? rgba(0x202A30, 0.74f) : rgba(0x161B22, 0.68f));
    Lazer::SongSelectStyle::drawRoundedSheared(x + 5.f * unit + cardShear * 9.f * unit, y + 9.f * unit,
                                               CARD_ACCENT_WIDTH * unit, std::max(1.f, h - 18.f * unit),
                                               2.f * unit, cardShear, hasPassword ? accentPink() : accentBlue());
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
    McFont *title = osu->getLazerFontBold() ? osu->getLazerFontBold() : osu->getTitleFont();
    McFont *meta = osu->getLazerFontSemi() ? osu->getLazerFontSemi() : engine->getDefaultFont();
    const float titleH = 24.f * dpiScale;
    const float subH = 14.f * dpiScale;
    const float subScale = subH / std::max(1.f, (float)meta->getHeight());
    const auto status = meta->ellipsize(std::string(statusText), std::max(1.f, w * .35f - padX) / subScale);
    const float statusW = meta->getStringWidth(status) * subScale;
    const std::string displayName = std::string(roomName.empty() ? "Multiplayer Match" : roomName);
    Lazer::SongSelectStyle::drawCell(title, displayName, padX, top + headerH * 0.5f,
                                     std::max(1.f, w - 3 * padX - statusW - 24.f * dpiScale),
                                     titleH, rgb(0xE8EFF4));
    g->setColor(accentCyanBorder());
    g->fillRectf(padX, top + headerH - 2.f * dpiScale, 76.f * dpiScale, 2.f * dpiScale);
    if(!status.empty()) {
        constexpr float pShear = Lazer::SongSelectStyle::SHEAR_X;
        const float pillH = 26.f * dpiScale;
        const float pillPad = 14.f * dpiScale;
        const float pillW = statusW + pillPad * 2.f;
        const float pillX = w - padX - pillW - pShear * pillH;
        const float pillY = top + (headerH - pillH) * 0.5f;
        Lazer::SongSelectStyle::drawRoundedSheared(pillX, pillY, pillW, pillH, pillH * 0.28f, pShear,
                                                   rgba(0x465458, 0.92f));
        Lazer::SongSelectStyle::drawRoundedSheared(pillX + 1.f + pShear, pillY + 1.f,
                                                   std::max(1.f, pillW - 2.f), std::max(1.f, pillH - 2.f),
                                                   std::max(0.f, pillH * 0.28f - 1.f), pShear,
                                                   rgba(0x232A2C, 0.94f));
        Lazer::SongSelectStyle::drawCell(meta, status, pillX + (pillW + pShear * pillH - statusW) * 0.5f,
                                         pillY + pillH * 0.5f, statusW, subH, accentBlue());
    }
}

inline void drawSlotCard(float x, float y, float w, float h, int stateKind) {
    const float unit = Osu::getUIScale();
    constexpr float cardShear = 0.075f;
    const float radius = std::min(8.f * unit, h * 0.18f);
    const float bodyW = std::max(1.f, w - cardShear * h);
    const float stripW = 12.f * unit;
    Lazer::SongSelectStyle::drawRoundedSheared(x, y, bodyW, h, radius, cardShear, rgba(0x283238, 0.62f));
    Lazer::SongSelectStyle::drawRoundedSheared(x + stripW, y, std::max(1.f, bodyW - stripW), h, radius, cardShear,
                                               rgba(0x181E24, 0.68f));

    Color barColor = accentAmber();
    if(stateKind == SLOT_STATE_READY) {
        barColor = rgb(0x34D399);
    } else if(stateKind == SLOT_STATE_PLAYING) {
        barColor = accentBlue();
    }

    Lazer::SongSelectStyle::drawRoundedSheared(x + 4.f * unit + cardShear * 8.f * unit, y + 8.f * unit,
                                               CARD_ACCENT_WIDTH * unit, std::max(1.f, h - 16.f * unit),
                                               2.f * unit, cardShear, barColor);
}

}  // namespace Lazer::MultiplayerStyle
