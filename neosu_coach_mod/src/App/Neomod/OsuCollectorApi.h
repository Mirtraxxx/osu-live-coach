#pragma once

#include "Hashing.h"
#include "MD5Hash.h"
#include "types.h"

#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace OsuCollector {

enum class Feed : u8 { POPULAR, RECENT, SEARCH };

struct CollectionSummary {
    std::string id;
    std::string name;
    std::string uploader;
    std::string description;
    u32 beatmapCount{0};
    u32 favourites{0};
    bool osu{false};
    bool taiko{false};
    bool mania{false};
    bool fruits{false};
};

struct CollectionPage {
    std::vector<CollectionSummary> collections;
    std::string nextPageCursor;
    bool hasMore{false};
};

struct CollectionDetail {
    std::string id;
    std::string name;
    std::vector<MD5Hash> checksums;
    size_t invalidChecksums{0};
};

struct MergePlan {
    std::vector<MD5Hash> additions;
    size_t duplicates{0};
    size_t locallyOwned{0};
};

[[nodiscard]] std::string buildListUrl(Feed feed, std::string_view search, std::string_view cursor,
                                       u32 perPage = 20);
[[nodiscard]] std::string buildDetailUrl(std::string_view id);

[[nodiscard]] bool isValidMd5(std::string_view checksum) noexcept;
[[nodiscard]] bool parseCollectionPage(std::string_view json, CollectionPage &out, std::string *error = nullptr);
[[nodiscard]] bool parseCollectionDetail(std::string_view json, CollectionDetail &out, std::string *error = nullptr);

[[nodiscard]] MergePlan planMerge(std::span<const MD5Hash> remoteChecksums,
                                  const Hash::flat::set<MD5Hash> &destinationChecksums,
                                  const Hash::flat::set<MD5Hash> &locallyOwnedChecksums);

}  // namespace OsuCollector
