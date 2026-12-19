// Copyright (c) 2026, WH, All rights reserved.
#include "LazerTransform.h"

#include <algorithm>
#include <cmath>
#include <type_traits>
#include <utility>

namespace Lazer::UI {
namespace {
struct TransformOccurrence {
    const LazerTransform* transform;
    double startTime;
    double endTime;
    int iteration;
};

double finalEndTime(const LazerTransform& transform) {
    if(transform.loopCount <= 1) return transform.endTime;
    return transform.endTime + static_cast<double>(transform.loopCount - 1) * transform.loopDelay;
}

bool isLoopingAt(const LazerTransform& transform, double timeMs) {
    return transform.loopCount == -1 || (transform.loopCount > 1 && timeMs < finalEndTime(transform));
}

LazerTransformValue readMember(const LazerDrawableState& state, LazerTargetMember member) {
    switch(member) {
        case LazerTargetMember::Alpha: return state.alpha;
        case LazerTargetMember::Position: return state.position;
        case LazerTargetMember::X: return state.position.x;
        case LazerTargetMember::Y: return state.position.y;
        case LazerTargetMember::Scale: return state.scale;
        case LazerTargetMember::Size: return state.size;
        case LazerTargetMember::Width: return state.size.x;
        case LazerTargetMember::Height: return state.size.y;
        case LazerTargetMember::Rotation: return state.rotation;
        case LazerTargetMember::Colour: return state.colour;
    }
    return 0.0;
}

LazerTransformValue interpolateValue(const LazerTransformValue& start, const LazerTransformValue& end, double t) {
    return std::visit(
        [&]<typename T>(const T& startValue) -> LazerTransformValue {
            const auto* endValue = std::get_if<T>(&end);
            if(!endValue) return startValue;
            if constexpr(std::is_same_v<T, double>) {
                return startValue + t * (*endValue - startValue);
            } else if constexpr(std::is_same_v<T, LazerVector2>) {
                return LazerVector2{startValue.x + t * (endValue->x - startValue.x),
                                    startValue.y + t * (endValue->y - startValue.y)};
            } else {
                return LazerColour{startValue.r + t * (endValue->r - startValue.r),
                                   startValue.g + t * (endValue->g - startValue.g),
                                   startValue.b + t * (endValue->b - startValue.b),
                                   startValue.a + t * (endValue->a - startValue.a)};
            }
        },
        start);
}

LazerVector2 add(LazerVector2 lhs, LazerVector2 rhs) { return {lhs.x + rhs.x, lhs.y + rhs.y}; }

void writeMember(LazerDrawableState& state, LazerTargetMember member, const LazerTransformValue& value) {
    switch(member) {
        case LazerTargetMember::Alpha: state.alpha = std::get<double>(value); return;
        case LazerTargetMember::Position: state.position = std::get<LazerVector2>(value); return;
        case LazerTargetMember::X: state.position.x = std::get<double>(value); return;
        case LazerTargetMember::Y: state.position.y = std::get<double>(value); return;
        case LazerTargetMember::Scale: state.scale = std::get<LazerVector2>(value); return;
        case LazerTargetMember::Size: state.size = std::get<LazerVector2>(value); return;
        case LazerTargetMember::Width: state.size.x = std::get<double>(value); return;
        case LazerTargetMember::Height: state.size.y = std::get<double>(value); return;
        case LazerTargetMember::Rotation: state.rotation = std::get<double>(value); return;
        case LazerTargetMember::Colour: state.colour = std::get<LazerColour>(value); return;
    }
}

void collectOccurrences(const std::vector<LazerTransform>& transforms, double timeMs,
                        std::vector<TransformOccurrence>& out, bool skipLooping) {
    out.clear();
    for(const auto& transform : transforms) {
        if(skipLooping && isLoopingAt(transform, timeMs)) continue;
        const double duration = transform.endTime - transform.startTime;
        int iteration = 0;
        while(transform.loopCount == -1 || iteration < transform.loopCount) {
            const double shift = static_cast<double>(iteration) * transform.loopDelay;
            const double start = transform.startTime + shift;
            if(start > timeMs) break;
            out.push_back({&transform, start, start + duration, iteration});
            ++iteration;
            if(transform.loopCount == 1) break;
            if(transform.loopDelay <= 0.0) {
                if(transform.loopCount == -1) break;
                // A zero-duration finite loop has coincident iterations, just as the source loop has no time span.
                while(iteration < transform.loopCount) {
                    out.push_back({&transform, start, start + duration, iteration});
                    ++iteration;
                }
                break;
            }
        }
    }
    std::stable_sort(out.begin(), out.end(), [](const auto& lhs, const auto& rhs) {
        if(lhs.startTime != rhs.startTime) return lhs.startTime < rhs.startTime;
        if(lhs.transform->id != rhs.transform->id) return lhs.transform->id < rhs.transform->id;
        return lhs.iteration < rhs.iteration;
    });
}

LazerDrawableState applyPrefix(const LazerDrawableState& base, const std::vector<TransformOccurrence>& occurrences,
                               std::size_t prefixLength, double timeMs) {
    LazerDrawableState state = base;
    for(std::size_t i = 0; i < prefixLength; ++i) {
        const auto& occurrence = occurrences[i];
        if(timeMs < occurrence.startTime) continue;
        const auto startValueIt = occurrence.transform->startValuesByIteration.find(occurrence.iteration);
        if(startValueIt == occurrence.transform->startValuesByIteration.end()) continue;

        const auto& startValue = startValueIt->second;
        auto endValue = occurrence.transform->endValue;
        if(occurrence.transform->positionOffset) {
            endValue = add(std::get<LazerVector2>(startValue), std::get<LazerVector2>(endValue));
        }

        // TransformCustom.cs:176-181 applies the end value at/after EndTime and otherwise delegates
        // interpolation to Interpolation.cs:335-350, whose double formula is start + t * (end - start).
        LazerTransformValue value = endValue;
        if(timeMs < occurrence.endTime) {
            const double duration = occurrence.endTime - occurrence.startTime;
            if(timeMs == occurrence.startTime || duration == 0.0) {
                value = startValue;
            } else {
                const double progress = (timeMs - occurrence.startTime) / duration;
                value = interpolateValue(startValue, endValue, applyLazerEasing(occurrence.transform->easing, progress));
            }
        }
        writeMember(state, occurrence.transform->targetMember, value);
    }
    return state;
}

LazerDrawableState evaluateOccurrences(const LazerDrawableState& base,
                                      const std::vector<TransformOccurrence>& occurrences, double timeMs) {
    for(std::size_t i = 0; i < occurrences.size(); ++i) {
        const auto& occurrence = occurrences[i];
        if(timeMs < occurrence.startTime) break;
        if(occurrence.transform->startValuesByIteration.contains(occurrence.iteration)) continue;

        // ReadIntoStartValue happens at activation, after older transforms touching the same group have
        // been evaluated at this transform's StartTime (TargetGroupingTransformTracker.cs:118-161).
        const auto startState = applyPrefix(base, occurrences, i, occurrence.startTime);
        occurrence.transform->startValuesByIteration[occurrence.iteration] =
            readMember(startState, occurrence.transform->targetMember);
    }
    return applyPrefix(base, occurrences, occurrences.size(), timeMs);
}
}  // namespace

LazerTransformSequence::LazerTransformSequence(LazerTransformable& target)
    : m_target(&target), m_startTime(target.Clock()), m_currentTime(m_startTime), m_endTime(m_startTime) {}

LazerTransformSequence& LazerTransformSequence::append(LazerTargetMember member, LazerTransformValue endValue,
                                                        double durationMs, LazerEasing easing, bool positionOffset) {
    if(m_infiniteLoop || !std::isfinite(durationMs) || durationMs < 0.0) return *this;
    m_transformIds.push_back(m_target->addTransform(member, std::move(endValue), m_currentTime, durationMs, easing,
                                                     positionOffset));
    m_endTime = std::max(m_endTime, m_currentTime + durationMs);
    return *this;
}

LazerTransformSequence& LazerTransformSequence::Delay(double delayMs) {
    if(m_infiniteLoop || !std::isfinite(delayMs) || delayMs < 0.0) return *this;
    m_currentTime += delayMs;
    return *this;
}

LazerTransformSequence& LazerTransformSequence::Then(double delayMs) {
    if(m_infiniteLoop) return *this;
    m_currentTime = m_endTime;
    return Delay(delayMs);
}

LazerTransformSequence& LazerTransformSequence::Loop(double pauseMs) {
    if(!std::isfinite(pauseMs) || pauseMs < 0.0) return *this;
    const double cycleDuration = m_endTime - m_startTime + pauseMs;
    if(cycleDuration <= 0.0) return *this;
    for(const auto id : m_transformIds) {
        for(auto& transform : m_target->m_transforms) {
            if(transform.id == id) {
                transform.loopCount = -1;
                transform.loopDelay = cycleDuration;
                transform.startValuesByIteration.clear();
            }
        }
    }
    m_infiniteLoop = true;
    return *this;
}

LazerTransformSequence& LazerTransformSequence::Loop(double pauseMs, int iterations) {
    if(iterations < 1 || !std::isfinite(pauseMs) || pauseMs < 0.0) return *this;
    const double cycleDuration = m_endTime - m_startTime + pauseMs;
    for(const auto id : m_transformIds) {
        for(auto& transform : m_target->m_transforms) {
            if(transform.id == id) {
                transform.loopCount = iterations;
                transform.loopDelay = cycleDuration;
                transform.startValuesByIteration.clear();
            }
        }
    }
    return *this;
}

LazerTransformSequence& LazerTransformSequence::FadeTo(double alpha, double durationMs, LazerEasing easing) {
    return append(LazerTargetMember::Alpha, alpha, durationMs, easing);
}
LazerTransformSequence& LazerTransformSequence::FadeIn(double durationMs, LazerEasing easing) {
    return FadeTo(1.0, durationMs, easing);
}
LazerTransformSequence& LazerTransformSequence::FadeOut(double durationMs, LazerEasing easing) {
    return FadeTo(0.0, durationMs, easing);
}
LazerTransformSequence& LazerTransformSequence::MoveTo(LazerVector2 position, double durationMs, LazerEasing easing) {
    return append(LazerTargetMember::Position, position, durationMs, easing);
}
LazerTransformSequence& LazerTransformSequence::MoveToX(double x, double durationMs, LazerEasing easing) {
    return append(LazerTargetMember::X, x, durationMs, easing);
}
LazerTransformSequence& LazerTransformSequence::MoveToY(double y, double durationMs, LazerEasing easing) {
    return append(LazerTargetMember::Y, y, durationMs, easing);
}
LazerTransformSequence& LazerTransformSequence::MoveToOffset(LazerVector2 offset, double durationMs, LazerEasing easing) {
    return append(LazerTargetMember::Position, offset, durationMs, easing, true);
}
LazerTransformSequence& LazerTransformSequence::ScaleTo(double scale, double durationMs, LazerEasing easing) {
    return ScaleTo(LazerVector2{scale, scale}, durationMs, easing);
}
LazerTransformSequence& LazerTransformSequence::ScaleTo(LazerVector2 scale, double durationMs, LazerEasing easing) {
    return append(LazerTargetMember::Scale, scale, durationMs, easing);
}
LazerTransformSequence& LazerTransformSequence::ResizeTo(double size, double durationMs, LazerEasing easing) {
    return ResizeTo(LazerVector2{size, size}, durationMs, easing);
}
LazerTransformSequence& LazerTransformSequence::ResizeTo(LazerVector2 size, double durationMs, LazerEasing easing) {
    return append(LazerTargetMember::Size, size, durationMs, easing);
}
LazerTransformSequence& LazerTransformSequence::ResizeWidthTo(double width, double durationMs, LazerEasing easing) {
    return append(LazerTargetMember::Width, width, durationMs, easing);
}
LazerTransformSequence& LazerTransformSequence::ResizeHeightTo(double height, double durationMs, LazerEasing easing) {
    return append(LazerTargetMember::Height, height, durationMs, easing);
}
LazerTransformSequence& LazerTransformSequence::RotateTo(double rotation, double durationMs, LazerEasing easing) {
    return append(LazerTargetMember::Rotation, rotation, durationMs, easing);
}
LazerTransformSequence& LazerTransformSequence::FadeColour(LazerColour colour, double durationMs, LazerEasing easing) {
    return append(LazerTargetMember::Colour, colour, durationMs, easing);
}

LazerTransformable::LazerTransformable(LazerDrawableState initialState) : m_initialState(initialState) {}

void LazerTransformable::SetClock(double timeMs) {
    if(!std::isfinite(timeMs)) return;
    m_clock = timeMs;
}

void LazerTransformable::Advance(double deltaMs) {
    if(!std::isfinite(deltaMs)) return;
    SetClock(m_clock + deltaMs);
}

LazerDrawableState LazerTransformable::sampleAt(double timeMs, bool skipLooping) const {
    std::vector<TransformOccurrence> occurrences;
    collectOccurrences(m_transforms, timeMs, occurrences, skipLooping);
    return evaluateOccurrences(m_initialState, occurrences, timeMs);
}

LazerDrawableState LazerTransformable::Sample() const { return sampleAt(m_clock); }

void LazerTransformable::ClearTransforms() {
    m_initialState = Sample();
    m_transforms.clear();
}

void LazerTransformable::FinishTransforms() {
    double finishTime = m_clock;
    for(const auto& transform : m_transforms) {
        if(!isLoopingAt(transform, m_clock)) finishTime = std::max(finishTime, finalEndTime(transform));
    }
    m_initialState = sampleAt(finishTime, true);
    m_transforms.erase(std::remove_if(m_transforms.begin(), m_transforms.end(), [this](const auto& transform) {
                           return !isLoopingAt(transform, m_clock);
                       }),
                       m_transforms.end());
    for(auto& transform : m_transforms) transform.startValuesByIteration.clear();
}

std::uint64_t LazerTransformable::addTransform(LazerTargetMember member, LazerTransformValue endValue,
                                               double startTime, double durationMs, LazerEasing easing,
                                               bool positionOffset) {
    if(!std::isfinite(startTime) || !std::isfinite(durationMs) || durationMs < 0.0) return 0;
    const std::uint64_t id = m_nextTransformId++;
    for(auto& transform : m_transforms) {
        for(auto cached = transform.startValuesByIteration.begin(); cached != transform.startValuesByIteration.end();) {
            const double occurrenceStart = transform.startTime + static_cast<double>(cached->first) * transform.loopDelay;
            if(occurrenceStart >= startTime) {
                cached = transform.startValuesByIteration.erase(cached);
            } else {
                ++cached;
            }
        }
    }
    m_transforms.push_back({member, startTime, startTime + durationMs, std::move(endValue), easing, id, 1, 0.0,
                            positionOffset, {}});

    // TargetGroupingTransformTracker.cs:242-251 removes only later transforms with the same TargetMember.
    const auto added = m_transforms.back();
    m_transforms.erase(std::remove_if(m_transforms.begin(), m_transforms.end(), [&added](const auto& transform) {
                           if(transform.id == added.id || transform.targetMember != added.targetMember) return false;
                           return transform.startTime > added.startTime ||
                                  (transform.startTime == added.startTime && transform.id > added.id);
                       }),
                       m_transforms.end());
    return id;
}

#define LAZER_FORWARD_TRANSFORM(name, args, callArgs) \
    LazerTransformSequence LazerTransformable::name args { \
        LazerTransformSequence sequence(*this); \
        sequence.name callArgs; \
        return sequence; \
    }

LAZER_FORWARD_TRANSFORM(FadeTo, (double alpha, double durationMs, LazerEasing easing), (alpha, durationMs, easing))
LAZER_FORWARD_TRANSFORM(FadeIn, (double durationMs, LazerEasing easing), (durationMs, easing))
LAZER_FORWARD_TRANSFORM(FadeOut, (double durationMs, LazerEasing easing), (durationMs, easing))
LAZER_FORWARD_TRANSFORM(MoveTo, (LazerVector2 position, double durationMs, LazerEasing easing), (position, durationMs, easing))
LAZER_FORWARD_TRANSFORM(MoveToX, (double x, double durationMs, LazerEasing easing), (x, durationMs, easing))
LAZER_FORWARD_TRANSFORM(MoveToY, (double y, double durationMs, LazerEasing easing), (y, durationMs, easing))
LAZER_FORWARD_TRANSFORM(MoveToOffset, (LazerVector2 offset, double durationMs, LazerEasing easing), (offset, durationMs, easing))
LAZER_FORWARD_TRANSFORM(ScaleTo, (double scale, double durationMs, LazerEasing easing), (scale, durationMs, easing))
LAZER_FORWARD_TRANSFORM(ScaleTo, (LazerVector2 scale, double durationMs, LazerEasing easing), (scale, durationMs, easing))
LAZER_FORWARD_TRANSFORM(ResizeTo, (double size, double durationMs, LazerEasing easing), (size, durationMs, easing))
LAZER_FORWARD_TRANSFORM(ResizeTo, (LazerVector2 size, double durationMs, LazerEasing easing), (size, durationMs, easing))
LAZER_FORWARD_TRANSFORM(ResizeWidthTo, (double width, double durationMs, LazerEasing easing), (width, durationMs, easing))
LAZER_FORWARD_TRANSFORM(ResizeHeightTo, (double height, double durationMs, LazerEasing easing), (height, durationMs, easing))
LAZER_FORWARD_TRANSFORM(RotateTo, (double rotation, double durationMs, LazerEasing easing), (rotation, durationMs, easing))
LAZER_FORWARD_TRANSFORM(FadeColour, (LazerColour colour, double durationMs, LazerEasing easing), (colour, durationMs, easing))

#undef LAZER_FORWARD_TRANSFORM

}  // namespace Lazer::UI
