#include "CoachHabits.h"

#include "Database.h"
#include "DatabaseBeatmap.h"
#include "Paths.h"
#include "Replay.h"
#include "SliderCurves.h"
#include <unordered_map>
#include "DiffCalc/StarPrecalc.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <limits>
#include <random>
#include <sstream>
#include <tuple>

namespace CoachHabits {
namespace {

bool isValidDate(const std::string &date) {
    if(date.size() != 10 || date[4] != '-' || date[7] != '-') return false;
    for(std::size_t i = 0; i < date.size(); ++i) {
        if(i == 4 || i == 7) continue;
        if(date[i] < '0' || date[i] > '9') return false;
    }
    const int year = std::stoi(date.substr(0, 4));
    const unsigned month = static_cast<unsigned>(std::stoi(date.substr(5, 2)));
    const unsigned day = static_cast<unsigned>(std::stoi(date.substr(8, 2)));
    return std::chrono::year_month_day{std::chrono::year{year}, std::chrono::month{month}, std::chrono::day{day}}.ok();
}

bool isFiniteRecord(const ColdRunRecord &record) {
    return std::isfinite(record.acc) && std::isfinite(record.ur) && std::isfinite(record.meanErrorMs) &&
           std::isfinite(record.timingSpreadMs);
}

std::vector<std::string> splitTabs(const std::string &line) {
    std::vector<std::string> fields;
    std::istringstream input(line);
    std::string field;
    while(std::getline(input, field, '\t')) fields.push_back(std::move(field));
    if(!line.empty() && line.back() == '\t') fields.emplace_back();
    return fields;
}

}  // namespace

const char *mapStyleLabel(CoachMapStyle style) {
    switch(style) {
        case CoachMapStyle::JUMP: return "Jump";
        case CoachMapStyle::STREAM: return "Stream";
        case CoachMapStyle::TECH: return "Tech";
        default: return "Auto";
    }
}

CoachMapStyleProfile analyzeMapPatternProfile(const std::vector<CoachPatternNote> &notes, float mostCommonBPM) {
    if(notes.size() < 2 || !std::isfinite(mostCommonBPM)) return {};
    const auto earlier = [](const auto &a, const auto &b) { return a.timeMS < b.timeMS; };
    if(!std::is_sorted(notes.begin(), notes.end(), earlier)) {
        auto sorted = notes;
        std::stable_sort(sorted.begin(), sorted.end(), earlier);
        return analyzeMapPatternProfile(sorted, mostCommonBPM);
    }

    const float beat = 60000.f / std::max(60.f, mostCommonBPM);
    const float count = static_cast<float>(notes.size());
    int sliders = 0, complexSliders = 0, odd = 0, changes = 0, streams = 0, bursts = 0, run = 1;
    const auto finishRun = [&] {
        if(run >= 5) streams += run;
        else if(run >= 3) bursts += run;
        run = 1;
    };
    std::vector<float> jumps;
    float lastSpacing = 0.f;
    for(std::size_t i = 0; i < notes.size(); ++i) {
        const auto &note = notes[i];
        if(note.isSlider) {
            ++sliders;
            if(note.hasComplexCurve || note.repeatCount > 1) ++complexSliders;
        }
        if(i == 0) continue;
        const auto &prev = notes[i - 1];
        const float snap = static_cast<float>(std::int64_t(note.timeMS) - prev.timeMS) / beat;
        if(snap > 0.f && snap <= 0.34f) ++run;
        else finishRun();

        const float spacing = std::hypot(note.x - prev.x, note.y - prev.y);
        if(snap >= 0.38f && snap <= 0.68f) jumps.push_back(spacing);
        if(i > 1 && snap <= 0.68f && (prev.isSlider || note.isSlider) &&
           std::abs(spacing - lastSpacing) > 100.f) ++changes;
        lastSpacing = spacing;
        const auto irregular = [](float beats) {
            return beats > 0.f && std::abs(beats - 0.25f) > 0.045f &&
                   std::abs(beats - std::round(beats * 2.f) * 0.5f) > 0.055f;
        };
        if(irregular(snap) || (prev.isSlider && prev.endTimeMS > prev.timeMS &&
           irregular(static_cast<float>(std::int64_t(note.timeMS) - prev.endTimeMS) / beat))) ++odd;
    }
    finishRun();
    CoachMapStyleProfile profile;
    profile.valid = true;
    profile.streamRatio = streams / count;
    profile.burstRatio = bursts / count;
    profile.sliderRatio = sliders / count;
    if(!jumps.empty()) {
        auto p75 = jumps.begin() + (jumps.size() * 3 - 1) / 4;
        std::nth_element(jumps.begin(), p75, jumps.end());
        profile.jumpSpacing = *p75;
    }
    profile.techScore = std::clamp(0.25f * profile.sliderRatio + 0.45f * complexSliders / count +
                                   (0.5f * odd + 0.2f * changes) / (count - 1.f), 0.f, 1.f);
    if(profile.streamRatio >= 0.22f || (profile.streamRatio >= 0.14f &&
       profile.streamRatio + profile.burstRatio >= 0.32f && profile.sliderRatio < 0.38f))
        profile.primaryStyle = CoachMapStyle::STREAM;
    else if(profile.techScore >= 0.42f)
        profile.primaryStyle = CoachMapStyle::TECH;
    return profile;
}

float effectiveCS(float baseCS, const CoachModContext &mods) {
    if(mods.hardRock) return std::clamp(baseCS * 1.3f, 0.0f, 10.0f);
    if(mods.easy) return std::clamp(baseCS * 0.5f, 0.0f, 10.0f);
    return baseCS;
}

float effectiveAR(float baseAR, const CoachModContext &mods) {
    float ar = baseAR;
    if(mods.hardRock)
        ar = std::min(10.0f, ar * 1.4f);
    else if(mods.easy)
        ar *= 0.5f;

    float ms = ar < 5.0f ? 1800.0f - 120.0f * ar : 1200.0f - 150.0f * (ar - 5.0f);
    const float speed = std::isfinite(mods.speed) && mods.speed > 0.0f ? mods.speed : 1.0f;
    ms /= speed;
    return ms > 1200.0f ? (1800.0f - ms) / 120.0f : 5.0f + (1200.0f - ms) / 150.0f;
}

float effectiveBPM(float baseBPM, const CoachModContext &mods) {
    const float speed = std::isfinite(mods.speed) && mods.speed > 0.0f ? mods.speed : 1.0f;
    return baseBPM * speed;
}

void SessionTracker::rememberMap(const std::string &md5) {
    if(md5.empty()) return;
    std::erase(this->recentMD5s_, md5);
    this->recentMD5s_.push_back(md5);
    if(this->recentMD5s_.size() > 20) this->recentMD5s_.erase(this->recentMD5s_.begin());
}

void SessionTracker::rememberSuggestion(const std::string &md5) {
    if(md5.empty()) return;
    std::erase(this->recentSuggestedMD5s_, md5);
    this->recentSuggestedMD5s_.push_back(md5);
    if(this->recentSuggestedMD5s_.size() > 24) this->recentSuggestedMD5s_.erase(this->recentSuggestedMD5s_.begin());
}

void SessionTracker::onMapSelected(const std::string &md5) {
    if(md5 == this->currentMapMD5_) return;
    this->currentMapMD5_ = md5;
    this->consecutiveRetries_ = 0;
    this->midMapRestartsInCurrentAttempt_ = 0;
    this->hasCompletedRunInCurrentStreak_ = false;
}

void SessionTracker::onMidMapRetry(const std::string &md5) {
    if(md5 != this->currentMapMD5_) {
        this->currentMapMD5_ = md5;
        this->consecutiveRetries_ = 1;
        this->midMapRestartsInCurrentAttempt_ = 1;
        this->hasCompletedRunInCurrentStreak_ = false;
    } else {
        ++this->consecutiveRetries_;
        ++this->midMapRestartsInCurrentAttempt_;
    }
    this->rememberMap(md5);
}

int SessionTracker::onCompletedRun(const std::string &md5) {
    if(md5 != this->currentMapMD5_) this->onMapSelected(md5);

    // A completion after one or more mid-map restarts is already represented by those restart events.
    // Results-screen replays have no restart event, so only those increment the streak here.
    if(this->hasCompletedRunInCurrentStreak_ && this->midMapRestartsInCurrentAttempt_ == 0)
        ++this->consecutiveRetries_;

    this->hasCompletedRunInCurrentStreak_ = true;
    this->midMapRestartsInCurrentAttempt_ = 0;
    this->rememberMap(md5);
    return this->consecutiveRetries_;
}

SessionTracker &getSessionTracker() {
    static SessionTracker tracker;
    return tracker;
}

std::string coldRunsFilePath() {
    return (std::filesystem::path(Mc::Paths::cfg()) / "coach_cold_runs.tsv").string();
}

std::string localDateFromUnixTimestamp(std::int64_t unixTimestamp) {
    const std::time_t time = static_cast<std::time_t>(unixTimestamp);
    std::tm localTime{};
#ifdef _WIN32
    if(localtime_s(&localTime, &time) != 0) return {};
#else
    if(localtime_r(&time, &localTime) == nullptr) return {};
#endif
    std::ostringstream date;
    date << std::put_time(&localTime, "%Y-%m-%d");
    return date.str();
}

std::optional<ColdRunRecord> parseColdRunLine(const std::string &line) {
    const auto fields = splitTabs(line);
    if(fields.size() != 8 || !isValidDate(fields[0]) || fields[1].empty() || fields[2].empty() ||
       fields[2].find_first_not_of("0123456789") != std::string::npos)
        return std::nullopt;

    ColdRunRecord record;
    record.date = fields[0];
    record.md5 = fields[1];
    std::istringstream mods(fields[2]);
    std::istringstream acc(fields[3]);
    std::istringstream misses(fields[4]);
    std::istringstream ur(fields[5]);
    std::istringstream meanError(fields[6]);
    std::istringstream timingSpread(fields[7]);
    if(!(mods >> record.mods) || !(mods >> std::ws).eof() || !(acc >> record.acc) || !(acc >> std::ws).eof() ||
       !(misses >> record.misses) || !(misses >> std::ws).eof() || !(ur >> record.ur) || !(ur >> std::ws).eof() ||
       !(meanError >> record.meanErrorMs) || !(meanError >> std::ws).eof() ||
       !(timingSpread >> record.timingSpreadMs) || !(timingSpread >> std::ws).eof() || !isFiniteRecord(record))
        return std::nullopt;
    return record;
}

std::string serializeColdRunRecord(const ColdRunRecord &record) {
    std::ostringstream line;
    line << record.date << '\t' << record.md5 << '\t' << record.mods << '\t'
         << std::setprecision(std::numeric_limits<float>::max_digits10) << record.acc << '\t' << record.misses << '\t'
         << record.ur << '\t' << record.meanErrorMs << '\t' << record.timingSpreadMs;
    return line.str();
}

std::vector<ColdRunRecord> loadColdRuns(const std::string &filePath) {
    std::vector<ColdRunRecord> records;
    std::ifstream file(filePath);
    std::string line;
    while(std::getline(file, line)) {
        if(auto record = parseColdRunLine(line)) records.push_back(std::move(*record));
    }
    return records;
}

CoachHabitStatus recordOrLookupColdRun(SessionTracker &tracker, const std::string &filePath, const CompletedRun &run) {
    CoachHabitStatus status;
    const std::string date = localDateFromUnixTimestamp(run.unixTimestamp);
    if(date.empty() || run.md5.empty()) return status;

    status.consecutiveRetries = tracker.onCompletedRun(run.md5);
    status.showRetryNudge = status.consecutiveRetries >= 3;

    const auto records = loadColdRuns(filePath);
    const auto sameDay = std::find_if(records.begin(), records.end(), [&](const ColdRunRecord &record) {
        return record.md5 == run.md5 && record.date == date;
    });
    if(sameDay == records.end()) {
        ColdRunRecord firstRun{date, run.md5, run.mods, run.acc, run.misses, run.ur, run.meanErrorMs,
                              run.timingSpreadMs};
        const std::filesystem::path path(filePath);
        std::error_code fileError;
        if(path.has_parent_path()) std::filesystem::create_directories(path.parent_path(), fileError);
        std::ofstream file(filePath, std::ios::out | std::ios::app);
        if(!fileError && file && isFiniteRecord(firstRun)) {
            file << serializeColdRunRecord(firstRun) << '\n';
            status.isColdFirstRunToday = file.good();
        }
    }

    const ColdRunRecord *previous = nullptr;
    for(const auto &record : records) {
        if(record.md5 != run.md5 || record.date >= date) continue;
        if(previous == nullptr || record.date > previous->date) previous = &record;
    }
    if(previous != nullptr) {
        status.hasPreviousColdRun = true;
        status.deltaAcc = run.acc - previous->acc;
        status.deltaMisses = run.misses - previous->misses;
        status.deltaUR = run.ur - previous->ur;
        status.previousDate = previous->date;
    }
    return status;
}

std::optional<CoachMapCandidate> pickFreshSimilarMap(const CoachMapCandidate &current,
                                                    const std::vector<CoachMapCandidate> &pool,
                                                    const std::vector<std::string> &recentMD5s) {
    if(!std::isfinite(current.stars) || !std::isfinite(current.bpm) || current.stars <= 0.0f || current.bpm <= 0.0f)
        return std::nullopt;

    const float minStars = current.stars - 0.45f;
    const float maxStars = current.stars + 0.45f;
    const float minBpm = current.bpm * 0.85f;
    const float maxBpm = current.bpm * 1.15f;
    const CoachMapCandidate *best = nullptr;
    double bestDistance = std::numeric_limits<double>::infinity();
    for(const auto &candidate : pool) {
        if(candidate.md5.empty() || candidate.md5 == current.md5 ||
           (!current.setKey.empty() && candidate.setKey == current.setKey) ||
           std::find(recentMD5s.begin(), recentMD5s.end(), candidate.md5) != recentMD5s.end())
            continue;
        if(!std::isfinite(candidate.stars) || !std::isfinite(candidate.bpm) || candidate.stars <= 0.0f ||
           candidate.bpm <= 0.0f || candidate.stars < minStars || candidate.stars > maxStars ||
           candidate.bpm < minBpm || candidate.bpm > maxBpm)
            continue;

        const double distance = std::abs(candidate.stars - current.stars) / 0.45 +
                                std::abs(candidate.bpm - current.bpm) / (current.bpm * 0.15);
        if(best == nullptr || std::tie(distance, candidate.md5) < std::tie(bestDistance, best->md5)) {
            best = &candidate;
            bestDistance = distance;
        }
    }
    if(best == nullptr) return std::nullopt;
    return *best;
}

namespace {
    struct RankedCandidate {
        const CoachMapCandidate *candidate;
        double distance;
    };

std::vector<RankedCandidate> rankMaps(const CoachMapCandidate &current, const std::vector<CoachMapCandidate> &pool,
                                      const CoachModContext &mods, CoachMapStyle requestedStyle, bool widened,
                                      std::size_t limit) {
    if(!std::isfinite(current.stars) || !std::isfinite(current.bpm) || current.stars <= 0.0f || current.bpm <= 0.0f)
        return {};

    CoachModContext effectiveMods = mods;
    if(!std::isfinite(effectiveMods.speed) || effectiveMods.speed <= 0.0f) effectiveMods.speed = 1.0f;

    const float currEffBpm = effectiveBPM(current.bpm, effectiveMods);
    if(!std::isfinite(currEffBpm) || currEffBpm <= 0.0f) return {};
    const float starWindow = widened ? 0.60f : 0.45f;
    const float minStars = current.stars - starWindow;
    const float maxStars = current.stars + starWindow;
    const float minBpm = currEffBpm * (widened ? 0.82f : 0.85f);
    const float maxBpm = currEffBpm * (widened ? 1.18f : 1.15f);

    std::vector<RankedCandidate> qualifying;
    qualifying.reserve(pool.size());
    for(const auto &candidate : pool) {
        if(candidate.md5.empty() || candidate.md5 == current.md5 ||
           (!current.setKey.empty() && candidate.setKey == current.setKey))
            continue;
        if(!std::isfinite(candidate.stars) || !std::isfinite(candidate.bpm) || candidate.stars <= 0.0f ||
           candidate.bpm <= 0.0f || candidate.stars < minStars || candidate.stars > maxStars)
            continue;

        const float candidateEffBpm = effectiveBPM(candidate.bpm, effectiveMods);
        if(!std::isfinite(candidateEffBpm) || candidateEffBpm < minBpm || candidateEffBpm > maxBpm) continue;

        double distance = std::abs(candidate.stars - current.stars) / 0.45 +
                          std::abs(candidateEffBpm - currEffBpm) / (currEffBpm * 0.15);
        if(effectiveMods.hardRock && current.cs > 0.0f) {
            if(candidate.cs > 0.0f) {
                const float diffCS = std::abs(effectiveCS(candidate.cs, effectiveMods) -
                                              effectiveCS(current.cs, effectiveMods));
                if(!std::isfinite(diffCS) || diffCS > 1.3f) continue;
                distance += diffCS / 1.3;
            } else if(!(candidate.cs <= 0.0f)) {
                continue;
            }
        }
        if((effectiveMods.hardRock || effectiveMods.speed > 1.05f || effectiveMods.speed < 0.95f) &&
           current.ar > 0.0f) {
            if(candidate.ar > 0.0f) {
                const float diffAR = std::abs(effectiveAR(candidate.ar, effectiveMods) -
                                              effectiveAR(current.ar, effectiveMods));
                if(!std::isfinite(diffAR) || diffAR > 0.85f) continue;
                distance += diffAR / 0.85;
            } else if(!(candidate.ar <= 0.0f)) {
                continue;
            }
        }
        if(current.lengthMS && candidate.lengthMS)
            distance += 0.35 * std::min(1.5, std::abs(std::log(double(candidate.lengthMS) / current.lengthMS)));

        const auto &a = current.styleProfile;
        const auto &b = candidate.styleProfile;
        if(requestedStyle == CoachMapStyle::AUTO && a.valid && b.valid) {
            distance += std::abs(a.streamRatio - b.streamRatio) + std::abs(a.burstRatio - b.burstRatio) +
                        std::abs(a.jumpSpacing - b.jumpSpacing) / 256.f + std::abs(a.sliderRatio - b.sliderRatio) +
                        std::abs(a.techScore - b.techScore);
        } else if(requestedStyle != CoachMapStyle::AUTO) {
            float affinity = 0.f;
            if(b.valid) {
                if(requestedStyle == CoachMapStyle::STREAM) affinity = b.streamRatio + 0.5f * b.burstRatio;
                if(requestedStyle == CoachMapStyle::TECH) affinity = b.techScore;
                if(requestedStyle == CoachMapStyle::JUMP)
                    affinity = std::min(1.f, b.jumpSpacing / 256.f) * (1.f - b.streamRatio);
            }
            distance += 2.f * (1.f - affinity);
        }
        qualifying.push_back({&candidate, distance});
    }

    // Prefer the matching style before rotation, even when fewer than 15 maps qualify.
    if(requestedStyle != CoachMapStyle::AUTO || current.styleProfile.valid) {
        const auto target = requestedStyle == CoachMapStyle::AUTO ? current.styleProfile.primaryStyle : requestedStyle;
        const auto matches = [target](const RankedCandidate &entry) {
            const auto &profile = entry.candidate->styleProfile;
            return profile.valid && profile.primaryStyle == target;
        };
        if(std::any_of(qualifying.begin(), qualifying.end(), matches))
            std::erase_if(qualifying, [&](const auto &entry) { return !matches(entry); });
    }
    const auto keep = std::min(limit, qualifying.size());
    std::partial_sort(qualifying.begin(), qualifying.begin() + keep, qualifying.end(), [](const RankedCandidate &a, const RankedCandidate &b) {
        return std::tie(a.distance, a.candidate->md5) < std::tie(b.distance, b.candidate->md5);
    });
    qualifying.resize(keep);
    return qualifying;
}

std::optional<CoachMapCandidate> rotateMaps(const std::vector<RankedCandidate> &qualifying,
                                            const std::vector<std::string> &recentPlayedMD5s,
                                            const std::vector<std::string> &recentSuggestedMD5s,
                                            std::uint64_t randomSeed) {
    if(qualifying.empty()) return std::nullopt;

    const auto containsMD5 = [](const std::vector<std::string> &md5s, const std::string &md5) {
        return std::find(md5s.begin(), md5s.end(), md5) != md5s.end();
    };
    std::vector<const CoachMapCandidate *> tier;
    for(const auto &ranked : qualifying) {
        if(!containsMD5(recentPlayedMD5s, ranked.candidate->md5) &&
           !containsMD5(recentSuggestedMD5s, ranked.candidate->md5))
            tier.push_back(ranked.candidate);
    }
    if(tier.empty()) {
        for(const auto &ranked : qualifying) {
            if(!containsMD5(recentPlayedMD5s, ranked.candidate->md5)) tier.push_back(ranked.candidate);
        }
    }
    if(tier.empty()) {
        for(const auto &ranked : qualifying) tier.push_back(ranked.candidate);
    }
    return *tier[randomSeed % tier.size()];
}

}  // namespace

std::optional<CoachMapCandidate> pickFreshSimilarMap(const CoachMapCandidate &current,
                                                    const std::vector<CoachMapCandidate> &pool,
                                                    const std::vector<std::string> &recentPlayedMD5s,
                                                    const std::vector<std::string> &recentSuggestedMD5s,
                                                    const CoachModContext &mods, std::uint64_t randomSeed) {
    return pickFreshSimilarMap(current, pool, recentPlayedMD5s, recentSuggestedMD5s, mods, CoachMapStyle::AUTO, randomSeed);
}

std::optional<CoachMapCandidate> pickFreshSimilarMap(const CoachMapCandidate &current,
                                                    const std::vector<CoachMapCandidate> &pool,
                                                    const std::vector<std::string> &recentPlayedMD5s,
                                                    const std::vector<std::string> &recentSuggestedMD5s,
                                                    const CoachModContext &mods, CoachMapStyle requestedStyle,
                                                    std::uint64_t randomSeed) {
    return rotateMaps(rankMaps(current, pool, mods, requestedStyle, false, 15), recentPlayedMD5s,
                      recentSuggestedMD5s, randomSeed);
}

DatabaseBeatmap *pickFreshSimilarMap(DatabaseBeatmap *currentMap, const std::vector<std::string> &recentMD5s) {
    if(currentMap == nullptr || db == nullptr) return nullptr;

    const auto setKeyFor = [](const DatabaseBeatmap *map) {
        const DatabaseBeatmap *set = map->getParentSet() != nullptr ? map->getParentSet() : map;
        return std::string(set->getFolder());
    };
    const auto makeCandidate = [&](const DatabaseBeatmap *map) {
        return CoachMapCandidate{std::string(map->getMD5().to_chars().string()), setKeyFor(map), map->getStarsNomod(),
                                 static_cast<float>(map->getMostCommonBPM()), std::string(map->getTitle())};
    };

    std::vector<CoachMapCandidate> pool;
    std::vector<DatabaseBeatmap *> maps;
    for(const auto &set : db->getBeatmapSets()) {
        for(const auto &difficulty : set->getDifficulties()) {
            maps.push_back(difficulty.get());
            pool.push_back(makeCandidate(difficulty.get()));
        }
    }

    const auto best = pickFreshSimilarMap(makeCandidate(currentMap), pool, recentMD5s);
    if(!best) return nullptr;
    const auto found = std::find_if(maps.begin(), maps.end(), [&](const DatabaseBeatmap *map) {
        return map->getMD5().to_chars().string() == best->md5;
    });
    return found == maps.end() ? nullptr : *found;
}

DatabaseBeatmap *pickFreshSimilarMap(DatabaseBeatmap *currentMap, const Replay::Mods &mods, SessionTracker &tracker) {
    return pickFreshSimilarMapWithStyle(currentMap, mods, tracker, CoachMapStyle::AUTO).map;
}

static CoachMapStyleProfile cachedProfile(DatabaseBeatmap *map, const std::string &md5) {
    static std::unordered_map<std::string, CoachMapStyleProfile> cache;
    auto [entry, inserted] = cache.try_emplace(md5);
    if(!inserted) return entry->second;
    const auto primitives = DatabaseBeatmap::loadPrimitiveObjects(map->getFilePath());
    if(primitives.error) return {};
    std::vector<CoachPatternNote> notes;
    notes.reserve(primitives.objects.size());
    for(const auto &object : primitives.objects) {
        if(const auto *circle = std::get_if<neomod::DatabaseBeatmapTypes::HITCIRCLE>(&object))
            notes.push_back({circle->x, circle->y, circle->time, circle->time});
        else if(const auto *slider = std::get_if<neomod::DatabaseBeatmapTypes::SLIDER>(&object)) {
            const bool curved = slider->type != neomod::SLIDERCURVETYPE::LINEAR || slider->points.size() > 2 ||
                                slider->repeat > 1;
            notes.push_back({slider->x, slider->y, slider->time, slider->time + static_cast<int>(slider->sliderTime),
                             true, curved, slider->repeat});
        }
    }
    entry->second = analyzeMapPatternProfile(notes, static_cast<float>(map->getMostCommonBPM()));
    return entry->second;
}

CoachPickResult pickFreshSimilarMapWithStyle(DatabaseBeatmap *currentMap, const Replay::Mods &mods,
                                             SessionTracker &tracker, CoachMapStyle requestedStyle) {
    if(currentMap == nullptr || db == nullptr) return {};

    const float speed = Replay::Mods::is_playable_speed(mods.speed) ? mods.speed : 1.0f;
    u8 starIdx = StarPrecalc::index_of(mods.flags, speed);
    if(starIdx == StarPrecalc::INVALID_MODCOMBO) starIdx = StarPrecalc::NOMOD_1X_INDEX;
    const CoachModContext modContext{mods.has(ModFlags::HardRock), mods.has(ModFlags::Easy), speed};
    const auto setKeyFor = [](const DatabaseBeatmap *map) {
        const DatabaseBeatmap *set = map->getParentSet() != nullptr ? map->getParentSet() : map;
        return std::string(set->getFolder());
    };
    const auto starsFor = [&](const DatabaseBeatmap *map) {
        const float stars = map->getStarRating(starIdx);
        return stars <= 0.f ? map->getStarsNomod() : stars;
    };
    const auto makeCandidate = [&](const DatabaseBeatmap *map, float stars) {
        return CoachMapCandidate{std::string(map->getMD5().to_chars().string()), setKeyFor(map), stars,
                                 static_cast<float>(map->getMostCommonBPM()), {}, map->getCS(), map->getAR(),
                                 map->getLengthMS()};
    };

    auto current = makeCandidate(currentMap, starsFor(currentMap));
    std::vector<CoachMapCandidate> pool;
    std::vector<DatabaseBeatmap *> maps;
    const bool forced = requestedStyle != CoachMapStyle::AUTO;
    // Reject distant maps before allocating MD5 and folder strings.
    for(const auto &set : db->getBeatmapSets()) {
        for(const auto &difficulty : set->getDifficulties()) {
            auto *map = difficulty.get();
            const float stars = starsFor(map);
            if(stars < current.stars - 0.60f || stars > current.stars + 0.60f ||
               map->getMostCommonBPM() < current.bpm * 0.82f || map->getMostCommonBPM() > current.bpm * 1.18f)
                continue;
            maps.push_back(map);
            pool.push_back(makeCandidate(map, stars));
        }
    }
    auto ranked = rankMaps(current, pool, modContext, CoachMapStyle::AUTO, false, 60);
    const bool widened = forced && ranked.size() < 25;
    if(widened) ranked = rankMaps(current, pool, modContext, CoachMapStyle::AUTO, true, 60);
    if(ranked.empty()) return {};

    current.styleProfile = cachedProfile(currentMap, current.md5);
    std::vector<CoachMapCandidate> finalists;
    finalists.reserve(ranked.size());
    for(const auto &entry : ranked) {
        auto &candidate = finalists.emplace_back(*entry.candidate);
        candidate.styleProfile = cachedProfile(maps[entry.candidate - pool.data()], candidate.md5);
    }

    std::random_device randomDevice;
    std::mt19937_64 randomEngine(randomDevice());
    const auto best = widened
        ? rotateMaps(rankMaps(current, finalists, modContext, requestedStyle, true, 15), tracker.recentMD5s(),
                     tracker.recentSuggestions(), randomEngine())
        : pickFreshSimilarMap(current, finalists, tracker.recentMD5s(), tracker.recentSuggestions(), modContext,
                              requestedStyle, randomEngine());
    if(!best) return {};
    for(const auto &entry : ranked) {
        if(entry.candidate->md5 != best->md5) continue;
        tracker.rememberSuggestion(best->md5);
        return {maps[entry.candidate - pool.data()], best->styleProfile.primaryStyle, best->stars,
                effectiveBPM(best->bpm, modContext)};
    }
    return {};
}

}  // namespace CoachHabits
