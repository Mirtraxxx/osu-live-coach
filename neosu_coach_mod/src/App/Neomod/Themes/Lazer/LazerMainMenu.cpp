#include "Themes/Lazer/LazerMainMenu.h"

#include "BeatmapInterface.h"
#include "DatabaseBeatmap.h"
#include "Engine.h"
#include "Font.h"
#include "Graphics.h"
#include "Mouse.h"
#include "Osu.h"
#include "Skin.h"
#include "SoundEngine.h"
#include "Themes/Lazer/LazerToolbar.h"
#include "Themes/Lazer/OsuColour.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace {
constexpr std::array<const char *, 5> MENU_TIPS = {
    "Press F1 to open Options, or use the top toolbar.",
    "Click the osu! logo to open the main menu.",
    "Visit osu!Collector to browse curated beatmap collections.",
    "You can switch between Lazer and Neomod themes live in Options.",
    "Use Z / X / C / V / B or F1-F5 shortcuts anytime.",
};
}  // namespace

LazerMainMenu::LazerMainMenu() = default;

void LazerMainMenu::onBeat(bool isKiai) {
    this->logo.triggerBeat(isKiai);
    if(isKiai) {
        this->sideFlashAlpha = 0.35f;
    }
}

void LazerMainMenu::update(CBaseUIEventCtx &c) {
    const float dt = static_cast<float>(engine->getFrameTime());
    const float w = osu->getVirtScreenWidth();
    const float h = osu->getVirtScreenHeight();

    const float targetShift = (this->buttons.getState() == LazerButtonSystem::State::Initial) ? 0.0f : -w * 0.22f;
    this->logoShiftX += (targetShift - this->logoShiftX) * std::min(1.0f, dt * 10.0f);

    const vec2 m = mouse->getPos();
    const vec2 parallax = (m - vec2(w * 0.5f, h * 0.5f)) * 0.01f;

    const float baseRadius = std::min(w, h) * 0.22f;
    const vec2 logoCenter = vec2(w * 0.5f + this->logoShiftX, h * 0.5f + LazerToolbar::HEIGHT * 0.25f) + parallax;

    const bool logoHovered = std::hypot(m.x - logoCenter.x, m.y - logoCenter.y) <= baseRadius;
    if(logoHovered && mouse->isLeftPressed() && !c.mouse_consumed()) {
        this->logo.triggerClick();
        if(osu && osu->getSkin() && osu->getSkin()->s_menu_hit) {
            soundEngine->play(osu->getSkin()->s_menu_hit);
        }
        if(this->buttons.getState() == LazerButtonSystem::State::Initial) {
            this->buttons.setState(LazerButtonSystem::State::TopLevel);
        } else {
            this->buttons.setState(LazerButtonSystem::State::Initial);
        }
        c.consume_mouse();
    }

    this->logo.update(dt, logoCenter, baseRadius, logoHovered);
    this->buttons.update(c, dt, logoCenter, baseRadius);

    if(this->sideFlashAlpha > 0.0f) {
        this->sideFlashAlpha = std::max(0.0f, this->sideFlashAlpha - dt * 1.5f);
    }

    this->tipTimer += dt;
    if(this->tipTimer >= 8.0f) {
        this->tipTimer = 0.0f;
        this->tipIndex = (this->tipIndex + 1) % static_cast<int>(MENU_TIPS.size());
    }
}

void LazerMainMenu::drawSideFlashes(float w, float h) {
    if(this->sideFlashAlpha <= 0.005f) return;
    const float flashW = w * 0.14f;
    const Color cEdge = Color(Lazer::OsuColour::Pink).setA(this->sideFlashAlpha);
    const Color cClear = Color(Lazer::OsuColour::Pink).setA(0.0f);
    g->fillGradient(0, 0, static_cast<int>(flashW), static_cast<int>(h), cEdge, cClear, cEdge, cClear);
    g->fillGradient(static_cast<int>(w - flashW), 0, static_cast<int>(flashW), static_cast<int>(h), cClear, cEdge,
                    cClear, cEdge);
}

void LazerMainMenu::drawTipDisplay(float w, float h) {
    McFont *font = osu->getSubTitleFont();
    if(!font) return;
    const char *tip = MENU_TIPS[this->tipIndex];
    const float tw = font->getStringWidth(tip);
    const float tx = (w - tw) * 0.5f;
    const float ty = h - 24.0f;
    g->setColor(Color(Lazer::OsuColour::GrayC).setA(0.75f));
    g->pushTransform();
    g->translate(tx, ty);
    g->drawString(font, tip);
    g->popTransform();
}

void LazerMainMenu::drawSongTicker(float w, float /*h*/) {
    McFont *font = osu->getSubTitleFont();
    if(!font || !osu->getMapInterface() || !osu->getMapInterface()->getBeatmap()) return;
    const auto *bm = osu->getMapInterface()->getBeatmap();
    std::string text;
    text.reserve(bm->getArtist().size() + 3 + bm->getTitle().size());
    text.append(bm->getArtist());
    text.append(" - ");
    text.append(bm->getTitle());
    const float tw = font->getStringWidth(text);
    const float tx = w - tw - 16.0f;
    const float ty = LazerToolbar::HEIGHT + 24.0f;
    g->setColor(Color(Lazer::OsuColour::GrayF).setA(0.85f));
    g->pushTransform();
    g->translate(tx, ty);
    g->drawString(font, text);
    g->popTransform();
}

void LazerMainMenu::draw() {
    const float w = osu->getVirtScreenWidth();
    const float h = osu->getVirtScreenHeight();
    const vec2 m = mouse->getPos();
    const vec2 parallax = (m - vec2(w * 0.5f, h * 0.5f)) * 0.01f;

    const float baseRadius = std::min(w, h) * 0.22f;
    const vec2 logoCenter = vec2(w * 0.5f + this->logoShiftX, h * 0.5f + LazerToolbar::HEIGHT * 0.25f) + parallax;

    this->drawSideFlashes(w, h);
    this->buttons.draw(logoCenter, baseRadius, 1.0f);
    this->logo.draw(logoCenter, baseRadius, 1.0f);
    this->drawSongTicker(w, h);
    this->drawTipDisplay(w, h);
}
