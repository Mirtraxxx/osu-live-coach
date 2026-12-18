#include "OsuLiveLeaderboardTest.h"

#include "Engine.h"
#include "OsuLiveLeaderboard.h"

#include <cassert>

namespace Mc::Tests {

OsuLiveLeaderboardTest::OsuLiveLeaderboardTest() : App() {
    // 1. Country ID lookup
    assert(OsuLive::banchoCountryIdToIso2(31) == "BR");
    assert(OsuLive::banchoCountryIdToIso2(225) == "US");
    assert(OsuLive::banchoCountryIdToIso2(38) == "CA");
    assert(OsuLive::banchoCountryIdToIso2(0).empty());
    assert(OsuLive::banchoCountryIdToIso2(255).empty());

    // 2. ISO-8601 UTC parsing
    assert(OsuLive::parseIso8601Utc("1970-01-01T00:00:00Z") == 0);
    assert(OsuLive::parseIso8601Utc("2018-12-20T12:03:46Z") == 1545307426);
    assert(OsuLive::parseIso8601Utc("invalid") == 0);

    // 3. Official osu.ppy.sh JSON parsing
    constexpr std::string_view sampleJson = R"({
        "scores": [
            {
                "id": 697640906,
                "legacy_score_id": 2697019559,
                "legacy_total_score": 45729908,
                "classic_total_score": 31498028,
                "max_combo": 1431,
                "legacy_perfect": true,
                "ended_at": "2018-12-20T12:03:46Z",
                "has_replay": true,
                "pp": 481.748,
                "mods": [{"acronym": "HR"}, {"acronym": "HD"}, {"acronym": "CL"}],
                "statistics": {"great": 929, "ok": 2},
                "user": {"id": 6304246, "username": "puppy", "country_code": "CA"}
            },
            {
                "id": 700000001,
                "legacy_total_score": 40000000,
                "max_combo": 1200,
                "legacy_perfect": false,
                "ended_at": "2024-05-01T00:00:00Z",
                "has_replay": true,
                "pp": null,
                "mods": [{"acronym": "DT"}],
                "statistics": {"great": 900, "ok": 20, "meh": 5, "miss": 1},
                "user": {"id": 1001, "username": "br_pro", "country_code": "br"}
            }
        ]
    })";

    MD5Hash hash;
    const auto parsed = OsuLive::parseOsuLiveScoresJson(sampleJson, hash, nullptr);
    assert(parsed.ok);
    assert(parsed.entries.size() == 2);
    assert(parsed.entries[0].score.server == "ppy.sh");
    assert(parsed.entries[0].score.playerName == "puppy");
    assert(parsed.entries[0].score.score == 45729908);
    assert(parsed.entries[0].score.bancho_score_id == 697640906);
    assert(parsed.entries[0].score.num300s == 929);
    assert(parsed.entries[0].score.num100s == 2);
    assert(parsed.entries[0].score.mods.has(ModFlags::HardRock));
    assert(parsed.entries[0].score.mods.has(ModFlags::Hidden));
    assert(parsed.entries[0].country_code == "CA");
    assert(parsed.entries[1].country_code == "BR");
    assert(parsed.entries[1].score.mods.speed == 1.5f);

    // 4. Global merge: server score in Top 50 is merged & sorted, preserving server tag and PB rank
    OnlineLeaderboard serverLb;
    FinishedScore myScore;
    myScore.playerName = "daSilva7Sacana";
    myScore.player_id = 4;
    myScore.score = 42000000;
    myScore.bancho_score_id = 77;
    myScore.server = "desgracadaoosu.games";
    myScore.is_online_score = true;
    serverLb.scores.push_back(myScore);
    serverLb.personal_best = myScore;
    serverLb.personal_best_rank = 1;

    const auto mergedGlobal = OsuLive::buildMergedLeaderboard(
        parsed.entries, serverLb, false, "BR", 4, "desgracadaoosu.games", true, false);
    assert(mergedGlobal.scores.size() == 3);
    assert(mergedGlobal.scores[0].playerName == "puppy");
    assert(mergedGlobal.scores[1].playerName == "daSilva7Sacana");
    assert(mergedGlobal.scores[1].server == "desgracadaoosu.games");
    assert(mergedGlobal.scores[2].playerName == "br_pro");
    assert(mergedGlobal.personal_best.has_value());
    assert(mergedGlobal.personal_best_rank == 2);

    // 5. Country merge: only BR official scores + BR server scores
    const auto mergedCountry = OsuLive::buildMergedLeaderboard(
        parsed.entries, serverLb, true, "BR", 4, "desgracadaoosu.games", true, false);
    assert(mergedCountry.scores.size() == 2);
    assert(mergedCountry.scores[0].playerName == "daSilva7Sacana");
    assert(mergedCountry.scores[1].playerName == "br_pro");
    assert(mergedCountry.personal_best_rank == 1);
    assert(mergedCountry.custom_badge_text.find("BR") != std::string::npos);

    engine->shutdown();
}

}  // namespace Mc::Tests
