#include "OsuLiveLeaderboard.h"

#include "Bancho.h"
#include "BanchoAdmin.h"
#include "BanchoApi.h"
#include "BanchoLeaderboard.h"
#include "BanchoUsers.h"
#include "Database.h"
#include "DatabaseBeatmap.h"
#include "DifficultyCalculator.h"
#include "Environment.h"
#include "Logging.h"
#include "ModSelector.h"
#include "NetworkHandler.h"
#include "Osu.h"
#include "Parsing.h"
#include "SString.h"
#include "SongBrowser/SongBrowser.h"
#include "SyncStoptoken.h"
#include "Timing.h"
#include "UI.h"

#include <fmt/format.h>
#include <rapidjson/document.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <memory>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

namespace OsuLive {

namespace {

constexpr f64 DEBOUNCE_SECONDS = 0.40;
constexpr f64 CACHE_TTL_SECONDS = 600.0;        // 10 minutes per beatmap
constexpr f64 RATE_LIMIT_BACKOFF_SECONDS = 30.0;
constexpr size_t MAX_CACHE_ENTRIES = 256;
constexpr size_t MAX_LEADERBOARD_SCORES = 50;

// Exact Bancho numeric country ID -> uppercase ISO 3166-1 alpha-2 table (from bancho.py)
constexpr std::array<std::string_view, 253> BANCHO_COUNTRY_ISO2 = {
    "",   "OC", "EU", "AD", "AE", "AF", "AG", "AI", "AL", "AM", "AN", "AO", "AQ", "AR", "AS", "AT",
    "AU", "AW", "AZ", "BA", "BB", "BD", "BE", "BF", "BG", "BH", "BI", "BJ", "BM", "BN", "BO", "BR",
    "BS", "BT", "BV", "BW", "BY", "BZ", "CA", "CC", "CD", "CF", "CG", "CH", "CI", "CK", "CL", "CM",
    "CN", "CO", "CR", "CU", "CV", "CX", "CY", "CZ", "DE", "DJ", "DK", "DM", "DO", "DZ", "EC", "EE",
    "EG", "EH", "ER", "ES", "ET", "FI", "FJ", "FK", "FM", "FO", "FR", "FX", "GA", "GB", "GD", "GE",
    "GF", "GH", "GI", "GL", "GM", "GN", "GP", "GQ", "GR", "GS", "GT", "GU", "GW", "GY", "HK", "HM",
    "HN", "HR", "HT", "HU", "ID", "IE", "IL", "IN", "IO", "IQ", "IR", "IS", "IT", "JM", "JO", "JP",
    "KE", "KG", "KH", "KI", "KM", "KN", "KP", "KR", "KW", "KY", "KZ", "LA", "LB", "LC", "LI", "LK",
    "LR", "LS", "LT", "LU", "LV", "LY", "MA", "MC", "MD", "MG", "MH", "MK", "ML", "MM", "MN", "MO",
    "MP", "MQ", "MR", "MS", "MT", "MU", "MV", "MW", "MX", "MY", "MZ", "NA", "NC", "NE", "NF", "NG",
    "NI", "NL", "NO", "NP", "NR", "NU", "NZ", "OM", "PA", "PE", "PF", "PG", "PH", "PK", "PL", "PM",
    "PN", "PR", "PS", "PT", "PW", "PY", "QA", "RE", "RO", "RU", "RW", "SA", "SB", "SC", "SD", "SE",
    "SG", "SH", "SI", "SJ", "SK", "SL", "SM", "SN", "SO", "SR", "ST", "SV", "SY", "SZ", "TC", "TD",
    "TF", "TG", "TH", "TJ", "TK", "TM", "TN", "TO", "TL", "TR", "TT", "TV", "TW", "TZ", "UA", "UG",
    "UM", "US", "UY", "UZ", "VA", "VC", "VE", "VG", "VI", "VN", "VU", "WF", "WS", "YE", "YT", "RS",
    "ZA", "ZM", "ME", "ZW", "XX", "A2", "O1", "AX", "GG", "IM", "JE", "BL", "MF",
};

std::string toUpperAscii(std::string_view in) {
    std::string out{in};
    for(char &c : out) {
        c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    }
    return out;
}

const rapidjson::Value &jsonGet(const rapidjson::Value &obj, const char *key) {
    static const rapidjson::Value nullVal;
    if(!obj.IsObject()) return nullVal;
    const auto it = obj.FindMember(key);
    return it != obj.MemberEnd() ? it->value : nullVal;
}

i64 jsonInt64(const rapidjson::Value &val, i64 fallback = 0) {
    if(val.IsInt64()) return val.GetInt64();
    if(val.IsUint64()) return static_cast<i64>(val.GetUint64());
    if(val.IsDouble()) return static_cast<i64>(val.GetDouble());
    return fallback;
}

u64 jsonUint64(const rapidjson::Value &val, u64 fallback = 0) {
    if(val.IsUint64()) return val.GetUint64();
    if(val.IsInt64() && val.GetInt64() >= 0) return static_cast<u64>(val.GetInt64());
    if(val.IsDouble() && val.GetDouble() >= 0.0) return static_cast<u64>(val.GetDouble());
    return fallback;
}

f64 jsonDouble(const rapidjson::Value &val, f64 fallback = 0.0) {
    return val.IsNumber() ? val.GetDouble() : fallback;
}

std::string_view jsonStr(const rapidjson::Value &val) {
    return val.IsString() ? std::string_view{val.GetString(), val.GetStringLength()} : std::string_view{};
}

// Howard Hinnant's civil-from-days inverse (UTC days since 1970-01-01)
i64 daysFromCivil(i64 y, unsigned m, unsigned d) {
    y -= (m <= 2) ? 1 : 0;
    const i64 era = (y >= 0 ? y : y - 399) / 400;
    const unsigned yoe = static_cast<unsigned>(y - era * 400);
    const unsigned doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + static_cast<i64>(doe) - 719468;
}

Replay::Mods parseOsuWebMods(const rapidjson::Value &modsJson) {
    using namespace flags::operators;

    struct ModEntry {
        std::string_view acronym;
        ModFlags flag{};
        f32 speed{1.f};
    };
    static constexpr std::array<ModEntry, 18> MOD_TABLE{{
        {"NF", ModFlags::NoFail, 1.f},
        {"EZ", ModFlags::Easy, 1.f},
        {"HD", ModFlags::Hidden, 1.f},
        {"HR", ModFlags::HardRock, 1.f},
        {"SD", ModFlags::SuddenDeath, 1.f},
        {"PF", ModFlags::Perfect, 1.f},
        {"FL", ModFlags::Flashlight, 1.f},
        {"RX", ModFlags::Relax, 1.f},
        {"AP", ModFlags::Autopilot, 1.f},
        {"SO", ModFlags::SpunOut, 1.f},
        {"TD", ModFlags::TouchDevice, 1.f},
        {"CL", ModFlags{}, 1.f},
        {"V2", ModFlags::ScoreV2, 1.f},
        {"DT", ModFlags{}, 1.5f},
        {"NC", ModFlags::NoPitchCorrection, 1.5f},
        {"HT", ModFlags{}, 0.75f},
        {"DC", ModFlags::NoPitchCorrection, 0.75f},
        {"MR", ModFlags::MirrorHorizontal, 1.f},
    }};

    Replay::Mods mods;
    if(!modsJson.IsArray()) return mods;

    for(const auto &elem : modsJson.GetArray()) {
        std::string_view acronym{};
        const rapidjson::Value *settingsPtr = nullptr;

        if(elem.IsString()) {
            acronym = jsonStr(elem);
        } else if(elem.IsObject()) {
            acronym = jsonStr(jsonGet(elem, "acronym"));
            const auto &s = jsonGet(elem, "settings");
            if(s.IsObject()) settingsPtr = &s;
        }
        if(acronym.empty()) continue;

        const std::string upper = toUpperAscii(acronym);
        for(const auto &entry : MOD_TABLE) {
            if(entry.acronym != upper) continue;
            mods.flags |= entry.flag;
            if(entry.speed != 1.f) mods.speed = entry.speed;

            if(settingsPtr != nullptr) {
                const auto &sc = jsonGet(*settingsPtr, "speed_change");
                if(sc.IsNumber()) {
                    const f32 spd = static_cast<f32>(sc.GetDouble());
                    if(Replay::Mods::is_playable_speed(spd)) mods.speed = spd;
                }
                const auto &ap = jsonGet(*settingsPtr, "adjust_pitch");
                if(ap.IsTrue()) mods.flags |= ModFlags::NoPitchCorrection;
            }
            break;
        }
    }

    return mods;
}

struct CacheEntry {
    f64 fetchedAt{0.0};
    std::vector<OsuLiveScoreEntry> entries{};
};

struct DebouncedRequest {
    bool active{false};
    MD5Hash mapHash{};
    i32 beatmapId{0};
    i32 setId{0};
    std::string filePath{};
    bool countryOnly{false};
    f64 readyTime{0.0};
};

struct HybridFetchState {
    u64 gen{0};
    MD5Hash mapHash{};
    i32 beatmapId{0};
    bool countryOnly{false};
    std::string serverEndpoint{};

    bool officialDone{false};
    bool officialOk{false};
    bool officialRateLimited{false};
    std::vector<OsuLiveScoreEntry> officialEntries{};

    bool serverDone{false};
    OnlineLeaderboard serverLb{};
};

std::unordered_map<i32, CacheEntry> g_cache;
DebouncedRequest g_pending;
Sync::stop_source g_cancelSource;
u64 g_generation{0};
f64 g_rateLimitedUntil{0.0};

void pruneCacheIfNeeded() {
    if(g_cache.size() < MAX_CACHE_ENTRIES) return;
    auto oldest = g_cache.begin();
    for(auto it = g_cache.begin(); it != g_cache.end(); ++it) {
        if(it->second.fetchedAt < oldest->second.fetchedAt) oldest = it;
    }
    if(oldest != g_cache.end()) g_cache.erase(oldest);
}

void tryCompleteHybridFetch(const std::shared_ptr<HybridFetchState> &state) {
    if(!state || state->gen != g_generation) return;
    if(!state->officialDone || !state->serverDone) return;
    if(osu->isInPlayMode()) return;

    const std::string selfCountry = getSelfCountryCode();
    const i32 selfUid = BanchoState::is_online() ? BanchoState::get_uid() : 0;

    // Stamp live map pointer onto cached official scores
    auto *map = db->getBeatmapDifficulty(state->mapHash);
    if(map) {
        for(auto &entry : state->officialEntries) {
            entry.score.beatmap_hash = state->mapHash;
            entry.score.map = map;
        }
    }

    OnlineLeaderboard merged = buildMergedLeaderboard(
        state->officialEntries, state->serverLb, state->countryOnly, selfCountry, selfUid, state->serverEndpoint,
        state->officialOk, state->officialRateLimited);

    db->getOnlineLeaderboards()[state->mapHash] = std::move(merged);
    ui->getSongBrowser()->onGotNewLeaderboard(state->mapHash);
}

void fireOfficialRequest(const std::shared_ptr<HybridFetchState> &state, i32 beatmapId, Sync::stop_token token) {
    if(beatmapId <= 0) {
        state->officialDone = true;
        state->officialOk = false;
        tryCompleteHybridFetch(state);
        return;
    }

    const f64 now = Timing::getTimeReal();
    if(const auto it = g_cache.find(beatmapId); it != g_cache.end() && (now - it->second.fetchedAt) < CACHE_TTL_SECONDS) {
        state->officialEntries = it->second.entries;
        state->officialOk = true;
        state->officialDone = true;
        tryCompleteHybridFetch(state);
        return;
    }

    if(now < g_rateLimitedUntil) {
        state->officialDone = true;
        state->officialOk = false;
        state->officialRateLimited = true;
        tryCompleteHybridFetch(state);
        return;
    }

    const std::string url =
        fmt::format("https://osu.ppy.sh/beatmaps/{:d}/scores?mode=osu&type=global&legacy_only=1", beatmapId);

    Mc::Net::RequestOptions options{
        .user_agent = "DesgracadaoOsu",
        .timeout = 8,
        .connect_timeout = 5,
        .flags = Mc::Net::RequestOptions::FOLLOW_REDIRECTS,
        .cancel_token = token,
    };
    options.headers["Accept"] = "application/json";

    networkHandler->httpRequestAsync(url, std::move(options), [state, beatmapId](const Mc::Net::Response &resp) {
        if(state->gen != g_generation) return;

        if(resp.response_code == 429) {
            g_rateLimitedUntil = Timing::getTimeReal() + RATE_LIMIT_BACKOFF_SECONDS;
            state->officialRateLimited = true;
            state->officialOk = false;
            state->officialDone = true;
            debugLog("OsuLive: rate-limited (HTTP 429) on beatmap {:d}", beatmapId);
            tryCompleteHybridFetch(state);
            return;
        }

        if(resp.success && resp.response_code >= 200 && resp.response_code < 300) {
            auto *map = db->getBeatmapDifficulty(state->mapHash);
            ParseResult parsed = parseOsuLiveScoresJson(resp.text(), state->mapHash, map);
            if(parsed.ok) {
                pruneCacheIfNeeded();
                g_cache[beatmapId] = CacheEntry{.fetchedAt = Timing::getTimeReal(), .entries = parsed.entries};
                state->officialEntries = std::move(parsed.entries);
                state->officialOk = true;
            } else {
                debugLog("OsuLive: failed to parse JSON for beatmap {:d}", beatmapId);
            }
        } else {
            debugLog("OsuLive: HTTP request failed for beatmap {:d} (code={}, err={})", beatmapId,
                     resp.response_code, resp.error_msg);
        }

        state->officialDone = true;
        tryCompleteHybridFetch(state);
    });
}

void startHybridFetch(const DebouncedRequest &req) {
    g_cancelSource.request_stop();
    g_cancelSource = {};
    const Sync::stop_token token = g_cancelSource.get_token();
    const u64 gen = ++g_generation;

    auto state = std::make_shared<HybridFetchState>();
    state->gen = gen;
    state->mapHash = req.mapHash;
    state->beatmapId = req.beatmapId;
    state->countryOnly = req.countryOnly;

    const bool fetchServer =
        BanchoState::is_online() && !BanchoState::endpoint.empty() && BanchoState::endpoint != "ppy.sh";
    if(fetchServer) {
        state->serverEndpoint = BanchoState::endpoint;
    } else {
        state->serverDone = true;
    }

    const bool deferOfficialUntilServerResolvesId = (req.beatmapId <= 0 && fetchServer);
    if(!deferOfficialUntilServerResolvesId) {
        fireOfficialRequest(state, req.beatmapId, token);
    }

    if(fetchServer) {
        std::string url = "osu." + BanchoState::endpoint;
        url.append("/web/osu-osz2-getscores.php?m=0&s=0&vv=4&a=0&h=");
        url.append("&v=");
        url.push_back(req.countryOnly ? '4' : '1');
        std::string mapFilename = env->getFileNameFromFilePath(req.filePath);
        url.append(fmt::format("&f={}", Mc::Net::urlEncode(mapFilename)));
        url.append(fmt::format("&c={}", req.mapHash));
        url.append(fmt::format("&i={}", req.setId));
        url.append(fmt::format("&mods={}", static_cast<u32>(ui->getModSelector()->getModFlags())));
        BANCHO::Api::append_auth_params(url, "us", "ha");

        Mc::Net::RequestOptions options{
            .user_agent = "osu!",
            .timeout = 6,
            .connect_timeout = 5,
            .cancel_token = token,
        };

        networkHandler->httpRequestAsync(
            url, std::move(options),
            [state, deferOfficialUntilServerResolvesId, token](const Mc::Net::Response &resp) {
                if(state->gen != g_generation) return;

                i32 resolvedBeatmapId = state->beatmapId;
                if(resp.success) {
                    BANCHO::Leaderboard::OnlineMapInfo info{};
                    state->serverLb =
                        BANCHO::Leaderboard::parse_leaderboard_body(state->mapHash, resp.text(), &info);
                    if(resolvedBeatmapId <= 0 && info.beatmap_id > 0) {
                        resolvedBeatmapId = static_cast<i32>(info.beatmap_id);
                        state->beatmapId = resolvedBeatmapId;
                    }
                }
                state->serverDone = true;

                if(deferOfficialUntilServerResolvesId) {
                    fireOfficialRequest(state, resolvedBeatmapId, token);
                } else {
                    tryCompleteHybridFetch(state);
                }
            });
    }
}

}  // namespace

bool isGlobalFilter(std::string_view filter) { return filter == FILTER_GLOBAL; }

bool isCountryFilter(std::string_view filter) { return filter == FILTER_COUNTRY; }

bool isOsuLiveFilter(std::string_view filter) { return isGlobalFilter(filter) || isCountryFilter(filter); }

std::string banchoCountryIdToIso2(u8 countryId) {
    if(countryId >= BANCHO_COUNTRY_ISO2.size()) return {};
    const std::string_view cc = BANCHO_COUNTRY_ISO2[countryId];
    if(cc.size() != 2 || cc == "XX" || cc == "A2" || cc == "O1") return {};
    return std::string{cc};
}

i64 parseIso8601Utc(std::string_view iso) {
    // Expected format: YYYY-MM-DDTHH:MM:SSZ (or with fractional seconds / offset ignored cleanly)
    if(iso.size() < 19) return 0;
    if(iso[4] != '-' || iso[7] != '-' || (iso[10] != 'T' && iso[10] != ' ') || iso[13] != ':' || iso[16] != ':') {
        return 0;
    }

    auto parseDigits = [&](size_t pos, size_t len, int &out) -> bool {
        int val = 0;
        for(size_t i = 0; i < len; i++) {
            const char ch = iso[pos + i];
            if(ch < '0' || ch > '9') return false;
            val = val * 10 + (ch - '0');
        }
        out = val;
        return true;
    };

    int year = 0, month = 0, day = 0, hour = 0, minute = 0, second = 0;
    if(!parseDigits(0, 4, year) || !parseDigits(5, 2, month) || !parseDigits(8, 2, day) || !parseDigits(11, 2, hour) ||
       !parseDigits(14, 2, minute) || !parseDigits(17, 2, second)) {
        return 0;
    }
    if(year < 1970 || month < 1 || month > 12 || day < 1 || day > 31 || hour > 23 || minute > 59 || second > 60) {
        return 0;
    }

    const i64 days = daysFromCivil(year, static_cast<unsigned>(month), static_cast<unsigned>(day));
    return days * 86400 + static_cast<i64>(hour) * 3600 + static_cast<i64>(minute) * 60 + static_cast<i64>(second);
}

ParseResult parseOsuLiveScoresJson(std::string_view jsonBody, const MD5Hash &beatmapHash, const DatabaseBeatmap *map) {
    ParseResult result;
    if(jsonBody.empty()) return result;

    rapidjson::Document doc;
    doc.Parse<rapidjson::kParseIterativeFlag>(jsonBody.data(), jsonBody.size());
    if(doc.HasParseError() || !doc.IsObject()) return result;

    const auto &scoresArr = jsonGet(doc, "scores");
    if(!scoresArr.IsArray()) return result;

    result.ok = true;
    result.entries.reserve(scoresArr.Size());

    for(const auto &item : scoresArr.GetArray()) {
        if(!item.IsObject()) continue;

        OsuLiveScoreEntry entry;
        auto &sc = entry.score;
        sc.is_online_score = true;
        sc.passed = true;
        sc.server = "ppy.sh";
        sc.client = "osu-live";
        sc.beatmap_hash = beatmapHash;
        sc.map = map;

        const i64 webId = jsonInt64(jsonGet(item, "id"), 0);
        const i64 legacyId = jsonInt64(jsonGet(item, "legacy_score_id"), 0);
        sc.bancho_score_id = (webId > 0) ? webId : legacyId;
        sc.is_legacy_score_id = (webId <= 0 && legacyId > 0);
        sc.is_online_replay_available = (sc.bancho_score_id > 0);

        u64 totalScore = jsonUint64(jsonGet(item, "legacy_total_score"), 0);
        if(totalScore == 0) totalScore = jsonUint64(jsonGet(item, "classic_total_score"), 0);
        if(totalScore == 0) totalScore = jsonUint64(jsonGet(item, "total_score"), 0);
        sc.score = totalScore;

        sc.comboMax = static_cast<int>(jsonInt64(jsonGet(item, "max_combo"), 0));

        const auto &legacyPerfect = jsonGet(item, "legacy_perfect");
        const auto &isPerfectCombo = jsonGet(item, "is_perfect_combo");
        sc.perfect = legacyPerfect.IsBool() ? legacyPerfect.GetBool()
                                            : (isPerfectCombo.IsBool() && isPerfectCombo.GetBool());

        const auto &stats = jsonGet(item, "statistics");
        if(stats.IsObject()) {
            const auto &great = jsonGet(stats, "great");
            const auto &ok = jsonGet(stats, "ok");
            const auto &meh = jsonGet(stats, "meh");
            const auto &miss = jsonGet(stats, "miss");

            sc.num300s = static_cast<int>(great.IsNumber() ? jsonInt64(great) : jsonInt64(jsonGet(stats, "count_300")));
            sc.num100s = static_cast<int>(ok.IsNumber() ? jsonInt64(ok) : jsonInt64(jsonGet(stats, "count_100")));
            sc.num50s = static_cast<int>(meh.IsNumber() ? jsonInt64(meh) : jsonInt64(jsonGet(stats, "count_50")));
            sc.numMisses = static_cast<int>(miss.IsNumber() ? jsonInt64(miss) : jsonInt64(jsonGet(stats, "count_miss")));
        }

        sc.mods = parseOsuWebMods(jsonGet(item, "mods"));
        sc.unix_timestamp = parseIso8601Utc(jsonStr(jsonGet(item, "ended_at")));

        const auto &ppVal = jsonGet(item, "pp");
        if(ppVal.IsNumber() && ppVal.GetDouble() > 0.0) {
            sc.ppv2_score = static_cast<float>(ppVal.GetDouble());
            sc.ppv2_version = neomod::DiffCalc::PP_ALGORITHM_VERSION;
        }

        const auto &user = jsonGet(item, "user");
        if(user.IsObject()) {
            sc.playerName = std::string{jsonStr(jsonGet(user, "username"))};
            sc.player_id = static_cast<i32>(jsonInt64(jsonGet(user, "id"), 0));
            std::string_view cc = jsonStr(jsonGet(user, "country_code"));
            if(cc.empty()) {
                const auto &countryObj = jsonGet(user, "country");
                if(countryObj.IsObject()) cc = jsonStr(jsonGet(countryObj, "code"));
            }
            if(cc.size() == 2) entry.country_code = toUpperAscii(cc);
        } else {
            sc.player_id = static_cast<i32>(jsonInt64(jsonGet(item, "user_id"), 0));
        }

        if(sc.playerName.empty()) continue;
        result.entries.push_back(std::move(entry));
    }

    return result;
}

OnlineLeaderboard buildMergedLeaderboard(const std::vector<OsuLiveScoreEntry> &officialEntries,
                                         const OnlineLeaderboard &serverLb, bool countryOnly,
                                         std::string_view selfCountryCode, i32 selfUid,
                                         std::string_view serverEndpoint, bool officialAvailable, bool rateLimited) {
    OnlineLeaderboard out;
    out.ranked_status = serverLb.ranked_status;

    const std::string targetCountry = toUpperAscii(selfCountryCode);

    // 1. Collect matching official osu!live scores
    std::vector<FinishedScore> merged;
    merged.reserve(officialEntries.size() + serverLb.scores.size() + 1);
    for(const auto &entry : officialEntries) {
        if(countryOnly) {
            if(targetCountry.empty()) continue;
            if(toUpperAscii(entry.country_code) != targetCountry) continue;
        }
        merged.push_back(entry.score);
    }

    // 2. Collect connected server scores (deduplicated) + server Personal Best if missing
    auto addServerScore = [&](FinishedScore sc) {
        if(sc.server.empty() && !serverEndpoint.empty()) sc.server = std::string{serverEndpoint};
        sc.is_online_score = true;
        const bool dup = std::any_of(merged.begin(), merged.end(), [&](const FinishedScore &existing) {
            return existing.server == sc.server && existing.player_id == sc.player_id &&
                   existing.bancho_score_id == sc.bancho_score_id && existing.score == sc.score;
        });
        if(!dup) merged.push_back(std::move(sc));
    };

    for(const auto &sc : serverLb.scores) {
        addServerScore(sc);
    }
    if(serverLb.personal_best) {
        addServerScore(*serverLb.personal_best);
    }

    // 3. Sort descending by score (classic osu! Top 50 ordering), tie-break earlier timestamp first
    std::stable_sort(merged.begin(), merged.end(), [](const FinishedScore &a, const FinishedScore &b) {
        if(a.score != b.score) return a.score > b.score;
        return a.unix_timestamp < b.unix_timestamp;
    });

    if(merged.size() > MAX_LEADERBOARD_SCORES) {
        merged.resize(MAX_LEADERBOARD_SCORES);
    }

    // 4. Preserve user's own Personal Best from connected server & compute its rank in merged Top 50
    if(serverLb.personal_best) {
        FinishedScore pb = *serverLb.personal_best;
        if(pb.server.empty() && !serverEndpoint.empty()) pb.server = std::string{serverEndpoint};
        pb.is_online_score = true;

        i32 mergedRank = 0;
        for(size_t i = 0; i < merged.size(); i++) {
            const auto &s = merged[i];
            if(s.server == pb.server &&
               ((selfUid > 0 && s.player_id == selfUid) || (s.player_id == pb.player_id && s.score == pb.score))) {
                mergedRank = static_cast<i32>(i + 1);
                break;
            }
        }
        out.personal_best = std::move(pb);
        out.personal_best_rank = (mergedRank > 0) ? mergedRank : serverLb.personal_best_rank;
    }

    out.scores = std::move(merged);

    // 5. Status badge & empty-state messages
    if(countryOnly) {
        if(targetCountry.empty()) {
            out.custom_badge_text = "OSU!LIVE COUNTRY - LOG IN FOR REGION";
            out.custom_badge_rgb = 0xF59E0B;
            out.custom_empty_text = "Log in to detect your region for Country (osu!live)";
        } else if(rateLimited) {
            out.custom_badge_text = fmt::format("OSU!LIVE ({}) RATE LIMITED - SERVER ONLY", targetCountry);
            out.custom_badge_rgb = 0xF59E0B;
            out.custom_empty_text = fmt::format("osu!live rate-limited; no {} server scores yet", targetCountry);
        } else if(!officialAvailable) {
            out.custom_badge_text = fmt::format("OSU!LIVE ({}) UNAVAILABLE - SERVER ONLY", targetCountry);
            out.custom_badge_rgb = 0x94A3B8;
            out.custom_empty_text = fmt::format("No {} scores available on server", targetCountry);
        } else {
            out.custom_badge_text =
                serverEndpoint.empty()
                    ? fmt::format("OSU!LIVE ({}) - FROM TOP 50 GLOBAL", targetCountry)
                    : fmt::format("OSU!LIVE ({}) - TOP 50 + {}", targetCountry, toUpperAscii(serverEndpoint));
            out.custom_badge_rgb = 0x4ADE80;
            out.custom_empty_text = fmt::format("No {} scores in osu!live Top 50 or server", targetCountry);
        }
    } else {
        if(rateLimited) {
            out.custom_badge_text = "OSU!LIVE RATE LIMITED - SERVER ONLY";
            out.custom_badge_rgb = 0xF59E0B;
            out.custom_empty_text = "osu!live temporarily rate-limited (try again shortly)";
        } else if(!officialAvailable) {
            out.custom_badge_text =
                serverEndpoint.empty() ? "OSU!LIVE UNAVAILABLE" : fmt::format("OSU!LIVE N/A - {}", toUpperAscii(serverEndpoint));
            out.custom_badge_rgb = 0x94A3B8;
            out.custom_empty_text = "No osu!live scores found for this beatmap";
        } else {
            out.custom_badge_text =
                serverEndpoint.empty() ? "OSU!LIVE GLOBAL TOP 50"
                                       : fmt::format("OSU!LIVE + {}", toUpperAscii(serverEndpoint));
            out.custom_badge_rgb = 0xFF66AA;
            out.custom_empty_text = "No records set on osu!live";
        }
    }

    return out;
}

std::string getSelfCountryCode() {
    if(!BanchoState::is_online()) return {};

    // Prefer exact ISO-2 from /api/v2/players/{uid} cached by BanchoAdmin
    if(std::string fromApi = BanchoAdmin::getSelfCountryCode(); !fromApi.empty()) {
        return fromApi;
    }

    // Fallback: Bancho presence packet numeric country ID
    if(const UserInfo *self = BANCHO::User::try_get_user_info(BanchoState::get_uid(), false)) {
        if(std::string fromBancho = banchoCountryIdToIso2(self->country); !fromBancho.empty()) {
            return fromBancho;
        }
    }
    return {};
}

void fetch_leaderboard(const DatabaseBeatmap *beatmap, bool countryOnly) {
    if(!beatmap) return;

    g_cancelSource.request_stop();
    g_cancelSource = {};
    ++g_generation;

    DebouncedRequest req;
    req.active = true;
    req.mapHash = beatmap->getMD5();
    req.beatmapId = beatmap->getID();
    req.setId = beatmap->getSetID();
    req.filePath = beatmap->getFilePath();
    req.countryOnly = countryOnly;

    // Instant path if we already have a fresh official cache entry for this beatmap_id
    const f64 now = Timing::getTimeReal();
    if(req.beatmapId > 0) {
        if(const auto it = g_cache.find(req.beatmapId);
           it != g_cache.end() && (now - it->second.fetchedAt) < CACHE_TTL_SECONDS) {
            g_pending.active = false;
            startHybridFetch(req);
            return;
        }
    }

    req.readyTime = now + DEBOUNCE_SECONDS;
    g_pending = std::move(req);
}

void tick() {
    if(!g_pending.active) return;
    if(Timing::getTimeReal() < g_pending.readyTime) return;

    DebouncedRequest req = std::move(g_pending);
    g_pending.active = false;
    startHybridFetch(req);
}

void cancel() {
    g_pending.active = false;
    g_cancelSource.request_stop();
    g_cancelSource = {};
    ++g_generation;
}

void clearCache() { g_cache.clear(); }

}  // namespace OsuLive
