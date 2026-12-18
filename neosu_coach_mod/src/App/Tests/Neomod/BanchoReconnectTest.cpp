#include "BanchoReconnectTest.h"

#include "BanchoReconnectPolicy.h"
#include "Engine.h"

#include <cassert>

namespace Mc::Tests {

BanchoReconnectTest::BanchoReconnectTest() : App() {
    using BANCHO::Net::ReconnectPolicy::delay_seconds;
    using BANCHO::Net::ReconnectPolicy::defer_for_active_solo_play;
    using BANCHO::Net::ReconnectPolicy::retryable_http_status;

    assert(delay_seconds(0) == 1.0);
    assert(delay_seconds(1) == 2.0);
    assert(delay_seconds(2) == 4.0);
    assert(delay_seconds(3) == 8.0);
    assert(delay_seconds(4) == 16.0);
    assert(delay_seconds(5) == 30.0);
    assert(delay_seconds(99) == 30.0);

    assert(retryable_http_status(0));
    assert(!retryable_http_status(200));
    assert(!retryable_http_status(401));
    assert(!retryable_http_status(403));
    assert(retryable_http_status(408));
    assert(retryable_http_status(429));
    assert(!retryable_http_status(499));
    assert(retryable_http_status(500));
    assert(retryable_http_status(599));
    assert(!retryable_http_status(600));

    using BANCHO::Net::ReconnectPolicy::transient_login_rejection;
    assert(transient_login_rejection(-1, "user-already-logged-in"));
    assert(transient_login_rejection(-1, "rate-limited"));
    assert(transient_login_rejection(-5, "login-failed"));
    assert(!transient_login_rejection(-1, "incorrect-credentials"));
    assert(!transient_login_rejection(-2, "client-too-old"));
    assert(!transient_login_rejection(-3, "no"));

    assert(defer_for_active_solo_play(true, false, false));
    assert(!defer_for_active_solo_play(true, true, false));
    assert(!defer_for_active_solo_play(true, false, true));
    assert(!defer_for_active_solo_play(false, false, false));

    engine->shutdown();
}

}  // namespace Mc::Tests
