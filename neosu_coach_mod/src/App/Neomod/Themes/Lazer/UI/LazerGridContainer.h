// Ported from ppy/osu-framework (Copyright (c) ppy Pty Ltd, MIT licence).
// Copyright (c) 2026, WH, All rights reserved.
#pragma once

#include "LazerContainer.h"

#include <memory>

namespace Lazer::UI {

enum class LazerGridSizeMode : std::uint8_t { Distributed, Relative, Absolute, AutoSize };

// Dimension sizing and min/max clamping follow GridContainer.cs:327-356, 391-434.
struct LazerGridDimension {
    LazerGridSizeMode mode{LazerGridSizeMode::Distributed};
    double size{0.0};
    double minSize{0.0};
    double maxSize{std::numeric_limits<double>::max()};

    LazerGridDimension() = default;
    LazerGridDimension(LazerGridSizeMode modeValue, double sizeValue = 0.0, double minValue = 0.0,
                       double maxValue = std::numeric_limits<double>::max());
};

// Cell creation, padding offsets, and per-axis size calculation follow GridContainer.cs:152-245.
class LazerGridContainer final : public LazerContainer {
   public:
    using Content = std::vector<std::vector<LazerDrawable*>>;
    using OwnedContent = std::vector<std::vector<std::unique_ptr<LazerDrawable>>>;

    explicit LazerGridContainer(LazerDrawableState initialState = {});
    ~LazerGridContainer() override = default;

    void SetContent(OwnedContent content);
    [[nodiscard]] const Content& GetContent() const noexcept { return m_content; }
    void RowDimensions(std::vector<LazerGridDimension> value);
    void ColumnDimensions(std::vector<LazerGridDimension> value);
    [[nodiscard]] const std::vector<LazerGridDimension>& RowDimensions() const noexcept { return m_rowDimensions; }
    [[nodiscard]] const std::vector<LazerGridDimension>& ColumnDimensions() const noexcept { return m_columnDimensions; }

    // Matches GridContainer's update-after-child layout pass (GridContainer.cs:133-139).
    void Update(double timeMs) override;

   private:
    void layoutCells();
    [[nodiscard]] std::vector<double> calculateSizes(bool horizontal, double spanLength) const;
    [[nodiscard]] double cellSize(std::size_t row, std::size_t column, bool horizontal) const;

    Content m_content;
    std::vector<std::vector<LazerContainer*>> m_cells;
    std::vector<LazerContainer*> m_ownedCells;
    std::vector<LazerGridDimension> m_rowDimensions;
    std::vector<LazerGridDimension> m_columnDimensions;
};

}  // namespace Lazer::UI