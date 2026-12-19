// Ported from ppy/osu-framework (Copyright (c) ppy Pty Ltd, MIT licence).
// Copyright (c) 2026, WH, All rights reserved.
#pragma once

#include "LazerContainer.h"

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
    }
    void ArmScreenshot(std::string path);

   protected:
    bool onWheel(WheelDelta vertical, WheelDelta horizontal) override;
    void UpdateSelf(double timeMs) override;

   private:
    void updateCanvas(vec2 resolution);

    bool m_inputConsumed{false};
    bool m_autoSizeChildAdded{false};
    LazerContainer* m_autoSizeContainer{nullptr};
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
