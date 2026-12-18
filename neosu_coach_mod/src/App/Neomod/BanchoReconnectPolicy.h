#pragma once

#include <string_view>

namespace BANCHO::Net::ReconnectPolicy {

// Back off quickly after a transient failure, then keep retry traffic bounded.
[[nodiscard]] constexpr double delay_seconds(unsigned failed_attempts) noexcept {
    if(failed_attempts >= 5) return 30.0;
    return static_cast<double>(1u << failed_attempts);
}

// A missing HTTP status indicates a transport failure. Server-side errors, timeouts and rate limits
// may be transient; other client errors (including rejected credentials and restrictions) stop retries.
[[nodiscard]] constexpr bool retryable_http_status(long status) noexcept {
    return status == 0 || status == 408 || status == 429 || (status >= 500 && status < 600);
}

// Login rejections that only mean "not yet": bancho.py keeps the lost session for 10s after its last request
// ("user-already-logged-in"), rate limiting, or a server-side error (-5). Any other rejection is final.
inline constexpr unsigned MAX_TRANSIENT_LOGIN_REJECTIONS = 6;
[[nodiscard]] constexpr bool transient_login_rejection(int user_id, std::string_view token) noexcept {
    return token == "user-already-logged-in" || token == "rate-limited" || user_id == -5;
}

[[nodiscard]] constexpr bool defer_for_active_solo_play(bool is_playing, bool is_multiplayer,
                                                         bool is_spectating) noexcept {
    return is_playing && !is_multiplayer && !is_spectating;
}

// checked by every build, including the ones without the test apps
static_assert(transient_login_rejection(-1, "user-already-logged-in") && transient_login_rejection(-5, "") &&
              !transient_login_rejection(-1, "incorrect-credentials") && !transient_login_rejection(-3, "no"));
static_assert(delay_seconds(0) == 1.0 && delay_seconds(4) == 16.0 && delay_seconds(5) == 30.0 &&
              delay_seconds(1000) == 30.0);
static_assert(retryable_http_status(0) && retryable_http_status(502) && retryable_http_status(429) &&
              !retryable_http_status(200) && !retryable_http_status(401) && !retryable_http_status(403));
static_assert(defer_for_active_solo_play(true, false, false) && !defer_for_active_solo_play(true, true, false) &&
              !defer_for_active_solo_play(true, false, true) && !defer_for_active_solo_play(false, false, false));

}  // namespace BANCHO::Net::ReconnectPolicy
