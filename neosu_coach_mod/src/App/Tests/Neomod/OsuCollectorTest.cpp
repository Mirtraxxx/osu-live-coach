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
    if(this->done) return;
    this->done = true;

    TEST_SECTION("list URL and page parsing");
    {
        const std::string url = OsuCollector::buildListUrl(OsuCollector::Feed::SEARCH, "jump map", "next token", 6);
        TEST_ASSERT(url.find("search=jump%20map") != std::string::npos, "search query is URL encoded");
        TEST_ASSERT(url.find("cursor=next%20token") != std::string::npos, "cursor is URL encoded");

        constexpr std::string_view json =
            R"({"nextPageCursor":"cursor-2","hasMore":true,"collections":[{"id":123,"name":"Jumps","uploader":{"username":"FunOrange"},"description":"Jump maps","beatmapCount":8,"favourites":2,"modes":{"osu":true,"taiko":false,"mania":false,"fruits":false}}]})";
        OsuCollector::CollectionPage page;
        TEST_ASSERT(OsuCollector::parseCollectionPage(json, page), "valid collection page parses");
        TEST_ASSERT_EQ(page.collections.size(), uSz{1}, "one collection parsed");
        TEST_ASSERT(page.hasMore && page.nextPageCursor == "cursor-2", "pagination cursor parsed");
        if(!page.collections.empty()) {
            TEST_ASSERT(page.collections.front().id == "123" && page.collections.front().name == "Jumps",
                        "collection id and name parsed");
            TEST_ASSERT(page.collections.front().uploader == "FunOrange" && page.collections.front().osu,
                        "uploader and mode parsed");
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

    TEST_PRINT_RESULTS("OsuCollectorTest");
    engine->shutdown();
}

}  // namespace Mc::Tests
