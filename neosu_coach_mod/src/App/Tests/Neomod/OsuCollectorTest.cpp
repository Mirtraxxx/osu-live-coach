#include "OsuCollectorTest.h"

#include "Engine.h"
#include "MD5Hash.h"
#include "NetworkHandler.h"
#include "OsuCollectorApi.h"
#include "TestMacros.h"

#include <array>
#include <string_view>

namespace Mc::Tests {

OsuCollectorTest::OsuCollectorTest() { logRaw("OsuCollectorTest created"); }

void OsuCollectorTest::update() {
    if(this->m_done) return;
    this->m_done = true;

    TEST_SECTION("list URL and page parsing");
    {
        const std::string url = OsuCollector::buildListUrl(OsuCollector::Feed::SEARCH, "jump map", "next token", 6);
        TEST_ASSERT(url.find("search=jump%20map") != std::string::npos, "search query is URL encoded");
        TEST_ASSERT(url.find("cursor=next%20token") != std::string::npos, "cursor is URL encoded");

        constexpr std::string_view json =
            R"({"nextPageCursor":"cursor-2","hasMore":true,"collections":[{"id":123,"name":"Jumps","uploader":{"username":"FunOrange","rank":42},"description":"Jump maps","beatmapCount":8,"favourites":2,"modes":{"osu":8,"taiko":2,"mania":0,"fruits":1},"difficultySpread":{"1":1,"5":4,"10":3},"bpmSpread":{"150":2,"180":5,"300":1}}]})";
        OsuCollector::CollectionPage page;
        TEST_ASSERT(OsuCollector::parseCollectionPage(json, page), "valid collection page parses");
        TEST_ASSERT_EQ(page.collections.size(), uSz{1}, "one collection parsed");
        TEST_ASSERT(page.hasMore && page.nextPageCursor == "cursor-2", "pagination cursor parsed");
        if(!page.collections.empty()) {
            const auto &col = page.collections.front();
            TEST_ASSERT(col.id == "123" && col.name == "Jumps", "collection id and name parsed");
            TEST_ASSERT(col.uploader == "FunOrange" && col.uploaderRank == 42, "uploader and rank parsed");
            TEST_ASSERT(col.osu && col.osuCount == 8 && col.taikoCount == 2 && col.fruitsCount == 1,
                        "mode counts parsed");
            TEST_ASSERT(col.difficultySpread[0] == 1 && col.difficultySpread[4] == 4 && col.difficultySpread[9] == 3,
                        "difficultySpread parsed");
            TEST_ASSERT(col.bpmSpread[0] == 2 && col.bpmSpread[3] == 5 && col.bpmSpread[15] == 1,
                        "bpmSpread parsed");
        }
    }

    TEST_SECTION("detail checksums");
    {
        constexpr std::string_view json =
            R"({"id":7,"name":"Jumps","beatmapsets":[{"id":1,"beatmaps":[{"id":10,"checksum":"0123456789abcdef0123456789abcdef"},{"id":11,"checksum":"abcdef0123456789abcdef0123456789"}]}],"unknownChecksums":["0123456789abcdef0123456789abcdef","not-an-md5"]})";
        OsuCollector::CollectionDetail detail;
        TEST_ASSERT(OsuCollector::parseCollectionDetail(json, detail), "valid collection detail parses");
        TEST_ASSERT_EQ(detail.checksums.size(), uSz{2}, "checksums are deduplicated across both fields");
        TEST_ASSERT_EQ(detail.invalidChecksums, uSz{1}, "invalid checksum is counted and ignored");

        OsuCollector::CollectionDetail malformed;
        TEST_ASSERT(!OsuCollector::parseCollectionDetail("{broken", malformed), "malformed JSON is rejected");
        TEST_ASSERT(!OsuCollector::isValidMd5("0123456789abcdef"), "short checksums are rejected");
        TEST_ASSERT(OsuCollector::isValidMd5("ABCDEF0123456789ABCDEF0123456789"), "uppercase MD5 is accepted");
    }

    TEST_SECTION("merge planning");
    {
        const MD5Hash first{"0123456789abcdef0123456789abcdef"};
        const MD5Hash second{"abcdef0123456789abcdef0123456789"};
        const MD5Hash third{"fedcba9876543210fedcba9876543210"};
        const std::array remote{first, second, third, third};
        Hash::flat::set<MD5Hash> destination{second};
        Hash::flat::set<MD5Hash> local{first, second};

        const OsuCollector::MergePlan plan = OsuCollector::planMerge(remote, destination, local);
        TEST_ASSERT_EQ(plan.additions.size(), uSz{2}, "only new unique maps are additions");
        TEST_ASSERT_EQ(plan.duplicates, uSz{2}, "existing and repeated remote checksums are skipped");
        TEST_ASSERT_EQ(plan.locallyOwned, uSz{2}, "locally installed maps are counted once");
    }

    TEST_SECTION("pagination append and dedupe");
    {
        std::vector<OsuCollector::CollectionSummary> results;
        OsuCollector::CollectionPage page1;
        page1.collections.push_back(OsuCollector::CollectionSummary{.id = "1", .name = "First"});
        page1.collections.push_back(OsuCollector::CollectionSummary{.id = "2", .name = "Second"});
        OsuCollector::applyCollectionPage(results, page1, false);
        TEST_ASSERT_EQ(results.size(), uSz{2}, "initial page sets results");

        OsuCollector::CollectionPage page2;
        page2.collections.push_back(OsuCollector::CollectionSummary{.id = "2", .name = "Duplicate"});
        page2.collections.push_back(OsuCollector::CollectionSummary{.id = "3", .name = "Third"});
        OsuCollector::applyCollectionPage(results, page2, true);
        TEST_ASSERT_EQ(results.size(), uSz{3}, "load more appends and dedupes by id");
        if(results.size() == 3) {
            TEST_ASSERT(results[0].id == "1" && results[1].id == "2" && results[2].id == "3",
                        "appended order preserves original items");
        }

        OsuCollector::CollectionPage resetPage;
        resetPage.collections.push_back(OsuCollector::CollectionSummary{.id = "99", .name = "Reset"});
        OsuCollector::applyCollectionPage(results, resetPage, false);
        TEST_ASSERT_EQ(results.size(), uSz{1}, "reset replaces previous results");
        if(!results.empty()) TEST_ASSERT(results[0].id == "99", "reset keeps new page item");
    }

    TEST_SECTION("truncation and layout bounds");
    {
        TEST_ASSERT(OsuCollector::truncateAscii("short", 10) == "short", "short text is unchanged");
        TEST_ASSERT(OsuCollector::truncateAscii("abcdefghij", 7) == "abcd...", "long text is ellipsized");

        struct ViewportCase {
            f32 w;
            f32 h;
            f32 scale;
        };
        const std::array cases{
            ViewportCase{1280.f, 720.f, 1.0f},
            ViewportCase{1280.f, 720.f, 1.5f},
            ViewportCase{1920.f, 1080.f, 1.0f},
            ViewportCase{2560.f, 1440.f, 1.25f},
            ViewportCase{640.f, 480.f, 1.0f},
        };
        for(const auto &c : cases) {
            const OsuCollector::LayoutMetrics m = OsuCollector::computeLayout(c.w, c.h, c.scale);
            TEST_ASSERT(m.padX >= 0.f && m.padX + m.maxW <= c.w + 1.f, "horizontal bounds stay inside viewport");
            TEST_ASSERT(m.searchX + m.searchW + m.gap + m.submitW <= m.padX + m.maxW + 1.f,
                        "search controls fit within maxW");
            TEST_ASSERT(m.statusX + m.statusW <= m.padX + m.maxW + 1.f, "status fits within maxW");
            const u32 expectedCols = (c.w >= 1100.f) ? 4u : (c.w >= 820.f ? 3u : (c.w >= 560.f ? 2u : 1u));
            TEST_ASSERT(m.columns == expectedCols, "card grid columns match viewport width");
            TEST_ASSERT(m.cardW > 0.f && m.cardH > 0.f, "card dimensions are positive");
            if(m.columns == 2u) {
                TEST_ASSERT(m.cardW * 2.f + m.cardGap <= m.maxW + 1.f, "two-column cards fit within maxW");
            }
            TEST_ASSERT(m.listY >= m.statusY + m.statusH, "list starts below status label");
            TEST_ASSERT(m.listY + m.listH + m.gap <= m.loadMoreY + 1.f, "list does not overlap load more button");
            TEST_ASSERT(m.loadMoreY + m.controlH <= c.h + 1.f || m.listH >= m.controlH,
                        "load more button respects viewport");
        }
    }

    TEST_SECTION("detail beatmapsetIds and beatmapsv2 parsing");
    {
        constexpr std::string_view detailJson =
            R"({"id":42,"name":"Stream Practice","description":"Stamina maps","uploader":{"username":"MapperX"},"beatmapCount":3,"favourites":99,"beatmapsets":[{"id":20949,"beatmaps":[{"id":73066,"checksum":"0123456789abcdef0123456789abcdef"}]},{"id":20949,"beatmaps":[{"id":73067,"checksum":"abcdef0123456789abcdef0123456789"}]},{"id":55123,"beatmaps":[{"id":99001,"checksum":"fedcba9876543210fedcba9876543210"}]}]})";
        OsuCollector::CollectionDetail detail;
        TEST_ASSERT(OsuCollector::parseCollectionDetail(detailJson, detail), "detail with beatmapsetIds parses");
        TEST_ASSERT_EQ(detail.beatmapsetIds.size(), uSz{2}, "beatmapsetIds are deduplicated");
        if(detail.beatmapsetIds.size() == 2) {
            TEST_ASSERT(detail.beatmapsetIds[0] == 20949u && detail.beatmapsetIds[1] == 55123u,
                        "beatmapsetIds preserve order");
        }
        TEST_ASSERT(detail.uploader == "MapperX" && detail.favourites == 99u && detail.beatmapCount == 3u,
                    "detail metadata parsed");

        const std::string bmUrl = OsuCollector::buildCollectionBeatmapsUrl("42", "cur-1", 25);
        TEST_ASSERT(bmUrl == "https://osucollector.com/api/collections/42/beatmapsv2?perPage=25&cursor=cur-1",
                    "beatmapsv2 URL built");

        constexpr std::string_view bmJson =
            R"({"nextPageCursor":"cur-2","hasMore":true,"beatmaps":[{"id":73066,"beatmapset_id":20949,"checksum":"0123456789ABCDEF0123456789ABCDEF","version":"Insane","difficulty_rating":6.57,"bpm":190,"cs":4.0,"ar":9.4,"accuracy":9.0,"drain":6.0,"hit_length":180,"status":"ranked","beatmapset":{"id":20949,"artist":"XI","title":"Freedom Dive","creator":"Nakagawa-Kanon"}}]})";
        OsuCollector::CollectionBeatmapPage bmPage;
        TEST_ASSERT(OsuCollector::parseCollectionBeatmapsPage(bmJson, bmPage), "beatmapsv2 page parses");
        TEST_ASSERT(bmPage.hasMore && bmPage.nextPageCursor == "cur-2", "beatmapsv2 cursor parsed");
        TEST_ASSERT_EQ(bmPage.beatmaps.size(), uSz{1}, "one beatmap parsed");
        if(!bmPage.beatmaps.empty()) {
            const auto &bm = bmPage.beatmaps.front();
            TEST_ASSERT(bm.id == 73066u && bm.beatmapsetId == 20949u, "beatmap and set ids parsed");
            TEST_ASSERT(bm.checksum == "0123456789abcdef0123456789abcdef", "checksum lowercased");
            TEST_ASSERT(bm.artist == "XI" && bm.title == "Freedom Dive" && bm.version == "Insane",
                        "beatmapset metadata parsed");
        }
    }

    TEST_PRINT_RESULTS("OsuCollectorTest");
    engine->shutdown();
}

}  // namespace Mc::Tests
