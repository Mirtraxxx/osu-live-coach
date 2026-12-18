#pragma once

#include "Database.h"
#include "MD5Hash.h"
#include "score.h"
#include "types.h"

#include <string>
#include <string_view>
#include <vector>

class DatabaseBeatmap;

namespace OsuLive {

inline constexpr std::string_view FILTER_GLOBAL = "Global (osu!live)";
inline constexpr std::string_view FILTER_COUNTRY = "Country (osu!live)";

struct OsuLiveScoreEntry {
    FinishedScore score{};
    std::string country_code{};  // uppercase ISO-2 (e.g. "BR", "US")
};

struct ParseResult {
    bool ok{false};
    std::vector<OsuLiveScoreEntry> entries{};
};

// Filter helpers
[[nodiscard]] bool isGlobalFilter(std::string_view filter);
[[nodiscard]] bool isCountryFilter(std::string_view filter);
[[nodiscard]] bool isOsuLiveFilter(std::string_view filter);

// Pure helpers (unit-tested)
[[nodiscard]] std::string banchoCountryIdToIso2(u8 countryId);
[[nodiscard]] i64 parseIso8601Utc(std::string_view iso);
[[nodiscard]] ParseResult parseOsuLiveScoresJson(std::string_view jsonBody, const MD5Hash &beatmapHash,
                                                 const DatabaseBeatmap *map = nullptr);
[[nodiscard]] OnlineLeaderboard buildMergedLeaderboard(const std::vector<OsuLiveScoreEntry> &officialEntries,
                                                       const OnlineLeaderboard &serverLb, bool countryOnly,
                                                       std::string_view selfCountryCode, i32 selfUid,
                                                       std::string_view serverEndpoint, bool officialAvailable,
                                                       bool rateLimited);

// Runtime API (main thread)
[[nodiscard]] std::string getSelfCountryCode();
void fetch_leaderboard(const DatabaseBeatmap *beatmap, bool countryOnly);
void tick();
void cancel();
void clearCache();

}  // namespace OsuLive
