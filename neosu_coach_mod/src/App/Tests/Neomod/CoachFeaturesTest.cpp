#include "CoachFeaturesTest.h"

#include "CoachAnalyzer.h"
#include "CoachHabits.h"
#include "HitObjects.h"
#include "HitSounds.h"
#include "Paths.h"
#include "ReplayFile.h"
#include "score.h"
#include "StudioAudioSync.h"
#include "StudioReplayGeometry.h"
#include "SpeedPresets.h"
#include "SkinByMod.h"
#include "Themes/Lazer/LazerChatLayering.h"
#include "Themes/Lazer/LazerButtonSystem.h"
#include "Themes/Lazer/LazerModSelectMath.h"
#include "Themes/Lazer/LazerSkippedInput.h"
#include "SpectatorBufferPolicy.h"
#include "DashboardActivityFormat.h"
#include "Engine.h"
#include "TestMacros.h"
#include "VertexArrayObject.h"

#include <array>
#include <limits>
#include <numbers>
#include <chrono>
#include <cmath>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <string>
#include <utility>
#include <vector>

namespace Mc::Tests {
namespace {

using namespace neomod;

Primitives::TimingPoints makeTimingPoints(std::initializer_list<std::pair<f64, bool>> points) {
    std::vector<DBType::TIMINGPOINT> values;
    values.reserve(points.size());
    for(const auto &[timeMS, active] : points) {
        values.push_back(DBType::TIMINGPOINT{timeMS, 0.0, 0, 0, 0, true, active});
    }
    return Primitives::TimingPoints{std::move(values)};
}

std::int64_t localTimestampDaysAgo(int days) {
    const std::time_t now = std::time(nullptr);
    std::tm localTime{};
#ifdef _WIN32
    localtime_s(&localTime, &now);
#else
    localtime_r(&now, &localTime);
#endif
    localTime.tm_mday -= days;
    localTime.tm_hour = 12;
    localTime.tm_min = 0;
    localTime.tm_sec = 0;
    return static_cast<std::int64_t>(std::mktime(&localTime));
}

CoachHabits::CompletedRun habitRun(std::string md5, int daysAgo, float acc, int misses, float ur) {
    return {.unixTimestamp = localTimestampDaysAgo(daysAgo),
            .md5 = std::move(md5),
            .mods = 8,
            .acc = acc,
            .misses = misses,
            .ur = ur,
            .meanErrorMs = 1.25f,
            .timingSpreadMs = 8.5f};
}

}  // namespace

CoachFeaturesTest::CoachFeaturesTest() { logRaw("CoachFeaturesTest created"); }

void CoachFeaturesTest::update() {
    if(m_ran) return;
    m_ran = true;
    this->runTests();
    TEST_PRINT_RESULTS("CoachFeaturesTest");
    engine->shutdown();
}

void CoachFeaturesTest::runTests() {
    using CoachAnalyzer::extractKiaiSections;
    using CoachAnalyzer::normalizeSmartSliceRange;
    using CoachAnalyzer::sliceSpeedPresetsForClockRate;
    using CoachAnalyzer::sliceWindowForMiss;
    using CoachAnalyzer::pickLongestKiaiSection;

    TEST_SECTION("Studio replay geometry");
    {
        using StudioReplayGeometry::objectAlpha;
        using StudioReplayGeometry::visibleInFuture;

        constexpr f64 startTimeMS = 10000.0;
        for(const f32 approachTimeMS : {450.f, 300.f}) {
            TEST_ASSERT(visibleInFuture(startTimeMS - approachTimeMS, startTimeMS, approachTimeMS),
                        "a future object is visible exactly at its AR approach boundary");
            TEST_ASSERT(!visibleInFuture(startTimeMS - approachTimeMS - 1.0, startTimeMS, approachTimeMS),
                        "a future object stays hidden one millisecond before its AR approach boundary");
            TEST_ASSERT(objectAlpha(startTimeMS - approachTimeMS - 1.0, startTimeMS, startTimeMS, approachTimeMS) ==
                            0.f,
                        "objects before the approach boundary have no alpha");
        }
        TEST_ASSERT(objectAlpha(startTimeMS - 225.0, startTimeMS, startTimeMS, 450.f) > 0.f,
                    "an approaching object fades in during its actual approach window");
        TEST_ASSERT(objectAlpha(startTimeMS, startTimeMS, startTimeMS, 450.f) == 1.f,
                    "an object is fully visible at its start time");
        TEST_ASSERT(objectAlpha(startTimeMS + 250.0, startTimeMS, startTimeMS, 450.f) == 0.f,
                    "a finished object fades out over the subtle post-end window");
    }

    TEST_SECTION("Curved sliderball spans and transforms");
    {
        const std::array<vec2, 4> controlPoints{{{64.f, 90.f}, {160.f, 28.f}, {292.f, 120.f}, {418.f, 286.f}}};
        neomod::HitObjects hitObjects;
        hitObjects.types.push_back(HitObjectType::SLIDER);
        hitObjects.typeIndices.push_back(0);
        hitObjects.clickTimes.push_back(1000);
        hitObjects.endTimes.push_back(4000);
        hitObjects.sliders.emplace_back(SLIDERCURVETYPE::BEZIER, std::span<const vec2>{controlPoints}, 0.f);
        auto &slider = hitObjects.sliderAt(0);
        slider.repeat = 3;
        slider.sliderTimeMSWithoutRepeats = 1000.f;
        slider.sliderTimeMS = 3000.f;
        slider.stackOffset = vec2{6.f, -4.f};

        const auto stackedPoints = StudioReplayGeometry::transformSliderPoints(
            slider.curve.getPoints(), slider.stackOffset, [](vec2 point) { return point; });
        const auto near = [](vec2 a, vec2 b, f32 tolerance = 1.5f) {
            return std::abs(a.x - b.x) <= tolerance && std::abs(a.y - b.y) <= tolerance;
        };

        struct SliderParityPoint {
            i32 timeMS;
            i32 spanIndex;
            f32 progress;
            bool reversed;
        };
        const std::array<SliderParityPoint, 11> parityPoints{{
            {1000, 0, 0.f, false}, {1100, 0, 0.1f, false}, {1999, 0, 0.999f, false},
            {2000, 1, 1.f, true},  {2200, 1, 0.8f, true},  {2999, 1, 0.001f, true},
            {3000, 2, 0.f, false}, {3500, 2, 0.5f, false}, {3999, 2, 0.999f, false},
            {4000, 2, 1.f, false}, {4500, 2, 1.f, false},
        }};
        for(const SliderParityPoint &point : parityPoints) {
            const auto sample = StudioReplayGeometry::sampleSlider(stackedPoints, point.timeMS, 1000.0, 4000.0, 3);
            const vec2 rawPos = hitObjects.rawPosAt(0, point.timeMS);
            StudioReplayGeometry::SliderSpanProgress expectedSpan{point.progress, point.spanIndex, point.reversed};
            const auto actualSpan = StudioReplayGeometry::sliderSpanProgress(point.timeMS, 1000.0, 4000.0, 3);
            TEST_ASSERT_EQ(actualSpan.spanIndex, expectedSpan.spanIndex, "slider samples stay on the expected repeat span");
            TEST_ASSERT_EQ(actualSpan.reversed, expectedSpan.reversed, "slider sample direction alternates on repeats");
            TEST_ASSERT(std::abs(actualSpan.progress - expectedSpan.progress) < 0.002f,
                        "repeat endpoints clamp to the correct forward or reverse endpoint");
            TEST_ASSERT(near(sample.position, rawPos), "curved sliderball sampling matches HitObjects::rawPosAt");

            neomod::updateSlide(slider, 1000, point.timeMS, true);
            TEST_ASSERT(near(sample.position, slider.curPointRaw),
                        "curved sliderball sampling matches SliderState updated by updateSlide");
        }

        const std::span<const vec2> rawPoints = slider.curve.getPoints();
        for(const bool hardRock : {false, true}) {
            const vec2 stackOffset = hardRock ? vec2{12.f, -12.f} : vec2{12.f, 12.f};
            const auto pixels = StudioReplayGeometry::transformSliderPoints(
                rawPoints, stackOffset, [hardRock](vec2 point) {
                    if(hardRock) point.y = 384.f - point.y;
                    return point;
                });
            for(const f32 progress : {0.f, 0.5f, 1.f}) {
                const vec2 curvePoint = StudioReplayGeometry::samplePolyline(pixels, progress).position;
                vec2 expected = slider.curve.pointAt(progress);
                expected.x -= stackOffset.x;
                expected.y -= stackOffset.y;
                if(hardRock) expected.y = 384.f - expected.y;
                TEST_ASSERT(near(curvePoint, expected, 2.f),
                            "normal and HR curve points subtract stack before one judge-space transform");
            }
        }
    }

    TEST_SECTION("Combo numbers survive combo breaks");
    {
        const std::array<i32, 3> comboNumbers{1, 2, 1};
        const std::array<HitObjectType, 3> objectTypes{HitObjectType::CIRCLE, HitObjectType::SLIDER,
                                                       HitObjectType::CIRCLE};
        TEST_ASSERT(objectTypes[0] == HitObjectType::CIRCLE, "the first combo number belongs to a circle");
        TEST_ASSERT_EQ(StudioReplayGeometry::comboNumberAt(comboNumbers, 0), 1,
                       "circle combo number starts at one");
        TEST_ASSERT_EQ(StudioReplayGeometry::comboNumberAt(comboNumbers, 1), 2,
                       "slider combo number continues before the combo break");
        TEST_ASSERT_EQ(StudioReplayGeometry::comboNumberAt(comboNumbers, 2), 1,
                       "circle combo number resets after the combo break");
        TEST_ASSERT(objectTypes[1] == HitObjectType::SLIDER, "the continued combo test covers a slider");
        TEST_ASSERT(objectTypes[2] == HitObjectType::CIRCLE, "the reset combo number belongs to a circle");
        TEST_ASSERT_EQ(StudioReplayGeometry::comboNumberAt(comboNumbers, 3), 0,
                       "missing combo data falls back to an empty display number");
    }

    TEST_SECTION("Studio audio sync helpers");
    {
        using StudioAudioSync::computeStudioAudioRate;
        using StudioAudioSync::chartTimeToAudioPosMS;
        using StudioAudioSync::shouldResyncStudioAudio;

        TEST_ASSERT(std::abs(computeStudioAudioRate(0.10f, 0.75f) - 0.075f) < 0.0001f,
                    "Half Time rate scales 0.10x playback cleanly");
        TEST_ASSERT(std::abs(computeStudioAudioRate(0.10f, 1.50f) - 0.15f) < 0.0001f,
                    "Double Time rate scales 0.10x playback cleanly");
        TEST_ASSERT(std::abs(computeStudioAudioRate(0.05f, 1.0f) - 0.05f) < 0.0001f,
                    "audio rate keeps the exact 0.05x floor");
        TEST_ASSERT(std::abs(computeStudioAudioRate(0.01f, 1.0f) - 0.05f) < 0.0001f,
                    "audio rate clamps below-floor values");
        TEST_ASSERT(std::abs(computeStudioAudioRate(1.0f, 1.0f) - 1.0f) < 0.0001f,
                    "normal playback keeps a 1.0x audio rate");

        TEST_ASSERT_EQ(chartTimeToAudioPosMS(1000.0, 100), 900, "positive map offset is removed from chart time");
        TEST_ASSERT_EQ(chartTimeToAudioPosMS(1000.0, -100), 1100, "negative map offset advances audio position");
        TEST_ASSERT_EQ(chartTimeToAudioPosMS(50.0, 100), -50, "audio positions support negative lead-in");

        TEST_ASSERT(!shouldResyncStudioAudio(1000.0, 950.0, 0), "audio drift within threshold does not resync");
        TEST_ASSERT(shouldResyncStudioAudio(1000.0, 930.0, 0), "audio drift beyond threshold resyncs");
    }

    TEST_SECTION("Kiai extraction");
    {
        const auto noPoints = extractKiaiSections(Primitives::TimingPoints{}, 10000);
        const auto noKiai = extractKiaiSections(makeTimingPoints({{0, false}, {3000, false}}), 10000);
        TEST_ASSERT(noPoints.empty(), "empty timing points produce no Kiai sections");
        TEST_ASSERT(noKiai.empty(), "inactive timing points produce no Kiai sections");
    }
    {
        const auto sections = extractKiaiSections(makeTimingPoints({{1000, true}, {2500, false}, {3000, true}}),
                                                  5000, 0);
        TEST_ASSERT_EQ(sections.size(), 2u, "active ranges remain separate when merging is disabled");
        TEST_ASSERT_EQ(sections[0].startMS, 1000u, "active range starts at its timing point");
        TEST_ASSERT_EQ(sections[0].endMS, 2500u, "active range ends at the next timing point");
        TEST_ASSERT_EQ(sections[1].startMS, 3000u, "final active range starts at its timing point");
        TEST_ASSERT_EQ(sections[1].endMS, 5000u, "final active range extends to the map end");
    }
    {
        const auto sections = extractKiaiSections(
            makeTimingPoints({{0, false}, {1000, true}, {2000, true}, {2000, false}, {3000, true}}), 4000, 0);
        TEST_ASSERT_EQ(sections.size(), 2u, "last same-timestamp transition wins");
        TEST_ASSERT_EQ(sections[0].endMS, 2000u, "active interval ends at the same-timestamp transition");
        TEST_ASSERT_EQ(sections[1].startMS, 3000u, "same-timestamp off state stays inactive until next point");
    }
    {
        const auto merged = extractKiaiSections(makeTimingPoints({{0, true}, {1500, false}, {2000, true},
                                                                  {3500, false}}),
                                                4000);
        const auto separate = extractKiaiSections(makeTimingPoints({{0, true}, {1500, false}, {2001, true},
                                                                    {3500, false}}),
                                                  4000);
        TEST_ASSERT_EQ(merged.size(), 1u, "off gaps of exactly 500ms merge");
        TEST_ASSERT_EQ(merged[0].endMS, 3500u, "merged Kiai interval includes the gap");
        TEST_ASSERT_EQ(separate.size(), 2u, "off gaps of 501ms stay separate");
    }
    {
        const auto flicker = extractKiaiSections(makeTimingPoints({{0, true}, {999, false}}), 3000);
        const auto minimum = extractKiaiSections(makeTimingPoints({{0, true}, {1000, false}}), 3000);
        TEST_ASSERT(flicker.empty(), "active flickers shorter than 1000ms are discarded");
        TEST_ASSERT_EQ(minimum.size(), 1u, "an interval exactly 1000ms long is kept");
    }
    {
        const auto one = extractKiaiSections(makeTimingPoints({{500, true}, {2500, false}}), 5000);
        const auto many = extractKiaiSections(makeTimingPoints({{0, true}, {1500, false}, {2101, true},
                                                                {3700, false}, {4300, true}, {5800, false}}),
                                              6000);
        TEST_ASSERT_EQ(one.size(), 1u, "one active interval produces one section");
        TEST_ASSERT_EQ(one[0].label, std::string("Main Kiai"), "one section uses the Main Kiai label");
        TEST_ASSERT_EQ(many.size(), 3u, "separated intervals produce multiple sections");
        TEST_ASSERT_EQ(many[0].label, std::string("Kiai 1"), "first multiple section label");
        TEST_ASSERT_EQ(many[1].label, std::string("Kiai 2"), "second multiple section label");
        TEST_ASSERT_EQ(many[2].label, std::string("Kiai 3"), "third multiple section label");
    }

    TEST_SECTION("Longest Kiai selection");
    {
        const std::vector<CoachKiaiSection> sections{{0, 1000, "first"}, {2000, 5000, "longest"},
                                                     {6000, 9000, "same length"}};
        const auto longest = pickLongestKiaiSection(sections);
        TEST_ASSERT(!pickLongestKiaiSection({}).has_value(), "empty Kiai list has no longest section");
        TEST_ASSERT(longest.has_value(), "longest Kiai section exists");
        TEST_ASSERT_EQ(longest.value(), size_t{1}, "longest selection keeps the earliest tie");
    }

    TEST_SECTION("Smart slice normalization");
    {
        auto range = normalizeSmartSliceRange(0, 200, 5000);
        TEST_ASSERT_EQ(range.first, 0u, "minimum slice at map start clamps to zero");
        TEST_ASSERT_EQ(range.second, 2000u, "minimum slice at map start expands to 2000ms");

        range = normalizeSmartSliceRange(4900, 5500, 5000);
        TEST_ASSERT_EQ(range.first, 3000u, "minimum slice at map end expands within bounds");
        TEST_ASSERT_EQ(range.second, 5000u, "minimum slice at map end clamps to map length");

        range = normalizeSmartSliceRange(2100, 2200, 5000);
        TEST_ASSERT_EQ(range.first, 1150u, "short range expands around its midpoint");
        TEST_ASSERT_EQ(range.second, 3150u, "expanded range meets the requested minimum");

        range = normalizeSmartSliceRange(500, 2500, 1000);
        TEST_ASSERT_EQ(range.first, 500u, "short maps retain their clamped start");
        TEST_ASSERT_EQ(range.second, 1000u, "short maps clamp end without exceeding map length");

        range = normalizeSmartSliceRange(4000, 1000, 5000, 2000);
        TEST_ASSERT_EQ(range.first, 1000u, "reversed bounds are swapped into ascending order");
        TEST_ASSERT_EQ(range.second, 4000u, "reversed bounds preserve an already long range");
    }

    TEST_SECTION("Slice window for miss");
    {
        auto checkRange = [&](std::pair<u32, u32> actual, u32 expStart, u32 expEnd, const char *label) {
            TEST_ASSERT_EQ(actual.first, expStart, label);
            TEST_ASSERT_EQ(actual.second, expEnd, label);
        };
        checkRange(sliceWindowForMiss(50000, 0, 20000, 120000), 47000u, 67000u,
                   "preserves width and adds 3s lead-in");
        checkRange(sliceWindowForMiss(50000, 10000, 20000, 120000), 47000u, 57000u,
                   "preserves custom narrower width");
        checkRange(sliceWindowForMiss(500, 0, 20000, 120000), 0u, 20000u,
                   "clamps at start of map");
        checkRange(sliceWindowForMiss(119000, 0, 20000, 120000), 100000u, 120000u,
                   "clamps at end of map");
        checkRange(sliceWindowForMiss(10000, 4000, 5000, 120000), 9000u, 11000u,
                   "floors tiny width to minDurationMS and keeps miss inside");
        checkRange(sliceWindowForMiss(50000, 0, 120000, 120000), 47000u, 67000u,
                   "escapes Full Map selection back to default window around miss");
        checkRange(sliceWindowForMiss(1000, 0, 20000, 1500), 0u, 1500u,
                   "handles map shorter than minDurationMS");
        checkRange(sliceWindowForMiss(1000, 0, 20000, 0), 0u, 0u,
                   "handles zero-length map safely");
        checkRange(normalizeSmartSliceRange(0, 120000, 120000), 0u, 120000u,
                   "Full Map range survives normalizeSmartSliceRange");

        auto checkSpeeds = [&](f32 rate, f32 e0, f32 e1, f32 e2, const char *label) {
            const auto s = sliceSpeedPresetsForClockRate(rate);
            TEST_ASSERT(std::abs(s[0] - e0) < 0.001f && std::abs(s[1] - e1) < 0.001f && std::abs(s[2] - e2) < 0.001f,
                        label);
        };
        checkSpeeds(1.00f, 0.90f, 0.95f, 1.00f, "NoMod defaults to 0.90x / 0.95x / 1.00x");
        checkSpeeds(1.50f, 1.40f, 1.45f, 1.50f, "DT defaults to 1.40x / 1.45x / 1.50x");
        checkSpeeds(0.75f, 0.65f, 0.70f, 0.75f, "HT adapts to 0.65x / 0.70x / 0.75x");
        checkSpeeds(1.20f, 1.10f, 1.15f, 1.20f, "Custom 1.20x adapts to 1.10x / 1.15x / 1.20x");
        checkSpeeds(0.50f, 0.50f, 0.50f, 0.50f, "Low clockRate clamps safely at 0.50x");
        checkSpeeds(0.00f, 0.90f, 0.95f, 1.00f, "Invalid clockRate falls back to NoMod presets");
    }

    TEST_SECTION("Retry streak tracking");
    {
        CoachHabits::SessionTracker tracker;
        tracker.onMapSelected("map-a");
        TEST_ASSERT_EQ(tracker.onCompletedRun("map-a"), 0, "the first completed run is cold, not a retry");
        tracker.onMidMapRetry("map-a");
        tracker.onMidMapRetry("map-a");
        TEST_ASSERT_EQ(tracker.onCompletedRun("map-a"), 2, "mid-map restarts count without a completion double-count");
        TEST_ASSERT_EQ(tracker.onCompletedRun("map-a"), 3, "a repeated completed run increments the retry streak");
        TEST_ASSERT(tracker.shouldShowRetryNudge(), "three consecutive retries trigger the nudge");

        tracker.onMapSelected("map-b");
        TEST_ASSERT_EQ(tracker.consecutiveRetries(), 0, "switching maps resets the retry streak");
        TEST_ASSERT_EQ(tracker.onCompletedRun("map-b"), 0, "the first completion after a map switch is cold");
        tracker.onMidMapRetry("map-c");
        TEST_ASSERT_EQ(tracker.consecutiveRetries(), 1, "a retry event on a new map starts at one");
    }
    {
        CoachHabits::SessionTracker tracker;
        for(int i = 0; i < 21; ++i) tracker.onMidMapRetry("map-" + std::to_string(i));
        TEST_ASSERT_EQ(tracker.recentMD5s().size(), size_t{20}, "recent map history is bounded to twenty entries");
        TEST_ASSERT_EQ(tracker.recentMD5s().front(), std::string("map-1"), "the oldest recent map is evicted first");
        tracker.onMidMapRetry("map-20");
        TEST_ASSERT_EQ(tracker.recentMD5s().size(), size_t{20}, "replaying a recent map does not create duplicates");
        TEST_ASSERT_EQ(tracker.recentMD5s().back(), std::string("map-20"), "a replayed map moves to the newest position");
    }
    TEST_SECTION("Suggestion history deduplication and bound");
    {
        CoachHabits::SessionTracker tracker;
        tracker.rememberSuggestion("suggestion-a");
        tracker.rememberSuggestion("suggestion-b");
        tracker.rememberSuggestion("");
        tracker.rememberSuggestion("suggestion-a");
        TEST_ASSERT_EQ(tracker.recentSuggestions().size(), size_t{2}, "empty and duplicate suggestions are ignored");
        TEST_ASSERT_EQ(tracker.recentSuggestions().front(), std::string("suggestion-b"),
                       "a repeated suggestion moves to the newest position");
        TEST_ASSERT_EQ(tracker.recentSuggestions().back(), std::string("suggestion-a"),
                       "the most recent suggestion is stored last");

        for(int i = 0; i < 25; ++i) tracker.rememberSuggestion("suggestion-" + std::to_string(i));
        TEST_ASSERT_EQ(tracker.recentSuggestions().size(), size_t{24}, "suggestion history is bounded to 24 entries");
        TEST_ASSERT_EQ(tracker.recentSuggestions().front(), std::string("suggestion-1"),
                       "the oldest suggestion is evicted first");
    }

    const auto tempRoot = std::filesystem::temp_directory_path() /
                          ("coach-habits-test-" + std::to_string(
                               std::chrono::steady_clock::now().time_since_epoch().count()));
    std::filesystem::create_directories(tempRoot);

    TEST_SECTION("Cold run TSV round trip and malformed rows");
    {
        const std::string today = CoachHabits::localDateFromUnixTimestamp(localTimestampDaysAgo(0));
        const CoachHabits::ColdRunRecord record{today, "round-trip-md5", 123u, 98.765f, 4, 17.25f, -0.5f, 9.75f};
        const auto parsed = CoachHabits::parseColdRunLine(CoachHabits::serializeColdRunRecord(record));
        TEST_ASSERT(parsed.has_value(), "serialized cold row parses successfully");
        TEST_ASSERT_EQ(parsed->date, record.date, "date survives TSV round trip");
        TEST_ASSERT_EQ(parsed->md5, record.md5, "MD5 survives TSV round trip");
        TEST_ASSERT_EQ(parsed->mods, record.mods, "mods survive TSV round trip");
        TEST_ASSERT(std::abs(parsed->acc - record.acc) < 0.0001f, "accuracy survives TSV round trip");
        TEST_ASSERT_EQ(parsed->misses, record.misses, "miss count survives TSV round trip");
        TEST_ASSERT(std::abs(parsed->ur - record.ur) < 0.0001f, "UR survives TSV round trip");
        TEST_ASSERT(!CoachHabits::parseColdRunLine(today + "\ttruncated"), "truncated TSV rows are ignored");
        TEST_ASSERT(!CoachHabits::parseColdRunLine(today + "\tbad\tnot-a-mask\t1\t2\t3\t4\t5"),
                    "malformed numeric fields are ignored");

        const auto path = (tempRoot / "round-trip.tsv").string();
        {
            std::ofstream file(path);
            file << CoachHabits::serializeColdRunRecord(record) << '\n'
                 << "truncated\trow\n"
                 << today << "\tbad\tnot-a-mask\t1\t2\t3\t4\t5\n";
        }
        const auto loaded = CoachHabits::loadColdRuns(path);
        TEST_ASSERT_EQ(loaded.size(), size_t{1}, "loading skips malformed and truncated rows");
    }

    TEST_SECTION("First cold run per map and local day");
    {
        const auto path = (tempRoot / "first-run.tsv").string();
        CoachHabits::SessionTracker tracker;
        const auto first = habitRun("daily-map", 0, 97.5f, 6, 120.f);
        const auto firstStatus = CoachHabits::recordOrLookupColdRun(tracker, path, first);
        TEST_ASSERT(firstStatus.isColdFirstRunToday, "the first run for a map today is marked cold");

        auto second = first;
        second.acc = 99.1f;
        second.misses = 1;
        const auto secondStatus = CoachHabits::recordOrLookupColdRun(tracker, path, second);
        TEST_ASSERT(!secondStatus.isColdFirstRunToday, "a later run the same day is not cold");
        const auto saved = CoachHabits::loadColdRuns(path);
        TEST_ASSERT_EQ(saved.size(), size_t{1}, "the same map and day is stored only once");
        TEST_ASSERT(std::abs(saved.front().acc - first.acc) < 0.0001f, "the first daily run is never overwritten");
        TEST_ASSERT_EQ(saved.front().misses, first.misses, "the first run's miss count is preserved");
    }

    TEST_SECTION("Latest earlier cold run deltas");
    {
        const auto path = (tempRoot / "deltas.tsv").string();
        const auto old = habitRun("delta-map", 4, 94.0f, 9, 130.f);
        const auto recent = habitRun("delta-map", 2, 96.5f, 5, 110.f);
        {
            std::ofstream file(path);
            file << CoachHabits::serializeColdRunRecord(
                        {CoachHabits::localDateFromUnixTimestamp(old.unixTimestamp), old.md5, old.mods, old.acc,
                         old.misses, old.ur, old.meanErrorMs, old.timingSpreadMs})
                 << '\n';
            file << CoachHabits::serializeColdRunRecord(
                        {CoachHabits::localDateFromUnixTimestamp(recent.unixTimestamp), recent.md5, recent.mods,
                         recent.acc, recent.misses, recent.ur, recent.meanErrorMs, recent.timingSpreadMs})
                 << '\n';
        }
        CoachHabits::SessionTracker tracker;
        const auto todayRun = habitRun("delta-map", 0, 98.0f, 2, 100.f);
        const auto status = CoachHabits::recordOrLookupColdRun(tracker, path, todayRun);
        TEST_ASSERT(status.hasPreviousColdRun, "a previous cold run is found");
        TEST_ASSERT_EQ(status.previousDate, CoachHabits::localDateFromUnixTimestamp(recent.unixTimestamp),
                       "deltas use the latest earlier calendar day");
        TEST_ASSERT(std::abs(status.deltaAcc - 1.5f) < 0.0001f, "accuracy delta compares with latest earlier run");
        TEST_ASSERT_EQ(status.deltaMisses, -3, "miss delta compares with latest earlier run");
        TEST_ASSERT(std::abs(status.deltaUR + 10.f) < 0.0001f, "UR delta compares with latest earlier run");
    }

    TEST_SECTION("Fresh similar map filtering and ranking");
    {
        const CoachHabits::CoachMapCandidate current{"current", "current-set", 5.0f, 180.f, "Current"};
        const std::vector<CoachHabits::CoachMapCandidate> excluded{
            {"current", "other-set", 5.0f, 180.f, "Current duplicate"},
            {"same-set", "current-set", 5.0f, 180.f, "Same set"},
            {"recent", "recent-set", 5.0f, 180.f, "Recently played"},
            {"bad-stars", "bad-set", 0.0f, 180.f, "Invalid stars"},
            {"bad-bpm", "bad-set", 5.0f, 0.0f, "Invalid BPM"},
            {"low-stars", "edge-set", 4.549f, 180.f, "Outside low star bound"},
            {"high-stars", "edge-set", 5.451f, 180.f, "Outside high star bound"},
            {"low-bpm", "edge-set", 5.0f, 152.9f, "Outside low BPM bound"},
            {"high-bpm", "edge-set", 5.0f, 207.1f, "Outside high BPM bound"},
        };
        TEST_ASSERT(!CoachHabits::pickFreshSimilarMap(current, excluded, {"recent"}).has_value(),
                    "current, same-set, recent, and invalid candidates are excluded");

        const std::vector<CoachHabits::CoachMapCandidate> boundaries{
            {"star-low", "set-1", 4.55f, 180.f, "Lower star boundary"},
            {"star-high", "set-2", 5.45f, 180.f, "Upper star boundary"},
            {"bpm-low", "set-3", 5.0f, 153.f, "Lower BPM boundary"},
            {"bpm-high", "set-4", 5.0f, 207.f, "Upper BPM boundary"},
        };
        for(const auto &candidate : boundaries) {
            TEST_ASSERT(CoachHabits::pickFreshSimilarMap(current, {candidate}, {}).has_value(),
                        "inclusive star and BPM tolerance boundaries qualify");
        }

        const std::vector<CoachHabits::CoachMapCandidate> ranked{
            {"far", "set-far", 5.2f, 180.f, "Farther"},
            {"best", "set-best", 5.1f, 180.f, "Closest"},
        };
        const auto best = CoachHabits::pickFreshSimilarMap(current, ranked, {});
        TEST_ASSERT(best.has_value(), "the ranked pool has a valid candidate");
        TEST_ASSERT_EQ(best->md5, std::string("best"), "the lowest normalized distance wins");

        const std::vector<CoachHabits::CoachMapCandidate> tied{
            {"z-tie", "set-z", 5.1f, 180.f, "Tie"},
            {"a-tie", "set-a", 5.1f, 180.f, "Tie"},
        };
        const auto tieBreak = CoachHabits::pickFreshSimilarMap(current, tied, {});
        TEST_ASSERT(tieBreak.has_value(), "equal-distance candidates are available");
        TEST_ASSERT_EQ(tieBreak->md5, std::string("a-tie"), "equal distances break ties by MD5");

        const std::vector<CoachHabits::CoachMapCandidate> none{
            {"current", "set", 5.0f, 180.f, "Current"},
            {"outside", "other", 6.0f, 180.f, "Outside tolerance"},
        };
        TEST_ASSERT(!CoachHabits::pickFreshSimilarMap(current, none, {}).has_value(),
                    "no qualifying map returns nullopt");
    }

    TEST_SECTION("Fresh map pattern classification and style selection");
    {
        using namespace CoachHabits;
        std::vector<CoachPatternNote> jumps, streams, tech;
        for(int i = 0; i < 20; ++i) {
            jumps.push_back({i % 2 ? 420.f : 60.f, 120.f, (19 - i) * 300});
            streams.push_back({float(i * 8), 120.f, i * 150});
            const int time = (i / 2) * 650 + (i % 2) * 200;
            tech.push_back({float(i * 10), 120.f, time, time + 140, i % 2 == 0, true, 2});
        }
        const auto jump = analyzeMapPatternProfile(jumps, 100.f);
        const auto stream = analyzeMapPatternProfile(streams, 100.f);
        const auto technical = analyzeMapPatternProfile(tech, 100.f);
        TEST_ASSERT(jump.valid && jump.primaryStyle == CoachMapStyle::JUMP && jump.jumpSpacing == 360.f,
                    "unsorted wide half beats classify as jump");
        TEST_ASSERT(stream.valid && stream.primaryStyle == CoachMapStyle::STREAM && stream.streamRatio == 1.f,
                    "dense quarter beats classify as stream");
        TEST_ASSERT(technical.valid && technical.primaryStyle == CoachMapStyle::TECH && technical.sliderRatio == 0.5f,
                    "repeated curves with irregular rhythm classify as tech");
        streams.resize(4);
        TEST_ASSERT(analyzeMapPatternProfile(streams, 100.f).burstRatio == 1.f, "four notes form a burst");
        TEST_ASSERT(!analyzeMapPatternProfile({}, 100.f).valid, "empty map has no profile");

        CoachMapCandidate current{"current", "base", 5.f, 180.f, {}, 4.f, 9.f, 90000, jump};
        const CoachMapCandidate aim{"z", "aim", 5.f, 180.f, {}, 4.f, 9.f, 100000, jump};
        const CoachMapCandidate flow{"b", "flow", 5.f, 180.f, {}, 4.f, 9.f, 100000, stream};
        const CoachMapCandidate tricky{"a", "tricky", 5.f, 180.f, {}, 4.f, 9.f, 100000, technical};
        const std::vector<CoachMapCandidate> pool{aim, flow, tricky};
        const auto chooses = [&](CoachMapStyle style, const CoachMapCandidate &expected) {
            const auto best = pickFreshSimilarMap(current, pool, {}, {}, {}, style, 5);
            return best && best->md5 == expected.md5;
        };
        TEST_ASSERT(chooses(CoachMapStyle::AUTO, aim), "auto matches jump");
        TEST_ASSERT(chooses(CoachMapStyle::STREAM, flow), "forced stream overrides jump");
        TEST_ASSERT(chooses(CoachMapStyle::TECH, tricky), "forced tech overrides jump");
        current.styleProfile = stream;
        TEST_ASSERT(chooses(CoachMapStyle::AUTO, flow), "auto matches stream");
        TEST_ASSERT(chooses(CoachMapStyle::JUMP, aim), "forced jump overrides stream");
        const auto fallback = pickFreshSimilarMap(current, {aim}, {}, {}, {}, CoachMapStyle::TECH, 0);
        TEST_ASSERT(fallback && fallback->md5 == aim.md5, "unavailable style falls back to a compatible map");

        current.styleProfile = jump;
        auto marathon = aim;
        marathon.md5 = "marathon";
        marathon.lengthMS = 360000;
        const auto shortPick = pickFreshSimilarMap(current, {marathon, aim}, {}, {}, {}, 0);
        TEST_ASSERT(shortPick && shortPick->md5 == aim.md5, "length breaks equal style and difficulty ties");
        auto incompatible = aim;
        incompatible.md5 = "bad";
        incompatible.ar = 3.f;
        incompatible.cs = 7.f;
        for(const auto mods : {CoachModContext{false, false, 1.5f}, CoachModContext{true, false, 1.f},
                               CoachModContext{true, false, 1.5f}}) {
            const auto next = pickFreshSimilarMap(current, {aim, marathon, incompatible, flow}, {}, {aim.md5},
                                                  mods, CoachMapStyle::JUMP, 0);
            TEST_ASSERT(next && next->md5 == marathon.md5, "style rotation respects DT, HR and DTHR filters");
        }
    }

    TEST_SECTION("Fresh similar map suggestion rotation");
    {
        const CoachHabits::CoachMapCandidate current{"current", "current-set", 5.0f, 180.f, "Current"};
        const std::vector<CoachHabits::CoachMapCandidate> pool{
            {"current", "other-set", 5.0f, 180.f, "Current duplicate"},
            {"same-set", "current-set", 5.0f, 180.f, "Same set"},
            {"alpha", "set-alpha", 5.0f, 180.f, "Alpha"},
            {"beta", "set-beta", 5.0f, 180.f, "Beta"},
            {"gamma", "set-gamma", 5.0f, 180.f, "Gamma"},
        };
        const CoachHabits::CoachModContext mods{};
        std::vector<std::string> suggestions;
        std::vector<std::string> returned;
        for(int i = 0; i < 3; ++i) {
            const auto next = CoachHabits::pickFreshSimilarMap(current, pool, {}, suggestions, mods, 0);
            TEST_ASSERT(next.has_value(), "an unseen similar map remains available");
            if(!next) continue;
            returned.push_back(next->md5);
            suggestions.push_back(next->md5);
        }
        TEST_ASSERT_EQ(returned.size(), size_t{3}, "rotation returns all three candidates before wrapping");
        TEST_ASSERT_EQ(returned[0], std::string("alpha"), "rotation starts with the lowest MD5 tie");
        TEST_ASSERT_EQ(returned[1], std::string("beta"), "rotation skips the first suggestion on the next pick");
        TEST_ASSERT_EQ(returned[2], std::string("gamma"), "rotation reaches the final unseen suggestion");

        const auto wrapped = CoachHabits::pickFreshSimilarMap(current, pool, {}, suggestions, mods, 0);
        TEST_ASSERT(wrapped.has_value(), "all-seen suggestions gracefully wrap to the first candidate");
        if(wrapped) TEST_ASSERT_EQ(wrapped->md5, std::string("alpha"), "wrap-around cycles through suggestions");

        const std::vector<std::string> allPlayed{"alpha", "beta", "gamma"};
        const auto playedFallback = CoachHabits::pickFreshSimilarMap(current, pool, allPlayed, suggestions, mods, 1);
        TEST_ASSERT(playedFallback.has_value(), "all-played history falls back to the top candidate pool");
        if(playedFallback) {
            TEST_ASSERT_EQ(playedFallback->md5, std::string("beta"), "fallback remains deterministic for its seed");
            TEST_ASSERT(playedFallback->md5 != current.md5 && playedFallback->setKey != current.setKey,
                        "fallback still excludes the current map and same set");
        }
    }

    TEST_SECTION("Fresh similar map Hard Rock stats and filtering");
    {
        const CoachHabits::CoachModContext hr{true, false, 1.0f};
        TEST_ASSERT(std::abs(CoachHabits::effectiveCS(5.0f, hr) - 6.5f) < 0.0001f,
                    "Hard Rock scales CS by 1.3");
        TEST_ASSERT(std::abs(CoachHabits::effectiveAR(9.0f, hr) - 10.0f) < 0.0001f,
                    "Hard Rock caps base AR at ten before timing conversion");

        const CoachHabits::CoachMapCandidate current{"hr-current", "hr-current-set", 5.0f, 180.f, "HR current",
                                                       5.0f, 9.0f};
        const std::vector<CoachHabits::CoachMapCandidate> candidates{
            {"hr-bad-cs", "hr-set-bad", 5.0f, 180.f, "CS mismatch", 1.0f, 9.0f},
            {"hr-good", "hr-set-good", 5.0f, 180.f, "Compatible", 5.5f, 9.0f},
        };
        const auto best = CoachHabits::pickFreshSimilarMap(current, candidates, {}, {}, hr, 0);
        TEST_ASSERT(best.has_value(), "Hard Rock filtering retains a compatible CS candidate");
        if(best) TEST_ASSERT_EQ(best->md5, std::string("hr-good"), "Hard Rock rejects the CS mismatch");
        TEST_ASSERT(!CoachHabits::pickFreshSimilarMap(current, {candidates.front()}, {}, {}, hr, 0).has_value(),
                    "a pool containing only a Hard Rock CS mismatch returns no map");
    }

    TEST_SECTION("Fresh similar map Double Time stats and filtering");
    {
        const CoachHabits::CoachModContext dt{false, false, 1.5f};
        TEST_ASSERT(std::abs(CoachHabits::effectiveAR(9.0f, dt) - 10.333333f) < 0.001f,
                    "AR nine converts to about 10.33 under Double Time");
        TEST_ASSERT(std::abs(CoachHabits::effectiveBPM(180.0f, dt) - 270.0f) < 0.0001f,
                    "Double Time scales BPM by 1.5");

        const CoachHabits::CoachMapCandidate current{"dt-current", "dt-current-set", 5.0f, 180.f, "DT current",
                                                       5.0f, 9.0f};
        const std::vector<CoachHabits::CoachMapCandidate> candidates{
            {"dt-bad-ar", "dt-set-bad", 5.0f, 180.f, "AR mismatch", 5.0f, 5.0f},
            {"dt-good", "dt-set-good", 5.0f, 180.f, "Compatible", 5.0f, 9.0f},
        };
        const auto best = CoachHabits::pickFreshSimilarMap(current, candidates, {}, {}, dt, 0);
        TEST_ASSERT(best.has_value(), "Double Time filtering retains a compatible AR candidate");
        if(best) TEST_ASSERT_EQ(best->md5, std::string("dt-good"), "Double Time rejects the AR mismatch");
        TEST_ASSERT(!CoachHabits::pickFreshSimilarMap(current, {candidates.front()}, {}, {}, dt, 0).has_value(),
                    "a pool containing only a Double Time AR mismatch returns no map");
    }

    TEST_SECTION("Fresh similar map Double Time Hard Rock combined ranking");
    {
        const CoachHabits::CoachModContext dtHR{true, false, 1.5f};
        TEST_ASSERT(std::abs(CoachHabits::effectiveCS(5.0f, dtHR) - 6.5f) < 0.0001f,
                    "combined mods retain Hard Rock CS scaling");
        TEST_ASSERT(std::abs(CoachHabits::effectiveAR(7.0f, dtHR) - 10.866667f) < 0.001f,
                    "combined Hard Rock and Double Time adjust AR through milliseconds");
        TEST_ASSERT(std::abs(CoachHabits::effectiveBPM(180.0f, dtHR) - 270.0f) < 0.0001f,
                    "combined mods scale BPM by the active speed");

        const CoachHabits::CoachMapCandidate current{"dthr-current", "dthr-current-set", 5.0f, 180.f,
                                                       "DTHR current", 5.0f, 7.0f};
        const std::vector<CoachHabits::CoachMapCandidate> candidates{
            {"dthr-bad-cs", "dthr-set-bad-cs", 5.0f, 180.f, "CS mismatch", 1.0f, 7.0f},
            {"dthr-bad-ar", "dthr-set-bad-ar", 5.0f, 180.f, "AR mismatch", 5.0f, 5.0f},
            {"dthr-bad-bpm", "dthr-set-bad-bpm", 5.0f, 100.f, "BPM mismatch", 5.0f, 7.0f},
            {"dthr-worse", "dthr-set-worse", 5.0f, 180.f, "Less similar stats", 5.8f, 8.0f},
            {"dthr-best", "dthr-set-best", 5.0f, 180.f, "Closest stats", 5.0f, 7.0f},
        };
        const auto best = CoachHabits::pickFreshSimilarMap(current, candidates, {}, {}, dtHR, 0);
        TEST_ASSERT(best.has_value(), "combined filtering leaves compatible DTHR candidates");
        if(best) TEST_ASSERT_EQ(best->md5, std::string("dthr-best"),
                                "combined CS, AR, and BPM distance ranks the closest candidate first");
    }

    TEST_SECTION("Lazer mod select speed ring");
    {
        namespace M = Lazer::ModSelectMath;
        constexpr f32 TURN_HALF = std::numbers::pi_v<f32>;
        bool roundTrip = true;
        for(int i = 50; i <= 250; ++i) {
            const f32 speed = (f32)i / 100.f;
            roundTrip &= std::abs(M::angleToSpeed(M::speedToAngle(speed)) - speed) < .0005f;
        }
        TEST_ASSERT(roundTrip, "every ring speed survives speed -> angle -> speed");
        TEST_ASSERT_NEAR(M::speedToAngle(2.5f) - M::speedToAngle(.5f), 1.5f * TURN_HALF, .0001f, "the ring spans 270 degrees");
        TEST_ASSERT_NEAR(M::speedToAngle(1.5f), 0.f, .0001f, "the middle speed is at the top");
        TEST_ASSERT_EQ(M::speedToAngle(.05f), M::speedToAngle(.5f), "a slower speed pins the knob at the start");
        TEST_ASSERT_EQ(M::speedToAngle(3.f), M::speedToAngle(2.5f), "a faster speed pins the knob at the end");
        TEST_ASSERT_NEAR(M::angleToSpeed(.9f * TURN_HALF), 2.5f, .0001f, "pressing right of the gap gives the fastest");
        TEST_ASSERT_NEAR(M::angleToSpeed(-.9f * TURN_HALF), .5f, .0001f, "pressing left of the gap gives the slowest");

        // drag once around, from near the end through the gap
        f32 speed = M::angleToSpeed(.7f * TURN_HALF);
        bool stayed = true;
        for(const f32 angle : {.8f, .99f, -.99f, -.7f, -.3f}) {
            speed = M::angleToSpeed(angle * TURN_HALF, speed);
            stayed &= std::abs(speed - 2.5f) < .0001f;
        }
        TEST_ASSERT(stayed, "dragging clockwise past the end does not jump to the start");
        speed = M::angleToSpeed(-.7f * TURN_HALF);
        stayed = true;
        for(const f32 angle : {-.99f, .99f, .7f}) {
            speed = M::angleToSpeed(angle * TURN_HALF, speed);
            stayed &= std::abs(speed - .5f) < .0001f;
        }
        TEST_ASSERT(stayed, "dragging anticlockwise past the start does not jump to the end");
        TEST_ASSERT_NEAR(M::angleToSpeed(0.f, speed), 1.5f, .0001f, "the drag follows again on the ring");

        const std::array<f32, 3> presets{.9f, 1.2f, 1.33f};
        TEST_ASSERT_EQ(M::snapSpeed(1.209f, presets), 1.2f, "a close preset is caught");
        TEST_ASSERT_EQ(M::snapSpeed(1.322f, presets), 1.33f, "a preset off the 0.05 grid is caught");
        TEST_ASSERT_NEAR(M::snapSpeed(1.2149f, presets), 1.21f, .0001f, "further away rounds to 0.01");
        TEST_ASSERT_NEAR(M::snapSpeed(1.0004f, {}), 1.f, .0001f, "no presets rounds to 0.01");

        const Color calm = M::speedColour(1.f), green = M::speedColour(1.15f), yellow = M::speedColour(1.25f),
                    red = M::speedColour(1.6f), purple = M::speedColour(2.5f);
        TEST_ASSERT(calm.b > calm.r && calm.b > calm.g, "1.0x is blue");
        TEST_ASSERT(green.g > green.r && green.g > green.b, "a little faster is green");
        TEST_ASSERT(yellow.r > yellow.b && yellow.g > yellow.b, "then yellow");
        TEST_ASSERT(red.r > red.g && red.r > red.b, "then red");
        TEST_ASSERT(purple.b > purple.g && purple.r > purple.g, "the fastest is purple");
        TEST_ASSERT(M::speedColour(.05f) == M::speedColour(.5f) && M::speedColour(3.f) == purple,
                    "colours stop at the ends of the ring");

        TEST_ASSERT_NEAR(M::dragValue(5.f, 20.f, false), 6.f, .0001f, "20 design pixels up add 1");
        TEST_ASSERT_NEAR(M::dragValue(5.f, -3.f, false), 4.9f, .0001f, "steps of 0.1");
        TEST_ASSERT_NEAR(M::dragValue(5.f, .3f, true), 5.02f, .0001f, "fine steps of 0.01");
        TEST_ASSERT_EQ(M::dragValue(5.f, 10000.f, false), 12.5f, "stops at 12.5");
        TEST_ASSERT_EQ(M::dragValue(5.f, -10000.f, true), 0.f, "stops at 0");

        const M::Wave start = M::beatWave(0.f), middle = M::beatWave(.5f), end = M::beatWave(1.f);
        TEST_ASSERT(start.scale == 1.f && std::abs(start.opacity - .55f) < .0001f, "the wave starts on the ring");
        TEST_ASSERT(std::abs(end.scale - 1.11f) < .0001f && end.opacity == 0.f, "and fades out 11% further");
        TEST_ASSERT(middle.scale > 1.055f && middle.opacity < .275f, "moving fastest right after the beat");
    }

    TEST_SECTION("Lazer mod select layout");
    {
        namespace M = Lazer::ModSelectMath;
        const std::array<vec2, 6> screens{vec2{1280, 720},  vec2{1024, 768},  vec2{2560, 1080},
                                          vec2{1366, 768}, vec2{1920, 1080}, vec2{1280, 1024}};
        // x of a slanted edge, moved to height 0
        const auto slant = [](f32 x, const McRect &r) { return x + M::SHEAR * (r.getY() + r.getHeight() * .5f); };

        bool onScreen = true, apart = true, inSlab = true, aboveFooter = true, chipsFit = true, chipsCentred = true;
        for(const vec2 screen : screens) {
            for(const f32 uiScale : {.75f, 1.f, 1.5f}) {
                const M::Layout l = M::computeLayout(screen.x, screen.y, uiScale, false);
                const auto inside = [&](const McRect &r) {
                    // the corners of a sheared box stick out
                    const f32 lean = M::SHEAR * r.getHeight() * .5f;
                    return r.getX() - lean >= 0.f && r.getMaxX() + lean <= screen.x + .5f &&
                           r.getY() >= M::TOOLBAR_HEIGHT && r.getMaxY() <= screen.y + .5f;
                };
                onScreen &= inside(l.slab) && inside(l.plus) && inside(l.back) && inside(l.reset) &&
                            inside(l.experimental) && inside(l.done) && l.title.x >= 0.f &&
                            l.title.y >= M::TOOLBAR_HEIGHT;
                for(const McRect &stat : l.stats) onScreen &= inside(stat);
                for(size_t row = 0; row < M::ROWS; ++row) {
                    for(size_t i = 0; i < (row == 0 ? 3u : 5u); ++i) {
                        const McRect cell = M::modCell(l, row, i);
                        onScreen &= inside(cell) && cell.getMaxX() < l.rows[row].getMaxX() &&
                                    cell.getMaxY() <= l.rows[row].getMaxY();
                    }
                }

                const f32 slabLeft = slant(l.slab.getX(), l.slab);
                for(const McRect &row : l.rows) apart &= slant(row.getMaxX(), row) < slabLeft;
                apart &= slant(l.statRow.getMaxX(), l.statRow) < slabLeft;
                apart &= slant(l.stats.back().getMaxX(), l.stats.back()) < slabLeft;
                apart &= l.back.getMaxX() < l.reset.getX() && l.reset.getMaxX() < l.experimental.getX() &&
                         l.experimental.getMaxX() < l.done.getX();
                aboveFooter &= l.slab.getMaxY() < l.back.getY() && l.statRow.getMaxY() < l.back.getY();

                const f32 reach = l.ringRadius + l.knobRadius;
                // the bottom is open: the arc ends 45 degrees from it
                const f32 foot = l.ringRadius * .7072f + l.knobRadius;
                const f32 lean = M::SHEAR * l.slab.getHeight() * .5f;
                inSlab &= l.ringCenter.y - reach >= l.slab.getY() &&
                          l.ringCenter.y + foot < l.plus.getY() &&
                          l.ringCenter.x - reach > l.slab.getX() - lean &&
                          l.ringCenter.x + reach < l.slab.getMaxX() + lean && l.plus.getMaxY() < l.slab.getMaxY() &&
                          slant(l.plus.getMaxX(), l.plus) < slant(l.slab.getMaxX(), l.slab);
                // the pulse at its largest doesn't reach the chips
                inSlab &= l.ringCenter.y + (l.ringRadius * .7072f + l.ringStroke * .5f) * M::WAVE_SCALE < l.plus.getY();

                for(const size_t count : {size_t{0}, size_t{6}, size_t{12}}) {
                    const M::ChipLayout chips = M::layoutChips(l, count);
                    chipsFit &= chips.count == count;
                    if(count == 0) continue;
                    for(size_t i = 0; i < count; ++i) {
                        const McRect &chip = chips.chips[i];
                        chipsFit &= chip.getWidth() >= chips.textSize * 1.5f && chip.getMaxX() < l.plus.getX() &&
                                    inside(chip) && (i == 0 || chip.getX() > chips.chips[i - 1].getMaxX()) &&
                                    slant(chip.getX(), chip) > slabLeft;
                    }
                    const f32 middle = (chips.chips[0].getX() + chips.chips[count - 1].getMaxX()) * .5f;
                    chipsCentred &= std::abs(middle - l.ringCenter.x) < .5f;
                }
            }
        }
        TEST_ASSERT(onScreen, "nothing runs off screen or under the toolbar, and mods stay in their rows");
        TEST_ASSERT(apart, "the left column never reaches the slab, nor footer buttons each other");
        TEST_ASSERT(inSlab, "ring and + stay inside the slab, the ring above the chips");
        TEST_ASSERT(aboveFooter, "the block stays above the footer");
        TEST_ASSERT(chipsFit, "0, 6 and 12 chips fit between the slab edge and + without overlap");
        TEST_ASSERT(chipsCentred, "chips are centred on the ring axis");

        // positions of the approved design (which has a lower toolbar)
        const M::Layout l = M::computeLayout(1280.f, 720.f, 1.f, false);
        TEST_ASSERT_NEAR(l.unit, 1.f, .02f, "mock scale at 1280x720");
        TEST_ASSERT_NEAR(l.ringCenter.x, 940.f, 8.f, "ring x as in the mock");
        TEST_ASSERT_NEAR(l.ringCenter.y, 348.f, 12.f, "ring y as in the mock");
        TEST_ASSERT_NEAR(l.ringRadius, 180.f, 4.f, "ring radius as in the mock");
        TEST_ASSERT_NEAR(l.rows[1].getY(), 244.f, 12.f, "second row as in the mock");
        TEST_ASSERT_NEAR(l.stats[0].getX(), 44.f, 2.f, "stat boxes as in the mock");
        TEST_ASSERT_NEAR(l.plus.getY(), 526.f, 12.f, "chips as in the mock");
        TEST_ASSERT_NEAR(l.back.getX(), 18.f, 1.f, "Back as in the mock");
        TEST_ASSERT_NEAR(l.done.getMaxX(), 1262.f, 1.f, "Done as in the mock");

        const M::Layout grid = M::computeLayout(1280.f, 720.f, 1.f, true);
        TEST_ASSERT(grid.slab.getWidth() == 0.f && grid.stats[0].getWidth() == 0.f &&
                        M::layoutChips(grid, 6).count == 0 && grid.rows[0].getWidth() > 0.f,
                    "grid only rooms have rows but no stats, slab or chips");
    }

    TEST_SECTION("Speed presets");
    {
        using namespace SpeedPresets;

        // round-trip: unsorted + near-duplicate input normalizes to sorted, deduped form
        TEST_ASSERT_EQ(serializePresets({1.4f, 0.6f, 1.2f, 1.202f, 1.25f}), std::string("0.6 1.2 1.25 1.4"),
                       "serialize sorts, dedupes within MATCH_EPS and formats presets");
        const auto roundTrip = parsePresets("0.6 1.2 1.25 1.4");
        TEST_ASSERT(roundTrip.size() == 4 && roundTrip[0] == 0.6f && roundTrip[1] == 1.2f &&
                        roundTrip[2] == 1.25f && roundTrip[3] == 1.4f,
                    "parsePresets returns the serialized presets sorted");

        // malformed inputs rejected
        TEST_ASSERT(parsePresets("").empty(), "empty string parses to no presets");
        TEST_ASSERT(parsePresets("abc").empty(), "non-numeric token rejected");
        TEST_ASSERT(parsePresets("1.2x").empty(), "suffixed token rejected");
        TEST_ASSERT(parsePresets("3.0").empty(), "above MAX_SPEED rejected");
        TEST_ASSERT(parsePresets("0").empty(), "zero rejected");
        TEST_ASSERT(parsePresets("-1").empty(), "negative rejected");
        TEST_ASSERT(parsePresets("nan").empty(), "nan rejected");
        const auto mixed = parsePresets("abc 1.2 3.0 0.6x 0.75 -1");
        TEST_ASSERT(mixed.size() == 2 && mixed[0] == 0.75f && mixed[1] == 1.2f,
                    "mixed valid and invalid tokens keep only valid sorted presets");

        // addPreset: sorted insert, dedupe, range, cap
        std::vector<float> presets;
        TEST_ASSERT(addPreset(presets, 1.4f), "addPreset inserts");
        TEST_ASSERT(addPreset(presets, 0.6f), "addPreset inserts out-of-order");
        TEST_ASSERT(presets.size() == 2 && presets[0] == 0.6f && presets[1] == 1.4f, "addPreset keeps sorted");
        TEST_ASSERT(!addPreset(presets, 1.404f), "addPreset rejects duplicate within MATCH_EPS");
        TEST_ASSERT(!addPreset(presets, 0.0f) && !addPreset(presets, -1.0f) && !addPreset(presets, 3.0f) &&
                        !addPreset(presets, std::numeric_limits<float>::quiet_NaN()),
                    "addPreset rejects out-of-range and NaN");
        std::vector<float> full;
        for(int i = 0; i < 12; ++i) TEST_ASSERT(addPreset(full, 0.1f + 0.1f * i), "addPreset fills to cap");
        TEST_ASSERT(!addPreset(full, 1.9f), "addPreset enforces MAX_PRESETS cap");

        // removePreset
        TEST_ASSERT(removePreset(presets, 1.4f), "removePreset removes present preset");
        TEST_ASSERT(!removePreset(presets, 1.4f), "removePreset returns false when absent");
        std::vector<float> near{1.2f};
        TEST_ASSERT(removePreset(near, 1.204f), "removePreset removes near-duplicate within MATCH_EPS");

        // formatting
        TEST_ASSERT_EQ(formatPreset(1.2f), std::string("1.2x"), "formatPreset formats 1.2");
        TEST_ASSERT_EQ(formatPreset(1.25f), std::string("1.25x"), "formatPreset formats 1.25");
        TEST_ASSERT_EQ(formatPreset(0.6f), std::string("0.6x"), "formatPreset formats 0.6");
        TEST_ASSERT_EQ(formatPreset(1.0f), std::string("1x"), "formatPreset formats 1.0");
        TEST_ASSERT_EQ(formatPreset(1.05f), std::string("1.05x"), "formatPreset formats 1.05");

        // active / override mapping
        TEST_ASSERT(isActive(1.2f, 1.204f), "isActive matches within MATCH_EPS");
        TEST_ASSERT(!isActive(1.2f, 1.3f), "isActive rejects different speed");
        TEST_ASSERT(isActive(1.0f, -1.0f), "default override matches 1.0 preset");
        TEST_ASSERT_EQ(speedOverrideForPreset(1.0f), -1.0f, "1.0 preset maps to default override");
        TEST_ASSERT_EQ(speedOverrideForPreset(1.4f), 1.4f, "non-1 preset maps to itself");
    }

    TEST_SECTION("Replay loaded for a submitted score");
    {
        // the replay is saved before the server gives the score its id
        FinishedScore score{};
        score.server = "coach-features-test";
        score.player_id = 1;
        score.unix_timestamp = 1700000000;
        score.playerName = "test";
        score.replay = {{.cur_music_pos = 0, .milliseconds_since_last_frame = 0, .x = 1.f, .y = 1.f, .key_flags = 0},
                        {.cur_music_pos = 16, .milliseconds_since_last_frame = 16, .x = 2.f, .y = 2.f, .key_flags = 0}};
        const auto folder = std::filesystem::path{Mc::Paths::replays()} / score.server;
        std::filesystem::create_directories(folder);
        TEST_ASSERT(Replay::save_osr(score, {}), "the replay is saved");

        score.bancho_score_id = 620;
        const FinishedScore listed = score;
        score.replay.clear();
        TEST_ASSERT(Replay::load_from_disk(score, false), "the replay is loaded");
        TEST_ASSERT_EQ(score.bancho_score_id, listed.bancho_score_id, "loading the replay keeps the online id");
        TEST_ASSERT(score == listed, "the score still equals the listed one");
        std::filesystem::remove_all(folder);
    }

    TEST_SECTION("Skin by mod");
    {
        using namespace SkinByMod;
        const float nan = std::numeric_limits<float>::quiet_NaN();
        const float inf = std::numeric_limits<float>::infinity();

        TEST_ASSERT(isSpeedUp(1.5f) && isSpeedUp(1.2f) && isSpeedUp(1.05f), "isSpeedUp above 1x");
        TEST_ASSERT(!isSpeedUp(1.0f) && !isSpeedUp(1.0005f) && !isSpeedUp(0.75f) && !isSpeedUp(-1.0f) &&
                        !isSpeedUp(0.0f) && !isSpeedUp(nan) && !isSpeedUp(inf),
                    "isSpeedUp rejects 1x, below, non-finite");
        TEST_ASSERT(isSpeedDown(0.75f) && isSpeedDown(0.95f), "isSpeedDown below 1x");
        TEST_ASSERT(!isSpeedDown(1.0f) && !isSpeedDown(1.5f) && !isSpeedDown(0.0f) && !isSpeedDown(-1.0f) &&
                        !isSpeedDown(nan),
                    "isSpeedDown rejects 1x, above, non-positive, NaN");

        auto dtOnlyRules = [] {
            Rules rules;
            rules.enabled = true;
            rules.skins[static_cast<size_t>(Slot::DT)] = "Skin2";
            return rules;
        };
        auto check = [this](const Rules &rules, const ActiveMods &mods, std::string_view expectedSkin,
                            std::optional<Slot> expectedSlot, const char *msg) {
            const auto resolved = resolveEffectiveSkin(rules, mods, "Skin1");
            TEST_ASSERT_EQ(resolved.skin, std::string{expectedSkin}, msg);
            TEST_ASSERT(resolved.matchedSlot == expectedSlot, msg);
        };

        // user's exact scenario: anything else = Skin1, DT in the mix = Skin2
        const Rules dtRules = dtOnlyRules();
        check(dtRules, ActiveMods{}, "Skin1", std::nullopt, "nomod uses base skin");
        check(dtRules, ActiveMods{1.0f, false, false, false, true}, "Skin1", std::nullopt, "HD alone uses base skin");
        check(dtRules, ActiveMods{1.0f, false, false, true, false}, "Skin1", std::nullopt, "HR alone uses base skin");
        check(dtRules, ActiveMods{1.0f, false, false, true, true}, "Skin1", std::nullopt, "HD+HR uses base skin");
        check(dtRules, ActiveMods{1.5f}, "Skin2", Slot::DT, "DT uses DT skin");
        check(dtRules, ActiveMods{1.5f, false, false, false, true}, "Skin2", Slot::DT, "HDDT uses DT skin");
        check(dtRules, ActiveMods{1.5f, false, false, true, false}, "Skin2", Slot::DT, "DTHR uses DT skin");
        check(dtRules, ActiveMods{1.25f}, "Skin2", Slot::DT, "custom speed > 1x uses DT skin");

        Rules disabled = dtRules;
        disabled.enabled = false;
        check(disabled, ActiveMods{1.5f}, "Skin1", std::nullopt, "disabled toggle ignores DT");

        Rules emptyDt = dtRules;
        emptyDt.skins[static_cast<size_t>(Slot::DT)] = "";
        check(emptyDt, ActiveMods{1.5f}, "Skin1", std::nullopt, "empty DT skin falls back to base");

        // priority: DT > HT > FL > EZ > HR > HD
        Rules priority;
        priority.enabled = true;
        priority.skins[static_cast<size_t>(Slot::DT)] = "SkinDT";
        priority.skins[static_cast<size_t>(Slot::HR)] = "SkinHR";
        priority.skins[static_cast<size_t>(Slot::HD)] = "SkinHD";
        priority.skins[static_cast<size_t>(Slot::HT)] = "SkinHT";
        check(priority, ActiveMods{1.5f, false, false, true, false}, "SkinDT", Slot::DT, "DT beats HR");
        check(priority, ActiveMods{1.0f, false, false, true, true}, "SkinHR", Slot::HR, "HR beats HD");
        check(priority, ActiveMods{1.0f, false, false, false, true}, "SkinHD", Slot::HD, "only HD uses HD skin");
        priority.skins[static_cast<size_t>(Slot::EZ)] = "SkinEZ";
        check(priority, ActiveMods{0.75f, false, true, false, false}, "SkinHT", Slot::HT, "HT beats EZ");

        // missing/deleted skin fallback
        Rules missing;
        missing.enabled = true;
        missing.skins[static_cast<size_t>(Slot::DT)] = "MissingSkin";
        missing.skins[static_cast<size_t>(Slot::HR)] = "SkinHR";
        const auto fallthrough = resolveAvailableSkin(missing, ActiveMods{1.5f, false, false, true, false}, "Skin1",
                                                      [](std::string_view name) { return name != "MissingSkin"; });
        TEST_ASSERT_EQ(fallthrough.skin, std::string("SkinHR"), "missing DT skin falls through to HR");
        TEST_ASSERT(fallthrough.matchedSlot == Slot::HR, "missing DT skin matches HR slot");
        const auto baseFallback = resolveAvailableSkin(missing, ActiveMods{1.5f}, "Skin1",
                                                      [](std::string_view name) { return name != "MissingSkin"; });
        TEST_ASSERT_EQ(baseFallback.skin, std::string("Skin1"), "missing only DT skin falls back to base");
        TEST_ASSERT(!baseFallback.matchedSlot.has_value(), "missing only DT skin has no matched slot");
    }

    TEST_SECTION("Lazer dashboard and chat layering");
    {
        using namespace Lazer::ChatLayering;

        // Opening dashboard alone keeps chat closed and draws dashboard first without chat drawer
        const auto dashOnly = toggleDashboard(State{});
        TEST_ASSERT(dashOnly.state.dashboardOpen && !dashOnly.state.chatOpen,
                    "opening dashboard alone does not force chat open");
        TEST_ASSERT(dashOnly.focus == FocusTarget::DashboardSearch, "opening dashboard focuses search");
        TEST_ASSERT(shouldDrawDashboardBeforeChat(dashOnly.state, false), "dashboard draws in base layer");
        TEST_ASSERT(!shouldDrawChatDrawer(dashOnly.state, false), "chat drawer stays hidden when only dashboard open");

        // Opening chat while dashboard is open spawns chat ON TOP of dashboard
        const auto chatOverDash = toggleChat(dashOnly.state);
        TEST_ASSERT(chatOverDash.state.dashboardOpen && chatOverDash.state.chatOpen,
                    "opening chat keeps dashboard open underneath");
        TEST_ASSERT(chatOverDash.focus == FocusTarget::ChatInput, "opening chat focuses chat input");
        TEST_ASSERT(shouldDrawDashboardBeforeChat(chatOverDash.state, false),
                    "dashboard draws before chat drawer so chat renders on top");
        TEST_ASSERT(!shouldDrawDashboardAfterChat(chatOverDash.state, false),
                    "dashboard never draws after chat drawer outside room");
        TEST_ASSERT(shouldDrawChatDrawer(chatOverDash.state, false), "chat drawer renders on top of dashboard");
        TEST_ASSERT(chatDrawerCapturesMouse(chatOverDash.state, false, true),
                    "chat drawer captures mouse inside its bounds over dashboard");
        TEST_ASSERT(!chatDrawerCapturesMouse(chatOverDash.state, false, false),
                    "dashboard remains interactive above chat drawer");

        // Escape closes chat (top layer) first, leaving dashboard open; second Escape closes dashboard
        const auto esc1 = handleEscape(chatOverDash.state, false);
        TEST_ASSERT(!esc1.state.chatOpen && esc1.state.dashboardOpen, "first Escape closes chat before dashboard");
        TEST_ASSERT(esc1.focus == FocusTarget::DashboardSearch, "closing chat returns focus to dashboard search");
        const auto esc2 = handleEscape(esc1.state, false);
        TEST_ASSERT(!esc2.state.chatOpen && !esc2.state.dashboardOpen, "second Escape closes dashboard");

        // Opening dashboard while chat is open keeps chat on top
        const auto chatOnly = toggleChat(State{});
        const auto dashUnderChat = toggleDashboard(chatOnly.state);
        TEST_ASSERT(dashUnderChat.state.chatOpen && dashUnderChat.state.dashboardOpen,
                    "opening dashboard while chat is open keeps both open");
        TEST_ASSERT(shouldDrawDashboardBeforeChat(dashUnderChat.state, false) &&
                        shouldDrawChatDrawer(dashUnderChat.state, false),
                    "chat stays on top when dashboard opens while chat is already open");

        // Opening a DM from dashboard spawns chat on top with input focus
        const auto dmFromDash = openChannel(dashOnly.state, false);
        TEST_ASSERT(dmFromDash.state.chatOpen && dmFromDash.state.dashboardOpen,
                    "starting a DM from dashboard opens chat on top of dashboard");
        TEST_ASSERT(dmFromDash.focus == FocusTarget::ChatInput, "starting a DM focuses chat input");
    }

    TEST_SECTION("Lazer main menu stays on chosen menu when idle");
    {
        using State = LazerButtonSystem::State;
        const std::array<State, 4> openStates{State::TopLevel, State::Play, State::Multi, State::Edit};
        for(const State chosen : openStates) {
            LazerButtonSystem buttons;
            buttons.setState(chosen);
            for(int i = 0; i < 60; ++i) {
                CBaseUIEventCtx ctx;
                buttons.update(ctx, 0.5f, vec2(400.f, 360.f), 110.f);
            }
            TEST_ASSERT(buttons.getState() == chosen, "leaving Lazer main menu idle does not revert to initial screen");
        }
    }

    TEST_SECTION("Spectator buffer policy");
    {
        using namespace Spectating::BufferPolicy;

        TEST_ASSERT_EQ(effective_buffer_map_ms(2500, 1.0), 2500, "NoMod preserves 2500ms real-time buffer");
        TEST_ASSERT_EQ(effective_buffer_map_ms(2500, 1.5), 3750, "DT scales 2500ms real-time buffer to 3750 map-ms");
        TEST_ASSERT_EQ(effective_buffer_map_ms(2500, 0.75), 1875, "HT scales 2500ms real-time buffer to 1875 map-ms");
        TEST_ASSERT_EQ(effective_buffer_map_ms(400, 1.5), 2250,
                       "low spec_buffer still floors to 1500ms real time scaled by DT");
        TEST_ASSERT_EQ(effective_buffer_map_ms(2500, -1.0), 2500, "invalid speed falls back to 1.0x");
        TEST_ASSERT_EQ(catchup_limit_map_ms(2500, 1.5), 7500, "DT catchup limit scales with speed");
        TEST_ASSERT(kBroadcastIntervalSec <= 0.5 && kHttpPollIntervalSec <= 0.5,
                    "spectator broadcast and HTTP poll intervals stay <= 0.5s");

        TEST_ASSERT(is_playing_bancho_action(2) && is_playing_bancho_action(5) && is_playing_bancho_action(8) &&
                        is_playing_bancho_action(10) && is_playing_bancho_action(12),
                    "playing, multiplayer, testing, paused, and multiplaying keep gameplay active");
        TEST_ASSERT(!is_playing_bancho_action(0) && !is_playing_bancho_action(1) && !is_playing_bancho_action(6),
                    "idle, afk, and watching are not active play actions");
        TEST_ASSERT(should_stay_in_gameplay(true, true, false, true, false, false, true),
                    "recent live frames keep gameplay open while USER_STATS catches up");
        TEST_ASSERT(!should_stay_in_gameplay(true, true, false, true, true, true, true),
                    "explicit SONG_SELECT or WATCHING_OTHER leaves gameplay once drained");
        TEST_ASSERT(!should_stay_in_gameplay(true, true, false, false, true, false, false),
                    "lobby waits for actual frames before entering gameplay");
        TEST_ASSERT(should_stay_in_gameplay(true, true, true, false, false, false, false),
                    "queued live frames enter gameplay immediately");

        const float nanVal = std::numeric_limits<float>::quiet_NaN();
        const float infVal = std::numeric_limits<float>::infinity();
        TEST_ASSERT(are_spectate_mod_values_finite(1.1f, 9.5f, 0.f, 3.8f, 0.f, 5.f, 8.5f, 0.75f, 1.5f, 0.5f, 0.5f,
                                                   1.f, 7.f, 25.f, 1.f, 1.f, 0.f, 20.f),
                    "custom 1.1x speed and AR/CS/OD/HP overrides pass finite validation");
        TEST_ASSERT(!are_spectate_mod_values_finite(nanVal, -1.f, 0.f, -1.f, 0.f, -1.f, -1.f, 0.75f, 1.5f, 0.5f, 0.5f,
                                                    1.f, 7.f, 25.f, 1.f, 1.f, 0.f, 20.f),
                    "NaN speed is rejected");
        TEST_ASSERT(!are_spectate_mod_values_finite(1.1f, infVal, 0.f, -1.f, 0.f, -1.f, -1.f, 0.75f, 1.5f, 0.5f, 0.5f,
                                                    1.f, 7.f, 25.f, 1.f, 1.f, 0.f, 20.f),
                    "infinite AR override is rejected");
        TEST_ASSERT(!are_spectate_mod_values_finite(0.01f, -1.f, 0.f, -1.f, 0.f, -1.f, -1.f, 0.75f, 1.5f, 0.5f, 0.5f,
                                                    1.f, 7.f, 25.f, 1.f, 1.f, 0.f, 20.f),
                    "unplayable speed below 0.05x is rejected");
        TEST_ASSERT_EQ(effective_buffer_map_ms(2500, 1.1), 2750, "1.1x custom speed scales buffer to 2750 map-ms");
    }

    TEST_SECTION("resting on a menu button plays its hover sound once");
    {
        // one frame in UI::update() order: the tick pass, then the input pass unless the toolbar took the mouse
        Lazer::SkippedInput gate;
        bool hovered = false;
        int sounds = 0, ownSteps = 0;
        const auto frame = [&](bool toolbarHasMouse) {
            if(gate.wasSkipped()) {
                ++ownSteps;
                hovered = false;
            }
            if(toolbarHasMouse) return;
            gate.onInput();
            if(!hovered) ++sounds;
            hovered = true;
        };
        for(int i = 0; i < 60; ++i) frame(false);
        TEST_ASSERT_EQ(sounds, 1, "60 frames resting on a button play one sound");
        TEST_ASSERT_EQ(ownSteps, 0, "the menu is not stepped twice per frame");
        for(int i = 0; i < 60; ++i) frame(true);
        TEST_ASSERT_EQ(ownSteps, 59, "the menu keeps animating while the toolbar holds the mouse");
        for(int i = 0; i < 60; ++i) frame(false);
        TEST_ASSERT_EQ(sounds, 2, "coming back to the button plays it once more");
    }

    TEST_SECTION("F9 Dashboard activity formatting");
    {
        using namespace Lazer::DashboardActivity;

        const auto playing = format(2, false, "\nPastel*Palettes - Harumodoki [Insane]");
        TEST_ASSERT_EQ(playing.verb, std::string("Playing"), "Action::PLAYING maps to Playing");
        TEST_ASSERT_EQ(playing.detail, std::string("Pastel*Palettes - Harumodoki [Insane]"),
                       "leading newline from RichPresence is stripped");
        TEST_ASSERT(playing.tone == Tone::Playing, "playing uses Playing tone");

        const auto spectating = format(6, false, "\nSpectating porra1 - Numakura Manami - Justability [Shooting Star]");
        TEST_ASSERT_EQ(spectating.verb, std::string("Spectating"), "Spectating prefix switches verb to Spectating");
        TEST_ASSERT_EQ(spectating.detail, std::string("porra1 - Numakura Manami - Justability [Shooting Star]"),
                       "spectating keeps both player name and beatmap");
        TEST_ASSERT(spectating.tone == Tone::Watching, "spectating uses Watching tone");

        const auto listening = format(1, false, "\nListening to Nagarekawa Girls - Nagarekawa Girls Song");
        TEST_ASSERT_EQ(listening.verb, std::string("Listening"), "Main Menu music switches AFK to Listening");
        TEST_ASSERT_EQ(listening.detail, std::string("Nagarekawa Girls - Nagarekawa Girls Song"),
                       "Listening preserves song artist and title");
        TEST_ASSERT(listening.tone == Tone::Listening, "listening uses Listening tone");

        const auto songSelect = format(0, false, "\nPicking a map - Feint - Stray");
        TEST_ASSERT_EQ(songSelect.verb, std::string("Song Select"), "Song Select with track shows Song Select verb");
        TEST_ASSERT_EQ(songSelect.detail, std::string("Feint - Stray"), "Song Select preserves hovered song");

        const auto lobby = format(5, false, "\nIn lobby: Sala dos Cria");
        TEST_ASSERT_EQ(lobby.verb, std::string("In lobby"), "Multiplayer lobby uses In lobby verb");
        TEST_ASSERT_EQ(lobby.detail, std::string("Sala dos Cria"), "Multiplayer lobby preserves room name");

        const auto idle = format(0, false, "\nMain Menu");
        TEST_ASSERT_EQ(idle.verb, std::string("Idle"), "plain Main Menu collapses to Idle");
        TEST_ASSERT(idle.detail.empty(), "plain Main Menu has no redundant detail");

        const auto irc = format(2, true, "anything");
        TEST_ASSERT_EQ(irc.verb, std::string("IRC"), "IRC user overrides action");

        const auto paused = format(10, false, "\nPaused - xi - FREEDOM DiVE [FOUR DIMENSIONS]");
        TEST_ASSERT_EQ(paused.verb, std::string("Paused"), "Paused action keeps Paused verb");
        TEST_ASSERT_EQ(paused.detail, std::string("xi - FREEDOM DiVE [FOUR DIMENSIONS]"),
                       "Paused preserves beatmap name");
        TEST_ASSERT(paused.tone == Tone::Paused, "Paused uses Paused tone");

        const auto replay = format(6, false, "\nWatching mrekk's replay - Team Grimoire - C18H27NO3 [Extra]");
        TEST_ASSERT_EQ(replay.verb, std::string("Watching"), "Replay watching uses Watching verb");
        TEST_ASSERT_EQ(replay.detail, std::string("mrekk's replay - Team Grimoire - C18H27NO3 [Extra]"),
                       "Replay watching preserves player and beatmap");

        TEST_ASSERT(can_spectate_action(2, false) && can_spectate_action(12, false) && can_spectate_action(10, false),
                    "playing, multiplaying, and paused users can be spectated");
        TEST_ASSERT(!can_spectate_action(0, false) && !can_spectate_action(1, false) && !can_spectate_action(2, true),
                    "idle, afk, and IRC users cannot be spectated");
        TEST_ASSERT_EQ(bancho_country_code(31), std::string_view("BR"), "Bancho country ID 31 maps to BR");
        TEST_ASSERT_EQ(bancho_country_code(225), std::string_view("US"), "Bancho country ID 225 maps to US");
        TEST_ASSERT_EQ(bancho_country_code(111), std::string_view("JP"), "Bancho country ID 111 maps to JP");
        TEST_ASSERT(bancho_country_code(0).empty(), "Country ID 0 returns empty");
        TEST_ASSERT(bancho_country_code(246).empty(), "GeoIP bot/satellite pseudo-code A2 is hidden");
    }

    std::filesystem::remove_all(tempRoot);
}

}  // namespace Mc::Tests
