#pragma once

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

#include <fmt/format.h>

namespace SpeedPresets {

inline constexpr size_t MAX_PRESETS = 12;
inline constexpr float MIN_SPEED = 0.05f;
inline constexpr float MAX_SPEED = 2.50f;
inline constexpr float MATCH_EPS = 0.005f;

inline float normalizeSpeed(float speed) {
    if(!std::isfinite(speed) || speed < MIN_SPEED || speed > MAX_SPEED) return -1.0f;
    float rounded = std::round(speed * 100.0f) / 100.0f;
    return std::clamp(rounded, MIN_SPEED, MAX_SPEED);
}

inline float effectiveSpeed(float speedOverride) {
    if(std::isfinite(speedOverride) && speedOverride >= MIN_SPEED && speedOverride <= MAX_SPEED)
        return normalizeSpeed(speedOverride);
    return 1.0f;
}

inline std::string formatPreset(float speed) {
    const float norm = effectiveSpeed(speed);
    return fmt::format("{:.4g}x", norm);
}

inline bool isActive(float preset, float currentSpeedOverride) {
    const float normPreset = normalizeSpeed(preset);
    if(normPreset < MIN_SPEED) return false;
    return std::abs(normPreset - effectiveSpeed(currentSpeedOverride)) <= MATCH_EPS;
}

inline float speedOverrideForPreset(float preset) {
    const float norm = normalizeSpeed(preset);
    if(norm < MIN_SPEED || std::abs(norm - 1.0f) <= MATCH_EPS) return -1.0f;
    return norm;
}

inline bool containsPreset(const std::vector<float> &presets, float speed) {
    const float norm = normalizeSpeed(speed);
    if(norm < MIN_SPEED) return false;
    for(float p : presets) {
        if(std::abs(p - norm) <= MATCH_EPS) return true;
    }
    return false;
}

inline bool addPreset(std::vector<float> &presets, float speed) {
    const float norm = normalizeSpeed(speed);
    if(norm < MIN_SPEED) return false;
    if(presets.size() >= MAX_PRESETS || containsPreset(presets, norm)) return false;
    presets.push_back(norm);
    std::sort(presets.begin(), presets.end());
    return true;
}

inline bool removePreset(std::vector<float> &presets, float speed) {
    const float norm = normalizeSpeed(speed);
    if(norm < MIN_SPEED) return false;
    for(auto it = presets.begin(); it != presets.end(); ++it) {
        if(std::abs(*it - norm) <= MATCH_EPS) {
            presets.erase(it);
            return true;
        }
    }
    return false;
}

inline bool isSeparator(char c) {
    return c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == ',' || c == ';';
}

inline std::vector<float> parsePresets(std::string_view raw) {
    std::vector<float> result;
    size_t start = 0;
    while(start < raw.size()) {
        while(start < raw.size() && isSeparator(raw[start])) ++start;
        if(start >= raw.size()) break;
        size_t end = start;
        while(end < raw.size() && !isSeparator(raw[end])) ++end;
        std::string_view tok = raw.substr(start, end - start);
        start = end;
        if(tok.empty()) continue;
        float value = 0.0f;
        auto res = std::from_chars(tok.data(), tok.data() + tok.size(), value);
        if(res.ec == std::errc{} && res.ptr == tok.data() + tok.size()) addPreset(result, value);
    }
    return result;
}

inline std::string serializePresets(const std::vector<float> &presets) {
    std::vector<float> clean;
    for(float v : presets) addPreset(clean, v);
    std::string out;
    bool first = true;
    for(float v : clean) {
        if(!first) out += ' ';
        first = false;
        out += fmt::format("{:.4g}", v);
    }
    return out;
}

}  // namespace SpeedPresets
