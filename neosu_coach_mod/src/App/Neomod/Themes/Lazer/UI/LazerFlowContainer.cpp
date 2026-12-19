// Ported from ppy/osu-framework (Copyright (c) ppy Pty Ltd, MIT licence).
// Copyright (c) 2026, WH, All rights reserved.
#include "LazerFlowContainer.h"

#include <algorithm>
#include <cmath>
#include <unordered_set>

namespace Lazer::UI {
namespace {

LazerVector2 anchorFraction(LazerAnchor anchor) {
    switch(anchor) {
        case LazerAnchor::TopLeft: return {0.0, 0.0};
        case LazerAnchor::TopCentre: return {0.5, 0.0};
        case LazerAnchor::TopRight: return {1.0, 0.0};
        case LazerAnchor::CentreLeft: return {0.0, 0.5};
        case LazerAnchor::Centre: return {0.5, 0.5};
        case LazerAnchor::CentreRight: return {1.0, 0.5};
        case LazerAnchor::BottomLeft: return {0.0, 1.0};
        case LazerAnchor::BottomCentre: return {0.5, 1.0};
        case LazerAnchor::BottomRight: return {1.0, 1.0};
        case LazerAnchor::Custom: return {};
    }
    return {};
}

LazerVector2 relativeOrigin(const LazerDrawable& drawable) {
    const auto size = drawable.LayoutSize();
    const auto margin = drawable.Margin();
    if(drawable.Origin() != LazerAnchor::Custom) return anchorFraction(drawable.Origin());
    const auto origin = drawable.OriginPosition();
    return {size.x == 0.0 ? 0.0 : (origin.x + margin.left) / size.x,
            size.y == 0.0 ? 0.0 : (origin.y + margin.top) / size.y};
}

bool near(LazerVector2 a, LazerVector2 b) {
    return std::abs(a.x - b.x) <= 1e-7 && std::abs(a.y - b.y) <= 1e-7;
}

}  // namespace

LazerFlowContainer::LazerFlowContainer(LazerDrawableState initialState) : LazerContainer(initialState) {}

void LazerFlowContainer::UpdateSelf(double timeMs) {
    m_layoutValid = true;
    std::vector<FlowItem> items;
    items.reserve(Children().size());
    std::unordered_set<LazerDrawable*> alive;
    for(const auto& child : Children()) {
        if(!child->IsPresent()) continue;
        if(child->RelativePositionAxes() != LazerAxes::None) {
            m_layoutValid = false;
            return;
        }
        items.push_back({child.get(), child->LayoutSize(), relativeOrigin(*child), child->RelativeAnchorPosition()});
        alive.insert(child.get());
    }

    for(auto it = m_layoutTargets.begin(); it != m_layoutTargets.end();) {
        if(!alive.contains(it->first)) it = m_layoutTargets.erase(it);
        else ++it;
    }

    const auto positions = ComputeLayoutPositions(items);
    if(positions.size() != items.size()) {
        m_layoutValid = false;
        return;
    }

    // FlowContainer.cs:164-217 updates only changed targets; non-zero durations use a non-rewindable position transform.
    for(std::size_t i = 0; i < items.size(); ++i) {
        auto* child = items[i].drawable;
        const auto found = m_layoutTargets.find(child);
        if(found != m_layoutTargets.end() && near(found->second, positions[i])) continue;

        m_layoutTargets[child] = positions[i];
        if(m_layoutDuration > 0.0)
            child->MoveTo(positions[i], m_layoutDuration, m_layoutEasing);
        else
            child->Position(positions[i]);
    }
    LazerDrawable::UpdateSelf(timeMs);
}

std::vector<LazerVector2> LazerFillFlowContainer::ComputeLayoutPositions(const std::vector<FlowItem>& items) {
    std::vector<LazerVector2> result(items.size());
    if(items.empty()) return result;

    LazerVector2 maximum = MaximumSize();
    if(maximum.x == 0.0 && maximum.y == 0.0) {
        maximum = ChildSize();
        if(hasAxis(AutoSizeAxes(), LazerAxes::X)) maximum.x = std::numeric_limits<double>::max();
        if(hasAxis(AutoSizeAxes(), LazerAxes::Y)) maximum.y = std::numeric_limits<double>::max();
    }

    // FillFlowContainer.cs:123-204 tracks row extents and anchor-dependent spacing for each child.
    auto spacingFactor = [&](std::size_t index) {
        auto factor = items[index].origin;
        const auto anchor = items[index].drawable->Anchor();
        if(anchor == LazerAnchor::TopRight || anchor == LazerAnchor::CentreRight || anchor == LazerAnchor::BottomRight)
            factor.x = 1.0 - factor.x;
        if(anchor == LazerAnchor::BottomLeft || anchor == LazerAnchor::BottomCentre || anchor == LazerAnchor::BottomRight)
            factor.y = 1.0 - factor.y;
        return factor;
    };

    std::vector<std::size_t> rowIndices(items.size());
    std::vector<double> rowOffsetsToMiddle{0.0};
    double rowHeight = 0.0;
    double rowBeginOffset = spacingFactor(0).x * items[0].size.x;
    LazerVector2 current{};
    LazerVector2 size = items[0].size;

    for(std::size_t i = 0; i < items.size(); ++i) {
        const double rowWidth = rowBeginOffset + current.x + (1.0 - spacingFactor(i).x) * size.x;
        const bool vertical = m_direction == Direction::Vertical;
        if(m_direction != Direction::Horizontal && (rowWidth > maximum.x || vertical)) {
            current.x = 0.0;
            current.y += rowHeight;
            result[i] = current;
            rowOffsetsToMiddle.push_back(0.0);
            rowBeginOffset = spacingFactor(i).x * size.x;
            rowHeight = 0.0;
        } else {
            result[i] = current;
            rowOffsetsToMiddle.back() = rowBeginOffset - rowWidth / 2.0;
        }
        rowIndices[i] = rowOffsetsToMiddle.size() - 1;

        LazerVector2 stride{};
        if(i + 1 < items.size()) {
            stride = (LazerVector2{1.0, 1.0} - spacingFactor(i)) * size;
            size = items[i + 1].size;
            stride = stride + spacingFactor(i + 1) * size;
        }
        stride = stride + Spacing();
        rowHeight = std::max(rowHeight, stride.y);
        current.x += stride.x;
    }

    const double totalHeight = result.back().y;
    const auto ourAnchor = items[0].anchor;
    for(std::size_t i = 0; i < items.size(); ++i) {
        const auto anchor = items[i].anchor;
        if((m_direction == Direction::Vertical && std::abs(anchor.y - ourAnchor.y) > 1e-9) ||
           (m_direction == Direction::Horizontal && std::abs(anchor.x - ourAnchor.x) > 1e-9) ||
           (m_direction == Direction::Full && !near(anchor, ourAnchor))) {
            m_layoutValid = false;
            return {};
        }

        if(anchor.x == 0.5)
            result[i].x += rowOffsetsToMiddle[rowIndices[i]];
        else if(anchor.x == 1.0)
            result[i].x = -result[i].x;

        if(anchor.y == 0.5)
            result[i].y -= totalHeight / 2.0;
        else if(anchor.y == 1.0)
            result[i].y = -result[i].y;
    }
    return result;
}

}  // namespace Lazer::UI