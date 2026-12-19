// Ported from ppy/osu-framework (Copyright (c) ppy Pty Ltd, MIT licence).
// Copyright (c) 2026, WH, All rights reserved.
#pragma once

#include "LazerContainer.h"
#include "LazerScrollContainer.h"

#include "MouseListener.h"
#include "UIScreen.h"

#include <string>

struct CBaseUIEventCtx;
class KeyboardEvent;

namespace Lazer::UI {

class LazerTestScene final : public UIOverlay, public MouseListener, public LazerContainer {
   public:
    LazerTestScene();
    ~LazerTestScene() override;

    void tick() override;
    void draw() override;
    void updateInput(CBaseUIEventCtx& context) override;
    void onResolutionChange(vec2 newResolution) override;
    void onButtonChange(ButtonEvent& event) override;
    void onKeyDown(KeyboardEvent& event) override;
    void onKeyUp(KeyboardEvent& event) override;
    void SetSyntheticHover(bool enabled) noexcept {
        m_syntheticCursor = true;
        m_syntheticHover = enabled;
        m_syntheticScrollbarHover = false;
    }
    void SetSyntheticScrollbarHover(bool enabled) noexcept { m_syntheticCursor = true; m_syntheticScrollbarHover = enabled; }
    void SetSyntheticScroll(double value) noexcept { m_pendingSyntheticScroll = value; m_hasPendingSyntheticScroll = true; }
    void SetPage(int page) noexcept { if(m_advancedPage) m_advancedPage->Alpha(page == 1 ? 1.0 : 0.0); }
    void ArmScreenshot(std::string path);

   protected:
    bool onWheel(WheelDelta vertical, WheelDelta horizontal) override;
    void UpdateSelf(double timeMs) override;

   private:
    void updateCanvas(vec2 resolution);

    bool m_inputConsumed{false};
    bool m_autoSizeChildAdded{false};
    LazerContainer* m_autoSizeContainer{nullptr};
    LazerContainer* m_advancedPage{nullptr};
    LazerOsuScrollContainer* m_scrollDemo{nullptr};
    bool m_syntheticScrollbarHover{false};
    bool m_hasPendingSyntheticScroll{false};
    double m_pendingSyntheticScroll{0.0};
    LazerDrawable* m_pressedDrawable{nullptr};
    LazerDrawable* m_hoverBox{nullptr};
    LazerVector2 m_cursor{};
    bool m_syntheticCursor{false};
    bool m_syntheticHover{false};
    std::string m_screenshotPath;
    unsigned int m_screenshotDelayFrames{0};
    unsigned int m_screenshotQueuedFrame{0};
    unsigned int m_frameCount{0};
};

}  // namespace Lazer::UI
