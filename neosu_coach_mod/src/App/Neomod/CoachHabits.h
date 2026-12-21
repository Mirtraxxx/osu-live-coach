#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

class DatabaseBeatmap;
namespace Replay {
struct Mods;
}

namespace CoachHabits {

struct CoachModContext {
    bool hardRock{false};
    bool easy{false};
    float speed{1.0f};
};

float effectiveCS(float baseCS, const CoachModContext &mods);
float effectiveAR(float baseAR, const CoachModContext &mods);
float effectiveBPM(float baseBPM, const CoachModContext &mods);

class SessionTracker {
   public:
    void onMapSelected(const std::string &md5);
    void onMidMapRetry(const std::string &md5);
    int onCompletedRun(const std::string &md5);

    [[nodiscard]] const std::string &currentMapMD5() const { return currentMapMD5_; }
    [[nodiscard]] int consecutiveRetries() const { return consecutiveRetries_; }
    [[nodiscard]] bool shouldShowRetryNudge() const { return consecutiveRetries_ >= 3; }
    [[nodiscard]] const std::vector<std::string> &recentMD5s() const { return recentMD5s_; }
    void rememberSuggestion(const std::string &md5);
    [[nodiscard]] const std::vector<std::string> &recentSuggestions() const { return recentSuggestedMD5s_; }

   private:
    void rememberMap(const std::string &md5);

    std::string currentMapMD5_;
    int consecutiveRetries_{0};
    int midMapRestartsInCurrentAttempt_{0};
    bool hasCompletedRunInCurrentStreak_{false};
    std::vector<std::string> recentMD5s_;
    std::vector<std::string> recentSuggestedMD5s_;
};

SessionTracker &getSessionTracker();
std::string coldRunsFilePath();

struct ColdRunRecord {
    std::string date;
    std::string md5;
    std::uint32_t mods{0};
    float acc{0.0f};
    int misses{0};
    float ur{0.0f};
    float meanErrorMs{0.0f};
    float timingSpreadMs{0.0f};
};

struct CompletedRun {
    std::int64_t unixTimestamp{0};
    std::string md5;
    std::uint32_t mods{0};
    float acc{0.0f};
    int misses{0};
    float ur{0.0f};
    float meanErrorMs{0.0f};
    float timingSpreadMs{0.0f};
};

struct CoachHabitStatus {
    bool isColdFirstRunToday{false};
    int consecutiveRetries{0};
    bool showRetryNudge{false};
    bool hasPreviousColdRun{false};
    float deltaAcc{0.0f};
    int deltaMisses{0};
    float deltaUR{0.0f};
    std::string previousDate;
};

std::string localDateFromUnixTimestamp(std::int64_t unixTimestamp);
std::optional<ColdRunRecord> parseColdRunLine(const std::string &line);
std::string serializeColdRunRecord(const ColdRunRecord &record);
std::vector<ColdRunRecord> loadColdRuns(const std::string &filePath);
CoachHabitStatus recordOrLookupColdRun(SessionTracker &tracker, const std::string &filePath,
                                       const CompletedRun &run);

enum class CoachMapStyle : std::uint8_t { AUTO = 0, JUMP, STREAM, TECH };

struct CoachPatternNote {
    float x{0.f};
    float y{0.f};
    int timeMS{0};
    int endTimeMS{0};
    bool isSlider{false};
    bool hasComplexCurve{false};
    int repeatCount{1};
};

struct CoachMapStyleProfile {
    bool valid{false};
    float streamRatio{0.f};
    float burstRatio{0.f};
    float jumpSpacing{0.f};  // 75th percentile in osu! pixels
    float sliderRatio{0.f};
    float techScore{0.f};
    CoachMapStyle primaryStyle{CoachMapStyle::JUMP};
};

struct CoachPickResult {
    DatabaseBeatmap *map{nullptr};
    CoachMapStyle matchedStyle{CoachMapStyle::JUMP};
    float stars{0.f};
    float effectiveBpm{0.f};
};

CoachMapStyleProfile analyzeMapPatternProfile(const std::vector<CoachPatternNote> &notes, float mostCommonBPM);
const char *mapStyleLabel(CoachMapStyle style);
inline CoachMapStyle &preferredSimilarStyleRef() {
    static CoachMapStyle style{CoachMapStyle::AUTO};
    return style;
}
inline CoachMapStyle getPreferredSimilarStyle() { return preferredSimilarStyleRef(); }
inline void setPreferredSimilarStyle(CoachMapStyle style) { preferredSimilarStyleRef() = style; }
CoachPickResult pickFreshSimilarMapWithStyle(DatabaseBeatmap *currentMap, const Replay::Mods &mods,
                                             SessionTracker &tracker, CoachMapStyle requestedStyle);

struct CoachMapCandidate {
    std::string md5;
    std::string setKey;
    float stars{0.0f};
    float bpm{0.0f};
    std::string title;
    float cs{0.0f};
    float ar{0.0f};
    std::uint32_t lengthMS{0};
    CoachMapStyleProfile styleProfile{};
};

std::optional<CoachMapCandidate> pickFreshSimilarMap(const CoachMapCandidate &current,
                                                    const std::vector<CoachMapCandidate> &pool,
                                                    const std::vector<std::string> &recentPlayedMD5s,
                                                    const std::vector<std::string> &recentSuggestedMD5s,
                                                    const CoachModContext &mods, CoachMapStyle requestedStyle,
                                                    std::uint64_t randomSeed);
std::optional<CoachMapCandidate> pickFreshSimilarMap(const CoachMapCandidate &current,
                                                    const std::vector<CoachMapCandidate> &pool,
                                                    const std::vector<std::string> &recentPlayedMD5s,
                                                    const std::vector<std::string> &recentSuggestedMD5s,
                                                    const CoachModContext &mods, std::uint64_t randomSeed);
std::optional<CoachMapCandidate> pickFreshSimilarMap(const CoachMapCandidate &current,
                                                    const std::vector<CoachMapCandidate> &pool,
                                                    const std::vector<std::string> &recentMD5s);
DatabaseBeatmap *pickFreshSimilarMap(DatabaseBeatmap *currentMap, const Replay::Mods &mods, SessionTracker &tracker);
DatabaseBeatmap *pickFreshSimilarMap(DatabaseBeatmap *currentMap,
                                     const std::vector<std::string> &recentMD5s);

}  // namespace CoachHabits
