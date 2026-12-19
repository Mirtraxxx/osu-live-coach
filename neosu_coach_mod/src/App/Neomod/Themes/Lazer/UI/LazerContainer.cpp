// Ported from ppy/osu-framework (Copyright (c) ppy Pty Ltd, MIT licence).
// Copyright (c) 2026, WH, All rights reserved.
#include "LazerContainer.h"

#include <algorithm>
#include <cmath>

namespace Lazer::UI {
namespace {

constexpr std::uint8_t dragPointerButton = 1u;  // MouseButtonFlags::MF_LEFT.

}  // namespace

LazerContainer::LazerContainer(LazerDrawableState initialState) : LazerDrawable(initialState) {}

LazerDrawable* LazerContainer::AddChild(std::unique_ptr<LazerDrawable> child) {
    if(!child) return nullptr;
    child->SetParent(this);
    auto* raw = child.get();
    m_children.push_back(std::move(child));
    return raw;
}

bool LazerContainer::RemoveChild(LazerDrawable* child) {
    const auto found = std::find_if(m_children.begin(), m_children.end(),
                                    [child](const auto& owned) { return owned.get() == child; });
    if(found == m_children.end()) return false;
    if(std::find(m_hovered.begin(), m_hovered.end(), child) != m_hovered.end()) child->OnHoverLost();
    clearPointerCaptureFor(child);
    std::erase(m_hovered, child);
    (*found)->SetParent(nullptr);
    m_children.erase(found);
    return true;
}

void LazerContainer::clearPointerCaptureFor(const LazerDrawable* subtree) {
    // RouteInput can be owned by an ancestor of the container removing this subtree.
    const auto inSubtree = [subtree](const LazerDrawable* element) {
        for(; element; element = element->Parent()) {
            if(element == subtree) return true;
        }
        return false;
    };
    for(auto* owner = this; owner; owner = owner->Parent()) {
        if(inSubtree(owner->m_pointerCapture)) owner->m_pointerCapture = nullptr;
        // Hover is cached by the same owner. Drop references before the subtree is destroyed;
        // the next pointer event must not notify an already-removed drawable.
        std::erase_if(owner->m_hovered, inSubtree);
    }
}

LazerVector2 LazerContainer::ChildSize() const { return DrawSize() - m_padding.Total(); }

LazerVector2 LazerContainer::ChildOffset() const { return {m_padding.left, m_padding.top}; }

LazerVector2 LazerContainer::RelativeToAbsoluteFactor() const {
    return ChildSize() / m_relativeChildSize;
}

std::vector<LazerDrawable*> LazerContainer::SortedChildren(bool frontToBack) const {
    std::vector<LazerDrawable*> sorted;
    sorted.reserve(m_children.size());
    for(const auto& child : m_children) sorted.push_back(child.get());

    // CompositeDrawable.cs:404-408 draws higher Depth first (behind) and lower Depth last (in front).
    std::stable_sort(sorted.begin(), sorted.end(), [](const LazerDrawable* lhs, const LazerDrawable* rhs) {
        return lhs->Depth() > rhs->Depth();
    });
    if(frontToBack) std::reverse(sorted.begin(), sorted.end());
    return sorted;
}

void LazerContainer::DrawChildren(Graphics* graphics) {
    for(auto* child : SortedChildren(false)) child->Draw(graphics);
}

void LazerContainer::Update(double timeMs) {
    LazerDrawable::Update(timeMs);
    for(auto* child : SortedChildren(false)) child->Update(timeMs);

    for(const auto& child : m_children) {
        if(timeMs >= child->LifetimeEnd() && std::find(m_hovered.begin(), m_hovered.end(), child.get()) != m_hovered.end()) {
            child->OnHoverLost();
            std::erase(m_hovered, child.get());
        }
    }
    std::erase_if(m_children, [this, timeMs](const auto& child) {
        if(timeMs < child->LifetimeEnd()) return false;
        clearPointerCaptureFor(child.get());
        child->SetParent(nullptr);
        return true;
    });

    if(AutoSizeAxes() == LazerAxes::None) return;
    const auto computed = computeAutoSize() + m_padding.Total();
    const auto current = Size();
    const auto target = LazerVector2{hasAxis(AutoSizeAxes(), LazerAxes::X) ? computed.x : current.x,
                                     hasAxis(AutoSizeAxes(), LazerAxes::Y) ? computed.y : current.y};
    const bool targetChanged = !m_hasAutoSizeTarget || std::abs(target.x - m_lastAutoSizeTarget.x) > 1e-9 ||
                               std::abs(target.y - m_lastAutoSizeTarget.y) > 1e-9;
    if(targetChanged && (std::abs(target.x - current.x) > 1e-9 || std::abs(target.y - current.y) > 1e-9)) {
        m_hasAutoSizeTarget = true;
        m_lastAutoSizeTarget = target;
        ResizeTo(target, AutoSizeDuration(), AutoSizeEasing());
        SetClock(timeMs);
    }
}

LazerVector2 LazerContainer::requiredParentSizeToFit(const LazerDrawable& child) const {
    // Port of Drawable.computeRequiredParentSizeToFit (Drawable.cs:1662-1694), evaluated in this
    // container's unpadded child coordinate space as CompositeDrawable.computeAutoSize does.
    const auto anchor = child.RelativeAnchorPosition();
    const auto parentSize = DrawSize();
    const LazerVector2 anchorPosition{anchor.x * parentSize.x, anchor.y * parentSize.y};
    const auto parentInverse = WorldMatrix().Inverted();
    const auto drawSize = child.DrawSize();
    const auto layoutSize = child.LayoutSize();
    const auto margin = child.Margin();
    const std::array<LazerVector2, 4> layoutCorners{{
        {-margin.left, -margin.top},
        {layoutSize.x - margin.left, -margin.top},
        {drawSize.x + margin.right, drawSize.y + margin.bottom},
        {-margin.left, layoutSize.y - margin.top},
    }};
    const auto paddingOffset = ChildOffset();
    const auto paddingTotal = m_padding.Total();
    const LazerVector2 paddingAdjustment{anchor.x * paddingTotal.x - paddingOffset.x,
                                         anchor.y * paddingTotal.y - paddingOffset.y};
    LazerVector2 minimum{std::numeric_limits<double>::max(), std::numeric_limits<double>::max()};
    LazerVector2 maximum{std::numeric_limits<double>::lowest(), std::numeric_limits<double>::lowest()};
    for(const auto& point : layoutCorners) {
        auto inParent = parentInverse.TransformPoint(child.WorldMatrix().TransformPoint(point)) + paddingAdjustment;
        minimum.x = std::min(minimum.x, inParent.x);
        minimum.y = std::min(minimum.y, inParent.y);
        maximum.x = std::max(maximum.x, inParent.x);
        maximum.y = std::max(maximum.y, inParent.y);
    }

    const auto ratio1 = LazerVector2{anchor.x <= 0.0 ? 0.0 : 1.0 / anchor.x,
                                      anchor.y <= 0.0 ? 0.0 : 1.0 / anchor.y};
    const auto ratio2 = LazerVector2{anchor.x >= 1.0 ? 0.0 : 1.0 / (1.0 - anchor.x),
                                      anchor.y >= 1.0 ? 0.0 : 1.0 / (1.0 - anchor.y)};
    const auto topLeftOffset = anchorPosition - minimum;
    const auto topLeftSize1 = LazerVector2{topLeftOffset.x * ratio1.x, topLeftOffset.y * ratio1.y};
    const auto topLeftSize2 = LazerVector2{-topLeftOffset.x * ratio2.x, -topLeftOffset.y * ratio2.y};
    const auto bottomRightOffset = anchorPosition - maximum;
    const auto bottomRightSize1 = LazerVector2{bottomRightOffset.x * ratio1.x, bottomRightOffset.y * ratio1.y};
    const auto bottomRightSize2 = LazerVector2{-bottomRightOffset.x * ratio2.x, -bottomRightOffset.y * ratio2.y};
    return {std::max({topLeftSize1.x, topLeftSize2.x, bottomRightSize1.x, bottomRightSize2.x}),
            std::max({topLeftSize1.y, topLeftSize2.y, bottomRightSize1.y, bottomRightSize2.y})};
}

LazerVector2 LazerContainer::computeAutoSize() const {
    // CompositeDrawable.cs:1899-1938 measures only present children and ignores bypassed axes.
    LazerVector2 maximum{};
    for(const auto& child : m_children) {
        if(!child->IsPresent()) continue;
        const auto required = requiredParentSizeToFit(*child);
        const auto bypass = child->BypassAutoSizeAxes();
        if(!hasAxis(bypass, LazerAxes::X)) maximum.x = std::max(maximum.x, required.x);
        if(!hasAxis(bypass, LazerAxes::Y)) maximum.y = std::max(maximum.y, required.y);
    }
    if(!hasAxis(AutoSizeAxes(), LazerAxes::X)) maximum.x = DrawSize().x;
    if(!hasAxis(AutoSizeAxes(), LazerAxes::Y)) maximum.y = DrawSize().y;
    return maximum;
}

void LazerContainer::collectHitTargets(LazerVector2 screenPosition, std::vector<LazerDrawable*>& hits) {
    const auto ownLocalPosition = WorldMatrix().Inverted().TransformPoint(screenPosition);
    if(Masking() && !ReceivePositionalInputAt(ownLocalPosition)) return;

    for(auto* child : SortedChildren(true)) {
        if(!child->IsPresent()) continue;
        if(auto* container = dynamic_cast<LazerContainer*>(child)) container->collectHitTargets(screenPosition, hits);
        const auto localPosition = child->WorldMatrix().Inverted().TransformPoint(screenPosition);
        if(child->ReceivePositionalInputAt(localPosition)) hits.push_back(child);
    }
    if(ReceivePositionalInputAt(ownLocalPosition)) hits.push_back(this);
}

void LazerContainer::updateHovered(const std::vector<LazerDrawable*>& hits) {
    for(auto* previous : m_hovered) {
        if(std::find(hits.begin(), hits.end(), previous) == hits.end()) previous->OnHoverLost();
    }
    for(auto* current : hits) {
        if(std::find(m_hovered.begin(), m_hovered.end(), current) == m_hovered.end()) current->OnHover();
    }
    m_hovered = hits;
}

bool LazerContainer::RouteInput(const LazerInputEvent& event) {
    std::vector<LazerDrawable*> hits;
    collectHitTargets(event.screenPosition, hits);
    updateHovered(hits);

    // ScrollContainer.cs:264-386 captures a left-button drag through movement and release.
    // Keep the consumer across pointer movement so release velocity is measured even outside its bounds.
    const bool dragReleased = event.type == LazerInputEventType::MouseUp && event.mouseButton == dragPointerButton;
    if(m_pointerCapture && (event.type == LazerInputEventType::MouseMove || dragReleased)) {
        auto* captured = m_pointerCapture;
        if(dragReleased) m_pointerCapture = nullptr;
        return captured->HandlePositionalInput(event);
    }

    for(auto* target : hits) {
        if(!target->HandlePositionalInput(event)) continue;
        if(event.type == LazerInputEventType::MouseDown && event.mouseButton == dragPointerButton && !m_pointerCapture)
            m_pointerCapture = target;
        return true;
    }
    return false;
}

bool LazerContainer::RouteKeyInput(const LazerInputEvent& event) {
    for(auto* child : SortedChildren(true)) {
        if(!child->IsPresent()) continue;
        bool handled = false;
        if(auto* container = dynamic_cast<LazerContainer*>(child)) handled = container->RouteKeyInput(event);
        if(handled) return true;
        if(event.type == LazerInputEventType::KeyDown && child->OnKeyDown(event.keyCode)) return true;
        if(event.type == LazerInputEventType::KeyUp && child->OnKeyUp(event.keyCode)) return true;
    }
    if(event.type == LazerInputEventType::KeyDown) return OnKeyDown(event.keyCode);
    if(event.type == LazerInputEventType::KeyUp) return OnKeyUp(event.keyCode);
    return false;
}

}  // namespace Lazer::UI
