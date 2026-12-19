// Copyright (c) 2026, WH, All rights reserved.
#include "LazerTestScene.h"

#include "LazerBox.h"
#include "LazerSpriteText.h"

#include "ConVar.h"
#include "Engine.h"
#include "Graphics.h"
#include "Input/KeyBindings.h"
#include "KeyboardEvent.h"
#include "Mouse.h"
#include "Osu.h"
#include "UI.h"

#include <algorithm>
#include <memory>

namespace Lazer::UI {
namespace {

class HoverTestBox final : public LazerBox {
   public:
    HoverTestBox() {
        Size({250.0, 64.0});
        Colour({0.25, 0.55, 0.95, 1.0});
    }

    void OnHover() override {
        ScaleTo(1.1, 300.0, LazerEasing::OutQuint);
        FadeColour({0.55, 0.72, 1.0, 1.0}, 300.0, LazerEasing::OutQuint);
    }

    void OnHoverLost() override {
        ScaleTo(1.0, 300.0, LazerEasing::OutQuint);
        FadeColour({0.25, 0.55, 0.95, 1.0}, 300.0, LazerEasing::OutQuint);
    }

    bool OnMouseDown(std::uint8_t button) override { return button == static_cast<std::uint8_t>(MouseButtonFlags::MF_LEFT); }
    bool OnClick(std::uint8_t button) override { return button == static_cast<std::uint8_t>(MouseButtonFlags::MF_LEFT); }
};

void addLabel(LazerContainer& parent, std::string text, LazerVector2 position, LazerVector2 size,
              LazerColour colour = {1.0, 1.0, 1.0, 1.0}) {
    auto label = std::make_unique<LazerSpriteText>(std::move(text));
    label->Position(position);
    label->Size(size);
    label->Colour(colour);
    parent.AddChild(std::move(label));
}

// Relative-size fill box; with defaults it covers the whole parent.
std::unique_ptr<LazerBox> makeFill(LazerColour colour, double width = 1.0, double height = 1.0,
                                   LazerVector2 relativePosition = {}) {
    auto box = std::make_unique<LazerBox>();
    box->RelativeSizeAxes(LazerAxes::Both);
    box->RelativePositionAxes(LazerAxes::Both);
    box->Size({width, height});
    box->Position(relativePosition);
    box->Colour(colour);
    return box;
}

LazerTestScene* activeTestScene{nullptr};

void toggleTestScene() {
    if(ui == nullptr) return;
    if(activeTestScene && ui->peekOverlay(activeTestScene)) {
        auto owned = ui->popOverlay(activeTestScene);
        activeTestScene = nullptr;
        return;
    }

    auto scene = std::make_unique<LazerTestScene>();
    activeTestScene = scene.get();
    ui->pushOverlay(std::move(scene));
}

ConVar ui_lazer_testscene("ui_lazer_testscene", cv::CLIENT, "Toggle the LazerUI layout and input test scene.",
                          [] { toggleTestScene(); });
ConVar ui_lazer_testscene_hover("ui_lazer_testscene_hover", cv::CLIENT | cv::NOSAVE,
                                "Use a synthetic cursor for LazerUI input (0 outside the scene, 1 over the hover box).",
                                [](std::string_view value) {
                                    if(activeTestScene) activeTestScene->SetSyntheticHover(value == "1" || value == "true" || value == "on");
                                });
ConVar ui_lazer_testscene_capture("ui_lazer_testscene_capture", cv::CLIENT | cv::NOSAVE,
                                  "Save a LazerUI test scene screenshot after 360 frames, then exit.",
                                  [](std::string_view path) {
                                      if(activeTestScene && !path.empty()) activeTestScene->ArmScreenshot(std::string(path));
                                  });

}  // namespace

LazerTestScene::LazerTestScene() {
    bClickThroughSelf = true;
    bWheelSurface = true;
    bModal = false;
    setName("LazerTestScene");

    const vec2 resolution = osu ? osu->getVirtScreenSize() : vec2{1280.0f, 720.0f};
    updateCanvas(resolution);
    if(mouse) mouse->addListener(this, true);

    // Diagnostic palette/spacing for this scene. Layout anchors use the 9 values from
    // osu.Framework/Graphics/Drawable.cs:2718-2767; test-scene colors are intentionally local.
    constexpr std::array<LazerColour, 9> anchorColours{{
        {0.96, 0.30, 0.34, 1.0}, {0.98, 0.58, 0.25, 1.0}, {0.93, 0.78, 0.25, 1.0},
        {0.35, 0.74, 0.43, 1.0}, {0.28, 0.72, 0.86, 1.0}, {0.35, 0.50, 0.90, 1.0},
        {0.62, 0.42, 0.89, 1.0}, {0.82, 0.38, 0.76, 1.0}, {0.93, 0.39, 0.54, 1.0},
    }};
    constexpr std::array<LazerAnchor, 9> anchors{{
        LazerAnchor::TopLeft, LazerAnchor::TopCentre, LazerAnchor::TopRight,
        LazerAnchor::CentreLeft, LazerAnchor::Centre, LazerAnchor::CentreRight,
        LazerAnchor::BottomLeft, LazerAnchor::BottomCentre, LazerAnchor::BottomRight,
    }};
    // Opaque backdrop so the screen underneath does not bleed through the diagnostic scene.
    AddChild(makeFill({0.07, 0.08, 0.10, 1.0}));
    for(std::size_t index = 0; index < anchors.size(); ++index) {
        auto marker = std::make_unique<LazerBox>();
        marker->Anchor(anchors[index]);
        marker->Origin(anchors[index]);
        marker->Size({40.0, 32.0});
        marker->Colour(anchorColours[index]);
        AddChild(std::move(marker));
    }
    addLabel(*this, "LazerUI layout + input", {20.0, 20.0}, {320.0, 34.0});
    addLabel(*this, "9 anchors", {20.0, 55.0}, {160.0, 24.0}, {0.8, 0.86, 0.94, 1.0});

    auto panel = std::make_unique<LazerContainer>();
    panel->Anchor(LazerAnchor::TopLeft);
    panel->Origin(LazerAnchor::TopLeft);
    panel->RelativePositionAxes(LazerAxes::Both);
    panel->Position({0.04, 0.20});
    panel->RelativeSizeAxes(LazerAxes::Both);
    panel->Size({0.38, 0.36});
    panel->Padding({24.0, 24.0, 24.0, 24.0});
    // Container colour multiplies into children (DrawColourInfo), so keep it white here.
    panel->Colour({1.0, 1.0, 1.0, 0.97});
    panel->Masking(true);
    AddChild(makeFill({0.10, 0.13, 0.18, 1.0}, 0.38, 0.36, {0.04, 0.20}));
    auto panelContents = std::make_unique<LazerBox>();
    panelContents->Position({-18.0, 70.0});
    panelContents->Size({720.0, 180.0});
    panelContents->Shear({0.14, 0.0});
    panelContents->Colour({0.15, 0.23, 0.34, 1.0});
    panel->AddChild(std::move(panelContents));
    addLabel(*panel, "relative-size panel / padding / scissor mask", {0.0, 0.0}, {420.0, 26.0});
    addLabel(*this, "masked child", {60.0, 210.0}, {200.0, 26.0}, {0.8, 0.86, 0.94, 1.0});
    AddChild(std::move(panel));

    auto autoSize = std::make_unique<LazerContainer>();
    autoSize->Position({660.0, 142.0});
    autoSize->Anchor(LazerAnchor::TopLeft);
    autoSize->Origin(LazerAnchor::TopLeft);
    autoSize->Padding(LazerMarginPadding{12.0});
    autoSize->AutoSizeAxes(LazerAxes::Both);
    autoSize->AutoSizeDuration(500.0);
    autoSize->AutoSizeEasing(LazerEasing::OutQuint);
    {
        auto background = makeFill({0.12, 0.16, 0.21, 1.0});
        background->BypassAutoSizeAxes(LazerAxes::Both);
        autoSize->AddChild(std::move(background));
    }
    auto autoSizeChild = std::make_unique<LazerBox>();
    autoSizeChild->Position({0.0, 0.0});
    autoSizeChild->Size({180.0, 54.0});
    autoSizeChild->Colour({0.25, 0.47, 0.65, 1.0});
    autoSize->AddChild(std::move(autoSizeChild));
    addLabel(*autoSize, "AutoSize grows after 1 s", {8.0, 12.0}, {250.0, 28.0});
    m_autoSizeContainer = autoSize.get();
    AddChild(std::move(autoSize));

    auto hoverBox = std::make_unique<HoverTestBox>();
    hoverBox->Origin(LazerAnchor::Centre);
    hoverBox->Position({975.0, 472.0});
    hoverBox->Shear({0.18, 0.0});
    auto* hoverBoxRaw = hoverBox.get();
    AddChild(std::move(hoverBox));
    m_hoverBox = hoverBoxRaw;
    addLabel(*this, "hover: ScaleTo(1.1, 300, OutQuint) + FadeColour", {850.0, 408.0}, {430.0, 28.0});
    addLabel(*this, "click consumes input", {850.0, 510.0}, {230.0, 24.0}, {0.8, 0.86, 0.94, 1.0});

    auto pulse = std::make_unique<LazerBox>();
    pulse->Origin(LazerAnchor::Centre);
    pulse->Position({940.0, 597.0});
    pulse->Size({180.0, 34.0});
    pulse->Colour({0.82, 0.28, 0.36, 1.0});
    auto* pulseRaw = pulse.get();
    AddChild(std::move(pulse));
    addLabel(*this, "looping pulse", {1040.0, 582.0}, {190.0, 30.0});

    // ScaleTo and Loop use the TransformSequence API (TransformableExtensions.cs:574-698,
    // TransformSequence.cs:357-393). The pulse timings are a test-scene sample.
    pulseRaw->ScaleTo(1.08, 250.0, LazerEasing::OutQuint).Then().ScaleTo(1.0, 250.0).Loop();
}

LazerTestScene::~LazerTestScene() {
    if(mouse) mouse->removeListener(this);
    if(activeTestScene == this) activeTestScene = nullptr;
}

void LazerTestScene::tick() {
    UIScreen::tick();
    const double timeMs = engine ? engine->getTime() * 1000.0 : 0.0;
    LazerContainer::Update(timeMs);

    ++m_frameCount;
    if(!m_screenshotPath.empty() && m_screenshotDelayFrames > 0 && --m_screenshotDelayFrames == 0 && g) {
        g->takeScreenshot(m_screenshotPath);
        m_screenshotQueuedFrame = m_frameCount;
    } else if(m_screenshotQueuedFrame > 0 && m_frameCount >= m_screenshotQueuedFrame + 3 && engine) {
        engine->shutdown();
    }
}

void LazerTestScene::draw() { LazerContainer::Draw(g); }

void LazerTestScene::updateInput(CBaseUIEventCtx& context) {
    UIOverlay::updateInput(context);
    if(mouse || m_syntheticCursor) {
        if(m_syntheticCursor && m_syntheticHover && m_hoverBox) {
            const auto& quad = m_hoverBox->ScreenSpaceDrawQuad().points;
            m_cursor = {(quad[0].x + quad[1].x + quad[2].x + quad[3].x) * 0.25,
                        (quad[0].y + quad[1].y + quad[2].y + quad[3].y) * 0.25};
        } else if(m_syntheticCursor) {
            m_cursor = {-10000.0, -10000.0};
        } else {
            m_cursor = {mouse->getPos().x, mouse->getPos().y};
        }
        LazerInputEvent move{.type = LazerInputEventType::MouseMove, .screenPosition = m_cursor};
        RouteInput(move);
    }
    context.addWheelClaim(this);
    if(m_inputConsumed) {
        context.consume_mouse();
        m_inputConsumed = false;
    }
}

void LazerTestScene::ArmScreenshot(std::string path) {
    m_screenshotPath = std::move(path);
    m_screenshotDelayFrames = 360;
    m_screenshotQueuedFrame = 0;
}

void LazerTestScene::onResolutionChange(vec2 newResolution) {
    UIScreen::onResolutionChange(newResolution);
    updateCanvas(newResolution);
}

void LazerTestScene::updateCanvas(vec2 resolution) {
    setRect(McRect{0.0f, 0.0f, resolution.x, resolution.y});

    // Mirrors DrawSizePreservingFillContainer's default Minimum strategy (1024x768 target):
    // DrawSizePreservingFillContainer.cs:24-68 and OsuGame.cs:111-113.
    constexpr double targetWidth = 1024.0;
    constexpr double targetHeight = 768.0;
    const double scaleX = resolution.x / targetWidth;
    const double scaleY = resolution.y / targetHeight;
    const double scale = std::min(scaleX, scaleY);
    const double safeScale = scale > 0.0 ? scale : 1.0;
    LazerContainer::Size({resolution.x / safeScale, resolution.y / safeScale});
    LazerContainer::Scale({safeScale, safeScale});
}

void LazerTestScene::onButtonChange(ButtonEvent& event) {
    if(m_syntheticCursor) return;
    if(event.consumed) return;
    const auto position = mouse ? mouse->getPos() : vec2{};
    const auto button = static_cast<std::uint8_t>(event.btn);
    const bool down = event.down;
    LazerInputEvent routed{.type = down ? LazerInputEventType::MouseDown : LazerInputEventType::MouseUp,
                           .screenPosition = {position.x, position.y},
                           .mouseButton = button};
    const bool handled = RouteInput(routed);
    if(down && handled && !HoveredDrawables().empty()) m_pressedDrawable = HoveredDrawables().front();
    if(!down) {
        const bool releasedInside = m_pressedDrawable &&
                                    std::find(HoveredDrawables().begin(), HoveredDrawables().end(),
                                              m_pressedDrawable) != HoveredDrawables().end();
        if(releasedInside) {
            routed.type = LazerInputEventType::Click;
            if(RouteInput(routed)) event.consumed = true;
        }
        m_pressedDrawable = nullptr;
    }
    if(handled) event.consumed = true;
    m_inputConsumed = event.consumed;
}

bool LazerTestScene::onWheel(WheelDelta vertical, WheelDelta horizontal) {
    if(!mouse || m_syntheticCursor) return false;
    const auto position = mouse->getPos();
    LazerInputEvent event{.type = LazerInputEventType::Scroll,
                          .screenPosition = {position.x, position.y},
                          .scrollDelta = {static_cast<double>(horizontal.delta),
                                          static_cast<double>(vertical.delta)}};
    return RouteInput(event);
}

void LazerTestScene::onKeyDown(KeyboardEvent& event) {
    LazerInputEvent routed{.type = LazerInputEventType::KeyDown, .keyCode = event.getKeyCode()};
    if(event.getScanCode() == KEY_ESCAPE || RouteKeyInput(routed)) event.consume();
}

void LazerTestScene::onKeyUp(KeyboardEvent& event) {
    LazerInputEvent routed{.type = LazerInputEventType::KeyUp, .keyCode = event.getKeyCode()};
    if(RouteKeyInput(routed)) event.consume();
}

void LazerTestScene::UpdateSelf(double timeMs) {
    if(m_autoSizeChildAdded || timeMs < 1000.0 || !m_autoSizeContainer) return;
    m_autoSizeChildAdded = true;
    auto expanding = std::make_unique<LazerBox>();
    expanding->Position({270.0, 0.0});
    expanding->Size({120.0, 54.0});
    expanding->Colour({0.25, 0.65, 0.42, 1.0});
    m_autoSizeContainer->AddChild(std::move(expanding));
}

}  // namespace Lazer::UI
