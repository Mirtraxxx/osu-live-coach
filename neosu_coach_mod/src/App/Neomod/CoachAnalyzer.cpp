#include "CoachAnalyzer.h"

#include "Algorithms.h"
#include "DatabaseBeatmap.h"
#include "Environment.h"
#include "GameplayJudge.h"
#include "HitObjects.h"
#include "OsuConVars.h"
#include "OsuKeyBinds.h"
#include "ReplayFile.h"
#include "score.h"

#include <fmt/format.h>

#include <algorithm>
#include <cmath>
#include <limits>
#include <memory>
#include <vector>

namespace {
constexpr u64 MASH_THRESHOLD_NS = 25'000'000ULL;
constexpr f64 MASH_THRESHOLD_MS = 25.0;
constexpr f32 STREAM_DT_MAX_MS = 135.f;
constexpr i32 CHOKE_WINDOW_MS = 18000;

[[nodiscard]] f32 medianFromRing(const std::array<f32, 32> &ring, u8 count) noexcept {
    if(count == 0) return 0.f;
    std::array<f32, 32> buf{};
    const u8 n = count <= 32 ? count : 32;
    for(u8 i = 0; i < n; i++) buf[i] = ring[i];
    std::sort(buf.begin(), buf.begin() + n);
    if((n % 2) == 1) return buf[n / 2];
    return 0.5f * (buf[n / 2 - 1] + buf[n / 2]);
}

[[nodiscard]] f32 medianOfVector(std::vector<f32> vals) {
    if(vals.empty()) return 0.f;
    const size_t mid = vals.size() / 2;
    std::nth_element(vals.begin(), vals.begin() + mid, vals.end());
    const f32 high = vals[mid];
    if((vals.size() % 2) == 1) return high;
    const auto lowIt = std::max_element(vals.begin(), vals.begin() + mid);
    return 0.5f * (*lowIt + high);
}

[[nodiscard]] f32 computeUR(const std::vector<f32> &realDeltasMs) {
    if(realDeltasMs.size() < 2) return 0.f;
    f64 sum = 0.0;
    for(const f32 d : realDeltasMs) sum += d;
    const f64 mean = sum / (f64)realDeltasMs.size();
    f64 sq = 0.0;
    for(const f32 d : realDeltasMs) {
        const f64 diff = (f64)d - mean;
        sq += diff * diff;
    }
    return (f32)(std::sqrt(sq / (f64)realDeltasMs.size()) * 10.0);
}

[[nodiscard]] f32 computeEffectiveMapBpm(const neomod::Primitives::TimingPoints &tps, f64 lastTimeMS,
                                         const DatabaseBeatmap *map, f32 clockRate) {
    struct BpmBucket {
        i32 roundedBpm{0};
        f64 exactBpm{0.0};
        f64 longestSegDuration{-1.0};
        f64 totalDuration{0.0};
    };
    std::vector<BpmBucket> buckets;

    bool started = false;
    i32 curRounded = 0;
    f64 curExact = 0.0;
    f64 since = 0.0;

    const auto commitSegment = [&](f64 until) {
        if(!started || curExact <= 0.0) return;
        const f64 dur = Mc::max(Mc::min(until, lastTimeMS) - since, 0.0);
        for(auto &b : buckets) {
            if(b.roundedBpm == curRounded) {
                b.totalDuration += dur;
                if(dur > b.longestSegDuration) {
                    b.longestSegDuration = dur;
                    b.exactBpm = curExact;
                }
                return;
            }
        }
        buckets.push_back(BpmBucket{
            .roundedBpm = curRounded,
            .exactBpm = curExact,
            .longestSegDuration = dur,
            .totalDuration = dur,
        });
    };

    for(const auto &t : tps) {
        if(!t.uninherited || !(t.msPerBeat > 0.0)) continue;
        commitSegment(t.offset);
        since = started ? t.offset : 0.0;
        started = true;
        curExact = Mc::min(60000.0 / t.msPerBeat, 9001.0);
        curRounded = (i32)std::round(curExact);
    }
    commitSegment(lastTimeMS);

    f64 dominantBpm = 0.0;
    f64 bestDuration = -1.0;
    for(const auto &b : buckets) {
        if(b.totalDuration > bestDuration || (b.totalDuration == bestDuration && b.exactBpm > dominantBpm)) {
            bestDuration = b.totalDuration;
            dominantBpm = b.exactBpm;
        }
    }

    if(dominantBpm <= 0.0 && map != nullptr && map->getMostCommonBPM() > 0) {
        dominantBpm = (f64)map->getMostCommonBPM();
    }
    return dominantBpm > 0.0 ? (f32)(dominantBpm * (f64)clockRate) : 0.f;
}

[[nodiscard]] std::string formatMMSS(u32 ms) {
    const u32 totalSec = ms / 1000;
    return fmt::format("{}:{:02d}", totalSec / 60, totalSec % 60);
}

struct ReplayTap {
    i32 mapPosMS{0};
    f64 realPosMS{0.0};
    u8 finger{0};  // 1 = K1, 2 = K2
    bool usedForHit{false};
};

struct ObjectOutcome {
    LiveHitResult timedHit{LiveHitResult::HIT_NULL};
    i32 timedDelta{0};
    bool hasTimed{false};
    bool missed{false};
    i32 missTimeMS{0};
};

class CoachJudgeListener final : public GameplayJudge::Listener {
   public:
    explicit CoachJudgeListener(size_t reserveCount) { this->outcomes.reserve(reserveCount); }

    void onHitResult(i32 object, LiveHitResult hit, i32 delta, bool timed) override {
        if(object < 0) return;
        const size_t idx = (size_t)object;
        if(idx >= this->outcomes.size()) this->outcomes.resize(idx + 1);
        auto &o = this->outcomes[idx];
        if(timed && !o.hasTimed) {
            o.timedHit = hit;
            o.timedDelta = delta;
            o.hasTimed = true;
        }
        if(hit == LiveHitResult::HIT_MISS) {
            o.missed = true;
            o.missTimeMS = delta;
        }
    }

    std::vector<ObjectOutcome> outcomes;
};

struct SegmentHitInfo {
    bool touched{false};
    f32 enterTimeMS{0.f};
    f32 leaveTimeMS{0.f};
};

[[nodiscard]] vec2 sampleCursorAt(const std::vector<Replay::Frame> &frames, f32 timeMS) {
    if(frames.empty()) return vec2{0.f};
    if(timeMS <= (f32)frames.front().cur_music_pos) return vec2{frames.front().x, frames.front().y};
    if(timeMS >= (f32)frames.back().cur_music_pos) return vec2{frames.back().x, frames.back().y};

    const auto it = std::lower_bound(frames.begin(), frames.end(), (i32)std::floor(timeMS),
                                     [](const Replay::Frame &f, i32 t) { return f.cur_music_pos < t; });
    if(it == frames.begin()) return vec2{it->x, it->y};
    if(it == frames.end()) return vec2{frames.back().x, frames.back().y};

    const auto prev = it - 1;
    const f32 dt = (f32)(it->cur_music_pos - prev->cur_music_pos);
    if(dt <= 0.001f) return vec2{it->x, it->y};
    const f32 t = Mc::clamp((timeMS - (f32)prev->cur_music_pos) / dt, 0.f, 1.f);
    return vec2{prev->x + (it->x - prev->x) * t, prev->y + (it->y - prev->y) * t};
}

[[nodiscard]] SegmentHitInfo checkCursorCircleInWindow(const std::vector<Replay::Frame> &frames, vec2 center,
                                                       f32 radius, f32 t0, f32 t1) {
    SegmentHitInfo info;
    if(frames.empty() || t1 < t0) return info;

    auto testSubSegment = [&](f32 ta, vec2 pa, f32 tb, vec2 pb) {
        const vec2 d = pb - pa;
        const vec2 f = pa - center;
        const f32 rSq = radius * radius;
        const f32 a = d.x * d.x + d.y * d.y;
        if(a < 1e-6f) {
            if((f.x * f.x + f.y * f.y) <= rSq) {
                if(!info.touched || ta < info.enterTimeMS) info.enterTimeMS = ta;
                if(!info.touched || tb > info.leaveTimeMS) info.leaveTimeMS = tb;
                info.touched = true;
            }
            return;
        }
        const f32 b = 2.f * (f.x * d.x + f.y * d.y);
        const f32 c = (f.x * f.x + f.y * f.y) - rSq;
        const f32 disc = b * b - 4.f * a * c;
        if(disc < 0.f) return;

        const f32 sqrtDisc = std::sqrt(disc);
        const f32 raw0 = (-b - sqrtDisc) / (2.f * a);
        const f32 raw1 = (-b + sqrtDisc) / (2.f * a);
        if(raw1 < 0.f || raw0 > 1.f) return;

        const f32 s0 = Mc::clamp(raw0, 0.f, 1.f);
        const f32 s1 = Mc::clamp(raw1, 0.f, 1.f);
        const f32 enterT = ta + s0 * (tb - ta);
        const f32 leaveT = ta + s1 * (tb - ta);
        if(!info.touched || enterT < info.enterTimeMS) info.enterTimeMS = enterT;
        if(!info.touched || leaveT > info.leaveTimeMS) info.leaveTimeMS = leaveT;
        info.touched = true;
    };

    auto it = std::lower_bound(frames.begin(), frames.end(), (i32)std::floor(t0),
                               [](const Replay::Frame &f, i32 t) { return f.cur_music_pos < t; });

    f32 curT = t0;
    vec2 curP = sampleCursorAt(frames, t0);
    for(; it != frames.end(); ++it) {
        const f32 nextT = (f32)it->cur_music_pos;
        if(nextT >= t1) break;
        if(nextT > curT) {
            const vec2 nextP{it->x, it->y};
            testSubSegment(curT, curP, nextT, nextP);
            curT = nextT;
            curP = nextP;
        }
    }
    testSubSegment(curT, curP, t1, sampleCursorAt(frames, t1));
    return info;
}

[[nodiscard]] CoachStatus computeStatus(f32 overlapPct, f32 mashPct, f32 holdDiffMs, f32 balanceGapMs,
                                        f32 urJump, f32 urStream, u32 totalMisses) {
    if(overlapPct >= 25.f || mashPct >= 3.5f || totalMisses >= 10 || (urJump > 0.f && urJump >= 150.f) ||
       (urStream > 0.f && urStream >= 175.f)) {
        return CoachStatus::RED;
    }
    if(overlapPct >= 18.f || mashPct >= 2.0f || holdDiffMs >= 14.f || balanceGapMs > 2.5f || totalMisses >= 3 ||
       (urJump > 0.f && urJump >= 115.f) || (urStream > 0.f && urStream >= 140.f)) {
        return CoachStatus::YELLOW;
    }
    return CoachStatus::GREEN;
}
}  // namespace

void CoachLiveTelemetry::reset() noexcept {
    this->holdK1Ms.fill(0.f);
    this->holdK2Ms.fill(0.f);
    this->holdK1Head = 0;
    this->holdK1Count = 0;
    this->holdK2Head = 0;
    this->holdK2Count = 0;

    this->k1DownNS = 0;
    this->k2DownNS = 0;
    this->lastK1PressNS = 0;
    this->lastK2PressNS = 0;
    this->lastK1UpNS = 0;
    this->lastK2UpNS = 0;

    this->taps = 0;
    this->overlapTaps = 0;
    this->mashTaps = 0;
    this->bounceCount = 0;

    this->k1Down = false;
    this->k2Down = false;
}

void CoachLiveTelemetry::onKey(u8 keyFlag, bool down, u64 timestampNS) noexcept {
    const bool isK1 = (keyFlag & (Replay::K1 | Replay::M1)) != 0;
    const bool isK2 = (keyFlag & (Replay::K2 | Replay::M2)) != 0;

    auto handleKey = [&](bool isFirst, bool pressed) noexcept {
        bool &selfDown = isFirst ? this->k1Down : this->k2Down;
        const bool otherDown = isFirst ? this->k2Down : this->k1Down;
        u64 &selfDownNS = isFirst ? this->k1DownNS : this->k2DownNS;
        u64 &selfLastPressNS = isFirst ? this->lastK1PressNS : this->lastK2PressNS;
        const u64 otherLastPressNS = isFirst ? this->lastK2PressNS : this->lastK1PressNS;
        u64 &selfLastUpNS = isFirst ? this->lastK1UpNS : this->lastK2UpNS;
        auto &holdRing = isFirst ? this->holdK1Ms : this->holdK2Ms;
        u8 &holdHead = isFirst ? this->holdK1Head : this->holdK2Head;
        u8 &holdCount = isFirst ? this->holdK1Count : this->holdK2Count;

        if(pressed) {
            if(selfDown) return;
            this->taps++;
            if(selfLastUpNS > 0 && timestampNS >= selfLastUpNS && (timestampNS - selfLastUpNS) < MASH_THRESHOLD_NS) {
                this->bounceCount++;
            }
            if(otherDown) {
                this->overlapTaps++;
            }
            if(otherLastPressNS > 0 && timestampNS >= otherLastPressNS &&
               (timestampNS - otherLastPressNS) <= MASH_THRESHOLD_NS) {
                this->mashTaps++;
            }
            selfDown = true;
            selfDownNS = timestampNS;
            selfLastPressNS = timestampNS;
        } else {
            if(!selfDown) return;
            if(selfDownNS > 0 && timestampNS > selfDownNS) {
                const f32 holdMs = static_cast<f32>(timestampNS - selfDownNS) / 1'000'000.0f;
                if(holdMs >= 0.f && holdMs <= 5000.f) {
                    holdRing[holdHead] = holdMs;
                    holdHead = static_cast<u8>((holdHead + 1) % 32);
                    if(holdCount < 32) holdCount++;
                }
            }
            selfDown = false;
            selfLastUpNS = timestampNS;
        }
    };

    if(isK1) handleKey(true, down);
    if(isK2) handleKey(false, down);
}

CoachLiveSnapshot CoachLiveTelemetry::snapshot(u32 k1Count, u32 k2Count, f32 ur) const noexcept {
    CoachLiveSnapshot snap;
    const u32 totalKeyCounts = k1Count + k2Count;
    if(totalKeyCounts > 0) {
        snap.k1SharePct = 100.f * (f32)k1Count / (f32)totalKeyCounts;
        snap.k2SharePct = 100.f - snap.k1SharePct;
    }

    snap.medianHoldK1Ms = medianFromRing(this->holdK1Ms, this->holdK1Count);
    snap.medianHoldK2Ms = medianFromRing(this->holdK2Ms, this->holdK2Count);

    if(this->taps > 0) {
        snap.overlapPct = 100.f * (f32)this->overlapTaps / (f32)this->taps;
        snap.mashPct = 100.f * (f32)this->mashTaps / (f32)this->taps;
    }
    snap.ur = ur;

    const f32 holdDiff = (this->holdK1Count > 0 && this->holdK2Count > 0)
                             ? std::abs(snap.medianHoldK1Ms - snap.medianHoldK2Ms)
                             : 0.f;

    if(snap.overlapPct >= 25.f || snap.mashPct >= 3.5f) {
        snap.status = CoachStatus::RED;
    } else if(snap.overlapPct >= 18.f || snap.mashPct >= 2.0f || holdDiff >= 14.f) {
        snap.status = CoachStatus::YELLOW;
    } else {
        snap.status = CoachStatus::GREEN;
    }

    return snap;
}

namespace CoachAnalyzer {

std::vector<CoachKiaiSection> extractKiaiSections(const neomod::Primitives::TimingPoints &timingPoints,
                                                   u32 mapLengthMS, u32 mergeGapMS, u32 minDurationMS) {
    std::vector<CoachKiaiSection> merged;
    if(timingPoints.empty() || mapLengthMS == 0) return merged;

    struct KiaiTransition {
        f64 timeMS;
        bool active;
    };
    std::vector<KiaiTransition> transitions;
    transitions.reserve(timingPoints.size());
    for(uSz i = 0; i < timingPoints.size();) {
        const f64 timeMS = timingPoints[i].offset;
        bool active = timingPoints[i].kiai;
        uSz next = i + 1;
        while(next < timingPoints.size() && timingPoints[next].offset == timeMS) {
            active = timingPoints[next].kiai;
            ++next;
        }
        // TimingPoints is in map order, so retaining the last point at a timestamp makes
        // simultaneous on/off transitions deterministic and matches the map's own rules.
        transitions.push_back({timeMS, active});
        i = next;
    }

    const auto clampTime = [mapLengthMS](f64 timeMS) -> u32 {
        if(timeMS <= 0.0) return 0;
        if(timeMS >= static_cast<f64>(mapLengthMS)) return mapLengthMS;
        return static_cast<u32>(timeMS);
    };
    for(uSz i = 0; i < transitions.size(); ++i) {
        if(!transitions[i].active) continue;
        const u32 startMS = clampTime(transitions[i].timeMS);
        const u32 endMS = i + 1 < transitions.size() ? clampTime(transitions[i + 1].timeMS) : mapLengthMS;
        if(endMS <= startMS) continue;

        if(!merged.empty() && static_cast<u64>(startMS) <= static_cast<u64>(merged.back().endMS) + mergeGapMS) {
            merged.back().endMS = Mc::max(merged.back().endMS, endMS);
        } else {
            merged.push_back({startMS, endMS, {}});
        }
    }

    merged.erase(std::remove_if(merged.begin(), merged.end(), [minDurationMS](const CoachKiaiSection &section) {
                     return section.endMS - section.startMS < minDurationMS;
                 }),
                 merged.end());
    if(merged.size() == 1) {
        merged.front().label = "Main Kiai";
    } else {
        for(uSz i = 0; i < merged.size(); ++i) merged[i].label = fmt::format("Kiai {}", i + 1);
    }
    return merged;
}

std::optional<size_t> pickLongestKiaiSection(const std::vector<CoachKiaiSection> &sections) {
    if(sections.empty()) return std::nullopt;
    size_t longest = 0;
    for(size_t i = 1; i < sections.size(); ++i) {
        const u32 duration = sections[i].endMS > sections[i].startMS ? sections[i].endMS - sections[i].startMS : 0;
        const u32 longestDuration = sections[longest].endMS > sections[longest].startMS
                                        ? sections[longest].endMS - sections[longest].startMS
                                        : 0;
        if(duration > longestDuration) longest = i;
    }
    return longest;
}

std::pair<u32, u32> normalizeSmartSliceRange(u32 startMS, u32 endMS, u32 mapLengthMS, u32 minDurationMS) {
    startMS = Mc::min(startMS, mapLengthMS);
    endMS = Mc::min(endMS, mapLengthMS);
    if(startMS > endMS) std::swap(startMS, endMS);
    if(mapLengthMS < minDurationMS || endMS - startMS >= minDurationMS) return {startMS, endMS};

    const i64 centeredStart = (static_cast<i64>(startMS) + static_cast<i64>(endMS) - minDurationMS) / 2;
    const i64 maxStart = static_cast<i64>(mapLengthMS - minDurationMS);
    const u32 normalizedStart = static_cast<u32>(std::max<i64>(0, std::min(centeredStart, maxStart)));
    return {normalizedStart, normalizedStart + minDurationMS};
}

std::pair<u32, u32> sliceWindowForMiss(u32 missMS, u32 currentStartMS, u32 currentEndMS, u32 mapLengthMS,
                                       u32 minDurationMS, u32 leadInMS, u32 defaultWindowMS) {
    if(mapLengthMS == 0) return {0u, 0u};
    currentStartMS = Mc::min(currentStartMS, mapLengthMS);
    currentEndMS = Mc::min(currentEndMS, mapLengthMS);
    if(currentStartMS > currentEndMS) std::swap(currentStartMS, currentEndMS);
    const u32 curSpan = currentEndMS - currentStartMS;
    u32 width = 0;
    if(curSpan >= mapLengthMS) {
        width = Mc::min(defaultWindowMS, mapLengthMS);
    } else {
        width = Mc::clamp(curSpan, Mc::min(minDurationMS, mapLengthMS), mapLengthMS);
    }
    const u32 effectiveLeadIn = Mc::min(leadInMS, width / 2u);
    const u32 clampedMiss = Mc::min(missMS, mapLengthMS);
    const u32 maxStart = mapLengthMS - width;
    const u32 start = clampedMiss > effectiveLeadIn ? Mc::min(clampedMiss - effectiveLeadIn, maxStart) : 0u;
    return {start, start + width};
}

std::array<f32, 3> sliceSpeedPresetsForClockRate(f32 clockRate) {
    const f32 validRate = (std::isfinite(clockRate) && clockRate >= 0.05f) ? clockRate : 1.0f;
    const f32 base = Mc::clamp(std::round(validRate * 20.0f) / 20.0f, 0.50f, 2.00f);
    return {Mc::clamp(std::round((base - 0.10f) * 100.0f) / 100.0f, 0.50f, 2.00f),
            Mc::clamp(std::round((base - 0.05f) * 100.0f) / 100.0f, 0.50f, 2.00f),
            base};
}

CoachReport analyzeReplay(const FinishedScore &score, const DatabaseBeatmap *map) {
    return analyzeReplayDetailed(score, map, nullptr);
}

void getBoundKeyLabels(std::string &outK1, std::string &outK2) {
    auto resolveLabel = [](const OsuKeyBinds::Bind &bind, const char *fallback) -> std::string {
        const SCANCODE sc = bind.get();
        if(sc == 0 || env == nullptr) return fallback;
        std::string label = env->scanCodeToString(sc);
        if(label.empty()) return fallback;
        return label;
    };
    outK1 = resolveLabel(binds::LEFT_CLICK, "K1");
    outK2 = resolveLabel(binds::RIGHT_CLICK, "K2");
}

CoachReport analyzeReplayDetailed(const FinishedScore &score, const DatabaseBeatmap *map,
                                  std::vector<CoachMissDetail> *outMisses) {
    if(outMisses != nullptr) outMisses->clear();
    CoachReport report;
    report.valid = true;
    report.urOverall = score.unstableRate;
    report.totalMisses = (u32)Mc::max(0, score.numMisses);

    if(map != nullptr) {
        const u32 mapLengthMS = map->getLengthMS();
        if(!map->getTimingpoints().empty()) {
            report.kiaiSections = extractKiaiSections(map->getTimingpoints(), mapLengthMS);
        } else {
            const auto primitives = DatabaseBeatmap::loadPrimitiveObjects(map->getFilePath());
            report.kiaiSections = extractKiaiSections(primitives.timingpoints, mapLengthMS);
        }
    }

    if(score.replay.empty()) {
        report.hasReplayData = false;
        report.whyMissedHeadline = report.totalMisses == 0
                                       ? "Clean FC! Zero misses"
                                       : fmt::format("{} misses (replay unavailable)", report.totalMisses);
        report.nextActionHeadline = report.totalMisses == 0
                                        ? "Hands locked in - push for FC!"
                                        : "Save or watch replay for full aim and finger coaching";
        report.overallStatus = computeStatus(0.f, 0.f, 0.f, 0.f, 0.f, 0.f, report.totalMisses);
        return report;
    }

    report.hasReplayData = true;
    const f32 clockRate = Replay::Mods::is_playable_speed(score.mods.speed) ? score.mods.speed : 1.0f;

    // 1. Run headless GameplayJudge simulation when map is available
    std::unique_ptr<LiveScore> simScore;
    std::unique_ptr<CoachJudgeListener> listener;
    std::unique_ptr<GameplayJudge> simJudge;
    bool hasSim = false;
    i32 playStartMS = std::numeric_limits<i32>::min();
    i32 playEndMS = std::numeric_limits<i32>::max();

    if(map != nullptr) {
        simScore = std::make_unique<LiveScore>(true);
        simScore->mods = score.mods;
        listener = std::make_unique<CoachJudgeListener>((size_t)Mc::max(0, map->getNumObjects()));
        simJudge =
            std::make_unique<GameplayJudge>(const_cast<DatabaseBeatmap *>(map), *simScore, nullptr, listener.get());
        if(!simJudge->load()) {
            simJudge->replay = score.replay;
            simJudge->simulate_to(std::numeric_limits<i32>::max());
            const auto &objs = simJudge->getHitObjects();
            if(listener->outcomes.size() < objs.size()) listener->outcomes.resize(objs.size());
            hasSim = true;
            if(!objs.empty()) {
                playStartMS = objs.clickTimes.front() - 1000;
                playEndMS = objs.endTimes.back() + 1000;
            }
        }
    }

    // 2. Extract taps & holds from score.replay (respecting clockRate, normalizing keylock K1/K2)
    std::vector<ReplayTap> taps;
    taps.reserve(score.replay.size() / 3 + 16);
    std::vector<f32> k1HoldsMs;
    std::vector<f32> k2HoldsMs;

    bool prevK1 = false;
    bool prevK2 = false;
    f64 k1DownRealMS = -1.0;
    f64 k2DownRealMS = -1.0;
    f64 lastK1PressRealMS = -1000.0;
    f64 lastK2PressRealMS = -1000.0;
    f64 lastK1UpRealMS = -1000.0;
    f64 lastK2UpRealMS = -1000.0;

    u32 totalTaps = 0;
    u32 k1Count = 0;
    u32 k2Count = 0;
    u32 overlapTaps = 0;
    u32 mashTaps = 0;
    u32 bounceCount = 0;

    i32 prevMapPos = score.replay.front().cur_music_pos;
    for(const auto &frame : score.replay) {
        const i32 mapPos = Mc::max(prevMapPos, frame.cur_music_pos);
        prevMapPos = mapPos;
        const f64 realPos = (f64)mapPos / (f64)clockRate;

        const bool k1 = (frame.key_flags & (Replay::K1 | Replay::M1)) != 0;
        const bool k2 = (frame.key_flags & (Replay::K2 | Replay::M2)) != 0;
        const bool inPlayWindow = (!hasSim || (mapPos >= playStartMS && mapPos <= playEndMS));

        if(k1 && !prevK1) {
            if(inPlayWindow) {
                totalTaps++;
                k1Count++;
                if(prevK2) overlapTaps++;
                if((realPos - lastK2PressRealMS) <= MASH_THRESHOLD_MS) mashTaps++;
                if((realPos - lastK1UpRealMS) < MASH_THRESHOLD_MS) bounceCount++;
            }
            k1DownRealMS = realPos;
            lastK1PressRealMS = realPos;
            taps.push_back(ReplayTap{.mapPosMS = mapPos, .realPosMS = realPos, .finger = 1});
        } else if(!k1 && prevK1) {
            if(inPlayWindow && k1DownRealMS >= 0.0) {
                const f32 hold = (f32)(realPos - k1DownRealMS);
                if(hold >= 0.f && hold <= 5000.f) k1HoldsMs.push_back(hold);
            }
            lastK1UpRealMS = realPos;
            k1DownRealMS = -1.0;
        }

        if(k2 && !prevK2) {
            if(inPlayWindow) {
                totalTaps++;
                k2Count++;
                if(prevK1 || k1) overlapTaps++;
                if((realPos - lastK1PressRealMS) <= MASH_THRESHOLD_MS) mashTaps++;
                if((realPos - lastK2UpRealMS) < MASH_THRESHOLD_MS) bounceCount++;
            }
            k2DownRealMS = realPos;
            lastK2PressRealMS = realPos;
            taps.push_back(ReplayTap{.mapPosMS = mapPos, .realPosMS = realPos, .finger = 2});
        } else if(!k2 && prevK2) {
            if(inPlayWindow && k2DownRealMS >= 0.0) {
                const f32 hold = (f32)(realPos - k2DownRealMS);
                if(hold >= 0.f && hold <= 5000.f) k2HoldsMs.push_back(hold);
            }
            lastK2UpRealMS = realPos;
            k2DownRealMS = -1.0;
        }

        prevK1 = k1;
        prevK2 = k2;
    }

    report.k1HoldSampleCount = (u32)k1HoldsMs.size();
    report.k2HoldSampleCount = (u32)k2HoldsMs.size();
    report.medianHoldK1Ms = medianOfVector(std::move(k1HoldsMs));
    report.medianHoldK2Ms = medianOfVector(std::move(k2HoldsMs));
    if(totalTaps > 0) {
        report.k1SharePct = 100.f * (f32)k1Count / (f32)totalTaps;
        report.k2SharePct = 100.f - report.k1SharePct;
        report.keyOverlapPct = 100.f * (f32)overlapTaps / (f32)totalTaps;
        report.doubleTapMashPct = 100.f * (f32)mashTaps / (f32)totalTaps;
        report.switchBounceCount = bounceCount;
        report.switchBouncePct = 100.f * (f32)bounceCount / (f32)totalTaps;
    }

    // 3. Per-object timing & miss breakdown from simulation
    if(hasSim && simJudge && listener) {
        const auto &objs = simJudge->getHitObjects();
        const size_t nObjs = objs.size();
        const f32 radius = simJudge->fHitcircleDiameter * 0.5f;
        const f32 hit50 = (f32)simJudge->getHitWindow50();

        const f64 lastObjTimeMS =
            !objs.empty() ? (f64)objs.clickTimes.back() : (map != nullptr ? (f64)map->getLengthMS() : 0.0);
        report.mapEffectiveBpm = computeEffectiveMapBpm(simJudge->getMapTimingPoints(), lastObjTimeMS, map, clockRate);

        std::vector<f32> allDeltasReal;
        std::vector<f32> jumpDeltasReal;
        std::vector<f32> streamDeltasReal;
        std::vector<bool> hasMatchedTap(nObjs, false);
        std::vector<f64> matchedTapRealMS(nObjs, 0.0);
        allDeltasReal.reserve(nObjs);

        f64 errSum = 0.0;
        f64 k1ErrSum = 0.0;
        f64 k2ErrSum = 0.0;
        u32 k1Hits = 0;
        u32 k2Hits = 0;
        f64 dwellSumMs = 0.0;
        u32 dwellCount = 0;

        std::vector<i32> missTimesMS;
        u32 cursorOnCircleMisses = 0;

        // First pass: match successful hits to taps & gather jump/stream timing deltas
        for(size_t i = 0; i < nObjs; i++) {
            if(objs.types[i] == neomod::HitObjectType::SPINNER) continue;
            const auto &o = listener->outcomes[i];
            if(!o.hasTimed || o.timedHit == LiveHitResult::HIT_MISS) continue;

            const vec2 objPos = simJudge->osuCoords2Pixels(objs.positions[i]);
            const f32 clickF = (f32)objs.clickTimes[i];
            const SegmentHitInfo hitSeg = checkCursorCircleInWindow(score.replay, objPos, radius, clickF - hit50, clickF + hit50);
            if(hitSeg.touched && hitSeg.leaveTimeMS >= hitSeg.enterTimeMS) {
                dwellSumMs += (f64)(hitSeg.leaveTimeMS - hitSeg.enterTimeMS) / (f64)clockRate;
                dwellCount++;
            }

            const f32 realErr = (f32)o.timedDelta / clockRate;
            allDeltasReal.push_back(realErr);
            errSum += realErr;

            bool isStream = false;
            if(i > 0 && objs.types[i - 1] != neomod::HitObjectType::SPINNER) {
                const f32 dtReal = (f32)(objs.clickTimes[i] - objs.clickTimes[i - 1]) / clockRate;
                const f32 dist = vec::length(objs.positions[i] - objs.positions[i - 1]);
                if(dtReal > 0.f && dtReal <= STREAM_DT_MAX_MS && dist <= simJudge->fRawHitcircleDiameter * 3.2f) {
                    isStream = true;
                }
            }
            if(isStream) {
                streamDeltasReal.push_back(realErr);
            } else {
                jumpDeltasReal.push_back(realErr);
            }

            // Match closest tap to (clickTime + timedDelta)
            const i32 tapTargetMS = objs.clickTimes[i] + o.timedDelta;
            auto it = std::lower_bound(taps.begin(), taps.end(), tapTargetMS - 15,
                                       [](const ReplayTap &t, i32 val) { return t.mapPosMS < val; });
            ReplayTap *bestTap = nullptr;
            i32 bestDiff = 16;
            for(; it != taps.end() && it->mapPosMS <= tapTargetMS + 15; ++it) {
                if(it->usedForHit) continue;
                const i32 diff = std::abs(it->mapPosMS - tapTargetMS);
                if(diff < bestDiff) {
                    bestDiff = diff;
                    bestTap = &(*it);
                }
            }
            if(bestTap != nullptr) {
                bestTap->usedForHit = true;
                hasMatchedTap[i] = true;
                matchedTapRealMS[i] = bestTap->realPosMS;
                if(bestTap->finger == 1) {
                    k1ErrSum += realErr;
                    k1Hits++;
                } else if(bestTap->finger == 2) {
                    k2ErrSum += realErr;
                    k2Hits++;
                }
            }
        }

        if(report.mapEffectiveBpm > 0.f && nObjs >= 2) {
            const f64 halfBeatMs = 30000.0 / (f64)report.mapEffectiveBpm;
            const f64 quarterBeatMs = 15000.0 / (f64)report.mapEffectiveBpm;
            std::vector<f32> jumpBpms;
            std::vector<f32> burstBpms;
            jumpBpms.reserve(nObjs / 2);
            burstBpms.reserve(nObjs / 2);

            for(size_t i = 1; i < nObjs; i++) {
                if(objs.types[i] == neomod::HitObjectType::SPINNER ||
                   objs.types[i - 1] == neomod::HitObjectType::SPINNER) {
                    continue;
                }
                if(!hasMatchedTap[i] || !hasMatchedTap[i - 1]) continue;

                const f64 objDtReal = (f64)(objs.clickTimes[i] - objs.clickTimes[i - 1]) / (f64)clockRate;
                const f64 tapDtReal = matchedTapRealMS[i] - matchedTapRealMS[i - 1];

                if(objDtReal >= halfBeatMs * 0.80 && objDtReal <= halfBeatMs * 1.25 && tapDtReal > 35.0 &&
                   tapDtReal < halfBeatMs * 1.75) {
                    jumpBpms.push_back((f32)(30000.0 / tapDtReal));
                } else if(objDtReal >= quarterBeatMs * 0.80 && objDtReal <= quarterBeatMs * 1.25 && tapDtReal > 25.0 &&
                          tapDtReal < quarterBeatMs * 1.75) {
                    burstBpms.push_back((f32)(15000.0 / tapDtReal));
                }
            }

            if(jumpBpms.size() >= 6) {
                report.jumpTapBpm = medianOfVector(std::move(jumpBpms));
            }
            if(burstBpms.size() >= 6) {
                report.burstTapBpm = medianOfVector(std::move(burstBpms));
            }
        }

        report.timingSampleCount = (u32)allDeltasReal.size();
        if(!allDeltasReal.empty()) {
            report.urOverall = computeUR(allDeltasReal);
            report.meanErrorMs = (f32)(errSum / (f64)allDeltasReal.size());
            report.meanOffsetMs = report.meanErrorMs;
        } else if(simScore->getUnstableRate() > 0.f) {
            report.urOverall = simScore->getUnstableRate();
        }
        report.jumpSampleCount = (u32)jumpDeltasReal.size();
        report.streamSampleCount = (u32)streamDeltasReal.size();
        report.urJump = computeUR(jumpDeltasReal);
        report.urStream = computeUR(streamDeltasReal);

        report.k1HitCount = k1Hits;
        report.k2HitCount = k2Hits;
        report.k1MeanErrMs = k1Hits > 0 ? (f32)(k1ErrSum / (f64)k1Hits) : 0.f;
        report.k2MeanErrMs = k2Hits > 0 ? (f32)(k2ErrSum / (f64)k2Hits) : 0.f;
        report.fingerBalanceGapMs =
            (k1Hits > 0 && k2Hits > 0) ? std::abs(report.k1MeanErrMs - report.k2MeanErrMs) : 0.f;

        // Second pass: classify every miss via cursor-to-circle segment intersection within +-hit50
        u32 simMissCount = 0;
        for(size_t i = 0; i < nObjs; i++) {
            const auto &o = listener->outcomes[i];
            const bool isMiss = (o.hasTimed && o.timedHit == LiveHitResult::HIT_MISS) || o.missed;
            if(!isMiss) continue;

            simMissCount++;
            const i32 clickMS = objs.clickTimes[i];
            missTimesMS.push_back(clickMS);

            if(objs.types[i] == neomod::HitObjectType::SPINNER) {
                report.noTapCount++;
                if(outMisses != nullptr) {
                    CoachMissDetail detail;
                    detail.objectIndex = (i32)i;
                    detail.clickTimeMS = clickMS;
                    detail.circlePos = vec2{256.f, 192.f};
                    detail.circleRadius = radius;
                    detail.kind = CoachMissKind::NO_TAP;
                    detail.shortReason = "Didn't Tap";
                    outMisses->push_back(std::move(detail));
                }
                continue;
            }

            const vec2 objPos = simJudge->osuCoords2Pixels(objs.positions[i]);
            const f32 t0 = (f32)clickMS - hit50;
            const f32 t1 = (f32)clickMS + hit50;
            const SegmentHitInfo seg = checkCursorCircleInWindow(score.replay, objPos, radius, t0, t1);
            if(seg.touched) {
                cursorOnCircleMisses++;
                if(seg.leaveTimeMS >= seg.enterTimeMS) {
                    dwellSumMs += (f64)(seg.leaveTimeMS - seg.enterTimeMS) / (f64)clockRate;
                    dwellCount++;
                }
            }

            // Find closest unmatched tap in [t0 - 35, t1 + 35]
            const i32 searchStart = (i32)std::floor(t0 - 35.f);
            const i32 searchEnd = (i32)std::ceil(t1 + 35.f);
            auto tapIt = std::lower_bound(taps.begin(), taps.end(), searchStart,
                                          [](const ReplayTap &t, i32 val) { return t.mapPosMS < val; });
            const ReplayTap *nearestTap = nullptr;
            i32 bestTapDist = std::numeric_limits<i32>::max();
            for(; tapIt != taps.end() && tapIt->mapPosMS <= searchEnd; ++tapIt) {
                if(tapIt->usedForHit) continue;
                const i32 d = std::abs(tapIt->mapPosMS - clickMS);
                if(d < bestTapDist) {
                    bestTapDist = d;
                    nearestTap = &(*tapIt);
                }
            }

            CoachMissKind missKind = CoachMissKind::MISSED_AIM;
            std::string shortReason = "Missed Aim";

            if(nearestTap == nullptr) {
                report.noTapCount++;
                missKind = CoachMissKind::NO_TAP;
                shortReason = "Didn't Tap";
            } else if(seg.touched) {
                const f32 tapT = (f32)nearestTap->mapPosMS;
                if(tapT < seg.enterTimeMS) {
                    report.tappedEarlyCount++;
                    missKind = CoachMissKind::TAPPED_EARLY;
                    shortReason = "Tapped Before Circle";
                } else if(tapT > seg.leaveTimeMS) {
                    report.leftEarlyCount++;
                    missKind = CoachMissKind::LEFT_EARLY;
                    shortReason = "Left Circle Early";
                } else if(tapT < (f32)clickMS) {
                    report.tappedEarlyCount++;
                    missKind = CoachMissKind::TAPPED_EARLY;
                    shortReason = "Tapped Before Circle";
                } else {
                    report.leftEarlyCount++;
                    missKind = CoachMissKind::LEFT_EARLY;
                    shortReason = "Left Circle Early";
                }
            } else {
                report.missedAimCount++;
                missKind = CoachMissKind::MISSED_AIM;
                shortReason = "Missed Aim";
            }

            if(outMisses != nullptr) {
                CoachMissDetail detail;
                detail.objectIndex = (i32)i;
                detail.clickTimeMS = clickMS;
                detail.circlePos = objPos;
                detail.circleRadius = radius;
                detail.kind = missKind;
                detail.hasCursorWindow = seg.touched;
                if(seg.touched) {
                    detail.cursorEnterMS = (i32)std::lround(seg.enterTimeMS);
                    detail.cursorExitMS = (i32)std::lround(seg.leaveTimeMS);
                }
                if(nearestTap != nullptr) {
                    detail.hasNearestTap = true;
                    detail.nearestTapMS = nearestTap->mapPosMS;
                    detail.tapOffsetMS = nearestTap->mapPosMS - clickMS;
                    detail.nearestTapFinger = (i32)nearestTap->finger;
                    detail.nearestTapPos = sampleCursorAt(score.replay, (f32)nearestTap->mapPosMS);
                }
                detail.shortReason = std::move(shortReason);
                outMisses->push_back(std::move(detail));
            }
        }

        report.meanDwellMs = dwellCount > 0 ? (f32)(dwellSumMs / (f64)dwellCount) : 0.f;
        report.totalMisses = simMissCount > 0 ? simMissCount : (u32)Mc::max(0, score.numMisses);
        report.cursorOnCircleMissPct =
            simMissCount > 0 ? (100.f * (f32)cursorOnCircleMisses / (f32)simMissCount) : 0.f;

        // 4. Choke cluster detection: top 3 non-overlapping high-density miss clusters (CHOKE_WINDOW_MS window)
        std::sort(missTimesMS.begin(), missTimesMS.end());
        if(missTimesMS.size() >= 2) {
            struct Candidate {
                u32 count;
                i32 span;
                size_t l;
                size_t r;
            };
            std::vector<Candidate> candidates;
            candidates.reserve(missTimesMS.size());

            size_t left = 0;
            for(size_t right = 0; right < missTimesMS.size(); right++) {
                while(left < right && (missTimesMS[right] - missTimesMS[left]) > CHOKE_WINDOW_MS) left++;
                const u32 count = (u32)(right - left + 1);
                if(count < 2) continue;
                candidates.push_back(Candidate{count, missTimesMS[right] - missTimesMS[left], left, right});
            }

            std::sort(candidates.begin(), candidates.end(), [](const Candidate &a, const Candidate &b) {
                if(a.count != b.count) return a.count > b.count;
                return a.span < b.span;
            });

            // greedy: best cluster first, skip anything whose time range overlaps an already-picked spot
            for(const auto &c : candidates) {
                if(report.chokeSpots.size() >= 3) break;
                const u32 startMS = (u32)Mc::max(0, missTimesMS[c.l]);
                const u32 endMS = (u32)Mc::max(0, missTimesMS[c.r]);
                bool overlaps = false;
                for(const auto &spot : report.chokeSpots) {
                    if(!(endMS < spot.startMS || startMS > spot.endMS)) {
                        overlaps = true;
                        break;
                    }
                }
                if(overlaps) continue;
                report.chokeSpots.push_back(
                    CoachChokeSpot{startMS, endMS, startMS > 2000 ? startMS - 2000 : 0, c.count});
            }

            if(!report.chokeSpots.empty()) {
                const auto &worst = report.chokeSpots[0];
                report.hasWorstChoke = true;
                report.chokeStartMS = worst.startMS;
                report.chokeEndMS = worst.endMS;
                report.chokeMissCount = worst.missCount;
                report.chokeSeekMS = worst.seekMS;
            }
        }
    }

    // 5. Plain-English headlines & traffic-light status
    if(report.totalMisses == 0) {
        report.whyMissedHeadline = "Clean FC! Zero misses";
    } else if(!hasSim) {
        report.whyMissedHeadline = fmt::format("{} misses (map not loaded for breakdown)", report.totalMisses);
    } else {
        const u32 mx = Mc::max({report.leftEarlyCount, report.tappedEarlyCount, report.missedAimCount, report.noTapCount});
        if(report.leftEarlyCount == mx) {
            report.whyMissedHeadline =
                fmt::format("Left circles early ({} of {} misses)", report.leftEarlyCount, report.totalMisses);
        } else if(report.tappedEarlyCount == mx) {
            report.whyMissedHeadline =
                fmt::format("Tapped before arriving ({} of {} misses)", report.tappedEarlyCount, report.totalMisses);
        } else if(report.missedAimCount == mx) {
            report.whyMissedHeadline =
                fmt::format("Missed aim ({} of {} misses)", report.missedAimCount, report.totalMisses);
        } else {
            report.whyMissedHeadline =
                fmt::format("Skipped or missed taps ({} of {} misses)", report.noTapCount, report.totalMisses);
        }
    }

    const f32 holdDiffMs = (report.medianHoldK1Ms > 0.f && report.medianHoldK2Ms > 0.f)
                               ? std::abs(report.medianHoldK1Ms - report.medianHoldK2Ms)
                               : 0.f;

    report.overallStatus =
        computeStatus(report.keyOverlapPct, report.doubleTapMashPct, holdDiffMs, report.fingerBalanceGapMs,
                      report.urJump, report.urStream, report.totalMisses);

    const f32 drillSpeed = cv::coach_drill_speed.getFloat();
    if(report.hasWorstChoke && report.chokeMissCount >= 3) {
        report.nextActionHeadline = fmt::format("Drill {}-{} rough spot ({} misses) at {:.2f}x",
                                                formatMMSS(report.chokeStartMS), formatMMSS(report.chokeEndMS),
                                                report.chokeMissCount, drillSpeed);
    } else if(score.mods.has(ModFlags::NoFail) && report.totalMisses >= 5) {
        report.nextActionHeadline = "Take NoFail off and aim for under 5 misses";
    } else if(report.doubleTapMashPct >= 3.5f || report.keyOverlapPct >= 25.0f) {
        report.nextActionHeadline = "Drop burst speed ~15 BPM for clean lift-off";
    } else if(report.totalMisses > 0 && report.tappedEarlyCount >= report.leftEarlyCount &&
              report.tappedEarlyCount >= report.missedAimCount && report.tappedEarlyCount >= report.noTapCount) {
        report.nextActionHeadline = "Finish entering circles before turning";
    } else if(report.totalMisses > 0 && report.leftEarlyCount >= report.missedAimCount &&
              report.leftEarlyCount >= report.noTapCount) {
        report.nextActionHeadline = "Stay on each circle slightly longer before snapping away";
    } else if(report.totalMisses > 0 && report.missedAimCount >= report.noTapCount) {
        report.nextActionHeadline = "Slow your transitions and aim cleanly to circle centers";
    } else if(report.totalMisses > 0) {
        report.nextActionHeadline = "Read the pattern fully and tap through every note";
    } else if(report.fingerBalanceGapMs > 2.5f || holdDiffMs >= 14.f) {
        report.nextActionHeadline = "Match left and right finger timing and lift-off";
    } else if(report.urOverall >= 140.f) {
        report.nextActionHeadline = "Lock into the beat to tighten your unstable rate";
    } else {
        report.nextActionHeadline = "Hands locked in - push for FC!";
    }

    return report;
}

}  // namespace CoachAnalyzer
