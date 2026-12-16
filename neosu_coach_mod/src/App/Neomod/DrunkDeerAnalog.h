#pragma once

#include "MD5Hash.h"
#include "types.h"

#include <vector>

struct AnalogTapRecord {
    i32 timeMS{0};
    i32 finger{0};    // 1 = K1, 2 = K2
    f32 peakMm{0.f};  // 0.0 .. 4.0
};

struct AnalogRunData {
    bool valid{false};
    MD5Hash mapHash{};
    i64 unixTimestamp{0};
    std::vector<AnalogTapRecord> taps;
    f32 avgPeakK1Mm{0.f};
    f32 avgPeakK2Mm{0.f};
    f32 bottomOutPct{0.f};  // % of taps with peakMm >= 3.5f
    i32 k1Count{0};
    i32 k2Count{0};
};

namespace DrunkDeerAnalog {
void start();
void stop();

[[nodiscard]] bool isConnected();
[[nodiscard]] f32 getLiveDepthK1Mm();
[[nodiscard]] f32 getLiveDepthK2Mm();
[[nodiscard]] f32 getPeakHoldK1Mm();
[[nodiscard]] f32 getPeakHoldK2Mm();

void refreshBoundKeys();
void beginPlayRecording(const MD5Hash &mapHash);
void sampleAt(i32 curMusicPosMS);
void finishPlayRecording(const MD5Hash &mapHash, i64 unixTimestamp, bool persist);
[[nodiscard]] AnalogRunData loadRunData(const MD5Hash &mapHash, i64 unixTimestamp);
}  // namespace DrunkDeerAnalog
