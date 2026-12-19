// Ported from ppy/osu-framework (Copyright (c) ppy Pty Ltd, MIT licence).
// Copyright (c) 2026, WH, All rights reserved.
#pragma once

#include "LazerContainer.h"

#include <unordered_map>

namespace Lazer::UI {

// Layout invalidation, child ordering, and animated position changes follow FlowContainer.cs:77-90, 147-217.
class LazerFlowContainer : public LazerContainer {
   public:
    explicit LazerFlowContainer(LazerDrawableState initialState = {});
    ~LazerFlowContainer() override = default;

    void LayoutDuration(double value) noexcept { m_layoutDuration = value; }
    [[nodiscard]] double LayoutDuration() const noexcept { return m_layoutDuration; }
    void LayoutEasing(LazerEasing value) noexcept { m_layoutEasing = value; }
    [[nodiscard]] LazerEasing LayoutEasing() const noexcept { return m_layoutEasing; }
    void MaximumSize(LazerVector2 value) noexcept { m_maximumSize = value; }
    [[nodiscard]] LazerVector2 MaximumSize() const noexcept { return m_maximumSize; }
    [[nodiscard]] bool LayoutValid() const noexcept { return m_layoutValid; }

   protected:
    struct FlowItem {
        LazerDrawable* drawable{};
        LazerVector2 size{};
        LazerVector2 origin{};
        LazerVector2 anchor{};
    };

    virtual std::vector<LazerVector2> ComputeLayoutPositions(const std::vector<FlowItem>& items) = 0;
    void UpdateSelf(double timeMs) override;
    bool m_layoutValid{true};

   private:
    double m_layoutDuration{0.0};
    LazerEasing m_layoutEasing{LazerEasing::None};
    LazerVector2 m_maximumSize{};
    std::unordered_map<LazerDrawable*, LazerVector2> m_layoutTargets;
};

// Direction, spacing, relative-anchor alignment, and wrapping follow FillFlowContainer.cs:46-76, 89-98, 99-297.
class LazerFillFlowContainer final : public LazerFlowContainer {
   public:
    enum class Direction : std::uint8_t { Full, Horizontal, Vertical };

    explicit LazerFillFlowContainer(LazerDrawableState initialState = {}) : LazerFlowContainer(initialState) {}

    void FlowDirection(Direction value) noexcept { m_direction = value; }
    [[nodiscard]] Direction FlowDirection() const noexcept { return m_direction; }
    void Spacing(LazerVector2 value) noexcept { m_spacing = value; }
    [[nodiscard]] LazerVector2 Spacing() const noexcept { return m_spacing; }

   protected:
    std::vector<LazerVector2> ComputeLayoutPositions(const std::vector<FlowItem>& items) override;

   private:
    Direction m_direction{Direction::Full};
    LazerVector2 m_spacing{};
};

}  // namespace Lazer::UI