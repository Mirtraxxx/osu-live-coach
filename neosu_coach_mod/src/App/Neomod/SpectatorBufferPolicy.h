#pragma once

#include <algorithm>

namespace Spectating::BufferPolicy {

// Shorter broadcast and HTTP poll cadence cuts frame-bundle arrival jitter in half over HTTP Bancho.
inline constexpr double kBroadcastIntervalSec = 0.5;
inline constexpr double kHttpPollIntervalSec = 0.4;

// Floor at 1500ms real time so even a 1.0s legacy sender + HTTP poll RTT never runs dry every second.
inline constexpr int kMinRealBufferMs = 1500;
inline constexpr int kMaxRealBufferMs = 10000;
inline constexpr int kMinRealCatchupMs = 3500;

// Keep spectating gameplay active while live frames arrived recently even if Bancho USER_STATS lags.
inline constexpr double kRecentLiveFrameGraceSec = 5.0;

[[nodiscard]] constexpr double clamp_speed_multiplier(double speed_multiplier) noexcept {
    if(!(speed_multiplier > 0.0)) return 1.0;
    return std::clamp(speed_multiplier, 0.5, 2.0);
}

[[nodiscard]] constexpr int clamp_real_buffer_ms(int spec_buffer_ms) noexcept {
    return std::clamp(spec_buffer_ms, kMinRealBufferMs, kMaxRealBufferMs);
}

// Convert the configured real-time buffer (ms) into map-time milliseconds at the current clock rate,
// because BeatmapInterface::getSpectatingLeeway() measures beatmap timestamps (at 1.5x DT, 1s real = 1500 map-ms).
[[nodiscard]] constexpr int effective_buffer_map_ms(int spec_buffer_ms, double speed_multiplier) noexcept {
    const int real_ms = clamp_real_buffer_ms(spec_buffer_ms);
    const double rate = clamp_speed_multiplier(speed_multiplier);
    return static_cast<int>(static_cast<double>(real_ms) * rate + 0.5);
}

// Maximum map-time leeway before fast-forwarding to catch up with the live player.
[[nodiscard]] constexpr int catchup_limit_map_ms(int spec_buffer_ms, double speed_multiplier) noexcept {
    const int buf = effective_buffer_map_ms(spec_buffer_ms, speed_multiplier);
    const double rate = clamp_speed_multiplier(speed_multiplier);
    const int min_limit = static_cast<int>(static_cast<double>(kMinRealCatchupMs) * rate + 0.5);
    return std::max(buf * 2, min_limit);
}

// Action enum values from BanchoProtocol.h that represent active in-map play (including in-map pause).
[[nodiscard]] constexpr bool is_playing_bancho_action(unsigned action_code) noexcept {
    // PLAYING = 2, MULTIPLAYER = 5, TESTING = 8, PAUSED = 10, MULTIPLAYING = 12
    return action_code == 2 || action_code == 5 || action_code == 8 || action_code == 10 || action_code == 12;
}

[[nodiscard]] constexpr bool should_stay_in_gameplay(bool has_map_md5, bool is_standard_mode, bool has_live_frames,
                                                     bool is_in_play_mode, bool is_playing_action,
                                                     bool spec_action_left_map,
                                                     bool has_recent_live_frame) noexcept {
    if(!has_map_md5 || !is_standard_mode) return false;
    if(has_live_frames) return true;
    if(!is_in_play_mode) return false;
    if(spec_action_left_map) return false;
    return is_playing_action || has_recent_live_frame;
}

// Verified by every build, including CI builds with --disable-tests.
static_assert(effective_buffer_map_ms(2500, 1.0) == 2500);
static_assert(effective_buffer_map_ms(2500, 1.5) == 3750);
static_assert(effective_buffer_map_ms(2500, 0.75) == 1875);
static_assert(effective_buffer_map_ms(500, 1.0) == 1500);
static_assert(effective_buffer_map_ms(500, 1.5) == 2250);
static_assert(effective_buffer_map_ms(2500, 0.0) == 2500);
static_assert(effective_buffer_map_ms(20000, 1.0) == 10000);
static_assert(catchup_limit_map_ms(2500, 1.0) == 5000);
static_assert(catchup_limit_map_ms(2500, 1.5) == 7500);
static_assert(catchup_limit_map_ms(1500, 1.0) == 3500);
static_assert(catchup_limit_map_ms(1500, 1.5) == 5250);
static_assert(is_playing_bancho_action(2) && is_playing_bancho_action(5) && is_playing_bancho_action(8) &&
              is_playing_bancho_action(10) && is_playing_bancho_action(12));
static_assert(!is_playing_bancho_action(0) && !is_playing_bancho_action(1) && !is_playing_bancho_action(6) &&
              !is_playing_bancho_action(9));
static_assert(should_stay_in_gameplay(true, true, false, true, false, false, true));
static_assert(!should_stay_in_gameplay(true, true, false, true, true, true, true));
static_assert(!should_stay_in_gameplay(true, true, false, false, true, false, true));
static_assert(should_stay_in_gameplay(true, true, true, false, false, true, false));

}  // namespace Spectating::BufferPolicy
