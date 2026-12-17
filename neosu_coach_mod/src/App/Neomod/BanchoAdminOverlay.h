#pragma once

#include "BanchoAdmin.h"
#include "UIScreen.h"

#include <string>

class BanchoAdminOverlay final : public UIScreen {
   public:
    enum class Mode : u8 {
        NONE = 0,
        USER_PERMISSIONS,
        BEATMAP_STATUS,
    };

    BanchoAdminOverlay();

    void draw() override;
    void tick() override;
    void updateInput(CBaseUIEventCtx &c) override;
    void onResolutionChange(vec2 newResolution) override;
    void onKeyDown(KeyboardEvent &e) override;

    void openUserPermissions(i32 userId, std::string username);
    void openBeatmapStatus(BanchoAdmin::BeatmapTarget target);
    void close();

   private:
    struct Rect {
        f32 x{0.f};
        f32 y{0.f};
        f32 w{0.f};
        f32 h{0.f};

        [[nodiscard]] bool contains(vec2 p) const {
            return p.x >= x && p.x <= (x + w) && p.y >= y && p.y <= (y + h);
        }
    };

    [[nodiscard]] Rect getModalRect() const;
    void refreshTargetUser();
    void handleUserModalClick(vec2 pos);
    void handleBeatmapModalClick(vec2 pos);

    Mode mode{Mode::NONE};
    bool wasLeftDown{false};

    // User permissions state
    i32 targetUserId{0};
    std::string targetUsername{};
    std::string targetSafeName{};
    bool targetLoading{false};
    BanchoAdmin::PlayerPrivInfo targetInfo{};
    f64 pendingUserRefreshAt{0.0};

    // Beatmap status state
    BanchoAdmin::BeatmapTarget beatmapTarget{};
    int selectedStatusIdx{0};  // 0=rank, 1=love, 2=unrank
    int selectedScopeIdx{0};   // 0=map, 1=set
    f64 pendingBeatmapRefreshAt{0.0};
    MD5Hash pendingBeatmapMd5{};
};
