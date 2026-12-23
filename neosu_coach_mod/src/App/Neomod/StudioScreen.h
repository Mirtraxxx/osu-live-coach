#pragma once

#include "CoachAnalyzer.h"
#include "CoachHabits.h"
#include "DrunkDeerAnalog.h"
#include "MusicTrack.h"
#include "ReplayFile.h"
#include "ScreenBackable.h"
#include "score.h"
#include "types.h"

#include <array>
#include <optional>
#include <string>
#include <vector>

class CBaseUICheckbox;
class CBaseUISlider;
class DatabaseBeatmap;
class UIButton;
class UICheckbox;
class UIContextMenu;
class UISlider;

struct StudioCursorFrame {
    i32 timeMS{0};
    f32 x{0.f};
    f32 y{0.f};
    bool k1{false};
    bool k2{false};
};

struct StudioTapEvent {
    i32 timeMS{0};
    f32 x{0.f};
    f32 y{0.f};
    u8 finger{0};  // 1 = K1, 2 = K2
};

struct StudioHitObj {
    i32 timeMS{0};
    i32 endTimeMS{0};
    vec2 pos{0.f};
    vec2 sliderEndPos{0.f};
    f32 radius{32.f};
    i32 comboNumber{0};
    i32 repeatCount{1};
    std::vector<vec2> sliderPoints;
    bool isSlider{false};
};

struct StudioCompareCandidate {
    bool isNone{false};
    bool isExternalOsr{false};
    bool loaded{false};
    std::string label;
    std::string playerName;
    std::string osrPath;
    FinishedScore score{};
    CoachReport report{};
    std::vector<StudioCursorFrame> frames;
    std::vector<StudioTapEvent> taps;
};

class StudioScreen final : public ScreenBackable {
    NOCOPY_NOMOVE(StudioScreen)
   public:
    enum class RightTab : u8 { ANALYSIS, AI_MAP };
    enum class AiStyle : u8 { JUMPS, ALT, STREAMS, TECH };

    StudioScreen();
    ~StudioScreen() override;

    void draw() override;
    void tick() override;
    void updateInput(CBaseUIEventCtx &c) override;
    void onKeyDown(KeyboardEvent &e) override;
    [[nodiscard]] CBaseUIElement *getTextTarget(CBaseUIElement *focus) override;

    CBaseUIContainer *setVisible(bool visible) override;

    void openForScore(const FinishedScore &score,
                      const CoachHabits::CoachHabitStatus *liveHabitStatus = nullptr);
    void pollAiStatus();

   private:
    class PlayfieldElement;
    class TimelineElement;
    class MissRowElement;
    class FlatButton;

    void onBack() override;
    void updateLayout() override;

    void refreshTabVisibility();
    void updatePlayPauseLabel();
    void updateZoomLabel();
    void updateSpeedButtons();
    void updateStyleButtons();
    void updateCompareButtonLabel();
    void updateAudioButton();
    void toggleAudio();
    void loadStudioMusic();
    void syncStudioMusic(bool forceSeek = false);
    void stopStudioMusic(bool resumeSharedTrack);

    void stepTime(i32 deltaMS);
    void jumpToMiss(bool next);
    void jumpToMissCategory(CoachMissKind kind);
    void setPlaybackSpeed(f32 speed);
    void setSmartSliceRange(u32 startMS, u32 endMS);
    [[nodiscard]] u32 getEffectiveSliceMapLengthMS() const;
    void moveSliceToMiss(u32 targetMS);
    void setFullMapSlice();
    void updateFullMapButton();
    void setSliceSpeedPreset(f32 speed);
    void updateSliceSpeedPresetButtons();
    void togglePlayPause();
    void launchPlaySlice();

    void discoverCompareCandidates();
    void openCompareMenu();
    void selectCompareCandidate(size_t index);

    void startAiGeneration();
    void closeAiProcess();

    void onSliceSpeedChanged(CBaseUISlider *slider);
    void onSliceLoopChanged(CBaseUICheckbox *cb);
    void onAiSliderChanged(CBaseUISlider *slider);
    void onAiUseTimingChanged(CBaseUICheckbox *cb);
    void onCompareMenuClicked(std::string_view text, int id);
    [[nodiscard]] std::optional<f32> findAnalogTapDepth(i32 tapTimeMS, i32 finger) const;

    FinishedScore score{};
    DatabaseBeatmap *beatmap{nullptr};
    CoachReport report{};
    std::vector<CoachMissDetail> misses;
    std::vector<StudioHitObj> hitObjects;
    std::vector<StudioCursorFrame> userFrames;
    std::vector<StudioTapEvent> userTaps;
    std::array<u32, 48> heatBuckets{};

    AnalogRunData analogData{};
    f32 analogSmallJumpMm{0.f};
    f32 analogBigJumpMm{0.f};

    f32 approachTimeMS{600.f};
    i32 maxHitObjectDurationMS{0};
    f32 clockRate{1.0f};
    u32 totalLengthMS{20000};
    f64 currentTimeMS{0.0};
    f32 playbackSpeed{0.20f};
    bool isPlaying{false};
    bool zoomCloseUp{false};
    bool audioEnabled{false};
    bool studioMusicLoaded{false};
    bool sharedMusicWasPlaying{false};
    i32 mapOffsetMS{0};

    MusicTrack studioMusic;

    u32 sliceStartMS{0};
    u32 sliceEndMS{20000};
    f32 sliceSpeed{0.90f};
    bool sliceLoop{true};

    std::string k1Label{"K1"};
    std::string k2Label{"K2"};

    RightTab activeRightTab{RightTab::ANALYSIS};
    AiStyle aiStyle{AiStyle::JUMPS};
    f32 aiStars{8.4f};
    f32 aiAR{9.8f};
    f32 aiCS{4.0f};
    f32 aiOD{9.5f};
    bool aiUseTiming{true};

    std::vector<StudioCompareCandidate> compareCandidates;
    size_t compareIndex{0};
    size_t missCategoryCursor{0};

    // AI mapper async process state
    void *aiProcessHandle{nullptr};
    std::string aiStatusJsonPath;
    std::string aiNeomodRelFolder;
    std::string aiExpectedTitle;
    std::string aiStatusState;
    std::string aiStatusMessage;
    f32 aiStatusProgress{0.f};
    bool aiHasStatus{false};
    f64 aiLastPollTime{0.0};

    // Layout rects computed in updateLayout() for draw()
    McRect topBarRect{};
    McRect playfieldRect{};
    McRect transportRect{};
    McRect slicePillRect{};
    McRect sliceSpeedLabelRect{};
    McRect sliceSpeedTextRect{};
    McRect rightColRect{};
    McRect compareCardRect{};
    McRect tappingCardRect{};
    McRect missesCardRect{};
    McRect quickSliceCardRect{};
    McRect sessionHabitsCardRect{};
    McRect aiCardRect{};
    McRect aiStarsBoxRect{};
    McRect aiStyleLabelRect{};
    McRect aiArBoxRect{};
    McRect aiCsBoxRect{};
    McRect aiOdBoxRect{};
    McRect aiProgressRect{};

    // Widgets (owned by CBaseUIContainer)
    FlatButton *audioBtn{nullptr};
    FlatButton *zoomBtn{nullptr};
    FlatButton *backBtn{nullptr};

    PlayfieldElement *playfield{nullptr};
    TimelineElement *timeline{nullptr};

    std::array<FlatButton *, 6> stepBtns{};  // -5s, -1s, -10ms, +10ms, +1s, +5s
    FlatButton *playPauseBtn{nullptr};
    FlatButton *prevMissBtn{nullptr};
    FlatButton *nextMissBtn{nullptr};
    std::array<FlatButton *, 4> speedBtns{};  // 0.1x, 0.2x, 0.5x, 1.0x

    UISlider *sliceSpeedSlider{nullptr};
    UICheckbox *sliceLoopCheck{nullptr};
    FlatButton *playSliceBtn{nullptr};
    FlatButton *fullMapSliceBtn{nullptr};
    FlatButton *sliceWorstChokeBtn{nullptr};
    std::array<FlatButton *, 4> sliceKiaiBtns{};
    std::array<FlatButton *, 3> sliceSpeedPresetBtns{};
    std::array<f32, 3> sliceSpeedPresetValues{0.90f, 0.95f, 1.00f};
    CoachHabits::CoachMapStyle freshMapStyle{CoachHabits::CoachMapStyle::AUTO};
    std::array<FlatButton *, 4> freshStyleBtns{};
    FlatButton *freshSimilarMapBtn{nullptr};
    std::optional<CoachHabits::CoachHabitStatus> liveHabitStatus;
    bool compactTappingCard{false};

    FlatButton *tabAnalysisBtn{nullptr};
    FlatButton *tabAiBtn{nullptr};

    FlatButton *compareSelectBtn{nullptr};
    UIContextMenu *compareMenu{nullptr};
    std::array<MissRowElement *, 4> missRowBtns{};

    UISlider *aiStarSlider{nullptr};
    std::array<FlatButton *, 4> aiStyleBtns{};
    UISlider *aiArSlider{nullptr};
    UISlider *aiCsSlider{nullptr};
    UISlider *aiOdSlider{nullptr};
    UICheckbox *aiUseTimingCheck{nullptr};
    FlatButton *aiGenerateBtn{nullptr};
};
