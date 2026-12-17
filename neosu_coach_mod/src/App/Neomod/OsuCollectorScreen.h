#pragma once

#include "AsyncFuture.h"
#include "OsuCollectorApi.h"
#include "ScreenBackable.h"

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
    static constexpr u32 PAGE_SIZE{12};

    struct DetailParseResult {
        bool success{false};
        OsuCollector::CollectionDetail detail;
        std::string error;
    };

    void ensureDatabaseLoadStarted();
    void requestList(bool reset);
    void requestSearch();
    void requestDetail(size_t index);
    void openDestinationMenu();
    void onDestinationSelected(std::string_view text, int id);
    void applyPendingMerge();
    void updateRows();
    void updateStatus();
    void updateLayout() override;
    void onBack() override;

    UIScreen *returnScreen{nullptr};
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
    bool hasMore{false};
    bool listLoading{false};
    bool detailLoading{false};
    bool detailParsePending{false};
    bool databaseLoadRequested{false};
    bool databaseLoadRetried{false};
    bool pageRequested{false};
    bool localDataReady{false};

    CBaseUILabel *titleLabel{nullptr};
    CBaseUILabel *statusLabel{nullptr};
    CBaseUITextbox *searchTextbox{nullptr};
    UIButton *backBtn{nullptr};
    UIButton *popularButton{nullptr};
    UIButton *recentButton{nullptr};
    UIButton *searchButton{nullptr};
    UIButton *searchSubmitButton{nullptr};
    UIButton *destinationButton{nullptr};
    UIButton *loadMoreButton{nullptr};
    CBaseUIScrollView *listScrollView{nullptr};
    std::vector<CBaseUIButton *> rowButtons;
    UIContextMenu *destinationMenu{nullptr};
};
