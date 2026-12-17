#include "OsuCollectorApi.h"

#include "NetworkHandler.h"

#include <rapidjson/document.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <limits>
#include <string>
#include <string_view>

namespace OsuCollector {

namespace {

[[nodiscard]] bool fail(std::string *error, std::string_view message) {
    if(error != nullptr) *error = message;
    return false;
}

[[nodiscard]] std::string valueAsString(const rapidjson::Value &value) {
    if(value.IsString()) return {value.GetString(), value.GetStringLength()};
    if(value.IsUint64()) return std::to_string(value.GetUint64());
    if(value.IsInt64()) return std::to_string(value.GetInt64());
    return {};
}

[[nodiscard]] u32 valueAsU32(const rapidjson::Value &value) {
    if(!value.IsUint64()) return 0;
    return static_cast<u32>(std::min<u64>(value.GetUint64(), std::numeric_limits<u32>::max()));
}

[[nodiscard]] f32 valueAsF32(const rapidjson::Value &value) {
    if(value.IsNumber()) return static_cast<f32>(value.GetDouble());
    return 0.f;
}

[[nodiscard]] u32 memberU32(const rapidjson::Value &value, const char *member) {
    if(!value.IsObject()) return 0;
    const auto it = value.FindMember(member);
    return it == value.MemberEnd() ? 0u : valueAsU32(it->value);
}

[[nodiscard]] f32 memberF32(const rapidjson::Value &value, const char *member) {
    if(!value.IsObject()) return 0.f;
    const auto it = value.FindMember(member);
    return it == value.MemberEnd() ? 0.f : valueAsF32(it->value);
}

[[nodiscard]] std::string memberString(const rapidjson::Value &value, const char *member) {
    if(!value.IsObject()) return {};
    const auto it = value.FindMember(member);
    return it == value.MemberEnd() ? std::string{} : valueAsString(it->value);
}

[[nodiscard]] bool memberModeActive(const rapidjson::Value &value, const char *member) {
    if(!value.IsObject()) return false;
    const auto it = value.FindMember(member);
    if(it == value.MemberEnd()) return false;
    if(it->value.IsBool()) return it->value.GetBool();
    if(it->value.IsUint64()) return it->value.GetUint64() > 0;
    return false;
}

void addChecksum(std::string_view text, Hash::flat::set<MD5Hash> &unique, CollectionDetail &out) {
    if(!isValidMd5(text)) {
        ++out.invalidChecksums;
        return;
    }

    std::string checksum{text};
    for(char &ch : checksum) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    unique.emplace(checksum.c_str());
}

}  // namespace

std::string buildListUrl(Feed feed, std::string_view search, std::string_view cursor, u32 perPage) {
    std::string url{"https://osucollector.com/api/collections/"};
    switch(feed) {
        case Feed::POPULAR:
            url += "popularv2";
            break;
        case Feed::RECENT:
            url += "recent";
            break;
        case Feed::SEARCH:
            url += "search?search=";
            url += Mc::Net::urlEncode(search);
            url += "&perPage=";
            url += std::to_string(perPage);
            if(!cursor.empty()) {
                url += "&cursor=";
                url += Mc::Net::urlEncode(cursor);
            }
            return url;
    }

    url += "?perPage=";
    url += std::to_string(perPage);
    if(!cursor.empty()) {
        url += "&cursor=";
        url += Mc::Net::urlEncode(cursor);
    }
    return url;
}

std::string buildDetailUrl(std::string_view id) {
    std::string url{"https://osucollector.com/api/collections/"};
    url += Mc::Net::urlEncode(id);
    return url;
}

std::string buildCollectionBeatmapsUrl(std::string_view id, std::string_view cursor, u32 perPage) {
    std::string url{"https://osucollector.com/api/collections/"};
    url += Mc::Net::urlEncode(id);
    url += "/beatmapsv2?perPage=";
    url += std::to_string(perPage);
    if(!cursor.empty()) {
        url += "&cursor=";
        url += Mc::Net::urlEncode(cursor);
    }
    return url;
}

bool isValidMd5(std::string_view checksum) noexcept {
    if(checksum.size() != 32) return false;
    return std::ranges::all_of(checksum, [](unsigned char c) {
        return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
    });
}

void parseDifficultySpread(const rapidjson::Value &obj, std::array<u32, 10> &out) {
    const auto it = obj.FindMember("difficultySpread");
    if(it == obj.MemberEnd() || !it->value.IsObject()) return;
    for(size_t i = 0; i < out.size(); ++i) {
        const std::string key = std::to_string(i + 1);
        out[i] = memberU32(it->value, key.c_str());
    }
}

void parseBpmSpread(const rapidjson::Value &obj, std::array<u32, 16> &out) {
    const auto it = obj.FindMember("bpmSpread");
    if(it == obj.MemberEnd() || !it->value.IsObject()) return;
    for(size_t i = 0; i < out.size(); ++i) {
        const std::string key = std::to_string(150 + i * 10);
        out[i] = memberU32(it->value, key.c_str());
    }
}

bool parseCollectionPage(std::string_view json, CollectionPage &out, std::string *error) {
    rapidjson::Document document;
    document.Parse(json.data(), json.size());
    if(document.HasParseError()) return fail(error, "The collection list response is not valid JSON.");
    if(!document.IsObject()) return fail(error, "The collection list response must be an object.");

    const auto collections = document.FindMember("collections");
    if(collections == document.MemberEnd() || !collections->value.IsArray())
        return fail(error, "The collection list response has no collections array.");

    CollectionPage parsed;
    if(const auto it = document.FindMember("hasMore"); it != document.MemberEnd() && it->value.IsBool())
        parsed.hasMore = it->value.GetBool();
    parsed.nextPageCursor = memberString(document, "nextPageCursor");

    for(const rapidjson::Value &value : collections->value.GetArray()) {
        if(!value.IsObject()) continue;
        CollectionSummary item;
        item.id = memberString(value, "id");
        item.name = memberString(value, "name");
        item.description = memberString(value, "description");
        if(const auto uploader = value.FindMember("uploader"); uploader != value.MemberEnd()) {
            item.uploader = memberString(uploader->value, "username");
            item.uploaderRank = memberU32(uploader->value, "rank");
        }
        if(const auto count = value.FindMember("beatmapCount"); count != value.MemberEnd())
            item.beatmapCount = valueAsU32(count->value);
        if(const auto count = value.FindMember("favourites"); count != value.MemberEnd())
            item.favourites = valueAsU32(count->value);
        if(const auto modes = value.FindMember("modes"); modes != value.MemberEnd()) {
            item.osu = memberModeActive(modes->value, "osu");
            item.taiko = memberModeActive(modes->value, "taiko");
            item.mania = memberModeActive(modes->value, "mania");
            item.fruits = memberModeActive(modes->value, "fruits");
            item.osuCount = memberU32(modes->value, "osu");
            item.taikoCount = memberU32(modes->value, "taiko");
            item.maniaCount = memberU32(modes->value, "mania");
            item.fruitsCount = memberU32(modes->value, "fruits");
        }
        parseDifficultySpread(value, item.difficultySpread);
        parseBpmSpread(value, item.bpmSpread);
        if(!item.id.empty() && !item.name.empty()) parsed.collections.push_back(std::move(item));
    }

    out = std::move(parsed);
    if(error != nullptr) error->clear();
    return true;
}

bool parseCollectionDetail(std::string_view json, CollectionDetail &out, std::string *error) {
    rapidjson::Document document;
    document.Parse(json.data(), json.size());
    if(document.HasParseError()) return fail(error, "The collection detail response is not valid JSON.");
    if(!document.IsObject()) return fail(error, "The collection detail response must be an object.");

    const auto beatmapsets = document.FindMember("beatmapsets");
    if(beatmapsets == document.MemberEnd() || !beatmapsets->value.IsArray())
        return fail(error, "The collection detail response has no beatmapsets array.");

    CollectionDetail parsed;
    parsed.id = memberString(document, "id");
    parsed.name = memberString(document, "name");
    parsed.description = memberString(document, "description");
    if(const auto uploader = document.FindMember("uploader"); uploader != document.MemberEnd()) {
        parsed.uploader = memberString(uploader->value, "username");
        parsed.uploaderRank = memberU32(uploader->value, "rank");
    }
    parsed.beatmapCount = memberU32(document, "beatmapCount");
    parsed.favourites = memberU32(document, "favourites");
    if(parsed.favourites == 0) {
        parsed.favourites = memberU32(document, "favouritesCount");
    }
    if(const auto modes = document.FindMember("modes"); modes != document.MemberEnd()) {
        parsed.osuCount = memberU32(modes->value, "osu");
        parsed.taikoCount = memberU32(modes->value, "taiko");
        parsed.maniaCount = memberU32(modes->value, "mania");
        parsed.fruitsCount = memberU32(modes->value, "fruits");
    }
    parseDifficultySpread(document, parsed.difficultySpread);
    parseBpmSpread(document, parsed.bpmSpread);

    Hash::flat::set<MD5Hash> unique;
    Hash::flat::set<u32> uniqueSets;
    for(const rapidjson::Value &set : beatmapsets->value.GetArray()) {
        if(!set.IsObject()) continue;
        const u32 setId = memberU32(set, "id");
        if(setId > 0 && uniqueSets.emplace(setId).second) {
            parsed.beatmapsetIds.push_back(setId);
        }
        const auto beatmaps = set.FindMember("beatmaps");
        if(beatmaps == set.MemberEnd() || !beatmaps->value.IsArray()) continue;
        for(const rapidjson::Value &beatmap : beatmaps->value.GetArray()) {
            if(!beatmap.IsObject()) continue;
            const auto checksum = beatmap.FindMember("checksum");
            if(checksum == beatmap.MemberEnd() || !checksum->value.IsString()) {
                ++parsed.invalidChecksums;
                continue;
            }
            addChecksum(std::string_view{checksum->value.GetString(), checksum->value.GetStringLength()}, unique, parsed);
        }
    }

    if(const auto unknown = document.FindMember("unknownChecksums"); unknown != document.MemberEnd()) {
        if(!unknown->value.IsArray()) return fail(error, "The unknownChecksums field must be an array.");
        for(const rapidjson::Value &checksum : unknown->value.GetArray()) {
            if(!checksum.IsString()) {
                ++parsed.invalidChecksums;
                continue;
            }
            addChecksum(std::string_view{checksum.GetString(), checksum.GetStringLength()}, unique, parsed);
        }
    }

    parsed.checksums.assign(unique.begin(), unique.end());
    out = std::move(parsed);
    if(error != nullptr) error->clear();
    return true;
}

bool parseCollectionBeatmapsPage(std::string_view json, CollectionBeatmapPage &out, std::string *error) {
    rapidjson::Document document;
    document.Parse(json.data(), json.size());
    if(document.HasParseError()) return fail(error, "The beatmaps response is not valid JSON.");
    if(!document.IsObject()) return fail(error, "The beatmaps response must be an object.");

    const auto beatmaps = document.FindMember("beatmaps");
    if(beatmaps == document.MemberEnd() || !beatmaps->value.IsArray())
        return fail(error, "The beatmaps response has no beatmaps array.");

    CollectionBeatmapPage parsed;
    if(const auto it = document.FindMember("hasMore"); it != document.MemberEnd() && it->value.IsBool())
        parsed.hasMore = it->value.GetBool();
    parsed.nextPageCursor = memberString(document, "nextPageCursor");

    for(const rapidjson::Value &value : beatmaps->value.GetArray()) {
        if(!value.IsObject()) continue;
        CollectionBeatmap map;
        map.id = memberU32(value, "id");
        map.beatmapsetId = memberU32(value, "beatmapset_id");
        std::string rawChecksum = memberString(value, "checksum");
        if(isValidMd5(rawChecksum)) {
            for(char &ch : rawChecksum) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
            map.checksum = std::move(rawChecksum);
        }
        map.version = memberString(value, "version");
        map.stars = memberF32(value, "difficulty_rating");
        map.bpm = memberF32(value, "bpm");
        map.cs = memberF32(value, "cs");
        map.ar = memberF32(value, "ar");
        map.od = memberF32(value, "accuracy");
        map.hp = memberF32(value, "drain");
        map.hitLength = memberU32(value, "hit_length");
        map.status = memberString(value, "status");

        if(const auto set = value.FindMember("beatmapset"); set != value.MemberEnd() && set->value.IsObject()) {
            if(map.beatmapsetId == 0) map.beatmapsetId = memberU32(set->value, "id");
            map.artist = memberString(set->value, "artist");
            map.title = memberString(set->value, "title");
            map.creator = memberString(set->value, "creator");
        }
        parsed.beatmaps.push_back(std::move(map));
    }

    out = std::move(parsed);
    if(error != nullptr) error->clear();
    return true;
}

MergePlan planMerge(std::span<const MD5Hash> remoteChecksums,
                    const Hash::flat::set<MD5Hash> &destinationChecksums,
                    const Hash::flat::set<MD5Hash> &locallyOwnedChecksums) {
    MergePlan plan;
    Hash::flat::set<MD5Hash> seen;
    seen.reserve(remoteChecksums.size());
    plan.additions.reserve(remoteChecksums.size());

    for(const MD5Hash &checksum : remoteChecksums) {
        if(!seen.emplace(checksum).second) {
            ++plan.duplicates;
            continue;
        }

        if(locallyOwnedChecksums.contains(checksum)) ++plan.locallyOwned;
        if(destinationChecksums.contains(checksum)) {
            ++plan.duplicates;
            continue;
        }
        plan.additions.push_back(checksum);
    }
    return plan;
}

void applyCollectionPage(std::vector<CollectionSummary> &results, const CollectionPage &page, bool append) {
    if(!append) {
        results = page.collections;
        return;
    }

    Hash::flat::set<std::string> seenIds;
    seenIds.reserve(results.size() + page.collections.size());
    for(const auto &existing : results) {
        if(!existing.id.empty()) seenIds.emplace(existing.id);
    }

    for(const auto &item : page.collections) {
        if(!item.id.empty() && !seenIds.emplace(item.id).second) continue;
        results.push_back(item);
    }
}

std::string truncateAscii(std::string_view text, size_t maxChars) {
    if(text.size() <= maxChars) return std::string{text};
    if(maxChars <= 3) return std::string(maxChars, '.');
    std::string out;
    out.reserve(maxChars);
    out.append(text.substr(0, maxChars - 3));
    out.append("...");
    return out;
}

LayoutMetrics computeLayout(f32 width, f32 height, f32 scale) {
    LayoutMetrics m;
    const f32 safeScale = std::max(scale, 0.5f);
    const f32 safeW = std::max(width, 320.f);
    const f32 safeH = std::max(height, 240.f);

    m.maxW = std::max(280.f, std::min(safeW - 40.f * safeScale, 1180.f * safeScale));
    m.padX = std::round((safeW - m.maxW) * 0.5f);
    m.gap = std::round(8.f * safeScale);
    m.controlH = std::round(34.f * safeScale);
    m.headerH = std::round(60.f * safeScale);

    const f32 brandW = std::round(std::clamp(m.maxW * 0.19f, 130.f * safeScale, 185.f * safeScale));
    m.tabY = std::round((m.headerH - m.controlH) * 0.5f);
    m.tabW = std::round(std::clamp(m.maxW * 0.09f, 54.f * safeScale, 88.f * safeScale));
    m.submitW = std::round(std::clamp(m.maxW * 0.08f, 48.f * safeScale, 78.f * safeScale));
    const f32 backW = std::round(std::clamp(m.maxW * 0.08f, 48.f * safeScale, 76.f * safeScale));
    m.searchX = m.padX + brandW + m.gap + 3.f * (m.tabW + m.gap);
    m.searchW = std::max(40.f * safeScale, m.padX + m.maxW - m.searchX - m.submitW - backW - m.gap * 2.f);

    m.destinationY = m.headerH + std::round(12.f * safeScale);
    m.destinationW = std::round(std::clamp(m.maxW * 0.42f, 160.f * safeScale, 420.f * safeScale));
    m.statusX = m.padX + m.destinationW + m.gap * 2.f;
    m.statusY = m.destinationY;
    m.statusW = std::max(60.f * safeScale, m.padX + m.maxW - m.statusX);
    m.statusH = m.controlH;

    m.listY = m.destinationY + m.controlH + std::round(12.f * safeScale);
    const f32 bottomPad = std::round(14.f * safeScale);
    m.loadMoreY = std::max(m.listY + m.controlH + m.gap, safeH - bottomPad - m.controlH);
    m.listH = std::max(m.controlH, m.loadMoreY - m.gap - m.listY);

    m.columns = (safeW >= 1100.f) ? 4u : (safeW >= 820.f ? 3u : (safeW >= 560.f ? 2u : 1u));
    m.cardGap = std::round(14.f * safeScale);
    m.cardW = std::floor((m.maxW - m.cardGap * static_cast<f32>(m.columns - 1u)) / static_cast<f32>(m.columns));
    m.cardH = std::round(196.f * safeScale);
    m.rowH = m.cardH;
    return m;
}

}  // namespace OsuCollector
