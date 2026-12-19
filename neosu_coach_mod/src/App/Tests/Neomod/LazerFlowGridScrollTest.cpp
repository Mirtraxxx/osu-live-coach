// Copyright (c) 2026, WH, All rights reserved.
#include "LazerFlowGridScrollTest.h"

#include "../../Neomod/Themes/Lazer/UI/LazerBox.h"
#include "../../Neomod/Themes/Lazer/UI/LazerFlowContainer.h"
#include "../../Neomod/Themes/Lazer/UI/LazerGridContainer.h"
#include "../../Neomod/Themes/Lazer/UI/LazerScrollContainer.h"
#include "TestMacros.h"

#include "Engine.h"

#include <array>
#include <cmath>
#include <cstdlib>
#include <memory>

namespace Mc::Tests {
namespace {

using namespace Lazer::UI;

int* activePasses{nullptr};
int* activeFailures{nullptr};

void assertNear(double actual, double expected, double epsilon, const char* label) {
    int& m_passes = *activePasses;
    int& m_failures = *activeFailures;
    TEST_ASSERT_NEAR(actual, expected, epsilon, label);
}

std::unique_ptr<LazerBox> makeBox(LazerVector2 size, LazerVector2 position = {}) {
    auto box = std::make_unique<LazerBox>();
    box->Position(position);
    box->Size(size);
    return box;
}

LazerContainer* cellFor(LazerDrawable* drawable) {
    return dynamic_cast<LazerContainer*>(drawable ? drawable->Parent() : nullptr);
}

void testFlow(int& passes, int& failures) {
    int& m_passes = passes;
    int& m_failures = failures;
    activePasses = &passes;
    activeFailures = &failures;

    TEST_SECTION("fill flow positions, all directions, spacing, and maximum size");
    {
        LazerFillFlowContainer horizontal;
        horizontal.Size({260.0, 120.0});
        horizontal.FlowDirection(LazerFillFlowContainer::Direction::Horizontal);
        horizontal.Spacing({10.0, 5.0});
        std::array<LazerBox*, 3> children{};
        for(std::size_t i = 0; i < children.size(); ++i)
            children[i] = static_cast<LazerBox*>(horizontal.AddChild(makeBox({50.0, 20.0})));
        horizontal.Update(0.0);
        assertNear(children[0]->Position().x, 0.0, 1e-9, "horizontal first position");
        assertNear(children[1]->Position().x, 60.0, 1e-9, "horizontal spacing applied between children");
        assertNear(children[2]->Position().x, 120.0, 1e-9, "horizontal third child follows accumulated spacing");
        assertNear(children[1]->Position().y, 0.0, 1e-9, "horizontal direction does not wrap vertically");
    }
    {
        LazerFillFlowContainer vertical;
        vertical.Size({180.0, 220.0});
        vertical.FlowDirection(LazerFillFlowContainer::Direction::Vertical);
        vertical.Spacing({7.0, 6.0});
        std::array<LazerBox*, 3> children{};
        for(std::size_t i = 0; i < children.size(); ++i)
            children[i] = static_cast<LazerBox*>(vertical.AddChild(makeBox({30.0, 24.0})));
        vertical.Update(0.0);
        assertNear(children[0]->Position().y, 0.0, 1e-9, "vertical first position");
        assertNear(children[1]->Position().y, 30.0, 1e-9, "vertical spacing applied between children");
        assertNear(children[2]->Position().y, 60.0, 1e-9, "vertical third child follows accumulated spacing");
        assertNear(children[1]->Position().x, 0.0, 1e-9, "vertical direction places one child per row");
    }
    {
        LazerFillFlowContainer wrapping;
        wrapping.Size({220.0, 160.0});
        wrapping.FlowDirection(LazerFillFlowContainer::Direction::Full);
        wrapping.Spacing({10.0, 8.0});
        wrapping.MaximumSize({115.0, 160.0});
        std::array<LazerBox*, 3> children{};
        for(std::size_t i = 0; i < children.size(); ++i)
            children[i] = static_cast<LazerBox*>(wrapping.AddChild(makeBox({50.0, 20.0})));
        wrapping.Update(0.0);
        assertNear(children[0]->Position().x, 0.0, 1e-9, "full flow starts first row at left anchor");
        assertNear(children[1]->Position().x, 60.0, 1e-9, "full flow keeps second item within maximum width");
        assertNear(children[2]->Position().x, 0.0, 1e-9, "full flow starts a new row when maximum width is exceeded");
        assertNear(children[2]->Position().y, 28.0, 1e-9, "full flow row height includes inter-row spacing");
    }
    {
        LazerFillFlowContainer anchored;
        anchored.Size({200.0, 100.0});
        anchored.FlowDirection(LazerFillFlowContainer::Direction::Horizontal);
        std::array<LazerBox*, 2> children{};
        for(auto& child : children) {
            auto item = makeBox({40.0, 20.0});
            item->Anchor(LazerAnchor::BottomRight);
            item->Origin(LazerAnchor::BottomRight);
            child = static_cast<LazerBox*>(anchored.AddChild(std::move(item)));
        }
        anchored.Update(0.0);
        assertNear(children[1]->Position().x, -40.0, 1e-9, "right anchored children flow from right to left");
        assertNear(children[1]->Position().y, 0.0, 1e-9, "bottom anchored child origin is retained during flow");
    }
    {
        LazerFillFlowContainer animated;
        animated.Size({200.0, 100.0});
        animated.LayoutDuration(100.0);
        auto child = makeBox({40.0, 20.0}, {100.0, 0.0});
        auto* raw = static_cast<LazerBox*>(animated.AddChild(std::move(child)));
        animated.Update(0.0);
        animated.Update(50.0);
        assertNear(raw->Position().x, 50.0, 1e-6, "flow child moves halfway through LayoutDuration");
        animated.Update(100.0);
        assertNear(raw->Position().x, 0.0, 1e-6, "flow child reaches the new position at LayoutDuration");
    }
    {
        LazerFillFlowContainer invalid;
        invalid.Size({200.0, 100.0});
        invalid.AddChild(makeBox({40.0, 20.0}));
        auto relative = makeBox({40.0, 20.0});
        relative->RelativePositionAxes(LazerAxes::X);
        invalid.AddChild(std::move(relative));
        invalid.Update(0.0);
        TEST_ASSERT(!invalid.LayoutValid(), "flow reports children with relative positioning as invalid");
    }
}

void testGrid(int& passes, int& failures) {
    int& m_passes = passes;
    int& m_failures = failures;
    activePasses = &passes;
    activeFailures = &failures;

    TEST_SECTION("grid all sizing modes, padding, and dimension min/max");
    LazerGridContainer grid;
    grid.Size({300.0, 200.0});
    grid.Padding({10.0, 10.0, 10.0, 10.0});
    grid.ColumnDimensions({
        {LazerGridSizeMode::Absolute, 50.0, 60.0, 80.0},
        {LazerGridSizeMode::Relative, 0.25, 60.0, 80.0},
        {LazerGridSizeMode::AutoSize, 0.0, 70.0, 75.0},
        {LazerGridSizeMode::Distributed, 0.0, 10.0, 50.0},
    });
    grid.RowDimensions({
        {LazerGridSizeMode::Absolute, 35.0, 30.0, 40.0},
        {LazerGridSizeMode::Relative, 0.25, 40.0, 50.0},
        {LazerGridSizeMode::AutoSize, 0.0, 28.0, 32.0},
        {LazerGridSizeMode::Distributed, 0.0, 10.0, 80.0},
    });

    LazerGridContainer::OwnedContent content(4);
    std::array<std::array<LazerBox*, 4>, 4> children{};
    for(std::size_t row = 0; row < 4; ++row) {
        for(std::size_t column = 0; column < 4; ++column) {
            auto cell = makeBox({40.0 + column * 10.0, 20.0 + row * 5.0});
            children[row][column] = cell.get();
            content[row].push_back(std::move(cell));
        }
    }
    grid.SetContent(std::move(content));
    grid.Update(0.0);

    const std::array<double, 4> expectedWidths{60.0, 70.0, 70.0, 50.0};
    const std::array<double, 4> expectedHeights{35.0, 45.0, 30.0, 70.0};
    for(std::size_t column = 0; column < expectedWidths.size(); ++column) {
        auto* cell = cellFor(children[0][column]);
        TEST_ASSERT(cell != nullptr, "grid content child is wrapped in an anchor-aware cell container");
        assertNear(cell->Size().x, expectedWidths[column], 1e-9, "grid column mode and bounds");
    }
    for(std::size_t row = 0; row < expectedHeights.size(); ++row) {
        auto* cell = cellFor(children[row][0]);
        assertNear(cell->Size().y, expectedHeights[row], 1e-9, "grid row mode and bounds");
    }
    assertNear(cellFor(children[0][0])->Position().x, 0.0, 1e-9, "grid first column begins at padded child origin");
    assertNear(cellFor(children[0][2])->Position().x, 130.0, 1e-9, "grid columns accumulate preceding dimension sizes");
    assertNear(cellFor(children[3][0])->Position().y, 110.0, 1e-9, "grid rows accumulate preceding dimension sizes");
    TEST_ASSERT_EQ(grid.GetContent().size(), 4u, "GridContainer.Content preserves row count");
    TEST_ASSERT_EQ(grid.GetContent()[2].size(), 4u, "GridContainer.Content preserves column count");

    LazerGridDimension normalized{LazerGridSizeMode::Absolute, 1.0, 4.0, 3.0};
    assertNear(normalized.minSize, 4.0, 1e-9, "grid dimension clamps negative/inverted range inputs to a valid minimum");
    assertNear(normalized.maxSize, 4.0, 1e-9, "grid dimension normalizes MaxSize to MinSize when inputs are inverted");
}

void testScroll(int& passes, int& failures) {
    int& m_passes = passes;
    int& m_failures = failures;
    activePasses = &passes;
    activeFailures = &failures;

    TEST_SECTION("scroll defaults, wheel decay, target/current interpolation, and clamping");
    LazerOsuScrollContainer scroll;
    scroll.Size({120.0, 100.0});
    auto tall = makeBox({120.0, 500.0});
    scroll.ScrollContent()->AddChild(std::move(tall));
    scroll.Update(1.0);
    scroll.Update(2.0);
    assertNear(scroll.ScrollDistance, 80.0, 1e-12, "default scroll distance");
    assertNear(scroll.DistanceDecayScroll, 0.01, 1e-12, "default wheel decay");
    assertNear(scroll.DistanceDecayPreciseScroll, 0.05, 1e-12, "default precise wheel decay");
    assertNear(scroll.DistanceDecayDrag, 0.0035, 1e-12, "default drag decay");
    assertNear(scroll.DistanceDecayJump, 0.01, 1e-12, "default jump decay");
    assertNear(scroll.ClampExtension, 500.0, 1e-12, "default clamp extension");
    assertNear(scroll.ScrollableExtent(), 400.0, 1e-9, "scrollable extent is content size minus viewport");
    TEST_ASSERT(scroll.Scrollbar()->Size().y >= 30.0, "Osu scrollbar thumb respects the 30 pixel minimum");
    assertNear(scroll.Scrollbar()->Size().x, 10.0, 1e-9, "Osu scrollbar width is 10");
    assertNear(scroll.Scrollbar()->ScreenSpaceDrawQuad().Minimum().x, 107.0, 1e-9, "Osu scrollbar uses 3 pixels of right padding");

    scroll.ScrollTo(200.0, true, 0.01);
    for(int step = 1; step <= 10; ++step) scroll.Update(2.0 + step * 10.0);
    assertNear(scroll.Target(), 200.0, 1e-9, "ScrollTo sets target immediately");
    assertNear(scroll.Current(), 200.0 * (1.0 - std::exp(-1.0)), 1e-6,
               "Current approaches Target with frame-rate-independent exponential interpolation");

    scroll.ScrollTo(900.0, false);
    assertNear(scroll.Target(), 900.0, 1e-9, "scroll target clamps at ScrollableExtent plus extension");
    assertNear(scroll.Current(), 900.0, 1e-9, "non-animated ScrollTo updates Current immediately");
    scroll.ScrollTo(-700.0, true);
    assertNear(scroll.Target(), -500.0, 1e-9, "negative scroll target clamps to minus ClampExtension");

    TEST_SECTION("precise wheel, overscroll recovery, drag half-distance, flick release, and ScrollIntoView");
    scroll.ScrollTo(0.0, false);
    LazerInputEvent wheel{.type = LazerInputEventType::Scroll, .scrollDelta = {0.0, -1.0}};
    TEST_ASSERT(scroll.HandlePositionalInput(wheel), "vertical scroll container consumes wheel input");
    assertNear(scroll.Target(), 80.0, 1e-9, "wheel delta moves target by ScrollDistance");
    wheel.scrollDelta.y = 1.0;
    wheel.preciseScroll = true;
    scroll.HandlePositionalInput(wheel);
    assertNear(scroll.Target(), 0.0, 1e-9, "precise wheel applies the same distance with the precise decay path");
    scroll.ScrollTo(0.0, false);
    wheel.scrollDelta.y = -1.0;
    wheel.preciseScroll = false;
    scroll.HandlePositionalInput(wheel);
    scroll.Update(112.0);
    assertNear(scroll.Current(), 80.0 * (1.0 - std::exp(-0.1)), 1e-6, "standard wheel uses exponential decay at 0.01 per ms");
    wheel.preciseScroll = true;
    scroll.HandlePositionalInput(wheel);
    scroll.Update(122.0);
    assertNear(scroll.Current(), 160.0 + (80.0 * (1.0 - std::exp(-0.1)) - 160.0) * std::exp(-0.5), 1e-6,
               "precise wheel uses exponential decay at 0.05 per ms");

    scroll.ScrollTo(-200.0, false);
    scroll.Update(132.0);
    TEST_ASSERT(scroll.Target() > -200.0 && scroll.Target() < 0.0, "overscroll target nudges toward legal range at clamp decay");
    TEST_ASSERT(scroll.Current() > -200.0, "overscroll current follows the corrected target");

    scroll.ScrollTo(scroll.ScrollableExtent(), false);
    scroll.HandlePositionalInput({.type = LazerInputEventType::MouseDown, .screenPosition = {40.0, 80.0}, .mouseButton = 1});
    scroll.HandlePositionalInput({.type = LazerInputEventType::MouseMove, .screenPosition = {40.0, -20.0}});
    assertNear(scroll.Target(), scroll.ScrollableExtent() + 50.0, 1e-6, "drag beyond content uses half-distance overscroll");
    scroll.HandlePositionalInput({.type = LazerInputEventType::MouseUp, .screenPosition = {40.0, -20.0}, .mouseButton = 1});
    TEST_ASSERT(!scroll.IsDragging(), "mouse release ends content dragging");

    scroll.ScrollTo(0.0, false);
    scroll.HandlePositionalInput({.type = LazerInputEventType::MouseDown, .screenPosition = {40.0, 80.0}, .mouseButton = 1});
    scroll.Update(142.0);
    scroll.HandlePositionalInput({.type = LazerInputEventType::MouseMove, .screenPosition = {40.0, 70.0}});
    scroll.Update(162.0);
    scroll.HandlePositionalInput({.type = LazerInputEventType::MouseMove, .screenPosition = {40.0, 50.0}});
    scroll.Update(182.0);
    scroll.HandlePositionalInput({.type = LazerInputEventType::MouseUp, .screenPosition = {40.0, 50.0}, .mouseButton = 1});
    TEST_ASSERT(scroll.Target() > scroll.Current(), "drag release starts a flick target ahead of current position");
    TEST_ASSERT(scroll.Target() > 100.0, "drag release estimates velocity from input-time weighted deltas");

    scroll.ScrollTo(0.0, false);
    auto nearEnd = makeBox({50.0, 30.0}, {0.0, 450.0});
    auto* nearEndRaw = scroll.ScrollContent()->AddChild(std::move(nearEnd));
    scroll.Update(202.0);
    scroll.ScrollIntoView(nearEndRaw, false);
    assertNear(scroll.Target(), 380.0, 1e-6, "ScrollIntoView aligns the far edge when a child is below the viewport");
    scroll.ScrollToEnd(false);
    assertNear(scroll.Target(), scroll.ScrollableExtent(), 1e-9, "ScrollToEnd selects the scrollable extent");
    scroll.ScrollToStart(false);
    assertNear(scroll.Target(), 0.0, 1e-9, "ScrollToStart selects zero");

    LazerScrollContainer horizontal{LazerScrollDirection::Horizontal};
    horizontal.Size({100.0, 100.0});
    horizontal.ScrollContent()->AddChild(makeBox({500.0, 100.0}));
    horizontal.Update(1.0);
    horizontal.Update(2.0);
    assertNear(horizontal.ScrollableExtent(), 400.0, 1e-9, "horizontal scroll autosizes width along its scroll axis");
    LazerInputEvent horizontalWheel{.type = LazerInputEventType::Scroll, .scrollDelta = {1.0, 0.0}};
    TEST_ASSERT(horizontal.HandlePositionalInput(horizontalWheel), "horizontal container consumes horizontal wheel input");
    assertNear(horizontal.Target(), -80.0, 1e-9, "horizontal scroll uses the horizontal wheel delta");
    horizontal.ScrollToEnd(false);
    assertNear(horizontal.Target(), 400.0, 1e-9, "horizontal ScrollToEnd reaches content width");

    LazerOsuScrollContainer styled;
    styled.Size({100.0, 100.0});
    styled.ScrollContent()->AddChild(makeBox({100.0, 400.0}));
    styled.Update(1.0);
    styled.Update(2.0);
    assertNear(styled.DistanceDecayOnAbsoluteScroll, 0.02, 1e-12, "Osu absolute scrollbar decay default");
    styled.Update(202.0);
    TEST_ASSERT(styled.Scrollbar()->Alpha() > 0.0, "Osu scrollbar fades in when content overflows");
    styled.ScrollTo(50.0, false);
    styled.Update(302.0);
    TEST_ASSERT(styled.Scrollbar()->Position().y > 0.0, "scrollbar follows Current after scrolling");
}

}  // namespace

LazerFlowGridScrollTest::LazerFlowGridScrollTest() { logRaw("LazerFlowGridScrollTest created"); }

void LazerFlowGridScrollTest::update() {
    if(m_done) return;
    m_done = true;

    testFlow(m_passes, m_failures);
    testGrid(m_passes, m_failures);
    testScroll(m_passes, m_failures);

    TEST_PRINT_RESULTS("LazerFlowGridScrollTest");
    logRaw("{}: LazerFlowGridScrollTest", m_failures == 0 ? "PASS" : "FAIL");
    engine->shutdown();
    std::exit(m_failures == 0 ? EXIT_SUCCESS : EXIT_FAILURE);
}

}  // namespace Mc::Tests