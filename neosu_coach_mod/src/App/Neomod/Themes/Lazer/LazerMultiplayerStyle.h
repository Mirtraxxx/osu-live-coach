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

inline constexpr float LOUNGE_HEADER_HEIGHT = 50.0f;
inline constexpr float MATCH_HEADER_HEIGHT = 64.0f;
inline constexpr float CARD_ACCENT_WIDTH = 4.0f;
inline constexpr float SLOT_CARD_HEIGHT = 48.0f;

// Slot state kinds for drawSlotCard
inline constexpr int SLOT_STATE_NOT_READY = 0;
inline constexpr int SLOT_STATE_READY = 1;
inline constexpr int SLOT_STATE_PLAYING = 2;

namespace Plum {
inline const Color background3 = rgb(0x463941);
inline const Color background4 = rgb(0x382E35);
inline const Color background5 = rgb(0x2A2227);
inline const Color background6 = rgb(0x1C171A);
inline const Color filter = rgb(0x332A30);
inline const Color action = rgb(0x593790);
inline const Color open = rgb(0xB3D944);
inline const Color locked = rgb(0x668800);
inline const Color playing = rgb(0x8866EE);
inline const Color ready = rgb(0x88B300);
inline const Color spectate = rgb(0x44AADD);
inline const Color yellow = rgb(0xFFCC22);
inline const Color pink = rgb(0xFF66AA);
}  // namespace Plum

inline Color loungeHeaderBg() { return rgb(0x090608); }
inline Color loungeListBg() { return Plum::background6; }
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

inline float loungeUnit(vec2 size) {
    return std::min(size.x / 1000.f, size.y / 768.f);
}

inline McFont *regular() { return osu->getLazerFont() ? osu->getLazerFont() : engine->getDefaultFont(); }
inline McFont *semi() { return osu->getLazerFontSemi() ? osu->getLazerFontSemi() : regular(); }
inline McFont *bold() { return osu->getLazerFontBold() ? osu->getLazerFontBold() : semi(); }

inline float textWidth(McFont *font, std::string_view text, float height) {
    return font->getStringWidth(text) * height / std::max(1.f, (float)font->getHeight());
}

inline void centered(McFont *font, std::string_view text, float cx, float cy, float w, float h, Color color) {
    const float width = std::min(w, textWidth(font, text, h));
    SongSelectStyle::drawCell(font, text, cx - width * .5f, cy, width + .5f, h, color);
}

inline void stroke(float x, float y, float length, float thickness, float angle, Color color) {
    g->pushTransform();
    g->rotate(angle);
    g->translate(x, y);
    // A feathered strip keeps even the 1px room motifs visible through rotation.
    SongSelectStyle::drawAALine({-length * .5f, 0.f}, {length * .5f, 0.f},
                                std::max(.35f, thickness - 1.f), color, 1.f);
    g->popTransform();
}

inline void loungeRect(float x, float y, float w, float h, Color color, float radius) {
    SongSelectStyle::drawRoundedSheared(x, y, w, h, radius, 0.f, color);
}

struct RoomLayout {
    float u, banner, panel, bottom, content, width, height;
    explicit RoomLayout(vec2 size) : u(loungeUnit(size)), banner(LazerToolbar::HEIGHT + 50*u),
        panel(banner + 90*u), bottom(size.y - 80*u), content(panel + 50*u),
        width((size.x - 120*u)/3), height(std::max(1.f, bottom - content - 20*u)) {}
    float x(int column) const { return 50*u + column*(width + 10*u); }
};

class RoomButton final : public MatchButton {
   public:
    using MatchButton::MatchButton;
    void draw() override {
        if(!ThemeManager::isLazer()) return UIButton::draw();
        if(!bVisible || !bVisible2) return;
        const auto p = getPos(), s = getSize();
        const float u = loungeUnit(osu->getVirtScreenSize());
        const auto fill = Colors::scale(tint, !bEnabled || is_loading ? .65f : isMouseInside() ? 1.18f : 1.f);
        loungeRect(p.x,p.y,s.x,s.y,fill,5*u);
        if(s.x > 100*u) {
            for(float dx : {.15f, .79f}) {
                const auto c = rgba(0xFFFFFF,.09f);
                stroke(p.x+s.x*dx,p.y+s.y*.5f,s.y*.94f,1.5f*u,-60,c);
                stroke(p.x+s.x*dx+s.y*.47f,p.y+s.y*.5f,s.y*.94f,1.5f*u,60,c);
            }
        }
        centered(bold(), is_loading ? "Loading..." : std::string_view(sText), p.x+s.x*.5f,p.y+s.y*.5f,
                 s.x-10*u, std::min(13*u,s.y*.4f), Colors::WHITE);
    }
};

inline void drawLoungeHeader(float w, float h, float u, std::string_view page = "Lounge") {
    const float top = LazerToolbar::HEIGHT;
    const float cy = top + LOUNGE_HEADER_HEIGHT * .5f * u;
    g->fillGradient(0, 0, (int)w, (int)h, rgb(0x040305), rgb(0x100804), rgb(0x182C2B), rgb(0x422C25));
    g->setColor(loungeHeaderBg());
    g->fillRectf(0, 0, w, top + 110*u);
    const float x = 30*u, height = 17*u;
    const float end = x + textWidth(regular(), "Multiplayer", height);
    SongSelectStyle::drawCell(regular(), "Multiplayer", x, cy, w/3, height, Colors::WHITE);
    loungeRect(end + 8*u, cy - u, 2*u, 2*u, Plum::yellow, u);
    SongSelectStyle::drawCell(regular(), page, end + 18*u, cy, w/3, height, Plum::yellow);
}

inline void drawRoomCard(float x, float y, float w, float h, bool hasPassword, bool hovered) {
    const float u = h / 80.f;
    loungeRect(x, y, w, h, hovered ? Plum::background4 : Plum::background5, 10*u);
    if(!hasPassword) return;
    const float r = x + w;
    const Color ribbon = rgb(0xA59BA1);
    // Keep the ribbon inside the rounded outer corner.
    loungeRect(r - 20*u, y, 20*u, 20*u, ribbon, 10*u);
    g->drawQuad({r-44*u,y}, {r-10*u,y}, {r,y+10*u}, {r,y+44*u}, ribbon,ribbon,ribbon,ribbon);
    // Feather the exposed diagonal into the card (1.25px along its normal).
    constexpr float aa = 1.25f * .707107f;
    const Color clear = rgba(0xA59BA1, 0.f);
    g->drawQuad({r-44*u,y}, {r,y+44*u}, {r-aa,y+44*u+aa}, {r-44*u-aa,y+aa},
                ribbon, ribbon, clear, clear);
    const float cx = r - 13*u;
    loungeRect(cx-4*u,y+5*u,8*u,10*u,Plum::background5,4*u);
    loungeRect(cx-2*u,y+7*u,4*u,7*u,ribbon,2*u);
    loungeRect(cx-6*u,y+10*u,12*u,8*u,Plum::background5,1.5f*u);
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
