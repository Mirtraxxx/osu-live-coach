#include "BanchoAdminTest.h"

#include "BanchoAdmin.h"
#include "Engine.h"

#include <cassert>

namespace Mc::Tests {

BanchoAdminTest::BanchoAdminTest() : App() {
    // 1. Username sanitization (spaces -> underscores)
    assert(BanchoAdmin::sanitizeBanchoUsername("rED dRAGON") == "rED_dRAGON");
    assert(BanchoAdmin::sanitizeBanchoUsername("PlayerOne") == "PlayerOne");

    // 2. /np ACTION formatting for bancho.py NOW_PLAYING_RGX
    const std::string np = BanchoAdmin::formatNowPlayingAction(
        "desgracadaoosu.games", 12345, 67890, "osu", "xi", "FREEDOM DiVE", "FOUR DIMENSIONS");
    assert(np ==
           "\x01" "ACTION is listening to [https://osu.desgracadaoosu.games/beatmapsets/12345#/osu/67890 "
           "xi - FREEDOM DiVE [FOUR DIMENSIONS]]\x01");

    // 3. BanchoBot command formatters
    assert(BanchoAdmin::formatMapCommand("rank", "set") == "!map rank set");
    assert(BanchoAdmin::formatPrivCommand(true, "rED_dRAGON", "nominator") == "!addpriv rED_dRAGON nominator");
    assert(BanchoAdmin::formatPrivCommand(false, "rED_dRAGON", "mod") == "!rmpriv rED_dRAGON mod");
    assert(BanchoAdmin::formatSilenceCommand("rED_dRAGON", "1h", "in-game") == "!silence rED_dRAGON 1h in-game");
    assert(BanchoAdmin::formatUnsilenceCommand("rED_dRAGON", "in-game") == "!unsilence rED_dRAGON in-game");
    assert(BanchoAdmin::formatRestrictCommand(true, "rED_dRAGON", "in-game") == "!restrict rED_dRAGON in-game");
    assert(BanchoAdmin::formatRestrictCommand(false, "rED_dRAGON", "in-game") == "!unrestrict rED_dRAGON in-game");

    // 4. JSON parsing for /api/v2/players/{id}
    const auto info = BanchoAdmin::parsePlayerPrivJson(
        R"({"status":"success","data":{"id":4,"name":"rED dRAGON","safe_name":"rED_dRAGON","country":"br","priv":31751,"silence_end":0}})");
    assert(info.valid);
    assert(info.id == 4);
    assert(info.safeName == "rED_dRAGON");
    assert(info.country == "BR");
    assert(info.priv == 31751u);
    assert(!info.isRestricted());
    assert(!info.isSilenced(1700000000));

    const auto restrictedInfo = BanchoAdmin::parsePlayerPrivJson(
        R"({"status":"success","data":{"id":5,"name":"BadUser","priv":0,"silence_end":2000000000}})");
    assert(restrictedInfo.valid);
    assert(restrictedInfo.isRestricted());
    assert(restrictedInfo.isSilenced(1700000000));

    // 5. Strict visibility checks
    assert(!BanchoAdmin::canManageUserPermissionsForPriv(0));
    assert(!BanchoAdmin::canManageBeatmapStatusForPriv(0));
    assert(!BanchoAdmin::canManageUserPermissionsForPriv(BanchoAdmin::PRIV_UNRESTRICTED | BanchoAdmin::PRIV_VERIFIED));
    assert(!BanchoAdmin::canManageBeatmapStatusForPriv(BanchoAdmin::PRIV_UNRESTRICTED | BanchoAdmin::PRIV_VERIFIED));
    // Nominator-only: can manage beatmap status, CANNOT manage user permissions
    assert(!BanchoAdmin::canManageUserPermissionsForPriv(BanchoAdmin::PRIV_NOMINATOR));
    assert(BanchoAdmin::canManageBeatmapStatusForPriv(BanchoAdmin::PRIV_NOMINATOR));
    // Moderator / Admin / Developer: can manage both
    assert(BanchoAdmin::canManageUserPermissionsForPriv(BanchoAdmin::PRIV_MODERATOR));
    assert(BanchoAdmin::canManageBeatmapStatusForPriv(BanchoAdmin::PRIV_MODERATOR));
    assert(BanchoAdmin::canManageUserPermissionsForPriv(BanchoAdmin::PRIV_ADMINISTRATOR));
    assert(BanchoAdmin::canManageBeatmapStatusForPriv(BanchoAdmin::PRIV_ADMINISTRATOR));
    assert(BanchoAdmin::canManageUserPermissionsForPriv(BanchoAdmin::PRIV_DEVELOPER));
    assert(BanchoAdmin::canManageBeatmapStatusForPriv(BanchoAdmin::PRIV_DEVELOPER));

    engine->shutdown();
}

}  // namespace Mc::Tests
