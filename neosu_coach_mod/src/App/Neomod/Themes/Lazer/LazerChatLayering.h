#pragma once

namespace Lazer::ChatLayering {

enum class FocusTarget {
    None,
    ChatInput,
    DashboardSearch,
};

struct State {
    bool chatOpen{false};
    bool dashboardOpen{false};

    bool operator==(const State &) const = default;
};

struct Transition {
    State state{};
    FocusTarget focus{FocusTarget::None};

    bool operator==(const Transition &) const = default;
};

[[nodiscard]] constexpr Transition toggleChat(State current, bool optionsWasOpen = false) {
    current.chatOpen = optionsWasOpen ? true : !current.chatOpen;
    const FocusTarget focus =
        current.chatOpen ? FocusTarget::ChatInput : (current.dashboardOpen ? FocusTarget::DashboardSearch : FocusTarget::None);
    return {.state = current, .focus = focus};
}

[[nodiscard]] constexpr Transition toggleDashboard(State current) {
    current.dashboardOpen = !current.dashboardOpen;
    const FocusTarget focus =
        current.dashboardOpen ? FocusTarget::DashboardSearch : (current.chatOpen ? FocusTarget::ChatInput : FocusTarget::None);
    return {.state = current, .focus = focus};
}

[[nodiscard]] constexpr Transition openChannel(State current, bool embeddedRoom) {
    current.chatOpen = true;
    if(embeddedRoom) current.dashboardOpen = false;
    return {.state = current, .focus = FocusTarget::ChatInput};
}

[[nodiscard]] constexpr Transition handleEscape(State current, bool embeddedRoom) {
    if(!embeddedRoom && current.chatOpen) {
        current.chatOpen = false;
        return {.state = current,
                .focus = current.dashboardOpen ? FocusTarget::DashboardSearch : FocusTarget::None};
    }
    if(current.dashboardOpen) {
        current.dashboardOpen = false;
        return {.state = current, .focus = FocusTarget::None};
    }
    return {.state = current, .focus = FocusTarget::None};
}

[[nodiscard]] constexpr bool shouldDrawDashboardBeforeChat(State state, bool embeddedRoom) {
    return !embeddedRoom && state.dashboardOpen;
}

[[nodiscard]] constexpr bool shouldDrawDashboardAfterChat(State state, bool embeddedRoom) {
    return embeddedRoom && state.dashboardOpen;
}

[[nodiscard]] constexpr bool shouldDrawChatDrawer(State state, bool embeddedRoom) {
    return !embeddedRoom && state.chatOpen;
}

[[nodiscard]] constexpr bool chatDrawerCapturesMouse(State state, bool embeddedRoom, bool mouseInDrawer) {
    return !embeddedRoom && state.chatOpen && mouseInDrawer;
}

}  // namespace Lazer::ChatLayering
