#pragma once

#include "Hashing.h"
#include "MD5Hash.h"
#include "types.h"

#include <array>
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
    u32 osuCount{0};
    u32 taikoCount{0};
    u32 maniaCount{0};
    u32 fruitsCount{0};
    u32 uploaderRank{0};
    std::array<u32, 10> difficultySpread{};
    std::array<u32, 16> bpmSpread{};
};

struct CollectionPage {
    std::vector<CollectionSummary> collections;
    std::string nextPageCursor;
    bool hasMore{false};
};

struct CollectionDetail {
    std::string id;
    std::string name;
    std::string description;
    std::string uploader;
    u32 beatmapCount{0};
    u32 favourites{0};
    u32 osuCount{0};
    u32 taikoCount{0};
    u32 maniaCount{0};
    u32 fruitsCount{0};
    u32 uploaderRank{0};
    std::array<u32, 10> difficultySpread{};
    std::array<u32, 16> bpmSpread{};
    std::vector<MD5Hash> checksums;
    std::vector<u32> beatmapsetIds;
    size_t invalidChecksums{0};
};

struct CollectionBeatmap {
    u32 id{0};
    u32 beatmapsetId{0};
    std::string checksum;
    std::string artist;
    std::string title;
    std::string creator;
    std::string version;
    f32 stars{0.f};
    f32 bpm{0.f};
    f32 cs{0.f};
    f32 ar{0.f};
    f32 od{0.f};
    f32 hp{0.f};
    u32 hitLength{0};
    std::string status;
};

struct CollectionBeatmapPage {
    std::vector<CollectionBeatmap> beatmaps;
    std::string nextPageCursor;
    bool hasMore{false};
};

struct MergePlan {
    std::vector<MD5Hash> additions;
    size_t duplicates{0};
    size_t locallyOwned{0};
};

struct LayoutMetrics {
    f32 padX{0.f};
    f32 maxW{0.f};
    f32 gap{0.f};
    f32 controlH{0.f};
    f32 headerH{0.f};
    f32 tabY{0.f};
    f32 tabW{0.f};
    f32 searchX{0.f};
    f32 searchW{0.f};
    f32 submitW{0.f};
    f32 destinationY{0.f};
    f32 destinationW{0.f};
    f32 statusX{0.f};
    f32 statusY{0.f};
    f32 statusW{0.f};
    f32 statusH{0.f};
    f32 listY{0.f};
    f32 listH{0.f};
    f32 rowH{0.f};
    f32 cardGap{0.f};
    f32 cardW{0.f};
    f32 cardH{0.f};
    u32 columns{1};
    f32 loadMoreY{0.f};
};

[[nodiscard]] std::string buildListUrl(Feed feed, std::string_view search, std::string_view cursor,
                                       u32 perPage = 20);
[[nodiscard]] std::string buildDetailUrl(std::string_view id);
[[nodiscard]] std::string buildCollectionBeatmapsUrl(std::string_view id, std::string_view cursor = {},
                                                     u32 perPage = 25);

[[nodiscard]] bool isValidMd5(std::string_view checksum) noexcept;
[[nodiscard]] bool parseCollectionPage(std::string_view json, CollectionPage &out, std::string *error = nullptr);
[[nodiscard]] bool parseCollectionDetail(std::string_view json, CollectionDetail &out, std::string *error = nullptr);
[[nodiscard]] bool parseCollectionBeatmapsPage(std::string_view json, CollectionBeatmapPage &out,
                                               std::string *error = nullptr);
void applyCollectionPage(std::vector<CollectionSummary> &results, const CollectionPage &page, bool append);
[[nodiscard]] std::string truncateAscii(std::string_view text, size_t maxChars);
[[nodiscard]] LayoutMetrics computeLayout(f32 width, f32 height, f32 scale);

[[nodiscard]] MergePlan planMerge(std::span<const MD5Hash> remoteChecksums,
                                  const Hash::flat::set<MD5Hash> &destinationChecksums,
                                  const Hash::flat::set<MD5Hash> &locallyOwnedChecksums);

}  // namespace OsuCollector
