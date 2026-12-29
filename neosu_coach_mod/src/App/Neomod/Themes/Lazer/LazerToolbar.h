#pragma once

#include "CBaseUIEventCtx.h"
#include "Color.h"
#include "Vectors.h"
#include "types.h"

#include <memory>
#include <string>
#include <vector>

struct ThumbIdentifier;

class LazerToolbar {
   public:
    static constexpr float HEIGHT = 40.0f;

    enum class Popover : u8 {
        None,
        NowPlaying,
        Profile,
        Notifications,
    };

    LazerToolbar();
    ~LazerToolbar();
    void update(CBaseUIEventCtx &c);
    void draw();
    bool isMouseOver() const;

   private:
    struct ToolbarItem {
        std::string id;
        std::string iconName;
        char32_t fallbackIcon{0};
        std::string label;
        std::string tooltipMain;
        std::string tooltipSub;
        std::string hotkey;
        bool isRightAligned{false};
        float x{0.0f};
        float width{40.0f};
        float hoverAnim{0.0f};
        float activeAnim{0.0f};
        float flashAnim{0.0f};
        bool hovered{false};
        bool active{false};
    };

    void rebuildLayout();
    void onItemClick(const std::string &id);
    bool isItemActive(const std::string &id) const;
    void syncUserAvatar();

    bool updatePopover(CBaseUIEventCtx &c);
    bool updateUpdateNotification(CBaseUIEventCtx &c);
    void drawPopover();
    void drawNowPlayingPopover();
    void drawProfilePopover();
    void drawNotificationsDrawer();
    void drawUpdateNotificationCard(float x, float y, float w, float h, bool inDrawer);
    void activateUpdateNotification();
    McRect getPopoverRect() const;
    McRect getUpdateToastRect() const;

    std::vector<ToolbarItem> items;
    float slideY{-HEIGHT};
    float gradientAlpha{0.0f};
    float lastLayoutWidth{-1.0f};
    float lastFontHeight{-1.0f};
    float lastIconFontHeight{-1.0f};
    std::string lastUsername;
    double lastClockCheckTime{-1.0};
    long long lastClockMinute{-1};

    Popover activePopover{Popover::None};
    float popoverAnim{0.0f};
    std::string tooltipSuppressedId;

    int lastUpdateStatus{0};
    bool updateToastDismissed{false};
    float updateToastFlash{0.0f};

    i32 cachedAvatarUid{0};
    std::string cachedAvatarEndpoint;
    std::unique_ptr<ThumbIdentifier> userAvatarThumb;
};
