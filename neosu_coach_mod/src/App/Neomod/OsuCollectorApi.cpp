#include "OsuCollectorApi.h"

#include "NetworkHandler.h"

#include <rapidjson/document.h>

#include <algorithm>
#include <cctype>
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

bool isValidMd5(std::string_view checksum) noexcept {
    if(checksum.size() != 32) return false;
    return std::ranges::all_of(checksum, [](unsigned char c) {
        return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
    });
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
        if(const auto uploader = value.FindMember("uploader"); uploader != value.MemberEnd())
            item.uploader = memberString(uploader->value, "username");
        if(const auto count = value.FindMember("beatmapCount"); count != value.MemberEnd())
            item.beatmapCount = valueAsU32(count->value);
        if(const auto count = value.FindMember("favourites"); count != value.MemberEnd())
            item.favourites = valueAsU32(count->value);
        if(const auto modes = value.FindMember("modes"); modes != value.MemberEnd()) {
            item.osu = memberModeActive(modes->value, "osu");
            item.taiko = memberModeActive(modes->value, "taiko");
            item.mania = memberModeActive(modes->value, "mania");
            item.fruits = memberModeActive(modes->value, "fruits");
        }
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
    Hash::flat::set<MD5Hash> unique;
    for(const rapidjson::Value &set : beatmapsets->value.GetArray()) {
        if(!set.IsObject()) continue;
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

}  // namespace OsuCollector
