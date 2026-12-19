// Ported from ppy/osu-framework (Copyright (c) ppy Pty Ltd, MIT licence).
// Copyright (c) 2026, WH, All rights reserved.
#include "LazerScrollContainer.h"

#include "LazerEasing.h"
#include "Themes/Lazer/OsuColour.h"

#include <algorithm>
#include <cmath>

namespace Lazer::UI {
namespace {

constexpr std::uint8_t leftButton = 1u;
constexpr std::uint8_t rightButton = 4u;
constexpr double clampDecay = 0.012;
constexpr double overscrollEpsilon = 0.01;
constexpr double dragVelocityCutoff = 0.1;
constexpr double thumbWidth = 10.0;
constexpr double thumbPadding = 3.0;
constexpr double minimumThumbLength = 30.0;

LazerColour osuGray8() { return {136.0 / 255.0, 136.0 / 255.0, 136.0 / 255.0, 1.0}; }
LazerColour osuGrayF() { return {1.0, 1.0, 1.0, 1.0}; }
LazerColour osuGreen() { return {136.0 / 255.0, 179.0 / 255.0, 0.0, 1.0}; }

bool near(double a, double b) { return std::abs(a - b) <= 1e-6; }

}  // namespace

class LazerScrollThumb final : public LazerBox {
   public:
    explicit LazerScrollThumb(LazerScrollContainer* owner) : m_owner(owner) {
        Size({thumbWidth, minimumThumbLength});
        Alpha(0.0);
    }

    void Styled(bool value, LazerScrollDirection direction) {
        m_styled = value;
        if(value) {
            // OsuScrollContainer.cs:89-119 uses a 10px additive thumb, 3px margin, Gray8, GrayF, and Green highlight.
            Colour(osuGray8());
            Margin(direction == LazerScrollDirection::Vertical
                        ? LazerMarginPadding{0.0, thumbPadding, 0.0, thumbPadding}
                        : LazerMarginPadding{thumbPadding, 0.0, thumbPadding, 0.0});
        } else {
            Colour({0.65, 0.68, 0.72, 0.9});
        }
    }

    void OnHover() override {
        m_hovered = true;
        if(m_styled) FadeColour(osuGrayF(), 100.0);
    }

    void OnHoverLost() override {
        m_hovered = false;
        if(m_styled && !m_dragging) FadeColour(osuGray8(), 100.0);
    }

    bool HandlePositionalInput(const LazerInputEvent& event) override {
        const auto local = m_owner->localPosition(event.screenPosition);
        const double cursor = m_owner->axis(local);
        if(event.type == LazerInputEventType::MouseDown && event.mouseButton == leftButton) {
            m_dragging = true;
            m_owner->beginThumbDrag(cursor);
            if(m_styled) FadeColour(osuGreen(), 100.0);
            return true;
        }
        if(event.type == LazerInputEventType::MouseMove && m_dragging) {
            m_owner->moveThumb(cursor);
            return true;
        }
        if(event.type == LazerInputEventType::MouseUp && event.mouseButton == leftButton && m_dragging) {
            m_dragging = false;
            m_owner->endThumbDrag();
            if(m_styled) FadeColour(m_hovered ? osuGrayF() : osuGray8(), 100.0);
            return true;
        }
        if(event.type == LazerInputEventType::Click) return true;
        return false;
    }

   private:
    LazerScrollContainer* m_owner;
    bool m_styled{false};
    bool m_hovered{false};
    bool m_dragging{false};
};

LazerScrollContainer::LazerScrollContainer(LazerScrollDirection direction) : LazerScrollContainer(direction, false) {}

LazerScrollContainer::LazerScrollContainer(LazerScrollDirection direction, bool osuStyle)
    : m_direction(direction), m_osuStyle(osuStyle) {
    Masking(true);
    auto content = std::make_unique<LazerContainer>();
    content->Anchor(LazerAnchor::TopLeft);
    content->Origin(LazerAnchor::TopLeft);
    if(m_direction == LazerScrollDirection::Vertical) {
        content->RelativeSizeAxes(LazerAxes::X);
        content->Size({1.0, 0.0});
        content->AutoSizeAxes(LazerAxes::Y);
    } else {
        content->RelativeSizeAxes(LazerAxes::Y);
        content->Size({0.0, 1.0});
        content->AutoSizeAxes(LazerAxes::X);
    }
    m_scrollContent = static_cast<LazerContainer*>(AddChild(std::move(content)));

    auto scrollbar = std::make_unique<LazerScrollThumb>(this);
    static_cast<LazerScrollThumb*>(scrollbar.get())->Styled(osuStyle, direction);
    scrollbar->Depth(-1000.0);
    if(m_direction == LazerScrollDirection::Vertical) {
        scrollbar->Anchor(LazerAnchor::TopRight);
        scrollbar->Origin(LazerAnchor::TopRight);
    } else {
        scrollbar->Anchor(LazerAnchor::BottomLeft);
        scrollbar->Origin(LazerAnchor::BottomLeft);
    }
    m_scrollbar = static_cast<LazerBox*>(AddChild(std::move(scrollbar)));
}

LazerOsuScrollContainer::LazerOsuScrollContainer(LazerScrollDirection direction)
    : LazerScrollContainer(direction, true) {}

double LazerScrollContainer::axis(LazerVector2 value) const noexcept {
    return m_direction == LazerScrollDirection::Vertical ? value.y : value.x;
}

double LazerScrollContainer::AvailableContent() const noexcept {
    return m_direction == LazerScrollDirection::Vertical ? m_scrollContent->DrawSize().y : m_scrollContent->DrawSize().x;
}

double LazerScrollContainer::DisplayableContent() const noexcept {
    const auto size = ChildSize();
    return m_direction == LazerScrollDirection::Vertical ? size.y : size.x;
}

double LazerScrollContainer::ScrollableExtent() const noexcept {
    return std::max(AvailableContent() - DisplayableContent(), 0.0);
}

double LazerScrollContainer::Clamp(double value, double extension) const noexcept {
    return std::max(std::min(value, ScrollableExtent() + extension), -extension);
}

// ScrollContainer.cs:435-480 clamps target with ClampExtension and chooses jump decay unless a caller supplies a rate.
void LazerScrollContainer::ScrollTo(double value, bool animated, double distanceDecay) {
    m_target = Clamp(value, ClampExtension);
    if(animated) m_distanceDecay = distanceDecay >= 0.0 ? distanceDecay : DistanceDecayJump;
    else m_current = m_target;
}

void LazerScrollContainer::ScrollToStart(bool animated, bool allowDuringDrag) {
    if(!m_dragging || allowDuringDrag) ScrollTo(0.0, animated, DistanceDecayJump);
}

void LazerScrollContainer::ScrollToEnd(bool animated, bool allowDuringDrag) {
    if(!m_dragging || allowDuringDrag) ScrollTo(ScrollableExtent(), animated, DistanceDecayJump);
}

void LazerScrollContainer::ScrollBy(double offset, bool animated) { ScrollTo(m_target + offset, animated); }

double LazerScrollContainer::GetChildPosInContent(const LazerDrawable* drawable, LazerVector2 offset) const {
    if(!drawable) return 0.0;
    const auto contentInverse = m_scrollContent->WorldMatrix().Inverted();
    const auto local = contentInverse.TransformPoint(drawable->WorldMatrix().TransformPoint(offset));
    return axis(local);
}

void LazerScrollContainer::ScrollIntoView(LazerDrawable* drawable, bool animated, double extraScroll) {
    if(!drawable) return;
    const double first = GetChildPosInContent(drawable);
    const auto size = drawable->DrawSize();
    const double second = GetChildPosInContent(drawable, size);
    const double minimum = std::min(first, second);
    const double maximum = std::max(first, second);
    if(minimum < m_current || (minimum > m_current && std::abs(second - first) > DisplayableContent()))
        ScrollTo(minimum - extraScroll, animated);
    else if(maximum > m_current + DisplayableContent())
        ScrollTo(maximum - DisplayableContent() + extraScroll, animated);
}

void LazerScrollContainer::OffsetScrollPosition(double offset) {
    m_target += offset;
    m_current += offset;
}

LazerVector2 LazerScrollContainer::localPosition(LazerVector2 screenPosition) const {
    return WorldMatrix().Inverted().TransformPoint(screenPosition);
}

// Wheel and drag routing follows ScrollContainer.cs:264-412; right-button absolute scroll follows OsuScrollContainer.cs:65-72.
bool LazerScrollContainer::HandlePositionalInput(const LazerInputEvent& event) {
    if(event.type == LazerInputEventType::Scroll) {
        if(m_scrollContent->ChildCount() == 0) return false;
        const double delta = m_direction == LazerScrollDirection::Horizontal && event.scrollDelta.x != 0.0
                                 ? event.scrollDelta.x
                                 : event.scrollDelta.y;
        if(delta == 0.0) return false;
        const double decay = event.preciseScroll ? DistanceDecayPreciseScroll : DistanceDecayScroll;
        ScrollTo(m_target - ScrollDistance * delta, true, decay);
        return true;
    }
    if(event.type == LazerInputEventType::MouseDown) {
        if(event.mouseButton == rightButton && m_osuStyle) {
            ScrollToAbsolutePosition(event.screenPosition);
            return true;
        }
        if(event.mouseButton == leftButton && m_scrollContent->ChildCount() > 0) {
            const auto position = localPosition(event.screenPosition);
            m_dragPending = true;
            m_dragStartAxis = axis(position);
            m_target = m_current;
            return true;
        }
    }
    if(event.type == LazerInputEventType::MouseMove && m_dragPending) {
        const auto position = localPosition(event.screenPosition);
        if(!m_dragging && std::abs(axis(position) - m_dragStartAxis) >= 4.0) {
            auto start = position;
            if(m_direction == LazerScrollDirection::Vertical) start.y = m_dragStartAxis;
            else start.x = m_dragStartAxis;
            beginContentDrag(start);
        }
        if(m_dragging) moveContentDrag(position);
        return true;
    }
    if(event.type == LazerInputEventType::MouseUp && event.mouseButton == leftButton && m_dragPending) {
        if(m_dragging) endContentDrag();
        m_dragPending = false;
        return true;
    }
    return false;
}

void LazerScrollContainer::ScrollToAbsolutePosition(LazerVector2 screenPosition) {
    const double thumbLength = axis(m_scrollbar->DrawSize());
    const double travel = std::max(1.0, DisplayableContent() - thumbLength);
    const double barPosition = axis(localPosition(screenPosition)) - axis(m_scrollbar->Position());
    const double centreOffset = thumbLength * 0.5 * ScrollableExtent() / travel;
    ScrollTo(Clamp(barPosition * ScrollableExtent() / travel - centreOffset), true, DistanceDecayOnAbsoluteScroll);
}

// ScrollContainer.cs:333-386 tracks time-weighted drag deltas, half-distance overscroll, and release flick velocity.
void LazerScrollContainer::beginContentDrag(LazerVector2 position) {
    m_dragging = true;
    m_dragPending = true;
    m_dragLastAxis = axis(position);
    m_lastDragTime = Clock();
    m_averageDragTime = 0.0;
    m_averageDragDelta = 0.0;
}

void LazerScrollContainer::moveContentDrag(LazerVector2 position) {
    const double currentTime = Clock();
    const double timeDelta = std::max(0.0, currentTime - m_lastDragTime);
    const double cursor = axis(position);
    const double mouseDelta = cursor - m_dragLastAxis;
    const double decay = std::pow(0.95, timeDelta);
    m_averageDragTime = m_averageDragTime * decay + timeDelta;
    m_averageDragDelta = m_averageDragDelta * decay - mouseDelta;
    m_lastDragTime = currentTime;
    m_dragLastAxis = cursor;

    double scrollOffset = -mouseDelta;
    const double clampedOffset = Clamp(m_target + scrollOffset) - Clamp(m_target);
    scrollOffset = clampedOffset + (scrollOffset - clampedOffset) / 2.0;
    ScrollTo(m_target + scrollOffset, false);
}

void LazerScrollContainer::endContentDrag() {
    m_dragging = false;
    m_dragPending = false;
    if(m_averageDragTime <= 0.0) return;
    double velocity = m_averageDragDelta / m_averageDragTime;
    if(std::abs(std::pow(0.95, Clock() - m_lastDragTime) * velocity) < dragVelocityCutoff) velocity = 0.0;
    const double distance = velocity / (1.0 - std::exp(-DistanceDecayDrag));
    ScrollTo(m_target + distance, true, DistanceDecayDrag);
}

void LazerScrollContainer::beginThumbDrag(double cursorPosition) {
    m_thumbDragging = true;
    m_thumbDragOffset = cursorPosition - axis(m_scrollbar->Position());
}

void LazerScrollContainer::moveThumb(double cursorPosition) {
    if(!m_thumbDragging) return;
    const double length = axis(m_scrollbar->DrawSize());
    const double position = std::clamp(cursorPosition - m_thumbDragOffset, 0.0, std::max(0.0, DisplayableContent() - length));
    const double ratio = ScrollableExtent() <= 0.0 ? 0.0 : position / std::max(1.0, DisplayableContent() - length);
    ScrollTo(ratio * ScrollableExtent(), false);
}

void LazerScrollContainer::endThumbDrag() { m_thumbDragging = false; }

void LazerScrollContainer::updatePosition(double elapsedMs) {
    double localDecay = m_distanceDecay;
    // ScrollContainer.cs:529-555 clamps excessive targets, nudges overscroll at 0.012, then exponentially interpolates Current.
    if(!m_dragging && !near(m_current, Clamp(m_current)) && !near(m_target, Clamp(m_target, -overscrollEpsilon))) {
        m_target = Clamp(m_target, ClampExtension);
        if((m_current < m_target && m_target < 0.0) ||
           (m_current > m_target && m_target > ScrollableExtent()))
            localDecay = clampDecay * 2.0;
        const double decay = std::exp(-clampDecay * elapsedMs);
        m_target = Clamp(m_target) + (m_target - Clamp(m_target)) * decay;
        const double clampedTarget = Clamp(m_target);
        if(near(clampedTarget, m_target)) m_target = clampedTarget;
    }
    const double interpolation = std::exp(-localDecay * elapsedMs);
    m_current = m_target + (m_current - m_target) * interpolation;
    if(near(m_current, m_target)) m_current = m_target;
}

void LazerScrollContainer::applyCurrentToContent() {
    auto position = m_scrollContent->Position();
    if(m_direction == LazerScrollDirection::Vertical)
        position.y = -m_current + ScrollableExtent() * m_scrollContent->RelativeAnchorPosition().y;
    else
        position.x = -m_current + ScrollableExtent() * m_scrollContent->RelativeAnchorPosition().x;
    m_scrollContent->Position(position);
}

// ScrollContainer.cs:566-576 animates thumb size and visibility; OsuScrollContainer.cs:32, 87-123 supplies the styled dimensions.
void LazerScrollContainer::updateScrollbar() {
    const double viewportLength = DisplayableContent();
    const double available = AvailableContent();
    const bool overflow = available > viewportLength + 1.0;
    double thumbLength = viewportLength;
    if(available > 0.0) thumbLength = std::clamp(viewportLength * viewportLength / available, minimumThumbLength, viewportLength);
    thumbLength = std::min(thumbLength, viewportLength);

    if(!near(thumbLength, m_thumbTargetLength)) {
        m_thumbTargetLength = thumbLength;
        const auto size = m_direction == LazerScrollDirection::Vertical ? LazerVector2{thumbWidth, thumbLength}
                                                                        : LazerVector2{thumbLength, thumbWidth};
        m_scrollbar->ResizeTo(size, m_osuStyle ? 200.0 : 0.0, m_osuStyle ? LazerEasing::OutQuint : LazerEasing::None);
    }

    const double alpha = ScrollbarVisible && overflow ? 1.0 : 0.0;
    if(!near(alpha, m_lastScrollbarAlpha)) {
        m_lastScrollbarAlpha = alpha;
        m_scrollbar->FadeTo(alpha, m_osuStyle ? 200.0 : 0.0, m_osuStyle ? LazerEasing::OutQuint : LazerEasing::None);
    }

    const double scrollRatio = ScrollableExtent() <= 0.0 ? 0.0 : m_current / ScrollableExtent();
    const double travel = std::max(0.0, viewportLength - thumbLength);
    auto position = m_scrollbar->Position();
    if(m_direction == LazerScrollDirection::Vertical)
        position.y = travel * scrollRatio;
    else
        position.x = travel * scrollRatio;

    // ScrollContainer.cs:229-260 reserves scrollbar width only when it does not overlap content.
    if(!ScrollbarOverlapsContent && overflow) {
        if(m_direction == LazerScrollDirection::Vertical)
            m_scrollContent->Padding({0.0, thumbWidth + (m_osuStyle ? thumbPadding : 0.0), 0.0, 0.0});
        else
            m_scrollContent->Padding({0.0, 0.0, thumbWidth + (m_osuStyle ? thumbPadding : 0.0), 0.0});
    } else {
        m_scrollContent->Padding({});
    }
    if(!near(axis(position), m_lastScrollbarPosition)) {
        m_lastScrollbarPosition = axis(position);
        m_scrollbar->Position(position);
    }
}

void LazerScrollContainer::Update(double timeMs) {
    LazerContainer::Update(timeMs);
    const double elapsed = m_lastUpdateTime == 0.0 ? 0.0 : std::max(0.0, timeMs - m_lastUpdateTime);
    m_lastUpdateTime = timeMs;
    updatePosition(elapsed);
    applyCurrentToContent();
    updateScrollbar();
}

void LazerOsuScrollContainer::ScrollIntoView(LazerDrawable* drawable, bool animated, double extraScroll) {
    if(!drawable) return;
    const double first = GetChildPosInContent(drawable);
    const double second = GetChildPosInContent(drawable, drawable->DrawSize());
    const double minimum = std::min(first, second);
    const double maximum = std::max(first, second);
    if(minimum < Current() || (minimum > Current() && std::abs(second - first) > DisplayableContent()))
        ScrollTo(minimum - extraScroll, animated);
    else if(maximum > Current() + DisplayableContent())
        ScrollTo(maximum - DisplayableContent() + extraScroll, animated);
}

}  // namespace Lazer::UI