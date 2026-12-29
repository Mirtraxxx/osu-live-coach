#pragma once

#include "Color.h"

#include <cstdio>
#include <ctime>
#include <deque>
#include <mutex>
#include <string>
#include <vector>

namespace Lazer::NotificationHistory {

struct Entry {
    std::string text;
    std::string timestamp;
    Color accent{rgb(0x66CCFF)};
};

struct Store {
    std::mutex mtx;
    std::deque<Entry> entries;
    int unread{0};
};

inline Store &store() {
    static Store s;
    return s;
}

inline void push(std::string_view text, Color accent) {
    if(text.empty()) return;
    std::time_t now = std::time(nullptr);
    std::tm tmNow{};
#ifdef _WIN32
    localtime_s(&tmNow, &now);
#else
    localtime_r(&now, &tmNow);
#endif
    char buf[16]{};
    std::snprintf(buf, sizeof(buf), "%02d:%02d", tmNow.tm_hour, tmNow.tm_min);

    auto &s = store();
    std::lock_guard<std::mutex> lk(s.mtx);
    if(!s.entries.empty() && s.entries.front().text == text) return;
    s.entries.push_front(Entry{.text = std::string(text), .timestamp = buf, .accent = accent});
    if(s.entries.size() > 30) s.entries.pop_back();
    ++s.unread;
}

inline std::vector<Entry> snapshot() {
    auto &s = store();
    std::lock_guard<std::mutex> lk(s.mtx);
    return std::vector<Entry>(s.entries.begin(), s.entries.end());
}

inline int unreadCount() {
    auto &s = store();
    std::lock_guard<std::mutex> lk(s.mtx);
    return s.unread;
}

inline void markAllRead() {
    auto &s = store();
    std::lock_guard<std::mutex> lk(s.mtx);
    s.unread = 0;
}

inline void clear() {
    auto &s = store();
    std::lock_guard<std::mutex> lk(s.mtx);
    s.entries.clear();
    s.unread = 0;
}

}  // namespace Lazer::NotificationHistory
