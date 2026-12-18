#include "BanchoAdmin.h"

#include "Bancho.h"
#include "BanchoNetworking.h"
#include "BanchoProtocol.h"
#include "BanchoUsers.h"
#include "NetworkHandler.h"
#include "Logging.h"

#include <fmt/format.h>
#include <rapidjson/document.h>

#include <cctype>
#include <mutex>

namespace BanchoAdmin {

namespace {
std::mutex g_selfPrivMutex;
u32 g_selfPriv{0};
bool g_selfPrivLoaded{false};
i32 g_selfPrivUid{0};
std::string g_selfPrivEndpoint{};
std::string g_selfCountry{};
}  // namespace

std::string sanitizeBanchoUsername(std::string_view username) {
    std::string out{username};
    for(char &c : out) {
        if(c == ' ') c = '_';
    }
    return out;
}

std::string formatNowPlayingAction(std::string_view domain, i32 setId, i32 beatmapId, std::string_view modeStr,
                                   std::string_view artist, std::string_view title, std::string_view version) {
    return fmt::format("\x01" "ACTION is listening to [https://osu.{:s}/beatmapsets/{:d}#/{:s}/{:d} {:s} - {:s} [{:s}]]\x01",
                       domain, setId, modeStr, beatmapId, artist, title, version);
}

std::string formatMapCommand(std::string_view status, std::string_view scope) {
    return fmt::format("!map {:s} {:s}", status, scope);
}

std::string formatPrivCommand(bool add, std::string_view safeName, std::string_view role) {
    return fmt::format("{:s} {:s} {:s}", add ? "!addpriv" : "!rmpriv", safeName, role);
}

std::string formatSilenceCommand(std::string_view safeName, std::string_view duration, std::string_view reason) {
    return fmt::format("!silence {:s} {:s} {:s}", safeName, duration, reason);
}

std::string formatUnsilenceCommand(std::string_view safeName, std::string_view reason) {
    return fmt::format("!unsilence {:s} {:s}", safeName, reason);
}

std::string formatRestrictCommand(bool restrictUser, std::string_view safeName, std::string_view reason) {
    return fmt::format("{:s} {:s} {:s}", restrictUser ? "!restrict" : "!unrestrict", safeName, reason);
}

PlayerPrivInfo parsePlayerPrivJson(std::string_view jsonBody) {
    PlayerPrivInfo info;
    rapidjson::Document doc;
    doc.Parse(jsonBody.data(), jsonBody.size());
    if(doc.HasParseError() || !doc.IsObject()) {
        info.error = "Invalid JSON response";
        return info;
    }

    if(doc.HasMember("status") && doc["status"].IsString()) {
        std::string_view st = doc["status"].GetString();
        if(st != "success") {
            info.error = "API returned non-success status";
            return info;
        }
    }

    if(!doc.HasMember("data") || !doc["data"].IsObject()) {
        info.error = "Missing data object";
        return info;
    }

    const auto &data = doc["data"];
    if(data.HasMember("id") && data["id"].IsInt()) info.id = data["id"].GetInt();
    if(data.HasMember("name") && data["name"].IsString()) info.name = data["name"].GetString();
    if(data.HasMember("safe_name") && data["safe_name"].IsString()) info.safeName = data["safe_name"].GetString();
    if(data.HasMember("country") && data["country"].IsString()) {
        std::string cc = data["country"].GetString();
        for(char &c : cc) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
        if(cc.size() == 2 && cc != "XX") info.country = std::move(cc);
    }
    if(data.HasMember("priv") && data["priv"].IsUint()) {
        info.priv = data["priv"].GetUint();
    } else if(data.HasMember("priv") && data["priv"].IsInt64()) {
        info.priv = static_cast<u32>(data["priv"].GetInt64());
    }
    if(data.HasMember("silence_end") && data["silence_end"].IsInt64()) {
        info.silenceEnd = data["silence_end"].GetInt64();
    }

    if(info.safeName.empty() && !info.name.empty()) {
        info.safeName = sanitizeBanchoUsername(info.name);
    }

    info.valid = true;
    return info;
}

void clearSelfPrivileges() {
    std::scoped_lock lock(g_selfPrivMutex);
    g_selfPriv = 0;
    g_selfPrivLoaded = false;
    g_selfPrivUid = 0;
    g_selfPrivEndpoint.clear();
    g_selfCountry.clear();
}

void refreshSelfPrivileges() {
    if(!BanchoState::is_online()) return;
    const i32 uid = BanchoState::get_uid();
    if(uid <= 0 || BanchoState::endpoint.empty()) return;

    {
        std::scoped_lock lock(g_selfPrivMutex);
        if(g_selfPrivLoaded && g_selfPrivUid == uid && g_selfPrivEndpoint == BanchoState::endpoint) {
            return;
        }
        g_selfPrivUid = uid;
        g_selfPrivEndpoint = BanchoState::endpoint;
        g_selfPrivLoaded = false;
    }

    const std::string endpointCopy = BanchoState::endpoint;
    fetchPlayerPrivileges(std::to_string(uid), [uid, endpointCopy](PlayerPrivInfo info) {
        if(!info.valid) return;
        std::scoped_lock lock(g_selfPrivMutex);
        if(g_selfPrivUid == uid && g_selfPrivEndpoint == endpointCopy) {
            g_selfPriv = info.priv;
            g_selfCountry = info.country;
            g_selfPrivLoaded = true;
        }
    });
}

u32 getEffectiveSelfPriv() {
    if(!BanchoState::is_online()) return 0;
    {
        std::scoped_lock lock(g_selfPrivMutex);
        if(g_selfPrivLoaded) return g_selfPriv;
    }

    // Fallback to Bancho ClientPrivileges if API hasn't responded yet
    u32 fallback = 0;
    const UserInfo *self = BANCHO::User::get_user_info(BanchoState::get_uid(), false);
    if(self) {
        const u8 p = self->privileges;
        if(p & static_cast<u8>(Privileges::NOMINATOR)) fallback |= PRIV_NOMINATOR;
        if(p & static_cast<u8>(Privileges::OWNER)) fallback |= PRIV_ADMINISTRATOR;
        if(p & static_cast<u8>(Privileges::DEVELOPER)) fallback |= PRIV_DEVELOPER;
        if(p & static_cast<u8>(Privileges::TOURNAMENT_STAFF)) fallback |= PRIV_TOURNEY_MANAGER;
    }
    return fallback;
}

bool canManageUserPermissionsForPriv(u32 priv) {
    return (priv & (PRIV_MODERATOR | PRIV_ADMINISTRATOR | PRIV_DEVELOPER)) != 0;
}

bool canManageBeatmapStatusForPriv(u32 priv) {
    return (priv & (PRIV_NOMINATOR | PRIV_MODERATOR | PRIV_ADMINISTRATOR | PRIV_DEVELOPER)) != 0;
}

bool canManageUserPermissions() {
    if(!BanchoState::is_online()) return false;
    {
        std::scoped_lock lock(g_selfPrivMutex);
        if(g_selfPrivLoaded) return canManageUserPermissionsForPriv(g_selfPriv);
    }
    // Fallback ONLY if API hasn't loaded: OWNER (8) | DEVELOPER (16)
    const UserInfo *self = BANCHO::User::get_user_info(BanchoState::get_uid(), false);
    if(!self) return false;
    const u8 p = self->privileges;
    return (p & (static_cast<u8>(Privileges::OWNER) | static_cast<u8>(Privileges::DEVELOPER))) != 0;
}

bool canManageBeatmapStatus() {
    if(!BanchoState::is_online()) return false;
    {
        std::scoped_lock lock(g_selfPrivMutex);
        if(g_selfPrivLoaded) return canManageBeatmapStatusForPriv(g_selfPriv);
    }
    // Fallback ONLY if API hasn't loaded: NOMINATOR (2) | OWNER (8) | DEVELOPER (16)
    const UserInfo *self = BANCHO::User::get_user_info(BanchoState::get_uid(), false);
    if(!self) return false;
    const u8 p = self->privileges;
    return (p & (static_cast<u8>(Privileges::NOMINATOR) | static_cast<u8>(Privileges::OWNER) |
                 static_cast<u8>(Privileges::DEVELOPER))) != 0;
}

std::string getSelfCountryCode() {
    if(!BanchoState::is_online()) return {};
    std::scoped_lock lock(g_selfPrivMutex);
    return g_selfCountry;
}

void fetchPlayerPrivileges(std::string_view idOrName, std::function<void(PlayerPrivInfo)> callback) {
    if(!networkHandler || BanchoState::endpoint.empty()) {
        if(callback) callback(PlayerPrivInfo{.valid = false, .error = "Offline"});
        return;
    }

    const std::string encoded = Mc::Net::urlEncode(idOrName);
    const std::string url = fmt::format("https://{:s}/api/v2/players/{:s}", BanchoState::endpoint, encoded);
    Mc::Net::RequestOptions opts;
    opts.timeout = 8;
    opts.flags = Mc::Net::RequestOptions::FOLLOW_REDIRECTS;
    networkHandler->httpRequestAsync(url, std::move(opts), [cb = std::move(callback)](Mc::Net::Response resp) {
        if(!cb) return;
        if(!resp.success || resp.response_code < 200 || resp.response_code >= 300) {
            cb(PlayerPrivInfo{.valid = false, .error = fmt::format("HTTP error {:d}", resp.response_code)});
            return;
        }
        cb(parsePlayerPrivJson(resp.text()));
    });
}

bool sendBanchoBotPM(std::string_view message) {
    if(!BanchoState::is_online()) return false;

    Packet packet;
    packet.id = OUTP_SEND_PRIVATE_MESSAGE;
    packet.write_string(BanchoState::get_username());
    packet.write_string(std::string{message});
    packet.write_string("BanchoBot");
    packet.write<i32>(BanchoState::get_uid());
    BANCHO::Net::send_packet(packet);
    return true;
}

}  // namespace BanchoAdmin
