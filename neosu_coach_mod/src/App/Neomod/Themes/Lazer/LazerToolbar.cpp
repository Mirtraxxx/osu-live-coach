#include "Themes/Lazer/LazerToolbar.h"

#include "Bancho.h"
#include "Chat.h"
#include "Engine.h"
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
#include "OsuDirectScreen.h"
#include "Paths.h"
#include "ResourceManager.h"
#include "SongBrowser/SongBrowser.h"
#include "Themes/Lazer/OsuColour.h"
#include "Themes/ThemeManager.h"
#include "ThumbnailManager.h"
#include "TooltipOverlay.h"
#include "UI.h"
#include "UIUserContextMenu.h"
#include "UniString.h"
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
    constexpr int segments = 6;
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
        {"music", "music", Icons::MUSIC, "", "Now Playing", "Play or pause the current track", "", true, 0.f, 40.f},
        {"user", "player", Icons::USER, "Guest", "Profile", "View your profile & status", "", true, 0.f, 120.f},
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
    if(id == "notifications") return ui->getNotificationOverlay() && ui->getNotificationOverlay()->isVisible();
    return false;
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
            // ToolbarUserButton.cs: left padding + username + 6px gap + 32px avatar + right padding
            item.width = std::max(108.0f, textW + 32.0f + 26.0f);
        } else if(item.id == "clock") {
            item.width = 66.0f;
        } else {
            item.width = HEIGHT;  // ToolbarButton.cs: Width = Toolbar.HEIGHT (40)
        }
    }

    float leftX = 2.0f;
    for(auto &item : this->items) {
        if(!item.isRightAligned) {
            item.x = leftX;
            leftX += item.width;
            if(item.id == "home") leftX += 6.0f;  // visual separation before ruleset selector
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

bool LazerToolbar::isMouseOver() const {
    if(!ThemeManager::isLazer() || osu->isInPlayMode()) return false;
    const vec2 m = mouse->getPos();
    return m.y >= 0.0f && m.y <= HEIGHT && m.x >= 0.0f && m.x <= osu->getVirtScreenWidth();
}

void LazerToolbar::update(CBaseUIEventCtx &c) {
    if(!ThemeManager::isLazer() || osu->isInPlayMode()) return;

    this->syncUserAvatar();
    this->rebuildLayout();

    // Update clock & username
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
    } else if(id == "ruleset_osu") {
        // neomod is osu!standard; clicking stays in standard mode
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
            auto *chat = ui->getChat();
            if(chat->isVisible() && chat->user_list && chat->user_list->isVisible()) {
                // Switch directly from F9 dashboard to F8 chat
                chat->toggleDashboard();
            } else {
                chat->setVisible(!chat->isVisible());
            }
        }
    } else if(id == "userlist") {
        if(ui && ui->getChat()) {
            ui->getChat()->toggleDashboard();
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

    // 80px vertical black drop-gradient below toolbar on hover (Toolbar.cs)
    if(this->gradientAlpha > 0.005f) {
        const Color gradTop = rgba(0x000000, 0.7f * this->gradientAlpha);
        const Color gradBot = rgba(0x000000, 0.0f);
        g->fillGradient(0, static_cast<int>(this->slideY + HEIGHT), static_cast<int>(w), 80, gradTop, gradTop, gradBot,
                        gradBot);
    }

    // Base toolbar background: solid Gray(0.1f) (#191919)
    g->setColor(Color(Lazer::OsuColour::Gray(0.1f)).setA(0.98f));
    g->fillRectf(0.0f, this->slideY, w, HEIGHT);

    McFont *boldFont = osu->getLazerFontBold() ? osu->getLazerFontBold() : osu->getLazerFontSemi();
    McFont *semiFont = osu->getLazerFontSemi();
    McFont *regFont = osu->getLazerFontRegular() ? osu->getLazerFontRegular() : semiFont;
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

    const auto centeredText = [&](McFont *face, std::string_view text, float scale, float cx, float cy) {
        if(!face || text.empty()) return;
        const auto ink = face->getStringInkBounds(text);
        if(!ink) return;
        g->pushTransform();
        g->scale(scale, scale);
        g->translate(cx - (ink->left + ink->right) * scale * .5f,
                     this->slideY + cy - (ink->top + ink->bottom) * scale * .5f);
        g->drawString(face, text);
        g->popTransform();
    };

    const auto drawPngIcon = [&](const Image *img, float cx, float cy, float targetSize, Color tint) {
        if(!img || !img->isReady() || img->getWidth() <= 0 || img->getHeight() <= 0) return false;
        const float maxDim = static_cast<float>(std::max(img->getWidth(), img->getHeight()));
        const float s = targetSize / maxDim;
        g->setColor(tint);
        g->pushTransform();
        g->scale(s, s);
        g->translate(cx, this->slideY + cy);
        g->drawImage(img);
        g->popTransform();
        return true;
    };

    for(const auto &item : this->items) {
        if(item.hovered) hoveredItem = &item;

        constexpr float pad = 3.0f;  // ToolbarButton.cs: PADDING = 3
        constexpr float cornerRad = 6.0f;

        // Active overlay highlight: ToolbarOverlayToggleButton.cs (Carmine #FF0542, additive)
        if(item.id != "ruleset_osu" && item.activeAnim > 0.01f) {
            g->setBlendMode(DrawBlendMode::ADDITIVE);
            drawToolbarRect(item.x + pad, this->slideY + pad, item.width - pad * 2.f, HEIGHT - pad * 2.f,
                            Color(Lazer::OsuColour::Carmine).setA((180.f / 255.f) * item.activeAnim), cornerRad);
            g->setBlendMode(DrawBlendMode::ALPHA);
        }

        // Hover highlight: ToolbarButton.cs (Gray(80) additive, CornerRadius = 6)
        if(item.hoverAnim > 0.01f) {
            g->setBlendMode(DrawBlendMode::ADDITIVE);
            drawToolbarRect(item.x + pad, this->slideY + pad, item.width - pad * 2.f, HEIGHT - pad * 2.f,
                            rgba(0x505050, (180.f / 255.f) * item.hoverAnim), cornerRad);
            g->setBlendMode(DrawBlendMode::ALPHA);
        }

        // Click flash: ToolbarButton.cs (white additive flash)
        if(item.flashAnim > 0.01f) {
            g->setBlendMode(DrawBlendMode::ADDITIVE);
            drawToolbarRect(item.x + pad, this->slideY + pad, item.width - pad * 2.f, HEIGHT - pad * 2.f,
                            rgba(0xFFFFFF, (100.f / 255.f) * item.flashAnim), cornerRad);
            g->setBlendMode(DrawBlendMode::ALPHA);
        }

        // Subtle separator line after home (before ruleset selector) and around right-side groups
        if(item.id == "ruleset_osu") {
            g->setColor(rgba(0xFFFFFF, 0.10f));
            g->fillRectf(item.x - 3.0f, this->slideY + 9.0f, 1.0f, HEIGHT - 18.0f);
            // Active ruleset bottom indicator bar (ToolbarRulesetTabButton.cs)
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
            g->setColor(fgCol);
            centeredText(semiFont, item.label, textScale, cx, 12.f);
            g->setColor(rgba(0xBEBEBE, .85f));
            centeredText(semiFont, runBuf, subScale, cx, 29.f);
        } else if(item.id == "user") {
            // ToolbarUserButton.cs: username on the left + 32x32 rounded avatar on the right
            constexpr float avSize = 32.0f;
            const float avX = item.x + item.width - avSize - 6.0f;
            const float avY = this->slideY + (HEIGHT - avSize) * 0.5f;
            const float nameCenterX = (item.x + 8.0f + avX - 6.0f) * 0.5f;

            g->setColor(fgCol);
            centeredText(semiFont, item.label, textScale, nameCenterX, HEIGHT * 0.5f);

            drawToolbarRect(avX, avY, avSize, avSize, rgb(0x36313E), 4.0f);
            if(userAvatarImg && userAvatarImg->isReady()) {
                drawRoundedTexture(avX, avY, avSize, avSize, 4.0f, userAvatarImg, Colors::WHITE);
            } else {
                const Image *playerIcon = loadToolbarIcon("player");
                if(!drawPngIcon(playerIcon, avX + avSize * 0.5f, HEIGHT * 0.5f, 18.f, fgCol)) {
                    const auto glyph = UniString::to_utf8(std::u32string_view{&item.fallbackIcon, 1});
                    g->setColor(fgCol);
                    centeredText(iconFont, glyph, iconScale * 0.85f, avX + avSize * 0.5f, HEIGHT * 0.5f);
                }
            }
        } else {
            const Image *png = loadToolbarIcon(item.iconName);
            const float targetIconSize = (item.id == "ruleset_osu") ? 22.f : 20.f;
            if(!drawPngIcon(png, cx, HEIGHT * 0.5f, targetIconSize, fgCol) && item.fallbackIcon != 0) {
                const auto glyph = UniString::to_utf8(std::u32string_view{&item.fallbackIcon, 1});
                g->setColor(fgCol);
                centeredText(iconFont, glyph, iconScale, cx, HEIGHT * 0.5f);
            }
        }
    }

    // ToolbarButton.cs 2-line tooltip (Bold 22px TooltipMain + 14px TooltipSub + hotkey pill)
    if(hoveredItem != nullptr && boldFont && regFont && !hoveredItem->tooltipMain.empty()) {
        const float mainScale = 21.f / boldFont->getHeight();
        const float subTipScale = 14.f / regFont->getHeight();
        const float mainW = boldFont->getStringWidth(hoveredItem->tooltipMain) * mainScale;
        const float subTextW =
            hoveredItem->tooltipSub.empty() ? 0.f : regFont->getStringWidth(hoveredItem->tooltipSub) * subTipScale;
        const float keyTextW =
            hoveredItem->hotkey.empty() ? 0.f : semiFont->getStringWidth(hoveredItem->hotkey) * (11.5f / semiFont->getHeight());
        const float keyPillW = hoveredItem->hotkey.empty() ? 0.f : (keyTextW + 12.f);
        const float subTotalW = subTextW + (keyPillW > 0.f ? (6.f + keyPillW) : 0.f);

        const float anchorX = hoveredItem->isRightAligned ? (hoveredItem->x + hoveredItem->width - 5.f)
                                                          : (hoveredItem->x + 5.f);
        const float mainX = hoveredItem->isRightAligned ? std::max(10.f, anchorX - mainW) : anchorX;
        const float subX = hoveredItem->isRightAligned ? std::max(10.f, anchorX - subTotalW) : anchorX;
        const float mainY = this->slideY + HEIGHT + 24.f;
        const float subY = mainY + 20.f;

        // Main title + shadow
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

        // Subtitle + hotkey badge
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
            const float hkScale = 11.5f / semiFont->getHeight();
            const auto ink = semiFont->getStringInkBounds(hoveredItem->hotkey);
            if(ink) {
                g->setColor(Lazer::OsuColour::GrayF);
                g->pushTransform();
                g->scale(hkScale, hkScale);
                g->translate(pillX + keyPillW * 0.5f - (ink->left + ink->right) * hkScale * 0.5f,
                             pillY + pillH * 0.5f - (ink->top + ink->bottom) * hkScale * 0.5f);
                g->drawString(semiFont, hoveredItem->hotkey);
                g->popTransform();
            }
        }
    }
}
