// Ported from ppy/osu-framework (Copyright (c) ppy Pty Ltd, MIT licence).
// Copyright (c) 2026, WH, All rights reserved.
#pragma once

#include "LazerBox.h"
#include "LazerContainer.h"

#include <memory>

namespace Lazer::UI {

enum class LazerScrollDirection : std::uint8_t { Vertical, Horizontal };

// Scroll defaults, target/current state, clamping, and exponential interpolation follow ScrollContainer.cs:83-149, 529-555.
class LazerScrollContainer : public LazerContainer {
   public:
    explicit LazerScrollContainer(LazerScrollDirection direction = LazerScrollDirection::Vertical);
    ~LazerScrollContainer() override = default;

    [[nodiscard]] LazerScrollDirection ScrollDirection() const noexcept { return m_direction; }
    [[nodiscard]] LazerContainer* ScrollContent() const noexcept { return m_scrollContent; }
    [[nodiscard]] LazerBox* Scrollbar() const noexcept { return m_scrollbar; }
    [[nodiscard]] double Current() const noexcept { return m_current; }
    [[nodiscard]] double Target() const noexcept { return m_target; }
    [[nodiscard]] double AvailableContent() const noexcept;
    [[nodiscard]] double DisplayableContent() const noexcept;
    [[nodiscard]] double ScrollableExtent() const noexcept;
    [[nodiscard]] bool IsDragging() const noexcept { return m_dragging; }

    double ScrollDistance{80.0};
    double DistanceDecayScroll{0.01};
    double DistanceDecayPreciseScroll{0.05};
    double DistanceDecayDrag{0.0035};
    double DistanceDecayJump{0.01};
    double DistanceDecayOnAbsoluteScroll{0.02};
    double ClampExtension{500.0};
    bool ScrollbarVisible{true};
    bool ScrollbarOverlapsContent{true};

    void ScrollTo(double value, bool animated = true, double distanceDecay = -1.0);
    void ScrollToStart(bool animated = true, bool allowDuringDrag = false);
    void ScrollToEnd(bool animated = true, bool allowDuringDrag = false);
    void ScrollBy(double offset, bool animated = true);
    void ScrollIntoView(LazerDrawable* drawable, bool animated = true, double extraScroll = 0.0);
    [[nodiscard]] double GetChildPosInContent(const LazerDrawable* drawable, LazerVector2 offset = {}) const;
    void OffsetScrollPosition(double offset);

    bool HandlePositionalInput(const LazerInputEvent& event) override;
    void Update(double timeMs) override;

   protected:
    LazerScrollContainer(LazerScrollDirection direction, bool osuStyle);
    void ScrollToAbsolutePosition(LazerVector2 screenPosition);

   private:
    friend class LazerScrollThumb;
    [[nodiscard]] double Clamp(double value, double extension = 0.0) const noexcept;
    [[nodiscard]] LazerVector2 localPosition(LazerVector2 screenPosition) const;
    void updatePosition(double elapsedMs);
    void updateScrollbar();
    void applyCurrentToContent();
    void beginThumbDrag(double cursorPosition);
    void moveThumb(double cursorPosition);
    void endThumbDrag();
    void beginContentDrag(LazerVector2 position);
    void moveContentDrag(LazerVector2 position);
    void endContentDrag();
    [[nodiscard]] double axis(LazerVector2 value) const noexcept;

    LazerScrollDirection m_direction;
    LazerContainer* m_scrollContent{};
    LazerBox* m_scrollbar{};
    double m_current{0.0};
    double m_target{0.0};
    double m_distanceDecay{0.01};
    double m_lastUpdateTime{0.0};
    double m_lastDragTime{0.0};
    double m_averageDragTime{0.0};
    double m_averageDragDelta{0.0};
    double m_dragLastAxis{0.0};
    double m_dragStartAxis{0.0};
    double m_thumbDragOffset{0.0};
    double m_thumbTargetLength{-1.0};
    double m_lastScrollbarAlpha{-1.0};
    double m_lastScrollbarPosition{-1.0};
    bool m_dragging{false};
    bool m_dragPending{false};
    bool m_thumbDragging{false};
    bool m_osuStyle{false};
};

// OsuScrollContainer constants and scrollbar hover/drag styling follow osu.Game/Graphics/Containers/OsuScrollContainer.cs:32-149.
class LazerOsuScrollContainer final : public LazerScrollContainer {
   public:
    explicit LazerOsuScrollContainer(LazerScrollDirection direction = LazerScrollDirection::Vertical);
    void ScrollIntoView(LazerDrawable* drawable, bool animated = true, double extraScroll = 0.0);
};

}  // namespace Lazer::UI