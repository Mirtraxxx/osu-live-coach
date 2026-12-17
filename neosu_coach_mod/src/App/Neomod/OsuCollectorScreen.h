#pragma once

#include "AsyncFuture.h"
#include "OsuCollectorApi.h"
#include "ScreenBackable.h"

#include <deque>
#include <optional>
#include <string>
#include <vector>

class CBaseUIButton;
class CBaseUILabel;
class CBaseUIScrollView;
class CBaseUITextbox;
class UIButton;
class UIContextMenu;

class OsuCollectorScreen final : public ScreenBackable {
    NOCOPY_NOMOVE(OsuCollectorScreen)
   public:
    OsuCollectorScreen();
    ~OsuCollectorScreen() override = default;

    void draw() override;
    void tick() override;
    void updateInput(CBaseUIEventCtx &c) override;
    void onKeyDown(KeyboardEvent &key) override;
    CBaseUIContainer *setVisible(bool visible) override;

    void openFrom(UIScreen *returnTo);

   private:
    static constexpr u32 PAGE_SIZE{16};
    static constexpr u32 DETAIL_MAPS_PAGE_SIZE{25};
    static constexpr size_t MAX_CONCURRENT_DOWNLOADS{3};

    enum class ViewMode : u8 { BROWSE, DETAIL };
    enum class ModeFilter : u8 { ALL, OSU, TAIKO, MANIA, FRUITS };

    struct DetailParseResult {
        bool success{false};
        OsuCollector::CollectionDetail detail;
        std::string error;
    };

    void ensureDatabaseLoadStarted();
    void requestList(bool reset);
    void requestSearch();
    void requestDetail(size_t index, bool autoMerge);
    void openDetailView(size_t index);
    void closeDetailView();
    void requestDetailMaps(bool reset);
    void mergeActiveDetail();
    void queueMissingDownloads();
    void queueBeatmapsetDownload(u32 beatmapsetId);
    void cancelAllDownloads();
    void processDownloadQueue();
    void recomputeDetailOwnership();
    void setModeFilter(ModeFilter filter);
    void openDestinationMenu();
    void onDestinationSelected(std::string_view text, int id);
    void applyPendingMerge();
    void updateRows();
    void updateDetailRows();
    void updateStatus();
    void updateModeVisibility();
    void updateLayout() override;
    void onBack() override;

    UIScreen *returnScreen{nullptr};
    ViewMode viewMode{ViewMode::BROWSE};
    ModeFilter modeFilter{ModeFilter::ALL};
    OsuCollector::Feed feed{OsuCollector::Feed::POPULAR};
    std::string searchQuery;
    std::string nextPageCursor;
    std::string destinationOverride;
    std::string pendingTargetName;
    std::string statusText;
    std::vector<OsuCollector::CollectionSummary> results;
    std::vector<std::string> destinationChoices;
    std::optional<OsuCollector::CollectionDetail> pendingDetail;
    Async::Future<DetailParseResult> detailParseFuture;
    u64 listRequestGeneration{0};
    u64 detailRequestGeneration{0};
    bool hasMore{false};
    bool listLoading{false};
    bool detailLoading{false};
    bool detailParsePending{false};
    bool pendingAutoMerge{false};
    bool databaseLoadRequested{false};
    bool databaseLoadRetried{false};
    bool pageRequested{false};
    bool localDataReady{false};

    // Detail view state
    OsuCollector::CollectionSummary activeSummary;
    std::optional<OsuCollector::CollectionDetail> activeDetail;
    std::vector<OsuCollector::CollectionBeatmap> detailMaps;
    std::string detailMapsCursor;
    bool detailMapsHasMore{false};
    bool detailMapsLoading{false};
    size_t detailOwnedCount{0};
    size_t detailMissingCount{0};
    std::vector<u32> detailMissingSetIds;

    // Download queue state
    std::deque<u32> pendingDownloadSets;
    std::vector<u32> inFlightDownloadSets;
    Hash::flat::set<u32> queuedOrActiveSets;
    Hash::flat::set<u32> downloadedSets;
    Hash::flat::set<u32> failedSets;
    f32 downloadPollTimer{0.f};
    size_t totalQueuedDownloads{0};
    size_t completedDownloads{0};

    CBaseUILabel *titleLabel{nullptr};
    CBaseUILabel *statusLabel{nullptr};
    CBaseUITextbox *searchTextbox{nullptr};
    UIButton *backBtn{nullptr};
    UIButton *popularButton{nullptr};
    UIButton *recentButton{nullptr};
    UIButton *modeAllBtn{nullptr};
    UIButton *modeOsuBtn{nullptr};
    UIButton *modeTaikoBtn{nullptr};
    UIButton *modeManiaBtn{nullptr};
    UIButton *modeFruitsBtn{nullptr};
    UIButton *searchButton{nullptr};
    UIButton *searchSubmitButton{nullptr};
    UIButton *destinationButton{nullptr};
    UIButton *loadMoreButton{nullptr};
    CBaseUIScrollView *listScrollView{nullptr};
    std::vector<CBaseUIButton *> rowButtons;
    UIContextMenu *destinationMenu{nullptr};

    // Detail view widgets
    UIButton *detailBackBtn{nullptr};
    UIButton *detailMergeBtn{nullptr};
    UIButton *detailDownloadBtn{nullptr};
    UIButton *detailLoadMoreBtn{nullptr};
    CBaseUITextbox *detailFilterTextbox{nullptr};
    std::string detailFilterQuery;
    CBaseUIScrollView *detailScrollView{nullptr};
    std::vector<CBaseUIButton *> detailRowButtons;
};
