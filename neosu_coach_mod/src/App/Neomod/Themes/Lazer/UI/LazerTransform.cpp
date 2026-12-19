// Ported from ppy/osu-framework (Copyright (c) ppy Pty Ltd, MIT licence).
// Copyright (c) 2026, WH, All rights reserved.
#include "LazerTransform.h"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <type_traits>
#include <utility>

namespace Lazer::UI {
namespace {

constexpr const char* kPositionGrouping = "Position";
constexpr const char* kSizeGrouping = "Size";

LazerTargetMember memberForName(const std::string& member) {
    if(member == "Alpha") return LazerTargetMember::Alpha;
    if(member == "Position") return LazerTargetMember::Position;
    if(member == "X") return LazerTargetMember::X;
    if(member == "Y") return LazerTargetMember::Y;
    if(member == "Scale") return LazerTargetMember::Scale;
    if(member == "Size") return LazerTargetMember::Size;
    if(member == "Width") return LazerTargetMember::Width;
    if(member == "Height") return LazerTargetMember::Height;
    if(member == "Rotation") return LazerTargetMember::Rotation;
    if(member == "Colour") return LazerTargetMember::Colour;
    return LazerTargetMember::Custom;
}

std::string defaultGrouping(const std::string& member) {
    if(member == "Position" || member == "X" || member == "Y") return kPositionGrouping;
    if(member == "Size" || member == "Width" || member == "Height") return kSizeGrouping;
    return member;
}

bool sameTarget(const LazerTransform& lhs, const LazerTransform& rhs) {
    return lhs.targetGrouping == rhs.targetGrouping && lhs.targetMemberName == rhs.targetMemberName;
}

LazerTransformValue zeroValueLike(const LazerTransformValue& value) {
    return std::visit(
        []<typename T>(const T&) -> LazerTransformValue {
            if constexpr(std::is_same_v<T, double>) {
                return 0.0;
            } else if constexpr(std::is_same_v<T, LazerVector2>) {
                return LazerVector2{};
            } else {
                return LazerColour{0.0, 0.0, 0.0, 0.0};
            }
        },
        value);
}

LazerVector2 add(LazerVector2 lhs, LazerVector2 rhs) {
    return {lhs.x + rhs.x, lhs.y + rhs.y};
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

void invoke(std::vector<std::function<void()>>& callbacks,
            std::vector<std::function<void()>>& pendingCallbacks) {
    for(auto& callback : callbacks) pendingCallbacks.push_back(std::move(callback));
    callbacks.clear();
}

}  // namespace

LazerTransformScope::LazerTransformScope(LazerTransformable& target, double newDelay)
    : m_target(&target), m_previousDelay(target.m_transformDelay), m_scopeDelay(newDelay) {
    target.m_transformDelay = newDelay;
}

LazerTransformScope::LazerTransformScope(LazerTransformScope&& other) noexcept
    : m_target(std::exchange(other.m_target, nullptr)),
      m_previousDelay(other.m_previousDelay),
      m_scopeDelay(other.m_scopeDelay) {}

LazerTransformScope& LazerTransformScope::operator=(LazerTransformScope&& other) noexcept {
    if(this == &other) return *this;
    if(m_target) m_target->restoreTransformDelay(m_previousDelay);
    m_target = std::exchange(other.m_target, nullptr);
    m_previousDelay = other.m_previousDelay;
    m_scopeDelay = other.m_scopeDelay;
    return *this;
}

LazerTransformScope::~LazerTransformScope() {
    if(m_target) {
        // Like osu-framework's disposable sequence scope, always restore the offset on scope exit.
        m_target->restoreTransformDelay(m_previousDelay);
    }
}

LazerTransformSequence::LazerTransformSequence(LazerTransformable& target)
    : m_target(&target),
      m_sequence(std::make_shared<LazerTransformSequenceState>()),
      m_startTime(target.TransformStartTime()),
      m_currentTime(m_startTime),
      m_endTime(m_startTime) {
    m_sequence->id = target.createSequenceId();
}

LazerTransformSequence& LazerTransformSequence::append(LazerTargetMember member, const std::string& memberName,
                                                        const std::string& grouping,
                                                        LazerTransformValue endValue, double durationMs,
                                                        LazerEasing easing, bool positionOffset) {
    if(m_infiniteLoop || !std::isfinite(durationMs) || durationMs < 0.0) return *this;
    const auto targetGrouping = grouping.empty() ? defaultGrouping(memberName) : grouping;
    m_target->addTransform(member, memberName, targetGrouping, std::move(endValue), m_currentTime,
                           durationMs, easing, positionOffset, m_sequence);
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
    for(auto& transform : m_target->m_transforms) {
        if(transform.sequenceId != m_sequence->id) continue;
        transform.loopCount = -1;
        transform.loopDelay = cycleDuration;
    }
    m_infiniteLoop = true;
    return *this;
}

LazerTransformSequence& LazerTransformSequence::Loop(double pauseMs, int iterations) {
    if(iterations < 1 || !std::isfinite(pauseMs) || pauseMs < 0.0) return *this;
    const double cycleDuration = m_endTime - m_startTime + pauseMs;
    for(auto& transform : m_target->m_transforms) {
        if(transform.sequenceId != m_sequence->id) continue;
        transform.loopCount = iterations;
        transform.loopDelay = cycleDuration;
    }
    return *this;
}

LazerTransformSequence& LazerTransformSequence::FadeTo(double alpha, double durationMs, LazerEasing easing) {
    return append(LazerTargetMember::Alpha, "Alpha", "Alpha", alpha, durationMs, easing);
}
LazerTransformSequence& LazerTransformSequence::FadeIn(double durationMs, LazerEasing easing) {
    return FadeTo(1.0, durationMs, easing);
}
LazerTransformSequence& LazerTransformSequence::FadeOut(double durationMs, LazerEasing easing) {
    return FadeTo(0.0, durationMs, easing);
}
LazerTransformSequence& LazerTransformSequence::MoveTo(LazerVector2 position, double durationMs,
                                                         LazerEasing easing) {
    return append(LazerTargetMember::Position, "Position", kPositionGrouping, position, durationMs, easing);
}
LazerTransformSequence& LazerTransformSequence::MoveToX(double x, double durationMs, LazerEasing easing) {
    return append(LazerTargetMember::X, "X", kPositionGrouping, x, durationMs, easing);
}
LazerTransformSequence& LazerTransformSequence::MoveToY(double y, double durationMs, LazerEasing easing) {
    return append(LazerTargetMember::Y, "Y", kPositionGrouping, y, durationMs, easing);
}
LazerTransformSequence& LazerTransformSequence::MoveToOffset(LazerVector2 offset, double durationMs,
                                                              LazerEasing easing) {
    return append(LazerTargetMember::Position, "Position", kPositionGrouping, offset, durationMs, easing, true);
}
LazerTransformSequence& LazerTransformSequence::ScaleTo(double scale, double durationMs, LazerEasing easing) {
    return ScaleTo(LazerVector2{scale, scale}, durationMs, easing);
}
LazerTransformSequence& LazerTransformSequence::ScaleTo(LazerVector2 scale, double durationMs,
                                                         LazerEasing easing) {
    return append(LazerTargetMember::Scale, "Scale", "Scale", scale, durationMs, easing);
}
LazerTransformSequence& LazerTransformSequence::ResizeTo(double size, double durationMs, LazerEasing easing) {
    return ResizeTo(LazerVector2{size, size}, durationMs, easing);
}
LazerTransformSequence& LazerTransformSequence::ResizeTo(LazerVector2 size, double durationMs,
                                                          LazerEasing easing) {
    return append(LazerTargetMember::Size, "Size", kSizeGrouping, size, durationMs, easing);
}
LazerTransformSequence& LazerTransformSequence::ResizeWidthTo(double width, double durationMs,
                                                               LazerEasing easing) {
    return append(LazerTargetMember::Width, "Width", kSizeGrouping, width, durationMs, easing);
}
LazerTransformSequence& LazerTransformSequence::ResizeHeightTo(double height, double durationMs,
                                                                LazerEasing easing) {
    return append(LazerTargetMember::Height, "Height", kSizeGrouping, height, durationMs, easing);
}
LazerTransformSequence& LazerTransformSequence::RotateTo(double rotation, double durationMs,
                                                          LazerEasing easing) {
    return append(LazerTargetMember::Rotation, "Rotation", "Rotation", rotation, durationMs, easing);
}
LazerTransformSequence& LazerTransformSequence::FadeColour(LazerColour colour, double durationMs,
                                                             LazerEasing easing) {
    return append(LazerTargetMember::Colour, "Colour", "Colour", colour, durationMs, easing);
}

LazerTransformSequence& LazerTransformSequence::TransformTo(const std::string& member, LazerTransformValue value,
                                                             double durationMs, LazerEasing easing,
                                                             const std::string& grouping) {
    const auto targetGrouping = grouping.empty() ? defaultGrouping(member) : grouping;
    return append(memberForName(member), member, targetGrouping, std::move(value), durationMs, easing);
}
LazerTransformSequence& LazerTransformSequence::TransformTo(const std::string& member, double value,
                                                             double durationMs, LazerEasing easing,
                                                             const std::string& grouping) {
    return TransformTo(member, LazerTransformValue{value}, durationMs, easing, grouping);
}
LazerTransformSequence& LazerTransformSequence::TransformTo(const std::string& member, LazerVector2 value,
                                                             double durationMs, LazerEasing easing,
                                                             const std::string& grouping) {
    return TransformTo(member, LazerTransformValue{value}, durationMs, easing, grouping);
}
LazerTransformSequence& LazerTransformSequence::TransformTo(const std::string& member, LazerColour value,
                                                             double durationMs, LazerEasing easing,
                                                             const std::string& grouping) {
    return TransformTo(member, LazerTransformValue{value}, durationMs, easing, grouping);
}
LazerTransformSequence& LazerTransformSequence::TransformBindableTo(const std::string& member,
                                                                     LazerTransformValue value,
                                                                     double durationMs, LazerEasing easing,
                                                                     const std::string& grouping) {
    return TransformTo(member, std::move(value), durationMs, easing, grouping);
}

LazerTransformSequence& LazerTransformSequence::OnComplete(std::function<void()> callback) {
    if(!callback) return *this;
    if(m_sequence->result == LazerTransformSequenceState::Result::Completed) {
        callback();
    } else if(m_sequence->result == LazerTransformSequenceState::Result::Pending) {
        m_sequence->onComplete.push_back(std::move(callback));
    }
    return *this;
}

LazerTransformSequence& LazerTransformSequence::OnAbort(std::function<void()> callback) {
    if(!callback) return *this;
    if(m_sequence->result == LazerTransformSequenceState::Result::Aborted) {
        callback();
    } else if(m_sequence->result == LazerTransformSequenceState::Result::Pending) {
        m_sequence->onAbort.push_back(std::move(callback));
    }
    return *this;
}

LazerTransformSequence& LazerTransformSequence::Finally(std::function<void()> callback) {
    if(!callback) return *this;
    if(m_sequence->result != LazerTransformSequenceState::Result::Pending) {
        callback();
    } else {
        m_sequence->finally.push_back(std::move(callback));
    }
    return *this;
}

LazerTransformable::LazerTransformable(LazerDrawableState initialState) : m_state(initialState) {}

void LazerTransformable::SetClock(double timeMs) {
    UpdateTransforms(timeMs);
}

void LazerTransformable::Advance(double deltaMs) {
    if(!std::isfinite(deltaMs) || deltaMs < 0.0) return;
    UpdateTransforms(m_clock + deltaMs);
}

LazerTransformValue LazerTransformable::Value(const std::string& member) const {
    if(member == "Alpha") return m_state.alpha;
    if(member == "Position") return m_state.position;
    if(member == "X") return m_state.position.x;
    if(member == "Y") return m_state.position.y;
    if(member == "Scale") return m_state.scale;
    if(member == "Size") return m_state.size;
    if(member == "Width") return m_state.size.x;
    if(member == "Height") return m_state.size.y;
    if(member == "Rotation") return m_state.rotation;
    if(member == "Colour") return m_state.colour;
    const auto it = m_customValues.find(member);
    if(it == m_customValues.end()) return 0.0;
    return it->second;
}

void LazerTransformable::writeValue(const std::string& member, const LazerTransformValue& value) {
    if(member == "Alpha") {
        if(const auto* v = std::get_if<double>(&value)) m_state.alpha = *v;
    } else if(member == "Position") {
        if(const auto* v = std::get_if<LazerVector2>(&value)) m_state.position = *v;
    } else if(member == "X") {
        if(const auto* v = std::get_if<double>(&value)) m_state.position.x = *v;
    } else if(member == "Y") {
        if(const auto* v = std::get_if<double>(&value)) m_state.position.y = *v;
    } else if(member == "Scale") {
        if(const auto* v = std::get_if<LazerVector2>(&value)) m_state.scale = *v;
    } else if(member == "Size") {
        if(const auto* v = std::get_if<LazerVector2>(&value)) m_state.size = *v;
    } else if(member == "Width") {
        if(const auto* v = std::get_if<double>(&value)) m_state.size.x = *v;
    } else if(member == "Height") {
        if(const auto* v = std::get_if<double>(&value)) m_state.size.y = *v;
    } else if(member == "Rotation") {
        if(const auto* v = std::get_if<double>(&value)) m_state.rotation = *v;
    } else if(member == "Colour") {
        if(const auto* v = std::get_if<LazerColour>(&value)) m_state.colour = *v;
    } else {
        m_customValues[member] = value;
    }
}

void LazerTransformable::SetValue(const std::string& member, LazerTransformValue value) {
    writeValue(member, value);
}

void LazerTransformable::AddDelay(double delayMs) {
    if(std::isfinite(delayMs)) m_transformDelay += delayMs;
}

LazerTransformSequence LazerTransformable::Delay(double delayMs) {
    LazerTransformSequence sequence(*this);
    sequence.Delay(delayMs);
    return sequence;
}

LazerTransformScope LazerTransformable::BeginDelayedSequence(double delayMs) {
    if(!std::isfinite(delayMs)) delayMs = 0.0;
    return LazerTransformScope(*this, m_transformDelay + delayMs);
}

LazerTransformScope LazerTransformable::BeginAbsoluteSequence(double startTimeMs) {
    if(!std::isfinite(startTimeMs)) startTimeMs = TransformStartTime();
    return LazerTransformScope(*this, startTimeMs - m_clock);
}

void LazerTransformable::Expire() {
    double latest = m_clock;
    for(const auto& transform : m_transforms) {
        if(transform.loopCount == -1) {
            latest = std::numeric_limits<double>::max();
            break;
        }
        const double finalEnd = transform.endTime +
                                static_cast<double>(std::max(0, transform.loopCount - 1)) * transform.loopDelay;
        latest = std::max(latest, finalEnd);
    }
    m_lifetimeEnd = latest;
}

void LazerTransformable::ClearTransforms() {
    for(const auto& transform : m_transforms) abortSequence(transform.sequence);
    m_transforms.clear();
    flushCallbacks();
}

void LazerTransformable::FinishTransforms() {
    std::vector<LazerTransform> toFinish;
    std::vector<LazerTransform> keep;
    toFinish.reserve(m_transforms.size());
    keep.reserve(m_transforms.size());
    for(auto& transform : m_transforms) {
        if(transform.loopCount == -1) {
            keep.push_back(std::move(transform));
        } else {
            toFinish.push_back(std::move(transform));
        }
    }
    m_transforms = std::move(keep);

    for(auto& transform : toFinish) {
        int remaining = transform.loopCount;
        if(remaining < 1) remaining = 1;
        for(int iteration = 0; iteration < remaining; ++iteration) {
            if(!transform.hasStartValue) {
                transform.startValue = Value(transform.targetMemberName);
                transform.hasStartValue = true;
            }
            applyTransform(transform, transform.endTime);
            if(iteration + 1 == remaining) {
                completeTransform(transform.sequence);
            } else {
                transform.hasStartValue = false;
                transform.startTime += transform.loopDelay;
                transform.endTime += transform.loopDelay;
            }
        }
    }
    flushCallbacks();
}

void LazerTransformable::applyTransform(LazerTransform& transform, double timeMs) {
    auto endValue = transform.endValue;
    if(transform.positionOffset) {
        const auto* start = std::get_if<LazerVector2>(&transform.startValue);
        const auto* end = std::get_if<LazerVector2>(&transform.endValue);
        if(start && end) endValue = add(*start, *end);
    }

    // TransformCustom.cs:176-181 applies the end at/after EndTime. Interpolation.cs:335-350 uses
    // start + t * (end - start) for doubles; DefaultEasingFunction.cs supplies the easing factor.
    LazerTransformValue value = endValue;
    if(timeMs < transform.endTime) {
        const double duration = transform.endTime - transform.startTime;
        if(duration == 0.0) {
            value = endValue;
        } else {
            const double progress = (timeMs - transform.startTime) / duration;
            value = interpolateValue(transform.startValue, endValue,
                                     applyLazerEasing(transform.easing, progress));
        }
    }
    writeValue(transform.targetMemberName, value);
}

void LazerTransformable::abortSequence(const std::shared_ptr<LazerTransformSequenceState>& sequence) {
    if(!sequence || sequence->result != LazerTransformSequenceState::Result::Pending) return;
    sequence->result = LazerTransformSequenceState::Result::Aborted;
    invoke(sequence->onAbort, m_pendingCallbacks);
    invoke(sequence->finally, m_pendingCallbacks);

    m_transforms.erase(std::remove_if(m_transforms.begin(), m_transforms.end(),
                                      [&sequence](const auto& transform) {
                                          return transform.sequenceId == sequence->id && !transform.hasStartValue;
                                      }),
                       m_transforms.end());
}

void LazerTransformable::completeTransform(const std::shared_ptr<LazerTransformSequenceState>& sequence) {
    if(!sequence || sequence->result != LazerTransformSequenceState::Result::Pending) return;
    if(sequence->pendingTransforms > 0) --sequence->pendingTransforms;
    if(sequence->pendingTransforms != 0) return;
    sequence->result = LazerTransformSequenceState::Result::Completed;
    invoke(sequence->onComplete, m_pendingCallbacks);
    invoke(sequence->finally, m_pendingCallbacks);
}

void LazerTransformable::flushCallbacks() {
    while(!m_pendingCallbacks.empty()) {
        auto callbacks = std::move(m_pendingCallbacks);
        m_pendingCallbacks.clear();
        for(auto& callback : callbacks) {
            if(callback) callback();
        }
    }
}

void LazerTransformable::UpdateTransforms(double timeMs) {
    if(!std::isfinite(timeMs) || timeMs < m_clock) return;  // Rewinding is intentionally unsupported.
    m_clock = timeMs;

    std::size_t index = 0;
    while(index < m_transforms.size()) {
        if(m_transforms[index].startTime > timeMs) break;
        const std::uint64_t transformId = m_transforms[index].id;

        if(!m_transforms[index].hasStartValue) {
            const LazerTransform activating = m_transforms[index];
            std::vector<std::uint64_t> olderIds;
            for(std::size_t prior = 0; prior < index; ++prior) {
                if(sameTarget(m_transforms[prior], activating)) olderIds.push_back(m_transforms[prior].id);
            }

            std::vector<std::shared_ptr<LazerTransformSequenceState>> abortedSequences;
            for(const auto oldId : olderIds) {
                const auto old = std::find_if(m_transforms.begin(), m_transforms.end(),
                                              [oldId](const auto& t) { return t.id == oldId; });
                if(old == m_transforms.end()) continue;
                if(old->hasStartValue) applyTransform(*old, activating.startTime);
                auto oldSequence = old->sequence;
                m_transforms.erase(old);
                if(oldSequence && std::find(abortedSequences.begin(), abortedSequences.end(), oldSequence) ==
                                       abortedSequences.end()) {
                    abortedSequences.push_back(std::move(oldSequence));
                }
            }
            for(const auto& sequence : abortedSequences) abortSequence(sequence);

            const auto current = std::find_if(m_transforms.begin(), m_transforms.end(),
                                              [transformId](const auto& t) { return t.id == transformId; });
            if(current == m_transforms.end()) continue;
            index = static_cast<std::size_t>(std::distance(m_transforms.begin(), current));
            current->startValue = Value(current->targetMemberName);
            current->hasStartValue = true;
        }

        auto& transform = m_transforms[index];
        applyTransform(transform, timeMs);
        if(timeMs < transform.endTime) {
            ++index;
            continue;
        }

        // The tracker removes completed transforms, then reuses loop transforms with shifted times and no cached start.
        const bool repeats = transform.loopCount == -1 || transform.loopCount > 1;
        if(transform.loopCount > 0) --transform.loopCount;
        if(repeats) {
            transform.hasStartValue = false;
            transform.startTime += transform.loopDelay;
            transform.endTime += transform.loopDelay;
            LazerTransform repeated = std::move(transform);
            m_transforms.erase(m_transforms.begin() + static_cast<std::ptrdiff_t>(index));
            const auto insertion = std::upper_bound(
                m_transforms.begin(), m_transforms.end(), repeated,
                [](const auto& lhs, const auto& rhs) {
                    if(lhs.startTime != rhs.startTime) return lhs.startTime < rhs.startTime;
                    return lhs.id < rhs.id;
                });
            const auto insertedAt = static_cast<std::size_t>(std::distance(m_transforms.begin(), insertion));
            m_transforms.insert(insertion, std::move(repeated));
            index = std::min(index, insertedAt);
        } else {
            auto sequence = transform.sequence;
            m_transforms.erase(m_transforms.begin() + static_cast<std::ptrdiff_t>(index));
            completeTransform(sequence);
        }
    }
    flushCallbacks();
}

std::uint64_t LazerTransformable::addTransform(
    LazerTargetMember member, const std::string& memberName, const std::string& grouping,
    LazerTransformValue endValue, double startTime, double durationMs, LazerEasing easing, bool positionOffset,
    const std::shared_ptr<LazerTransformSequenceState>& sequence) {
    if(!std::isfinite(startTime) || !std::isfinite(durationMs) || durationMs < 0.0) return 0;
    const std::uint64_t id = m_nextTransformId++;
    LazerTransform added;
    added.targetMember = member;
    added.targetMemberName = memberName;
    added.targetGrouping = grouping;
    added.startTime = startTime;
    added.endTime = startTime + durationMs;
    added.endValue = std::move(endValue);
    added.easing = easing;
    added.id = id;
    added.sequenceId = sequence ? sequence->id : 0;
    added.loopCount = 1;
    added.positionOffset = positionOffset;
    added.sequence = sequence;
    if(member == LazerTargetMember::Custom && !m_customValues.contains(memberName)) {
        m_customValues.emplace(memberName, zeroValueLike(added.endValue));
    }

    const auto insertion = std::upper_bound(
        m_transforms.begin(), m_transforms.end(), added,
        [](const auto& lhs, const auto& rhs) {
            if(lhs.startTime != rhs.startTime) return lhs.startTime < rhs.startTime;
            return lhs.id < rhs.id;
        });
    auto inserted = m_transforms.insert(insertion, std::move(added));
    if(sequence) ++sequence->pendingTransforms;

    // AddTransform removes following transforms touching the exact same TargetGrouping/TargetMember pair.
    std::vector<std::shared_ptr<LazerTransformSequenceState>> abortedSequences;
    for(auto later = std::next(inserted); later != m_transforms.end();) {
        if(sameTarget(*inserted, *later)) {
            auto oldSequence = later->sequence;
            later = m_transforms.erase(later);
            if(oldSequence && std::find(abortedSequences.begin(), abortedSequences.end(), oldSequence) ==
                                  abortedSequences.end()) {
                abortedSequences.push_back(std::move(oldSequence));
            }
            inserted = std::find_if(m_transforms.begin(), m_transforms.end(),
                                    [id](const auto& t) { return t.id == id; });
            if(inserted == m_transforms.end()) break;
        } else {
            ++later;
        }
    }
    for(const auto& oldSequence : abortedSequences) abortSequence(oldSequence);
    if(startTime < m_clock || startTime + durationMs <= m_clock) UpdateTransforms(m_clock);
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

LazerTransformSequence LazerTransformable::TransformTo(const std::string& member, LazerTransformValue value,
                                                       double durationMs, LazerEasing easing,
                                                       const std::string& grouping) {
    LazerTransformSequence sequence(*this);
    sequence.TransformTo(member, std::move(value), durationMs, easing, grouping);
    return sequence;
}

LazerTransformSequence LazerTransformable::TransformBindableTo(const std::string& member,
                                                                 LazerTransformValue value,
                                                                 double durationMs, LazerEasing easing,
                                                                 const std::string& grouping) {
    return TransformTo(member, std::move(value), durationMs, easing, grouping);
}

}  // namespace Lazer::UI
