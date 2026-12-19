// Ported from ppy/osu-framework (Copyright (c) ppy Pty Ltd, MIT licence).
// Copyright (c) 2026, WH, All rights reserved.
#include "LazerDrawable.h"

#include "LazerContainer.h"

#include "Engine.h"
#include "Graphics.h"
#include "Matrices.h"

#include <algorithm>
#include <cmath>

namespace Lazer::UI {
namespace {

LazerVector2 relativeAnchor(LazerAnchor anchor) {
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

}  // namespace

LazerDrawable::LazerDrawable(LazerDrawableState initialState) : LazerTransformable(initialState) {}

void LazerDrawable::RelativeAnchorPosition(LazerVector2 value) noexcept {
    m_customRelativeAnchor = value;
    m_anchor = LazerAnchor::Custom;
}

LazerVector2 LazerDrawable::RelativeAnchorPosition() const noexcept {
    return m_anchor == LazerAnchor::Custom ? m_customRelativeAnchor : relativeAnchor(m_anchor);
}

void LazerDrawable::OriginPosition(LazerVector2 value) noexcept {
    m_customOrigin = value;
    m_origin = LazerAnchor::Custom;
}

LazerAxes LazerDrawable::BypassAutoSizeAxes() const noexcept {
    return m_bypassAutoSizeAxes | m_relativePositionAxes | m_relativeSizeAxes;
}

LazerVector2 LazerDrawable::RelativeToAbsoluteFactor() const {
    return m_parent ? m_parent->RelativeToAbsoluteFactor() : LazerVector2{1.0, 1.0};
}

LazerVector2 LazerDrawable::ApplyRelativeAxes(LazerAxes axes, LazerVector2 value, LazerFillMode fillMode) const {
    if(axes == LazerAxes::None) return value;

    const auto factor = RelativeToAbsoluteFactor();
    if(hasAxis(axes, LazerAxes::X)) value.x *= factor.x;
    if(hasAxis(axes, LazerAxes::Y)) value.y *= factor.y;

    if(axes == LazerAxes::Both && fillMode != LazerFillMode::Stretch) {
        value.x = fillMode == LazerFillMode::Fill ? std::max(value.x, value.y * m_fillAspectRatio)
                                                  : std::min(value.x, value.y * m_fillAspectRatio);
        value.y = m_fillAspectRatio == 0.0 ? 0.0 : value.x / m_fillAspectRatio;
    }
    return value;
}

LazerVector2 LazerDrawable::DrawPosition() const {
    LazerVector2 position = Position();
    if(m_parent && m_relativePositionAxes != LazerAxes::None) {
        auto offset = m_parent->RelativeChildOffset();
        if(!hasAxis(m_relativePositionAxes, LazerAxes::X)) offset.x = 0.0;
        if(!hasAxis(m_relativePositionAxes, LazerAxes::Y)) offset.y = 0.0;
        position = position - offset;
    }
    return ApplyRelativeAxes(m_relativePositionAxes, position, LazerFillMode::Stretch);
}

LazerVector2 LazerDrawable::DrawSize() const {
    return ApplyRelativeAxes(RelativeSizeAxes(), Size(), FillMode());
}

LazerVector2 LazerDrawable::LayoutSize() const { return DrawSize() + m_margin.Total(); }

LazerVector2 LazerDrawable::AnchorPointForSize(LazerVector2 size, LazerAnchor anchor, LazerVector2 custom) {
    if(anchor == LazerAnchor::Custom) return {custom.x * size.x, custom.y * size.y};
    const auto relative = relativeAnchor(anchor);
    return {relative.x * size.x, relative.y * size.y};
}

LazerVector2 LazerDrawable::AnchorPosition() const {
    return m_parent ? RelativeAnchorPosition() * m_parent->ChildSize() : LazerVector2{};
}

LazerVector2 LazerDrawable::OriginPosition() const {
    const auto origin = m_origin == LazerAnchor::Custom ? m_customOrigin
                                                        : AnchorPointForSize(LayoutSize(), m_origin, {});
    return {origin.x - m_margin.left, origin.y - m_margin.top};
}

double LazerDrawable::DrawAlpha() const { return Alpha() * (m_parent ? m_parent->DrawAlpha() : 1.0); }

LazerColour LazerDrawable::DrawColour() const {
    const auto local = Colour();
    if(!m_parent) return local;
    const auto parentColour = m_parent->DrawColour();
    return {local.r * parentColour.r, local.g * parentColour.g, local.b * parentColour.b,
            local.a * parentColour.a};
}

bool LazerDrawable::IsPresent() const noexcept {
    constexpr double visibilityCutoff = 0.0001;  // osu.Framework/Graphics/Drawable.cs:1336-1342.
    const auto scale = Scale();
    return AlwaysPresent() || (DrawAlpha() > visibilityCutoff && scale.x != 0.0 && scale.y != 0.0);
}

LazerMatrix3 LazerDrawable::WorldMatrix() const {
    LazerMatrix3 parentMatrix = m_parent ? m_parent->WorldMatrix() : LazerMatrix3{};
    LazerVector2 position = DrawPosition() + AnchorPosition();
    if(m_parent) position = position + m_parent->ChildOffset();

    const auto origin = OriginPosition();
    const auto scale = Scale();
    const auto shear = Shear();
    const LazerMatrix3 local = LazerMatrix3::Translation(position) * LazerMatrix3::Rotation(Rotation()) *
                               LazerMatrix3::Shearing(shear) *
                               LazerMatrix3::Scaling(scale) * LazerMatrix3::Translation(origin * -1.0);
    return parentMatrix * local;
}

LazerQuad LazerDrawable::ScreenSpaceDrawQuad() const {
    const auto size = DrawSize();
    const auto world = WorldMatrix();
    return LazerQuad{{world.TransformPoint({0.0, 0.0}), world.TransformPoint({size.x, 0.0}),
                      world.TransformPoint({size.x, size.y}), world.TransformPoint({0.0, size.y})}};
}

bool LazerDrawable::ReceivePositionalInputAt(LazerVector2 localPosition) const {
    const auto size = DrawSize();
    return IsPresent() && localPosition.x >= 0.0 && localPosition.y >= 0.0 && localPosition.x <= size.x &&
           localPosition.y <= size.y;
}

bool LazerDrawable::HandlePositionalInput(const LazerInputEvent& event) {
    switch(event.type) {
        case LazerInputEventType::MouseDown: return OnMouseDown(event.mouseButton);
        case LazerInputEventType::MouseUp: return OnMouseUp(event.mouseButton);
        case LazerInputEventType::Click: return OnClick(event.mouseButton);
        case LazerInputEventType::Scroll: return OnScroll(event.scrollDelta);
        case LazerInputEventType::MouseMove:
        case LazerInputEventType::KeyDown:
        case LazerInputEventType::KeyUp: return false;
    }
    return false;
}

void LazerDrawable::Update(double timeMs) {
    SetClock(timeMs);
    UpdateSelf(timeMs);
    SetClock(timeMs);
}

void LazerDrawable::applyGraphicsTransform(Graphics* graphics) const {
    LazerVector2 position = DrawPosition() + AnchorPosition();
    if(m_parent) position = position + m_parent->ChildOffset();
    const auto origin = OriginPosition();
    const auto scale = Scale();

    graphics->translate(static_cast<float>(position.x), static_cast<float>(position.y));
    graphics->rotate(static_cast<float>(Rotation()));
    const auto shear = Shear();
    Matrix4 shearMatrix;
    shearMatrix.m[0] += static_cast<float>(shear.x * shear.y);
    shearMatrix.m[4] = static_cast<float>(-shear.x);
    shearMatrix.m[1] = static_cast<float>(-shear.y);
    graphics->setWorldMatrixMul(shearMatrix);
    graphics->scale(static_cast<float>(scale.x), static_cast<float>(scale.y));
    graphics->translate(static_cast<float>(-origin.x), static_cast<float>(-origin.y));
}

void LazerDrawable::Draw(Graphics* graphics) {
    if(!graphics || !IsPresent()) return;

    const Color oldColor = graphics->getColor();
    graphics->pushTransform();
    applyGraphicsTransform(graphics);

    if(Masking()) {
        const auto quad = ScreenSpaceDrawQuad();
        const auto minimum = quad.Minimum();
        const auto maximum = quad.Maximum();
        graphics->pushClipRect(McRect{static_cast<float>(minimum.x), static_cast<float>(minimum.y),
                                      static_cast<float>(maximum.x - minimum.x),
                                      static_cast<float>(maximum.y - minimum.y)});
    }

    DrawSelf(graphics);
    DrawChildren(graphics);

    if(Masking()) graphics->popClipRect();
    graphics->popTransform();
    graphics->setColor(oldColor);
}

}  // namespace Lazer::UI
