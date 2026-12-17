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
    this->initialized = true;
}

void LazerToolbar::rebuildLayout() {
    const float w = osu->getVirtScreenWidth();
    float leftX = 6.0f;
    for(auto &item : this->items) {
        if(!item.isRightAligned) {
            item.x = leftX;
            leftX += item.width + 2.0f;
        }
    }

    float rightX = w - 6.0f;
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
    const bool inBar = (m.y >= 0.0f && m.y <= HEIGHT && m.x >= 0.0f && m.x <= osu->getVirtScreenWidth());
    const float dt = static_cast<float>(engine->getFrameTime());

    this->hoveredTooltip.clear();
    for(auto &item : this->items) {
        item.hovered = inBar && (m.x >= item.x && m.x <= item.x + item.width);
        const float target = item.hovered ? 1.0f : 0.0f;
        item.hoverAnim += (target - item.hoverAnim) * std::min(1.0f, dt * 14.0f);
        if(item.hovered) {
            this->hoveredTooltip = item.tooltip;
            if(ui && ui->getTooltipOverlay()) {
                ui->getTooltipOverlay()->begin();
                ui->getTooltipOverlay()->addLine(item.tooltip);
                ui->getTooltipOverlay()->end();
            }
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

    // Base toolbar background: Gray(0.1f)
    g->setColor(Color(Lazer::OsuColour::Gray(0.1f)).setA(0.95f));
    g->fillRectf(0.0f, 0.0f, w, HEIGHT);

    // Subtle bottom accent line
    g->setColor(Color(Lazer::OsuColour::Pink).setA(0.35f));
    g->fillRectf(0.0f, HEIGHT - 1.5f, w, 1.5f);

    McFont *font = osu->getSubTitleFont();
    McFont *iconFont = osu->getFontIcons();
    for(const auto &item : this->items) {
        if(item.hoverAnim > 0.01f) {
            const Color topCol = Color(Lazer::OsuColour::Gray(0.25f)).setA(0.55f * item.hoverAnim);
            const Color botCol = Color(Lazer::OsuColour::Pink).setA(0.25f * item.hoverAnim);
            g->fillGradient(static_cast<int>(item.x), 0, static_cast<int>(item.width), static_cast<int>(HEIGHT), topCol,
                            topCol, botCol, botCol);
        }

        const Color fgCol = item.hovered ? Lazer::OsuColour::GrayF : Lazer::OsuColour::GrayC;
        g->setColor(fgCol);

        if(item.icon != 0 && iconFont && !item.label.empty() && font) {
            const std::string iconUtf8 = UniString::to_utf8(std::u32string_view{&item.icon, 1});
            const float iw = iconFont->getStringWidth(iconUtf8);
            const float ih = iconFont->getHeight();
            const float tw = font->getStringWidth(item.label);
            const float th = font->getHeight();
            const float totalW = iw + 6.0f + tw;
            const float startX = item.x + (item.width - totalW) * 0.5f;

            g->pushTransform();
            g->translate(startX, (HEIGHT + ih) * 0.5f - 2.0f);
            g->drawString(iconFont, iconUtf8);
            g->popTransform();

            g->pushTransform();
            g->translate(startX + iw + 6.0f, (HEIGHT + th) * 0.5f - 2.0f);
            g->drawString(font, item.label);
            g->popTransform();
        } else if(item.icon != 0 && iconFont) {
            const std::string iconUtf8 = UniString::to_utf8(std::u32string_view{&item.icon, 1});
            const float iw = iconFont->getStringWidth(iconUtf8);
            const float ih = iconFont->getHeight();
            g->pushTransform();
            g->translate(item.x + (item.width - iw) * 0.5f, (HEIGHT + ih) * 0.5f - 2.0f);
            g->drawString(iconFont, iconUtf8);
            g->popTransform();
        } else if(font && !item.label.empty()) {
            const float textW = font->getStringWidth(item.label);
            const float textH = font->getHeight();
            const float tx = item.x + (item.width - textW) * 0.5f;
            const float ty = (HEIGHT + textH) * 0.5f - 2.0f;
            g->pushTransform();
            g->translate(tx, ty);
            g->drawString(font, item.label);
            g->popTransform();
        }
    }
}
