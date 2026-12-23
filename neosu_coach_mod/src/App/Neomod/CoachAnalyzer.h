#pragma once
#include "BeatmapPrimitives.h"
#include "Vectors.h"
#include "types.h"

#include <array>
#include <optional>
#include <string>
#include <utility>
#include <vector>

class DatabaseBeatmap;
struct FinishedScore;

enum class CoachStatus : u8 {
    GREEN,
    YELLOW,
    RED,
};

struct CoachLiveSnapshot {
    f32 k1SharePct{50.f};
    f32 k2SharePct{50.f};
    f32 medianHoldK1Ms{0.f};
    f32 medianHoldK2Ms{0.f};
    f32 overlapPct{0.f};
    f32 mashPct{0.f};
    f32 ur{0.f};
    CoachStatus status{CoachStatus::GREEN};
};

// Lock-free, zero-allocation live telemetry tracker safe to call from BeatmapInterface::onKey().
struct CoachLiveTelemetry {
    std::array<f32, 32> holdK1Ms{};
    std::array<f32, 32> holdK2Ms{};
    u8 holdK1Head{0};
    u8 holdK1Count{0};
    u8 holdK2Head{0};
    u8 holdK2Count{0};

    u64 k1DownNS{0};
    u64 k2DownNS{0};
    u64 lastK1PressNS{0};
    u64 lastK2PressNS{0};
    u64 lastK1UpNS{0};
    u64 lastK2UpNS{0};

    u32 taps{0};
    u32 overlapTaps{0};
    u32 mashTaps{0};
    u32 bounceCount{0};

    bool k1Down{false};
    bool k2Down{false};

    void reset() noexcept;
    void onKey(u8 keyFlag, bool down, u64 timestampNS) noexcept;
    [[nodiscard]] CoachLiveSnapshot snapshot(u32 k1Count, u32 k2Count, f32 ur) const noexcept;
};


struct CoachChokeSpot {
    u32 startMS{0};
    u32 endMS{0};
    u32 seekMS{0};
    u32 missCount{0};
};

struct CoachKiaiSection {
    u32 startMS{0};
    u32 endMS{0};
    std::string label;
};

struct CoachReport {
    bool valid{false};
    bool hasReplayData{false};

    // Timing & unstable rate (real-time ms, rate-adjusted)
    f32 urOverall{0.f};
    f32 urJump{0.f};
    f32 urStream{0.f};
    u32 jumpSampleCount{0};
    u32 streamSampleCount{0};
    u32 timingSampleCount{0};
    f32 meanErrorMs{0.f};
    f32 meanOffsetMs{0.f};
    f32 meanDwellMs{0.f};
    f32 k1MeanErrMs{0.f};
    f32 k2MeanErrMs{0.f};
    u32 k1HitCount{0};
    u32 k2HitCount{0};
    f32 fingerBalanceGapMs{0.f};

    // Finger mechanics
    f32 medianHoldK1Ms{0.f};
    f32 medianHoldK2Ms{0.f};
    u32 k1HoldSampleCount{0};
    u32 k2HoldSampleCount{0};
    f32 k1SharePct{50.f};
    f32 k2SharePct{50.f};
    f32 keyOverlapPct{0.f};
    f32 doubleTapMashPct{0.f};
    u32 switchBounceCount{0};
    f32 switchBouncePct{0.f};
    f32 mapEffectiveBpm{0.f};   // Dominant effective BPM of the map (already scaled by clockRate / DT / HT)
    f32 jumpTapBpm{0.f};        // Measured player tapping BPM on 1/2-beat jumps (0 if < 6 samples)
    f32 burstTapBpm{0.f};       // Measured player tapping BPM on 1/4-beat bursts/streams (0 if < 6 samples)

    // Miss breakdown
    u32 totalMisses{0};
    u32 leftEarlyCount{0};    // AFTER_LEAVING
    u32 tappedEarlyCount{0};  // BEFORE_ARRIVAL
    u32 missedAimCount{0};    // TRUE_AIM
    u32 noTapCount{0};        // NO_TAP
    f32 cursorOnCircleMissPct{0.f};

    // Choke cluster detection (top 3 non-overlapping 10-25s high-density miss clusters)
    std::vector<CoachChokeSpot> chokeSpots;
    bool hasWorstChoke{false};
    u32 chokeStartMS{0};
    u32 chokeEndMS{0};
    u32 chokeMissCount{0};
    u32 chokeSeekMS{0};

    // Kiai intervals extracted from the beatmap timing points.
    std::vector<CoachKiaiSection> kiaiSections;

    // Plain-English coaching summary (no technical enums)
    std::string whyMissedHeadline;
    std::string nextActionHeadline;
    CoachStatus overallStatus{CoachStatus::GREEN};
};

enum class CoachMissKind : u8 {
    LEFT_EARLY,
    TAPPED_EARLY,
    MISSED_AIM,
    NO_TAP,
};

struct CoachMissDetail {
    i32 objectIndex{0};
    i32 clickTimeMS{0};
    vec2 circlePos{0.f, 0.f};
    f32 circleRadius{32.f};
    CoachMissKind kind{CoachMissKind::MISSED_AIM};
    bool hasNearestTap{false};
    i32 nearestTapMS{0};
    i32 tapOffsetMS{0};
    i32 nearestTapFinger{0};
    vec2 nearestTapPos{0.f, 0.f};
    bool hasCursorWindow{false};
    i32 cursorEnterMS{0};
    i32 cursorExitMS{0};
    std::string shortReason;
};

namespace CoachAnalyzer {
[[nodiscard]] std::vector<CoachKiaiSection> extractKiaiSections(
    const neomod::Primitives::TimingPoints &timingPoints, u32 mapLengthMS, u32 mergeGapMS = 500,
    u32 minDurationMS = 1000);
[[nodiscard]] std::optional<size_t> pickLongestKiaiSection(const std::vector<CoachKiaiSection> &sections);
[[nodiscard]] std::pair<u32, u32> normalizeSmartSliceRange(u32 startMS, u32 endMS, u32 mapLengthMS,
                                                           u32 minDurationMS = 2000);
[[nodiscard]] std::pair<u32, u32> sliceWindowForMiss(u32 missMS, u32 currentStartMS, u32 currentEndMS,
                                                     u32 mapLengthMS, u32 minDurationMS = 2000,
                                                     u32 leadInMS = 3000, u32 defaultWindowMS = 20000);
[[nodiscard]] std::array<f32, 3> sliceSpeedPresetsForClockRate(f32 clockRate);
[[nodiscard]] CoachReport analyzeReplay(const FinishedScore &score, const DatabaseBeatmap *map);
[[nodiscard]] CoachReport analyzeReplayDetailed(const FinishedScore &score, const DatabaseBeatmap *map,
                                                std::vector<CoachMissDetail> *outMisses = nullptr);
void getBoundKeyLabels(std::string &outK1, std::string &outK2);
}
