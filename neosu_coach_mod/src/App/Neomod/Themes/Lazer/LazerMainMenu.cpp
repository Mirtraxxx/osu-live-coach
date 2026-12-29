#include "LazerMainMenu.h"

#include "BackgroundImageHandler.h"
#include "BeatmapInterface.h"
#include "DatabaseBeatmap.h"
#include "Engine.h"
#include "Font.h"
#include "Graphics.h"
#include "Image.h"
#include "Mouse.h"
#include "Osu.h"
#include "OsuConVars.h"
#include "ResourceManager.h"
#include "Sound.h"
#include "SoundEngine.h"
#include "Themes/Lazer/LazerToolbar.h"
#include "Themes/Lazer/OsuColour.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>

LazerMainMenu::LazerMainMenu() = default;

void LazerMainMenu::activate() {
    this->logo.triggerClick();
    if(isInInitialState()) {
        static Sound *s = resourceManager->loadSound("lazer/osu-logo-select.wav", "LAZER_SND_LOGO_SELECT", false, true);
        if(s != nullptr && s->isReady()) soundEngine->play(s, 0.f, 0.f, cv::volume_effects.getFloat());
        this->logo.triggerImpact();
        this->buttons.setState(LazerButtonSystem::State::TopLevel);
    } else {
        this->buttons.triggerFirstRightButton();
    }
}

void LazerMainMenu::stepBack() {
    using State = LazerButtonSystem::State;
    const State s = this->buttons.getState();
    if(s == State::Multi) {
        this->buttons.setState(State::Play);
    } else if(s == State::Play || s == State::Edit) {
        this->buttons.setState(State::TopLevel);
    } else if(s == State::TopLevel) {
        this->buttons.setState(State::Initial);
    }
}

void LazerMainMenu::onBeat(bool isKiai) {
    this->logo.triggerBeat(isKiai);
    this->buttons.triggerBeat();
    if(isKiai) {
        this->sideFlashAlpha = 0.25f;
        const float w = static_cast<float>(osu->getVirtScreenWidth());
        const float h = static_cast<float>(osu->getVirtScreenHeight());
        for(int side = 0; side < 2; side++) {
            for(int i = 0; i < 4; i++) {
                FountainStar st;
                st.x = (side == 0) ? 20.0f : (w - 20.0f);
                st.y = h - 10.0f;
                const float speedX = 120.0f + static_cast<float>(std::rand() % 180);
                st.vx = (side == 0) ? speedX : -speedX;
                st.vy = -(380.0f + static_cast<float>(std::rand() % 220));
                st.rot = static_cast<float>(std::rand() % 360);
                st.vrot = -180.0f + static_cast<float>(std::rand() % 360);
                st.scale = 0.45f + static_cast<float>(std::rand() % 45) / 100.0f;
                st.alpha = 0.85f;
                this->fountainStars.push_back(st);
            }
        }
    }
}

void LazerMainMenu::tickIfSkipped() {
    if(!this->skippedInput.wasSkipped()) return;
    CBaseUIEventCtx consumed;
    consumed.consume_mouse();
    this->step(consumed);
}

void LazerMainMenu::update(CBaseUIEventCtx &c) {
    this->skippedInput.onInput();
    this->step(c);
}

void LazerMainMenu::step(CBaseUIEventCtx &c) {
    const float dt = static_cast<float>(engine->getFrameTime());
    const float w = static_cast<float>(osu->getVirtScreenWidth());
    const float h = static_cast<float>(osu->getVirtScreenHeight());

    if(!this->assetsRequested) {
        this->assetsRequested = true;
        this->fallbackBg = resourceManager->loadImage("lazer_menu_bg_1.jpg", "LAZER_MENU_BG_1", true);
        this->fountainStarImg = resourceManager->loadImage("lazer_fountain_star.png", "LAZER_FOUNTAIN_STAR", true);
    }

    const bool isInitial = (this->buttons.getState() == LazerButtonSystem::State::Initial);
    const float targetDim = isInitial ? 1.0f : 0.8f;
    this->bgDim += (targetDim - this->bgDim) * std::min(1.0f, dt * 6.0f);

    const float targetRadius = isInitial ? (h * 0.31f) : (h * 0.155f);
    if(this->logoRadiusAnim <= 0.0f) this->logoRadiusAnim = targetRadius;
    this->logoRadiusAnim += (targetRadius - this->logoRadiusAnim) * std::min(1.0f, dt * 12.0f);

    float targetShiftX = 0.0f;
    if(this->buttons.getState() == LazerButtonSystem::State::TopLevel) {
        targetShiftX = -w * 0.22f;
    } else if(!isInitial) {
        targetShiftX = -w * 0.08f;
    }
    this->logoShiftX += (targetShiftX - this->logoShiftX) * std::min(1.0f, dt * 10.0f);

    const vec2 logoCenter(w * 0.5f + this->logoShiftX, h * 0.5f);
    const vec2 mousePos = mouse->getPos();
    const float distSq = (mousePos.x - logoCenter.x) * (mousePos.x - logoCenter.x) +
                         (mousePos.y - logoCenter.y) * (mousePos.y - logoCenter.y);
    const bool logoHovered = !c.mouse_consumed() && (distSq <= this->logoRadiusAnim * this->logoRadiusAnim);

    if(logoHovered && mouse->isLeftPressed() && !c.mouse_consumed()) {
        c.consume_mouse();
        this->activate();
    }

    this->buttons.update(c, dt, logoCenter, this->logoRadiusAnim);

    this->logo.update(dt, logoCenter, this->logoRadiusAnim, logoHovered);

    this->tipTimer += dt;
    if(this->tipTimer >= 8.0f) {
        this->tipTimer -= 8.0f;
        this->tipIndex = (this->tipIndex + 1) % 4;
    }

    this->sideFlashAlpha = std::max(0.0f, this->sideFlashAlpha - dt * 1.2f);
    for(auto it = this->fountainStars.begin(); it != this->fountainStars.end();) {
        it->x += it->vx * dt;
        it->y += it->vy * dt;
        it->vy += 650.0f * dt;
        it->rot += it->vrot * dt;
        it->alpha -= dt * 0.7f;
        if(it->alpha <= 0.01f || it->y > h + 40.0f) {
            it = this->fountainStars.erase(it);
        } else {
            ++it;
        }
    }
}

void LazerMainMenu::drawBackground(float w, float h) {
    const Image *bg = nullptr;
    if(osu->getMapInterface() && osu->getMapInterface()->getBeatmap() && osu->getBackgroundImageHandler()) {
        bg = osu->getBackgroundImageHandler()->getLoadBackgroundImage(osu->getMapInterface()->getBeatmap(), false, false);
    }
    if(bg == nullptr || !bg->isReady()) {
        bg = this->fallbackBg;
    }

    if(bg != nullptr && bg->isReady()) {
        const float imgW = static_cast<float>(bg->getWidth());
        const float imgH = static_cast<float>(bg->getHeight());
        const float scale = std::max(w / imgW, h / imgH) * 1.03f;
        const vec2 mousePos = mouse->getPos();
        const float px = ((mousePos.x / std::max(1.0f, w)) - 0.5f) * -w * 0.015f;
        const float py = ((mousePos.y / std::max(1.0f, h)) - 0.5f) * -h * 0.015f;

        g->setColor(rgb(
            static_cast<u8>(255.0f * this->bgDim),
            static_cast<u8>(255.0f * this->bgDim),
            static_cast<u8>(255.0f * this->bgDim)
        ));
        g->pushTransform();
        g->scale(scale, scale);
        g->translate(w * 0.5f + px, h * 0.5f + py);
        g->drawImage(bg);
        g->popTransform();
    } else {
        g->setColor(rgb(0x141218));
        g->fillRectf(0.0f, 0.0f, w, h);
    }
}

void LazerMainMenu::drawFountains(float /*w*/, float /*h*/) {
    if(this->fountainStarImg == nullptr || !this->fountainStarImg->isReady()) return;
    g->setBlendMode(DrawBlendMode::ADDITIVE);
    for(const auto &st : this->fountainStars) {
        g->setColor(rgba(0xFFFFFF, st.alpha));
        g->pushTransform();
        g->scale(st.scale, st.scale);
        g->rotate(st.rot);
        g->translate(st.x, st.y);
        g->drawImage(this->fountainStarImg);
        g->popTransform();
    }
    g->setBlendMode(DrawBlendMode::ALPHA);
}

void LazerMainMenu::drawSideFlashes(float w, float h) {
    if(this->sideFlashAlpha <= 0.001f) return;
    const float flashW = w * 0.14f;
    const Color edgeCol = rgba(0xFF66AB, this->sideFlashAlpha);
    const Color clearCol = rgba(0xFF66AB, 0.0f);
    g->setBlendMode(DrawBlendMode::ADDITIVE);
    g->fillGradient(0, 0, static_cast<int>(flashW), static_cast<int>(h), edgeCol, clearCol, edgeCol, clearCol);
    g->fillGradient(static_cast<int>(w - flashW), 0, static_cast<int>(flashW), static_cast<int>(h), clearCol, edgeCol,
                    clearCol, edgeCol);
    g->setBlendMode(DrawBlendMode::ALPHA);
}

void LazerMainMenu::drawTipDisplay(float w, float h) {
    McFont *font = osu->getLazerFontSemi();
    if(font == nullptr) return;

    static const char *TIPS_INITIAL[] = {
        "Click the logo to begin",
        "Press Ctrl+O anytime to open settings",
        "Switch themes live between Lazer and Neomod in Settings",
        "Use F1-F5 or Z/X/C/V/B to control music playback"
    };
    static const char *TIPS_OPEN[] = {
        "Press Esc to return to the previous menu",
        "Press Ctrl+O anytime to open settings",
        "Switch themes live between Lazer and Neomod in Settings",
        "Browse curated map packs anytime in osu!Collector"
    };
    const bool isInitial = this->isInInitialState();
    const std::string tip = isInitial ? TIPS_INITIAL[this->tipIndex % 4] : TIPS_OPEN[this->tipIndex % 4];
    const float scale = 14.f / font->getHeight();
    const float tw = font->getStringWidth(tip) * scale;
    const auto ink = font->getStringInkBounds(tip);
    const float pillW = tw + 32.0f;
    const float pillH = 26.0f;
    const float pillX = (w - pillW) * 0.5f;
    const float pillY = h - 42.0f;

    g->setColor(rgba(0x000000, 0.34f));
    g->fillRectf(Graphics::FillRectOptions{.x = pillX, .y = pillY, .width = pillW, .height = pillH, .cornerRadius = pillH * .5f});

    const float tx = (w - tw) * 0.5f;
    const float ty = pillY + pillH * .5f - (ink ? (ink->top + ink->bottom) * scale * .5f : -7.f);

    g->setColor(rgba(0x000000, 0.45f));
    g->pushTransform();
    g->scale(scale, scale);
    g->translate(tx + 1.0f, ty + 1.0f);
    g->drawString(font, tip);
    g->popTransform();

    g->setColor(rgba(0xFFFFFF, 0.82f));
    g->pushTransform();
    g->scale(scale, scale);
    g->translate(tx, ty);
    g->drawString(font, tip);
    g->popTransform();
}

void LazerMainMenu::drawSongTicker(float w, float /*h*/) {
    if(!osu->getMapInterface() || !osu->getMapInterface()->getBeatmap()) return;
    const DatabaseBeatmap *bm = osu->getMapInterface()->getBeatmap();
    McFont *font = osu->getLazerFontSemi();
    if(font == nullptr || bm == nullptr) return;

    const std::string title = font->ellipsize(std::string(bm->getTitle()), (w - 36.f) * font->getHeight() / 19.f);
    const std::string artist = font->ellipsize(std::string(bm->getArtist()), (w - 36.f) * font->getHeight() / 14.f);
    if(title.empty() && artist.empty()) return;

    const float topBase = this->isInInitialState() ? 28.0f : (LazerToolbar::HEIGHT + 28.0f);
    const float rightEdge = w - 18.0f;

    if(!title.empty()) {
        const float titleScale = 19.f / font->getHeight();
        const float tw = font->getStringWidth(title) * titleScale;
        const float tx = rightEdge - tw;
        const float ty = topBase;

        g->setColor(rgba(0x000000, 0.45f));
        g->pushTransform();
        g->scale(titleScale, titleScale);
        g->translate(tx + 1.5f, ty + 1.5f);
        g->drawString(font, title);
        g->popTransform();

        g->setColor(rgba(0xFFFFFF, 0.95f));
        g->pushTransform();
        g->scale(titleScale, titleScale);
        g->translate(tx, ty);
        g->drawString(font, title);
        g->popTransform();
    }

    if(!artist.empty()) {
        const float artistScale = 14.f / font->getHeight();
        const float aw = font->getStringWidth(artist) * artistScale;
        const float ax = rightEdge - aw;
        const float ay = topBase + 21.0f;

        g->setColor(rgba(0x000000, 0.45f));
        g->pushTransform();
        g->scale(artistScale, artistScale);
        g->translate(ax + 1.0f, ay + 1.0f);
        g->drawString(font, artist);
        g->popTransform();

        g->setColor(rgba(0xE8E8E8, 0.78f));
        g->pushTransform();
        g->scale(artistScale, artistScale);
        g->translate(ax, ay);
        g->drawString(font, artist);
        g->popTransform();
    }
}

void LazerMainMenu::draw() {
    const float w = static_cast<float>(osu->getVirtScreenWidth());
    const float h = static_cast<float>(osu->getVirtScreenHeight());
    const vec2 logoCenter(w * 0.5f + this->logoShiftX, h * 0.5f);

    this->drawBackground(w, h);
    this->drawFountains(w, h);
    this->drawSideFlashes(w, h);

    // Draw FFT halo BEHIND ButtonArea so bars never bleed over button labels
    this->logo.drawVisualisation(logoCenter, this->logoRadiusAnim, 1.0f);

    // Draw ButtonArea BEFORE OsuLogo so shrunk logo sits cleanly on top of tucked inner edges
    this->buttons.draw(logoCenter, this->logoRadiusAnim, 1.0f);
    this->logo.draw(logoCenter, this->logoRadiusAnim, 1.0f);
    this->drawSongTicker(w, h);
    this->drawTipDisplay(w, h);
}
