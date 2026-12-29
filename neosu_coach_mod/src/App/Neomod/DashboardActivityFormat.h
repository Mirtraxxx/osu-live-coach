#pragma once

#include <array>
#include <cctype>
#include <cstdint>
#include <string>
#include <string_view>

namespace Lazer::DashboardActivity {

enum class Tone : std::uint8_t {
    Away,
    Listening,
    Playing,
    Multiplayer,
    Watching,
    Editing,
    Paused,
};

struct FormattedActivity {
    std::string verb;
    std::string detail;
    Tone tone = Tone::Away;
};

inline bool starts_with_icase(std::string_view s, std::string_view prefix) {
    if(s.size() < prefix.size()) return false;
    for(size_t i = 0; i < prefix.size(); ++i) {
        if(std::tolower(static_cast<unsigned char>(s[i])) != std::tolower(static_cast<unsigned char>(prefix[i]))) {
            return false;
        }
    }
    return true;
}

inline bool equals_icase(std::string_view a, std::string_view b) {
    return a.size() == b.size() && starts_with_icase(a, b);
}

inline std::string clean_info_text(std::string_view raw) {
    std::string out;
    out.reserve(raw.size());
    bool prev_space = true;
    for(char ch : raw) {
        if(ch == '\r' || ch == '\n' || ch == '\t' || ch == ' ') {
            if(!prev_space) {
                out.push_back(' ');
                prev_space = true;
            }
        } else {
            out.push_back(ch);
            prev_space = false;
        }
    }
    while(!out.empty() && out.back() == ' ') out.pop_back();
    return out;
}

// Mirrors osu!lazer OnlineUserPanel.CanSpectate: enabled when user is actively in a play/multi play.
inline constexpr bool can_spectate_action(unsigned action_code, bool is_irc_user) noexcept {
    if(is_irc_user) return false;
    return action_code == 2 /* PLAYING */ || action_code == 12 /* MULTIPLAYING */ || action_code == 10 /* PAUSED */;
}

// Standard Bancho country ID -> ISO 3166-1 alpha-2 code (osu! / bancho.py table).
inline constexpr std::string_view bancho_country_code(std::uint8_t country_id) noexcept {
    constexpr std::array<std::string_view, 254> kCodes = {
        "",   "AP", "EU", "AD", "AE", "AF", "AG", "AI", "AL", "AM", "AN", "AO", "AQ", "AR", "AS", "AT", "AU", "AW",
        "AZ", "BA", "BB", "BD", "BE", "BF", "BG", "BH", "BI", "BJ", "BM", "BN", "BO", "BR", "BS", "BT", "BV", "BW",
        "BY", "BZ", "CA", "CC", "CD", "CF", "CG", "CH", "CI", "CK", "CL", "CM", "CN", "CO", "CR", "CU", "CV", "CX",
        "CY", "CZ", "DE", "DJ", "DK", "DM", "DO", "DZ", "EC", "EE", "EG", "EH", "ER", "ES", "ET", "FI", "FJ", "FK",
        "FM", "FO", "FR", "FX", "GA", "GB", "GD", "GE", "GF", "GH", "GI", "GL", "GM", "GN", "GP", "GQ", "GR", "GS",
        "GT", "GU", "GW", "GY", "HK", "HM", "HN", "HR", "HT", "HU", "ID", "IE", "IL", "IN", "IO", "IQ", "IR", "IS",
        "IT", "JM", "JO", "JP", "KE", "KG", "KH", "KI", "KM", "KN", "KP", "KR", "KW", "KY", "KZ", "LA", "LB", "LC",
        "LI", "LK", "LR", "LS", "LT", "LU", "LV", "LY", "MA", "MC", "MD", "MG", "MH", "MK", "ML", "MM", "MN", "MO",
        "MP", "MQ", "MR", "MS", "MT", "MU", "MV", "MW", "MX", "MY", "MZ", "NA", "NC", "NE", "NF", "NG", "NI", "NL",
        "NO", "NP", "NR", "NU", "NZ", "OM", "PA", "PE", "PF", "PG", "PH", "PK", "PL", "PM", "PN", "PR", "PS", "PT",
        "PW", "PY", "QA", "RE", "RO", "RU", "RW", "SA", "SB", "SC", "SD", "SE", "SG", "SH", "SI", "SJ", "SK", "SL",
        "SM", "SN", "SO", "SR", "ST", "SV", "SY", "SZ", "TC", "TD", "TF", "TG", "TH", "TJ", "TK", "TM", "TN", "TO",
        "TL", "TR", "TT", "TV", "TW", "TZ", "UA", "UG", "UM", "US", "UY", "UZ", "VA", "VC", "VE", "VG", "VI", "VN",
        "VU", "WF", "WS", "YE", "YT", "RS", "ZA", "ZM", "ME", "ZW", "A1", "A2", "O1", "AX", "GG", "IM", "JE", "BL",
        "MF", "BQ",
    };
    if(country_id >= kCodes.size()) return {};
    const std::string_view code = kCodes[country_id];
    // Hide GeoIP anonymous/satellite/regional pseudo-codes (e.g., BanchoBot A2)
    if(code == "A1" || code == "A2" || code == "O1" || code == "AP" || code == "EU") return {};
    return code;
}

// Formats Bancho Action + info_text (from UserInfo) into a crisp verb + detail pair for the F9 dashboard.
// Action codes mirror BanchoProtocol.h:
// IDLE=0, AFK=1, PLAYING=2, EDITING=3, MODDING=4, MULTIPLAYER=5, WATCHING=6,
// UNKNOWN=7, TESTING=8, SUBMITTING=9, PAUSED=10, TESTING2=11, MULTIPLAYING=12, OSU_DIRECT=13
inline FormattedActivity format(unsigned action_code, bool is_irc_user, std::string_view raw_info_text) {
    if(is_irc_user) {
        return {.verb = "IRC", .detail = {}, .tone = Tone::Away};
    }

    std::string detail = clean_info_text(raw_info_text);
    if(equals_icase(detail, "Loading...") || equals_icase(detail, "Waking up")) {
        detail.clear();
    }

    auto strip_prefix = [](std::string &text, std::string_view prefix) -> bool {
        if(!starts_with_icase(text, prefix)) return false;
        text.erase(0, prefix.size());
        while(!text.empty() && text.front() == ' ') text.erase(text.begin());
        return true;
    };

    switch(action_code) {
        case 2: {  // PLAYING
            strip_prefix(detail, "Playing ");
            return {.verb = "Playing", .detail = std::move(detail), .tone = Tone::Playing};
        }
        case 12: {  // MULTIPLAYING
            strip_prefix(detail, "Multiplaying ");
            return {.verb = "Multiplaying", .detail = std::move(detail), .tone = Tone::Multiplayer};
        }
        case 5: {  // MULTIPLAYER
            if(strip_prefix(detail, "In lobby:")) {
                return {.verb = "In lobby", .detail = std::move(detail), .tone = Tone::Multiplayer};
            }
            if(starts_with_icase(detail, "Picking a map")) {
                return {.verb = "In lobby", .detail = std::move(detail), .tone = Tone::Multiplayer};
            }
            return {.verb = detail.empty() ? "Multiplayer" : "Multiplaying",
                    .detail = std::move(detail),
                    .tone = Tone::Multiplayer};
        }
        case 6: {  // WATCHING
            if(strip_prefix(detail, "Spectating - ")) {
                return {.verb = "Spectating", .detail = std::move(detail), .tone = Tone::Watching};
            }
            if(strip_prefix(detail, "Spectating ")) {
                return {.verb = "Spectating", .detail = std::move(detail), .tone = Tone::Watching};
            }
            if(equals_icase(detail, "Spectating")) {
                return {.verb = "Spectating", .detail = {}, .tone = Tone::Watching};
            }
            strip_prefix(detail, "Watching ");
            return {.verb = "Watching", .detail = std::move(detail), .tone = Tone::Watching};
        }
        case 3: {  // EDITING
            strip_prefix(detail, "Editing ");
            return {.verb = "Editing", .detail = std::move(detail), .tone = Tone::Editing};
        }
        case 4: {  // MODDING
            strip_prefix(detail, "Modding ");
            return {.verb = "Modding", .detail = std::move(detail), .tone = Tone::Editing};
        }
        case 8:   // TESTING
        case 11:  // TESTING2
            strip_prefix(detail, "Testing ");
            return {.verb = "Testing", .detail = std::move(detail), .tone = Tone::Editing};
        case 9:  // SUBMITTING
            return {.verb = "Finished", .detail = std::move(detail), .tone = Tone::Playing};
        case 10: {  // PAUSED
            strip_prefix(detail, "Paused - ");
            strip_prefix(detail, "Paused ");
            return {.verb = "Paused", .detail = std::move(detail), .tone = Tone::Paused};
        }
        case 13:  // OSU_DIRECT
            return {.verb = "osu!direct", .detail = std::move(detail), .tone = Tone::Listening};
        case 1:  // AFK
        case 0:  // IDLE
        default: {
            if(strip_prefix(detail, "Listening to ")) {
                return {.verb = "Listening", .detail = std::move(detail), .tone = Tone::Listening};
            }
            if(starts_with_icase(detail, "Picking a map")) {
                std::string song = detail;
                strip_prefix(song, "Picking a map");
                if(starts_with_icase(song, "- ")) song.erase(0, 2);
                else if(starts_with_icase(song, "| ")) song.erase(0, 2);
                else if(song.starts_with("\xC2\xB7 ")) song.erase(0, 3);
                while(!song.empty() && song.front() == ' ') song.erase(song.begin());
                return {.verb = "Song Select", .detail = std::move(song), .tone = Tone::Listening};
            }
            if(equals_icase(detail, "Song selection")) {
                return {.verb = "Song Select", .detail = {}, .tone = Tone::Away};
            }
            if(equals_icase(detail, "Main Menu")) {
                detail.clear();
            }
            return {.verb = (action_code == 1 ? "AFK" : "Idle"), .detail = std::move(detail), .tone = Tone::Away};
        }
    }
}

}  // namespace Lazer::DashboardActivity
