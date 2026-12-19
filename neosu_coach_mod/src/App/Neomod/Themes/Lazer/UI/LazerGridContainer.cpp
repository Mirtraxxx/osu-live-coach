// Ported from ppy/osu-framework (Copyright (c) ppy Pty Ltd, MIT licence).
// Copyright (c) 2026, WH, All rights reserved.
#include "LazerGridContainer.h"

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace Lazer::UI {

LazerGridDimension::LazerGridDimension(LazerGridSizeMode modeValue, double sizeValue, double minValue,
                                       double maxValue)
    : mode(modeValue), size(sizeValue), minSize(minValue), maxSize(maxValue) {
    minSize = std::max(0.0, minSize);
    maxSize = std::max(minSize, maxSize);
}

LazerGridContainer::LazerGridContainer(LazerDrawableState initialState) : LazerContainer(initialState) {}

void LazerGridContainer::SetContent(OwnedContent content) {
    for(auto* old : m_ownedCells) RemoveChild(old);
    m_ownedCells.clear();
    m_cells.clear();
    m_content.clear();

    const std::size_t rows = content.size();
    std::size_t columns = 0;
    for(const auto& row : content) columns = std::max(columns, row.size());
    m_content.resize(rows);
    m_cells.resize(rows);

    for(std::size_t row = 0; row < rows; ++row) {
        m_content[row].resize(columns, nullptr);
        m_cells[row].resize(columns, nullptr);
        for(std::size_t column = 0; column < content[row].size(); ++column) {
            if(!content[row][column]) continue;

            // GridContainer.cs:171-199 puts each non-empty drawable into an anchor-aware cell container.
            auto cell = std::make_unique<LazerContainer>();
            cell->Anchor(LazerAnchor::TopLeft);
            cell->Origin(LazerAnchor::TopLeft);
            auto* child = content[row][column].get();
            cell->AddChild(std::move(content[row][column]));
            auto* rawCell = static_cast<LazerContainer*>(AddChild(std::move(cell)));
            m_content[row][column] = child;
            m_cells[row][column] = rawCell;
            m_ownedCells.push_back(rawCell);
        }
    }
    layoutCells();
}

void LazerGridContainer::RowDimensions(std::vector<LazerGridDimension> value) {
    m_rowDimensions = std::move(value);
    layoutCells();
}
void LazerGridContainer::ColumnDimensions(std::vector<LazerGridDimension> value) {
    m_columnDimensions = std::move(value);
    layoutCells();
}

void LazerGridContainer::Update(double timeMs) {
    LazerContainer::Update(timeMs);
    layoutCells();
}

double LazerGridContainer::cellSize(std::size_t row, std::size_t column, bool horizontal) const {
    if(row >= m_content.size() || column >= m_content[row].size()) return 0.0;
    const auto* child = m_content[row][column];
    if(!child || !child->IsPresent()) return 0.0;
    const auto axis = horizontal ? LazerAxes::X : LazerAxes::Y;
    if(hasAxis(child->RelativeSizeAxes(), axis)) return 0.0;
    const auto size = child->LayoutSize();
    return horizontal ? size.x : size.y;
}

std::vector<double> LazerGridContainer::calculateSizes(bool horizontal, double spanLength) const {
    const std::size_t count = horizontal ? (m_cells.empty() ? 0 : m_cells.front().size()) : m_cells.size();
    const auto& dimensions = horizontal ? m_columnDimensions : m_rowDimensions;
    std::vector<double> sizes(count, 0.0);
    std::vector<std::size_t> distributed;

    // GridContainer.cs:248-315 applies each sizing mode and ignores relative child sizes for AutoSize.
    for(std::size_t index = 0; index < count; ++index) {
        const LazerGridDimension dimension =
            index < dimensions.size() ? dimensions[index] : LazerGridDimension{};
        switch(dimension.mode) {
            case LazerGridSizeMode::Distributed:
                distributed.push_back(index);
                break;
            case LazerGridSizeMode::Relative:
                sizes[index] = dimension.size * spanLength;
                break;
            case LazerGridSizeMode::Absolute:
                sizes[index] = dimension.size;
                break;
            case LazerGridSizeMode::AutoSize:
                for(std::size_t other = 0; other < (horizontal ? m_content.size() : (m_content.empty() ? 0 : m_content.front().size())); ++other) {
                    const std::size_t row = horizontal ? other : index;
                    const std::size_t column = horizontal ? index : other;
                    sizes[index] = std::max(sizes[index], cellSize(row, column, horizontal));
                }
                break;
        }
        sizes[index] = std::clamp(sizes[index], dimension.minSize, dimension.maxSize);
    }

    // GridContainer.cs:327-356 water-fills remaining space across Distributed dimensions in min/range order.
    double required = 0.0;
    for(const double size : sizes) required += size;

    std::stable_sort(distributed.begin(), distributed.end(), [&](std::size_t lhs, std::size_t rhs) {
        const auto left = lhs < dimensions.size() ? dimensions[lhs] : LazerGridDimension{};
        const auto right = rhs < dimensions.size() ? dimensions[rhs] : LazerGridDimension{};
        return (left.maxSize - left.minSize) < (right.maxSize - right.minSize);
    });

    double remaining = distributed.empty() ? 0.0 : std::max(0.0, spanLength - required) / distributed.size();
    std::size_t remainingCount = distributed.size();
    for(const auto index : distributed) {
        const auto dimension = index < dimensions.size() ? dimensions[index] : LazerGridDimension{};
        sizes[index] = std::min(dimension.maxSize, dimension.minSize + remaining);
        if(--remainingCount > 0)
            remaining += std::max(0.0, remaining - (dimension.maxSize - dimension.minSize)) / remainingCount;
    }
    return sizes;
}

void LazerGridContainer::layoutCells() {
    const auto available = ChildSize();
    const auto widths = calculateSizes(true, available.x);
    const auto heights = calculateSizes(false, available.y);
    double y = 0.0;
    for(std::size_t row = 0; row < m_cells.size(); ++row) {
        double x = 0.0;
        for(std::size_t column = 0; column < m_cells[row].size(); ++column) {
            auto* cell = m_cells[row][column];
            if(cell) {
                cell->Position({x, y});
                cell->Size({widths[column], heights[row]});
            }
            x += widths[column];
        }
        y += heights[row];
    }
}

}  // namespace Lazer::UI