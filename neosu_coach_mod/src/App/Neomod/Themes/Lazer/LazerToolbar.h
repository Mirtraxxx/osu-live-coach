#pragma once

#include "CBaseUIEventCtx.h"
#include "Color.h"
#include "Vectors.h"
#include "types.h"

#include <string>
#include <vector>

class LazerToolbar {
   public:
    static constexpr float HEIGHT = 40.0f;

    LazerToolbar();
    void update(CBaseUIEventCtx &c);
    void draw();
    bool isMouseOver() const;

   private:
    struct ToolbarItem {
        std::string id;
        char32_t icon{0};
        std::string label;
        std::string tooltip;
        bool isRightAligned{false};
        float x{0.0f};
        float width{44.0f};
        float hoverAnim{0.0f};
        bool hovered{false};
    };

    void rebuildLayout();
    void onItemClick(const std::string &id);

    std::vector<ToolbarItem> items;
    float slideY{-HEIGHT};
    float gradientAlpha{0.0f};
    float lastLayoutWidth{-1.0f};
    float lastFontHeight{-1.0f};
    float lastIconFontHeight{-1.0f};
    std::string lastUsername;
    double lastClockCheckTime{-1.0};
    long long lastClockMinute{-1};
};
