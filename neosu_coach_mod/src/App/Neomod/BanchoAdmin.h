#pragma once

#include "MD5Hash.h"
#include "types.h"

#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace BanchoAdmin {

// bancho.py privilege bitmask (GET /api/v2/players/{id} -> data.priv)
enum BanchoPyPriv : u32 {
    PRIV_UNRESTRICTED    = 1u << 0,   // 1
    PRIV_VERIFIED        = 1u << 1,   // 2
    PRIV_WHITELISTED     = 1u << 2,   // 4
    PRIV_TOURNEY_MANAGER = 1u << 10,  // 1024
    PRIV_NOMINATOR       = 1u << 11,  // 2048
    PRIV_MODERATOR       = 1u << 12,  // 4096
    PRIV_ADMINISTRATOR   = 1u << 13,  // 8192
    PRIV_DEVELOPER       = 1u << 14,  // 16384
};

struct RoleInfo {
    u32 bit;
    const char *label;
    const char *banchoRole;  // argument to !addpriv / !rmpriv
};

inline constexpr RoleInfo ALL_ROLES[] = {
    {PRIV_WHITELISTED,     "Whitelisted",        "whitelisted"},
    {PRIV_TOURNEY_MANAGER, "Tournament Manager", "tournament"},
    {PRIV_NOMINATOR,       "Nominator",          "nominator"},
    {PRIV_MODERATOR,       "Moderator",          "mod"},
    {PRIV_ADMINISTRATOR,   "Administrator",      "admin"},
    {PRIV_DEVELOPER,       "Developer",          "developer"},
};

struct PlayerPrivInfo {
    bool valid{false};
    i32 id{0};
    std::string name{};
    std::string safeName{};
    std::string country{};
    u32 priv{0};
    i64 silenceEnd{0};
    std::string error{};

    [[nodiscard]] bool isRestricted() const { return valid && (priv & PRIV_UNRESTRICTED) == 0; }
    [[nodiscard]] bool isSilenced(i64 nowUnix) const { return valid && silenceEnd > nowUnix; }
};

struct BeatmapTarget {
    MD5Hash md5{};
    i32 setId{0};
    i32 beatmapId{0};
    std::string artist{};
    std::string title{};
    std::string version{};
    std::string modeStr{"osu"};
};

// Pure formatting & parsing helpers (unit-tested)
[[nodiscard]] std::string sanitizeBanchoUsername(std::string_view username);
[[nodiscard]] std::string formatNowPlayingAction(std::string_view domain, i32 setId, i32 beatmapId,
                                                   std::string_view modeStr, std::string_view artist,
                                                   std::string_view title, std::string_view version);
[[nodiscard]] std::string formatMapCommand(std::string_view status, std::string_view scope);
[[nodiscard]] std::string formatPrivCommand(bool add, std::string_view safeName, std::string_view role);
[[nodiscard]] std::string formatSilenceCommand(std::string_view safeName, std::string_view duration,
                                                 std::string_view reason);
[[nodiscard]] std::string formatUnsilenceCommand(std::string_view safeName, std::string_view reason);
[[nodiscard]] std::string formatRestrictCommand(bool restrictUser, std::string_view safeName,
                                                  std::string_view reason);
[[nodiscard]] PlayerPrivInfo parsePlayerPrivJson(std::string_view jsonBody);

// Self privilege cache & Bancho lifecycle hooks
void clearSelfPrivileges();
void refreshSelfPrivileges();
[[nodiscard]] u32 getEffectiveSelfPriv();
[[nodiscard]] bool canManageUserPermissionsForPriv(u32 priv);
[[nodiscard]] bool canManageBeatmapStatusForPriv(u32 priv);
[[nodiscard]] bool canManageUserPermissions();
[[nodiscard]] bool canManageBeatmapStatus();
[[nodiscard]] std::string getSelfCountryCode();

// Network & BanchoBot PM dispatch (non-blocking)
void fetchPlayerPrivileges(std::string_view idOrName, std::function<void(PlayerPrivInfo)> callback);
bool sendBanchoBotPM(std::string_view message);

}  // namespace BanchoAdmin
