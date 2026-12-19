// Ported from ppy/osu-framework (Copyright (c) ppy Pty Ltd, MIT licence).
// Copyright (c) 2026, WH, All rights reserved.
#pragma once

#include "LazerLayoutTypes.h"

class Graphics;
namespace Lazer::UI {
class LazerContainer;

class LazerDrawable : public LazerTransformable {
   public:
    explicit LazerDrawable(LazerDrawableState initialState = {});
    virtual ~LazerDrawable() = default;

    void SetParent(LazerContainer* parent) noexcept { m_parent = parent; }
    [[nodiscard]] LazerContainer* Parent() const noexcept { return m_parent; }

    void Anchor(LazerAnchor value) noexcept { m_anchor = value; }
    [[nodiscard]] LazerAnchor Anchor() const noexcept { return m_anchor; }
    void Origin(LazerAnchor value) noexcept { m_origin = value; }
    [[nodiscard]] LazerAnchor Origin() const noexcept { return m_origin; }
    void RelativeAnchorPosition(LazerVector2 value) noexcept;
    [[nodiscard]] LazerVector2 RelativeAnchorPosition() const noexcept;
    void OriginPosition(LazerVector2 value) noexcept;
    void RelativePositionAxes(LazerAxes value) noexcept { m_relativePositionAxes = value; }
    [[nodiscard]] LazerAxes RelativePositionAxes() const noexcept { return m_relativePositionAxes; }
    void RelativeSizeAxes(LazerAxes value) noexcept { m_relativeSizeAxes = value; }
    [[nodiscard]] LazerAxes RelativeSizeAxes() const noexcept { return m_relativeSizeAxes; }
    void BypassAutoSizeAxes(LazerAxes value) noexcept { m_bypassAutoSizeAxes = value; }
    [[nodiscard]] LazerAxes BypassAutoSizeAxes() const noexcept;
    void Margin(LazerMarginPadding value) noexcept { m_margin = value; }
    [[nodiscard]] LazerMarginPadding Margin() const noexcept { return m_margin; }
    void FillMode(LazerFillMode value) noexcept { m_fillMode = value; }
    [[nodiscard]] LazerFillMode FillMode() const noexcept { return m_fillMode; }
    void FillAspectRatio(double value) noexcept { m_fillAspectRatio = value; }
    [[nodiscard]] double FillAspectRatio() const noexcept { return m_fillAspectRatio; }
    void Shear(LazerVector2 value) noexcept { m_shear = value; }
    [[nodiscard]] LazerVector2 Shear() const noexcept { return m_shear; }
    void Depth(double value) noexcept { m_depth = value; }
    [[nodiscard]] double Depth() const noexcept { return m_depth; }
    void AlwaysPresent(bool value) noexcept { m_alwaysPresent = value; }
    [[nodiscard]] bool AlwaysPresent() const noexcept { return m_alwaysPresent; }
    void Masking(bool value) noexcept { m_masking = value; }
    [[nodiscard]] bool Masking() const noexcept { return m_masking; }

    [[nodiscard]] LazerVector2 DrawPosition() const;
    [[nodiscard]] LazerVector2 DrawSize() const;
    [[nodiscard]] LazerVector2 LayoutSize() const;
    [[nodiscard]] LazerVector2 AnchorPosition() const;
    [[nodiscard]] LazerVector2 OriginPosition() const;
    [[nodiscard]] double DrawAlpha() const;
    [[nodiscard]] LazerColour DrawColour() const;
    [[nodiscard]] bool IsPresent() const noexcept;
    [[nodiscard]] LazerMatrix3 LocalMatrix() const;
    [[nodiscard]] LazerMatrix3 WorldMatrix() const;
    [[nodiscard]] LazerQuad ScreenSpaceDrawQuad() const;

    // Positional input follows osu.Framework/Graphics/Drawable.cs:2175-2285.
    [[nodiscard]] virtual bool ReceivePositionalInputAt(LazerVector2 localPosition) const;
    virtual bool HandlePositionalInput(const LazerInputEvent& event);
    virtual void OnHover() {}
    virtual void OnHoverLost() {}
    virtual bool OnMouseDown(std::uint8_t /*button*/) { return false; }
    virtual bool OnMouseUp(std::uint8_t /*button*/) { return false; }
    virtual bool OnClick(std::uint8_t /*button*/) { return false; }
    virtual bool OnScroll(LazerVector2 /*delta*/) { return false; }
    virtual bool OnKeyDown(std::uint32_t /*keyCode*/) { return false; }
    virtual bool OnKeyUp(std::uint32_t /*keyCode*/) { return false; }

    virtual void Update(double timeMs);
    virtual void Draw(Graphics* graphics);

   protected:
    virtual void UpdateSelf(double /*timeMs*/) {}
    virtual void DrawSelf(Graphics* /*graphics*/) {}
    virtual void DrawChildren(Graphics* /*graphics*/) {}

   private:
    [[nodiscard]] LazerVector2 ApplyRelativeAxes(LazerAxes axes, LazerVector2 value,
                                                 LazerFillMode fillMode) const;
    [[nodiscard]] static LazerVector2 AnchorPointForSize(LazerVector2 size, LazerAnchor anchor,
                                                          LazerVector2 custom);
    [[nodiscard]] LazerVector2 RelativeToAbsoluteFactor() const;
    void applyGraphicsTransform(Graphics* graphics) const;

    LazerContainer* m_parent{nullptr};
    LazerAnchor m_anchor{LazerAnchor::TopLeft};  // Drawable.cs:621, 1195-1210.
    LazerAnchor m_origin{LazerAnchor::TopLeft};  // Drawable.cs:1082, 1159-1190.
    LazerVector2 m_customRelativeAnchor{0.0, 0.0};
    LazerVector2 m_customOrigin{0.0, 0.0};
    LazerAxes m_relativePositionAxes{LazerAxes::None};
    LazerAxes m_relativeSizeAxes{LazerAxes::None};
    LazerAxes m_bypassAutoSizeAxes{LazerAxes::None};
    LazerMarginPadding m_margin{};
    LazerFillMode m_fillMode{LazerFillMode::Stretch};
    double m_fillAspectRatio{1.0};  // Drawable.cs:1015-1028.
    LazerVector2 m_shear{};
    double m_depth{0.0};
    bool m_alwaysPresent{false};
    bool m_masking{false};
};

}  // namespace Lazer::UI
