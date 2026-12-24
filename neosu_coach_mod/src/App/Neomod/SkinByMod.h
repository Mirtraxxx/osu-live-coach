#pragma once

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace SkinByMod {

enum class Slot : std::uint8_t { DT = 0, HT, FL, EZ, HR, HD, COUNT };

constexpr size_t SLOT_COUNT = static_cast<size_t>(Slot::COUNT);

struct ActiveMods {
    float speed = 1.0f;
    bool fl = false;
    bool ez = false;
    bool hr = false;
    bool hd = false;
};

struct Rules {
    bool enabled = false;
    std::array<std::string_view, SLOT_COUNT> skins{};
};

struct Resolved {
    std::string skin;
    std::optional<Slot> matchedSlot;
};

inline bool isSpeedUp(float speed) { return std::isfinite(speed) && speed > 1.001f; }

inline bool isSpeedDown(float speed) { return std::isfinite(speed) && speed > 0.0f && speed < 0.999f; }

inline bool isSlotActive(Slot slot, const ActiveMods &mods) {
    switch(slot) {
        case Slot::DT: return isSpeedUp(mods.speed);
        case Slot::HT: return isSpeedDown(mods.speed);
        case Slot::FL: return mods.fl;
        case Slot::EZ: return mods.ez;
        case Slot::HR: return mods.hr;
        case Slot::HD: return mods.hd;
        case Slot::COUNT: return false;
    }
    return false;
}

inline std::string_view slotShortLabel(Slot slot) {
    switch(slot) {
        case Slot::DT: return "DT / NC";
        case Slot::HT: return "HT";
        case Slot::FL: return "FL";
        case Slot::EZ: return "EZ";
        case Slot::HR: return "HR";
        case Slot::HD: return "HD";
        case Slot::COUNT: return "";
    }
    return "";
}

inline std::string_view slotMenuLabel(Slot slot) {
    switch(slot) {
        case Slot::DT: return "DT / NC (speed > 1x)";
        case Slot::HT: return "HT (speed < 1x)";
        case Slot::FL: return "FL (Flashlight)";
        case Slot::EZ: return "EZ (Easy)";
        case Slot::HR: return "HR (Hard Rock)";
        case Slot::HD: return "HD (Hidden)";
        case Slot::COUNT: return "";
    }
    return "";
}

template <typename ExistsFn>
inline Resolved resolveAvailableSkin(const Rules &rules, const ActiveMods &mods, std::string_view baseSkin,
                                     ExistsFn &&skinExists) {
    if(rules.enabled) {
        for(size_t i = 0; i < SLOT_COUNT; ++i) {
            const Slot slot = static_cast<Slot>(i);
            if(isSlotActive(slot, mods) && !rules.skins[i].empty() && skinExists(rules.skins[i]))
                return Resolved{std::string{rules.skins[i]}, slot};
        }
    }
    return Resolved{std::string{baseSkin}, std::nullopt};
}

inline Resolved resolveEffectiveSkin(const Rules &rules, const ActiveMods &mods, std::string_view baseSkin) {
    return resolveAvailableSkin(rules, mods, baseSkin, [](std::string_view) { return true; });
}

}  // namespace SkinByMod
