#include "LazerButtonSystem.h"

#include "EditorScreen.h"
#include "Engine.h"
#include "Font.h"
#include "Graphics.h"
#include "Icons.h"
#include "Image.h"
#include "Lobby.h"
#include "MainMenu.h"
#include "Mouse.h"
#include "OptionsOverlay.h"
#include "Osu.h"
#include "OsuConVars.h"
#include "OsuCollectorScreen.h"
#include "ResourceManager.h"
#include "Sound.h"
#include "SoundEngine.h"
#include "StudioScreen.h"
#include "OsuDirectScreen.h"
#include "SongBrowser/SongBrowser.h"
#include "UI.h"
#include "UniString.h"
#include "VertexArrayObject.h"

#include <algorithm>
#include <cmath>

namespace {
Sound *loadLazerSound(const char *path, const char *name) {
    return resourceManager->loadSound(path, name, false, true);
}

void playLazerSound(Sound *snd) {
    if(snd != nullptr && snd->isReady()) {
        soundEngine->play(snd, 0.f, 0.f, cv::volume_effects.getFloat());
    }
}

const Image *loadMenuIcon(std::string_view name) {
    if(name.empty() || !resourceManager) return nullptr;
    const std::string resName = fmt::format("LAZER_TOOLBAR_{}", name);
    if(const Image *loaded = resourceManager->getImage(resName)) return loaded;
    return resourceManager->loadImage(fmt::format("lazer_toolbar/{}.png", name), resName, true);
}
}  // namespace

LazerButtonSystem::LazerButtonSystem() {
    this->rebuildButtons();
}

void LazerButtonSystem::triggerBeat() {
    this->beatBounce = 1.0f;
    this->beatTiltDir = !this->beatTiltDir;
}

void LazerButtonSystem::triggerFirstRightButton() {
    for(auto &b : this->buttons) {
        if(!b.isLeftSide && b.onClick) {
            b.pressAnim = 1.0f;
            auto action = b.onClick;
            action();
            return;
        }
    }
}

void LazerButtonSystem::setState(State s) {
    if(this->state == s) return;
    this->state = s;
    this->idleTimer = 0.0f;
    this->rebuildButtons();
}

void LazerButtonSystem::rebuildButtons() {
    this->buttons.clear();
    if(this->state == State::Initial) return;

    auto playHover = []() {
        static Sound *s = loadLazerSound("lazer/button-hover.wav", "LAZER_SND_BTN_HOVER");
        playLazerSound(s);
    };
    (void)playHover;

    if(this->state == State::TopLevel) {
        Button settings;
        settings.id = "settings";
        settings.iconName = "settings";
        settings.icon = Icons::GEAR;
        settings.label = "settings";
        settings.color = rgb(85, 85, 85);
        settings.isLeftSide = true;
        settings.onClick = []() {
            static Sound *s = loadLazerSound("lazer/button-default-select.wav", "LAZER_SND_BTN_DEF");
            playLazerSound(s);
            if(ui && ui->getOptionsOverlay()) ui->getOptionsOverlay()->setVisible(true);
        };
        this->buttons.push_back(settings);

        Button play;
        play.id = "play";
        play.iconName = "play";
        play.icon = Icons::CIRCLE;
        play.label = "play";
        play.color = rgb(102, 68, 204);
        play.onClick = [this]() {
            static Sound *s = loadLazerSound("lazer/button-play-select.wav", "LAZER_SND_BTN_PLAY");
            playLazerSound(s);
            this->setState(State::Play);
        };
        this->buttons.push_back(play);

        Button edit;
        edit.id = "edit";
        edit.iconName = "EditCircle";
        edit.icon = Icons::PAINTBRUSH;
        edit.label = "edit";
        edit.color = rgb(238, 170, 0);
        edit.onClick = [this]() {
            static Sound *s = loadLazerSound("lazer/button-default-select.wav", "LAZER_SND_BTN_DEF");
            playLazerSound(s);
            this->setState(State::Edit);
        };
        this->buttons.push_back(edit);

        Button browse;
        browse.id = "browse";
        browse.iconName = "beatmap";
        browse.icon = Icons::ARROW_DOWN;
        browse.label = "browse";
        browse.color = rgb(165, 204, 0);
        browse.onClick = []() {
            static Sound *s = loadLazerSound("lazer/button-default-select.wav", "LAZER_SND_BTN_DEF");
            playLazerSound(s);
            if(ui && ui->getOsuDirectScreen()) ui->setScreen(ui->getOsuDirectScreen());
        };
        this->buttons.push_back(browse);

        Button collector;
        collector.id = "collector";
        collector.iconName = "collections";
        collector.icon = Icons::TROPHY;
        collector.label = "collector";
        collector.color = rgb(255, 102, 171);
        collector.onClick = []() {
            static Sound *s = loadLazerSound("lazer/button-default-select.wav", "LAZER_SND_BTN_DEF");
            playLazerSound(s);
            if(ui && ui->getOsuCollectorScreen()) ui->getOsuCollectorScreen()->openFrom(ui->getActiveScreen());
        };
        this->buttons.push_back(collector);

        Button exitBtn;
        exitBtn.id = "exit";
        exitBtn.iconName = "cross";
        exitBtn.icon = Icons::TIMES;
        exitBtn.label = "exit";
        exitBtn.color = rgb(238, 51, 153);
        exitBtn.onClick = []() {
            static Sound *s = loadLazerSound("lazer/button-default-select.wav", "LAZER_SND_BTN_DEF");
            playLazerSound(s);
            engine->shutdown();
        };
        this->buttons.push_back(exitBtn);
    } else if(this->state == State::Play) {
        Button back;
        back.id = "back";
        back.iconName = "LeftCircle";
        back.icon = Icons::STEP_BACKWARD;
        back.label = "back";
        back.color = rgb(51, 58, 94);
        back.isLeftSide = true;
        back.onClick = [this]() {
            static Sound *s = loadLazerSound("lazer/back-to-top.wav", "LAZER_SND_BACK_TOP");
            playLazerSound(s);
            this->setState(State::TopLevel);
        };
        this->buttons.push_back(back);

        Button solo;
        solo.id = "solo";
        solo.iconName = "solo";
        solo.icon = Icons::USER;
        solo.label = "solo";
        solo.color = rgb(102, 68, 204);
        solo.onClick = []() {
            static Sound *s = loadLazerSound("lazer/button-play-select.wav", "LAZER_SND_BTN_PLAY");
            playLazerSound(s);
            if(ui && ui->getSongBrowser()) ui->setScreen(ui->getSongBrowser());
        };
        this->buttons.push_back(solo);

        Button multi;
        multi.id = "multi";
        multi.iconName = "multi";
        multi.icon = Icons::GLOBE;
        multi.label = "multi";
        multi.color = rgb(94, 63, 186);
        multi.onClick = [this]() {
            static Sound *s = loadLazerSound("lazer/button-default-select.wav", "LAZER_SND_BTN_DEF");
            playLazerSound(s);
            this->setState(State::Multi);
        };
        this->buttons.push_back(multi);

        Button collector;
        collector.id = "collector";
        collector.iconName = "collections";
        collector.icon = Icons::TROPHY;
        collector.label = "collector";
        collector.color = rgb(255, 102, 171);
        collector.onClick = []() {
            static Sound *s = loadLazerSound("lazer/button-default-select.wav", "LAZER_SND_BTN_DEF");
            playLazerSound(s);
            if(ui && ui->getOsuCollectorScreen()) ui->getOsuCollectorScreen()->openFrom(ui->getActiveScreen());
        };
        this->buttons.push_back(collector);
    } else if(this->state == State::Multi) {
        Button back;
        back.id = "back";
        back.iconName = "LeftCircle";
        back.icon = Icons::STEP_BACKWARD;
        back.label = "back";
        back.color = rgb(51, 58, 94);
        back.isLeftSide = true;
        back.onClick = [this]() {
            static Sound *s = loadLazerSound("lazer/back-to-top.wav", "LAZER_SND_BACK_TOP");
            playLazerSound(s);
            this->setState(State::Play);
        };
        this->buttons.push_back(back);

        Button lounge;
        lounge.id = "lounge";
        lounge.iconName = "multi";
        lounge.icon = Icons::GLOBE;
        lounge.label = "lounge";
        lounge.color = rgb(94, 63, 186);
        lounge.onClick = []() {
            static Sound *s = loadLazerSound("lazer/button-play-select.wav", "LAZER_SND_BTN_PLAY");
            playLazerSound(s);
            if(ui && ui->getLobby()) ui->setScreen(ui->getLobby());
        };
        this->buttons.push_back(lounge);
    } else if(this->state == State::Edit) {
        Button back;
        back.id = "back";
        back.iconName = "LeftCircle";
        back.icon = Icons::STEP_BACKWARD;
        back.label = "back";
        back.color = rgb(51, 58, 94);
        back.isLeftSide = true;
        back.onClick = [this]() {
            static Sound *s = loadLazerSound("lazer/back-to-top.wav", "LAZER_SND_BACK_TOP");
            playLazerSound(s);
            this->setState(State::TopLevel);
        };
        this->buttons.push_back(back);

        Button editor;
        editor.id = "editor";
        editor.iconName = "EditCircle";
        editor.icon = Icons::MUSIC;
        editor.label = "editor";
        editor.color = rgb(238, 170, 0);
        editor.onClick = []() {
            static Sound *s = loadLazerSound("lazer/button-play-select.wav", "LAZER_SND_BTN_PLAY");
            playLazerSound(s);
            if(ui && ui->getEditorScreen()) ui->setScreen(ui->getEditorScreen());
        };
        this->buttons.push_back(editor);

        Button studio;
        studio.id = "studio";
        studio.iconName = "play";
        studio.icon = Icons::PLAY;
        studio.label = "studio";
        studio.color = rgb(220, 160, 0);
        studio.onClick = []() {
            static Sound *s = loadLazerSound("lazer/button-play-select.wav", "LAZER_SND_BTN_PLAY");
            playLazerSound(s);
            if(ui && ui->getStudioScreen()) ui->setScreen(ui->getStudioScreen());
        };
        this->buttons.push_back(studio);
    }
}

float LazerButtonSystem::buttonWidth(vec2 center, float radius) const {
    // Reserve enough space for one hovered button and both slanted ends.
    const float right = osu->getVirtScreenWidth() - center.x - radius + 25.f - 2.5f * WEDGE_WIDTH;
    const float left = (center.x - radius + 25.f) / 1.5f - WEDGE_WIDTH;
    const float count = static_cast<float>(buttons.empty() ? 0 : buttons.size() - 1);
    return std::max(1.f, std::min({BUTTON_WIDTH * osu->getVirtScreenHeight() / 720.f, left, right / (count + .5f)}));
}

void LazerButtonSystem::update(CBaseUIEventCtx &c, float dt, vec2 logoCenter, float logoRadius) {
    const float targetExpand = (this->state == State::Initial) ? 0.0f : 1.0f;
    this->areaExpand += (targetExpand - this->areaExpand) * std::min(1.0f, dt * 14.0f);
    this->beatBounce = std::max(0.0f, this->beatBounce - dt * 6.0f);

    if(this->state == State::Initial) return;

    this->idleTimer += dt;
    if(this->idleTimer >= IDLE_RETURN_SECONDS) {
        static Sound *s = loadLazerSound("lazer/back-to-logo.wav", "LAZER_SND_BACK_LOGO");
        playLazerSound(s);
        this->setState(State::Initial);
        return;
    }

    const vec2 mousePos = mouse->getPos();
    const float width = buttonWidth(logoCenter, logoRadius);
    const float areaH = std::min(BUTTON_AREA_HEIGHT * osu->getVirtScreenHeight() / 720.f, width * .95f) * this->areaExpand;
    const float topY = logoCenter.y - areaH * 0.5f;
    const float botY = topY + areaH;
    const float tuck = 25.0f;

    float rightX = logoCenter.x + logoRadius - tuck;
    bool firstRight = true;

    for(auto &b : this->buttons) {
        float bx = 0.0f;
        float bw = width * b.widthScale;
        if(b.isLeftSide) {
            bw = (width + WEDGE_WIDTH) * b.widthScale;
            bx = (logoCenter.x - logoRadius + tuck) - bw;
        } else {
            if(firstRight) {
                bw = (width + WEDGE_WIDTH) * b.widthScale;
                firstRight = false;
            }
            bx = rightX;
            rightX += bw;
        }

        const bool inY = (mousePos.y >= topY && mousePos.y <= botY);
        const float skew = WEDGE_WIDTH * (1.f - (mousePos.y - topY) / std::max(areaH, 1.f));
        const bool inX = mousePos.x >= bx + skew && mousePos.x < bx + bw + skew;
        const bool nowHovered = inX && inY && this->areaExpand > 0.5f;

        if(nowHovered && !b.hovered) {
            static Sound *s = loadLazerSound("lazer/button-hover.wav", "LAZER_SND_BTN_HOVER");
            playLazerSound(s);
            this->idleTimer = 0.0f;
        }
        b.hovered = nowHovered;

        const float targetScale = b.hovered ? 1.5f : 1.0f;
        b.widthScale += (targetScale - b.widthScale) * std::min(1.0f, dt * 14.0f);
        b.hoverAnim += ((b.hovered ? 1.0f : 0.0f) - b.hoverAnim) * std::min(1.0f, dt * 14.0f);
        b.pressAnim = std::max(0.0f, b.pressAnim - dt * 4.5f);

        if(b.hovered && mouse->isLeftPressed() && !c.mouse_consumed()) {
            b.pressAnim = 1.0f;
            this->idleTimer = 0.0f;
            c.consume_mouse();
            if(auto action = b.onClick) action();
            return;
        }
    }
}

void LazerButtonSystem::drawParallelogram(float x, float y, float w, float h, Color col) {
    // 1.25px horizontal vertex-alpha feather along both slanted edges keeps diagonals smooth without MSAA.
    const float slopeLen = std::hypot(WEDGE_WIDTH, h);
    const float aa = (h > 0.0f && slopeLen > 0.0f) ? 1.25f * (slopeLen / h) : 1.25f;
    const Color clear = rgba(col.r, col.g, col.b, 0.0f);

    const float tl = x + WEDGE_WIDTH;
    const float tr = x + w + WEDGE_WIDTH;
    const float bl = x;
    const float br = x + w;

    auto vao = VertexArrayObject::temp(DrawPrimitive::TRIANGLES);
    auto addQuad = [&](float x0, float y0, Color c0, float x1, float y1, Color c1,
                       float x2, float y2, Color c2, float x3, float y3, Color c3) {
        vao->addVertex(x0, y0, 0.0f); vao->addColor(c0);
        vao->addVertex(x1, y1, 0.0f); vao->addColor(c1);
        vao->addVertex(x2, y2, 0.0f); vao->addColor(c2);
        vao->addVertex(x2, y2, 0.0f); vao->addColor(c2);
        vao->addVertex(x1, y1, 0.0f); vao->addColor(c1);
        vao->addVertex(x3, y3, 0.0f); vao->addColor(c3);
    };

    // Main solid body
    addQuad(tl, y, col, tr, y, col, bl, y + h, col, br, y + h, col);
    // Feathered left slanted edge
    addQuad(tl - aa, y, clear, tl, y, col, bl - aa, y + h, clear, bl, y + h, col);
    // Feathered right slanted edge
    addQuad(tr, y, col, tr + aa, y, clear, br, y + h, col, br + aa, y + h, clear);
    g->drawVAO(vao.get());
}

void LazerButtonSystem::draw(vec2 logoCenter, float logoRadius, float alpha) {
    if(this->areaExpand <= 0.01f || alpha <= 0.001f) return;

    const float screenW = static_cast<float>(osu->getVirtScreenWidth());
    const float width = buttonWidth(logoCenter, logoRadius);
    const float areaH = std::min(BUTTON_AREA_HEIGHT * osu->getVirtScreenHeight() / 720.f, width * .95f) * this->areaExpand;
    const float topY = logoCenter.y - areaH * 0.5f;

    // 1. Opaque #323232 ButtonArea strip
    g->setColor(rgba(0x323232, alpha));
    g->fillRectf(0.0f, topY, screenW, areaH);

    // 2. Buttons
    const float tuck = 25.0f;
    float rightX = logoCenter.x + logoRadius - tuck;
    bool firstRight = true;

    McFont *font = osu->getLazerFontSemi();
    // These marks reach 51px at 1080p. Keep the shared toolbar and Neomod atlas unchanged.
    McFont *iconFont = resourceManager->getFont("FONT_LAZER_MENU_ICONS");
    if(!iconFont) iconFont = resourceManager->loadFont("forkawesome", "FONT_LAZER_MENU_ICONS", Icons::icons, 64, true, 96);

    for(const auto &b : this->buttons) {
        float bx = 0.0f;
        float bw = width * b.widthScale;
        float contentCenterX = 0.0f;

        if(b.isLeftSide) {
            bw = (width + WEDGE_WIDTH) * b.widthScale;
            bx = (logoCenter.x - logoRadius + tuck) - bw;
            contentCenterX = bx + (bw - WEDGE_WIDTH) * 0.5f;
        } else {
            bx = rightX;
            if(firstRight) {
                bw = (width + WEDGE_WIDTH) * b.widthScale;
                contentCenterX = bx + WEDGE_WIDTH + (bw - WEDGE_WIDTH) * 0.5f;
                firstRight = false;
            } else {
                contentCenterX = bx + bw * 0.5f;
            }
            rightX += bw;
        }

        // Multi-step soft left-edge drop shadow
        this->drawParallelogram(bx - 12.0f, topY, 4.0f, areaH, rgba(0x000000, 0.05f * alpha));
        this->drawParallelogram(bx - 8.0f, topY, 4.0f, areaH, rgba(0x000000, 0.11f * alpha));
        this->drawParallelogram(bx - 4.0f, topY, 4.0f, areaH, rgba(0x000000, 0.19f * alpha));

        // Main parallelogram
        Color col = b.color;
        if(b.hoverAnim > 0.01f) {
            const float boost = 1.0f + 0.14f * b.hoverAnim;
            col = rgba(
                static_cast<u8>(std::min(255.0f, col.r * boost)),
                static_cast<u8>(std::min(255.0f, col.g * boost)),
                static_cast<u8>(std::min(255.0f, col.b * boost)),
                alpha
            );
        } else {
            col = col.setA(alpha);
        }
        this->drawParallelogram(bx, topY, bw, areaH, col);

        // Additive white flash on click
        if(b.pressAnim > 0.01f) {
            g->setBlendMode(DrawBlendMode::ADDITIVE);
            this->drawParallelogram(bx, topY, bw, areaH, rgba(0xFFFFFF, 0.9f * b.pressAnim * alpha));
            g->setBlendMode(DrawBlendMode::ALPHA);
        }

        // Icon + Label with crisp osu!lazer proportions & drop shadow
        const float bounceY = -this->beatBounce * 3.0f;
        const Image *png = loadMenuIcon(b.iconName);
        if(png && png->isReady() && png->getWidth() > 0 && png->getHeight() > 0) {
            const float targetDim = areaH * 0.34f;
            const float maxDim = static_cast<float>(std::max(png->getWidth(), png->getHeight()));
            const float s = targetDim / maxDim;
            const float icx = contentCenterX + WEDGE_WIDTH * 0.5f;
            const float icy = topY + areaH * 0.36f + bounceY;

            g->setColor(rgba(0x000000, 0.45f * alpha));
            g->pushTransform();
            g->scale(s, s);
            g->translate(icx + 1.5f, icy + 1.5f);
            g->drawImage(png);
            g->popTransform();

            g->setColor(rgba(0xFFFFFF, alpha));
            g->pushTransform();
            g->scale(s, s);
            g->translate(icx, icy);
            g->drawImage(png);
            g->popTransform();
        } else if(iconFont != nullptr && b.icon != 0) {
            const std::string iconStr = UniString::to_utf8(std::u32string_view{&b.icon, 1});
            const auto ink = iconFont->getStringInkBounds(iconStr);
            if(!ink) continue;
            const float iconScale = areaH * .34f / std::max(ink->bottom - ink->top, ink->right - ink->left);
            const float ix = contentCenterX + WEDGE_WIDTH * .5f - (ink->left + ink->right) * iconScale * .5f;
            const float iy = topY + areaH * .36f - (ink->top + ink->bottom) * iconScale * .5f + bounceY;

            g->setColor(rgba(0x000000, 0.45f * alpha));
            g->pushTransform();
            g->scale(iconScale, iconScale);
            g->translate(ix + 1.5f, iy + 1.5f);
            g->drawString(iconFont, iconStr);
            g->popTransform();

            g->setColor(rgba(0xFFFFFF, alpha));
            g->pushTransform();
            g->scale(iconScale, iconScale);
            g->translate(ix, iy);
            g->drawString(iconFont, iconStr);
            g->popTransform();
        }

        if(font != nullptr && !b.label.empty()) {
            const float labelScale = std::min(areaH * .17f / font->getHeight(),
                                              width * .86f / std::max(1.f, (float)font->getStringWidth(b.label)));
            const std::string &labelStr = b.label;
            const auto ink = font->getStringInkBounds(labelStr);
            if(!ink) continue;
            const float tx = contentCenterX + WEDGE_WIDTH * .5f - (ink->left + ink->right) * labelScale * .5f;
            const float ty = topY + areaH * .76f - (ink->top + ink->bottom) * labelScale * .5f;

            g->setColor(rgba(0x000000, 0.45f * alpha));
            g->pushTransform();
            g->scale(labelScale, labelScale);
            g->translate(tx + 1.5f, ty + 1.5f);
            g->drawString(font, labelStr);
            g->popTransform();

            g->setColor(rgba(0xFFFFFF, alpha));
            g->pushTransform();
            g->scale(labelScale, labelScale);
            g->translate(tx, ty);
            g->drawString(font, labelStr);
            g->popTransform();
        }
    }
}
