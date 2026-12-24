#pragma once
// The osu!lazer "Results v2" screen (osu.Game/Screens/RankingV2, MIT licence): the Argon main screen, with the
// statistics and the local scores on pages below it.

#include "Rect.h"
#include "Vectors.h"
#include "types.h"

#include <array>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

struct FinishedScore;
class Image;
class UIAvatar;
class DatabaseBeatmap;
enum class ScoreGrade : uint8_t;

namespace LazerResultsV2 {

enum class Page : u8 { MAIN, RANKING, STATISTICS };

struct HitError {
    f32 ms;   // real time, negative is early
    u8 kind;  // 0: great, 1: ok, 2: meh
};

// what a replay tells beyond its score
struct ReplayStats {
    std::vector<vec2> health;      // x: progress through the map, y: health, both 0-1
    std::vector<HitError> errors;  // of every hit that counts towards the unstable rate
    std::vector<vec2> aim;         // hit positions, relative to the movement from the object before and its radius
    i32 maxCombo{0};               // possible in the map
    std::array<i32, 3> objects{};  // circles, sliders, spinners
};

// into the order osu!lazer lists them in
void sortMods(std::vector<std::string> &mods);

[[nodiscard]] ReplayStats collectReplayStats(const FinishedScore &score, const DatabaseBeatmap *map);

struct SkillPP {
    std::string name;
    f64 achieved;
    f64 perfect;
};

struct StatChange {
    std::string caption;
    std::string value;
    std::string difference;
    int direction;  // 1: better, -1: worse
};

struct LocalScore {
    std::string player;
    std::string details;
    std::string score;
    std::string accuracy;
    ScoreGrade grade;
    bool selected;
    bool hovered;
};

struct Data {
    struct Attribute {
        std::string label;
        std::string text;
        f32 base;
        f32 value;
        f32 max;
    };

    std::string title;
    std::string artist;
    std::string difficulty;
    std::string creator;
    std::array<Attribute, 7> attributes;  // circles, sliders, spinners, cs, ar, od, hp
    f32 stars{0.f};

    std::string player;
    i32 playerId{0};
    std::string date;
    std::string position;  // on the online ranking

    u64 score{0};
    f32 accuracy{0.f};
    i32 combo{0};
    i32 maxCombo{0};
    std::array<i32, 4> hits{};  // great, ok, meh, miss
    ScoreGrade grade{};
    bool personalBest{false};
    std::vector<std::string> mods;
    f64 modMultiplier{1.0};

    f64 pp{-1.0};  // -1: not known (yet)
    f64 perfectPP{-1.0};
    std::vector<SkillPP> skills;

    bool hasReplay{false};
    ReplayStats replay;
    f32 averageError{0.f};
    f32 unstableRate{0.f};
    struct Key {
        std::string label;
        f32 averageError;
        bool used;
    };
    std::array<Key, 2> keys{};

    bool showOverallRanking{false};
    std::string overallRankingStatus;  // shown instead of the changes
    std::vector<StatChange> overallRanking;

    std::vector<LocalScore> localScores;
};

class View final {
   public:
    View();
    ~View();
    View(const View &) = delete;
    View &operator=(const View &) = delete;

    Data data;

    // after the player of the score changed
    void loadAvatar();

    void startAnimation();
    void finishAnimation();
    [[nodiscard]] bool isAnimating() const;
    [[nodiscard]] bool isRankShown() const;

    void setPage(Page page, bool instant = false);
    [[nodiscard]] Page getPage() const { return this->page; }
    [[nodiscard]] bool isScrolled() const { return this->scroll > 1.f; }

    void scrollBy(f32 amount);  // in units, down is positive
    void update();

    // the list of a multiplayer match takes most of the space of the rank
    void setCompactRank(bool compact) { this->compactRank = compact; }

    // map: whose background to show, or null
    void draw(const DatabaseBeatmap *map);

    enum class FooterButton : u8 { BACK, RANKING, STATISTICS, STUDIO, WATCH, RETRY, COUNT };
    // the shown buttons, in the order of FooterButton
    using FooterVisibility = std::array<bool, (size_t)FooterButton::COUNT>;
    struct FooterState {
        McRect rect;
        bool visible;
        bool enabled;
        bool hovered;
    };
    using FooterStates = std::array<FooterState, (size_t)FooterButton::COUNT>;
    [[nodiscard]] McRect getFooterRect(FooterButton button, const FooterVisibility &visible) const;
    void drawFooter(const FooterStates &buttons) const;

    [[nodiscard]] McRect getRankRect() const;         // hovering it shows the details of the score
    [[nodiscard]] McRect getMultiplayerRect() const;  // for the list of a match
    [[nodiscard]] McRect getLocalScoreRect(size_t index) const;

   private:
    struct Painter;

    void updateGeometry();
    [[nodiscard]] f64 getAnimationTime() const;
    void playSounds();

    void drawMain(const Painter &p) const;
    void drawRank(const Painter &p) const;
    f32 drawPageHeader(const Painter &p, const Image *background) const;  // returns where the page goes on
    void drawStatistics(const Painter &p, const Image *background);
    void drawHeatmap(const Painter &p, f32 x, f32 y, f32 w) const;
    void drawTimingDistribution(const Painter &p, f32 x, f32 y, f32 w) const;
    void drawHealth(const Painter &p, f32 x, f32 y, f32 w) const;
    void drawLocalScores(const Painter &p, const Image *background);

    [[nodiscard]] const Image *getAvatar() const;

    std::unique_ptr<UIAvatar> avatar;

    Page page{Page::MAIN};
    Page lastPage{Page::STATISTICS};  // stays drawn while scrolling away from it
    f32 scroll{0.f};                  // in units
    f32 scrollTarget{0.f};
    f64 lastScrollInput{-1.0};

    // geometry: units are those of osu!lazer, which is 768 of them high
    f32 unit{1.f};
    f32 top{0.f};
    f32 width{1366.f};
    f32 height{768.f};
    f32 pageHeight{768.f};
    f32 contentHeight{0.f};  // of the page below the main one
    f32 localScoresTop{0.f};
    bool compactRank{false};

    f64 animationStart{-1.0};  // -1: finished
    f64 lastSoundTime{-1.0};
    f64 lastTickTime{-1.0};
};

}  // namespace LazerResultsV2
