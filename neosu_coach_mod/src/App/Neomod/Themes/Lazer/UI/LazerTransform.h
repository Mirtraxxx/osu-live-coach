// Copyright (c) 2026, WH, All rights reserved.
#pragma once

#include "LazerEasing.h"

#include <cstddef>
#include <cstdint>
#include <map>
#include <variant>
#include <vector>

namespace Lazer::UI {

struct LazerVector2 {
    double x{0.0};
    double y{0.0};
};

struct LazerColour {
    double r{1.0};
    double g{1.0};
    double b{1.0};
    double a{1.0};
};

struct LazerDrawableState {
    // Defaults follow osu.Framework/Graphics/Drawable.cs:558, 698, 986, 1082, 1291, and 1311.
    double alpha{1.0};
    LazerVector2 position{};
    LazerVector2 scale{1.0, 1.0};
    LazerVector2 size{};
    double rotation{0.0};
    LazerColour colour{};
};

using LazerTransformValue = std::variant<double, LazerVector2, LazerColour>;

enum class LazerTargetMember : std::uint8_t {
    Alpha,
    Position,
    X,
    Y,
    Scale,
    Size,
    Width,
    Height,
    Rotation,
    Colour,
};

// A transform stores its timeline and destination like osu.Framework's Transform.cs:31-57.
// Start values are read when the transform activates, as Transform.ReadIntoStartValue() does.
struct LazerTransform {
    LazerTargetMember targetMember{LazerTargetMember::Alpha};
    double startTime{0.0};
    double endTime{0.0};
    LazerTransformValue endValue{0.0};
    LazerEasing easing{LazerEasing::None};
    std::uint64_t id{0};
    int loopCount{1};  // -1 means infinite; otherwise this is the total number of iterations.
    double loopDelay{0.0};
    bool positionOffset{false};
    mutable std::map<int, LazerTransformValue> startValuesByIteration;
};

class LazerTransformable;

class LazerTransformSequence {
   public:
    explicit LazerTransformSequence(LazerTransformable& target);

    // Delay/Then/Loop mirror osu.Framework/Graphics/Transforms/TransformSequence.cs:244-342, 357-393.
    LazerTransformSequence& Delay(double delayMs);
    LazerTransformSequence& Then(double delayMs = 0.0);
    LazerTransformSequence& Loop(double pauseMs = 0.0);
    LazerTransformSequence& Loop(double pauseMs, int iterations);

    // Transform helpers mirror osu.Framework/Graphics/TransformableExtensions.cs:519-698 and 796-821.
    LazerTransformSequence& FadeTo(double alpha, double durationMs = 0.0,
                                   LazerEasing easing = LazerEasing::None);
    LazerTransformSequence& FadeIn(double durationMs = 0.0, LazerEasing easing = LazerEasing::None);
    LazerTransformSequence& FadeOut(double durationMs = 0.0, LazerEasing easing = LazerEasing::None);
    LazerTransformSequence& MoveTo(LazerVector2 position, double durationMs = 0.0,
                                   LazerEasing easing = LazerEasing::None);
    LazerTransformSequence& MoveToX(double x, double durationMs = 0.0,
                                    LazerEasing easing = LazerEasing::None);
    LazerTransformSequence& MoveToY(double y, double durationMs = 0.0,
                                    LazerEasing easing = LazerEasing::None);
    LazerTransformSequence& MoveToOffset(LazerVector2 offset, double durationMs = 0.0,
                                        LazerEasing easing = LazerEasing::None);
    LazerTransformSequence& ScaleTo(double scale, double durationMs = 0.0,
                                    LazerEasing easing = LazerEasing::None);
    LazerTransformSequence& ScaleTo(LazerVector2 scale, double durationMs = 0.0,
                                    LazerEasing easing = LazerEasing::None);
    LazerTransformSequence& ResizeTo(double size, double durationMs = 0.0,
                                     LazerEasing easing = LazerEasing::None);
    LazerTransformSequence& ResizeTo(LazerVector2 size, double durationMs = 0.0,
                                     LazerEasing easing = LazerEasing::None);
    LazerTransformSequence& ResizeWidthTo(double width, double durationMs = 0.0,
                                          LazerEasing easing = LazerEasing::None);
    LazerTransformSequence& ResizeHeightTo(double height, double durationMs = 0.0,
                                           LazerEasing easing = LazerEasing::None);
    LazerTransformSequence& RotateTo(double rotation, double durationMs = 0.0,
                                     LazerEasing easing = LazerEasing::None);
    LazerTransformSequence& FadeColour(LazerColour colour, double durationMs = 0.0,
                                       LazerEasing easing = LazerEasing::None);

    [[nodiscard]] double StartTime() const noexcept { return m_startTime; }
    [[nodiscard]] double EndTime() const noexcept { return m_endTime; }

   private:
    LazerTransformSequence& append(LazerTargetMember member, LazerTransformValue endValue, double durationMs,
                                   LazerEasing easing, bool positionOffset = false);

    LazerTransformable* m_target;
    double m_startTime;
    double m_currentTime;
    double m_endTime;
    std::vector<std::uint64_t> m_transformIds;
    bool m_infiniteLoop{false};
};

class LazerTransformable {
   public:
    explicit LazerTransformable(LazerDrawableState initialState = {});

    [[nodiscard]] double Clock() const noexcept { return m_clock; }
    void SetClock(double timeMs);
    void Advance(double deltaMs);
    [[nodiscard]] LazerDrawableState Sample() const;
    [[nodiscard]] std::size_t TransformCount() const noexcept { return m_transforms.size(); }

    // Lifecycle operations mirror osu.Framework/Graphics/Transforms/Transformable.cs:181-260.
    void ClearTransforms();
    void FinishTransforms();

    LazerTransformSequence FadeTo(double alpha, double durationMs = 0.0,
                                  LazerEasing easing = LazerEasing::None);
    LazerTransformSequence FadeIn(double durationMs = 0.0, LazerEasing easing = LazerEasing::None);
    LazerTransformSequence FadeOut(double durationMs = 0.0, LazerEasing easing = LazerEasing::None);
    LazerTransformSequence MoveTo(LazerVector2 position, double durationMs = 0.0,
                                  LazerEasing easing = LazerEasing::None);
    LazerTransformSequence MoveToX(double x, double durationMs = 0.0,
                                   LazerEasing easing = LazerEasing::None);
    LazerTransformSequence MoveToY(double y, double durationMs = 0.0,
                                   LazerEasing easing = LazerEasing::None);
    LazerTransformSequence MoveToOffset(LazerVector2 offset, double durationMs = 0.0,
                                        LazerEasing easing = LazerEasing::None);
    LazerTransformSequence ScaleTo(double scale, double durationMs = 0.0,
                                   LazerEasing easing = LazerEasing::None);
    LazerTransformSequence ScaleTo(LazerVector2 scale, double durationMs = 0.0,
                                   LazerEasing easing = LazerEasing::None);
    LazerTransformSequence ResizeTo(double size, double durationMs = 0.0,
                                    LazerEasing easing = LazerEasing::None);
    LazerTransformSequence ResizeTo(LazerVector2 size, double durationMs = 0.0,
                                    LazerEasing easing = LazerEasing::None);
    LazerTransformSequence ResizeWidthTo(double width, double durationMs = 0.0,
                                         LazerEasing easing = LazerEasing::None);
    LazerTransformSequence ResizeHeightTo(double height, double durationMs = 0.0,
                                          LazerEasing easing = LazerEasing::None);
    LazerTransformSequence RotateTo(double rotation, double durationMs = 0.0,
                                    LazerEasing easing = LazerEasing::None);
    LazerTransformSequence FadeColour(LazerColour colour, double durationMs = 0.0,
                                      LazerEasing easing = LazerEasing::None);

   private:
    friend class LazerTransformSequence;

    [[nodiscard]] LazerDrawableState sampleAt(double timeMs, bool skipLooping = false) const;
    std::uint64_t addTransform(LazerTargetMember member, LazerTransformValue endValue, double startTime,
                               double durationMs, LazerEasing easing, bool positionOffset);

    LazerDrawableState m_initialState;
    double m_clock{0.0};
    std::uint64_t m_nextTransformId{1};
    std::vector<LazerTransform> m_transforms;
};

}  // namespace Lazer::UI
