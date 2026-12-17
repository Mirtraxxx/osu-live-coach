#include "OsuCollectorScreen.h"

#include "AsyncPool.h"
#include "Collections.h"
#include "CBaseUILabel.h"
#include "CBaseUITextbox.h"
#include "Database.h"
#include "Font.h"
#include "Graphics.h"
#include "i18n.h"
#include "MainMenu.h"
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
constexpr Color PANEL_BG{rgb(0x111a2a)};
constexpr Color TEXT_MAIN{rgb(0xeef2ff)};
constexpr Color TEXT_MUTED{rgb(0x91a0b8)};
constexpr Color ACCENT{rgb(0x38bdf8)};
}  // namespace

OsuCollectorScreen::OsuCollectorScreen() : ScreenBackable() {
    this->backButton->setVisible(false);

    this->titleLabel = new CBaseUILabel(0, 0, 0, 0, "osu_collector_title", _("osu!Collector"));
    this->titleLabel->setFont(osu->getSongBrowserFontBold());
    this->titleLabel->setScale(1.25f);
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
    this->searchTextbox->setFont(osu->getSongBrowserFont());
    this->searchTextbox->setBackgroundColor(rgb(0x101624));
    this->searchTextbox->setFrameColor(rgba(255, 255, 255, 48));
    this->searchTextbox->setTextColor(TEXT_MAIN);
    this->addBaseUIElement(this->searchTextbox);

    this->searchSubmitButton = new UIButton(0, 0, 0, 0, "osu_collector_submit_search", _("Go"));
    this->searchSubmitButton->setColor(ACCENT);
    this->searchSubmitButton->setClickCallback([this] { this->requestSearch(); });
    this->addBaseUIElement(this->searchSubmitButton);

    this->destinationButton = new UIButton(0, 0, 0, 0, "osu_collector_destination", "");
    this->destinationButton->setColor(PANEL_BG);
    this->destinationButton->setClickCallback([this] { this->openDestinationMenu(); });
    this->addBaseUIElement(this->destinationButton);

    this->statusLabel = new CBaseUILabel(0, 0, 0, 0, "osu_collector_status", "");
    this->statusLabel->setFont(osu->getSongBrowserFont());
    this->statusLabel->setScale(0.85f);
    this->statusLabel->setTextColor(TEXT_MUTED);
    this->statusLabel->setDrawBackground(false);
    this->statusLabel->setDrawFrame(false);
    this->addBaseUIElement(this->statusLabel);

    for(size_t i = 0; i < this->rowButtons.size(); ++i) {
        this->rowButtons[i] = new UIButton(0, 0, 0, 0, fmt::format("osu_collector_row_{:d}", i), "");
        this->rowButtons[i]->setColor(PANEL_BG);
        this->rowButtons[i]->setClickCallback([this, i] { this->requestDetail(i); });
        this->addBaseUIElement(this->rowButtons[i]);
    }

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

    this->updateLayout();
    this->updateRows();
    this->updateStatus();
}

void OsuCollectorScreen::openFrom(UIScreen *returnTo) {
    this->returnScreen = returnTo;
    ui->setScreen(this);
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
    const std::string url = OsuCollector::buildListUrl(this->feed, this->searchQuery, cursor, ROW_COUNT);
    Mc::Net::RequestOptions options;
    options.timeout = 20;
    options.connect_timeout = 5;
    options.flags = Mc::Net::RequestOptions::FOLLOW_REDIRECTS;
    networkHandler->httpRequestAsync(url, std::move(options), [this, requestGeneration](Mc::Net::Response response) {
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
        this->results = std::move(page.collections);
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

void OsuCollectorScreen::requestDetail(size_t index) {
    if(index >= this->results.size() || this->detailLoading || !this->localDataReady || networkHandler == nullptr)
        return;

    const OsuCollector::CollectionSummary collection = this->results[index];
    this->pendingTargetName = this->destinationOverride.empty() ? collection.name : this->destinationOverride;
    this->detailLoading = true;
    this->statusText = tformat("Loading {} for merge...", collection.name);
    this->updateRows();
    this->updateStatus();

    Mc::Net::RequestOptions options;
    options.timeout = 30;
    options.connect_timeout = 5;
    options.flags = Mc::Net::RequestOptions::FOLLOW_REDIRECTS;
    const std::string url = OsuCollector::buildDetailUrl(collection.id);
    networkHandler->httpRequestAsync(url, std::move(options), [this](Mc::Net::Response response) {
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

void OsuCollectorScreen::openDestinationMenu() {
    if(!this->localDataReady) return;
    this->destinationChoices.clear();
    this->destinationChoices.emplace_back();

    const vec2 btnPos = this->destinationButton->getPos();
    const vec2 btnRel = this->destinationButton->getRelPos();
    const f32 btnH = this->destinationButton->getSize().y;
    this->destinationMenu->setPos(btnPos.x, btnPos.y + btnH + 2.f);
    this->destinationMenu->setRelPos(btnRel.x, btnRel.y + btnH + 2.f);
    this->destinationMenu->begin(static_cast<int>(this->destinationButton->getSize().x), false, false);
    this->destinationMenu->addButton(_("Same name (create if missing)"), 0);
    for(const auto &collection : Collections::get_loaded()) {
        this->destinationChoices.push_back(collection.get_name());
        this->destinationMenu->addButton(collection.get_name(), static_cast<int>(this->destinationChoices.size() - 1));
    }
    this->destinationMenu->end(false, true);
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
    for(size_t i = 0; i < this->rowButtons.size(); ++i) {
        UIButton *button = this->rowButtons[i];
        const bool visible = i < this->results.size();
        button->setVisible(visible);
        button->setEnabled(this->localDataReady && !this->detailLoading);
        if(!visible) continue;

        const auto &collection = this->results[i];
        const std::string uploader =
            collection.uploader.empty() ? std::string{_("unknown uploader")} : collection.uploader;
        button->setText(tformat("Add / Merge | {} | {} maps | by {} | {} likes", collection.name,
                                collection.beatmapCount, uploader, collection.favourites));
        button->setColor(this->localDataReady ? PANEL_BG : rgb(0x20242b));
    }
    this->loadMoreButton->setVisible(this->hasMore);
    this->loadMoreButton->setEnabled(this->hasMore && !this->listLoading);
    this->popularButton->setColor(this->feed == OsuCollector::Feed::POPULAR ? ACCENT : PANEL_BG);
    this->recentButton->setColor(this->feed == OsuCollector::Feed::RECENT ? ACCENT : PANEL_BG);
    this->searchButton->setColor(this->feed == OsuCollector::Feed::SEARCH ? ACCENT : PANEL_BG);
    this->popularButton->setEnabled(!this->listLoading && !this->detailLoading);
    this->recentButton->setEnabled(!this->listLoading && !this->detailLoading);
    this->searchButton->setEnabled(!this->listLoading && !this->detailLoading);
    this->searchSubmitButton->setEnabled(!this->listLoading && !this->detailLoading);
    this->destinationButton->setEnabled(this->localDataReady && !this->detailLoading);
}

void OsuCollectorScreen::updateStatus() {
    if(this->destinationButton != nullptr) {
        if(!this->localDataReady) {
            this->destinationButton->setText(_("Destination: Loading local collections..."));
        } else if(this->destinationOverride.empty()) {
            this->destinationButton->setText(_("Destination: Same name (create if missing)  [Click to choose]"));
        } else {
            this->destinationButton->setText(
                tformat("Destination: Merge into \"{}\"  [Click to change]", this->destinationOverride));
        }
    }
    if(!this->localDataReady) {
        if(db != nullptr && db->isFinished() && (db->isCancelled() || !Collections::is_loaded())) {
            this->statusLabel->setText(_("Local database loading did not complete. Imports stay disabled until collections load."));
        } else {
            this->statusLabel->setText(_("Loading the local song library and collections... imports are disabled until this finishes."));
        }
    } else if(this->statusText.empty()) {
        this->statusLabel->setText(
            tformat("Destination: {}{} | {} local collections",
                    this->destinationOverride.empty() ? std::string_view{_("same name")}
                                                      : std::string_view{this->destinationOverride},
                    this->destinationOverride.empty() ? std::string_view{_(" (create if missing)")}
                                                      : std::string_view{""},
                    Collections::get_loaded().size()));
    } else {
        this->statusLabel->setText(tformat("{} | {}", this->statusText,
                                           this->localDataReady ? _("Local collections ready") : _("Loading local collections")));
    }
}

void OsuCollectorScreen::updateLayout() {
    ScreenBackable::updateLayout();
    const vec2 size = osu->getVirtScreenSize();
    const f32 scale = Osu::getUIScale();
    const f32 maxW = Mc::min(size.x - 40.f * scale, 1180.f * scale);
    const f32 padX = std::round((size.x - maxW) * 0.5f);
    const f32 gap = std::round(8.f * scale);
    const f32 controlH = std::round(36.f * scale);
    const f32 headerH = std::round(60.f * scale);
    this->setSize(size);

    this->titleLabel->setRelPos(padX, std::round(11.f * scale));
    this->titleLabel->setSize(maxW - 120.f * scale, std::round(38.f * scale));
    this->backBtn->setRelPos(padX + maxW - 104.f * scale, std::round((headerH - controlH) * 0.5f));
    this->backBtn->setSize(104.f * scale, controlH);

    const f32 tabY = headerH + std::round(14.f * scale);
    const f32 tabW = std::round(110.f * scale);
    this->popularButton->setRelPos(padX, tabY);
    this->popularButton->setSize(tabW, controlH);
    this->recentButton->setRelPos(padX + tabW + gap, tabY);
    this->recentButton->setSize(tabW, controlH);
    this->searchButton->setRelPos(padX + 2.f * (tabW + gap), tabY);
    this->searchButton->setSize(tabW, controlH);

    const f32 searchX = padX + 3.f * (tabW + gap) + gap;
    const f32 submitW = std::round(82.f * scale);
    const f32 searchW = Mc::max(140.f * scale, padX + maxW - searchX - submitW - gap);
    this->searchTextbox->setRelPos(searchX, tabY);
    this->searchTextbox->setSize(searchW, controlH);
    this->searchSubmitButton->setRelPos(padX + maxW - submitW, tabY);
    this->searchSubmitButton->setSize(submitW, controlH);

    const f32 destinationY = tabY + controlH + std::round(10.f * scale);
    this->destinationButton->setRelPos(padX, destinationY);
    this->destinationButton->setSize(maxW, controlH);
    this->statusLabel->setRelPos(padX, destinationY + controlH + std::round(6.f * scale));
    this->statusLabel->setSize(maxW, std::round(24.f * scale));

    const f32 rowsY = destinationY + controlH + std::round(36.f * scale);
    const f32 bottomSpace = controlH + std::round(24.f * scale);
    const f32 rowH = std::round(
        Mc::clamp((size.y - rowsY - bottomSpace - gap * (ROW_COUNT - 1)) / ROW_COUNT, 36.f * scale, 54.f * scale));
    for(size_t i = 0; i < this->rowButtons.size(); ++i) {
        this->rowButtons[i]->setRelPos(padX, rowsY + static_cast<f32>(i) * (rowH + gap));
        this->rowButtons[i]->setSize(maxW, rowH);
    }
    this->loadMoreButton->setRelPos(padX, rowsY + static_cast<f32>(ROW_COUNT) * (rowH + gap) + std::round(4.f * scale));
    this->loadMoreButton->setSize(maxW, controlH);

    this->update_pos();
}

void OsuCollectorScreen::onBack() { ui->setScreen(this->returnScreen != nullptr ? this->returnScreen : ui->getMainMenu()); }

void OsuCollectorScreen::draw() {
    if(!this->bVisible) return;
    const vec2 size = osu->getVirtScreenSize();
    const f32 scale = Osu::getUIScale();
    const f32 headerH = std::round(60.f * scale);
    g->setColor(SCREEN_BG);
    g->fillRectf(Graphics::FillRectOptions{.x = 0.f, .y = 0.f, .width = size.x, .height = size.y});
    g->setColor(rgba(17, 26, 42, 235));
    g->fillRectf(Graphics::FillRectOptions{.x = 0.f, .y = 0.f, .width = size.x, .height = headerH});
    g->setColor(rgba(56, 189, 248, 70));
    g->fillRectf(Graphics::FillRectOptions{.x = 0.f, .y = headerH - 1.f, .width = size.x, .height = 1.f});
    ScreenBackable::draw();
}

void OsuCollectorScreen::tick() {
    ScreenBackable::tick();
    if(!this->bVisible) return;
    this->ensureDatabaseLoadStarted();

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
        } else {
            this->pendingDetail = std::move(result.detail);
            if(this->pendingDetail->name.empty()) this->pendingDetail->name = this->pendingTargetName;
        }
    }
    this->applyPendingMerge();

    if(this->searchTextbox->hitEnter()) this->requestSearch();
}

void OsuCollectorScreen::updateInput(CBaseUIEventCtx &c) {
    if(!this->bVisible) return;
    ScreenBackable::updateInput(c);
}
