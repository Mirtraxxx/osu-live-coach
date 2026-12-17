#include "Themes/Lazer/LazerToolbar.h"

#include "Bancho.h"
#include "Chat.h"
#include "Engine.h"
#include "Font.h"
#include "Graphics.h"
#include "Icons.h"
#include "Lobby.h"
#include "MainMenu.h"
#include "Mouse.h"
#include "MusicTrack.h"
#include "NotificationOverlay.h"
#include "OptionsOverlay.h"
#include "Osu.h"
#include "OsuCollectorScreen.h"
#include "OsuDirectScreen.h"
#include "ResourceManager.h"
#include "SongBrowser/SongBrowser.h"
#include "Themes/Lazer/OsuColour.h"
#include "Themes/ThemeManager.h"
#include "TooltipOverlay.h"
#include "UI.h"
#include "UIUserContextMenu.h"
#include "UniString.h"

#include <algorithm>
#include <cstdio>
#include <ctime>

LazerToolbar::LazerToolbar() {
    this->items = {
        {"settings", Icons::GEAR, "", "Settings", false, 0.f, 44.f},
        {"home", Icons::CIRCLE, "", "Home", false, 0.f, 44.f},

        {"beatmaps", Icons::ARROW_DOWN, "", "Beatmap Listing", true, 0.f, 44.f},
        {"collector", Icons::TROPHY, "", "osu!Collector", true, 0.f, 44.f},
        {"chat", Icons::GLOBE, "", "Chat", true, 0.f, 44.f},
        {"userlist", Icons::EYE, "", "Online Users", true, 0.f, 44.f},
        {"music", Icons::MUSIC, "", "Now Playing", true, 0.f, 44.f},
        {"user", Icons::USER, "Guest", "Profile", true, 0.f, 110.f},
        {"clock", 0, "00:00", "Local Time", true, 0.f, 56.f},
        {"notifications", Icons::ARROW_CIRCLE_UP, "", "Notifications", true, 0.f, 44.f},
    };
}

void LazerToolbar::rebuildLayout() {
    const float w = osu->getVirtScreenWidth();
    McFont *font = osu->getSubTitleFont();
    McFont *iconFont = osu->getFontIcons();

    const float iconScale = 0.68f;
    const float textScale = 0.76f;
    for(auto &item : this->items) {
        if(item.id == "user") {
            const float iconW = (iconFont && item.icon != 0)
                                    ? iconFont->getStringWidth(UniString::to_utf8(std::u32string_view{&item.icon, 1})) * iconScale
                                    : 18.0f;
            const float textW = font ? font->getStringWidth(item.label) * textScale : 44.0f;
            item.width = std::max(104.0f, iconW + 8.0f + textW + 24.0f);
        } else if(item.id == "clock") {
            item.width = 66.0f;
        } else {
            item.width = 40.0f;
        }
    }

    float leftX = 4.0f;
    for(auto &item : this->items) {
        if(!item.isRightAligned) {
            item.x = leftX;
            leftX += item.width + 2.0f;
        }
    }

    float rightX = w - 4.0f;
    for(int i = static_cast<int>(this->items.size()) - 1; i >= 0; --i) {
        auto &item = this->items[i];
        if(item.isRightAligned) {
            rightX -= item.width;
            item.x = rightX;
            rightX -= 2.0f;
        }
    }
}

bool LazerToolbar::isMouseOver() const {
    if(!ThemeManager::isLazer() || osu->isInPlayMode()) return false;
    const vec2 m = mouse->getPos();
    return m.y >= 0.0f && m.y <= HEIGHT && m.x >= 0.0f && m.x <= osu->getVirtScreenWidth();
}

void LazerToolbar::update(CBaseUIEventCtx &c) {
    if(!ThemeManager::isLazer() || osu->isInPlayMode()) return;

    this->rebuildLayout();

    // Update clock text
    std::time_t now = std::time(nullptr);
    std::tm tmNow{};
#ifdef _WIN32
    localtime_s(&tmNow, &now);
#else
    localtime_r(&now, &tmNow);
#endif
    char timeBuf[16]{};
    std::snprintf(timeBuf, sizeof(timeBuf), "%02d:%02d", tmNow.tm_hour, tmNow.tm_min);
    for(auto &item : this->items) {
        if(item.id == "clock") {
            item.label = timeBuf;
        } else if(item.id == "user") {
            const auto &uname = BanchoState::get_username();
            item.label = uname.empty() ? "Guest" : uname;
        }
    }

    const vec2 m = mouse->getPos();
    const float dt = static_cast<float>(engine->getFrameTime());
    const bool inBar = (m.y >= this->slideY && m.y <= this->slideY + HEIGHT && m.x >= 0.0f && m.x <= osu->getVirtScreenWidth());
    const bool hideOnInitial = (ui && ui->getActiveScreen() == ui->getMainMenu() && ui->getMainMenu()->isLazerInitialState());
    const float targetSlideY = (hideOnInitial && !(m.y < 8.0f || inBar)) ? -HEIGHT : 0.0f;
    this->slideY += (targetSlideY - this->slideY) * std::min(1.0f, dt * 14.0f);

    const float targetGrad = inBar ? 1.0f : 0.0f;
    this->gradientAlpha += (targetGrad - this->gradientAlpha) * std::min(1.0f, dt * (inBar ? 3.5f : 8.0f));

    for(auto &item : this->items) {
        item.hovered = inBar && (m.x >= item.x && m.x <= item.x + item.width);
        const float target = item.hovered ? 1.0f : 0.0f;
        item.hoverAnim += (target - item.hoverAnim) * std::min(1.0f, dt * 14.0f);
        if(item.hovered) {
            if(mouse->isLeftPressed() && !c.mouse_consumed()) {
                this->onItemClick(item.id);
                c.consume_mouse();
            }
        }
    }

    if(inBar) {
        c.consume_mouse();
    }
}

void LazerToolbar::onItemClick(const std::string &id) {
    if(id == "settings") {
        if(ui && ui->getOptionsOverlay()) {
            ui->getOptionsOverlay()->setVisible(!ui->getOptionsOverlay()->isVisible());
        }
    } else if(id == "home") {
        if(ui && ui->getMainMenu()) {
            ui->setScreen(ui->getMainMenu());
        }
    } else if(id == "beatmaps") {
        if(ui && ui->getOsuDirectScreen()) {
            ui->setScreen(ui->getOsuDirectScreen());
        }
    } else if(id == "collector") {
        if(ui && ui->getOsuCollectorScreen()) {
            ui->getOsuCollectorScreen()->openFrom(ui->getActiveScreen());
        }
    } else if(id == "chat") {
        if(ui && ui->getChat()) {
            ui->getChat()->setVisible(!ui->getChat()->isVisible());
        }
    } else if(id == "userlist") {
        if(ui && ui->getChat()) {
            ui->getChat()->setVisible(!ui->getChat()->isVisible());
        }
    } else if(id == "user") {
        if(ui && ui->getUIUserContextMenuScreen()) {
            ui->getUIUserContextMenuScreen()->open(BanchoState::get_uid(), true);
        }
    } else if(id == "music") {
        if(osu && osu->getMusicTrack()) {
            osu->getMusicTrack()->togglePause();
        }
    } else if(id == "notifications") {
        if(ui && ui->getNotificationOverlay()) {
            ui->getNotificationOverlay()->setVisible(!ui->getNotificationOverlay()->isVisible());
        }
    }
}

void LazerToolbar::draw() {
    if(!ThemeManager::isLazer() || osu->isInPlayMode()) return;

    this->rebuildLayout();
    const float w = osu->getVirtScreenWidth();
    if(this->slideY <= -HEIGHT + 0.5f) return;

    // 80px vertical black drop-gradient below toolbar on hover
    if(this->gradientAlpha > 0.005f) {
        const Color gradTop = rgba(0x000000, 0.7f * this->gradientAlpha);
        const Color gradBot = rgba(0x000000, 0.0f);
        g->fillGradient(0, static_cast<int>(this->slideY + HEIGHT), static_cast<int>(w), 80, gradTop, gradTop, gradBot, gradBot);
    }

    // Base toolbar background: solid Gray(0.1f) (#191919)
    g->setColor(Color(Lazer::OsuColour::Gray(0.1f)).setA(0.98f));
    g->fillRectf(0.0f, this->slideY, w, HEIGHT);

    McFont *font = osu->getSubTitleFont();
    McFont *iconFont = osu->getFontIcons();
    const float iconScale = 0.68f;
    const float textScale = 0.76f;
    const float subScale = 0.56f;
    const ToolbarItem *hoveredItem = nullptr;

    // Runtime display for ToolbarClock (MM:SS)
    const int runSec = static_cast<int>(engine->getTime());
    char runBuf[16]{};
    std::snprintf(runBuf, sizeof(runBuf), "%02d:%02d", (runSec / 60) % 100, runSec % 60);

    for(const auto &item : this->items) {
        if(item.hovered) hoveredItem = &item;

        if(item.hoverAnim > 0.01f) {
            // ToolbarButton.cs: padded Gray(80) additive hover highlight
            g->setBlendMode(DrawBlendMode::ADDITIVE);
            g->setColor(rgba(0x505050, 0.65f * item.hoverAnim));
            g->fillRectf(item.x + 3.0f, this->slideY + 3.0f, item.width - 6.0f, HEIGHT - 6.0f);
            g->setBlendMode(DrawBlendMode::ALPHA);
        }

        // Subtle group separator on the left of key groups
        if(item.id == "user" || item.id == "clock" || item.id == "notifications") {
            g->setColor(rgba(0xFFFFFF, 0.09f));
            g->fillRectf(item.x - 1.0f, this->slideY + 10.0f, 1.0f, HEIGHT - 20.0f);
        }

        const Color fgCol = item.hovered ? Lazer::OsuColour::GrayF : Lazer::OsuColour::GrayC;
        g->setColor(fgCol);

        if(item.id == "clock" && font) {
            const float tw = font->getStringWidth(item.label) * textScale;
            const float rw = font->getStringWidth(runBuf) * subScale;
            g->pushTransform();
            g->scale(textScale, textScale);
            g->translate(item.x + (item.width - tw) * 0.5f, this->slideY + 19.0f);
            g->drawString(font, item.label);
            g->popTransform();

            g->setColor(rgba(0xA0A0A0, 0.75f));
            g->pushTransform();
            g->scale(subScale, subScale);
            g->translate(item.x + (item.width - rw) * 0.5f, this->slideY + 33.0f);
            g->drawString(font, runBuf);
            g->popTransform();
        } else if(item.icon != 0 && iconFont && !item.label.empty() && font) {
            const std::string iconUtf8 = UniString::to_utf8(std::u32string_view{&item.icon, 1});
            const float iw = iconFont->getStringWidth(iconUtf8) * iconScale;
            const float ih = iconFont->getHeight() * iconScale;
            const float tw = font->getStringWidth(item.label) * textScale;
            const float th = font->getHeight() * textScale;
            const float totalW = iw + 7.0f + tw;
            const float startX = item.x + (item.width - totalW) * 0.5f;

            g->pushTransform();
            g->scale(iconScale, iconScale);
            g->translate(startX, this->slideY + (HEIGHT + ih) * 0.5f - 2.0f);
            g->drawString(iconFont, iconUtf8);
            g->popTransform();

            g->pushTransform();
            g->scale(textScale, textScale);
            g->translate(startX + iw + 7.0f, this->slideY + (HEIGHT + th) * 0.5f - 2.0f);
            g->drawString(font, item.label);
            g->popTransform();
        } else if(item.icon != 0 && iconFont) {
            const std::string iconUtf8 = UniString::to_utf8(std::u32string_view{&item.icon, 1});
            const float iw = iconFont->getStringWidth(iconUtf8) * iconScale;
            const float ih = iconFont->getHeight() * iconScale;
            g->pushTransform();
            g->scale(iconScale, iconScale);
            g->translate(item.x + (item.width - iw) * 0.5f, this->slideY + (HEIGHT + ih) * 0.5f - 2.0f);
            g->drawString(iconFont, iconUtf8);
            g->popTransform();
        } else if(font && !item.label.empty()) {
            const float textW = font->getStringWidth(item.label) * textScale;
            const float textH = font->getHeight() * textScale;
            const float tx = item.x + (item.width - textW) * 0.5f;
            const float ty = this->slideY + (HEIGHT + textH) * 0.5f - 2.0f;
            g->pushTransform();
            g->scale(textScale, textScale);
            g->translate(tx, ty);
            g->drawString(font, item.label);
            g->popTransform();
        }
    }

    // ToolbarButton.cs style description under toolbar when hovering an item
    if(hoveredItem != nullptr && font && !hoveredItem->tooltip.empty()) {
        const float tipScale = 0.92f;
        const float tw = font->getStringWidth(hoveredItem->tooltip) * tipScale;
        const float tx = hoveredItem->isRightAligned ? std::max(10.0f, (hoveredItem->x + hoveredItem->width) - tw - 4.0f)
                                                     : std::max(10.0f, hoveredItem->x + 4.0f);
        const float ty = this->slideY + HEIGHT + 24.0f;

        g->setColor(rgba(0x000000, 0.55f));
        g->pushTransform();
        g->scale(tipScale, tipScale);
        g->translate(tx + 1.0f, ty + 1.0f);
        g->drawString(font, hoveredItem->tooltip);
        g->popTransform();

        g->setColor(rgba(0xFFFFFF, 0.95f));
        g->pushTransform();
        g->scale(tipScale, tipScale);
        g->translate(tx, ty);
        g->drawString(font, hoveredItem->tooltip);
        g->popTransform();
    }
}
