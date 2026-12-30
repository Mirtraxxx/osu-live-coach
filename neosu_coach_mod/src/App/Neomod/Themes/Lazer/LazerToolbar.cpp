#include "Themes/Lazer/LazerToolbar.h"

#include "BackgroundImageHandler.h"
#include "Bancho.h"
#include "BanchoUsers.h"
#include "BeatmapInterface.h"
#include "Chat.h"
#include "DashboardActivityFormat.h"
#include "DatabaseBeatmap.h"
#include "EditorScreen.h"
#include "Engine.h"
#include "Environment.h"
#include "Font.h"
#include "Graphics.h"
#include "Icons.h"
#include "Image.h"
#include "Lobby.h"
#include "MainMenu.h"
#include "Mouse.h"
#include "MusicTrack.h"
#include "NotificationOverlay.h"
#include "OptionsOverlay.h"
#include "Osu.h"
#include "OsuCollectorScreen.h"
#include "OsuConVars.h"
#include "OsuDirectScreen.h"
#include "Paths.h"
#include "ResourceManager.h"
#include "RoomScreen.h"
#include "SongBrowser/SongBrowser.h"
#include "SpectatorScreen.h"
#include "Themes/Lazer/LazerNotificationHistory.h"
#include "Themes/Lazer/OsuColour.h"
#include "Themes/ThemeManager.h"
#include "ThumbnailManager.h"
#include "TooltipOverlay.h"
#include "UI.h"
#include "UIUserContextMenu.h"
#include "UniString.h"
#include "UpdateHandler.h"
#include "UserStatsScreen.h"
#include "VertexArrayObject.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <ctime>

namespace {
const Image *loadToolbarIcon(std::string_view iconName) {
    if(iconName.empty() || !resourceManager) return nullptr;
    const std::string resName = fmt::format("LAZER_TOOLBAR_{}", iconName);
    if(const Image *loaded = resourceManager->getImage(resName)) return loaded;
    return resourceManager->loadImage(fmt::format("lazer_toolbar/{}.png", iconName), resName, true);
}

void drawRoundedTexture(float x, float y, float w, float h, float radius, const Image *img, Color tint = Colors::WHITE) {
    if(!img || !img->isReady() || img->getWidth() <= 0 || img->getHeight() <= 0 || w <= 1.f || h <= 1.f) return;

    const float ratio = (w / h) / (static_cast<float>(img->getWidth()) / static_cast<float>(img->getHeight()));
    const float cropU = std::min(1.f, ratio);
    const float cropV = std::min(1.f, 1.f / ratio);
    const float r = std::min(radius, std::min(w, h) * 0.5f);
    constexpr int segments = 8;
    constexpr float quarterTurn = 1.57079632679f;

    auto vao = VertexArrayObject::temp(DrawPrimitive::TRIANGLES);
    const auto vertex = [&](vec2 p) {
        const float u = std::clamp(p.x / w, 0.f, 1.f);
        const float v = std::clamp(p.y / h, 0.f, 1.f);
        vao->addVertex(x + p.x, y + p.y, 0.f);
        vao->addColor(tint);
        vao->addTexcoord(0.5f + (u - 0.5f) * cropU, 0.5f + (v - 0.5f) * cropV);
    };
    const auto edge = [&](int i) {
        const vec2 centers[]{{w - r, r}, {w - r, h - r}, {r, h - r}, {r, r}};
        const int corner = i / (segments + 1);
        const float angle = (corner - 1 + static_cast<float>(i % (segments + 1)) / segments) * quarterTurn;
        return centers[corner] + vec2(std::cos(angle), std::sin(angle)) * r;
    };

    constexpr int count = 4 * (segments + 1);
    for(int i = 0; i < count; ++i) {
        const int next = (i + 1) % count;
        vertex(vec2(w * 0.5f, h * 0.5f));
        vertex(edge(i));
        vertex(edge(next));
    }

    img->bind();
    g->drawVAO(vao.get());
    img->unbind();
}

void drawToolbarRect(float x, float y, float w, float h, Color color, float radius) {
    if(w <= 0.f || h <= 0.f) return;
    g->setColor(color);
    g->fillRectf(Graphics::FillRectOptions{
        .x = x, .y = y, .width = w, .height = h, .cornerRadius = std::min(radius, std::min(w, h) * 0.5f)});
}

std::string fitText(McFont *font, const std::string &text, float scale, float maxW) {
    if(!font || text.empty() || maxW <= 6.f) return {};
    if(font->getStringWidth(text) * scale <= maxW) return text;
    const float dotsW = font->getStringWidth("...") * scale;
    if(dotsW >= maxW) return {};
    size_t len = text.size();
    while(len > 0) {
        --len;
        while(len > 0 && (static_cast<unsigned char>(text[len]) & 0xC0) == 0x80) --len;
        std::string cand = text.substr(0, len);
        while(!cand.empty() && cand.back() == ' ') cand.pop_back();
        cand.append("...");
        if(font->getStringWidth(cand) * scale <= maxW) return cand;
    }
    return {};
}

void drawTextLeft(McFont *font, std::string_view text, float scale, float x, float cy, Color col) {
    if(!font || text.empty()) return;
    const auto ink = font->getStringInkBounds(text);
    if(!ink) return;
    g->setColor(col);
    g->pushTransform();
    g->scale(scale, scale);
    g->translate(x - ink->left * scale, cy - (ink->top + ink->bottom) * scale * 0.5f);
    g->drawString(font, text);
    g->popTransform();
}

void drawTextCenter(McFont *font, std::string_view text, float scale, float cx, float cy, Color col) {
    if(!font || text.empty()) return;
    const auto ink = font->getStringInkBounds(text);
    if(!ink) return;
    g->setColor(col);
    g->pushTransform();
    g->scale(scale, scale);
    g->translate(cx - (ink->left + ink->right) * scale * 0.5f, cy - (ink->top + ink->bottom) * scale * 0.5f);
    g->drawString(font, text);
    g->popTransform();
}

bool drawIconCentered(const Image *img, float cx, float cy, float targetSize, Color tint) {
    if(!img || !img->isReady() || img->getWidth() <= 0 || img->getHeight() <= 0) return false;
    const float maxDim = static_cast<float>(std::max(img->getWidth(), img->getHeight()));
    const float s = targetSize / maxDim;
    g->setColor(tint);
    g->pushTransform();
    g->scale(s, s);
    g->translate(cx, cy);
    g->drawImage(img);
    g->popTransform();
    return true;
}

Color toneColor(Lazer::DashboardActivity::Tone tone) {
    using enum Lazer::DashboardActivity::Tone;
    switch(tone) {
        case Playing: return rgb(0x88B300);
        case Multiplayer: return rgb(0x66CCFF);
        case Watching: return rgb(0x5AC8FA);
        case Editing: return rgb(0xB17CFF);
        case Paused: return rgb(0xF5B841);
        case Listening: return rgb(0xA688FA);
        default: return rgb(0x7A727E);
    }
}
}  // namespace

LazerToolbar::LazerToolbar() {
    // Matches osu.Game/Overlays/Toolbar/Toolbar.cs layout and official OsuIcon mapping
    this->items = {
        {"settings", "settings", Icons::GEAR, "", "Settings", "Change your settings", "Ctrl+O", false, 0.f, 40.f},
        {"home", "home", Icons::CIRCLE, "", "Home", "Return to main menu", "Home", false, 0.f, 56.f},
        {"ruleset_osu", "RulesetOsu", Icons::CIRCLE, "", "osu!", "Click the circles", "", false, 0.f, 44.f},

        {"beatmaps", "beatmap", Icons::ARROW_DOWN, "", "Beatmap Listing", "Browse and download beatmaps", "Ctrl+B",
         true, 0.f, 40.f},
        {"collector", "collections", Icons::TROPHY, "", "osu!Collector", "Browse community collections", "", true, 0.f,
         40.f},
        {"chat", "chat", Icons::GLOBE, "", "Chat", "Join osu! chat", "F8", true, 0.f, 40.f},
        {"userlist", "global", Icons::EYE, "", "Dashboard", "See who is currently online", "F9", true, 0.f, 40.f},
        {"music", "music", Icons::MUSIC, "", "Now Playing", "Music player & track controls", "", true, 0.f, 40.f},
        {"user", "player", Icons::USER, "Guest", "Profile", "View your profile & account", "", true, 0.f, 120.f},
        {"clock", "", 0, "00:00", "Local Time", "Local clock & session runtime", "", true, 0.f, 66.f},
        {"notifications", "notification", Icons::ARROW_CIRCLE_UP, "", "Notifications", "View recent notifications", "",
         true, 0.f, 40.f},
    };
}

LazerToolbar::~LazerToolbar() {
    if(this->userAvatarThumb && osu && osu->getThumbnailManager()) {
        osu->getThumbnailManager()->discard_image(*this->userAvatarThumb);
    }
}

void LazerToolbar::syncUserAvatar() {
    if(!osu || !osu->getThumbnailManager()) return;
    const i32 uid = BanchoState::is_online() ? BanchoState::get_uid() : 0;
    const std::string endpoint = BanchoState::endpoint;

    if(uid <= 0 || endpoint.empty()) {
        if(this->userAvatarThumb) {
            osu->getThumbnailManager()->discard_image(*this->userAvatarThumb);
            this->userAvatarThumb.reset();
        }
        this->cachedAvatarUid = 0;
        this->cachedAvatarEndpoint.clear();
        return;
    }

    if(uid == this->cachedAvatarUid && endpoint == this->cachedAvatarEndpoint && this->userAvatarThumb) return;

    if(this->userAvatarThumb) {
        osu->getThumbnailManager()->discard_image(*this->userAvatarThumb);
    }
    this->cachedAvatarUid = uid;
    this->cachedAvatarEndpoint = endpoint;
    this->userAvatarThumb = std::make_unique<ThumbIdentifier>(ThumbIdentifier{
        .save_path = fmt::format("{}/avatars/{}/{}", Mc::Paths::cache(), endpoint, uid),
        .download_url = fmt::format("a.{}/{:d}", endpoint, uid),
        .id = uid});
    osu->getThumbnailManager()->request_image(*this->userAvatarThumb);
}

bool LazerToolbar::isItemActive(const std::string &id) const {
    if(!ui) return false;
    if(id == "settings") return ui->getOptionsOverlay() && ui->getOptionsOverlay()->isVisible();
    if(id == "ruleset_osu") return true;
    if(id == "beatmaps") return ui->getActiveScreen() == ui->getOsuDirectScreen();
    if(id == "collector") return ui->getActiveScreen() == ui->getOsuCollectorScreen();
    if(id == "chat") {
        auto *chat = ui->getChat();
        return chat && chat->isVisible() && (!chat->user_list || !chat->user_list->isVisible());
    }
    if(id == "userlist") {
        auto *chat = ui->getChat();
        return chat && chat->isVisible() && chat->user_list && chat->user_list->isVisible();
    }
    if(id == "music") return this->activePopover == Popover::NowPlaying;
    if(id == "user") return this->activePopover == Popover::Profile;
    if(id == "notifications") return this->activePopover == Popover::Notifications;
    return false;
}

McRect LazerToolbar::getPopoverRect() const {
    const float w = osu->getVirtScreenWidth();
    const float h = osu->getVirtScreenHeight();
    const float top = this->slideY + HEIGHT;

    if(this->activePopover == Popover::NowPlaying) {
        // NowPlayingOverlay.cs: player_width = 400, player_height = 130, margin = 10
        constexpr float pw = 400.f, ph = 130.f;
        return McRect(std::max(10.f, w - pw - 10.f), top + 10.f, pw, ph);
    }
    if(this->activePopover == Popover::Profile) {
        constexpr float pw = 330.f, ph = 296.f;
        return McRect(std::max(12.f, w - pw - 10.f), top + 8.f, pw, ph);
    }
    if(this->activePopover == Popover::Notifications) {
        constexpr float pw = 330.f;
        return McRect(std::max(0.f, w - pw), top, pw, std::max(120.f, h - top));
    }
    return {};
}

void LazerToolbar::rebuildLayout() {
    const float w = osu->getVirtScreenWidth();
    McFont *font = osu->getLazerFontSemi();
    if(!font || font->getHeight() <= 0.f) return;

    const float textScale = 14.f / font->getHeight();
    for(auto &item : this->items) {
        if(item.id == "home") {
            item.width = HEIGHT * 1.4f;  // ToolbarHomeButton.cs: ButtonContent.Width *= 1.4f
        } else if(item.id == "ruleset_osu") {
            item.width = 44.0f;
        } else if(item.id == "user") {
            const float textW = font->getStringWidth(item.label) * textScale;
            item.width = std::max(108.0f, textW + 32.0f + 26.0f);
        } else if(item.id == "clock") {
            item.width = 66.0f;
        } else {
            item.width = HEIGHT;
        }
    }

    float leftX = 2.0f;
    for(auto &item : this->items) {
        if(!item.isRightAligned) {
            item.x = leftX;
            leftX += item.width;
            if(item.id == "home") leftX += 6.0f;
        }
    }

    float rightX = w - 2.0f;
    for(int i = static_cast<int>(this->items.size()) - 1; i >= 0; --i) {
        auto &item = this->items[i];
        if(item.isRightAligned) {
            rightX -= item.width;
            item.x = rightX;
        }
    }
}

McRect LazerToolbar::getUpdateToastRect() const {
    const float w = osu->getVirtScreenWidth();
    const float top = std::max(0.f, this->slideY + HEIGHT);
    constexpr float tw = 340.f, th = 68.f;
    return McRect(std::max(12.f, w - tw - 16.f), top + 14.f, tw, th);
}

void LazerToolbar::activateUpdateNotification() {
    if(!osu || !osu->getUpdateHandler()) return;
    using enum UpdateHandler::STATUS;
    auto *uh = osu->getUpdateHandler();
    const auto st = uh->getStatus();
    if(st == STATUS_DOWNLOAD_COMPLETE) {
        uh->installUpdate();
    } else if(st == STATUS_MANUAL_UPDATE) {
        env->openURLInDefaultBrowser("https://github.com/Mirtraxxx/osu-live-coach/releases/latest");
    } else if(st == STATUS_ERROR) {
        uh->checkForUpdates(true);
    }
}

bool LazerToolbar::updateUpdateNotification(CBaseUIEventCtx &c) {
    if(!osu || !osu->getUpdateHandler()) return false;
    const auto st = osu->getUpdateHandler()->getStatus();
    const int stInt = static_cast<int>(st);
    if(stInt != this->lastUpdateStatus) {
        this->lastUpdateStatus = stInt;
        this->updateToastDismissed = false;
        if(st != UpdateHandler::STATUS::STATUS_IDLE) this->updateToastFlash = 1.0f;
    }

    const float dt = static_cast<float>(engine->getFrameTime());
    if(this->updateToastFlash > 0.001f) {
        this->updateToastFlash = std::max(0.f, this->updateToastFlash - dt * 1.4f);
    }

    if(st == UpdateHandler::STATUS::STATUS_IDLE) return false;

    // When Notifications drawer is open, the card lives inside the drawer (handled in updatePopover)
    if(this->activePopover == Popover::Notifications || this->updateToastDismissed) return false;

    const McRect rect = this->getUpdateToastRect();
    const vec2 m = mouse->getPos();
    if(!rect.contains(m)) return false;

    if(mouse->isLeftPressed() && !c.mouse_consumed()) {
        const bool isInstalling = (st == UpdateHandler::STATUS::STATUS_INSTALLING_UPDATE);
        const McRect closeRect(rect.getX() + rect.getWidth() - 28.f, rect.getY(), 28.f, rect.getHeight());
        if(!isInstalling && closeRect.contains(m)) {
            this->updateToastDismissed = true;
        } else if(!isInstalling) {
            this->activateUpdateNotification();
        }
        c.consume_mouse();
        return true;
    }
    return false;
}

bool LazerToolbar::isMouseOver() const {
    if(!ThemeManager::isLazer() || osu->isInPlayMode()) return false;
    const vec2 m = mouse->getPos();
    if(m.y >= 0.0f && m.y <= HEIGHT && m.x >= 0.0f && m.x <= osu->getVirtScreenWidth()) return true;
    if(this->activePopover != Popover::None && this->getPopoverRect().contains(m)) return true;
    if(this->activePopover != Popover::Notifications && !this->updateToastDismissed && osu &&
       osu->getUpdateHandler() && osu->getUpdateHandler()->getStatus() != UpdateHandler::STATUS::STATUS_IDLE &&
       this->getUpdateToastRect().contains(m)) {
        return true;
    }
    return false;
}

bool LazerToolbar::updatePopover(CBaseUIEventCtx &c) {
    if(this->activePopover == Popover::None) return false;

    const vec2 m = mouse->getPos();
    const McRect rect = this->getPopoverRect();
    const bool inBar = (m.y >= this->slideY && m.y <= this->slideY + HEIGHT);
    const bool inPop = rect.contains(m);

    if(!inPop && !inBar && mouse->isLeftPressed() && !c.mouse_consumed()) {
        this->activePopover = Popover::None;
        c.consume_mouse();
        return true;
    }

    if(!inPop) return false;

    if(mouse->isLeftPressed() && !c.mouse_consumed()) {
        if(this->activePopover == Popover::NowPlaying) {
            const float rx = rect.getX(), ry = rect.getY(), rw = rect.getWidth(), rh = rect.getHeight();
            constexpr float progH = 10.f;
            constexpr float stripH = 55.f;
            const McRect progRect(rx, ry + rh - progH, rw, progH);
            if(progRect.contains(m) && osu && osu->getMusicTrack() && osu->getMusicTrack()->getLengthMS() > 0) {
                const float pct = std::clamp((m.x - rx) / std::max(1.f, rw), 0.f, 1.f);
                osu->getMusicTrack()->setPosition(
                    static_cast<i32>(pct * static_cast<float>(osu->getMusicTrack()->getLengthMS())));
            } else {
                const float ctrlCy = ry + rh - progH - (stripH - progH) * 0.5f;
                const float cx = rx + rw * 0.5f;
                const McRect shuffleRect(rx + 9.5f, ctrlCy - 18.f, 36.f, 36.f);
                const McRect prevRect(cx - 64.f, ctrlCy - 18.f, 36.f, 36.f);
                const McRect playRect(cx - 22.f, ctrlCy - 22.f, 44.f, 44.f);
                const McRect nextRect(cx + 28.f, ctrlCy - 18.f, 36.f, 36.f);
                const McRect playlistRect(rx + rw - 45.5f, ctrlCy - 18.f, 36.f, 36.f);
                if(shuffleRect.contains(m) && osu && osu->getMusicTrack()) {
                    osu->getMusicTrack()->setLoop(!osu->getMusicTrack()->isLooped());
                } else if(prevRect.contains(m) && ui && ui->getMainMenu()) {
                    if(!BanchoState::is_in_a_multi_room() && !BanchoState::spectating) {
                        ui->getMainMenu()->selectPreviousRandomBeatmap();
                    }
                } else if(playRect.contains(m) && osu && osu->getMusicTrack()) {
                    osu->getMusicTrack()->togglePause();
                } else if(nextRect.contains(m) && ui && ui->getMainMenu()) {
                    if(!BanchoState::is_in_a_multi_room() && !BanchoState::spectating) {
                        ui->getMainMenu()->selectRandomBeatmap();
                    }
                } else if(playlistRect.contains(m) && ui && ui->getSongBrowser()) {
                    this->activePopover = Popover::None;
                    if(BanchoState::is_in_a_multi_room()) {
                        if(BanchoState::room.is_host() && ui->getRoomScreen()) {
                            ui->getRoomScreen()->onSelectMapClicked();
                        }
                    } else if(!BanchoState::spectating) {
                        ui->setScreen(ui->getSongBrowser());
                    }
                }
            }
        } else if(this->activePopover == Popover::Profile) {
            const float rx = rect.getX(), ry = rect.getY(), rw = rect.getWidth();
            const float btnX = rx + 14.f, btnW = rw - 28.f, btnH = 34.f, gap = 8.f;
            const float firstY = ry + 126.f;
            const auto hitRow = [&](int row) {
                return McRect(btnX, firstY + static_cast<float>(row) * (btnH + gap), btnW, btnH).contains(m);
            };
            if(hitRow(0)) {
                this->activePopover = Popover::None;
                if(ui && ui->getUserStatsScreen()) ui->setScreen(ui->getUserStatsScreen());
            } else if(hitRow(1)) {
                this->activePopover = Popover::None;
                if(osu) {
                    const std::string ep = BanchoState::endpoint.empty() ? "ppy.sh" : BanchoState::endpoint;
                    const char *scheme = cv::use_https.getBool() ? "https://" : "http://";
                    const i32 uid = BanchoState::get_uid();
                    osu->openURLWithNotification(
                        uid > 0 ? fmt::format("{}osu.{}/u/{}", scheme, ep, uid) : fmt::format("{}osu.{}", scheme, ep));
                }
            } else if(hitRow(2)) {
                this->activePopover = Popover::None;
                if(ui && ui->getOptionsOverlay()) ui->getOptionsOverlay()->askForLoginDetails();
            } else if(hitRow(3)) {
                this->activePopover = Popover::None;
                if(BanchoState::is_online()) {
                    BanchoState::disconnect(false, false);
                } else if(ui && ui->getOptionsOverlay()) {
                    ui->getOptionsOverlay()->askForLoginDetails();
                }
            }
        } else if(this->activePopover == Popover::Notifications) {
            const float rx = rect.getX(), ry = rect.getY(), rw = rect.getWidth();
            const McRect clearRect(rx + rw - 82.f, ry + 14.f, 70.f, 26.f);
            if(clearRect.contains(m)) {
                Lazer::NotificationHistory::clear();
            } else if(osu && osu->getUpdateHandler() &&
                      osu->getUpdateHandler()->getStatus() != UpdateHandler::STATUS::STATUS_IDLE) {
                const McRect updRect(rx + 12.f, ry + 64.f, rw - 24.f, 68.f);
                if(updRect.contains(m)) {
                    const McRect closeRect(updRect.getX() + updRect.getWidth() - 28.f, updRect.getY(), 28.f,
                                           updRect.getHeight());
                    if(!closeRect.contains(m)) this->activateUpdateNotification();
                }
            }
        }
        c.consume_mouse();
        return true;
    }

    c.consume_mouse();
    return true;
}

void LazerToolbar::update(CBaseUIEventCtx &c) {
    const bool inEditor = ui && ui->getEditorScreen() && ui->getEditorScreen()->isVisible();
    if(!ThemeManager::isLazer() || osu->isInPlayMode() || inEditor) {
        this->activePopover = Popover::None;
        return;
    }

    this->syncUserAvatar();

    bool layoutDirty = false;
    const float curW = osu->getVirtScreenWidth();
    McFont *font = osu->getLazerFontSemi();
    McFont *iconFont = osu->getFontIcons();
    const float curFontH = font ? font->getHeight() : -1.0f;
    const float curIconH = iconFont ? iconFont->getHeight() : -1.0f;

    const auto &uname = BanchoState::get_username();
    const std::string_view displayUser = uname.empty() ? std::string_view{"Guest"} : std::string_view{uname};
    if(displayUser != this->lastUsername) {
        this->lastUsername = displayUser;
        for(auto &item : this->items) {
            if(item.id == "user") {
                item.label = this->lastUsername;
                break;
            }
        }
        layoutDirty = true;
    }

    // Update clock text at most every 0.25s and only format when minute changes
    const double engTime = engine->getTime();
    if(this->lastClockCheckTime < 0.0 || (engTime - this->lastClockCheckTime) >= 0.25) {
        this->lastClockCheckTime = engTime;
        const std::time_t now = std::time(nullptr);
        const long long minute = static_cast<long long>(now / 60);
        if(minute != this->lastClockMinute) {
            this->lastClockMinute = minute;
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
                    break;
                }
            }
        }
    }

    if(layoutDirty || curW != this->lastLayoutWidth || curFontH != this->lastFontHeight ||
       curIconH != this->lastIconFontHeight) {
        this->rebuildLayout();
        this->lastLayoutWidth = curW;
        this->lastFontHeight = curFontH;
        this->lastIconFontHeight = curIconH;
    }

    const vec2 m = mouse->getPos();
    const float dt = static_cast<float>(engine->getFrameTime());
    const bool inBar =
        (m.y >= this->slideY && m.y <= this->slideY + HEIGHT && m.x >= 0.0f && m.x <= osu->getVirtScreenWidth());
    const bool hideOnInitial = (this->activePopover == Popover::None && ui &&
                                ui->getActiveScreen() == ui->getMainMenu() && ui->getMainMenu()->isLazerInitialState());
    const float targetSlideY = (hideOnInitial && !(m.y < 8.0f || inBar)) ? -HEIGHT : 0.0f;
    this->slideY += (targetSlideY - this->slideY) * std::min(1.0f, dt * 14.0f);

    const float targetGrad = (inBar && this->tooltipSuppressedId.empty()) ? 1.0f : 0.0f;
    this->gradientAlpha += (targetGrad - this->gradientAlpha) * std::min(1.0f, dt * (inBar ? 3.5f : 8.0f));

    const float popTarget = (this->activePopover != Popover::None) ? 1.0f : 0.0f;
    this->popoverAnim += (popTarget - this->popoverAnim) * std::min(1.0f, dt * 16.0f);

    if(!inBar) this->tooltipSuppressedId.clear();

    for(auto &item : this->items) {
        item.hovered = inBar && (m.x >= item.x && m.x <= item.x + item.width);
        if(item.hovered && !this->tooltipSuppressedId.empty() && this->tooltipSuppressedId != item.id) {
            this->tooltipSuppressedId.clear();
        }
        item.active = this->isItemActive(item.id);
        const float hoverTarget = item.hovered ? 1.0f : 0.0f;
        const float activeTarget = item.active ? 1.0f : 0.0f;
        item.hoverAnim += (hoverTarget - item.hoverAnim) * std::min(1.0f, dt * 14.0f);
        item.activeAnim += (activeTarget - item.activeAnim) * std::min(1.0f, dt * 14.0f);
        if(item.flashAnim > 0.001f) {
            item.flashAnim = std::max(0.0f, item.flashAnim - dt * 3.0f);
        }
        if(item.hovered) {
            if(mouse->isLeftPressed() && !c.mouse_consumed()) {
                item.flashAnim = 1.0f;
                this->tooltipSuppressedId = item.id;  // ToolbarButton.cs: fade out tooltip on click
                this->onItemClick(item.id);
                c.consume_mouse();
            }
        }
    }

    if(inBar) {
        c.consume_mouse();
        return;
    }

    if(this->updateUpdateNotification(c)) return;
    this->updatePopover(c);
}

void LazerToolbar::onItemClick(const std::string &id) {
    if(id == "settings") {
        this->activePopover = Popover::None;
        if(ui && ui->getOptionsOverlay()) {
            ui->getOptionsOverlay()->setVisible(!ui->getOptionsOverlay()->isVisible());
        }
    } else if(id == "home") {
        this->activePopover = Popover::None;
        if(BanchoState::is_in_a_multi_room() && ui && ui->getRoomScreen()) {
            ui->getRoomScreen()->ragequit();
            if(ui->getMainMenu()) ui->setScreen(ui->getMainMenu());
        } else if(BanchoState::spectating) {
            Spectating::stop();
        } else if(ui && ui->getMainMenu()) {
            ui->setScreen(ui->getMainMenu());
        }
    } else if(id == "ruleset_osu") {
        this->activePopover = Popover::None;
    } else if(id == "beatmaps") {
        this->activePopover = Popover::None;
        if(BanchoState::is_in_a_multi_room() && BanchoState::room.is_host() && ui && ui->getRoomScreen()) {
            ui->getRoomScreen()->onDownloadMapsClicked();
        } else if(ui && ui->getOsuDirectScreen()) {
            ui->setScreen(ui->getOsuDirectScreen());
        }
    } else if(id == "collector") {
        this->activePopover = Popover::None;
        if(ui && ui->getOsuCollectorScreen()) {
            ui->getOsuCollectorScreen()->openFrom(ui->getActiveScreen());
        }
    } else if(id == "chat") {
        this->activePopover = Popover::None;
        if(ui && ui->getChat()) {
            ui->getChat()->toggleChat();
        }
    } else if(id == "userlist") {
        this->activePopover = Popover::None;
        if(ui && ui->getChat()) {
            ui->getChat()->toggleDashboard();
        }
    } else if(id == "music") {
        this->activePopover = (this->activePopover == Popover::NowPlaying) ? Popover::None : Popover::NowPlaying;
    } else if(id == "user") {
        this->activePopover = (this->activePopover == Popover::Profile) ? Popover::None : Popover::Profile;
    } else if(id == "notifications") {
        if(this->activePopover == Popover::Notifications) {
            this->activePopover = Popover::None;
        } else {
            this->activePopover = Popover::Notifications;
            Lazer::NotificationHistory::markAllRead();
        }
    }
}

void LazerToolbar::drawNowPlayingPopover() {
    // 1:1 with osu.Game/Overlays/NowPlayingOverlay.cs:
    // 400x130, CornerRadius=5, Gray(150) beatmap bg, bottom 55px Black@50% strip,
    // 25px regular title at y=40 (bottom-anchored), 15px bold artist at y=45 (top-anchored),
    // shuffle (left) + prev/PlayCircle(1.4x)/next (center) + playlist bars (right),
    // HoverableProgressBar (5px -> 10px on hover) in Yellow (#FFCC22) over YellowDarker@50%.
    McFont *boldFont = osu->getLazerFontBold() ? osu->getLazerFontBold() : osu->getLazerFontSemi();
    McFont *semiFont = osu->getLazerFontSemi();
    McFont *regFont = osu->getLazerFont() ? osu->getLazerFont() : semiFont;
    if(!boldFont || !semiFont || !regFont) return;

    const McRect rect = this->getPopoverRect();
    const float rx = rect.getX(), ry = rect.getY(), rw = rect.getWidth(), rh = rect.getHeight();
    const vec2 m = mouse->getPos();
    constexpr float cornerRad = 5.f;
    constexpr float stripH = 55.f;
    constexpr float progMaxH = 10.f;

    // EdgeEffect drop shadow (Radius = 5, Black@40/255)
    drawToolbarRect(rx - 2.f, ry + 2.f, rw + 4.f, rh + 4.f, rgba(0x000000, 0.35f), cornerRad + 2.f);
    drawToolbarRect(rx, ry, rw, rh, Lazer::OsuColour::Gray(0.18f), cornerRad);

    // Beatmap background tinted to OsuColour.Gray(150) (NowPlayingOverlay.cs Background)
    const DatabaseBeatmap *map = (osu && osu->getMapInterface()) ? osu->getMapInterface()->getBeatmap() : nullptr;
    const Image *mapBg = (map && osu && osu->getBackgroundImageHandler())
                             ? osu->getBackgroundImageHandler()->getLoadBackgroundImage(map, false, false)
                             : nullptr;
    if(mapBg && mapBg->isReady()) {
        drawRoundedTexture(rx, ry, rw, rh, cornerRad, mapBg, Lazer::OsuColour::Gray(static_cast<u8>(150)));
    }

    // Bottom 55px Black @ 50% translucent control strip (clipped to card's bottom corners)
    const float stripY = ry + rh - stripH;
    g->pushClipRect(McRect(rx, stripY, rw, stripH));
    drawToolbarRect(rx, ry, rw, rh, rgba(0x000000, 0.50f), cornerRad);
    g->popClipRect();

    // Title (25px Regular white, BottomCentre at y = 40) & Artist (15px Bold white, TopCentre at y = 45)
    const std::string title{map ? std::string_view(map->getTitle()) : std::string_view("Nothing to play")};
    const std::string artist{map ? std::string_view(map->getArtist()) : std::string_view("Nothing to play")};
    const float titleScale = 24.f / regFont->getHeight();
    const float artistScale = 14.5f / boldFont->getHeight();
    const std::string fitTitle = fitText(regFont, title, titleScale, rw - 30.f);
    const std::string fitArtist = fitText(boldFont, artist, artistScale, rw - 30.f);

    drawTextCenter(regFont, fitTitle, titleScale, rx + rw * 0.5f + 1.f, ry + 27.f + 1.f, rgba(0x000000, 0.45f));
    drawTextCenter(regFont, fitTitle, titleScale, rx + rw * 0.5f, ry + 27.f, Colors::WHITE);
    drawTextCenter(boldFont, fitArtist, artistScale, rx + rw * 0.5f + 1.f, ry + 53.f + 1.f, rgba(0x000000, 0.45f));
    drawTextCenter(boldFont, fitArtist, artistScale, rx + rw * 0.5f, ry + 53.f, Colors::WHITE);

    // Controls centered in the 45px region above the 10px progress bar (cy = ry + rh - 10 - 22.5)
    const float ctrlCy = ry + rh - progMaxH - (stripH - progMaxH) * 0.5f;
    const float cx = rx + rw * 0.5f;
    const bool playing = osu && osu->getMusicTrack() && osu->getMusicTrack()->isPlaying();
    const bool looped = osu && osu->getMusicTrack() && osu->getMusicTrack()->isLooped();
    const Color hoverBg = Color(Lazer::OsuColour::YellowDark).setA(0.60f);

    const auto drawMusicBtnBg = [&](float bx, float by, float bw, float bh) {
        const bool hov = McRect(bx - bw * 0.5f, by - bh * 0.5f, bw, bh).contains(m);
        if(hov) drawToolbarRect(bx - bw * 0.5f, by - bh * 0.5f, bw, bh, hoverBg, 5.f);
        return hov;
    };

    // Left: Shuffle / Repeat toggle (Position = bottom_black_area_height / 2 = 27.5)
    const float shufX = rx + stripH * 0.5f;
    drawMusicBtnBg(shufX, ctrlCy, 30.f, 30.f);
    const Color shufCol = looped ? Colors::WHITE : Lazer::OsuColour::Yellow;
    // Crisp shuffle / repeat loop indicator
    drawToolbarRect(shufX - 7.f, ctrlCy - 4.5f, 14.f, 2.f, shufCol, 1.f);
    drawToolbarRect(shufX - 7.f, ctrlCy + 2.5f, 14.f, 2.f, shufCol, 1.f);
    drawToolbarRect(shufX + 4.f, ctrlCy - 6.5f, 3.f, 5.5f, shufCol, 1.f);
    drawToolbarRect(shufX - 7.f, ctrlCy + 1.f, 3.f, 5.5f, shufCol, 1.f);

    // Center: Prev | PlayCircle/PauseCircle (1.4x) | Next
    const float prevX = cx - 44.f;
    drawMusicBtnBg(prevX, ctrlCy, 30.f, 30.f);
    drawIconCentered(loadToolbarIcon("prev"), prevX, ctrlCy, 15.f, Colors::WHITE);

    drawMusicBtnBg(cx, ctrlCy, 42.f, 42.f);
    // Crisp PlayCircle / PauseCircle ring (1.4x scale, matching FontAwesome.Regular.PlayCircle/PauseCircle)
    constexpr float ringR = 14.5f;
    drawToolbarRect(cx - ringR, ctrlCy - ringR, ringR * 2.f, ringR * 2.f, Colors::WHITE, ringR);
    drawToolbarRect(cx - (ringR - 2.f), ctrlCy - (ringR - 2.f), (ringR - 2.f) * 2.f, (ringR - 2.f) * 2.f,
                    rgba(0x141418, 0.92f), ringR - 2.f);
    if(playing) {
        drawToolbarRect(cx - 4.8f, ctrlCy - 6.f, 3.2f, 12.f, Colors::WHITE, 1.f);
        drawToolbarRect(cx + 1.6f, ctrlCy - 6.f, 3.2f, 12.f, Colors::WHITE, 1.f);
    } else {
        drawIconCentered(loadToolbarIcon("play"), cx + 1.2f, ctrlCy, 13.f, Colors::WHITE);
    }

    const float nextX = cx + 44.f;
    drawMusicBtnBg(nextX, ctrlCy, 30.f, 30.f);
    drawIconCentered(loadToolbarIcon("next"), nextX, ctrlCy, 15.f, Colors::WHITE);

    // Right: Playlist bars icon (Position = -bottom_black_area_height / 2 = -27.5)
    const float listX = rx + rw - stripH * 0.5f;
    drawMusicBtnBg(listX, ctrlCy, 30.f, 30.f);
    for(int i = -1; i <= 1; ++i) {
        drawToolbarRect(listX - 7.5f, ctrlCy + static_cast<float>(i) * 4.5f - 1.f, 15.f, 2.f, Colors::WHITE, 1.f);
    }

    // Bottom HoverableProgressBar: 5px default -> 10px on hover, Yellow (#FFCC22) over YellowDarker@50%
    const McRect progHoverArea(rx, ry + rh - progMaxH, rw, progMaxH);
    const float progH = progHoverArea.contains(m) ? progMaxH : (progMaxH * 0.5f);
    const float pct = (osu && osu->getMusicTrack())
                          ? static_cast<float>(std::clamp(osu->getMusicTrack()->getPositionPct(), 0.0, 1.0))
                          : 0.f;
    g->pushClipRect(McRect(rx, ry + rh - progH, rw, progH));
    drawToolbarRect(rx, ry, rw, rh, Color(Lazer::OsuColour::YellowDarker).setA(0.50f), cornerRad);
    if(pct > 0.002f) {
        drawToolbarRect(rx, ry + rh - progH, rw * pct, progH, Lazer::OsuColour::Yellow, 0.f);
    }
    g->popClipRect();
}

void LazerToolbar::drawProfilePopover() {
    McFont *boldFont = osu->getLazerFontBold() ? osu->getLazerFontBold() : osu->getLazerFontSemi();
    McFont *semiFont = osu->getLazerFontSemi();
    McFont *regFont = osu->getLazerFont() ? osu->getLazerFont() : semiFont;
    if(!boldFont || !semiFont || !regFont) return;

    const McRect rect = this->getPopoverRect();
    const float rx = rect.getX(), ry = rect.getY(), rw = rect.getWidth(), rh = rect.getHeight();
    const vec2 m = mouse->getPos();

    drawToolbarRect(rx - 2.f, ry + 3.f, rw + 4.f, rh + 4.f, rgba(0x000000, 0.48f), 12.f);
    drawToolbarRect(rx, ry, rw, rh, rgb(0x221E2A), 10.f);

    // Top user card (UserGridPanel style + centered map BG)
    constexpr float cardH = 112.f;
    drawToolbarRect(rx + 8.f, ry + 8.f, rw - 16.f, cardH, rgb(0x2E2936), 8.f);

    const DatabaseBeatmap *map = (osu && osu->getMapInterface()) ? osu->getMapInterface()->getBeatmap() : nullptr;
    const Image *mapBg = (map && osu && osu->getBackgroundImageHandler())
                             ? osu->getBackgroundImageHandler()->getLoadBackgroundImage(map, false, false)
                             : nullptr;
    if(mapBg && mapBg->isReady()) {
        drawRoundedTexture(rx + 8.f, ry + 8.f, rw - 16.f, cardH, 8.f, mapBg, rgba(0xFFFFFF, 0.72f));
        drawToolbarRect(rx + 8.f, ry + 8.f, rw - 16.f, cardH, rgba(0x16121E, 0.52f), 8.f);
    }

    const i32 uid = BanchoState::get_uid();
    const UserInfo *me = (BanchoState::is_online() && uid > 0) ? BANCHO::User::get_user_info(uid, false) : nullptr;
    const std::string uname = BanchoState::get_username().empty() ? "Guest" : BanchoState::get_username();

    // Avatar 58x58
    const float avX = rx + 18.f, avY = ry + 18.f, avS = 58.f;
    drawToolbarRect(avX, avY, avS, avS, rgb(0x3F364B), 6.f);
    const Image *avImg = (this->userAvatarThumb && osu && osu->getThumbnailManager())
                             ? osu->getThumbnailManager()->try_get_image(*this->userAvatarThumb)
                             : nullptr;
    if(avImg && avImg->isReady()) {
        drawRoundedTexture(avX, avY, avS, avS, 6.f, avImg, Colors::WHITE);
    } else {
        drawIconCentered(loadToolbarIcon("player"), avX + avS * 0.5f, avY + avS * 0.5f, 28.f, Colors::WHITE);
    }

    const float tx = avX + avS + 12.f;
    const float tw = (rx + rw - 18.f) - tx;
    const float nameScale = 17.f / boldFont->getHeight();
    const float metaScale = 12.5f / semiFont->getHeight();
    const float subScale = 11.5f / regFont->getHeight();

    // Country + #Rank + PP line
    float mx = tx;
    if(me) {
        const auto cc = Lazer::DashboardActivity::bancho_country_code(me->country);
        if(!cc.empty()) {
            drawToolbarRect(mx, ry + 20.f, 26.f, 16.f, rgba(0x16121E, 0.78f), 3.f);
            drawTextCenter(boldFont, cc, 10.f / boldFont->getHeight(), mx + 13.f, ry + 28.f, Colors::WHITE);
            mx += 32.f;
        }
        if(me->global_rank > 0) {
            const std::string rStr = fmt::format("#{}", me->global_rank);
            drawTextLeft(semiFont, rStr, metaScale, mx, ry + 28.f, Lazer::OsuColour::BlueLighter);
            mx += semiFont->getStringWidth(rStr) * metaScale + 8.f;
        }
        if(me->pp > 0) {
            drawTextLeft(regFont, fmt::format("{}pp", me->pp), subScale, mx, ry + 28.f, rgb(0xE2D8EE));
        }
    } else {
        drawTextLeft(semiFont, "Offline", metaScale, mx, ry + 28.f, rgb(0xBEB1CB));
    }

    drawTextLeft(boldFont, fitText(boldFont, uname, nameScale, tw), nameScale, tx, ry + 52.f, Colors::WHITE);

    // Status footer inside top card
    const auto act = me ? Lazer::DashboardActivity::format(static_cast<unsigned>(me->action), me->irc_user, me->info_text)
                        : Lazer::DashboardActivity::FormattedActivity{.verb = "Offline", .detail = "Click Account to log in"};
    const Color tc = toneColor(act.tone);
    drawToolbarRect(rx + 18.f, ry + 93.f, 10.f, 10.f, tc, 5.f);
    drawToolbarRect(rx + 20.5f, ry + 95.5f, 5.f, 5.f, rgb(0x1A1622), 2.5f);
    const std::string statusLine = act.detail.empty() ? act.verb : fmt::format("{} • {}", act.verb, act.detail);
    drawTextLeft(regFont, fitText(regFont, statusLine, subScale, rw - 52.f), subScale, rx + 34.f, ry + 98.f,
                 rgb(0xEAE3F2));

    // Action buttons
    const char *labels[4] = {
        "View Top Plays",
        "View Profile Page",
        "Account & Login Settings",
        BanchoState::is_online() ? "Disconnect" : "Log in",
    };
    const float btnX = rx + 14.f, btnW = rw - 28.f, btnH = 34.f, gap = 8.f;
    const float firstY = ry + 126.f;
    const float btnScale = 13.5f / semiFont->getHeight();
    for(int i = 0; i < 4; ++i) {
        const float by = firstY + static_cast<float>(i) * (btnH + gap);
        const bool hov = McRect(btnX, by, btnW, btnH).contains(m);
        Color fill = hov ? rgb(0x463B57) : rgb(0x322B3E);
        if(i == 3 && BanchoState::is_online()) fill = hov ? rgb(0xB8324E) : rgb(0x8E243B);
        if(i == 3 && !BanchoState::is_online()) fill = hov ? rgb(0x845ED1) : rgb(0x6D46B8);
        drawToolbarRect(btnX, by, btnW, btnH, fill, 6.f);
        drawTextCenter(semiFont, labels[i], btnScale, btnX + btnW * 0.5f, by + btnH * 0.5f, Colors::WHITE);
    }
}

void LazerToolbar::drawUpdateNotificationCard(float x, float y, float w, float h, bool inDrawer) {
    // 1:1 with osu.Game/Overlays/Notifications/Notification.cs + ProgressNotification.cs +
    // ProgressCompletionNotification.cs + Updater/UpdateManager.cs
    if(!osu || !osu->getUpdateHandler()) return;
    const auto st = osu->getUpdateHandler()->getStatus();
    if(st == UpdateHandler::STATUS::STATUS_IDLE) return;

    McFont *semi = osu->getLazerFontSemi();
    McFont *reg = osu->getLazerFont() ? osu->getLazerFont() : semi;
    if(!semi || !reg) return;

    const vec2 m = mouse->getPos();
    const bool cardHov = McRect(x, y, w, h).contains(m);
    const McRect closeRect(x + w - 28.f, y, 28.f, h);
    const bool closeHov = closeRect.contains(m);
    const float t = static_cast<float>(engine->getTime());

    constexpr float rad = 6.f;  // Notification.cs: CORNER_RADIUS = 6
    constexpr float iconW = 40.f;
    constexpr float closeW = 28.f;
    constexpr float progH = 5.f;  // ProgressNotification.ProgressBar: Height = 5

    Color iconTop = Lazer::OsuColour::Blue;
    Color iconBot = Lazer::OsuColour::BlueLight;
    bool showProgressBar = false;
    bool isComplete = false;
    bool isError = false;
    std::string line1;
    std::string line2;

    switch(st) {
        using enum UpdateHandler::STATUS;
        case STATUS_CHECKING_FOR_UPDATE:
            iconTop = Lazer::OsuColour::YellowDark;
            iconBot = Lazer::OsuColour::YellowLight;
            showProgressBar = true;
            line1 = "Checking for updates...";
            line2 = "DesgracadaoOsu!";
            break;
        case STATUS_DOWNLOADING_UPDATE:
            iconTop = Lazer::OsuColour::BlueDark;
            iconBot = Lazer::OsuColour::BlueLight;
            showProgressBar = true;
            line1 = "Downloading update...";
            line2 = "Please wait a moment";
            break;
        case STATUS_DOWNLOAD_COMPLETE:
            iconTop = Lazer::OsuColour::GreenDark;
            iconBot = Lazer::OsuColour::GreenLight;
            isComplete = true;
            line1 = "An update has been downloaded.";
            line2 = "Click to restart to apply!";
            break;
        case STATUS_INSTALLING_UPDATE:
            iconTop = Lazer::OsuColour::BlueDark;
            iconBot = Lazer::OsuColour::BlueLight;
            showProgressBar = true;
            line1 = "Installing update...";
            line2 = "Game will restart shortly";
            break;
        case STATUS_MANUAL_UPDATE:
            iconTop = Lazer::OsuColour::BlueDark;
            iconBot = Lazer::OsuColour::Blue;
            line1 = "A new version is available!";
            line2 = "Click to open download page.";
            break;
        case STATUS_ERROR:
            iconTop = Lazer::OsuColour::RedDark;
            iconBot = Lazer::OsuColour::RedLight;
            isError = true;
            line1 = "Update check failed!";
            line2 = "Click here to retry.";
            break;
        default:
            return;
    }

    // Drop shadow when floating in toast tray
    if(!inDrawer) {
        drawToolbarRect(x - 2.f, y + 3.f, w + 4.f, h + 3.f, rgba(0x000000, 0.42f), rad + 2.f);
    }

    // MainContent body: OverlayColourProvider.Background3 (#302B3A), hover Background2 (#3D364A)
    const Color bodyBg = (cardHov && !closeHov) ? rgb(0x3D364A) : rgb(0x302B3A);
    drawToolbarRect(x, y, w, h, bodyBg, rad);

    // Left 40px IconContent vertical gradient clipped to card's rounded left edge
    const float iconH = showProgressBar ? (h - progH) : h;
    g->pushClipRect(McRect(x, y, iconW, iconH));
    drawToolbarRect(x, y, w, h, iconTop, rad);
    g->fillGradient(static_cast<int>(x), static_cast<int>(y), static_cast<int>(iconW), static_cast<int>(iconH), iconTop,
                    iconTop, iconBot, iconBot);
    g->popClipRect();

    // Icon glyph inside left 40px block
    const float icx = x + iconW * 0.5f;
    const float icy = y + iconH * 0.5f;
    if(isComplete) {
        // Crisp white checkmark (ProgressCompletionNotification.cs: FontAwesome.Solid.Check)
        auto vao = VertexArrayObject::temp(DrawPrimitive::TRIANGLES);
        auto addSeg = [&](vec2 a, vec2 b, float thick) {
            vec2 d = b - a;
            float len = std::hypot(d.x, d.y);
            if(len < 0.01f) return;
            vec2 n(-d.y / len * thick, d.x / len * thick);
            vao->addVertex(a.x - n.x, a.y - n.y, 0.f); vao->addColor(Colors::WHITE);
            vao->addVertex(b.x - n.x, b.y - n.y, 0.f); vao->addColor(Colors::WHITE);
            vao->addVertex(b.x + n.x, b.y + n.y, 0.f); vao->addColor(Colors::WHITE);
            vao->addVertex(a.x - n.x, a.y - n.y, 0.f); vao->addColor(Colors::WHITE);
            vao->addVertex(b.x + n.x, b.y + n.y, 0.f); vao->addColor(Colors::WHITE);
            vao->addVertex(a.x + n.x, a.y + n.y, 0.f); vao->addColor(Colors::WHITE);
        };
        addSeg(vec2(icx - 7.f, icy + 0.5f), vec2(icx - 2.f, icy + 5.5f), 1.6f);
        addSeg(vec2(icx - 2.8f, icy + 5.3f), vec2(icx + 7.5f, icy - 5.5f), 1.6f);
        g->drawVAO(vao.get());
    } else if(isError) {
        drawToolbarRect(icx - 1.6f, icy - 7.f, 3.2f, 8.5f, Colors::WHITE, 1.5f);
        drawToolbarRect(icx - 1.6f, icy + 3.5f, 3.2f, 3.2f, Colors::WHITE, 1.6f);
    } else {
        // Download arrow + tray (UpdateManager.cs: FontAwesome.Solid.Download)
        const Color glyphCol = (st == UpdateHandler::STATUS::STATUS_CHECKING_FOR_UPDATE) ? rgb(0x26222E) : Colors::WHITE;
        drawToolbarRect(icx - 1.6f, icy - 7.5f, 3.2f, 7.5f, glyphCol, 1.f);
        auto tri = VertexArrayObject::temp(DrawPrimitive::TRIANGLES);
        tri->addVertex(icx - 5.5f, icy - 0.5f, 0.f); tri->addColor(glyphCol);
        tri->addVertex(icx + 5.5f, icy - 0.5f, 0.f); tri->addColor(glyphCol);
        tri->addVertex(icx, icy + 5.f, 0.f); tri->addColor(glyphCol);
        g->drawVAO(tri.get());
        drawToolbarRect(icx - 7.f, icy + 6.5f, 14.f, 2.2f, glyphCol, 1.f);
    }

    // Center 2-line text (Notification.cs: Padding = 10, 14px Medium)
    const float tx = x + iconW + 10.f;
    const float textMaxW = std::max(40.f, w - iconW - closeW - 18.f);
    const float l1Scale = 13.5f / semi->getHeight();
    const float l2Scale = 12.5f / reg->getHeight();
    const float centerY = y + iconH * 0.5f;
    drawTextLeft(semi, fitText(semi, line1, l1Scale, textMaxW), l1Scale, tx, centerY - 9.f, Colors::WHITE);
    drawTextLeft(reg, fitText(reg, line2, l2Scale, textMaxW), l2Scale, tx, centerY + 10.f, rgb(0xD8D0E4));

    // Right 28px CloseButton (Notification.cs) — hidden while installing so restart isn't interrupted
    const bool allowClose = !inDrawer && (st != UpdateHandler::STATUS::STATUS_INSTALLING_UPDATE);
    if(allowClose) {
        if(closeHov) {
            g->pushClipRect(McRect(x + w - closeW, y, closeW, iconH));
            drawToolbarRect(x, y, w, h, rgba(0x000000, 0.20f), rad);
            g->popClipRect();
        }
        const float cx = x + w - closeW * 0.5f;
        const float cy = y + iconH * 0.5f;
        const Color xCol = closeHov ? Colors::WHITE : rgb(0xA49AB4);
        drawIconCentered(loadToolbarIcon("cross"), cx, cy, 10.f, xCol);
    }

    // Bottom 5px ProgressBar (ProgressNotification.cs: colours.Blue sweeping bar)
    if(showProgressBar) {
        const float barY = y + h - progH;
        const float segW = w * 0.38f;
        const float phase = std::fmod(t * 0.75f, 1.f);
        const float segX = x - segW + phase * (w + segW);
        g->pushClipRect(McRect(x, barY, w, progH));
        drawToolbarRect(x, y, w, h, rgba(0x000000, 0.38f), rad);
        drawToolbarRect(segX, barY, segW, progH, iconTop, 0.f);
        g->popClipRect();
    }

    // Initial white pop-in flash (Notification.cs: initialFlash)
    if(this->updateToastFlash > 0.01f) {
        g->setBlendMode(DrawBlendMode::ADDITIVE);
        drawToolbarRect(x, y, w, h, rgba(0xFFFFFF, 0.45f * this->updateToastFlash), rad);
        g->setBlendMode(DrawBlendMode::ALPHA);
    }
}

void LazerToolbar::drawNotificationsDrawer() {
    McFont *boldFont = osu->getLazerFontBold() ? osu->getLazerFontBold() : osu->getLazerFontSemi();
    McFont *semiFont = osu->getLazerFontSemi();
    McFont *regFont = osu->getLazerFont() ? osu->getLazerFont() : semiFont;
    if(!boldFont || !semiFont || !regFont) return;

    const McRect rect = this->getPopoverRect();
    const float rx = rect.getX(), ry = rect.getY(), rw = rect.getWidth(), rh = rect.getHeight();
    const vec2 m = mouse->getPos();

    drawToolbarRect(rx - 4.f, ry, 4.f, rh, rgba(0x000000, 0.35f), 0.f);
    drawToolbarRect(rx, ry, rw, rh, rgb(0x1E1A24), 0.f);
    drawToolbarRect(rx, ry, rw, 54.f, rgb(0x282230), 0.f);

    drawTextLeft(boldFont, "Notifications", 17.f / boldFont->getHeight(), rx + 16.f, ry + 27.f, Colors::WHITE);

    const McRect clearRect(rx + rw - 82.f, ry + 14.f, 70.f, 26.f);
    const bool clearHov = clearRect.contains(m);
    drawToolbarRect(clearRect.getX(), clearRect.getY(), clearRect.getWidth(), clearRect.getHeight(),
                    clearHov ? rgb(0x524566) : rgb(0x3A3148), 5.f);
    drawTextCenter(semiFont, "Clear all", 11.5f / semiFont->getHeight(), clearRect.getX() + 35.f,
                   clearRect.getY() + 13.f, Colors::WHITE);

    float y = ry + 64.f;
    const bool hasActiveUpdate =
        osu && osu->getUpdateHandler() && osu->getUpdateHandler()->getStatus() != UpdateHandler::STATUS::STATUS_IDLE;
    if(hasActiveUpdate) {
        this->drawUpdateNotificationCard(rx + 12.f, y, rw - 24.f, 68.f, true);
        y += 78.f;
    }

    const auto entries = Lazer::NotificationHistory::snapshot();
    const float bodyScale = 12.5f / regFont->getHeight();
    const float timeScale = 10.5f / regFont->getHeight();

    if(entries.empty() && !hasActiveUpdate) {
        drawTextCenter(regFont, "No notifications yet", 13.5f / regFont->getHeight(), rx + rw * 0.5f, ry + 110.f,
                       rgb(0x9C92AA));
        return;
    }

    for(const auto &e : entries) {
        if(y + 52.f > ry + rh - 10.f) break;
        drawToolbarRect(rx + 12.f, y, rw - 24.f, 48.f, rgb(0x2B2534), 6.f);
        drawToolbarRect(rx + 12.f, y, 4.f, 48.f, e.accent, 2.f);
        drawTextLeft(regFont, fitText(regFont, e.text, bodyScale, rw - 84.f), bodyScale, rx + 24.f, y + 24.f,
                     Colors::WHITE);
        drawTextLeft(regFont, e.timestamp, timeScale, rx + rw - 48.f, y + 24.f, rgb(0xA49AB4));
        y += 56.f;
    }
}

void LazerToolbar::drawPopover() {
    // Draw floating update notification toast in top-right (NotificationOverlayToastTray.cs) when drawer is closed
    if(this->activePopover != Popover::Notifications && !this->updateToastDismissed && osu &&
       osu->getUpdateHandler() && osu->getUpdateHandler()->getStatus() != UpdateHandler::STATUS::STATUS_IDLE) {
        const McRect tr = this->getUpdateToastRect();
        this->drawUpdateNotificationCard(tr.getX(), tr.getY(), tr.getWidth(), tr.getHeight(), false);
    }

    if(this->activePopover == Popover::None) return;
    if(this->activePopover == Popover::NowPlaying) this->drawNowPlayingPopover();
    else if(this->activePopover == Popover::Profile) this->drawProfilePopover();
    else if(this->activePopover == Popover::Notifications) this->drawNotificationsDrawer();
}

void LazerToolbar::draw() {
    const bool inEditor = ui && ui->getEditorScreen() && ui->getEditorScreen()->isVisible();
    if(!ThemeManager::isLazer() || osu->isInPlayMode() || inEditor) return;

    this->rebuildLayout();
    const float w = osu->getVirtScreenWidth();
    if(this->slideY <= -HEIGHT + 0.5f) {
        // Still show floating update notification toast on Initial Main Menu state (NotificationOverlayToastTray.cs)
        if(!this->updateToastDismissed && osu && osu->getUpdateHandler() &&
           osu->getUpdateHandler()->getStatus() != UpdateHandler::STATUS::STATUS_IDLE) {
            const McRect tr = this->getUpdateToastRect();
            this->drawUpdateNotificationCard(tr.getX(), tr.getY(), tr.getWidth(), tr.getHeight(), false);
        }
        return;
    }

    // 80px vertical black drop-gradient below toolbar on hover (Toolbar.cs)
    if(this->gradientAlpha > 0.005f) {
        const Color gradTop = rgba(0x000000, 0.7f * this->gradientAlpha);
        const Color gradBot = rgba(0x000000, 0.0f);
        g->fillGradient(0, static_cast<int>(this->slideY + HEIGHT), static_cast<int>(w), 80, gradTop, gradTop, gradBot,
                        gradBot);
    }

    // Draw open popover/drawer behind the toolbar strip itself
    this->drawPopover();

    // Base toolbar background: solid Gray(0.1f) (#191919)
    g->setColor(Color(Lazer::OsuColour::Gray(0.1f)).setA(0.98f));
    g->fillRectf(0.0f, this->slideY, w, HEIGHT);

    McFont *boldFont = osu->getLazerFontBold() ? osu->getLazerFontBold() : osu->getLazerFontSemi();
    McFont *semiFont = osu->getLazerFontSemi();
    McFont *regFont = osu->getLazerFont() ? osu->getLazerFont() : semiFont;
    McFont *iconFont = osu->getFontIcons();
    if(!semiFont || !iconFont || semiFont->getHeight() <= 0.f || iconFont->getHeight() <= 0.f) return;

    const float iconScale = 20.f / iconFont->getHeight();
    const float textScale = 14.f / semiFont->getHeight();
    const float subScale = 10.f / semiFont->getHeight();
    const ToolbarItem *hoveredItem = nullptr;

    // Runtime display for ToolbarClock (MM:SS)
    const int runSec = static_cast<int>(engine->getTime());
    char runBuf[16]{};
    std::snprintf(runBuf, sizeof(runBuf), "%02d:%02d", (runSec / 60) % 100, runSec % 60);

    const Image *userAvatarImg = (this->userAvatarThumb && osu && osu->getThumbnailManager())
                                     ? osu->getThumbnailManager()->try_get_image(*this->userAvatarThumb)
                                     : nullptr;
    const bool updateReadyBadge = osu && osu->getUpdateHandler() &&
                                  osu->getUpdateHandler()->getStatus() != UpdateHandler::STATUS::STATUS_IDLE &&
                                  this->activePopover != Popover::Notifications;
    const int unreadNotifs = Lazer::NotificationHistory::unreadCount() + (updateReadyBadge ? 1 : 0);

    for(const auto &item : this->items) {
        if(item.hovered) hoveredItem = &item;

        constexpr float pad = 3.0f;
        constexpr float cornerRad = 6.0f;

        if(item.id != "ruleset_osu" && item.activeAnim > 0.01f) {
            g->setBlendMode(DrawBlendMode::ADDITIVE);
            drawToolbarRect(item.x + pad, this->slideY + pad, item.width - pad * 2.f, HEIGHT - pad * 2.f,
                            Color(Lazer::OsuColour::Carmine).setA((180.f / 255.f) * item.activeAnim), cornerRad);
            g->setBlendMode(DrawBlendMode::ALPHA);
        }

        if(item.hoverAnim > 0.01f) {
            g->setBlendMode(DrawBlendMode::ADDITIVE);
            drawToolbarRect(item.x + pad, this->slideY + pad, item.width - pad * 2.f, HEIGHT - pad * 2.f,
                            rgba(0x505050, (180.f / 255.f) * item.hoverAnim), cornerRad);
            g->setBlendMode(DrawBlendMode::ALPHA);
        }

        if(item.flashAnim > 0.01f) {
            g->setBlendMode(DrawBlendMode::ADDITIVE);
            drawToolbarRect(item.x + pad, this->slideY + pad, item.width - pad * 2.f, HEIGHT - pad * 2.f,
                            rgba(0xFFFFFF, (100.f / 255.f) * item.flashAnim), cornerRad);
            g->setBlendMode(DrawBlendMode::ALPHA);
        }

        if(item.id == "ruleset_osu") {
            g->setColor(rgba(0xFFFFFF, 0.10f));
            g->fillRectf(item.x - 3.0f, this->slideY + 9.0f, 1.0f, HEIGHT - 18.0f);
            drawToolbarRect(item.x + 9.0f, this->slideY + HEIGHT - 4.0f, item.width - 18.0f, 3.0f,
                            Lazer::OsuColour::GrayF, 1.5f);
        } else if(item.id == "user" || item.id == "clock" || item.id == "notifications") {
            g->setColor(rgba(0xFFFFFF, 0.09f));
            g->fillRectf(item.x, this->slideY + 10.0f, 1.0f, HEIGHT - 20.0f);
        }

        const bool bright = item.hovered || item.active;
        const Color fgCol = bright ? Lazer::OsuColour::GrayF : Lazer::OsuColour::GrayC;
        const float cx = item.x + item.width * 0.5f;

        if(item.id == "clock") {
            drawTextCenter(semiFont, item.label, textScale, cx, this->slideY + 12.f, fgCol);
            drawTextCenter(semiFont, runBuf, subScale, cx, this->slideY + 29.f, rgba(0xBEBEBE, .85f));
        } else if(item.id == "user") {
            constexpr float avSize = 32.0f;
            const float avX = item.x + item.width - avSize - 6.0f;
            const float avY = this->slideY + (HEIGHT - avSize) * 0.5f;
            const float nameCenterX = (item.x + 8.0f + avX - 6.0f) * 0.5f;

            drawTextCenter(semiFont, item.label, textScale, nameCenterX, this->slideY + HEIGHT * 0.5f, fgCol);
            drawToolbarRect(avX, avY, avSize, avSize, rgb(0x36313E), 4.0f);
            if(userAvatarImg && userAvatarImg->isReady()) {
                drawRoundedTexture(avX, avY, avSize, avSize, 4.0f, userAvatarImg, Colors::WHITE);
            } else {
                const Image *playerIcon = loadToolbarIcon("player");
                if(!drawIconCentered(playerIcon, avX + avSize * 0.5f, this->slideY + HEIGHT * 0.5f, 18.f, fgCol)) {
                    const auto glyph = UniString::to_utf8(std::u32string_view{&item.fallbackIcon, 1});
                    drawTextCenter(iconFont, glyph, iconScale * 0.85f, avX + avSize * 0.5f, this->slideY + HEIGHT * 0.5f,
                                   fgCol);
                }
            }
        } else {
            const Image *png = loadToolbarIcon(item.iconName);
            const float targetIconSize = (item.id == "ruleset_osu") ? 22.f : 20.f;
            if(!drawIconCentered(png, cx, this->slideY + HEIGHT * 0.5f, targetIconSize, fgCol) &&
               item.fallbackIcon != 0) {
                const auto glyph = UniString::to_utf8(std::u32string_view{&item.fallbackIcon, 1});
                drawTextCenter(iconFont, glyph, iconScale, cx, this->slideY + HEIGHT * 0.5f, fgCol);
            }

            // ToolbarNotificationButton.cs CountCircle red unread badge
            if(item.id == "notifications" && unreadNotifs > 0) {
                const std::string cnt = unreadNotifs > 99 ? "99+" : std::to_string(unreadNotifs);
                const float badgeW = std::max(16.f, static_cast<float>(cnt.size()) * 7.f + 7.f);
                const float bx = item.x + item.width * 0.72f - badgeW * 0.5f;
                const float by = this->slideY + 4.f;
                drawToolbarRect(bx, by, badgeW, 15.f, Lazer::OsuColour::Red, 7.5f);
                drawTextCenter(boldFont, cnt, 10.f / boldFont->getHeight(), bx + badgeW * 0.5f, by + 7.5f,
                               Colors::WHITE);
            }
        }
    }

    // ToolbarButton.cs 2-line tooltip (hidden after click so it never overlaps newly opened modals)
    if(hoveredItem != nullptr && hoveredItem->id != this->tooltipSuppressedId && boldFont && regFont &&
       !hoveredItem->tooltipMain.empty()) {
        const float mainScale = 21.f / boldFont->getHeight();
        const float subTipScale = 14.f / regFont->getHeight();
        const float mainW = boldFont->getStringWidth(hoveredItem->tooltipMain) * mainScale;
        const float subTextW =
            hoveredItem->tooltipSub.empty() ? 0.f : regFont->getStringWidth(hoveredItem->tooltipSub) * subTipScale;
        const float keyTextW = hoveredItem->hotkey.empty()
                                   ? 0.f
                                   : semiFont->getStringWidth(hoveredItem->hotkey) * (11.5f / semiFont->getHeight());
        const float keyPillW = hoveredItem->hotkey.empty() ? 0.f : (keyTextW + 12.f);
        const float subTotalW = subTextW + (keyPillW > 0.f ? (6.f + keyPillW) : 0.f);

        const float anchorX =
            hoveredItem->isRightAligned ? (hoveredItem->x + hoveredItem->width - 5.f) : (hoveredItem->x + 5.f);
        const float mainX = hoveredItem->isRightAligned ? std::max(10.f, anchorX - mainW) : anchorX;
        const float subX = hoveredItem->isRightAligned ? std::max(10.f, anchorX - subTotalW) : anchorX;
        const float mainY = this->slideY + HEIGHT + 24.f;
        const float subY = mainY + 20.f;

        g->setColor(rgba(0x000000, 0.65f));
        g->pushTransform();
        g->scale(mainScale, mainScale);
        g->translate(mainX + 1.f, mainY + 1.f);
        g->drawString(boldFont, hoveredItem->tooltipMain);
        g->popTransform();

        g->setColor(rgba(0xFFFFFF, 0.98f));
        g->pushTransform();
        g->scale(mainScale, mainScale);
        g->translate(mainX, mainY);
        g->drawString(boldFont, hoveredItem->tooltipMain);
        g->popTransform();

        if(!hoveredItem->tooltipSub.empty()) {
            g->setColor(rgba(0x000000, 0.65f));
            g->pushTransform();
            g->scale(subTipScale, subTipScale);
            g->translate(subX + 1.f, subY + 1.f);
            g->drawString(regFont, hoveredItem->tooltipSub);
            g->popTransform();

            g->setColor(rgba(0xE8E8E8, 0.90f));
            g->pushTransform();
            g->scale(subTipScale, subTipScale);
            g->translate(subX, subY);
            g->drawString(regFont, hoveredItem->tooltipSub);
            g->popTransform();
        }

        if(!hoveredItem->hotkey.empty()) {
            const float pillX = subX + subTextW + (subTextW > 0.f ? 6.f : 0.f);
            const float pillH = 16.f;
            const float pillY = subY - 12.f;
            drawToolbarRect(pillX, pillY, keyPillW, pillH, rgba(0x222222, 0.92f), 4.f);
            drawTextCenter(semiFont, hoveredItem->hotkey, 11.5f / semiFont->getHeight(), pillX + keyPillW * 0.5f,
                           pillY + pillH * 0.5f, Lazer::OsuColour::GrayF);
        }
    }
}
