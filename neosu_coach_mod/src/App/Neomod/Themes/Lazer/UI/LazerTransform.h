// Ported from ppy/osu-framework (Copyright (c) ppy Pty Ltd, MIT licence).
// Copyright (c) 2026, WH, All rights reserved.
#pragma once

#include "LazerEasing.h"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <limits>
#include <memory>
#include <string>
#include <unordered_map>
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
    Custom,
};

struct LazerTransformSequenceState {
    enum class Result : std::uint8_t { Pending, Completed, Aborted };

    std::uint64_t id{0};
    std::size_t pendingTransforms{0};
    Result result{Result::Pending};
    std::vector<std::function<void()>> onComplete;
    std::vector<std::function<void()>> onAbort;
    std::vector<std::function<void()>> finally;
};

// Transform timing/value fields follow osu.Framework/Graphics/Transforms/Transform.cs:31-57.
struct LazerTransform {
    LazerTargetMember targetMember{LazerTargetMember::Alpha};
    std::string targetMemberName{"Alpha"};
    std::string targetGrouping{"Alpha"};
    double startTime{0.0};
    double endTime{0.0};
    LazerTransformValue endValue{0.0};
    LazerTransformValue startValue{0.0};
    LazerEasing easing{LazerEasing::None};
    std::uint64_t id{0};
    std::uint64_t sequenceId{0};
    int loopCount{1};  // -1 means infinite; positive values count total iterations.
    double loopDelay{0.0};
    bool positionOffset{false};
    bool hasStartValue{false};
    std::shared_ptr<LazerTransformSequenceState> sequence;
};

class LazerTransformable;

// A scope restores the previous TransformDelay when destroyed, like the IDisposable
// scopes returned by Transformable.BeginDelayedSequence/BeginAbsoluteSequence.
class LazerTransformScope {
   public:
    LazerTransformScope() = default;
    LazerTransformScope(LazerTransformable& target, double newDelay);
    LazerTransformScope(const LazerTransformScope&) = delete;
    LazerTransformScope& operator=(const LazerTransformScope&) = delete;
    LazerTransformScope(LazerTransformScope&& other) noexcept;
    LazerTransformScope& operator=(LazerTransformScope&& other) noexcept;
    ~LazerTransformScope();

   private:
    LazerTransformable* m_target{nullptr};
    double m_previousDelay{0.0};
    double m_scopeDelay{0.0};
};

class LazerTransformSequence {
   public:
    explicit LazerTransformSequence(LazerTransformable& target);

    // Delay/Then/Loop mirror osu.Framework/Graphics/Transforms/TransformSequence.cs:244-342, 357-393.
    LazerTransformSequence& Delay(double delayMs);
    LazerTransformSequence& Then(double delayMs = 0.0);
    LazerTransformSequence& Loop(double pauseMs = 0.0);
    LazerTransformSequence& Loop(double pauseMs, int iterations);

    // Helpers mirror osu.Framework/Graphics/TransformableExtensions.cs:519-698 and 796-821.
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

    LazerTransformSequence& TransformTo(const std::string& member, LazerTransformValue value,
                                        double durationMs = 0.0, LazerEasing easing = LazerEasing::None,
                                        const std::string& grouping = {});
    LazerTransformSequence& TransformTo(const std::string& member, double value, double durationMs = 0.0,
                                        LazerEasing easing = LazerEasing::None, const std::string& grouping = {});
    LazerTransformSequence& TransformTo(const std::string& member, LazerVector2 value, double durationMs = 0.0,
                                        LazerEasing easing = LazerEasing::None, const std::string& grouping = {});
    LazerTransformSequence& TransformTo(const std::string& member, LazerColour value, double durationMs = 0.0,
                                        LazerEasing easing = LazerEasing::None, const std::string& grouping = {});
    LazerTransformSequence& TransformBindableTo(const std::string& member, LazerTransformValue value,
                                                double durationMs = 0.0,
                                                LazerEasing easing = LazerEasing::None,
                                                const std::string& grouping = {});

    LazerTransformSequence& OnComplete(std::function<void()> callback);
    LazerTransformSequence& OnAbort(std::function<void()> callback);
    LazerTransformSequence& Finally(std::function<void()> callback);

    [[nodiscard]] double StartTime() const noexcept { return m_startTime; }
    [[nodiscard]] double EndTime() const noexcept { return m_endTime; }

   private:
    LazerTransformSequence& append(LazerTargetMember member, const std::string& memberName,
                                   const std::string& grouping, LazerTransformValue endValue, double durationMs,
                                   LazerEasing easing, bool positionOffset = false);

    LazerTransformable* m_target;
    std::shared_ptr<LazerTransformSequenceState> m_sequence;
    double m_startTime;
    double m_currentTime;
    double m_endTime;
    bool m_infiniteLoop{false};
};

class LazerTransformable {
   public:
    explicit LazerTransformable(LazerDrawableState initialState = {});

    [[nodiscard]] double Clock() const noexcept { return m_clock; }
    [[nodiscard]] double TransformStartTime() const noexcept { return m_clock + m_transformDelay; }
    void SetClock(double timeMs);
    void Advance(double deltaMs);
    void UpdateTransforms(double timeMs);
    [[nodiscard]] LazerDrawableState Sample() const { return m_state; }
    [[nodiscard]] std::size_t TransformCount() const noexcept { return m_transforms.size(); }

    // Direct property access mirrors osu.Framework/Graphics/Drawable.cs. Transform updates write this live state.
    [[nodiscard]] double Alpha() const noexcept { return m_state.alpha; }
    void Alpha(double value) noexcept { m_state.alpha = value; }
    [[nodiscard]] LazerVector2 Position() const noexcept { return m_state.position; }
    void Position(LazerVector2 value) noexcept { m_state.position = value; }
    [[nodiscard]] double X() const noexcept { return m_state.position.x; }
    void X(double value) noexcept { m_state.position.x = value; }
    [[nodiscard]] double Y() const noexcept { return m_state.position.y; }
    void Y(double value) noexcept { m_state.position.y = value; }
    [[nodiscard]] LazerVector2 Scale() const noexcept { return m_state.scale; }
    void Scale(LazerVector2 value) noexcept { m_state.scale = value; }
    [[nodiscard]] LazerVector2 Size() const noexcept { return m_state.size; }
    void Size(LazerVector2 value) noexcept { m_state.size = value; }
    [[nodiscard]] double Width() const noexcept { return m_state.size.x; }
    void Width(double value) noexcept { m_state.size.x = value; }
    [[nodiscard]] double Height() const noexcept { return m_state.size.y; }
    void Height(double value) noexcept { m_state.size.y = value; }
    [[nodiscard]] double Rotation() const noexcept { return m_state.rotation; }
    void Rotation(double value) noexcept { m_state.rotation = value; }
    [[nodiscard]] LazerColour Colour() const noexcept { return m_state.colour; }
    void Colour(LazerColour value) noexcept { m_state.colour = value; }

    [[nodiscard]] LazerTransformValue Value(const std::string& member) const;
    void SetValue(const std::string& member, LazerTransformValue value);

    // Mirrors osu.Framework/Graphics/Transforms/Transformable.cs:268. This cumulative delay affects future transforms.
    void AddDelay(double delayMs);
    // Mirrors osu.Framework/Graphics/TransformableExtensions.cs:202: delay only offsets this returned sequence.
    LazerTransformSequence Delay(double delayMs);
    [[nodiscard]] LazerTransformScope BeginDelayedSequence(double delayMs);
    [[nodiscard]] LazerTransformScope BeginAbsoluteSequence(double startTimeMs);

    // Expiry is exposed for LazerContainer lifetime cleanup (osu.Framework/Graphics/Drawable.cs:2556-2564).
    [[nodiscard]] double LifetimeEnd() const noexcept { return m_lifetimeEnd; }
    void LifetimeEnd(double timeMs) noexcept { m_lifetimeEnd = timeMs; }
    [[nodiscard]] bool Expired() const noexcept { return m_clock >= m_lifetimeEnd; }
    void Expire();

    // RemoveCompletedTransforms=true semantics are used. Clock rewinding is intentionally unsupported.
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
    LazerTransformSequence TransformTo(const std::string& member, LazerTransformValue value,
                                       double durationMs = 0.0, LazerEasing easing = LazerEasing::None,
                                       const std::string& grouping = {});
    LazerTransformSequence TransformBindableTo(const std::string& member, LazerTransformValue value,
                                               double durationMs = 0.0, LazerEasing easing = LazerEasing::None,
                                               const std::string& grouping = {});

   private:
    friend class LazerTransformSequence;
    friend class LazerTransformScope;

    std::uint64_t createSequenceId() noexcept { return m_nextSequenceId++; }
    std::uint64_t addTransform(LazerTargetMember member, const std::string& memberName,
                               const std::string& grouping, LazerTransformValue endValue, double startTime,
                               double durationMs, LazerEasing easing, bool positionOffset,
                               const std::shared_ptr<LazerTransformSequenceState>& sequence);
    void restoreTransformDelay(double previousDelay) noexcept { m_transformDelay = previousDelay; }
    void abortSequence(const std::shared_ptr<LazerTransformSequenceState>& sequence);
    void completeTransform(const std::shared_ptr<LazerTransformSequenceState>& sequence);
    void flushCallbacks();
    void applyTransform(LazerTransform& transform, double timeMs);
    void writeValue(const std::string& member, const LazerTransformValue& value);

    LazerDrawableState m_state;
    std::unordered_map<std::string, LazerTransformValue> m_customValues;
    double m_clock{0.0};
    double m_transformDelay{0.0};
    double m_lifetimeEnd{std::numeric_limits<double>::max()};
    std::uint64_t m_nextTransformId{1};
    std::uint64_t m_nextSequenceId{1};
    std::vector<LazerTransform> m_transforms;
    std::vector<std::function<void()>> m_pendingCallbacks;
};

}  // namespace Lazer::UI
