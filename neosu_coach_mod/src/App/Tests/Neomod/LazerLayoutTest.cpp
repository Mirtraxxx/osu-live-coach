// Copyright (c) 2026, WH, All rights reserved.
#include "LazerLayoutTest.h"

#include "../../Neomod/Themes/Lazer/UI/LazerBox.h"
#include "../../Neomod/Themes/Lazer/UI/LazerContainer.h"
#include "../../Neomod/Themes/Lazer/UI/LazerLayoutTypes.h"
#include "TestMacros.h"

#include "Engine.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <memory>

namespace Mc::Tests {
namespace {

using namespace Lazer::UI;

int* activePasses{nullptr};
int* activeFailures{nullptr};

void assertVector(LazerVector2 actual, LazerVector2 expected, double epsilon, const char* label) {
    int& m_passes = *activePasses;
    int& m_failures = *activeFailures;
    TEST_ASSERT_NEAR(actual.x, expected.x, epsilon, label);
    TEST_ASSERT_NEAR(actual.y, expected.y, epsilon, label);
}

class InputProbe final : public LazerBox {
   public:
    explicit InputProbe(bool consumeClick) : m_consumeClick(consumeClick) { Size({80.0, 80.0}); }
    void OnHover() override { ++hovered; }
    void OnHoverLost() override { ++hoverLost; }
    bool OnClick(std::uint8_t) override {
        ++clicks;
        return m_consumeClick;
    }

    int hovered{0};
    int hoverLost{0};
    int clicks{0};

   private:
    bool m_consumeClick;
};

void testScaledLayout(int width, int height, int& passes, int& failures) {
    int& m_passes = passes;
    int& m_failures = failures;
    activePasses = &passes;
    activeFailures = &failures;
    // Hand derivation from osu.Game/OsuGame.cs:111-113 and
    // osu-framework/Graphics/Containers/DrawSizePreservingFillContainer.cs:47-68:
    // 1920x1080 -> min(1.875, 1.40625)=1.40625; 1280x720 -> min(1.25, .9375)=.9375.
    // Both yield logical size (1365.333333..., 768), with screen coordinates = logical * scale.
    constexpr double targetWidth = 1024.0;
    constexpr double targetHeight = 768.0;
    const double scale = std::min(width / targetWidth, height / targetHeight);
    const LazerVector2 logical{width / scale, height / scale};
    LazerContainer root;
    root.Size(logical);
    root.Scale({scale, scale});

    auto anchored = std::make_unique<LazerBox>();
    anchored->Anchor(LazerAnchor::BottomRight);
    anchored->Origin(LazerAnchor::BottomRight);
    anchored->Position({-20.0, -30.0});
    anchored->Size({100.0, 40.0});
    auto* anchoredRaw = static_cast<LazerBox*>(root.AddChild(std::move(anchored)));
    // BottomRight attaches at (logical.x, logical.y), offsets by (-20,-30), then pivots by (100,40).
    // The resulting quad is [logical.x-120, logical.y-70]..[logical.x-20, logical.y-30], scaled to screen.
    TEST_ASSERT_NEAR(scale, width == 1920 ? 1.40625 : 0.9375, 1e-12, "ScalingContainer minimum scale");
    assertVector(anchoredRaw->DrawPosition(), {-20.0, -30.0}, 1e-9, "anchor DrawPosition uses the supplied offset");
    assertVector(anchoredRaw->DrawSize(), {100.0, 40.0}, 1e-9, "absolute anchored DrawSize stays unscaled");
    assertVector(anchoredRaw->ScreenSpaceDrawQuad().points[0],
                 {(logical.x - 120.0) * scale, (logical.y - 70.0) * scale}, 1e-7,
                 "bottom-right anchor/origin screen quad top-left");
    assertVector(anchoredRaw->ScreenSpaceDrawQuad().points[2],
                 {(logical.x - 20.0) * scale, (logical.y - 30.0) * scale}, 1e-7,
                 "bottom-right anchor/origin screen quad bottom-right");

    auto relative = std::make_unique<LazerBox>();
    relative->Anchor(LazerAnchor::TopLeft);
    relative->Origin(LazerAnchor::TopLeft);
    relative->RelativePositionAxes(LazerAxes::Both);
    relative->Position({0.1, 0.2});
    relative->RelativeSizeAxes(LazerAxes::Both);
    relative->Size({0.5, 0.25});
    auto* relativeRaw = static_cast<LazerBox*>(root.AddChild(std::move(relative)));
    // RelativeToAbsoluteFactor is root ChildSize / RelativeChildSize = logical size / (1,1).
    // Therefore position=(.1W,.2H), size=(.5W,.25H); root scale maps these back to pixel fractions.
    assertVector(relativeRaw->DrawPosition(), {logical.x * 0.1, logical.y * 0.2}, 1e-7,
                 "relative DrawPosition uses parent relative-to-absolute factor");
    assertVector(relativeRaw->DrawSize(), {logical.x * 0.5, logical.y * 0.25}, 1e-7,
                 "relative DrawSize uses parent child size");
    assertVector(relativeRaw->ScreenSpaceDrawQuad().points[0], {width * 0.1, height * 0.2}, 1e-7,
                 "relative panel screen position after ScalingContainer mapping");
    assertVector(relativeRaw->ScreenSpaceDrawQuad().points[2], {width * 0.6, height * 0.45}, 1e-7,
                 "relative panel screen size after ScalingContainer mapping");

    auto padded = std::make_unique<LazerContainer>();
    padded->Position({40.0, 50.0});
    padded->Size({400.0, 200.0});
    padded->Padding({10.0, 20.0, 30.0, 40.0});  // top,right,bottom,left.
    auto paddedRaw = padded.get();
    auto paddedChild = std::make_unique<LazerBox>();
    paddedChild->Anchor(LazerAnchor::Centre);
    paddedChild->Origin(LazerAnchor::Centre);
    paddedChild->Size({100.0, 40.0});
    auto* paddedChildRaw = static_cast<LazerBox*>(paddedRaw->AddChild(std::move(paddedChild)));
    root.AddChild(std::move(padded));
    // Padding total=(60,40), so ChildSize=(340,160); center anchor=(170,80), child origin=(50,20).
    // Parent position+offset=(80,60), hence the child's top-left is (200,120) before root scaling.
    assertVector(paddedRaw->ChildSize(), {340.0, 160.0}, 1e-9, "Padding reduces ChildSize on all four sides");
    assertVector(paddedChildRaw->AnchorPosition(), {170.0, 80.0}, 1e-9,
                 "center AnchorPosition uses padded ChildSize");
    assertVector(paddedChildRaw->ScreenSpaceDrawQuad().points[0], {200.0 * scale, 120.0 * scale}, 1e-7,
                 "padded child origin includes parent ChildOffset");
    assertVector(paddedChildRaw->ScreenSpaceDrawQuad().points[2], {300.0 * scale, 160.0 * scale}, 1e-7,
                 "padded child quad size");

    auto margin = std::make_unique<LazerBox>();
    margin->Position({50.0, 60.0});
    margin->Size({100.0, 40.0});
    margin->Margin({4.0, 8.0, 12.0, 16.0});
    auto* marginRaw = static_cast<LazerBox*>(root.AddChild(std::move(margin)));
    // LayoutSize=(100+16+8,40+4+12)=(124,56); top-left OriginPosition subtracts (16,4).
    assertVector(marginRaw->LayoutSize(), {124.0, 56.0}, 1e-9, "Margin expands LayoutSize only");
    assertVector(marginRaw->OriginPosition(), {-16.0, -4.0}, 1e-9,
                 "TopLeft origin subtracts the margin left/top");
    assertVector(marginRaw->DrawSize(), {100.0, 40.0}, 1e-9, "Margin leaves DrawSize unchanged");

    auto sheared = std::make_unique<LazerBox>();
    sheared->Position({120.0, 220.0});
    sheared->Size({100.0, 40.0});
    sheared->Shear({0.2, 0.1});
    auto* shearedRaw = static_cast<LazerBox*>(root.AddChild(std::move(sheared)));
    // DrawInfo applies ShearFromLeft(-shear): X'=1.02X-.2Y, Y'=-.1X+Y.
    assertVector(shearedRaw->ScreenSpaceDrawQuad().points[0], {120.0 * scale, 220.0 * scale}, 1e-7,
                 "shear preserves the translated top-left origin");
    assertVector(shearedRaw->ScreenSpaceDrawQuad().points[1], {222.0 * scale, 210.0 * scale}, 1e-7,
                 "shear transforms the top-right screen-space corner");
    assertVector(shearedRaw->ScreenSpaceDrawQuad().points[2], {214.0 * scale, 250.0 * scale}, 1e-7,
                 "shear transforms the bottom-right screen-space corner");
    assertVector(shearedRaw->ScreenSpaceDrawQuad().points[3], {112.0 * scale, 260.0 * scale}, 1e-7,
                 "shear transforms the bottom-left screen-space corner");

    std::array<LazerBox*, 3> fillModes{};
    const std::array modes{LazerFillMode::Stretch, LazerFillMode::Fill, LazerFillMode::Fit};
    for(std::size_t i = 0; i < modes.size(); ++i) {
        auto drawable = std::make_unique<LazerBox>();
        drawable->Position({0.0, static_cast<double>(i) * 100.0});
        drawable->RelativeSizeAxes(LazerAxes::Both);
        drawable->Size({0.5, 0.5});
        drawable->FillAspectRatio(2.0);
        drawable->FillMode(modes[i]);
        fillModes[i] = static_cast<LazerBox*>(root.AddChild(std::move(drawable)));
    }
    const LazerVector2 stretchSize{logical.x * 0.5, logical.y * 0.5};
    const LazerVector2 fillSize{std::max(stretchSize.x, stretchSize.y * 2.0),
                                std::max(stretchSize.x, stretchSize.y * 2.0) / 2.0};
    const LazerVector2 fitSize{std::min(stretchSize.x, stretchSize.y * 2.0),
                               std::min(stretchSize.x, stretchSize.y * 2.0) / 2.0};
    // Fill/Fit use max/min(width,height*aspect), then divide the resulting width by aspect for height.
    assertVector(fillModes[0]->DrawSize(), stretchSize, 1e-7, "FillMode.Stretch relative size");
    assertVector(fillModes[1]->DrawSize(), fillSize, 1e-7, "FillMode.Fill preserves aspect while filling");
    assertVector(fillModes[2]->DrawSize(), fitSize, 1e-7, "FillMode.Fit preserves aspect while fitting");
    assertVector(fillModes[1]->ScreenSpaceDrawQuad().points[2], {fillSize.x * scale, (100.0 + fillSize.y) * scale}, 1e-7,
                 "Fill mode screen-space quad after scaling");
    assertVector(fillModes[2]->ScreenSpaceDrawQuad().points[2], {fitSize.x * scale, (200.0 + fitSize.y) * scale},
                 1e-7, "Fit mode screen-space quad after scaling and position");

    auto autoSize = std::make_unique<LazerContainer>();
    autoSize->Position({90.0, 120.0});
    autoSize->Padding({6.0, 8.0, 10.0, 12.0});
    autoSize->AutoSizeAxes(LazerAxes::Both);
    autoSize->AutoSizeDuration(500.0);
    autoSize->AutoSizeEasing(LazerEasing::OutQuint);
    auto autoChild = std::make_unique<LazerBox>();
    autoChild->Position({10.0, 15.0});
    autoChild->Size({80.0, 30.0});
    autoChild->Margin({4.0, 8.0, 12.0, 16.0});
    autoSize->AddChild(std::move(autoChild));
    auto* autoSizeRaw = autoSize.get();
    root.AddChild(std::move(autoSize));
    // With parent padding removed for child-fit measurement, the top-left layout bounds end at
    // Position + DrawSize + total margin = (10+80+24,15+30+16)=(114,61). Add padding (20,16): (134,77).
    root.Update(0.0);
    assertVector(autoSizeRaw->Size(), {0.0, 0.0}, 1e-9,
                 "animated AutoSize starts from its current size before sampling");
    root.Update(250.0);
    const double easingAtHalf = Lazer::UI::applyLazerEasing(LazerEasing::OutQuint, 0.5);
    assertVector(autoSizeRaw->Size(), {134.0 * easingAtHalf, 77.0 * easingAtHalf}, 1e-7,
                 "AutoSize includes the child's margin bounds and container padding with OutQuint");
}

}  // namespace

LazerLayoutTest::LazerLayoutTest() { logRaw("LazerLayoutTest created"); }

void LazerLayoutTest::update() {
    if(m_done) return;
    m_done = true;

    TEST_SECTION("layout at 1920x1080 after ScalingContainer minimum mapping");
    testScaledLayout(1920, 1080, m_passes, m_failures);

    TEST_SECTION("layout at 1280x720 after ScalingContainer minimum mapping");
    testScaledLayout(1280, 720, m_passes, m_failures);

    TEST_SECTION("input routing, hovered set, depth, insertion order, and first-consumer rule");
    {
        LazerContainer root;
        root.Size({200.0, 200.0});
        auto back = std::make_unique<InputProbe>(true);
        back->Depth(10.0);
        auto* backRaw = static_cast<InputProbe*>(root.AddChild(std::move(back)));
        auto tieFirst = std::make_unique<InputProbe>(true);
        tieFirst->Depth(0.0);
        auto* tieFirstRaw = static_cast<InputProbe*>(root.AddChild(std::move(tieFirst)));
        auto tieLast = std::make_unique<InputProbe>(true);
        tieLast->Depth(0.0);
        auto* tieLastRaw = static_cast<InputProbe*>(root.AddChild(std::move(tieLast)));
        auto front = std::make_unique<InputProbe>(false);
        front->Depth(-10.0);
        auto* frontRaw = static_cast<InputProbe*>(root.AddChild(std::move(front)));

        root.RouteInput({.type = LazerInputEventType::MouseMove, .screenPosition = {20.0, 20.0}});
        const auto& hovered = root.HoveredDrawables();
        TEST_ASSERT_EQ(hovered.size(), 5u, "all overlapping drawables plus the root receive hover");
        TEST_ASSERT(hovered[0] == frontRaw, "lowest depth is in front for input");
        TEST_ASSERT(hovered[1] == tieLastRaw, "later insertion is in front at equal depth");
        TEST_ASSERT(hovered[2] == tieFirstRaw, "earlier insertion is behind at equal depth");
        TEST_ASSERT(hovered[3] == backRaw, "higher depth is behind for input");
        TEST_ASSERT_EQ(frontRaw->hovered, 1, "front drawable receives hover once");
        TEST_ASSERT_EQ(tieLastRaw->hovered, 1, "later equal-depth drawable receives hover once");

        const bool consumed = root.RouteInput({.type = LazerInputEventType::Click,
                                               .screenPosition = {20.0, 20.0},
                                               .mouseButton = 1});
        TEST_ASSERT(consumed, "a true positional handler consumes the event");
        TEST_ASSERT_EQ(frontRaw->clicks, 1, "front handler gets first refusal");
        TEST_ASSERT_EQ(tieLastRaw->clicks, 1, "first true handler at next depth wins");
        TEST_ASSERT_EQ(tieFirstRaw->clicks, 0, "lower insertion order is skipped after consumption");
        TEST_ASSERT_EQ(backRaw->clicks, 0, "behind depth is skipped after consumption");

        root.RouteInput({.type = LazerInputEventType::MouseMove, .screenPosition = {250.0, 250.0}});
        TEST_ASSERT(root.HoveredDrawables().empty(), "hovered set clears after leaving all bounds");
        TEST_ASSERT_EQ(frontRaw->hoverLost, 1, "front drawable receives OnHoverLost");
        TEST_ASSERT_EQ(backRaw->hoverLost, 1, "back drawable receives OnHoverLost");

        auto expiring = std::make_unique<InputProbe>(true);
        expiring->LifetimeEnd(10.0);
        root.AddChild(std::move(expiring));
        const auto beforeExpiry = root.ChildCount();
        root.Update(10.0);
        TEST_ASSERT_EQ(root.ChildCount(), beforeExpiry - 1, "container removes expired children at LifetimeEnd");
    }

    TEST_SECTION("removal and expiry clear ancestor hover references without disturbing siblings");
    for(const bool expire : {false, true}) {
        LazerContainer root;
        root.Size({200, 200});
        auto parent = std::make_unique<LazerContainer>();
        parent->Size({150, 150});
        auto branch = std::make_unique<LazerContainer>();
        branch->Size({80, 80});
        auto leaf = std::make_unique<LazerDrawable>();
        leaf->Size({40, 40});
        auto* leafPtr = branch->AddChild(std::move(leaf));
        auto* branchPtr = parent->AddChild(std::move(branch));
        auto* parentPtr = parent.get();
        auto sibling = std::make_unique<LazerDrawable>();
        sibling->Size({80, 80});
        auto* siblingPtr = parent->AddChild(std::move(sibling));
        root.AddChild(std::move(parent));

        root.RouteInput({.type = LazerInputEventType::MouseMove, .screenPosition = {10, 10}});
        auto expected = root.HoveredDrawables();
        TEST_ASSERT(std::find(expected.begin(), expected.end(), siblingPtr) != expected.end(),
                    "unrelated sibling is hovered before removal");
        TEST_ASSERT(std::erase(expected, leafPtr) != 0, "nested leaf is hovered before removal");
        TEST_ASSERT(std::erase(expected, branchPtr) != 0, "nested container is hovered before removal");

        if(expire) {
            branchPtr->LifetimeEnd(50.0);
            root.Update(50.0);
        } else {
            TEST_ASSERT(parentPtr->RemoveChild(branchPtr), "nested branch was explicitly removed");
        }
        TEST_ASSERT(root.HoveredDrawables() == expected, "only the removed subtree left the ancestor hover list");
    }

    TEST_PRINT_RESULTS("LazerLayoutTest");
    logRaw("{}: LazerLayoutTest", m_failures == 0 ? "PASS" : "FAIL");
    engine->shutdown();
    std::exit(m_failures == 0 ? EXIT_SUCCESS : EXIT_FAILURE);
}

}  // namespace Mc::Tests
