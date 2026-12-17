#include "OsuCollectorScreen.h"

#include "AsyncPool.h"
#include "CBaseUIButton.h"
#include "Collections.h"
#include "CBaseUILabel.h"
#include "CBaseUIScrollView.h"
#include "CBaseUITextbox.h"
#include "Database.h"
#include "Engine.h"
#include "Font.h"
#include "Graphics.h"
#include "i18n.h"
#include "Keyboard.h"
#include "MainMenu.h"
#include "Mouse.h"
#include "NetworkHandler.h"
#include "NotificationOverlay.h"
#include "Osu.h"
#include "Skin.h"
#include "SongBrowser/SongBrowser.h"
#include "SoundEngine.h"
#include "UIButton.h"
#include "UIBackButton.h"
#include "UI.h"
#include "UIContextMenu.h"

#include <fmt/format.h>

#include <algorithm>
#include <cmath>
#include <string>

namespace {
constexpr Color SCREEN_BG{rgb(0x0b0f18)};
constexpr Color HEADER_BG{rgb(0x121622)};
constexpr Color PANEL_BG{rgb(0x141b2d)};
constexpr Color CARD_HOVER_BG{rgb(0x192338)};
constexpr Color TEXT_MAIN{rgb(0xeef2ff)};
constexpr Color TEXT_MUTED{rgb(0x91a0b8)};
constexpr Color ACCENT{rgb(0x38bdf8)};
constexpr Color ACCENT_PINK{rgb(0xec4899)};
constexpr Color ACCENT_GREEN{rgb(0x22c55e)};

class OsuCollectorCardButton final : public CBaseUIButton {
   public:
    OsuCollectorCardButton() : CBaseUIButton(0, 0, 0, 0, "osu_collector_card", "") {}

    void setCollection(const OsuCollector::CollectionSummary &summary, bool isReady) {
        this->collection = summary;
        this->ready = isReady;
    }

    void draw() override {
        if(!this->bVisible) return;

        const vec2 pos = this->getPos();
        const vec2 size = this->getSize();
        const f32 scale = Osu::getUIScale();
        const int radius = static_cast<int>(std::round(8.f * scale));
        const bool hovered = this->isMouseInside() && this->isEnabled();

        g->setColor(hovered ? CARD_HOVER_BG : PANEL_BG);
        g->fillRoundedRect(pos, size, radius);

        g->setColor(hovered ? rgba(56, 189, 248, 190) : rgba(255, 255, 255, 28));
        g->drawRoundedRect(pos, size, radius);

        // Left accent strip
        g->setColor(hovered ? ACCENT : ACCENT_PINK);
        g->fillRoundedRect(static_cast<int>(pos.x), static_cast<int>(pos.y + 8.f * scale),
                           static_cast<int>(std::max(3.f, 4.f * scale)),
                           static_cast<int>(std::max(10.f, size.y - 16.f * scale)), 2);

        McFont *titleFont = osu->getSubTitleFont();
        McFont *bodyFont = engine->getDefaultFont();
        if(titleFont == nullptr || bodyFont == nullptr) return;

        const f32 padX = std::round(16.f * scale);
        const f32 padY = std::round(12.f * scale);

        // Row 1: Likes pill on right, Title on left
        const std::string likesText = tformat("{} likes", this->collection.favourites);
        const f32 likesW = bodyFont->getStringWidth(likesText) + std::round(16.f * scale);
        const f32 pillH = std::round(22.f * scale);
        const f32 likesX = pos.x + size.x - padX - likesW;
        const f32 likesY = pos.y + padY;

        g->setColor(rgba(236, 72, 153, 38));
        g->fillRoundedRect(static_cast<int>(likesX), static_cast<int>(likesY), static_cast<int>(likesW),
                           static_cast<int>(pillH), static_cast<int>(pillH * 0.5f));
        g->setColor(rgb(0xf472b6));
        g->pushTransform();
        g->translate(likesX + std::round(8.f * scale), likesY + bodyFont->getHeight() + std::round(3.f * scale));
        g->drawString(bodyFont, likesText);
        g->popTransform();

        const std::string titleText = OsuCollector::truncateAscii(this->collection.name, 36);
        g->setColor(TEXT_MAIN);
        g->pushTransform();
        g->translate(pos.x + padX, pos.y + padY + titleFont->getHeight() * 0.85f);
        g->drawString(titleFont, titleText);
        g->popTransform();

        // Row 2: Uploader + map count + 1-line description
        const f32 row2Y = pos.y + padY + std::round(32.f * scale);
        const std::string uploader = OsuCollector::truncateAscii(
            this->collection.uploader.empty() ? std::string_view{_("unknown")} : std::string_view{this->collection.uploader},
            20);
        const std::string metaText = tformat("by {}  |  {} maps", uploader, this->collection.beatmapCount);
        g->setColor(ACCENT);
        g->pushTransform();
        g->translate(pos.x + padX, row2Y + bodyFont->getHeight());
        g->drawString(bodyFont, metaText);
        g->popTransform();

        if(!this->collection.description.empty()) {
            const f32 descY = row2Y + std::round(20.f * scale);
            const std::string desc = OsuCollector::truncateAscii(this->collection.description, 34);
            g->setColor(TEXT_MUTED);
            g->pushTransform();
            g->translate(pos.x + padX, descY + bodyFont->getHeight());
            g->drawString(bodyFont, desc);
            g->popTransform();
        }

        // Row 3: + Add / Merge pill button at bottom right
        const std::string btnText = _("+ Add / Merge");
        const f32 btnW = bodyFont->getStringWidth(btnText) + std::round(20.f * scale);
        const f32 btnH = std::round(26.f * scale);
        const f32 btnX = pos.x + size.x - padX - btnW;
        const f32 btnY = pos.y + size.y - padY - btnH;

        Color btnBg = rgb(0x273244);
        if(this->ready && this->isEnabled()) {
            btnBg = hovered ? ACCENT_GREEN : rgb(0x0ea5e9);
        }
        g->setColor(btnBg);
        g->fillRoundedRect(static_cast<int>(btnX), static_cast<int>(btnY), static_cast<int>(btnW),
                           static_cast<int>(btnH), static_cast<int>(btnH * 0.5f));
        g->setColor(this->ready ? TEXT_MAIN : TEXT_MUTED);
        g->pushTransform();
        g->translate(btnX + std::round(10.f * scale), btnY + bodyFont->getHeight() + std::round(5.f * scale));
        g->drawString(bodyFont, btnText);
        g->popTransform();
    }

    [[nodiscard]] bool isMouseInMergePill() const {
        McFont *bodyFont = engine->getDefaultFont();
        if(bodyFont == nullptr) return false;
        const vec2 pos = this->getPos();
        const vec2 size = this->getSize();
        const f32 scale = Osu::getUIScale();
        const f32 padX = std::round(16.f * scale);
        const f32 padY = std::round(12.f * scale);
        const std::string btnText = _("+ Add / Merge");
        const f32 btnW = bodyFont->getStringWidth(btnText) + std::round(20.f * scale);
        const f32 btnH = std::round(26.f * scale);
        const f32 btnX = pos.x + size.x - padX - btnW;
        const f32 btnY = pos.y + size.y - padY - btnH;
        const vec2 m = mouse->getPos();
        return m.x >= btnX && m.x <= btnX + btnW && m.y >= btnY && m.y <= btnY + btnH;
    }

   private:
    OsuCollector::CollectionSummary collection;
    bool ready{false};
};

class OsuCollectorBeatmapRow final : public CBaseUIButton {
   public:
    OsuCollectorBeatmapRow() : CBaseUIButton(0, 0, 0, 0, "osu_collector_beatmap_row", "") {}

    void setBeatmap(const OsuCollector::CollectionBeatmap &bm, bool isOwned, bool isDownloading, bool isDownloaded) {
        this->beatmap = bm;
        this->owned = isOwned;
        this->downloading = isDownloading;
        this->downloaded = isDownloaded;
    }

    void draw() override {
        if(!this->bVisible) return;

        const vec2 pos = this->getPos();
        const vec2 size = this->getSize();
        const f32 scale = Osu::getUIScale();
        const int radius = static_cast<int>(std::round(6.f * scale));
        const bool hovered = this->isMouseInside() && this->isEnabled();

        g->setColor(hovered ? CARD_HOVER_BG : PANEL_BG);
        g->fillRoundedRect(pos, size, radius);
        g->setColor(hovered ? rgba(56, 189, 248, 170) : rgba(255, 255, 255, 24));
        g->drawRoundedRect(pos, size, radius);

        McFont *bodyFont = engine->getDefaultFont();
        if(bodyFont == nullptr) return;

        const f32 padX = std::round(14.f * scale);
        const f32 padY = std::round(8.f * scale);

        // Right status pill
        std::string pillText = _("Download");
        Color pillBg = rgb(0x0ea5e9);
        Color pillFg = TEXT_MAIN;
        if(this->owned) {
            pillText = _("Owned");
            pillBg = rgba(34, 197, 94, 48);
            pillFg = ACCENT_GREEN;
        } else if(this->downloading) {
            pillText = _("Downloading...");
            pillBg = rgba(56, 189, 248, 48);
            pillFg = ACCENT;
        } else if(this->downloaded) {
            pillText = _("Downloaded");
            pillBg = rgba(34, 197, 94, 48);
            pillFg = ACCENT_GREEN;
        }

        const f32 pillW = bodyFont->getStringWidth(pillText) + std::round(20.f * scale);
        const f32 pillH = std::round(26.f * scale);
        const f32 pillX = pos.x + size.x - padX - pillW;
        const f32 pillY = pos.y + std::round((size.y - pillH) * 0.5f);

        g->setColor(pillBg);
        g->fillRoundedRect(static_cast<int>(pillX), static_cast<int>(pillY), static_cast<int>(pillW),
                           static_cast<int>(pillH), static_cast<int>(pillH * 0.5f));
        g->setColor(pillFg);
        g->pushTransform();
        g->translate(pillX + std::round(10.f * scale), pillY + bodyFont->getHeight() + std::round(5.f * scale));
        g->drawString(bodyFont, pillText);
        g->popTransform();

        // Left: Artist - Title [Version]
        const std::string titleLine = OsuCollector::truncateAscii(
            tformat("{} - {} [{}]", this->beatmap.artist.empty() ? "Unknown" : this->beatmap.artist,
                    this->beatmap.title.empty() ? "Unknown" : this->beatmap.title,
                    this->beatmap.version.empty() ? "Normal" : this->beatmap.version),
            72);
        g->setColor(TEXT_MAIN);
        g->pushTransform();
        g->translate(pos.x + padX, pos.y + padY + bodyFont->getHeight());
        g->drawString(bodyFont, titleLine);
        g->popTransform();

        // Left line 2: by Mapper | stars* | BPM | CS AR OD
        const std::string creator = OsuCollector::truncateAscii(
            this->beatmap.creator.empty() ? "unknown" : this->beatmap.creator, 20);
        const std::string metaLine = OsuCollector::truncateAscii(
            tformat("by {}  |  {:.2f}*  |  {:.0f} BPM  |  CS{:.1f} AR{:.1f} OD{:.1f}", creator,
                    this->beatmap.stars, this->beatmap.bpm, this->beatmap.cs, this->beatmap.ar, this->beatmap.od),
            76);
        g->setColor(ACCENT);
        g->pushTransform();
        g->translate(pos.x + padX, pos.y + padY + std::round(22.f * scale) + bodyFont->getHeight());
        g->drawString(bodyFont, metaLine);
        g->popTransform();
    }

   private:
    OsuCollector::CollectionBeatmap beatmap;
    bool owned{false};
    bool downloading{false};
    bool downloaded{false};
};
}  // namespace

OsuCollectorScreen::OsuCollectorScreen() : ScreenBackable() {
    this->backButton->setVisible(false);

    this->titleLabel = new CBaseUILabel(0, 0, 0, 0, "osu_collector_title", _("osu!Collector"));
    this->titleLabel->setFont(osu->getSubTitleFont());
    this->titleLabel->setScale(1.0f);
    this->titleLabel->setTextColor(TEXT_MAIN);
    this->titleLabel->setDrawBackground(false);
    this->titleLabel->setDrawFrame(false);
    this->addBaseUIElement(this->titleLabel);

    this->backBtn = new UIButton(0, 0, 0, 0, "osu_collector_back", _("Back"));
    this->backBtn->setColor(rgb(0x243047));
    this->backBtn->setClickCallback([this] {
        soundEngine->play(osu->getSkin()->s_menu_back);
        this->onBack();
    });
    this->addBaseUIElement(this->backBtn);

    this->popularButton = new UIButton(0, 0, 0, 0, "osu_collector_popular", _("Popular"));
    this->popularButton->setColor(ACCENT);
    this->popularButton->setClickCallback([this] {
        this->feed = OsuCollector::Feed::POPULAR;
        this->searchQuery.clear();
        this->searchTextbox->clear();
        this->requestList(true);
    });
    this->addBaseUIElement(this->popularButton);

    this->recentButton = new UIButton(0, 0, 0, 0, "osu_collector_recent", _("Recent"));
    this->recentButton->setColor(PANEL_BG);
    this->recentButton->setClickCallback([this] {
        this->feed = OsuCollector::Feed::RECENT;
        this->searchQuery.clear();
        this->searchTextbox->clear();
        this->requestList(true);
    });
    this->addBaseUIElement(this->recentButton);

    this->searchButton = new UIButton(0, 0, 0, 0, "osu_collector_search_tab", _("Search"));
    this->searchButton->setColor(PANEL_BG);
    this->searchButton->setClickCallback([this] { this->requestSearch(); });
    this->addBaseUIElement(this->searchButton);

    this->searchTextbox = new CBaseUITextbox(0, 0, 0, 0, "osu_collector_search");
    this->searchTextbox->setFont(engine->getDefaultFont());
    this->searchTextbox->setBackgroundColor(rgb(0x0b0f18));
    this->searchTextbox->setFrameColor(rgba(255, 255, 255, 48));
    this->searchTextbox->setTextColor(TEXT_MAIN);
    this->addBaseUIElement(this->searchTextbox);

    this->searchSubmitButton = new UIButton(0, 0, 0, 0, "osu_collector_submit_search", _("Search"));
    this->searchSubmitButton->setColor(ACCENT);
    this->searchSubmitButton->setClickCallback([this] { this->requestSearch(); });
    this->addBaseUIElement(this->searchSubmitButton);

    this->destinationButton = new UIButton(0, 0, 0, 0, "osu_collector_destination", "");
    this->destinationButton->setColor(PANEL_BG);
    this->destinationButton->setClickCallback([this] { this->openDestinationMenu(); });
    this->addBaseUIElement(this->destinationButton);

    this->statusLabel = new CBaseUILabel(0, 0, 0, 0, "osu_collector_status", "");
    this->statusLabel->setFont(engine->getDefaultFont());
    this->statusLabel->setScale(1.0f);
    this->statusLabel->setTextColor(TEXT_MUTED);
    this->statusLabel->setDrawBackground(false);
    this->statusLabel->setDrawFrame(false);
    this->addBaseUIElement(this->statusLabel);

    this->listScrollView = new CBaseUIScrollView(0, 0, 0, 0, "osu_collector_list");
    this->listScrollView->setDrawBackground(false);
    this->listScrollView->setDrawFrame(false);
    this->listScrollView->setHorizontalScrolling(false);
    this->listScrollView->setVerticalScrolling(true);
    this->addBaseUIElement(this->listScrollView);

    this->loadMoreButton = new UIButton(0, 0, 0, 0, "osu_collector_more", _("Load more"));
    this->loadMoreButton->setColor(PANEL_BG);
    this->loadMoreButton->setClickCallback([this] { this->requestList(false); });
    this->addBaseUIElement(this->loadMoreButton);

    this->destinationMenu = new UIContextMenu(0, 0, 260, 0, "osu_collector_destinations");
    this->destinationMenu->setBackgroundColor(rgb(0x101624));
    this->destinationMenu->setFrameColor(rgba(56, 189, 248, 140));
    this->destinationMenu->setDrawsOnTop(true);
    this->destinationMenu->setClickCallback(SA::MakeDelegate<&OsuCollectorScreen::onDestinationSelected>(this));
    this->addBaseUIElement(this->destinationMenu);

    // Detail view widgets
    this->detailBackBtn = new UIButton(0, 0, 0, 0, "osu_collector_detail_back", _("<- Back to Collections"));
    this->detailBackBtn->setColor(rgb(0x243047));
    this->detailBackBtn->setClickCallback([this] {
        soundEngine->play(osu->getSkin()->s_menu_back);
        this->closeDetailView();
    });
    this->addBaseUIElement(this->detailBackBtn);

    this->detailMergeBtn = new UIButton(0, 0, 0, 0, "osu_collector_detail_merge", _("+ Add / Merge Collection"));
    this->detailMergeBtn->setColor(ACCENT_GREEN);
    this->detailMergeBtn->setClickCallback([this] { this->mergeActiveDetail(); });
    this->addBaseUIElement(this->detailMergeBtn);

    this->detailDownloadBtn = new UIButton(0, 0, 0, 0, "osu_collector_detail_download", _("Download Missing (0 sets)"));
    this->detailDownloadBtn->setColor(ACCENT);
    this->detailDownloadBtn->setClickCallback([this] { this->queueMissingDownloads(); });
    this->addBaseUIElement(this->detailDownloadBtn);

    this->detailScrollView = new CBaseUIScrollView(0, 0, 0, 0, "osu_collector_detail_list");
    this->detailScrollView->setDrawBackground(false);
    this->detailScrollView->setDrawFrame(false);
    this->detailScrollView->setHorizontalScrolling(false);
    this->detailScrollView->setVerticalScrolling(true);
    this->addBaseUIElement(this->detailScrollView);

    this->detailLoadMoreBtn = new UIButton(0, 0, 0, 0, "osu_collector_detail_more", _("Load more maps"));
    this->detailLoadMoreBtn->setColor(PANEL_BG);
    this->detailLoadMoreBtn->setClickCallback([this] { this->requestDetailMaps(false); });
    this->addBaseUIElement(this->detailLoadMoreBtn);

    this->updateModeVisibility();
    this->updateLayout();
    this->updateRows();
    this->updateStatus();
}

void OsuCollectorScreen::openFrom(UIScreen *returnTo) {
    this->returnScreen = returnTo;
    if(db != nullptr &&
       (!db->isFinished() || db->isCancelled() || !Collections::is_loaded() || !ui->getSongBrowser()->isCarouselBuilt())) {
        ui->getSongBrowser()->refreshBeatmaps(this);
    } else {
        ui->setScreen(this);
    }
}

CBaseUIContainer *OsuCollectorScreen::setVisible(bool visible) {
    UIScreen::setVisible(visible);
    this->backButton->setVisible(false);
    if(visible) {
        this->updateLayout();
        this->ensureDatabaseLoadStarted();
        if(!this->pageRequested) {
            this->pageRequested = true;
            this->requestList(true);
        }
    } else if(this->destinationMenu != nullptr) {
        this->destinationMenu->setVisible2(false);
    }
    return this;
}

void OsuCollectorScreen::ensureDatabaseLoadStarted() {
    if(db == nullptr) return;
    const bool databaseFinished = db->isFinished();
    const bool databaseCancelled = databaseFinished && db->isCancelled();
    // The database loader writes the collections-loaded flag on its worker thread. Only read that
    // flag after the atomic progress value publishes that the loader has completed.
    const bool collectionsLoaded = databaseFinished && !databaseCancelled && Collections::is_loaded();
    if(databaseFinished && !databaseCancelled && collectionsLoaded) return;

    if(db->hasLoadTask() && !databaseFinished) {
        this->databaseLoadRequested = true;
        return;
    }

    if(!this->databaseLoadRequested || (databaseFinished && (databaseCancelled || !collectionsLoaded) &&
                                        !this->databaseLoadRetried)) {
        if(this->databaseLoadRequested) this->databaseLoadRetried = true;
        this->databaseLoadRequested = true;
        db->load();
    }
    // The database loader also calls Collections::load_all(). Do not let an early Main Menu
    // import race that initialization or call save_collections before it has completed.
}

void OsuCollectorScreen::requestList(bool reset) {
    if(networkHandler == nullptr) {
        this->statusText = _("Network service is unavailable.");
        this->updateStatus();
        return;
    }
    if(reset) {
        this->nextPageCursor.clear();
        this->hasMore = false;
        this->results.clear();
    } else if(this->listLoading || !this->hasMore || this->nextPageCursor.empty()) {
        return;
    }

    this->listLoading = true;
    this->statusText = this->feed == OsuCollector::Feed::SEARCH ? _("Searching collections...") : _("Loading collections...");
    this->updateRows();
    this->updateStatus();

    const u64 requestGeneration = ++this->listRequestGeneration;
    const std::string cursor = reset ? std::string{} : this->nextPageCursor;
    const std::string url = OsuCollector::buildListUrl(this->feed, this->searchQuery, cursor, PAGE_SIZE);
    Mc::Net::RequestOptions options;
    options.timeout = 20;
    options.connect_timeout = 5;
    options.flags = Mc::Net::RequestOptions::FOLLOW_REDIRECTS;
    networkHandler->httpRequestAsync(url, std::move(options), [this, requestGeneration, reset](Mc::Net::Response response) {
        if(requestGeneration != this->listRequestGeneration) return;
        this->listLoading = false;
        if(!response.success) {
            this->statusText = response.error_msg.empty()
                                  ? tformat("Collection request failed (HTTP {}).", response.response_code)
                                  : tformat("Collection request failed: {}", response.error_msg);
            this->updateRows();
            this->updateStatus();
            return;
        }

        OsuCollector::CollectionPage page;
        std::string error;
        if(!OsuCollector::parseCollectionPage(response.text(), page, &error)) {
            this->statusText = error;
            this->updateRows();
            this->updateStatus();
            return;
        }
        OsuCollector::applyCollectionPage(this->results, page, !reset);
        this->nextPageCursor = std::move(page.nextPageCursor);
        this->hasMore = page.hasMore && !this->nextPageCursor.empty();
        this->statusText = this->results.empty() ? _("No collections found.") : "";
        this->updateRows();
        this->updateStatus();
    });
}

void OsuCollectorScreen::requestSearch() {
    const std::string query{this->searchTextbox->getText()};
    if(query.empty()) {
        this->statusText = _("Type a collection name or keyword to search.");
        this->updateStatus();
        return;
    }
    this->feed = OsuCollector::Feed::SEARCH;
    this->searchQuery = query;
    this->requestList(true);
}

void OsuCollectorScreen::requestDetail(size_t index, bool autoMerge) {
    if(index >= this->results.size() || this->detailLoading || !this->localDataReady || networkHandler == nullptr)
        return;

    const OsuCollector::CollectionSummary collection = this->results[index];
    this->pendingTargetName = this->destinationOverride.empty() ? collection.name : this->destinationOverride;
    this->pendingAutoMerge = autoMerge;
    this->detailLoading = true;
    this->statusText = autoMerge ? tformat("Loading {} for merge...", collection.name)
                                 : tformat("Loading {} details...", collection.name);
    this->updateRows();
    this->updateStatus();

    const u64 reqGen = this->detailRequestGeneration;
    Mc::Net::RequestOptions options;
    options.timeout = 30;
    options.connect_timeout = 5;
    options.flags = Mc::Net::RequestOptions::FOLLOW_REDIRECTS;
    const std::string url = OsuCollector::buildDetailUrl(collection.id);
    networkHandler->httpRequestAsync(url, std::move(options), [this, reqGen, autoMerge](Mc::Net::Response response) {
        if(!autoMerge && reqGen != this->detailRequestGeneration) return;
        if(!response.success) {
            this->detailLoading = false;
            this->statusText = response.error_msg.empty()
                                  ? tformat("Collection detail request failed (HTTP {}).", response.response_code)
                                  : tformat("Collection detail request failed: {}", response.error_msg);
            this->updateRows();
            this->updateStatus();
            return;
        }

        std::string body{response.text()};
        this->detailParsePending = true;
        this->statusText = _("Processing collection checksums...");
        this->updateStatus();
        this->detailParseFuture = Async::submit(
            [body = std::move(body)] {
                DetailParseResult result;
                result.success = OsuCollector::parseCollectionDetail(body, result.detail, &result.error);
                return result;
            },
            Lane::Background);
    });
}

void OsuCollectorScreen::openDetailView(size_t index) {
    if(index >= this->results.size()) return;
    this->viewMode = ViewMode::DETAIL;
    this->activeSummary = this->results[index];
    this->activeDetail.reset();
    this->detailMaps.clear();
    this->detailMapsCursor.clear();
    this->detailMapsHasMore = false;
    this->detailMapsLoading = false;
    this->detailOwnedCount = 0;
    this->detailMissingCount = 0;
    this->detailMissingSetIds.clear();
    ++this->detailRequestGeneration;

    this->updateModeVisibility();
    this->updateDetailRows();
    this->updateStatus();
    this->updateLayout();

    this->requestDetail(index, false);
    this->requestDetailMaps(true);
}

void OsuCollectorScreen::closeDetailView() {
    if(this->viewMode == ViewMode::BROWSE) return;
    this->viewMode = ViewMode::BROWSE;
    ++this->detailRequestGeneration;
    this->detailLoading = false;
    this->detailMapsLoading = false;
    this->updateModeVisibility();
    this->updateRows();
    this->updateStatus();
    this->updateLayout();
}

void OsuCollectorScreen::requestDetailMaps(bool reset) {
    if(networkHandler == nullptr || this->activeSummary.id.empty()) return;
    if(!reset && (this->detailMapsLoading || !this->detailMapsHasMore || this->detailMapsCursor.empty())) return;

    if(reset) {
        this->detailMaps.clear();
        this->detailMapsCursor.clear();
        this->detailMapsHasMore = false;
    }

    this->detailMapsLoading = true;
    this->updateDetailRows();

    const u64 reqGen = this->detailRequestGeneration;
    const std::string cursor = reset ? std::string{} : this->detailMapsCursor;
    const std::string url = OsuCollector::buildCollectionBeatmapsUrl(this->activeSummary.id, cursor, DETAIL_MAPS_PAGE_SIZE);
    Mc::Net::RequestOptions options;
    options.timeout = 20;
    options.connect_timeout = 5;
    options.flags = Mc::Net::RequestOptions::FOLLOW_REDIRECTS;
    networkHandler->httpRequestAsync(url, std::move(options), [this, reqGen, reset](Mc::Net::Response response) {
        if(reqGen != this->detailRequestGeneration) return;
        this->detailMapsLoading = false;
        if(!response.success) {
            this->statusText = response.error_msg.empty()
                                  ? tformat("Beatmaps request failed (HTTP {}).", response.response_code)
                                  : tformat("Beatmaps request failed: {}", response.error_msg);
            this->updateDetailRows();
            this->updateStatus();
            return;
        }

        OsuCollector::CollectionBeatmapPage page;
        std::string error;
        if(!OsuCollector::parseCollectionBeatmapsPage(response.text(), page, &error)) {
            this->statusText = error;
            this->updateDetailRows();
            this->updateStatus();
            return;
        }

        if(reset) {
            this->detailMaps = std::move(page.beatmaps);
        } else {
            this->detailMaps.insert(this->detailMaps.end(),
                                    std::make_move_iterator(page.beatmaps.begin()),
                                    std::make_move_iterator(page.beatmaps.end()));
        }
        this->detailMapsCursor = std::move(page.nextPageCursor);
        this->detailMapsHasMore = page.hasMore && !this->detailMapsCursor.empty();
        this->updateDetailRows();
        this->updateStatus();
    });
}

void OsuCollectorScreen::mergeActiveDetail() {
    if(!this->activeDetail.has_value()) {
        if(ui != nullptr && ui->getNotificationOverlay() != nullptr)
            ui->getNotificationOverlay()->addToast(_("Collection details are still loading..."), ToastClr::WARNING);
        return;
    }
    this->pendingDetail = *this->activeDetail;
    this->pendingTargetName = this->destinationOverride.empty() ? this->activeSummary.name : this->destinationOverride;
    this->pendingAutoMerge = true;
    this->applyPendingMerge();
}

void OsuCollectorScreen::queueMissingDownloads() {
    if(this->detailMissingSetIds.empty()) {
        if(ui != nullptr && ui->getNotificationOverlay() != nullptr)
            ui->getNotificationOverlay()->addToast(_("No missing beatmapsets to download."), ToastClr::INFO);
        return;
    }
    size_t added = 0;
    for(const u32 setId : this->detailMissingSetIds) {
        if(setId == 0 || this->downloadedSets.contains(setId) || this->queuedOrActiveSets.contains(setId)) continue;
        this->downloadQueue.push_back(setId);
        this->queuedOrActiveSets.emplace(setId);
        ++this->totalQueuedDownloads;
        ++added;
    }
    if(added > 0 && ui != nullptr && ui->getNotificationOverlay() != nullptr) {
        ui->getNotificationOverlay()->addToast(tformat("Queued {} beatmapsets for download.", added), ToastClr::INFO);
    }
    this->updateDetailRows();
    this->updateStatus();
}

void OsuCollectorScreen::queueBeatmapsetDownload(u32 beatmapsetId) {
    if(beatmapsetId == 0) return;
    if(this->downloadedSets.contains(beatmapsetId) || this->queuedOrActiveSets.contains(beatmapsetId)) {
        if(ui != nullptr && ui->getNotificationOverlay() != nullptr)
            ui->getNotificationOverlay()->addToast(_("Beatmapset already queued or downloaded."), ToastClr::INFO);
        return;
    }
    this->downloadQueue.push_back(beatmapsetId);
    this->queuedOrActiveSets.emplace(beatmapsetId);
    ++this->totalQueuedDownloads;
    this->updateDetailRows();
    this->updateStatus();
}

void OsuCollectorScreen::processDownloadQueue() {
    if(this->activeDownloadSetId != 0 || this->downloadQueue.empty() || networkHandler == nullptr) return;

    const u32 setId = this->downloadQueue.front();
    this->downloadQueue.pop_front();
    this->activeDownloadSetId = setId;
    this->updateDetailRows();
    this->updateStatus();

    const std::string url = fmt::format("https://catboy.best/d/{}", setId);
    Mc::Net::RequestOptions options;
    options.timeout = 60;
    options.connect_timeout = 10;
    options.flags = Mc::Net::RequestOptions::FOLLOW_REDIRECTS;
    networkHandler->httpRequestAsync(url, std::move(options), [this, setId](Mc::Net::Response response) {
        this->activeDownloadSetId = 0;
        this->queuedOrActiveSets.erase(setId);
        if(response.success && !response.body.empty()) {
            this->downloadedSets.emplace(setId);
            ++this->completedDownloads;
            if(ui != nullptr && ui->getNotificationOverlay() != nullptr) {
                ui->getNotificationOverlay()->addToast(
                    tformat("Downloaded beatmapset {} ({}/{})", setId, this->completedDownloads, this->totalQueuedDownloads),
                    ToastClr::SUCCESS);
            }
        } else if(ui != nullptr && ui->getNotificationOverlay() != nullptr) {
            ui->getNotificationOverlay()->addToast(
                tformat("Failed to download beatmapset {} (HTTP {})", setId, response.response_code), ToastClr::ERROR);
        }
        this->updateDetailRows();
        this->updateStatus();
    });
}

void OsuCollectorScreen::openDestinationMenu() {
    if(!this->localDataReady) return;
    this->destinationChoices.clear();
    this->destinationChoices.emplace_back();

    const vec2 screenSize = osu->getVirtScreenSize();
    const f32 scale = Osu::getUIScale();
    const f32 margin = 8.f * scale;
    const f32 maxMenuW = Mc::max(120.f, screenSize.x - 2.f * margin);

    const vec2 btnPos = this->destinationButton->getPos();
    const vec2 btnRel = this->destinationButton->getRelPos();
    const f32 btnH = this->destinationButton->getSize().y;
    this->destinationMenu->setPos(btnPos.x, btnPos.y + btnH + 2.f);
    this->destinationMenu->setRelPos(btnRel.x, btnRel.y + btnH + 2.f);
    this->destinationMenu->begin(static_cast<int>(Mc::min(this->destinationButton->getSize().x, maxMenuW)), false, false);
    this->destinationMenu->addButton(_("Same name (create if missing)"), 0);
    for(const auto &collection : Collections::get_loaded()) {
        this->destinationChoices.push_back(collection.get_name());
        this->destinationMenu->addButton(OsuCollector::truncateAscii(collection.get_name(), 48),
                                         static_cast<int>(this->destinationChoices.size() - 1));
    }
    this->destinationMenu->end(
        false, static_cast<UIContextMenu::EndStyle>(static_cast<u8>(UIContextMenu::EndStyle::CLAMP_BOUNDS) |
                                                    static_cast<u8>(UIContextMenu::EndStyle::STANDALONE_SCROLL)));

    const f32 clampedW = Mc::min(this->destinationMenu->getSize().x, maxMenuW);
    const f32 clampedX =
        Mc::clamp(this->destinationMenu->getPos().x, margin, Mc::max(margin, screenSize.x - margin - clampedW));
    this->destinationMenu->setSize(clampedW, this->destinationMenu->getSize().y);
    this->destinationMenu->setPos(clampedX, this->destinationMenu->getPos().y);
    this->destinationMenu->container.update_pos();
}

void OsuCollectorScreen::onDestinationSelected(std::string_view /*text*/, int id) {
    this->destinationOverride.clear();
    if(id > 0 && static_cast<size_t>(id) < this->destinationChoices.size())
        this->destinationOverride = this->destinationChoices[static_cast<size_t>(id)];
    this->updateStatus();
}

void OsuCollectorScreen::applyPendingMerge() {
    if(!this->pendingDetail.has_value() || db == nullptr || !db->isFinished() || db->isCancelled() ||
       !Collections::is_loaded())
        return;
    if(this->pendingTargetName.empty()) {
        this->detailLoading = false;
        this->pendingDetail.reset();
        this->statusText = _("The collection has no usable name.");
        this->updateStatus();
        this->updateRows();
        return;
    }
    if(this->pendingDetail->checksums.empty()) {
        this->detailLoading = false;
        this->pendingDetail.reset();
        this->statusText = _("This collection did not contain any valid beatmap checksums.");
        this->updateStatus();
        this->updateRows();
        return;
    }

    auto &destination = Collections::get_or_create_collection(this->pendingTargetName);
    Hash::flat::set<MD5Hash> locallyOwned;
    locallyOwned.reserve(this->pendingDetail->checksums.size());
    for(const MD5Hash &checksum : this->pendingDetail->checksums) {
        if(db->getBeatmapDifficulty(checksum) != nullptr) locallyOwned.emplace(checksum);
    }

    const OsuCollector::MergePlan plan =
        OsuCollector::planMerge(this->pendingDetail->checksums, destination.get_maps(), locallyOwned);
    for(const MD5Hash &checksum : plan.additions) destination.add_map(checksum);

    Collections::save_collections_async();
    if(ui != nullptr && ui->getSongBrowser() != nullptr && ui->getSongBrowser()->isCarouselBuilt())
        ui->getSongBrowser()->refreshCollections();

    const std::string summary = tformat("Added {} maps; skipped {} duplicates; {} already owned locally.",
                                        plan.additions.size(), plan.duplicates, plan.locallyOwned);
    if(ui != nullptr && ui->getNotificationOverlay() != nullptr)
        ui->getNotificationOverlay()->addToast(summary, ToastClr::SUCCESS);
    this->statusText = summary;
    if(this->pendingDetail->invalidChecksums > 0) {
        this->statusText += tformat(" {} invalid checksums were ignored.", this->pendingDetail->invalidChecksums);
    }
    this->pendingDetail.reset();
    this->detailLoading = false;
    this->updateRows();
    this->updateStatus();
}

void OsuCollectorScreen::updateRows() {
    while(this->rowButtons.size() < this->results.size()) {
        const size_t i = this->rowButtons.size();
        auto *card = new OsuCollectorCardButton();
        card->setClickCallback([this, i, card] {
            if(card->isMouseInMergePill()) {
                this->requestDetail(i, true);
            } else {
                this->openDetailView(i);
            }
        });
        this->listScrollView->container.addBaseUIElement(card);
        this->rowButtons.push_back(card);
    }

    for(size_t i = 0; i < this->rowButtons.size(); ++i) {
        auto *card = static_cast<OsuCollectorCardButton *>(this->rowButtons[i]);
        const bool visible = i < this->results.size();
        card->setVisible(visible);
        card->setEnabled(this->localDataReady && !this->detailLoading);
        if(!visible) continue;
        card->setCollection(this->results[i], this->localDataReady);
    }
    this->loadMoreButton->setVisible(this->viewMode == ViewMode::BROWSE && this->hasMore);
    this->loadMoreButton->setEnabled(this->hasMore && !this->listLoading);
    this->popularButton->setColor(this->feed == OsuCollector::Feed::POPULAR ? ACCENT : PANEL_BG);
    this->recentButton->setColor(this->feed == OsuCollector::Feed::RECENT ? ACCENT : PANEL_BG);
    this->searchButton->setColor(this->feed == OsuCollector::Feed::SEARCH ? ACCENT : PANEL_BG);
    this->popularButton->setEnabled(!this->listLoading && !this->detailLoading);
    this->recentButton->setEnabled(!this->listLoading && !this->detailLoading);
    this->searchButton->setEnabled(!this->listLoading && !this->detailLoading);
    this->searchSubmitButton->setEnabled(!this->listLoading && !this->detailLoading);
    this->destinationButton->setEnabled(this->localDataReady && !this->detailLoading);
    this->updateLayout();
}

void OsuCollectorScreen::updateDetailRows() {
    while(this->detailRowButtons.size() < this->detailMaps.size()) {
        const size_t i = this->detailRowButtons.size();
        auto *row = new OsuCollectorBeatmapRow();
        row->setClickCallback([this, i] {
            if(i >= this->detailMaps.size()) return;
            const auto &bm = this->detailMaps[i];
            const bool owned =
                db != nullptr && !bm.checksum.empty() && db->getBeatmapDifficulty(MD5Hash{bm.checksum.c_str()}) != nullptr;
            if(owned) {
                if(ui != nullptr && ui->getNotificationOverlay() != nullptr)
                    ui->getNotificationOverlay()->addToast(_("Already installed"), ToastClr::INFO);
            } else {
                this->queueBeatmapsetDownload(bm.beatmapsetId);
            }
        });
        this->detailScrollView->container.addBaseUIElement(row);
        this->detailRowButtons.push_back(row);
    }

    for(size_t i = 0; i < this->detailRowButtons.size(); ++i) {
        auto *row = static_cast<OsuCollectorBeatmapRow *>(this->detailRowButtons[i]);
        const bool visible = i < this->detailMaps.size();
        row->setVisible(visible);
        if(!visible) continue;
        const auto &bm = this->detailMaps[i];
        const bool owned =
            db != nullptr && !bm.checksum.empty() && db->getBeatmapDifficulty(MD5Hash{bm.checksum.c_str()}) != nullptr;
        const bool downloading = (this->activeDownloadSetId == bm.beatmapsetId) ||
                                 this->queuedOrActiveSets.contains(bm.beatmapsetId);
        const bool downloaded = this->downloadedSets.contains(bm.beatmapsetId);
        row->setBeatmap(bm, owned, downloading, downloaded);
        row->setEnabled(true);
    }

    this->detailDownloadBtn->setText(tformat("Download Missing ({} sets)", this->detailMissingSetIds.size()));
    this->detailDownloadBtn->setEnabled(!this->detailMissingSetIds.empty());
    this->detailMergeBtn->setEnabled(this->localDataReady && this->activeDetail.has_value());
    this->detailLoadMoreBtn->setVisible(this->viewMode == ViewMode::DETAIL && this->detailMapsHasMore);
    this->detailLoadMoreBtn->setEnabled(this->detailMapsHasMore && !this->detailMapsLoading);
    this->updateLayout();
}

void OsuCollectorScreen::updateModeVisibility() {
    const bool browse = (this->viewMode == ViewMode::BROWSE);
    this->titleLabel->setVisible(browse);
    this->backBtn->setVisible(browse);
    this->popularButton->setVisible(browse);
    this->recentButton->setVisible(browse);
    this->searchButton->setVisible(browse);
    this->searchTextbox->setVisible(browse);
    this->searchSubmitButton->setVisible(browse);
    this->listScrollView->setVisible(browse);
    this->loadMoreButton->setVisible(browse && this->hasMore);

    this->detailBackBtn->setVisible(!browse);
    this->detailMergeBtn->setVisible(!browse);
    this->detailDownloadBtn->setVisible(!browse);
    this->detailScrollView->setVisible(!browse);
    this->detailLoadMoreBtn->setVisible(!browse && this->detailMapsHasMore);
}

void OsuCollectorScreen::updateStatus() {
    if(this->destinationButton != nullptr) {
        if(!this->localDataReady) {
            this->destinationButton->setText(_("Merge into: Loading local collections..."));
        } else if(this->destinationOverride.empty()) {
            this->destinationButton->setText(_("Merge into: Same name (create if missing)"));
        } else {
            this->destinationButton->setText(OsuCollector::truncateAscii(
                tformat("Merge into: \"{}\"", OsuCollector::truncateAscii(this->destinationOverride, 36)), 52));
        }
    }
    std::string statusLine;
    if(!this->localDataReady) {
        if(db != nullptr && db->isFinished() && (db->isCancelled() || !Collections::is_loaded())) {
            statusLine = _("Local database loading failed. Imports disabled.");
        } else {
            statusLine = _("Loading local collections...");
        }
    } else if(this->statusText.empty()) {
        statusLine = tformat("{} local collections ready", Collections::get_loaded().size());
    } else {
        statusLine = this->statusText;
    }
    this->statusLabel->setTextColor(this->localDataReady ? ACCENT_GREEN : TEXT_MUTED);
    this->statusLabel->setText(OsuCollector::truncateAscii(statusLine, 80));
}

void OsuCollectorScreen::updateLayout() {
    ScreenBackable::updateLayout();
    const vec2 size = osu->getVirtScreenSize();
    const f32 scale = Osu::getUIScale();
    const OsuCollector::LayoutMetrics m = OsuCollector::computeLayout(size.x, size.y, scale);
    this->setSize(size);

    const f32 brandW = std::round(std::clamp(m.maxW * 0.19f, 130.f * scale, 185.f * scale));
    const f32 backW = std::round(std::clamp(m.maxW * 0.08f, 48.f * scale, 76.f * scale));

    this->titleLabel->setRelPos(m.padX, std::round((m.headerH - 34.f * scale) * 0.5f));
    this->titleLabel->setSize(brandW, std::round(34.f * scale));

    const f32 tabsStartX = m.padX + brandW + m.gap;
    this->popularButton->setRelPos(tabsStartX, m.tabY);
    this->popularButton->setSize(m.tabW, m.controlH);
    this->recentButton->setRelPos(tabsStartX + m.tabW + m.gap, m.tabY);
    this->recentButton->setSize(m.tabW, m.controlH);
    this->searchButton->setRelPos(tabsStartX + 2.f * (m.tabW + m.gap), m.tabY);
    this->searchButton->setSize(m.tabW, m.controlH);

    this->searchTextbox->setRelPos(m.searchX, m.tabY);
    this->searchTextbox->setSize(m.searchW, m.controlH);
    this->searchSubmitButton->setRelPos(m.searchX + m.searchW + m.gap, m.tabY);
    this->searchSubmitButton->setSize(m.submitW, m.controlH);

    this->backBtn->setRelPos(m.padX + m.maxW - backW, m.tabY);
    this->backBtn->setSize(backW, m.controlH);

    this->destinationButton->setRelPos(m.padX, m.destinationY);
    this->destinationButton->setSize(m.destinationW, m.controlH);
    this->statusLabel->setRelPos(m.statusX, m.statusY);
    this->statusLabel->setSize(m.statusW, m.statusH);

    this->listScrollView->setRelPos(m.padX, m.listY);
    this->listScrollView->setSize(m.maxW, m.listH);

    const f32 scrollbarPad = std::round(14.f * scale);
    const f32 availW = Mc::max(120.f, m.maxW - scrollbarPad);
    const u32 cols = m.columns > 0 ? m.columns : 1u;
    const f32 cardW = (cols == 2u) ? std::floor((availW - m.cardGap) * 0.5f) : availW;
    for(size_t i = 0; i < this->results.size() && i < this->rowButtons.size(); ++i) {
        const size_t col = i % cols;
        const size_t row = i / cols;
        this->rowButtons[i]->setRelPos(static_cast<f32>(col) * (cardW + m.cardGap),
                                       static_cast<f32>(row) * (m.cardH + m.cardGap));
        this->rowButtons[i]->setSize(cardW, m.cardH);
    }

    const f32 loadMoreW = std::round(std::clamp(m.maxW * 0.25f, 140.f * scale, 240.f * scale));
    this->loadMoreButton->setRelPos(m.padX + std::round((m.maxW - loadMoreW) * 0.5f), m.loadMoreY);
    this->loadMoreButton->setSize(loadMoreW, m.controlH);

    // Detail view layout
    const f32 detailBackW = std::round(std::clamp(m.maxW * 0.22f, 160.f * scale, 230.f * scale));
    this->detailBackBtn->setRelPos(m.padX, m.tabY);
    this->detailBackBtn->setSize(detailBackW, m.controlH);

    const f32 summaryCardY = m.headerH + std::round(12.f * scale);
    const f32 summaryCardH = std::round(124.f * scale);
    const f32 actionY = summaryCardY + summaryCardH - m.controlH - std::round(12.f * scale);
    if(this->viewMode == ViewMode::DETAIL) {
        const f32 actionPad = std::round(14.f * scale);
        const f32 destW = std::round(std::clamp(m.maxW * 0.38f, 180.f * scale, 380.f * scale));
        const f32 mergeW = std::round(std::clamp(m.maxW * 0.24f, 160.f * scale, 240.f * scale));
        const f32 dlW = std::round(std::clamp(m.maxW * 0.26f, 170.f * scale, 260.f * scale));
        this->destinationButton->setRelPos(m.padX + actionPad, actionY);
        this->destinationButton->setSize(destW, m.controlH);
        this->detailMergeBtn->setRelPos(m.padX + actionPad + destW + m.gap, actionY);
        this->detailMergeBtn->setSize(mergeW, m.controlH);
        this->detailDownloadBtn->setRelPos(m.padX + actionPad + destW + mergeW + m.gap * 2.f, actionY);
        this->detailDownloadBtn->setSize(dlW, m.controlH);
        this->statusLabel->setRelPos(m.padX + actionPad, summaryCardY + std::round(50.f * scale));
        this->statusLabel->setSize(m.maxW - actionPad * 2.f, std::round(24.f * scale));
    }

    const f32 detailListY = summaryCardY + summaryCardH + std::round(12.f * scale);
    const f32 detailListH = Mc::max(m.controlH, m.loadMoreY - m.gap - detailListY);
    this->detailScrollView->setRelPos(m.padX, detailListY);
    this->detailScrollView->setSize(m.maxW, detailListH);

    const f32 detailRowH = std::round(58.f * scale);
    const f32 detailRowGap = std::round(8.f * scale);
    for(size_t i = 0; i < this->detailMaps.size() && i < this->detailRowButtons.size(); ++i) {
        this->detailRowButtons[i]->setRelPos(0.f, static_cast<f32>(i) * (detailRowH + detailRowGap));
        this->detailRowButtons[i]->setSize(availW, detailRowH);
    }

    this->detailLoadMoreBtn->setRelPos(m.padX + std::round((m.maxW - loadMoreW) * 0.5f), m.loadMoreY);
    this->detailLoadMoreBtn->setSize(loadMoreW, m.controlH);

    this->update_pos();
    this->listScrollView->container.update_pos();
    this->listScrollView->setScrollSizeToContent(static_cast<int>(std::round(8.f * scale)));
    this->detailScrollView->container.update_pos();
    this->detailScrollView->setScrollSizeToContent(static_cast<int>(std::round(8.f * scale)));
}

void OsuCollectorScreen::onBack() { ui->setScreen(this->returnScreen != nullptr ? this->returnScreen : ui->getMainMenu()); }

void OsuCollectorScreen::draw() {
    if(!this->bVisible) return;
    const vec2 size = osu->getVirtScreenSize();
    const f32 scale = Osu::getUIScale();
    const f32 headerH = std::round(60.f * scale);
    g->setColor(SCREEN_BG);
    g->fillRectf(Graphics::FillRectOptions{.x = 0.f, .y = 0.f, .width = size.x, .height = size.y});
    g->setColor(HEADER_BG);
    g->fillRectf(Graphics::FillRectOptions{.x = 0.f, .y = 0.f, .width = size.x, .height = headerH});
    g->setColor(rgba(56, 189, 248, 80));
    g->fillRectf(Graphics::FillRectOptions{.x = 0.f, .y = headerH - 1.f, .width = size.x, .height = 1.f});

    if(this->viewMode == ViewMode::DETAIL) {
        const OsuCollector::LayoutMetrics m = OsuCollector::computeLayout(size.x, size.y, scale);
        McFont *titleFont = osu->getSubTitleFont();
        McFont *bodyFont = engine->getDefaultFont();
        if(titleFont != nullptr && bodyFont != nullptr) {
            const f32 detailBackW = std::round(std::clamp(m.maxW * 0.22f, 160.f * scale, 230.f * scale));
            const f32 titleX = m.padX + detailBackW + m.gap * 2.f;
            const std::string title = OsuCollector::truncateAscii(this->activeSummary.name, 48);
            g->setColor(TEXT_MAIN);
            g->pushTransform();
            g->translate(titleX, std::round((headerH + titleFont->getHeight() * 0.7f) * 0.5f));
            g->drawString(titleFont, title);
            g->popTransform();

            const std::string likesText = tformat("{} likes", this->activeSummary.favourites);
            const f32 likesW = bodyFont->getStringWidth(likesText) + std::round(16.f * scale);
            const f32 pillH = std::round(22.f * scale);
            const f32 likesX = m.padX + m.maxW - likesW;
            const f32 likesY = std::round((headerH - pillH) * 0.5f);
            g->setColor(rgba(236, 72, 153, 38));
            g->fillRoundedRect(static_cast<int>(likesX), static_cast<int>(likesY), static_cast<int>(likesW),
                               static_cast<int>(pillH), static_cast<int>(pillH * 0.5f));
            g->setColor(rgb(0xf472b6));
            g->pushTransform();
            g->translate(likesX + std::round(8.f * scale), likesY + bodyFont->getHeight() + std::round(3.f * scale));
            g->drawString(bodyFont, likesText);
            g->popTransform();

            // Summary & Actions card
            const f32 summaryCardY = m.headerH + std::round(12.f * scale);
            const f32 summaryCardH = std::round(124.f * scale);
            g->setColor(PANEL_BG);
            g->fillRoundedRect(static_cast<int>(m.padX), static_cast<int>(summaryCardY), static_cast<int>(m.maxW),
                               static_cast<int>(summaryCardH), static_cast<int>(std::round(8.f * scale)));
            g->setColor(rgba(255, 255, 255, 28));
            g->drawRoundedRect(static_cast<int>(m.padX), static_cast<int>(summaryCardY), static_cast<int>(m.maxW),
                               static_cast<int>(summaryCardH), static_cast<int>(std::round(8.f * scale)));

            const f32 cardPadX = m.padX + std::round(14.f * scale);
            const std::string uploader = OsuCollector::truncateAscii(
                this->activeSummary.uploader.empty() ? "unknown" : this->activeSummary.uploader, 24);
            const std::string statsLine =
                this->activeDetail.has_value()
                    ? tformat("by {}  |  {} maps  |  {} owned locally  |  {} missing", uploader,
                              this->activeDetail->checksums.size(), this->detailOwnedCount, this->detailMissingCount)
                    : tformat("by {}  |  {} maps  |  Loading ownership...", uploader, this->activeSummary.beatmapCount);
            g->setColor(ACCENT);
            g->pushTransform();
            g->translate(cardPadX, summaryCardY + std::round(12.f * scale) + bodyFont->getHeight());
            g->drawString(bodyFont, statsLine);
            g->popTransform();

            if(!this->activeSummary.description.empty()) {
                const std::string desc = OsuCollector::truncateAscii(this->activeSummary.description, 110);
                g->setColor(TEXT_MUTED);
                g->pushTransform();
                g->translate(cardPadX, summaryCardY + std::round(32.f * scale) + bodyFont->getHeight());
                g->drawString(bodyFont, desc);
                g->popTransform();
            }
        }
    }

    ScreenBackable::draw();
}

void OsuCollectorScreen::tick() {
    ScreenBackable::tick();
    if(!this->bVisible) return;
    this->ensureDatabaseLoadStarted();

    if(!this->localDataReady && db != nullptr) {
        db->update();
    }

    const bool ready = db != nullptr && db->isFinished() && !db->isCancelled() && Collections::is_loaded();
    if(ready != this->localDataReady) {
        this->localDataReady = ready;
        this->updateRows();
        this->updateStatus();
    }

    if(this->detailParsePending && this->detailParseFuture.valid() && this->detailParseFuture.is_ready()) {
        this->detailParsePending = false;
        DetailParseResult result = this->detailParseFuture.get();
        if(!result.success) {
            this->detailLoading = false;
            this->statusText = result.error;
            this->updateRows();
            this->updateStatus();
        } else if(this->pendingAutoMerge) {
            this->pendingDetail = std::move(result.detail);
            if(this->pendingDetail->name.empty()) this->pendingDetail->name = this->pendingTargetName;
        } else {
            this->detailLoading = false;
            this->activeDetail = std::move(result.detail);
            this->detailOwnedCount = 0;
            this->detailMissingCount = 0;
            this->detailMissingSetIds.clear();
            if(db != nullptr) {
                for(const MD5Hash &cs : this->activeDetail->checksums) {
                    if(db->getBeatmapDifficulty(cs) != nullptr) {
                        ++this->detailOwnedCount;
                    } else {
                        ++this->detailMissingCount;
                    }
                }
                this->detailMissingSetIds = this->activeDetail->beatmapsetIds;
            }
            this->statusText = tformat("Loaded {} ({} maps).", this->activeSummary.name,
                                       this->activeDetail->checksums.size());
            this->updateDetailRows();
            this->updateStatus();
        }
    }
    this->applyPendingMerge();
    this->processDownloadQueue();

    if(this->searchTextbox->hitEnter()) this->requestSearch();
}

void OsuCollectorScreen::updateInput(CBaseUIEventCtx &c) {
    if(!this->bVisible) return;
    ScreenBackable::updateInput(c);
}

void OsuCollectorScreen::onKeyDown(KeyboardEvent &key) {
    if(!this->bVisible) return;
    if(key == KEY_ESCAPE) {
        if(this->destinationMenu != nullptr && this->destinationMenu->isVisible()) {
            this->destinationMenu->setVisible2(false);
        } else if(this->viewMode == ViewMode::DETAIL) {
            this->closeDetailView();
        } else {
            this->onBack();
        }
        key.consume();
        return;
    }
    ScreenBackable::onKeyDown(key);
}
