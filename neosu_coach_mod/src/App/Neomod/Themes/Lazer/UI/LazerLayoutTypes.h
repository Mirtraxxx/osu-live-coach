// Ported from ppy/osu-framework (Copyright (c) ppy Pty Ltd, MIT licence).
// Copyright (c) 2026, WH, All rights reserved.
#pragma once

#include "LazerTransform.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>

namespace Lazer::UI {

[[nodiscard]] constexpr LazerVector2 operator+(LazerVector2 lhs, LazerVector2 rhs) {
    return {lhs.x + rhs.x, lhs.y + rhs.y};
}
[[nodiscard]] constexpr LazerVector2 operator-(LazerVector2 lhs, LazerVector2 rhs) {
    return {lhs.x - rhs.x, lhs.y - rhs.y};
}
[[nodiscard]] constexpr LazerVector2 operator*(LazerVector2 lhs, double rhs) {
    return {lhs.x * rhs, lhs.y * rhs};
}
[[nodiscard]] constexpr LazerVector2 operator*(LazerVector2 lhs, LazerVector2 rhs) {
    return {lhs.x * rhs.x, lhs.y * rhs.y};
}
[[nodiscard]] constexpr LazerVector2 operator*(double lhs, LazerVector2 rhs) { return rhs * lhs; }
[[nodiscard]] constexpr LazerVector2 operator/(LazerVector2 lhs, LazerVector2 rhs) {
    return {lhs.x / rhs.x, lhs.y / rhs.y};
}
[[nodiscard]] constexpr LazerVector2 operator/(LazerVector2 lhs, double rhs) {
    return {lhs.x / rhs, lhs.y / rhs};
}

// Anchor ordering and axis meaning follow osu.Framework/Graphics/Drawable.cs:2718-2788.
enum class LazerAnchor : std::uint8_t {
    TopLeft,
    TopCentre,
    TopRight,
    CentreLeft,
    Centre,
    CentreRight,
    BottomLeft,
    BottomCentre,
    BottomRight,
    Custom,
};

enum class LazerAxes : std::uint8_t { None = 0, X = 1, Y = 2, Both = 3 };

constexpr LazerAxes operator|(LazerAxes lhs, LazerAxes rhs) {
    return static_cast<LazerAxes>(static_cast<unsigned>(lhs) | static_cast<unsigned>(rhs));
}
constexpr LazerAxes operator&(LazerAxes lhs, LazerAxes rhs) {
    return static_cast<LazerAxes>(static_cast<unsigned>(lhs) & static_cast<unsigned>(rhs));
}
constexpr LazerAxes operator~(LazerAxes value) {
    return static_cast<LazerAxes>(~static_cast<unsigned>(value) & 0x3u);
}
constexpr LazerAxes& operator|=(LazerAxes& lhs, LazerAxes rhs) { return lhs = lhs | rhs; }
constexpr bool hasAxis(LazerAxes axes, LazerAxes axis) { return (axes & axis) != LazerAxes::None; }

// Values and Fill/Fit/Stretch rules follow Drawable.cs:905-930, 1015-1054, 2841-2860.
enum class LazerFillMode : std::uint8_t { Stretch, Fill, Fit };

// Side names and aggregate semantics follow osu.Framework/Graphics/MarginPadding.cs:15-82.
struct LazerMarginPadding {
    double top{0.0};
    double right{0.0};
    double bottom{0.0};
    double left{0.0};

    constexpr LazerMarginPadding() = default;
    constexpr explicit LazerMarginPadding(double all) : top(all), right(all), bottom(all), left(all) {}
    constexpr LazerMarginPadding(double topValue, double rightValue, double bottomValue, double leftValue)
        : top(topValue), right(rightValue), bottom(bottomValue), left(leftValue) {}

    [[nodiscard]] constexpr double TotalHorizontal() const { return left + right; }
    [[nodiscard]] constexpr double TotalVertical() const { return top + bottom; }
    [[nodiscard]] constexpr LazerVector2 Total() const { return {TotalHorizontal(), TotalVertical()}; }
};

struct LazerMatrix3 {
    // Row-major affine matrix: [a c tx; b d ty; 0 0 1].
    double a{1.0};
    double b{0.0};
    double c{0.0};
    double d{1.0};
    double tx{0.0};
    double ty{0.0};

    [[nodiscard]] constexpr LazerVector2 TransformPoint(LazerVector2 point) const {
        return {a * point.x + c * point.y + tx, b * point.x + d * point.y + ty};
    }

    [[nodiscard]] LazerMatrix3 Inverted() const {
        const double determinant = a * d - b * c;
        if(std::abs(determinant) <= std::numeric_limits<double>::epsilon()) return {};
        const double inverse = 1.0 / determinant;
        LazerMatrix3 result{d * inverse, -b * inverse, -c * inverse, a * inverse, 0.0, 0.0};
        result.tx = -(result.a * tx + result.c * ty);
        result.ty = -(result.b * tx + result.d * ty);
        return result;
    }

    [[nodiscard]] static constexpr LazerMatrix3 Translation(LazerVector2 position) {
        return {1.0, 0.0, 0.0, 1.0, position.x, position.y};
    }
    [[nodiscard]] static constexpr LazerMatrix3 Scaling(LazerVector2 scale) {
        return {scale.x, 0.0, 0.0, scale.y, 0.0, 0.0};
    }
    [[nodiscard]] static LazerMatrix3 Rotation(double degrees) {
        const double radians = degrees * (3.14159265358979323846 / 180.0);
        const double cosine = std::cos(radians);
        const double sine = std::sin(radians);
        return {cosine, sine, -sine, cosine, 0.0, 0.0};
    }
    [[nodiscard]] static constexpr LazerMatrix3 Shearing(LazerVector2 shear) {
        // Transpose of MatrixExtensions.ShearFromLeft(ref Matrix, -shear), including its cross term
        // (osu-framework/Graphics/DrawInfo.cs:31-49; Extensions/MatrixExtensions/MatrixExtensions.cs:86-98).
        return {1.0 + shear.x * shear.y, -shear.y, -shear.x, 1.0, 0.0, 0.0};
    }
};

[[nodiscard]] inline constexpr LazerMatrix3 operator*(const LazerMatrix3& lhs, const LazerMatrix3& rhs) {
    return {
        lhs.a * rhs.a + lhs.c * rhs.b,
        lhs.b * rhs.a + lhs.d * rhs.b,
        lhs.a * rhs.c + lhs.c * rhs.d,
        lhs.b * rhs.c + lhs.d * rhs.d,
        lhs.a * rhs.tx + lhs.c * rhs.ty + lhs.tx,
        lhs.b * rhs.tx + lhs.d * rhs.ty + lhs.ty,
    };
}

struct LazerQuad {
    std::array<LazerVector2, 4> points{};  // top-left, top-right, bottom-right, bottom-left.

    [[nodiscard]] LazerVector2 Minimum() const {
        LazerVector2 result{std::numeric_limits<double>::max(), std::numeric_limits<double>::max()};
        for(const auto& point : points) {
            result.x = std::min(result.x, point.x);
            result.y = std::min(result.y, point.y);
        }
        return result;
    }
    [[nodiscard]] LazerVector2 Maximum() const {
        LazerVector2 result{std::numeric_limits<double>::lowest(), std::numeric_limits<double>::lowest()};
        for(const auto& point : points) {
            result.x = std::max(result.x, point.x);
            result.y = std::max(result.y, point.y);
        }
        return result;
    }
};

enum class LazerInputEventType : std::uint8_t { MouseMove, MouseDown, MouseUp, Click, Scroll, KeyDown, KeyUp };

struct LazerInputEvent {
    LazerInputEventType type{LazerInputEventType::MouseMove};
    LazerVector2 screenPosition{};
    LazerVector2 scrollDelta{};
    std::uint32_t keyCode{0};
    std::uint8_t mouseButton{0};
    bool preciseScroll{false};
};

}  // namespace Lazer::UI
