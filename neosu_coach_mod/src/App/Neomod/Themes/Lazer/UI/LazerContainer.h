// Ported from ppy/osu-framework (Copyright (c) ppy Pty Ltd, MIT licence).
// Copyright (c) 2026, WH, All rights reserved.
#pragma once

#include "LazerDrawable.h"

#include <memory>
#include <vector>

namespace Lazer::UI {

class LazerContainer : public LazerDrawable {
   public:
    explicit LazerContainer(LazerDrawableState initialState = {});
    ~LazerContainer() override = default;

    LazerDrawable* AddChild(std::unique_ptr<LazerDrawable> child);
    bool RemoveChild(LazerDrawable* child);
    [[nodiscard]] std::size_t ChildCount() const noexcept { return m_children.size(); }
    [[nodiscard]] const std::vector<std::unique_ptr<LazerDrawable>>& Children() const noexcept { return m_children; }

    void Padding(LazerMarginPadding value) noexcept { m_padding = value; }
    [[nodiscard]] LazerMarginPadding Padding() const noexcept { return m_padding; }
    [[nodiscard]] LazerVector2 ChildSize() const;
    [[nodiscard]] LazerVector2 ChildOffset() const;
    void RelativeChildSize(LazerVector2 value) noexcept { m_relativeChildSize = value; }
    [[nodiscard]] LazerVector2 RelativeChildSize() const noexcept { return m_relativeChildSize; }
    void RelativeChildOffset(LazerVector2 value) noexcept { m_relativeChildOffset = value; }
    [[nodiscard]] LazerVector2 RelativeChildOffset() const noexcept { return m_relativeChildOffset; }
    [[nodiscard]] LazerVector2 RelativeToAbsoluteFactor() const;

    void AutoSizeAxes(LazerAxes value) noexcept { m_autoSizeAxes = value; }
    [[nodiscard]] LazerAxes AutoSizeAxes() const noexcept { return m_autoSizeAxes; }
    void AutoSizeDuration(double value) noexcept { m_autoSizeDuration = value; }
    [[nodiscard]] double AutoSizeDuration() const noexcept { return m_autoSizeDuration; }
    void AutoSizeEasing(LazerEasing value) noexcept { m_autoSizeEasing = value; }
    [[nodiscard]] LazerEasing AutoSizeEasing() const noexcept { return m_autoSizeEasing; }

    // Returns the front-to-back hit set and consumes pointer events at the first handler returning true.
    bool RouteInput(const LazerInputEvent& event);
    bool RouteKeyInput(const LazerInputEvent& event);
    [[nodiscard]] const std::vector<LazerDrawable*>& HoveredDrawables() const noexcept { return m_hovered; }

    void Update(double timeMs) override;

   protected:
    void DrawChildren(Graphics* graphics) override;

   private:
    [[nodiscard]] std::vector<LazerDrawable*> SortedChildren(bool frontToBack) const;
    void collectHitTargets(LazerVector2 screenPosition, std::vector<LazerDrawable*>& hits);
    void updateHovered(const std::vector<LazerDrawable*>& hits);
    void clearPointerCaptureFor(const LazerDrawable* subtree);
    [[nodiscard]] LazerVector2 computeAutoSize() const;
    [[nodiscard]] LazerVector2 requiredParentSizeToFit(const LazerDrawable& child) const;

    std::vector<std::unique_ptr<LazerDrawable>> m_children;
    std::vector<LazerDrawable*> m_hovered;
    LazerDrawable* m_pointerCapture{nullptr};
    LazerMarginPadding m_padding{};
    LazerVector2 m_relativeChildSize{1.0, 1.0};
    LazerVector2 m_relativeChildOffset{};
    LazerAxes m_autoSizeAxes{LazerAxes::None};
    double m_autoSizeDuration{0.0};
    LazerEasing m_autoSizeEasing{LazerEasing::None};
    bool m_hasAutoSizeTarget{false};
    LazerVector2 m_lastAutoSizeTarget{};
};

}  // namespace Lazer::UI
