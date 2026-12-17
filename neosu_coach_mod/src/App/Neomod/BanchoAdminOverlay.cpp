#include "BanchoAdminOverlay.h"

#include "Bancho.h"
#include "BanchoLeaderboard.h"
#include "Database.h"
#include "DatabaseBeatmap.h"
#include "Engine.h"
#include "Font.h"
#include "Graphics.h"
#include "KeyBindings.h"
#include "Mouse.h"
#include "NotificationOverlay.h"
#include "Osu.h"
#include "ResourceManager.h"
#include "UI.h"

#include <fmt/format.h>

#include <ctime>

namespace {
constexpr f32 MODAL_W = 460.f;
constexpr f32 MODAL_H_USER = 430.f;
constexpr f32 MODAL_H_MAP = 290.f;
constexpr f32 PAD = 18.f;
constexpr f32 ROW_H = 30.f;
constexpr f32 BTN_H = 28.f;
}  // namespace

BanchoAdminOverlay::BanchoAdminOverlay() : UIScreen() { this->bVisible = false; }

BanchoAdminOverlay::Rect BanchoAdminOverlay::getModalRect() const {
    const vec2 screen = osu ? osu->getVirtScreenSize() : engine->getScreenSize();
    const f32 h = (this->mode == Mode::USER_PERMISSIONS) ? MODAL_H_USER : MODAL_H_MAP;
    return Rect{
        .x = (screen.x - MODAL_W) * 0.5f,
        .y = (screen.y - h) * 0.5f,
        .w = MODAL_W,
        .h = h,
    };
}

void BanchoAdminOverlay::onResolutionChange(vec2 newResolution) { this->setSize(newResolution); }

void BanchoAdminOverlay::openUserPermissions(i32 userId, std::string username) {
    if(!BanchoAdmin::canManageUserPermissions()) return;
    this->mode = Mode::USER_PERMISSIONS;
    this->targetUserId = userId;
    this->targetUsername = std::move(username);
    this->targetSafeName = BanchoAdmin::sanitizeBanchoUsername(this->targetUsername);
    this->targetInfo = {};
    this->pendingUserRefreshAt = 0.0;
    this->wasLeftDown = mouse ? mouse->isLeftDown() : false;
    this->setSize(osu ? osu->getVirtScreenSize() : engine->getScreenSize());
    this->bVisible = true;
    this->refreshTargetUser();
}

void BanchoAdminOverlay::openBeatmapStatus(BanchoAdmin::BeatmapTarget target) {
    if(!BanchoAdmin::canManageBeatmapStatus()) return;
    this->mode = Mode::BEATMAP_STATUS;
    this->beatmapTarget = std::move(target);
    this->selectedStatusIdx = 0;
    this->selectedScopeIdx = 0;
    this->wasLeftDown = mouse ? mouse->isLeftDown() : false;
    this->setSize(osu ? osu->getVirtScreenSize() : engine->getScreenSize());
    this->bVisible = true;
}

void BanchoAdminOverlay::close() {
    this->bVisible = false;
    this->mode = Mode::NONE;
}

void BanchoAdminOverlay::refreshTargetUser() {
    if(this->targetUserId <= 0 && this->targetSafeName.empty()) return;
    this->targetLoading = true;
    const std::string query =
        (this->targetUserId > 0) ? std::to_string(this->targetUserId) : this->targetSafeName;
    const i32 expectedId = this->targetUserId;
    BanchoAdmin::fetchPlayerPrivileges(query, [this, expectedId](BanchoAdmin::PlayerPrivInfo info) {
        if(this->mode != Mode::USER_PERMISSIONS || this->targetUserId != expectedId) return;
        this->targetLoading = false;
        this->targetInfo = std::move(info);
        if(this->targetInfo.valid && !this->targetInfo.safeName.empty()) {
            this->targetSafeName = this->targetInfo.safeName;
        }
    });
}

void BanchoAdminOverlay::tick() {
    UIScreen::tick();

    const f64 now = engine->getTime();
    if(this->pendingUserRefreshAt > 0.0 && now >= this->pendingUserRefreshAt) {
        this->pendingUserRefreshAt = 0.0;
        if(this->bVisible && this->mode == Mode::USER_PERMISSIONS) {
            this->refreshTargetUser();
        }
    }

    if(this->pendingBeatmapRefreshAt > 0.0 && now >= this->pendingBeatmapRefreshAt) {
        this->pendingBeatmapRefreshAt = 0.0;
        if(db && this->pendingBeatmapMd5.length() > 0) {
            if(const DatabaseBeatmap *diff = db->getBeatmapDifficulty(this->pendingBeatmapMd5)) {
                BANCHO::Leaderboard::fetch_online_scores(diff);
            }
        }
    }
}

void BanchoAdminOverlay::updateInput(CBaseUIEventCtx &c) {
    if(!this->bVisible) {
        this->wasLeftDown = mouse ? mouse->isLeftDown() : false;
        return;
    }

    UIScreen::updateInput(c);

    const bool leftDown = mouse && mouse->isLeftDown();
    const bool justClicked = leftDown && !this->wasLeftDown;
    this->wasLeftDown = leftDown;

    if(justClicked && c.propagate_clicks) {
        const vec2 pos = mouse->getPos();
        const Rect modal = this->getModalRect();
        if(!modal.contains(pos)) {
            this->close();
        } else if(this->mode == Mode::USER_PERMISSIONS) {
            this->handleUserModalClick(pos);
        } else if(this->mode == Mode::BEATMAP_STATUS) {
            this->handleBeatmapModalClick(pos);
        }
    }

    c.propagate_clicks = false;
    c.propagate_hover = false;
}

void BanchoAdminOverlay::onKeyDown(KeyboardEvent &e) {
    if(!this->bVisible) return;
    if(e == KEY_ESCAPE) {
        this->close();
        e.consume();
        return;
    }
    e.consume();
}

void BanchoAdminOverlay::handleUserModalClick(vec2 pos) {
    const Rect modal = this->getModalRect();
    const u32 selfPriv = BanchoAdmin::getEffectiveSelfPriv();
    const bool isDev = (selfPriv & BanchoAdmin::PRIV_DEVELOPER) != 0;
    const bool isAdmin = (selfPriv & (BanchoAdmin::PRIV_ADMINISTRATOR | BanchoAdmin::PRIV_DEVELOPER)) != 0;
    const bool isMod =
        (selfPriv & (BanchoAdmin::PRIV_MODERATOR | BanchoAdmin::PRIV_ADMINISTRATOR | BanchoAdmin::PRIV_DEVELOPER)) != 0;

    f32 y = modal.y + PAD + 54.f;
    if(isDev && this->targetInfo.valid) {
        for(const auto &role : BanchoAdmin::ALL_ROLES) {
            Rect row{modal.x + PAD, y, modal.w - PAD * 2.f, ROW_H};
            if(row.contains(pos)) {
                const bool hasRole = (this->targetInfo.priv & role.bit) != 0;
                const std::string cmd = BanchoAdmin::formatPrivCommand(!hasRole, this->targetSafeName, role.banchoRole);
                if(BanchoAdmin::sendBanchoBotPM(cmd)) {
                    ui->getNotificationOverlay()->addToast(
                        fmt::format("Sent: {}", cmd), rgb(0x44ccff));
                    this->pendingUserRefreshAt = engine->getTime() + 0.8;
                }
                return;
            }
            y += ROW_H + 4.f;
        }
    } else {
        y += (ROW_H + 4.f) * 6.f;
    }

    y += 10.f;
    if(isMod) {
        const char *durations[] = {"10m", "1h", "24h"};
        const f32 btnW = 72.f;
        f32 x = modal.x + PAD;
        for(const char *dur : durations) {
            Rect btn{x, y, btnW, BTN_H};
            if(btn.contains(pos)) {
                const std::string cmd = BanchoAdmin::formatSilenceCommand(this->targetSafeName, dur, "in-game");
                if(BanchoAdmin::sendBanchoBotPM(cmd)) {
                    ui->getNotificationOverlay()->addToast(fmt::format("Silenced {} ({})", this->targetSafeName, dur),
                                                           rgb(0xffaa33));
                    this->pendingUserRefreshAt = engine->getTime() + 0.8;
                }
                return;
            }
            x += btnW + 8.f;
        }

        Rect unsilenceBtn{x, y, 96.f, BTN_H};
        if(unsilenceBtn.contains(pos)) {
            const std::string cmd = BanchoAdmin::formatUnsilenceCommand(this->targetSafeName, "in-game");
            if(BanchoAdmin::sendBanchoBotPM(cmd)) {
                ui->getNotificationOverlay()->addToast(fmt::format("Unsilenced {}", this->targetSafeName),
                                                       rgb(0x44dd88));
                this->pendingUserRefreshAt = engine->getTime() + 0.8;
            }
            return;
        }
    }

    y += BTN_H + 12.f;
    if(isAdmin) {
        const bool restricted = this->targetInfo.isRestricted();
        Rect restrictBtn{modal.x + PAD, y, 160.f, BTN_H};
        if(restrictBtn.contains(pos)) {
            const std::string cmd = BanchoAdmin::formatRestrictCommand(!restricted, this->targetSafeName, "in-game");
            if(BanchoAdmin::sendBanchoBotPM(cmd)) {
                ui->getNotificationOverlay()->addToast(
                    fmt::format("{} {}", restricted ? "Unrestricted" : "Restricted", this->targetSafeName),
                    restricted ? rgb(0x44dd88) : rgb(0xff5555));
                this->pendingUserRefreshAt = engine->getTime() + 0.8;
            }
            return;
        }
    }
}

void BanchoAdminOverlay::handleBeatmapModalClick(vec2 pos) {
    const Rect modal = this->getModalRect();
    f32 y = modal.y + PAD + 62.f;
    const f32 btnW = (modal.w - PAD * 2.f - 16.f) / 3.f;
    for(int i = 0; i < 3; i++) {
        Rect btn{modal.x + PAD + i * (btnW + 8.f), y, btnW, BTN_H};
        if(btn.contains(pos)) {
            this->selectedStatusIdx = i;
            return;
        }
    }

    y += BTN_H + 18.f;
    const f32 scopeW = (modal.w - PAD * 2.f - 8.f) * 0.5f;
    for(int i = 0; i < 2; i++) {
        Rect btn{modal.x + PAD + i * (scopeW + 8.f), y, scopeW, BTN_H};
        if(btn.contains(pos)) {
            this->selectedScopeIdx = i;
            return;
        }
    }

    y += BTN_H + 24.f;
    Rect applyBtn{modal.x + PAD, y, modal.w - PAD * 2.f, 34.f};
    if(applyBtn.contains(pos)) {
        const char *statuses[] = {"rank", "love", "unrank"};
        const char *scopes[] = {"map", "set"};
        const std::string npMsg = BanchoAdmin::formatNowPlayingAction(
            BanchoState::endpoint, this->beatmapTarget.setId, this->beatmapTarget.beatmapId,
            this->beatmapTarget.modeStr, this->beatmapTarget.artist, this->beatmapTarget.title,
            this->beatmapTarget.version);
        const std::string mapCmd =
            BanchoAdmin::formatMapCommand(statuses[this->selectedStatusIdx], scopes[this->selectedScopeIdx]);

        if(BanchoAdmin::sendBanchoBotPM(npMsg) && BanchoAdmin::sendBanchoBotPM(mapCmd)) {
            ui->getNotificationOverlay()->addToast(fmt::format("Sent: {}", mapCmd), rgb(0x44dd88));
            this->pendingBeatmapMd5 = this->beatmapTarget.md5;
            this->pendingBeatmapRefreshAt = engine->getTime() + 1.2;
        } else {
            ui->getNotificationOverlay()->addToast("Failed to send BanchoBot PM", rgb(0xff5555));
        }
        this->close();
    }
}

void BanchoAdminOverlay::draw() {
    if(!this->bVisible) return;

    const vec2 screen = osu ? osu->getVirtScreenSize() : engine->getScreenSize();
    g->setColor(argb(170, 0, 0, 0));
    g->fillRect(0, 0, screen.x, screen.y);

    const Rect modal = this->getModalRect();
    g->setColor(rgb(0x1b1e26));
    g->fillRect(modal.x, modal.y, modal.w, modal.h);
    g->setColor(rgb(0x3a4052));
    g->drawRect(modal.x, modal.y, modal.w, modal.h);

    McFont *font = engine->getDefaultFont();
    const auto drawText = [&](f32 x, f32 y, Color col, std::string_view text) {
        g->pushTransform();
        g->translate(x, y);
        g->setColor(col);
        g->drawString(font, text);
        g->popTransform();
    };

    if(this->mode == Mode::USER_PERMISSIONS) {
        drawText(modal.x + PAD, modal.y + PAD + 16.f, Colors::WHITE,
                 fmt::format("Manage permissions: {}", this->targetUsername));

        std::string statusLine = this->targetLoading ? "Loading..." :
            (!this->targetInfo.valid ? fmt::format("Error: {}", this->targetInfo.error) :
             fmt::format("priv={} | {} | {}", this->targetInfo.priv,
                         this->targetInfo.isRestricted() ? "RESTRICTED" : "Unrestricted",
                         this->targetInfo.isSilenced(std::time(nullptr)) ? "SILENCED" : "Active"));
        drawText(modal.x + PAD, modal.y + PAD + 38.f, rgb(0xaab4c8), statusLine);

        f32 y = modal.y + PAD + 54.f;
        const u32 selfPriv = BanchoAdmin::getEffectiveSelfPriv();
        const bool isDev = (selfPriv & BanchoAdmin::PRIV_DEVELOPER) != 0;
        const bool isAdmin = (selfPriv & (BanchoAdmin::PRIV_ADMINISTRATOR | BanchoAdmin::PRIV_DEVELOPER)) != 0;
        const bool isMod = (selfPriv & (BanchoAdmin::PRIV_MODERATOR | BanchoAdmin::PRIV_ADMINISTRATOR |
                                        BanchoAdmin::PRIV_DEVELOPER)) != 0;

        for(const auto &role : BanchoAdmin::ALL_ROLES) {
            const bool hasRole = this->targetInfo.valid && (this->targetInfo.priv & role.bit) != 0;
            g->setColor(hasRole ? rgb(0x274036) : rgb(0x252934));
            g->fillRect(modal.x + PAD, y, modal.w - PAD * 2.f, ROW_H);
            drawText(modal.x + PAD + 10.f, y + 20.f, isDev ? Colors::WHITE : rgb(0x778090),
                     fmt::format("[{}] {}", hasRole ? "X" : " ", role.label));
            y += ROW_H + 4.f;
        }

        y += 10.f;
        if(isMod) {
            const char *durations[] = {"10m", "1h", "24h"};
            f32 x = modal.x + PAD;
            for(const char *dur : durations) {
                g->setColor(rgb(0x4a3822));
                g->fillRect(x, y, 72.f, BTN_H);
                drawText(x + 12.f, y + 19.f, Colors::WHITE, fmt::format("Sil {}", dur));
                x += 80.f;
            }
            g->setColor(rgb(0x274036));
            g->fillRect(x, y, 96.f, BTN_H);
            drawText(x + 12.f, y + 19.f, Colors::WHITE, "Unsilence");
        }

        y += BTN_H + 12.f;
        if(isAdmin) {
            const bool restricted = this->targetInfo.isRestricted();
            g->setColor(restricted ? rgb(0x274036) : rgb(0x4d2326));
            g->fillRect(modal.x + PAD, y, 160.f, BTN_H);
            drawText(modal.x + PAD + 14.f, y + 19.f, Colors::WHITE, restricted ? "Unrestrict" : "Restrict");
        }
    } else if(this->mode == Mode::BEATMAP_STATUS) {
        drawText(modal.x + PAD, modal.y + PAD + 16.f, Colors::WHITE, "Manage ranked status");
        drawText(modal.x + PAD, modal.y + PAD + 38.f, rgb(0xaab4c8),
                 fmt::format("{} - {} [{}]", this->beatmapTarget.artist, this->beatmapTarget.title,
                             this->beatmapTarget.version));

        f32 y = modal.y + PAD + 62.f;
        const char *statusLabels[] = {"Ranked", "Loved", "Unranked"};
        const f32 btnW = (modal.w - PAD * 2.f - 16.f) / 3.f;
        for(int i = 0; i < 3; i++) {
            g->setColor(this->selectedStatusIdx == i ? rgb(0x2d5a88) : rgb(0x252934));
            g->fillRect(modal.x + PAD + i * (btnW + 8.f), y, btnW, BTN_H);
            drawText(modal.x + PAD + i * (btnW + 8.f) + 14.f, y + 19.f, Colors::WHITE, statusLabels[i]);
        }

        y += BTN_H + 18.f;
        const char *scopeLabels[] = {"This difficulty (map)", "Entire set (set)"};
        const f32 scopeW = (modal.w - PAD * 2.f - 8.f) * 0.5f;
        for(int i = 0; i < 2; i++) {
            g->setColor(this->selectedScopeIdx == i ? rgb(0x2d5a88) : rgb(0x252934));
            g->fillRect(modal.x + PAD + i * (scopeW + 8.f), y, scopeW, BTN_H);
            drawText(modal.x + PAD + i * (scopeW + 8.f) + 12.f, y + 19.f, Colors::WHITE, scopeLabels[i]);
        }

        y += BTN_H + 24.f;
        g->setColor(rgb(0x2e6b4e));
        g->fillRect(modal.x + PAD, y, modal.w - PAD * 2.f, 34.f);
        drawText(modal.x + PAD + 14.f, y + 22.f, Colors::WHITE, "Apply via BanchoBot");
    }
}
