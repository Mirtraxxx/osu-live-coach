#include "OsuCollectorScreen.h"
#include "Themes/ThemeManager.h"
#include "Themes/Lazer/LazerToolbar.h"

#include "AsyncPool.h"
#include "BeatmapInstaller.h"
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
#include "ResourceManager.h"
#include "Skin.h"
#include "SongBrowser/SongBrowser.h"
#include "SoundEngine.h"
#include "UIButton.h"
#include "UIBackButton.h"
#include "UI.h"
#include "UIContextMenu.h"

#include <fmt/format.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <string>

namespace {
constexpr Color SCREEN_BG{rgb(18, 24, 38)};       // #121826
constexpr Color HEADER_BG{rgb(18, 24, 38)};       // #121826
constexpr Color PANEL_BG{rgb(30, 38, 56)};        // #1E2638
constexpr Color CHART_BG{rgb(9, 13, 22)};         // #090D16
constexpr Color CARD_HOVER_BG{rgb(38, 49, 72)};   // #263148
constexpr Color BORDER_COL{rgb(42, 53, 77)};      // #2A354D
constexpr Color ZERO_BAR_COL{rgb(43, 51, 69)};    // #2B3345
constexpr Color TEXT_MAIN{rgb(0xeef2ff)};
constexpr Color TEXT_MUTED{rgb(0x91a0b8)};
constexpr Color ACCENT{rgb(0x38bdf8)};
constexpr Color ACCENT_PINK{rgb(0xec4899)};
constexpr Color ACCENT_GREEN{rgb(0x22c55e)};
constexpr Color ACCENT_RED{rgb(0xef4444)};
constexpr Color LAZER_PANEL_BG{rgb(0x282332)};
constexpr Color LAZER_PANEL_HOVER{rgb(0x372D44)};
constexpr Color LAZER_PANEL_BORDER{rgb(0x3F354C)};

McFont *collectorBodyFont() {
    if(ThemeManager::isLazer() && resourceManager) {
        if(McFont *f = resourceManager->getFont("FONT_LAZER_COLLECTOR_BODY")) return f;
        const int dpi = static_cast<int>(std::round(Osu::getUIScale() * 96.f));
        if(McFont *f = resourceManager->loadFont("SourceSansPro-Regular", "FONT_LAZER_COLLECTOR_BODY", 14, true, dpi)) {
            return f;
        }
    }
    return engine->getDefaultFont();
}

McFont *collectorHeadingFont() {
    if(ThemeManager::isLazer() && resourceManager) {
        if(McFont *f = resourceManager->getFont("FONT_LAZER_COLLECTOR_HEADING")) return f;
        const int dpi = static_cast<int>(std::round(Osu::getUIScale() * 96.f));
        if(McFont *f =
               resourceManager->loadFont("SourceSansPro-Semibold", "FONT_LAZER_COLLECTOR_HEADING", 21, true, dpi)) {
            return f;
        }
    }
    return osu->getSubTitleFont();
}

constexpr std::array<Color, 10> STAR_COLORS = {{
    rgb(0x66FF91),  // 1*
    rgb(0x4FC0FF),  // 2*
    rgb(0xF6F05C),  // 3*
    rgb(0xFF8068),  // 4*
    rgb(0xFF4E6F),  // 5*
    rgb(0xA558B3),  // 6*
    rgb(0x6563DE),  // 7*
    rgb(0xFFFFFF),  // 8*
    rgb(0xE2E8F0),  // 9*
    rgb(0xCBD5E1),  // 10*
}};

[[nodiscard]] Color starColorForRating(f32 stars) {
    const int idx = std::clamp(static_cast<int>(std::floor(stars)) - 1, 0, 9);
    return STAR_COLORS[static_cast<size_t>(idx)];
}

[[nodiscard]] bool containsCaseInsensitiveAscii(std::string_view haystack, std::string_view needle) {
    if(needle.empty()) return true;
    if(haystack.size() < needle.size()) return false;
    for(size_t i = 0; i <= haystack.size() - needle.size(); ++i) {
        bool match = true;
        for(size_t j = 0; j < needle.size(); ++j) {
            const unsigned char a = static_cast<unsigned char>(haystack[i + j]);
            const unsigned char b = static_cast<unsigned char>(needle[j]);
            if(std::tolower(a) != std::tolower(b)) {
                match = false;
                break;
            }
        }
        if(match) return true;
    }
    return false;
}

[[nodiscard]] std::string truncateToWidth(McFont *font, std::string_view text, f32 maxWidth) {
    if(font == nullptr || maxWidth <= 8.f) return {};
    std::string full{text};
    if(font->getStringWidth(full) <= maxWidth) return full;
    const f32 ellipsisW = font->getStringWidth("...");
    if(ellipsisW >= maxWidth) return "...";
    size_t lo = 0;
    size_t hi = full.size();
    while(lo < hi) {
        const size_t mid = lo + (hi - lo + 1) / 2;
        if(font->getStringWidth(full.substr(0, mid)) + ellipsisW <= maxWidth) {
            lo = mid;
        } else {
            hi = mid - 1;
        }
    }
    return full.substr(0, lo) + "...";
}

void drawDifficultySpreadChart(f32 x, f32 y, f32 w, f32 h, const std::array<u32, 10> &spread, f32 scale,
                               std::string_view caption) {
    g->setColor(ThemeManager::isLazer() ? rgb(0x181522) : CHART_BG);
    g->fillRoundedRect(static_cast<int>(x), static_cast<int>(y), static_cast<int>(w), static_cast<int>(h),
                       static_cast<int>(std::round(6.f * scale)));

    McFont *font = engine->getDefaultFont();
    if(font == nullptr) return;

    u32 maxVal = 1;
    for(const u32 v : spread) {
        if(v > maxVal) maxVal = v;
    }

    const f32 padX = std::round(10.f * scale);
    const f32 topPad = std::round(8.f * scale);
    const f32 labelGap = std::round(4.f * scale);
    const f32 labelH = std::round(15.f * scale);
    const f32 captionH = caption.empty() ? 0.f : std::round(16.f * scale);
    const f32 barsY = y + topPad;
    const f32 barsH = std::max(8.f * scale, h - topPad - labelGap - labelH - captionH - std::round(4.f * scale));
    const f32 availW = std::max(20.f, w - padX * 2.f);
    const f32 slotW = availW / 10.f;
    const f32 barW = std::max(4.f * scale, slotW - std::round(6.f * scale));

    for(size_t i = 0; i < 10; ++i) {
        const f32 bx = x + padX + static_cast<f32>(i) * slotW + (slotW - barW) * 0.5f;
        const u32 val = spread[i];
        const f32 frac = static_cast<f32>(val) / static_cast<f32>(maxVal);
        const f32 bh = (val == 0) ? std::max(2.f, 3.f * scale) : std::max(4.f * scale, frac * barsH);
        const f32 by = barsY + (barsH - bh);

        g->setColor(val == 0 ? ZERO_BAR_COL : STAR_COLORS[i]);
        g->fillRect(static_cast<int>(bx), static_cast<int>(by), static_cast<int>(barW), static_cast<int>(bh));

        const std::string lbl = std::to_string(i + 1);
        const f32 lw = font->getStringWidth(lbl);
        g->setColor(TEXT_MUTED);
        g->pushTransform();
        g->translate(bx + (barW - lw) * 0.5f, barsY + barsH + labelGap + font->getHeight());
        g->drawString(font, lbl);
        g->popTransform();
    }

    if(!caption.empty()) {
        const std::string capStr(caption);
        const f32 cw = font->getStringWidth(capStr);
        g->setColor(TEXT_MUTED);
        g->pushTransform();
        g->translate(x + (w - cw) * 0.5f, y + h - std::round(4.f * scale));
        g->drawString(font, capStr);
        g->popTransform();
    }
}

void drawBpmSpreadChart(f32 x, f32 y, f32 w, f32 h, const std::array<u32, 16> &spread, f32 scale,
                        std::string_view caption) {
    g->setColor(CHART_BG);
    g->fillRoundedRect(static_cast<int>(x), static_cast<int>(y), static_cast<int>(w), static_cast<int>(h),
                       static_cast<int>(std::round(6.f * scale)));

    McFont *font = engine->getDefaultFont();
    if(font == nullptr) return;

    u32 maxVal = 1;
    for(const u32 v : spread) {
        if(v > maxVal) maxVal = v;
    }

    const f32 padX = std::round(10.f * scale);
    const f32 topPad = std::round(8.f * scale);
    const f32 labelGap = std::round(4.f * scale);
    const f32 labelH = std::round(15.f * scale);
    const f32 captionH = caption.empty() ? 0.f : std::round(16.f * scale);
    const f32 barsY = y + topPad;
    const f32 barsH = std::max(8.f * scale, h - topPad - labelGap - labelH - captionH - std::round(4.f * scale));
    const f32 availW = std::max(20.f, w - padX * 2.f);
    const f32 slotW = availW / 16.f;
    const f32 barW = std::max(3.f * scale, slotW - std::round(5.f * scale));

    for(size_t i = 0; i < 16; ++i) {
        const f32 bx = x + padX + static_cast<f32>(i) * slotW + (slotW - barW) * 0.5f;
        const u32 val = spread[i];
        const f32 frac = static_cast<f32>(val) / static_cast<f32>(maxVal);
        const f32 bh = (val == 0) ? std::max(2.f, 3.f * scale) : std::max(4.f * scale, frac * barsH);
        const f32 by = barsY + (barsH - bh);

        g->setColor(val == 0 ? ZERO_BAR_COL : ACCENT);
        g->fillRect(static_cast<int>(bx), static_cast<int>(by), static_cast<int>(barW), static_cast<int>(bh));

        if(i % 2 == 0 || i == 15) {
            const std::string lbl = std::to_string(150 + i * 10);
            const f32 lw = font->getStringWidth(lbl);
            g->setColor(TEXT_MUTED);
            g->pushTransform();
            g->translate(bx + (barW - lw) * 0.5f, barsY + barsH + labelGap + font->getHeight());
            g->drawString(font, lbl);
            g->popTransform();
        }
    }

    if(!caption.empty()) {
        const std::string capStr(caption);
        const f32 cw = font->getStringWidth(capStr);
        g->setColor(TEXT_MUTED);
        g->pushTransform();
        g->translate(x + (w - cw) * 0.5f, y + h - std::round(4.f * scale));
        g->drawString(font, capStr);
        g->popTransform();
    }
}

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

        const bool lazer = ThemeManager::isLazer();
        g->setColor(lazer ? (hovered ? LAZER_PANEL_HOVER : LAZER_PANEL_BG) : (hovered ? CARD_HOVER_BG : PANEL_BG));
        g->fillRoundedRect(pos, size, radius);

        g->setColor(lazer ? (hovered ? rgb(0xCE78AB) : LAZER_PANEL_BORDER)
                          : (hovered ? rgba(56, 189, 248, 190) : BORDER_COL));
        g->drawRoundedRect(pos, size, radius);

        McFont *bodyFont = collectorBodyFont();
        if(bodyFont == nullptr) return;

        const f32 padX = std::round(12.f * scale);
        const f32 padY = std::round(10.f * scale);
        const f32 innerW = std::max(40.f, size.x - padX * 2.f);

        // 1. Top dark box (#090D16): 10-bar difficulty spread histogram
        const f32 chartH = std::round(78.f * scale);
        drawDifficultySpreadChart(pos.x + padX, pos.y + padY, innerW, chartH,
                                  this->collection.difficultySpread, scale, "difficulty spread");

        // 2. Stats row: compact mode counts on left + likes on right
        const f32 statsY = pos.y + padY + chartH + std::round(8.f * scale);
        std::string modeSummary;
        auto appendMode = [&](std::string_view tag, u32 cnt) {
            if(cnt == 0) return;
            if(!modeSummary.empty()) modeSummary.append("  ");
            modeSummary.append(fmt::format("{} {}", tag, cnt));
        };
        appendMode("STD", this->collection.osuCount);
        appendMode("TK", this->collection.taikoCount);
        appendMode("MN", this->collection.maniaCount);
        appendMode("CTB", this->collection.fruitsCount);
        if(modeSummary.empty()) {
            modeSummary = tformat("{} maps", this->collection.beatmapCount);
        }

        const std::string likesText = tformat("{} likes", this->collection.favourites);
        const f32 likesW = bodyFont->getStringWidth(likesText);
        const f32 likesX = pos.x + size.x - padX - likesW;
        const f32 modeMaxW = std::max(24.f, likesX - (pos.x + padX) - std::round(10.f * scale));

        g->setColor(TEXT_MUTED);
        g->pushTransform();
        g->translate(pos.x + padX, statsY + bodyFont->getHeight());
        g->drawString(bodyFont, truncateToWidth(bodyFont, modeSummary, modeMaxW));
        g->popTransform();

        g->setColor(rgb(0xf472b6));
        g->pushTransform();
        g->translate(likesX, statsY + bodyFont->getHeight());
        g->drawString(bodyFont, likesText);
        g->popTransform();

        // 3. Title + 1-line description
        const f32 titleY = statsY + std::round(22.f * scale);
        const std::string titleText = truncateToWidth(bodyFont, this->collection.name, innerW);
        g->setColor(TEXT_MAIN);
        g->pushTransform();
        g->translate(pos.x + padX, titleY + bodyFont->getHeight());
        g->drawString(bodyFont, titleText);
        g->popTransform();

        const f32 descY = titleY + std::round(20.f * scale);
        const std::string desc = this->collection.description.empty()
                                     ? std::string("no description")
                                     : truncateToWidth(bodyFont, this->collection.description, innerW);
        g->setColor(TEXT_MUTED);
        g->pushTransform();
        g->translate(pos.x + padX, descY + bodyFont->getHeight());
        g->drawString(bodyFont, desc);
        g->popTransform();

        // 4. Footer: uploader + #rank on left, + Add / Merge pill on right
        const std::string btnText = _("+ Add / Merge");
        const f32 btnW = bodyFont->getStringWidth(btnText) + std::round(18.f * scale);
        const f32 btnH = std::round(26.f * scale);
        const f32 btnX = pos.x + size.x - padX - btnW;
        const f32 btnY = pos.y + size.y - padY - btnH;

        const std::string rawUploader =
            this->collection.uploader.empty() ? std::string{_("unknown")} : this->collection.uploader;
        const std::string fullUploader =
            this->collection.uploaderRank > 0
                ? fmt::format("{} #{}", rawUploader, this->collection.uploaderRank)
                : rawUploader;
        const f32 uploaderMaxW = std::max(24.f, btnX - (pos.x + padX) - std::round(10.f * scale));
        g->setColor(lazer ? rgb(0xA688FA) : ACCENT);
        g->pushTransform();
        g->translate(pos.x + padX, btnY + bodyFont->getHeight() + std::round(5.f * scale));
        g->drawString(bodyFont, truncateToWidth(bodyFont, fullUploader, uploaderMaxW));
        g->popTransform();

        Color btnBg = lazer ? rgb(0x362F42) : rgb(0x273244);
        if(this->ready && this->isEnabled()) {
            btnBg = lazer ? (hovered ? rgb(0x8F6AE8) : rgb(0x7655CF)) : (hovered ? ACCENT_GREEN : rgb(0x0ea5e9));
        }
        g->setColor(btnBg);
        g->fillRoundedRect(static_cast<int>(btnX), static_cast<int>(btnY), static_cast<int>(btnW),
                           static_cast<int>(btnH), static_cast<int>(btnH * 0.5f));
        g->setColor(this->ready ? TEXT_MAIN : TEXT_MUTED);
        g->pushTransform();
        g->translate(btnX + std::round(9.f * scale), btnY + bodyFont->getHeight() + std::round(5.f * scale));
        g->drawString(bodyFont, btnText);
        g->popTransform();
    }

    [[nodiscard]] bool isMouseInMergePill() const {
        McFont *bodyFont = collectorBodyFont();
        if(bodyFont == nullptr) return false;
        const vec2 pos = this->getPos();
        const vec2 size = this->getSize();
        const f32 scale = Osu::getUIScale();
        const f32 padX = std::round(12.f * scale);
        const f32 padY = std::round(10.f * scale);
        const std::string btnText = _("+ Add / Merge");
        const f32 btnW = bodyFont->getStringWidth(btnText) + std::round(18.f * scale);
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

    void setBeatmap(const OsuCollector::CollectionBeatmap &bm, bool isOwned, BeatmapInstaller::State state,
                    bool isQueued, bool isDownloaded, bool isFailed) {
        this->beatmap = bm;
        this->owned = isOwned;
        this->installState = state;
        this->queued = isQueued;
        this->downloaded = isDownloaded;
        this->failed = isFailed;
    }

    void draw() override {
        if(!this->bVisible) return;

        const vec2 pos = this->getPos();
        const vec2 size = this->getSize();
        const f32 scale = Osu::getUIScale();
        const int radius = static_cast<int>(std::round(6.f * scale));
        const bool hovered = this->isMouseInside() && this->isEnabled();

        const bool lazer = ThemeManager::isLazer();
        g->setColor(lazer ? (hovered ? LAZER_PANEL_HOVER : LAZER_PANEL_BG) : (hovered ? CARD_HOVER_BG : PANEL_BG));
        g->fillRoundedRect(pos, size, radius);
        g->setColor(lazer ? (hovered ? rgb(0xCE78AB) : LAZER_PANEL_BORDER)
                          : (hovered ? rgba(56, 189, 248, 170) : BORDER_COL));
        g->drawRoundedRect(pos, size, radius);

        McFont *bodyFont = collectorBodyFont();
        if(bodyFont == nullptr) return;

        const f32 padX = std::round(12.f * scale);
        const f32 padY = std::round(8.f * scale);

        // Right status pill
        std::string pillText = _("Download");
        Color pillBg = rgb(0x0ea5e9);
        Color pillFg = TEXT_MAIN;
        if(this->owned || this->downloaded || this->installState.stage == MapInstallStage::Done) {
            pillText = _("Owned");
            pillBg = rgba(34, 197, 94, 48);
            pillFg = ACCENT_GREEN;
        } else if(this->installState.stage == MapInstallStage::Downloading) {
            const int pct = std::clamp(static_cast<int>(std::round(this->installState.progress * 100.f)), 0, 100);
            pillText = fmt::format("DL {}%", pct);
            pillBg = rgba(56, 189, 248, 48);
            pillFg = ACCENT;
        } else if(this->installState.stage == MapInstallStage::Extracting) {
            pillText = _("Extracting");
            pillBg = rgba(56, 189, 248, 48);
            pillFg = ACCENT;
        } else if(this->installState.stage == MapInstallStage::Installing) {
            pillText = _("Installing");
            pillBg = rgba(56, 189, 248, 48);
            pillFg = ACCENT;
        } else if(this->installState.stage == MapInstallStage::Queued || this->queued) {
            pillText = _("Queued");
            pillBg = rgba(56, 189, 248, 38);
            pillFg = ACCENT;
        } else if(this->installState.stage == MapInstallStage::Failed || this->failed) {
            pillText = _("Failed");
            pillBg = rgba(239, 68, 68, 48);
            pillFg = ACCENT_RED;
        }

        const f32 pillW = bodyFont->getStringWidth(pillText) + std::round(18.f * scale);
        const f32 pillH = std::round(24.f * scale);
        const f32 pillX = pos.x + size.x - padX - pillW;
        const f32 pillY = pos.y + std::round((size.y - pillH) * 0.5f);

        g->setColor(pillBg);
        g->fillRoundedRect(static_cast<int>(pillX), static_cast<int>(pillY), static_cast<int>(pillW),
                           static_cast<int>(pillH), static_cast<int>(pillH * 0.5f));
        g->setColor(pillFg);
        g->pushTransform();
        g->translate(pillX + std::round(9.f * scale), pillY + bodyFont->getHeight() + std::round(4.f * scale));
        g->drawString(bodyFont, pillText);
        g->popTransform();

        // Left line 1: Artist - Title
        const f32 textMaxW = std::max(40.f, pillX - (pos.x + padX) - std::round(12.f * scale));
        const std::string rawTitle =
            fmt::format("{} - {}", this->beatmap.artist.empty() ? "Unknown" : this->beatmap.artist,
                        this->beatmap.title.empty() ? "Unknown" : this->beatmap.title);
        const std::string titleLine = truncateToWidth(bodyFont, rawTitle, textMaxW);
        g->setColor(TEXT_MAIN);
        g->pushTransform();
        g->translate(pos.x + padX, pos.y + padY + bodyFont->getHeight());
        g->drawString(bodyFont, titleLine);
        g->popTransform();

        // Left line 2: [Version] by Creator | colored star badge | BPM
        const std::string starText = fmt::format("{:.2f}*", this->beatmap.stars);
        const std::string bpmText = fmt::format("{:.0f} BPM", this->beatmap.bpm);
        const f32 metricsW = bodyFont->getStringWidth(starText) + bodyFont->getStringWidth(bpmText) + std::round(26.f * scale);
        const std::string rawSub = fmt::format("[{}] by {}",
                                               this->beatmap.version.empty() ? "Normal" : this->beatmap.version,
                                               this->beatmap.creator.empty() ? "unknown" : this->beatmap.creator);
        const std::string subLine = truncateToWidth(bodyFont, rawSub, std::max(40.f, textMaxW - metricsW));
        const f32 line2Y = pos.y + padY + std::round(22.f * scale) + bodyFont->getHeight();
        g->setColor(TEXT_MUTED);
        g->pushTransform();
        g->translate(pos.x + padX, line2Y);
        g->drawString(bodyFont, subLine);
        g->popTransform();

        const f32 starX = pos.x + padX + bodyFont->getStringWidth(subLine) + std::round(12.f * scale);
        if(starX + bodyFont->getStringWidth(starText) + std::round(8.f * scale) < pillX) {
            g->setColor(starColorForRating(this->beatmap.stars));
            g->pushTransform();
            g->translate(starX, line2Y);
            g->drawString(bodyFont, starText);
            g->popTransform();

            const f32 bpmX = starX + bodyFont->getStringWidth(starText) + std::round(10.f * scale);
            if(bpmX + bodyFont->getStringWidth(bpmText) < pillX) {
                g->setColor(ACCENT);
                g->pushTransform();
                g->translate(bpmX, line2Y);
                g->drawString(bodyFont, bpmText);
                g->popTransform();
            }
        }
    }

   private:
    OsuCollector::CollectionBeatmap beatmap;
    bool owned{false};
    BeatmapInstaller::State installState{};
    bool queued{false};
    bool downloaded{false};
    bool failed{false};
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

    auto makeModeBtn = [this](const char *id, const auto &label, ModeFilter filter) -> UIButton * {
        auto *btn = new UIButton(0, 0, 0, 0, id, label);
        btn->setColor(filter == ModeFilter::ALL ? ACCENT : PANEL_BG);
        btn->setClickCallback([this, filter] { this->setModeFilter(filter); });
        this->addBaseUIElement(btn);
        return btn;
    };
    this->modeAllBtn = makeModeBtn("osu_collector_mode_all", _("All"), ModeFilter::ALL);
    this->modeOsuBtn = makeModeBtn("osu_collector_mode_osu", _("osu!std"), ModeFilter::OSU);
    this->modeTaikoBtn = makeModeBtn("osu_collector_mode_taiko", _("taiko"), ModeFilter::TAIKO);
    this->modeManiaBtn = makeModeBtn("osu_collector_mode_mania", _("mania"), ModeFilter::MANIA);
    this->modeFruitsBtn = makeModeBtn("osu_collector_mode_ctb", _("ctb"), ModeFilter::FRUITS);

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
    this->detailDownloadBtn->setClickCallback([this] {
        if(!this->pendingDownloadSets.empty() || !this->inFlightDownloadSets.empty()) {
            this->cancelAllDownloads();
        } else {
            this->queueMissingDownloads();
        }
    });
    this->addBaseUIElement(this->detailDownloadBtn);

    this->detailFilterTextbox = new CBaseUITextbox(0, 0, 0, 0, "osu_collector_detail_filter");
    this->detailFilterTextbox->setFont(engine->getDefaultFont());
    this->detailFilterTextbox->setBackgroundColor(CHART_BG);
    this->detailFilterTextbox->setFrameColor(BORDER_COL);
    this->detailFilterTextbox->setTextColor(TEXT_MAIN);
    this->addBaseUIElement(this->detailFilterTextbox);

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
    this->detailFilterQuery.clear();
    if(this->detailFilterTextbox != nullptr) this->detailFilterTextbox->clear();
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
            ui->getNotificationOverlay()->addToast(_("Collection details are still loading..."), ToastClr::INFO);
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
        this->failedSets.erase(setId);
        this->pendingDownloadSets.push_back(setId);
        this->queuedOrActiveSets.emplace(setId);
        ++this->totalQueuedDownloads;
        ++added;
    }
    if(added > 0 && ui != nullptr && ui->getNotificationOverlay() != nullptr) {
        ui->getNotificationOverlay()->addToast(tformat("Queued {} beatmapsets for download.", added), ToastClr::INFO);
    }
    this->processDownloadQueue();
    this->updateDetailRows();
    this->updateStatus();
}

void OsuCollectorScreen::queueBeatmapsetDownload(u32 beatmapsetId) {
    if(beatmapsetId == 0) return;

    // Clicking an in-flight or queued row cancels it
    if(this->queuedOrActiveSets.contains(beatmapsetId)) {
        std::erase(this->pendingDownloadSets, beatmapsetId);
        if(std::ranges::find(this->inFlightDownloadSets, beatmapsetId) != this->inFlightDownloadSets.end()) {
            if(osu != nullptr && osu->getBeatmapInstaller() != nullptr) {
                osu->getBeatmapInstaller()->cancel(static_cast<i32>(beatmapsetId));
            }
            std::erase(this->inFlightDownloadSets, beatmapsetId);
        }
        this->queuedOrActiveSets.erase(beatmapsetId);
        this->updateDetailRows();
        this->updateStatus();
        return;
    }

    if(this->downloadedSets.contains(beatmapsetId)) {
        if(ui != nullptr && ui->getNotificationOverlay() != nullptr)
            ui->getNotificationOverlay()->addToast(_("Beatmapset already installed."), ToastClr::INFO);
        return;
    }

    this->failedSets.erase(beatmapsetId);
    this->pendingDownloadSets.push_back(beatmapsetId);
    this->queuedOrActiveSets.emplace(beatmapsetId);
    ++this->totalQueuedDownloads;
    this->processDownloadQueue();
    this->updateDetailRows();
    this->updateStatus();
}

void OsuCollectorScreen::cancelAllDownloads() {
    if(osu != nullptr && osu->getBeatmapInstaller() != nullptr) {
        for(const u32 setId : this->inFlightDownloadSets) {
            osu->getBeatmapInstaller()->cancel(static_cast<i32>(setId));
        }
    }
    this->pendingDownloadSets.clear();
    this->inFlightDownloadSets.clear();
    this->queuedOrActiveSets.clear();
    this->updateDetailRows();
    this->updateStatus();
}

void OsuCollectorScreen::processDownloadQueue() {
    if(osu == nullptr || osu->getBeatmapInstaller() == nullptr) return;
    BeatmapInstaller *installer = osu->getBeatmapInstaller();

    bool changed = false;
    bool ownershipChanged = false;

    // Poll in-flight sets
    for(auto it = this->inFlightDownloadSets.begin(); it != this->inFlightDownloadSets.end();) {
        const u32 setId = *it;
        const BeatmapInstaller::State st = installer->get_state(static_cast<i32>(setId));
        const bool installedInDb = (db != nullptr && db->getBeatmapSet(static_cast<i32>(setId)) != nullptr);
        if(st.stage == MapInstallStage::Done || (st.stage == MapInstallStage::None && installedInDb)) {
            this->downloadedSets.emplace(setId);
            this->queuedOrActiveSets.erase(setId);
            ++this->completedDownloads;
            it = this->inFlightDownloadSets.erase(it);
            changed = true;
            ownershipChanged = true;
        } else if(st.stage == MapInstallStage::Failed || st.stage == MapInstallStage::None) {
            this->failedSets.emplace(setId);
            this->queuedOrActiveSets.erase(setId);
            it = this->inFlightDownloadSets.erase(it);
            changed = true;
        } else {
            ++it;
        }
    }

    // Feed up to MAX_CONCURRENT_DOWNLOADS into BeatmapInstaller
    while(this->inFlightDownloadSets.size() < MAX_CONCURRENT_DOWNLOADS && !this->pendingDownloadSets.empty()) {
        const u32 setId = this->pendingDownloadSets.front();
        this->pendingDownloadSets.pop_front();
        std::string displayName;
        for(const auto &bm : this->detailMaps) {
            if(bm.beatmapsetId == setId) {
                displayName = fmt::format("{} - {}", bm.artist, bm.title);
                break;
            }
        }
        installer->enqueue(static_cast<i32>(setId), false, displayName);
        this->inFlightDownloadSets.push_back(setId);
        changed = true;
    }

    if(ownershipChanged) {
        this->recomputeDetailOwnership();
    }
    if(changed) {
        this->updateDetailRows();
        this->updateStatus();
    }
}

void OsuCollectorScreen::recomputeDetailOwnership() {
    if(!this->activeDetail.has_value()) return;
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
    }
    for(const u32 setId : this->activeDetail->beatmapsetIds) {
        const bool alreadyInDb = (db != nullptr && db->getBeatmapSet(static_cast<i32>(setId)) != nullptr);
        if(!alreadyInDb && !this->downloadedSets.contains(setId)) {
            this->detailMissingSetIds.push_back(setId);
        }
    }
}

void OsuCollectorScreen::setModeFilter(ModeFilter filter) {
    this->modeFilter = filter;
    this->modeAllBtn->setColor(filter == ModeFilter::ALL ? ACCENT : PANEL_BG);
    this->modeOsuBtn->setColor(filter == ModeFilter::OSU ? ACCENT : PANEL_BG);
    this->modeTaikoBtn->setColor(filter == ModeFilter::TAIKO ? ACCENT : PANEL_BG);
    this->modeManiaBtn->setColor(filter == ModeFilter::MANIA ? ACCENT : PANEL_BG);
    this->modeFruitsBtn->setColor(filter == ModeFilter::FRUITS ? ACCENT : PANEL_BG);
    this->updateRows();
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
        bool visible = i < this->results.size();
        if(visible && this->modeFilter != ModeFilter::ALL) {
            const auto &col = this->results[i];
            if(this->modeFilter == ModeFilter::OSU && !col.osu && col.osuCount == 0) visible = false;
            if(this->modeFilter == ModeFilter::TAIKO && !col.taiko && col.taikoCount == 0) visible = false;
            if(this->modeFilter == ModeFilter::MANIA && !col.mania && col.maniaCount == 0) visible = false;
            if(this->modeFilter == ModeFilter::FRUITS && !col.fruits && col.fruitsCount == 0) visible = false;
        }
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
                db != nullptr &&
                ((!bm.checksum.empty() && db->getBeatmapDifficulty(MD5Hash{bm.checksum.c_str()}) != nullptr) ||
                 (bm.beatmapsetId > 0 && db->getBeatmapSet(static_cast<i32>(bm.beatmapsetId)) != nullptr));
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

    BeatmapInstaller *installer = (osu != nullptr) ? osu->getBeatmapInstaller() : nullptr;
    for(size_t i = 0; i < this->detailRowButtons.size(); ++i) {
        auto *row = static_cast<OsuCollectorBeatmapRow *>(this->detailRowButtons[i]);
        bool visible = i < this->detailMaps.size();
        if(visible && !this->detailFilterQuery.empty()) {
            const auto &bm = this->detailMaps[i];
            const bool matches = containsCaseInsensitiveAscii(bm.title, this->detailFilterQuery) ||
                                 containsCaseInsensitiveAscii(bm.artist, this->detailFilterQuery) ||
                                 containsCaseInsensitiveAscii(bm.version, this->detailFilterQuery) ||
                                 containsCaseInsensitiveAscii(bm.creator, this->detailFilterQuery);
            if(!matches) visible = false;
        }
        row->setVisible(visible);
        if(!visible) continue;
        const auto &bm = this->detailMaps[i];
        const bool owned =
            db != nullptr &&
            ((!bm.checksum.empty() && db->getBeatmapDifficulty(MD5Hash{bm.checksum.c_str()}) != nullptr) ||
             (bm.beatmapsetId > 0 && db->getBeatmapSet(static_cast<i32>(bm.beatmapsetId)) != nullptr));
        const BeatmapInstaller::State st =
            (installer != nullptr && bm.beatmapsetId > 0)
                ? installer->get_state(static_cast<i32>(bm.beatmapsetId))
                : BeatmapInstaller::State{};
        const bool queued = this->queuedOrActiveSets.contains(bm.beatmapsetId);
        const bool downloaded = this->downloadedSets.contains(bm.beatmapsetId);
        const bool failed = this->failedSets.contains(bm.beatmapsetId);
        row->setBeatmap(bm, owned, st, queued, downloaded, failed);
        row->setEnabled(true);
    }

    const bool downloadsActive = !this->pendingDownloadSets.empty() || !this->inFlightDownloadSets.empty();
    if(downloadsActive) {
        this->detailDownloadBtn->setText(
            fmt::format("Cancel Downloads ({}/{})", this->completedDownloads, this->totalQueuedDownloads));
        this->detailDownloadBtn->setColor(ACCENT_RED);
        this->detailDownloadBtn->setEnabled(true);
    } else {
        this->detailDownloadBtn->setText(tformat("Download Missing ({} sets)", this->detailMissingSetIds.size()));
        this->detailDownloadBtn->setColor(ACCENT);
        this->detailDownloadBtn->setEnabled(!this->detailMissingSetIds.empty());
    }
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
    this->modeAllBtn->setVisible(browse);
    this->modeOsuBtn->setVisible(browse);
    this->modeTaikoBtn->setVisible(browse);
    this->modeManiaBtn->setVisible(browse);
    this->modeFruitsBtn->setVisible(browse);
    this->searchButton->setVisible(false);
    this->searchTextbox->setVisible(browse);
    this->searchSubmitButton->setVisible(browse);
    this->listScrollView->setVisible(browse);
    this->loadMoreButton->setVisible(browse && this->hasMore);

    this->detailBackBtn->setVisible(!browse);
    this->detailMergeBtn->setVisible(!browse);
    this->detailDownloadBtn->setVisible(!browse);
    this->detailFilterTextbox->setVisible(!browse);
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

    McFont *subTitleFont = collectorHeadingFont();
    const f32 targetTitleH = std::round(24.f * scale);
    const f32 titleScale =
        (subTitleFont != nullptr && subTitleFont->getHeight() > 0.f)
            ? std::min(1.0f, targetTitleH / static_cast<f32>(subTitleFont->getHeight()))
            : 1.0f;
    if(subTitleFont) {
        this->titleLabel->setFont(subTitleFont);
        this->titleLabel->setScale(titleScale);
    }
    const f32 measuredBrandW = subTitleFont != nullptr
                                   ? subTitleFont->getStringWidth(_("osu!Collector")) * titleScale + std::round(24.f * scale)
                                   : std::round(170.f * scale);
    const f32 brandW = std::round(std::clamp(measuredBrandW, 145.f * scale, 260.f * scale));
    const f32 backW = std::round(std::clamp(m.maxW * 0.055f, 64.f * scale, 92.f * scale));
    const f32 tabW = std::round(std::clamp(m.maxW * 0.065f, 70.f * scale, 96.f * scale));
    const f32 modePillW = std::round(std::clamp(m.maxW * 0.048f, 52.f * scale, 72.f * scale));
    const f32 modeOsuW = std::round(std::clamp(m.maxW * 0.062f, 68.f * scale, 92.f * scale));
    const f32 smallGap = std::round(6.f * scale);

    const bool lazer = ThemeManager::isLazer();
    const Color activeTabCol = lazer ? rgb(0x7655CF) : ACCENT;
    const Color idleTabCol = lazer ? rgb(0x302A3B) : PANEL_BG;
    this->popularButton->setColor(this->feed == OsuCollector::Feed::POPULAR ? activeTabCol : idleTabCol);
    this->recentButton->setColor(this->feed == OsuCollector::Feed::RECENT ? activeTabCol : idleTabCol);
    this->modeAllBtn->setColor(this->modeFilter == ModeFilter::ALL ? activeTabCol : idleTabCol);
    this->modeOsuBtn->setColor(this->modeFilter == ModeFilter::OSU ? activeTabCol : idleTabCol);
    this->modeTaikoBtn->setColor(this->modeFilter == ModeFilter::TAIKO ? activeTabCol : idleTabCol);
    this->modeManiaBtn->setColor(this->modeFilter == ModeFilter::MANIA ? activeTabCol : idleTabCol);
    this->modeFruitsBtn->setColor(this->modeFilter == ModeFilter::FRUITS ? activeTabCol : idleTabCol);
    this->searchSubmitButton->setColor(activeTabCol);
    this->backBtn->setColor(lazer ? rgb(0x3A3148) : rgb(0x243047));
    this->destinationButton->setColor(idleTabCol);
    this->loadMoreButton->setColor(idleTabCol);

    const f32 topOffset = lazer ? LazerToolbar::HEIGHT : 0.f;
    this->titleLabel->setRelPos(m.padX, topOffset + std::round((m.headerH - 36.f * scale) * 0.5f));
    this->titleLabel->setSize(brandW, std::round(36.f * scale));

    f32 curX = m.padX + brandW + m.gap;
    this->popularButton->setRelPos(curX, topOffset + m.tabY);
    this->popularButton->setSize(tabW, m.controlH);
    curX += tabW + smallGap;
    this->recentButton->setRelPos(curX, topOffset + m.tabY);
    this->recentButton->setSize(tabW, m.controlH);
    curX += tabW + m.gap * 1.5f;

    this->modeAllBtn->setRelPos(curX, topOffset + m.tabY);
    this->modeAllBtn->setSize(modePillW, m.controlH);
    curX += modePillW + smallGap;
    this->modeOsuBtn->setRelPos(curX, topOffset + m.tabY);
    this->modeOsuBtn->setSize(modeOsuW, m.controlH);
    curX += modeOsuW + smallGap;
    this->modeTaikoBtn->setRelPos(curX, topOffset + m.tabY);
    this->modeTaikoBtn->setSize(modePillW, m.controlH);
    curX += modePillW + smallGap;
    this->modeManiaBtn->setRelPos(curX, topOffset + m.tabY);
    this->modeManiaBtn->setSize(modePillW, m.controlH);
    curX += modePillW + smallGap;
    this->modeFruitsBtn->setRelPos(curX, topOffset + m.tabY);
    this->modeFruitsBtn->setSize(modePillW, m.controlH);
    curX += modePillW + m.gap * 1.5f;

    this->searchButton->setVisible(false);
    const f32 searchW = std::max(60.f * scale, m.padX + m.maxW - curX - m.submitW - backW - smallGap * 2.f);
    this->searchTextbox->setRelPos(curX, topOffset + m.tabY);
    this->searchTextbox->setSize(searchW, m.controlH);
    this->searchSubmitButton->setRelPos(curX + searchW + smallGap, topOffset + m.tabY);
    this->searchSubmitButton->setSize(m.submitW, m.controlH);

    this->backBtn->setRelPos(m.padX + m.maxW - backW, topOffset + m.tabY);
    this->backBtn->setSize(backW, m.controlH);

    this->destinationButton->setRelPos(m.padX, topOffset + m.destinationY);
    this->destinationButton->setSize(m.destinationW, m.controlH);
    this->statusLabel->setRelPos(m.statusX, topOffset + m.statusY);
    this->statusLabel->setSize(m.statusW, m.statusH);

    this->listScrollView->setRelPos(m.padX, topOffset + m.listY);
    this->listScrollView->setSize(m.maxW, std::max(120.f, m.listH - topOffset));

    const f32 scrollbarPad = std::round(14.f * scale);
    const f32 availW = Mc::max(120.f, m.maxW - scrollbarPad);
    const u32 cols = m.columns > 0 ? m.columns : 1u;
    const f32 cardW = std::floor((availW - m.cardGap * static_cast<f32>(cols - 1u)) / static_cast<f32>(cols));
    size_t visIdx = 0;
    for(size_t i = 0; i < this->results.size() && i < this->rowButtons.size(); ++i) {
        if(!this->rowButtons[i]->isVisible()) continue;
        const size_t col = visIdx % cols;
        const size_t row = visIdx / cols;
        this->rowButtons[i]->setRelPos(static_cast<f32>(col) * (cardW + m.cardGap),
                                       static_cast<f32>(row) * (m.cardH + m.cardGap));
        this->rowButtons[i]->setSize(cardW, m.cardH);
        ++visIdx;
    }

    const f32 loadMoreW = std::round(std::clamp(m.maxW * 0.2f, 160.f * scale, 260.f * scale));
    this->loadMoreButton->setRelPos(m.padX + std::round((m.maxW - loadMoreW) * 0.5f), m.loadMoreY);
    this->loadMoreButton->setSize(loadMoreW, m.controlH);

    // Detail view layout
    const f32 detailBackW = std::round(std::clamp(m.maxW * 0.16f, 175.f * scale, 240.f * scale));
    this->detailBackBtn->setRelPos(m.padX, topOffset + m.tabY);
    this->detailBackBtn->setSize(detailBackW, m.controlH);

    const f32 summaryCardY = topOffset + m.headerH + std::round(12.f * scale);
    const f32 summaryCardH = std::round(144.f * scale);
    const f32 chartPanelY = summaryCardY + summaryCardH + std::round(12.f * scale);
    const f32 chartPanelH = std::round(118.f * scale);
    const f32 filterY = chartPanelY + chartPanelH + std::round(12.f * scale);

    if(this->viewMode == ViewMode::DETAIL) {
        const f32 actionPad = std::round(16.f * scale);
        const f32 rightColW = std::round(std::clamp(m.maxW * 0.22f, 220.f * scale, 320.f * scale));
        const f32 rightColX = m.padX + m.maxW - actionPad - rightColW;
        const f32 leftColW = std::max(180.f, rightColX - m.padX - actionPad * 2.f);

        this->detailDownloadBtn->setRelPos(rightColX, summaryCardY + actionPad);
        this->detailDownloadBtn->setSize(rightColW, m.controlH);
        this->detailMergeBtn->setRelPos(rightColX, summaryCardY + actionPad + m.controlH + m.gap);
        this->detailMergeBtn->setSize(rightColW, m.controlH);

        this->destinationButton->setRelPos(m.padX + actionPad, summaryCardY + summaryCardH - m.controlH - std::round(12.f * scale));
        this->destinationButton->setSize(std::min(leftColW, std::round(480.f * scale)), m.controlH);
        this->statusLabel->setRelPos(m.padX + actionPad, summaryCardY + std::round(70.f * scale));
        this->statusLabel->setSize(leftColW, std::round(22.f * scale));
    }

    const f32 filterLabelW = std::round(112.f * scale);
    this->detailFilterTextbox->setRelPos(m.padX + filterLabelW, filterY);
    this->detailFilterTextbox->setSize(std::max(100.f, m.maxW - filterLabelW), m.controlH);

    const f32 detailListY = filterY + m.controlH + std::round(10.f * scale);
    const f32 detailListH = Mc::max(m.controlH, m.loadMoreY - m.gap - detailListY);
    this->detailScrollView->setRelPos(m.padX, detailListY);
    this->detailScrollView->setSize(m.maxW, detailListH);

    const u32 detailCols = (m.maxW >= 960.f) ? 2u : 1u;
    const f32 detailRowGap = std::round(10.f * scale);
    const f32 detailRowW = (detailCols == 2u) ? std::floor((availW - detailRowGap) * 0.5f) : availW;
    const f32 detailRowH = std::round(64.f * scale);
    size_t detailVisIdx = 0;
    for(size_t i = 0; i < this->detailMaps.size() && i < this->detailRowButtons.size(); ++i) {
        if(!this->detailRowButtons[i]->isVisible()) continue;
        const size_t col = detailVisIdx % detailCols;
        const size_t row = detailVisIdx / detailCols;
        this->detailRowButtons[i]->setRelPos(static_cast<f32>(col) * (detailRowW + detailRowGap),
                                             static_cast<f32>(row) * (detailRowH + detailRowGap));
        this->detailRowButtons[i]->setSize(detailRowW, detailRowH);
        ++detailVisIdx;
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
    const OsuCollector::LayoutMetrics m = OsuCollector::computeLayout(size.x, size.y, scale);
    const f32 headerH = m.headerH;
    const bool lazer = ThemeManager::isLazer();
    const Color activeTabCol = lazer ? rgb(0x7655CF) : ACCENT;
    const Color idleTabCol = lazer ? rgb(0x302A3B) : PANEL_BG;
    this->popularButton->setColor(this->feed == OsuCollector::Feed::POPULAR ? activeTabCol : idleTabCol);
    this->recentButton->setColor(this->feed == OsuCollector::Feed::RECENT ? activeTabCol : idleTabCol);
    this->modeAllBtn->setColor(this->modeFilter == ModeFilter::ALL ? activeTabCol : idleTabCol);
    this->modeOsuBtn->setColor(this->modeFilter == ModeFilter::OSU ? activeTabCol : idleTabCol);
    this->modeTaikoBtn->setColor(this->modeFilter == ModeFilter::TAIKO ? activeTabCol : idleTabCol);
    this->modeManiaBtn->setColor(this->modeFilter == ModeFilter::MANIA ? activeTabCol : idleTabCol);
    this->modeFruitsBtn->setColor(this->modeFilter == ModeFilter::FRUITS ? activeTabCol : idleTabCol);
    this->searchSubmitButton->setColor(activeTabCol);
    this->backBtn->setColor(lazer ? rgb(0x3A3148) : rgb(0x243047));
    this->destinationButton->setColor(idleTabCol);
    this->loadMoreButton->setColor(idleTabCol);

    const f32 topOffset = lazer ? LazerToolbar::HEIGHT : 0.f;
    g->setColor(ThemeManager::isLazer() ? rgb(0x1A1822) : SCREEN_BG);
    g->fillRectf(Graphics::FillRectOptions{.x = 0.f, .y = 0.f, .width = size.x, .height = size.y});
    g->setColor(ThemeManager::isLazer() ? rgb(0x23202D) : HEADER_BG);
    g->fillRectf(Graphics::FillRectOptions{.x = 0.f, .y = topOffset, .width = size.x, .height = headerH});
    g->setColor(ThemeManager::isLazer() ? rgb(0xFF66AB) : rgba(56, 189, 248, 80));
    g->fillRectf(Graphics::FillRectOptions{.x = 0.f, .y = topOffset + headerH - 1.f, .width = size.x, .height = 1.f});

    if(this->viewMode == ViewMode::DETAIL) {
        McFont *titleFont = collectorHeadingFont();
        McFont *bodyFont = collectorBodyFont();
        if(titleFont != nullptr && bodyFont != nullptr) {
            const f32 detailBackW = std::round(std::clamp(m.maxW * 0.16f, 175.f * scale, 240.f * scale));
            const f32 titleX = m.padX + detailBackW + m.gap * 2.f;
            const std::string likesText = tformat("{} likes", this->activeSummary.favourites);
            const f32 likesW = bodyFont->getStringWidth(likesText) + std::round(18.f * scale);
            const f32 likesX = m.padX + m.maxW - likesW;
            const std::string shortName = OsuCollector::truncateAscii(this->activeSummary.name, 64);
            const std::string title = ThemeManager::isLazer()
                                          ? truncateToWidth(titleFont, shortName, std::max(0.f, likesX - titleX - m.gap))
                                          : shortName;
            g->setColor(TEXT_MAIN);
            g->pushTransform();
            g->translate(titleX, topOffset + std::round((headerH + titleFont->getHeight() * 0.7f) * 0.5f));
            g->drawString(titleFont, title);
            g->popTransform();

            const f32 pillH = std::round(24.f * scale);
            const f32 likesY = topOffset + std::round((headerH - pillH) * 0.5f);
            g->setColor(rgba(236, 72, 153, 38));
            g->fillRoundedRect(static_cast<int>(likesX), static_cast<int>(likesY), static_cast<int>(likesW),
                               static_cast<int>(pillH), static_cast<int>(pillH * 0.5f));
            g->setColor(rgb(0xf472b6));
            g->pushTransform();
            g->translate(likesX + std::round(9.f * scale), likesY + bodyFont->getHeight() + std::round(4.f * scale));
            g->drawString(bodyFont, likesText);
            g->popTransform();

            // Summary & Actions card (2-column split)
            const f32 summaryCardY = topOffset + m.headerH + std::round(12.f * scale);
            const f32 summaryCardH = std::round(144.f * scale);
            g->setColor(ThemeManager::isLazer() ? LAZER_PANEL_BG : PANEL_BG);
            g->fillRoundedRect(static_cast<int>(m.padX), static_cast<int>(summaryCardY), static_cast<int>(m.maxW),
                               static_cast<int>(summaryCardH), static_cast<int>(std::round(8.f * scale)));
            g->setColor(ThemeManager::isLazer() ? LAZER_PANEL_BORDER : BORDER_COL);
            g->drawRoundedRect(static_cast<int>(m.padX), static_cast<int>(summaryCardY), static_cast<int>(m.maxW),
                               static_cast<int>(summaryCardH), static_cast<int>(std::round(8.f * scale)));

            const f32 actionPad = std::round(16.f * scale);
            const f32 cardPadX = m.padX + actionPad;
            const f32 rightColW = std::round(std::clamp(m.maxW * 0.22f, 220.f * scale, 320.f * scale));
            const f32 leftMaxW = std::max(180.f, m.maxW - rightColW - actionPad * 3.f);
            const std::string &rawUploader =
                (this->activeDetail.has_value() && !this->activeDetail->uploader.empty())
                    ? this->activeDetail->uploader
                    : this->activeSummary.uploader;
            const u32 rankVal =
                (this->activeDetail.has_value() && this->activeDetail->uploaderRank > 0)
                    ? this->activeDetail->uploaderRank
                    : this->activeSummary.uploaderRank;
            const std::string uploader =
                OsuCollector::truncateAscii(rawUploader.empty() ? "unknown" : rawUploader, 32);
            const std::string uploaderRankStr =
                rankVal > 0 ? fmt::format("by {} #{}", uploader, rankVal) : fmt::format("by {}", uploader);
            const u32 osuCnt = (this->activeDetail.has_value() &&
                                (this->activeDetail->osuCount + this->activeDetail->taikoCount +
                                 this->activeDetail->maniaCount + this->activeDetail->fruitsCount) > 0)
                                   ? this->activeDetail->osuCount
                                   : this->activeSummary.osuCount;
            const u32 taikoCnt = (this->activeDetail.has_value() &&
                                  (this->activeDetail->osuCount + this->activeDetail->taikoCount +
                                   this->activeDetail->maniaCount + this->activeDetail->fruitsCount) > 0)
                                     ? this->activeDetail->taikoCount
                                     : this->activeSummary.taikoCount;
            const u32 maniaCnt = (this->activeDetail.has_value() &&
                                  (this->activeDetail->osuCount + this->activeDetail->taikoCount +
                                   this->activeDetail->maniaCount + this->activeDetail->fruitsCount) > 0)
                                     ? this->activeDetail->maniaCount
                                     : this->activeSummary.maniaCount;
            const u32 fruitsCnt = (this->activeDetail.has_value() &&
                                   (this->activeDetail->osuCount + this->activeDetail->taikoCount +
                                    this->activeDetail->maniaCount + this->activeDetail->fruitsCount) > 0)
                                      ? this->activeDetail->fruitsCount
                                      : this->activeSummary.fruitsCount;
            const std::string modeBreakdown =
                fmt::format("Standard {} | Taiko {} | Mania {} | Catch {}", osuCnt, taikoCnt, maniaCnt, fruitsCnt);
            const std::string ownershipStr =
                this->activeDetail.has_value()
                    ? fmt::format("Owned: {} / {} maps | Missing: {} sets", this->detailOwnedCount,
                                  this->activeDetail->checksums.size(), this->detailMissingSetIds.size())
                    : fmt::format("{} maps | Loading ownership...", this->activeSummary.beatmapCount);

            g->setColor(ACCENT);
            g->pushTransform();
            g->translate(cardPadX, summaryCardY + std::round(12.f * scale) + bodyFont->getHeight());
            g->drawString(bodyFont, truncateToWidth(bodyFont, fmt::format("{}  |  {}", uploaderRankStr, modeBreakdown), leftMaxW));
            g->popTransform();

            g->setColor(TEXT_MAIN);
            g->pushTransform();
            g->translate(cardPadX, summaryCardY + std::round(32.f * scale) + bodyFont->getHeight());
            g->drawString(bodyFont, truncateToWidth(bodyFont, ownershipStr, leftMaxW));
            g->popTransform();

            if(!this->activeSummary.description.empty()) {
                g->setColor(TEXT_MUTED);
                g->pushTransform();
                g->translate(cardPadX, summaryCardY + std::round(51.f * scale) + bodyFont->getHeight());
                g->drawString(bodyFont, truncateToWidth(bodyFont, this->activeSummary.description, leftMaxW));
                g->popTransform();
            }

            // Two side-by-side histogram panels: Star Rating Spread & BPM Spread
            const f32 chartPanelY = summaryCardY + summaryCardH + std::round(12.f * scale);
            const f32 chartPanelH = std::round(118.f * scale);
            const f32 halfW = std::floor((m.maxW - m.gap) * 0.5f);
            const auto &starSpread = this->activeDetail.has_value() ? this->activeDetail->difficultySpread
                                                                    : this->activeSummary.difficultySpread;
            const auto &bpmSpread =
                this->activeDetail.has_value() ? this->activeDetail->bpmSpread : this->activeSummary.bpmSpread;
            drawDifficultySpreadChart(m.padX, chartPanelY, halfW, chartPanelH, starSpread, scale,
                                      "Star Rating Spread");
            drawBpmSpreadChart(m.padX + halfW + m.gap, chartPanelY, halfW, chartPanelH, bpmSpread, scale, "BPM Spread");

            // Label next to beatmap search textbox
            const f32 filterY = chartPanelY + chartPanelH + std::round(12.f * scale);
            g->setColor(TEXT_MUTED);
            g->pushTransform();
            g->translate(m.padX, filterY + std::round((m.controlH + bodyFont->getHeight()) * 0.5f) - std::round(2.f * scale));
            g->drawString(bodyFont, _("Filter maps:"));
            g->popTransform();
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
            this->recomputeDetailOwnership();
            this->statusText = tformat("Loaded {} ({} maps).", this->activeSummary.name,
                                       this->activeDetail->checksums.size());
            this->updateDetailRows();
            this->updateStatus();
        }
    }
    this->applyPendingMerge();

    if(this->viewMode == ViewMode::DETAIL || !this->inFlightDownloadSets.empty() || !this->pendingDownloadSets.empty()) {
        this->downloadPollTimer += static_cast<f32>(engine->getFrameTime());
        if(this->downloadPollTimer >= 0.15f) {
            this->downloadPollTimer = 0.f;
            this->processDownloadQueue();
            if(this->viewMode == ViewMode::DETAIL && !this->inFlightDownloadSets.empty()) {
                this->updateDetailRows();
            }
        }
    }

    if(this->viewMode == ViewMode::DETAIL && this->detailFilterTextbox != nullptr) {
        const std::string curFilter{this->detailFilterTextbox->getText()};
        if(curFilter != this->detailFilterQuery) {
            this->detailFilterQuery = curFilter;
            this->updateDetailRows();
        }
    }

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
