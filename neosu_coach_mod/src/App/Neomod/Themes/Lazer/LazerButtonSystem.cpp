#include "Themes/Lazer/LazerButtonSystem.h"

#include "EditorScreen.h"
#include "Engine.h"
#include "Font.h"
#include "Graphics.h"
#include "Icons.h"
#include "Lobby.h"
#include "MainMenu.h"
#include "Mouse.h"
#include "OptionsOverlay.h"
#include "Osu.h"
#include "OsuCollectorScreen.h"
#include "OsuDirectScreen.h"
#include "SongBrowser/SongBrowser.h"
#include "SoundEngine.h"
#include "Skin.h"
#include "StudioScreen.h"
#include "Themes/Lazer/OsuColour.h"
#include "UI.h"
#include "UniString.h"
#include "VertexArrayObject.h"

#include <algorithm>

LazerButtonSystem::LazerButtonSystem() {
    this->rebuildButtons();
}

void LazerButtonSystem::setState(State s) {
    if(this->state == s) return;
    this->state = s;
    this->idleTimer = 0.0f;
    this->rebuildButtons();
}

void LazerButtonSystem::rebuildButtons() {
    this->buttons.clear();

    switch(this->state) {
        case State::Initial:
            break;

        case State::TopLevel:
            this->buttons.push_back({"settings", Icons::GEAR, "settings", rgb(85, 85, 85), true, 1.0f, 0.f, 0.f, false, []() {
                                         if(ui && ui->getOptionsOverlay()) ui->getOptionsOverlay()->setVisible(true);
                                     }});
            this->buttons.push_back({"play", Icons::CIRCLE, "play", rgb(102, 68, 204), false, 1.0f, 0.f, 0.f, false, [this]() {
                                         this->setState(State::Play);
                                     }});
            this->buttons.push_back({"edit", Icons::MUSIC, "edit", rgb(238, 170, 0), false, 1.0f, 0.f, 0.f, false, [this]() {
                                         this->setState(State::Edit);
                                     }});
            this->buttons.push_back({"browse", Icons::ARROW_DOWN, "browse", rgb(165, 204, 0), false, 1.0f, 0.f, 0.f, false, []() {
                                         if(ui && ui->getOsuDirectScreen()) ui->setScreen(ui->getOsuDirectScreen());
                                     }});
            this->buttons.push_back({"collector", Icons::TROPHY, "collector", rgb(255, 102, 171), false, 1.0f, 0.f, 0.f, false, []() {
                                         if(ui && ui->getOsuCollectorScreen()) ui->getOsuCollectorScreen()->openFrom(ui->getActiveScreen());
                                     }});
            this->buttons.push_back({"exit", Icons::TIMES, "exit", rgb(238, 51, 153), false, 1.0f, 0.f, 0.f, false, []() {
                                         engine->shutdown();
                                     }});
            break;

        case State::Play:
            this->buttons.push_back({"back", Icons::STEP_BACKWARD, "back", rgb(51, 58, 94), true, 1.0f, 0.f, 0.f, false, [this]() {
                                         this->setState(State::TopLevel);
                                     }});
            this->buttons.push_back({"solo", Icons::USER, "solo", rgb(102, 68, 204), false, 1.0f, 0.f, 0.f, false, []() {
                                         if(ui && ui->getSongBrowser()) ui->setScreen(ui->getSongBrowser());
                                     }});
            this->buttons.push_back({"multi", Icons::GLOBE, "multi", rgb(0, 136, 204), false, 1.0f, 0.f, 0.f, false, [this]() {
                                         this->setState(State::Multi);
                                     }});
            this->buttons.push_back({"collector", Icons::TROPHY, "collector", rgb(255, 102, 171), false, 1.0f, 0.f, 0.f, false, []() {
                                         if(ui && ui->getOsuCollectorScreen()) ui->getOsuCollectorScreen()->openFrom(ui->getActiveScreen());
                                     }});
            break;

        case State::Multi:
            this->buttons.push_back({"back", Icons::STEP_BACKWARD, "back", rgb(51, 58, 94), true, 1.0f, 0.f, 0.f, false, [this]() {
                                         this->setState(State::TopLevel);
                                     }});
            this->buttons.push_back({"lobby", Icons::GLOBE, "lounge", rgb(0, 136, 204), false, 1.0f, 0.f, 0.f, false, []() {
                                         if(ui && ui->getLobby()) ui->setScreen(ui->getLobby());
                                     }});
            break;

        case State::Edit:
            this->buttons.push_back({"back", Icons::STEP_BACKWARD, "back", rgb(51, 58, 94), true, 1.0f, 0.f, 0.f, false, [this]() {
                                         this->setState(State::TopLevel);
                                     }});
            this->buttons.push_back({"editor", Icons::MUSIC, "beatmap editor", rgb(238, 170, 0), false, 1.0f, 0.f, 0.f, false, []() {
                                         if(ui && ui->getEditorScreen()) ui->setScreen(ui->getEditorScreen());
                                     }});
            this->buttons.push_back({"studio", Icons::PLAY, "studio", rgb(165, 204, 0), false, 1.0f, 0.f, 0.f, false, []() {
                                         if(ui && ui->getStudioScreen()) ui->setScreen(ui->getStudioScreen());
                                     }});
            break;
    }
}

void LazerButtonSystem::update(CBaseUIEventCtx &c, float dt, vec2 logoCenter, float logoRadius) {
    const float targetExpand = (this->state == State::Initial) ? 0.0f : 1.0f;
    this->areaExpand += (targetExpand - this->areaExpand) * std::min(1.0f, dt * 12.0f);

    if(this->state != State::Initial) {
        this->idleTimer += dt;
        if(this->idleTimer >= IDLE_RETURN_SECONDS) {
            this->setState(State::Initial);
            return;
        }
    }

    if(this->state == State::Initial || this->buttons.empty()) return;

    const vec2 m = mouse->getPos();
    const float y0 = logoCenter.y - BUTTON_AREA_HEIGHT * 0.5f;
    const float y1 = logoCenter.y + BUTTON_AREA_HEIGHT * 0.5f;

    float leftX = logoCenter.x - logoRadius * 0.65f;
    float rightX = logoCenter.x + logoRadius * 0.65f;
    for(auto &b : this->buttons) {
        const float w = BUTTON_WIDTH * b.widthScale;
        float bx = 0.0f;
        if(b.isLeftSide) {
            leftX -= w;
            bx = leftX;
        } else {
            bx = rightX;
            rightX += w;
        }

        const bool inRect = (m.y >= y0 && m.y <= y1 && m.x >= bx && m.x <= bx + w);
        b.hovered = inRect;
        if(b.hovered) this->idleTimer = 0.0f;

        const float targetScale = b.hovered ? 1.2f : 1.0f;
        b.widthScale += (targetScale - b.widthScale) * std::min(1.0f, dt * 14.0f);
        b.hoverAnim += ((b.hovered ? 1.0f : 0.0f) - b.hoverAnim) * std::min(1.0f, dt * 14.0f);
        b.pressAnim = std::max(0.0f, b.pressAnim - dt * 6.0f);

        if(b.hovered && mouse->isLeftPressed() && !c.mouse_consumed()) {
            b.pressAnim = 1.0f;
            if(osu && osu->getSkin() && osu->getSkin()->s_menu_hit) {
                soundEngine->play(osu->getSkin()->s_menu_hit);
            }
            if(b.onClick) b.onClick();
            c.consume_mouse();
            break;
        }
    }
}

void LazerButtonSystem::drawParallelogram(float x, float y, float w, float h, Color col) {
    auto vao = VertexArrayObject::temp(DrawPrimitive::TRIANGLES);
    const vec2 tl(x + WEDGE_WIDTH, y);
    const vec2 tr(x + w + WEDGE_WIDTH, y);
    const vec2 br(x + w, y + h);
    const vec2 bl(x, y + h);

    vao->addVertex(tl.x, tl.y, 0.0f);
    vao->addColor(col);
    vao->addVertex(tr.x, tr.y, 0.0f);
    vao->addColor(col);
    vao->addVertex(br.x, br.y, 0.0f);
    vao->addColor(col);

    vao->addVertex(tl.x, tl.y, 0.0f);
    vao->addColor(col);
    vao->addVertex(br.x, br.y, 0.0f);
    vao->addColor(col);
    vao->addVertex(bl.x, bl.y, 0.0f);
    vao->addColor(col);

    g->drawVAO(vao.get());
}

void LazerButtonSystem::draw(vec2 logoCenter, float logoRadius, float alpha) {
    if(this->areaExpand <= 0.01f || this->buttons.empty()) return;

    const float h = BUTTON_AREA_HEIGHT * this->areaExpand;
    const float y = logoCenter.y - h * 0.5f;

    // Background strip
    g->setColor(Color(Lazer::OsuColour::Gray(0.15f)).setA(0.85f * alpha * this->areaExpand));
    g->fillRectf(0.0f, y, osu->getVirtScreenWidth(), h);

    McFont *font = osu->getSubTitleFont();
    McFont *iconFont = osu->getFontIcons();
    float leftX = logoCenter.x - logoRadius * 0.65f;
    float rightX = logoCenter.x + logoRadius * 0.65f;

    for(const auto &b : this->buttons) {
        const float pressScale = 1.0f - 0.1f * b.pressAnim;  // 0.9f bounce compression
        const float w = BUTTON_WIDTH * b.widthScale * pressScale;
        float bx = 0.0f;
        if(b.isLeftSide) {
            leftX -= w;
            bx = leftX;
        } else {
            bx = rightX;
            rightX += w;
        }

        const Color col = Color(b.color).setA(alpha * this->areaExpand);
        this->drawParallelogram(bx, y, w, h, col);

        if(b.hoverAnim > 0.01f) {
            g->setBlendMode(DrawBlendMode::ADDITIVE);
            this->drawParallelogram(bx, y, w, h, rgba(1.0f, 1.0f, 1.0f, 0.18f * b.hoverAnim * alpha * this->areaExpand));
            g->setBlendMode(DrawBlendMode::ALPHA);
        }

        g->setColor(Color(Lazer::OsuColour::GrayF).setA(alpha * this->areaExpand));
        if(b.icon != 0 && iconFont) {
            const std::string iconUtf8 = UniString::to_utf8(std::u32string_view{&b.icon, 1});
            const float iw = iconFont->getStringWidth(iconUtf8);
            const float ih = iconFont->getHeight();
            g->pushTransform();
            g->translate(bx + (w + WEDGE_WIDTH - iw) * 0.5f, y + h * 0.42f + ih * 0.25f);
            g->drawString(iconFont, iconUtf8);
            g->popTransform();
        }

        if(font) {
            const float tw = font->getStringWidth(b.label);
            const float th = font->getHeight();
            const float tx = bx + (w + WEDGE_WIDTH - tw) * 0.5f;
            const float ty = y + h * 0.74f + th * 0.25f;
            g->pushTransform();
            g->translate(tx, ty);
            g->drawString(font, b.label);
            g->popTransform();
        }
    }
}
