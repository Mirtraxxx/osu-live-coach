#include "StudioScreen.h"
#include "Themes/ThemeManager.h"
#include "Themes/Lazer/LazerToolbar.h"
#include "Themes/Lazer/LazerSongSelectStyle.h"

#include "Algorithms.h"
#include "BeatmapInterface.h"
#include "ByteBufferedFile.h"
#include "Database.h"
#include "DatabaseBeatmap.h"
#include "Engine.h"
#include "Environment.h"
#include "File.h"
#include "Font.h"
#include "FsPath.h"
#include "GameplayJudge.h"
#include "Graphics.h"
#include "HitObjects.h"
#include "KeyBindings.h"
#include "Keyboard.h"
#include "MakeDelegateWrapper.h"
#include "Mouse.h"
#include "NotificationOverlay.h"
#include "Osu.h"
#include "OsuConVars.h"
#include "Paths.h"
#include "Replay.h"
#include "ReplayFile.h"
#include "Skin.h"
#include "SliderRenderer.h"
#include "SongBrowser/ScoreButton.h"
#include "SongBrowser/SongBrowser.h"
#include "StudioAudioSync.h"
#include "StudioReplayGeometry.h"
#include "SoundEngine.h"
#include "SString.h"
#include "UI.h"
#include "UIBackButton.h"
#include "UIButton.h"
#include "UICheckbox.h"
#include "UIContextMenu.h"
#include "UISlider.h"
#include "UniString.h"

#include <fmt/format.h>
#include <rapidjson/document.h>

#ifdef MCENGINE_PLATFORM_WINDOWS
#include "WinDebloatDefs.h"
#include <windows.h>
#endif

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <limits>
#include <string_view>

namespace {
constexpr Color COL_STUDIO_BG = rgb(0x171c24);
constexpr Color COL_TOPBAR_BG = rgb(0x14191e);
constexpr Color COL_PANEL_BG = rgba(30, 37, 43, 240);
constexpr Color COL_CARD_BG = rgba(35, 42, 44, 220);
constexpr Color COL_SUBBOX_BG = rgb(0x191f24);
constexpr Color COL_PLAYFIELD_BG = rgb(0x0e1318);
constexpr Color COL_TIMELINE_BG = rgb(0x14191e);
constexpr Color COL_BTN_BG = rgb(0x232a2c);
constexpr Color COL_BTN_BORDER = rgb(0x465458);
constexpr Color COL_BORDER = rgba(203, 217, 232, 26);
constexpr Color COL_TEXT = rgb(0xe8eff4);
constexpr Color COL_MUTED = rgb(0xa6b4c0);
constexpr Color COL_CYAN = rgb(0x68ccf4);
constexpr Color COL_CYAN_DARK = rgb(0x14191e);
constexpr Color COL_CYAN_BTN = rgb(0x58bbd6);
constexpr Color COL_SELECTED = rgb(0x30454c);
constexpr Color COL_HOVER = rgb(0x313b3e);
constexpr Color COL_GREEN = rgb(0x34d399);
constexpr Color COL_GREEN_BTN = rgb(0x10b981);
constexpr Color COL_GREEN_DARK = rgb(0x031910);
constexpr Color COL_YELLOW = rgb(0xfbbf24);
constexpr Color COL_ORANGE = rgb(0xf59e0b);
constexpr Color COL_RED = rgb(0xfb7185);
constexpr Color COL_GOLD = rgb(0xfcd34d);
constexpr Color COL_GOLD_DARK = rgb(0x1c1403);
constexpr Color COL_GRAY = rgb(0x64748b);
constexpr Color COL_TRANSPARENT = rgba(0, 0, 0, 0);

[[nodiscard]] constexpr Color withAlpha(Color c, u8 a) { return rgba(c.r, c.g, c.b, a); }

[[nodiscard]] constexpr Color brightenColor(Color c, f32 f) {
    return rgba((u8)Mc::clamp((int)((f32)c.r + (255.f - (f32)c.r) * f), 0, 255),
                (u8)Mc::clamp((int)((f32)c.g + (255.f - (f32)c.g) * f), 0, 255),
                (u8)Mc::clamp((int)((f32)c.b + (255.f - (f32)c.b) * f), 0, 255), c.a);
}

[[nodiscard]] std::string formatMMSS(u32 ms) {
    const u32 totalSec = ms / 1000;
    return fmt::format("{:02d}:{:02d}", totalSec / 60, totalSec % 60);
}

[[nodiscard]] std::string formatSignedMs(f32 ms) {
    if(std::abs(ms) < 0.05f) return "0.0ms";
    return fmt::format("{:+.1f}ms", ms);
}

[[nodiscard]] std::string formatSignedIntMs(i32 ms) {
    if(ms == 0) return "0ms";
    return fmt::format("{:+d}ms", ms);
}

[[nodiscard]] f32 computeScoreAccuracy(const FinishedScore &s) {
    const f32 totalHits = (f32)(s.num300s + s.num100s + s.num50s + s.numMisses);
    if(totalHits <= 0.f) return 100.f;
    return 100.f * ((f32)(s.num300s * 300 + s.num100s * 100 + s.num50s * 50) / (totalHits * 300.f));
}

[[nodiscard]] std::string formatAccuracyAndMisses(u16 n300, u16 n100, u16 n50, u16 nMiss) {
    const f32 total = (f32)(n300 + n100 + n50 + nMiss);
    const f32 acc = total > 0.f ? 100.f * ((f32)(n300 * 300 + n100 * 100 + n50 * 50) / (total * 300.f)) : 100.f;
    return fmt::format("{:.2f}% - {}x", acc, nMiss);
}

void drawTextFit(McFont *font, std::string_view text, f32 x, f32 baselineY, f32 maxWidth, Color color,
                 f32 baseScale = 1.0f, bool shadow = true) {
    if(!font || text.empty() || maxWidth <= 1.f) return;
    const f32 rawWidth = font->getStringWidth(text) * baseScale;
    const f32 fitScale = (rawWidth > maxWidth) ? baseScale * (maxWidth / rawWidth) : baseScale;

    g->pushTransform();
    g->scale(fitScale, fitScale);
    g->translate((i32)std::round(x), (i32)std::round(baselineY));
    if(shadow) {
        g->drawString(font, text, TextFX{.col_text = color, .offs_px = 1.f});
    } else {
        g->setColor(color);
        g->drawString(font, text);
    }
    g->popTransform();
}

void drawTextRightFit(McFont *font, std::string_view text, f32 rightX, f32 baselineY, f32 maxWidth, Color color,
                      f32 baseScale = 1.0f, bool shadow = true) {
    if(!font || text.empty() || maxWidth <= 1.f) return;
    const f32 rawWidth = font->getStringWidth(text) * baseScale;
    const f32 drawnWidth = Mc::min(maxWidth, rawWidth);
    drawTextFit(font, text, rightX - drawnWidth, baselineY, maxWidth, color, baseScale, shadow);
}

void drawTextCenterFit(McFont *font, std::string_view text, const McRect &rect, Color color, f32 baseScale = 1.0f,
                       bool shadow = true) {
    if(!font || text.empty() || rect.getWidth() <= 2.f) return;
    const f32 pad = 4.f;
    const f32 maxW = Mc::max(2.f, rect.getWidth() - pad * 2.f);
    const f32 rawWidth = font->getStringWidth(text) * baseScale;
    const f32 fitScale = (rawWidth > maxW) ? baseScale * (maxW / rawWidth) : baseScale;
    const f32 drawnW = rawWidth * (fitScale / baseScale);
    const f32 drawnH = font->getHeight() * fitScale;
    const f32 x = rect.getX() + (rect.getWidth() - drawnW) * 0.5f;
    const f32 y = rect.getY() + (rect.getHeight() + drawnH) * 0.5f - 1.f;

    g->pushTransform();
    g->scale(fitScale, fitScale);
    g->translate((i32)std::round(x), (i32)std::round(y));
    if(shadow) {
        g->drawString(font, text, TextFX{.col_text = color, .offs_px = 1.f});
    } else {
        g->setColor(color);
        g->drawString(font, text);
    }
    g->popTransform();
}

void drawCardFrame(const McRect &r, Color bg, Color border, f32 radius) {
    if(r.getWidth() <= 1.f || r.getHeight() <= 1.f) return;
    if(ThemeManager::isLazer()) {
        const f32 corner = Mc::min(radius, Mc::min(r.getWidth(), r.getHeight()) * 0.5f);
        Lazer::SongSelectStyle::drawRoundedSheared(r.getX(), r.getY(), r.getWidth(), r.getHeight(), corner, 0.f, bg);
        g->setColor(border);
        g->drawRectf(Graphics::RectOptions{.x = r.getX() + 0.5f, .y = r.getY() + 0.5f,
                                           .width = r.getWidth() - 1.f, .height = r.getHeight() - 1.f,
                                           .lineThickness = 1.f, .cornerRadius = corner - 0.5f});
        return;
    }
    g->setColor(bg);
    g->fillRectf(Graphics::FillRectOptions{
        .x = r.getX(), .y = r.getY(), .width = r.getWidth(), .height = r.getHeight(), .cornerRadius = radius});
    g->setColor(border);
    g->drawRectf(Graphics::RectOptions{.x = r.getX() + 0.5f,
                                       .y = r.getY() + 0.5f,
                                       .width = r.getWidth() - 1.f,
                                       .height = r.getHeight() - 1.f,
                                       .lineThickness = 1.f,
                                       .cornerRadius = radius});
}

void drawCircleFilledAndBorder(vec2 center, f32 radius, Color fillCol, Color borderCol, f32 lineThickness) {
    if(radius <= 0.5f) return;
    const f32 d = radius * 2.f;
    if(fillCol.a > 0) {
        g->setColor(fillCol);
        g->fillRectf(Graphics::FillRectOptions{
            .x = center.x - radius, .y = center.y - radius, .width = d, .height = d, .cornerRadius = radius});
    }
    if(borderCol.a > 0 && lineThickness > 0.f && radius >= lineThickness * 0.5f) {
        g->setColor(borderCol);
        g->drawRectf(Graphics::RectOptions{.x = center.x - radius,
                                           .y = center.y - radius,
                                           .width = d,
                                           .height = d,
                                           .lineThickness = lineThickness,
                                           .cornerRadius = radius});
    }
}

void extractReplayTrack(const FinishedScore &score, bool flipY, std::vector<StudioCursorFrame> &outFrames,
                        std::vector<StudioTapEvent> &outTaps) {
    outFrames.clear();
    outTaps.clear();
    if(score.replay.empty()) return;

    outFrames.reserve(score.replay.size());
    outTaps.reserve(score.replay.size() / 4 + 16);

    i32 prevT = score.replay.front().cur_music_pos;
    bool prevK1 = false;
    bool prevK2 = false;

    for(const auto &f : score.replay) {
        const i32 t = Mc::max(prevT, f.cur_music_pos);
        prevT = t;

        const f32 x = f.x;
        const f32 y = flipY ? (384.f - f.y) : f.y;
        const bool k1 = (f.key_flags & (Replay::K1 | Replay::M1)) != 0;
        const bool k2 = (f.key_flags & (Replay::K2 | Replay::M2)) != 0;

        outFrames.push_back(StudioCursorFrame{t, x, y, k1, k2});
        if(k1 && !prevK1) outTaps.push_back(StudioTapEvent{t, x, y, 1});
        if(k2 && !prevK2) outTaps.push_back(StudioTapEvent{t, x, y, 2});

        prevK1 = k1;
        prevK2 = k2;
    }
}

[[nodiscard]] bool sampleCursorAt(const std::vector<StudioCursorFrame> &frames, f64 timeMS, vec2 &outPos,
                                  bool &outKeyHeld) {
    if(frames.empty()) return false;
    if(timeMS <= (f64)frames.front().timeMS) {
        outPos = vec2{frames.front().x, frames.front().y};
        outKeyHeld = frames.front().k1 || frames.front().k2;
        return true;
    }
    if(timeMS >= (f64)frames.back().timeMS) {
        outPos = vec2{frames.back().x, frames.back().y};
        outKeyHeld = frames.back().k1 || frames.back().k2;
        return true;
    }

    const i32 tFloor = (i32)std::floor(timeMS);
    const auto it = std::lower_bound(frames.begin(), frames.end(), tFloor,
                                     [](const StudioCursorFrame &fr, i32 t) { return fr.timeMS < t; });
    if(it == frames.begin()) {
        outPos = vec2{it->x, it->y};
        outKeyHeld = it->k1 || it->k2;
        return true;
    }
    if(it == frames.end()) {
        outPos = vec2{frames.back().x, frames.back().y};
        outKeyHeld = frames.back().k1 || frames.back().k2;
        return true;
    }

    const auto prev = it - 1;
    const f64 dt = (f64)(it->timeMS - prev->timeMS);
    if(dt <= 0.001) {
        outPos = vec2{it->x, it->y};
        outKeyHeld = it->k1 || it->k2;
        return true;
    }
    const f32 frac = (f32)Mc::clamp((timeMS - (f64)prev->timeMS) / dt, 0.0, 1.0);
    outPos = vec2{prev->x + (it->x - prev->x) * frac, prev->y + (it->y - prev->y) * frac};
    outKeyHeld = prev->k1 || prev->k2;
    return true;
}

[[nodiscard]] const StudioHitObj *findNearestHitObject(const std::vector<StudioHitObj> &objs, i32 timeMS,
                                                        i32 maxWindowMS) {
    if(objs.empty()) return nullptr;
    auto it = std::lower_bound(objs.begin(), objs.end(), timeMS,
                               [](const StudioHitObj &o, i32 t) { return o.timeMS < t; });
    const StudioHitObj *best = nullptr;
    i32 bestDist = maxWindowMS + 1;

    if(it != objs.end()) {
        const i32 d = std::abs(it->timeMS - timeMS);
        if(d < bestDist) {
            bestDist = d;
            best = &(*it);
        }
    }
    if(it != objs.begin()) {
        const auto prev = it - 1;
        const i32 d = std::abs(prev->timeMS - timeMS);
        if(d < bestDist) {
            bestDist = d;
            best = &(*prev);
        }
    }
    return best;
}

[[nodiscard]] const StudioTapEvent *findNearestTap(const std::vector<StudioTapEvent> &taps, i32 timeMS,
                                                   i32 maxWindowMS) {
    if(taps.empty()) return nullptr;
    auto it = std::lower_bound(taps.begin(), taps.end(), timeMS,
                               [](const StudioTapEvent &tap, i32 t) { return tap.timeMS < t; });
    const StudioTapEvent *best = nullptr;
    i32 bestDist = maxWindowMS + 1;

    if(it != taps.end()) {
        const i32 d = std::abs(it->timeMS - timeMS);
        if(d < bestDist) {
            bestDist = d;
            best = &(*it);
        }
    }
    if(it != taps.begin()) {
        const auto prev = it - 1;
        const i32 d = std::abs(prev->timeMS - timeMS);
        if(d < bestDist) {
            bestDist = d;
            best = &(*prev);
        }
    }
    return best;
}

[[nodiscard]] bool scanOsrHeader(const std::filesystem::path &path, const MD5Hash &targetHash,
                                 StudioCompareCandidate &out) {
    const std::string utf8Path = UniString::to_utf8(path.wstring());
    ByteBufferedFile::Reader reader(utf8Path);
    if(!reader.good()) return false;

    const u8 gamemode = reader.read<u8>();
    if(!reader.good() || gamemode != 0) return false;

    (void)reader.read<u32>();  // version

    MD5Hash mapMd5;
    if(!reader.read_hash_chars(mapMd5) || !reader.good()) return false;
    if(mapMd5 != targetHash) return false;

    std::string playerName = reader.read_string();
    reader.skip_string();  // replay_md5

    const u16 n300 = reader.read<u16>();
    const u16 n100 = reader.read<u16>();
    const u16 n50 = reader.read<u16>();
    (void)reader.read<u16>();  // nGeki
    (void)reader.read<u16>();  // nKatu
    const u16 nMiss = reader.read<u16>();
    const u32 scoreVal = reader.read<u32>();
    (void)reader.read<u16>();  // maxCombo
    (void)reader.read<u8>();   // perfect
    const LegacyFlags legacyMods = reader.read<LegacyFlags>();
    if(!reader.good()) return false;

    if(playerName.empty()) playerName = "Player";

    out = StudioCompareCandidate{};
    out.isExternalOsr = true;
    out.osrPath = utf8Path;
    out.playerName = playerName;
    out.score.score = scoreVal;
    out.score.num300s = n300;
    out.score.num100s = n100;
    out.score.num50s = n50;
    out.score.numMisses = nMiss;
    out.score.mods = Replay::Mods::from_legacy(legacyMods);
    out.score.playerName = playerName;

    const std::string modsStr = ScoreButton::getModsStringForDisplay(out.score.mods);
    out.label = fmt::format("{} - {}", playerName, formatAccuracyAndMisses(n300, n100, n50, nMiss));
    if(!modsStr.empty()) {
        out.label += fmt::format(" [{}]", modsStr);
    }
    return true;
}

[[nodiscard]] std::string resolveAiMapperScriptPath() {
    std::error_code ec;
    const std::filesystem::path exeDir = Mc::getFsPath(Mc::Paths::exe_dir());
    std::filesystem::path probe = exeDir;
    for(int depth = 0; depth < 7 && !probe.empty(); depth++) {
        const std::filesystem::path candidate = probe / "run_ai_mapper.py";
        if(std::filesystem::is_regular_file(candidate, ec)) {
            return UniString::to_utf8(candidate.wstring());
        }
        if(!probe.has_parent_path() || probe.parent_path() == probe) break;
        probe = probe.parent_path();
    }

    const std::filesystem::path fallback =
        LR"(C:\Users\Mirtrax\.t3\scratch\2026-12-15-yo-lets-do-something-stupid-e4fac523\run_ai_mapper.py)";
    if(std::filesystem::is_regular_file(fallback, ec)) {
        return UniString::to_utf8(fallback.wstring());
    }
    return {};
}

[[nodiscard]] std::wstring quoteWindowsArg(const std::wstring &arg) {
    if(arg.empty()) return L"\"\"";
    if(arg.find_first_of(L" \t\n\v\"") == std::wstring::npos) return arg;
    std::wstring out = L"\"";
    for(auto it = arg.begin();; ++it) {
        size_t backslashes = 0;
        while(it != arg.end() && *it == L'\\') {
            ++it;
            ++backslashes;
        }
        if(it == arg.end()) {
            out.append(backslashes * 2, L'\\');
            break;
        } else if(*it == L'"') {
            out.append(backslashes * 2 + 1, L'\\');
            out.push_back(L'"');
        } else {
            out.append(backslashes, L'\\');
            out.push_back(*it);
        }
    }
    out.push_back(L'"');
    return out;
}
}  // namespace

// ============================================================================
// FlatButton: crisp dark-studio pill/tab/action button built on UIButton
// ============================================================================
class StudioScreen::FlatButton final : public UIButton {
   public:
    explicit FlatButton(std::string text) : UIButton(0, 0, 0, 0, "", std::move(text)) {
        this->setDrawFrame(false);
        this->setDrawBackground(false);
    }

    void setStyle(Color bg, Color border, Color textCol, f32 radius = 5.f, f32 fontScale = 0.90f,
                  TEXT_JUSTIFICATION just = TEXT_JUSTIFICATION::CENTERED, bool drawShadow = false) {
        this->bgCol = bg;
        this->borderCol = border;
        this->txtCol = textCol;
        this->cornerRadius = radius;
        this->scale = fontScale;
        this->just = just;
        this->shadowText = drawShadow;
    }

    void draw() override {
        if(!this->bVisible || !this->bVisible2) return;

        const vec2 pos = this->getPos();
        const vec2 size = this->getSize();
        if(size.x <= 1.f || size.y <= 1.f) return;

        const bool enabled = this->bEnabled && !this->is_loading;
        Color bg = enabled ? this->bgCol : Colors::scale(this->bgCol, 0.55f);
        Color bd = enabled ? this->borderCol : Colors::scale(this->borderCol, 0.55f);
        Color tc = enabled ? this->txtCol : COL_MUTED;

        if(enabled && (this->isMouseInside() || this->bActive)) {
            bg = bg == COL_BTN_BG ? (this->bActive ? COL_SELECTED : COL_HOVER)
                                  : brightenColor(bg, this->bActive ? 0.16f : 0.09f);
            bd = COL_CYAN;
            if(tc.r > 40) tc = Colors::WHITE;
        }

        // Reuse Song Select's exact shear token, softly clamped only when a button is very narrow.
        const f32 shear = ThemeManager::isLazer()
                              ? Mc::min(Lazer::SongSelectStyle::SHEAR_X, size.x * 0.25f / size.y)
                              : 0.f;
        const f32 width = size.x - shear * size.y;
        const f32 labelX = pos.x + shear * size.y * 0.5f;
        if(shear > 0.f) {
            const f32 radius = Mc::min(this->cornerRadius, Mc::min(width, size.y) * 0.5f);
            Lazer::SongSelectStyle::drawRoundedSheared(pos.x, pos.y, width, size.y, radius, shear, bd);
            Lazer::SongSelectStyle::drawRoundedSheared(pos.x + 1.f + shear, pos.y + 1.f, width - 2.f,
                                                       size.y - 2.f, Mc::max(0.f, radius - 1.f), shear, bg);
        } else {
            drawCardFrame(McRect{pos.x, pos.y, size.x, size.y}, bg, bd, this->cornerRadius);
        }

        McFont *lazerFont = ThemeManager::isLazer() ? osu->getLazerFontSemi() : nullptr;
        McFont *font = lazerFont ? lazerFont : engine->getDefaultFont();
        if(!font || this->sText.empty()) return;
        const f32 fontScale = lazerFont && engine->getDefaultFont() && font->getHeight() > 0.f
                                  ? this->scale * ((f32)engine->getDefaultFont()->getHeight() / (f32)font->getHeight())
                                  : this->scale;

        if(this->just == TEXT_JUSTIFICATION::LEFT) {
            const f32 padX = 8.f * Osu::getUIScale();
            const f32 baseline = pos.y + (size.y + font->getHeight() * fontScale) * 0.5f - 1.f;
            drawTextFit(font, this->sText, labelX + padX, baseline, Mc::max(4.f, width - padX * 2.f), tc, fontScale,
                        this->shadowText);
        } else {
            drawTextCenterFit(font, this->sText, McRect{labelX, pos.y, width, size.y}, tc, fontScale,
                              this->shadowText);
        }
    }

   private:
    Color bgCol{COL_BTN_BG};
    Color borderCol{COL_BTN_BORDER};
    Color txtCol{COL_TEXT};
    f32 cornerRadius{5.f};
    f32 scale{0.90f};
    TEXT_JUSTIFICATION just{TEXT_JUSTIFICATION::CENTERED};
    bool shadowText{false};
};

// ============================================================================
// MissRowElement: clickable miss category row in Analysis tab
// ============================================================================
class StudioScreen::MissRowElement final : public CBaseUIElement {
   public:
    MissRowElement(StudioScreen *owner, CoachMissKind kind, std::string label, Color countCol)
        : CBaseUIElement(0, 0, 0, 0, ""), owner(owner), kind(kind), label(std::move(label)), countCol(countCol) {}

    void setCount(u32 c) { this->count = c; }
    [[nodiscard]] bool hasCount() const { return this->count > 0; }

    void draw() override {
        if(!this->bVisible) return;
        const vec2 pos = this->getPos();
        const vec2 size = this->getSize();
        if(size.x <= 4.f || size.y <= 4.f) return;

        if(this->isMouseInside() && this->count > 0) {
            g->setColor(rgba(104, 204, 244, 24));
            g->fillRectf(Graphics::FillRectOptions{
                .x = pos.x, .y = pos.y, .width = size.x, .height = size.y, .cornerRadius = 4.f});
        }

        McFont *font = engine->getDefaultFont();
        if(!font) return;

        const f32 s = Osu::getUIScale();
        const f32 padX = 4.f * s;
        const f32 textScale = 0.88f;
        const f32 baseline = pos.y + (size.y + font->getHeight() * textScale) * 0.5f - 1.f;
        const Color labelCol = this->count > 0 ? COL_TEXT : COL_MUTED;
        const Color valCol = this->count > 0 ? this->countCol : COL_MUTED;

        drawTextFit(font, this->label, pos.x + padX, baseline, size.x * 0.75f, labelCol, textScale, false);
        drawTextRightFit(font, fmt::format("{}", this->count), pos.x + size.x - padX, baseline, size.x * 0.22f, valCol,
                         textScale, false);
    }

   protected:
    void onMouseUpInside(MouseButtonFlags /*buttons*/) override {
        if(this->count > 0 && this->owner != nullptr) {
            soundEngine->play(osu->getSkin()->s_click_button);
            this->owner->jumpToMissCategory(this->kind);
        }
    }

   private:
    StudioScreen *owner{nullptr};
    CoachMissKind kind{CoachMissKind::MISSED_AIM};
    std::string label;
    Color countCol{COL_TEXT};
    u32 count{0};
};

// ============================================================================
// PlayfieldElement: interactive X-Ray replay playfield
// ============================================================================
class StudioScreen::PlayfieldElement final : public CBaseUIElement {
   public:
    explicit PlayfieldElement(StudioScreen *owner) : CBaseUIElement(0, 0, 0, 0, "studio_playfield"), owner(owner) {}

    void snapCamera() {
        const auto [targetCenter, targetZoom] = this->computeTargetCamera();
        this->camCenter = targetCenter;
        this->camZoom = targetZoom;
    }

    void tick() override {
        if(!this->bVisible || this->owner == nullptr) return;
        const auto [targetCenter, targetZoom] = this->computeTargetCamera();
        const f32 dt = Mc::clamp((f32)engine->getFrameTime(), 0.0001f, 0.1f);
        const f32 alpha = 1.f - std::exp(-12.f * dt);
        this->camCenter += (targetCenter - this->camCenter) * alpha;
        this->camZoom += (targetZoom - this->camZoom) * alpha;
    }

    void draw() override {
        if(!this->bVisible || this->owner == nullptr) return;

        const vec2 pos = this->getPos();
        const vec2 size = this->getSize();
        if(size.x < 40.f || size.y < 40.f) return;

        const f32 s = Osu::getUIScale();
        const f32 radius = 8.f * s;
        drawCardFrame(McRect{pos.x, pos.y, size.x, size.y}, COL_PLAYFIELD_BG, COL_BORDER, radius);

        const f32 pad = 24.f * s;
        const f32 availW = Mc::max(32.f, size.x - pad * 2.f);
        const f32 availH = Mc::max(32.f, size.y - pad * 2.f);
        const f32 baseScale = Mc::min(availW / 512.f, availH / 384.f);
        const f32 totalScale = baseScale * this->camZoom;

        auto osuToScreen = [&](vec2 osuPos) -> vec2 {
            return vec2{pos.x + size.x * 0.5f + (osuPos.x - this->camCenter.x) * totalScale,
                        pos.y + size.y * 0.5f + (osuPos.y - this->camCenter.y) * totalScale};
        };

        const McRect playfieldClip{pos.x + 1.f, pos.y + 1.f, size.x - 2.f, size.y - 2.f};
        g->pushClipRect(playfieldClip);

        // Faint 32-osu!px grid lines + 512x384 playfield frame
        {
            g->setColor(rgba(255, 255, 255, 9));
            const vec2 tl = osuToScreen(vec2{0.f, 0.f});
            const vec2 br = osuToScreen(vec2{512.f, 384.f});
            for(int gx = 0; gx <= 512; gx += 32) {
                const vec2 p0 = osuToScreen(vec2{(f32)gx, 0.f});
                g->drawLinef(p0.x, tl.y, p0.x, br.y);
            }
            for(int gy = 0; gy <= 384; gy += 32) {
                const vec2 p0 = osuToScreen(vec2{0.f, (f32)gy});
                g->drawLinef(tl.x, p0.y, br.x, p0.y);
            }
            g->setColor(rgba(255, 255, 255, 22));
            g->drawRectf(tl.x, tl.y, br.x - tl.x, br.y - tl.y);
        }

        const f64 t = this->owner->currentTimeMS;
        const i32 tInt = (i32)std::lround(t);
        const f32 appTime = StudioReplayGeometry::safeApproachTime(this->owner->approachTimeMS);

        // Keep only objects whose head is in its real approach window or whose tail is still fading out.
        const auto &objs = this->owner->hitObjects;
        if(!objs.empty()) {
            const i32 pastWindow = this->owner->maxHitObjectDurationMS + (i32)StudioReplayGeometry::POST_END_FADE_MS;
            const i32 earliestTime = tInt - pastWindow;
            const i32 latestTime = (i32)std::ceil(t + appTime);
            auto firstIt = std::lower_bound(objs.begin(), objs.end(), earliestTime,
                                            [](const StudioHitObj &o, i32 val) { return o.timeMS < val; });
            auto endIt = std::upper_bound(objs.begin(), objs.end(), latestTime,
                                          [](i32 val, const StudioHitObj &o) { return val < o.timeMS; });
            std::vector<size_t> visibleIndices;
            visibleIndices.reserve((size_t)(endIt - firstIt));
            for(auto it = endIt; it != firstIt;) {
                --it;
                if((f64)it->timeMS > t && !StudioReplayGeometry::visibleInFuture(t, it->timeMS, appTime)) continue;
                if(StudioReplayGeometry::objectAlpha(t, it->timeMS, it->endTimeMS, appTime) <= 0.f) continue;
                visibleIndices.push_back((size_t)(it - objs.begin()));
            }

            const auto isMissObject = [&](i32 timeMS) {
                if(this->owner->misses.empty()) return false;
                auto mIt = std::lower_bound(this->owner->misses.begin(), this->owner->misses.end(), timeMS - 5,
                                            [](const CoachMissDetail &m, i32 val) { return m.clickTimeMS < val; });
                return mIt != this->owner->misses.end() && std::abs(mIt->clickTimeMS - timeMS) <= 5;
            };

            const auto drawVisibleObjects = [&](SliderRenderer::Batch *sliderBatch) {
                if(sliderBatch != nullptr) {
                    for(const size_t index : visibleIndices) {
                        const StudioHitObj &obj = objs[index];
                        if(!obj.isSlider || obj.sliderPoints.empty() || (f64)obj.endTimeMS < t) continue;

                        const f32 r = Mc::max(3.f, obj.radius * totalScale);
                        std::vector<vec2> screenPoints;
                        screenPoints.reserve(obj.sliderPoints.size());
                        for(const vec2 point : obj.sliderPoints) screenPoints.push_back(osuToScreen(point));

                        SliderRenderer::SkinSettings skinSettings{osu->getSkin()};
                        skinSettings.o_slider_track_overridden = true;
                        skinSettings.c_slider_track_override = rgba(40, 55, 64, 205);
                        const Color border = isMissObject(obj.timeMS) ? rgba(251, 113, 133, 185)
                                                                        : rgba(202, 219, 241, 145);
                        const f32 fade = StudioReplayGeometry::objectAlpha(t, obj.timeMS, obj.endTimeMS, appTime);
                        sliderBatch->add((u32)index, SliderRenderer::Body{.points = screenPoints,
                                                                         .hitcircleDiameter = r * 2.f,
                                                                         .skinSettings = skinSettings,
                                                                         .undimmedColor = rgb(0x30454c),
                                                                         .borderColor = border,
                                                                         .alpha = fade * 0.9f});
                    }
                }

                for(const size_t index : visibleIndices) {
                    const StudioHitObj &obj = objs[index];
                    const vec2 scPos = osuToScreen(obj.pos);
                    const f32 r = Mc::max(3.f, obj.radius * totalScale);
                    const f32 fade = StudioReplayGeometry::objectAlpha(t, obj.timeMS, obj.endTimeMS, appTime);
                    const bool isPast = (f64)obj.endTimeMS < t;
                    // SliderRenderer reserves 8% for shadow. drawRectf centers strokes on the supplied radius.
                    const f32 visR = r * 0.92f;
                    const f32 stroke = Mc::min(visR, isPast ? Mc::max(1.5f, 1.8f * s) : Mc::max(2.2f, 2.5f * s));
                    const bool isMissObj = isMissObject(obj.timeMS);

                    if(sliderBatch != nullptr && obj.isSlider && !obj.sliderPoints.empty() && !isPast) {
                        // Batch::draw composites after its off-screen field pass; keep the playfield clip active there.
                        g->pushClipRect(playfieldClip);
                        sliderBatch->draw((u32)index);
                        g->popClipRect();
                    }

                    if(isPast) {
                        const Color fillCol = isMissObj ? rgba(251, 113, 133, (u8)std::lround(24.f * fade))
                                                        : rgba(255, 255, 255, (u8)std::lround(10.f * fade));
                        const Color ringCol = isMissObj ? rgba(251, 113, 133, (u8)std::lround(145.f * fade))
                                                        : rgba(148, 163, 184, (u8)std::lround(95.f * fade));
                        drawCircleFilledAndBorder(scPos, visR - stroke * 0.5f, fillCol, ringCol, stroke);
                        continue;
                    }

                    const Color fillCol = isMissObj ? rgba(251, 113, 133, (u8)std::lround(30.f * fade))
                                                    : rgba(255, 255, 255, (u8)std::lround(14.f * fade));
                    const Color ringCol = isMissObj ? rgba(251, 113, 133, (u8)std::lround(235.f * fade))
                                                    : rgba(236, 245, 255, (u8)std::lround(220.f * fade));
                    drawCircleFilledAndBorder(scPos, visR - stroke * 0.5f, fillCol, ringCol, stroke);

                    if(obj.isSlider && obj.repeatCount > 1) {
                        const vec2 sliderEnd = osuToScreen(obj.sliderEndPos);
                        const f32 markerRadius = Mc::max(3.f, visR * 0.42f);
                        drawCircleFilledAndBorder(sliderEnd, markerRadius,
                                                  rgba(20, 25, 30, (u8)std::lround(210.f * fade)),
                                                  rgba(203, 213, 225, (u8)std::lround(225.f * fade)),
                                                  Mc::max(1.4f, 1.7f * s));
                        if(obj.repeatCount > 2) {
                            drawCircleFilledAndBorder(scPos, markerRadius,
                                                      rgba(20, 25, 30, (u8)std::lround(210.f * fade)),
                                                      rgba(203, 213, 225, (u8)std::lround(225.f * fade)),
                                                      Mc::max(1.4f, 1.7f * s));
                        }
                    }

                    if(obj.isSlider && t >= obj.timeMS && t <= obj.endTimeMS && !obj.sliderPoints.empty()) {
                        const auto sample = StudioReplayGeometry::sampleSlider(obj.sliderPoints, t, obj.timeMS,
                                                                                obj.endTimeMS, obj.repeatCount);
                        const vec2 ballPos = osuToScreen(sample.position);
                        drawCircleFilledAndBorder(ballPos, Mc::max(2.5f, visR * 0.58f), COL_TRANSPARENT,
                                                  rgba(186, 230, 253, (u8)std::lround(115.f * fade)),
                                                  Mc::max(1.2f, 1.5f * s));
                        drawCircleFilledAndBorder(ballPos, Mc::max(2.2f, visR * 0.24f),
                                                  rgba(241, 245, 249, (u8)std::lround(235.f * fade)),
                                                  rgba(255, 255, 255, (u8)std::lround(250.f * fade)),
                                                  Mc::max(1.f, 1.2f * s));
                    }

                    if(obj.comboNumber > 0) {
                        McFont *comboFont = engine->getDefaultFont();
                        const f32 comboScale = comboFont != nullptr && comboFont->getHeight() > 0.f
                                                   ? Mc::min(1.f, visR * 1.15f / comboFont->getHeight())
                                                   : 0.85f;
                        drawTextCenterFit(comboFont, fmt::format("{}", obj.comboNumber),
                                          McRect{scPos.x - visR, scPos.y - visR, visR * 2.f, visR * 2.f},
                                          rgba(255, 255, 255, (u8)std::lround(245.f * fade)), comboScale, true);
                    }

                    if((f64)obj.timeMS > t && ((f64)obj.timeMS - t) <= (f64)appTime) {
                        const f32 remaining = (f32)((f64)obj.timeMS - t) / appTime;
                        const f32 appR = visR * (1.f + 2.2f * remaining);
                        const f32 appStroke = Mc::min(visR, Mc::max(1.8f, 2.0f * s));
                        drawCircleFilledAndBorder(scPos, appR - appStroke * 0.5f, COL_TRANSPARENT,
                                                  rgba(104, 204, 244, (u8)std::lround(175.f * fade)),
                                                  appStroke);
                    }
                }
            };

            if(osu != nullptr && osu->getSliderFrameBuffer() != nullptr) {
                SliderRenderer::Batch sliderBatch{osu->getSliderFrameBuffer()};
                drawVisibleObjects(&sliderBatch);
            } else {
                drawVisibleObjects(nullptr);
            }
        }

        // Draw Gold Ghost Trail & Cursor (behind user cursor)
        const StudioCompareCandidate *ghost = this->activeGhost();
        if(ghost != nullptr) {
            this->drawTrail(ghost->frames, t, true, osuToScreen, s);
        }

        // Draw User Cursor Comet Trail (last 240ms)
        this->drawTrail(this->owner->userFrames, t, false, osuToScreen, s);

        // Draw User Tap Markers within +-260ms
        std::vector<McRect> userPillRects;
        this->drawTapMarkers(this->owner->userTaps, t, false, "", osuToScreen, pos, size, s, userPillRects);

        // Draw Gold Ghost Tap Markers within +-260ms
        if(ghost != nullptr) {
            this->drawTapMarkers(ghost->taps, t, true, ghost->playerName, osuToScreen, pos, size, s, userPillRects);
        }

        g->popClipRect();

        // Top overlay readout pills inside playfield
        this->drawOverlayReadout(pos, size, s, t, ghost);
    }

   private:
    [[nodiscard]] const StudioCompareCandidate *activeGhost() const {
        if(this->owner->compareIndex > 0 && this->owner->compareIndex < this->owner->compareCandidates.size()) {
            const auto &cand = this->owner->compareCandidates[this->owner->compareIndex];
            if(!cand.isNone && cand.loaded && !cand.frames.empty()) return &cand;
        }
        return nullptr;
    }

    [[nodiscard]] std::pair<vec2, f32> computeTargetCamera() const {
        if(!this->owner->zoomCloseUp) {
            return {vec2{256.f, 192.f}, 1.0f};
        }

        const f64 t = this->owner->currentTimeMS;
        vec2 target{256.f, 192.f};
        bool found = false;

        // Prefer nearest miss within +-350ms
        if(!this->owner->misses.empty()) {
            const i32 tInt = (i32)std::lround(t);
            auto it = std::lower_bound(this->owner->misses.begin(), this->owner->misses.end(), tInt,
                                       [](const CoachMissDetail &m, i32 val) { return m.clickTimeMS < val; });
            i32 bestDist = 351;
            if(it != this->owner->misses.end() && std::abs(it->clickTimeMS - tInt) < bestDist) {
                bestDist = std::abs(it->clickTimeMS - tInt);
                target = it->circlePos;
                found = true;
            }
            if(it != this->owner->misses.begin()) {
                const auto prev = it - 1;
                if(std::abs(prev->clickTimeMS - tInt) < bestDist) {
                    target = prev->circlePos;
                    found = true;
                }
            }
        }

        if(!found && !this->owner->hitObjects.empty()) {
            const StudioHitObj *obj = findNearestHitObject(this->owner->hitObjects, (i32)std::lround(t), 120000);
            if(obj != nullptr) {
                target = obj->pos;
                found = true;
            }
        }

        if(!found) {
            bool held = false;
            (void)sampleCursorAt(this->owner->userFrames, t, target, held);
        }

        target.x = Mc::clamp(target.x, 76.f, 436.f);
        target.y = Mc::clamp(target.y, 58.f, 326.f);
        return {target, 2.1f};
    }

    template <typename ProjFn>
    void drawTrail(const std::vector<StudioCursorFrame> &frames, f64 t, bool isGhost, ProjFn &&osuToScreen, f32 s) {
        if(frames.empty()) return;

        const f64 startT = t - 240.0;
        vec2 curP{0.f};
        bool dummyHeld = false;
        if(!sampleCursorAt(frames, startT, curP, dummyHeld)) return;
        f64 curT = startT;

        auto it = std::lower_bound(frames.begin(), frames.end(), (i32)std::floor(startT),
                                   [](const StudioCursorFrame &fr, i32 val) { return fr.timeMS < val; });

        auto drawSeg = [&](f64 t0, vec2 p0, f64 t1, vec2 p1) {
            if(t1 <= t0) return;
            const f64 midT = 0.5 * (t0 + t1);
            const vec2 midP = (p0 + p1) * 0.5f;
            const f32 ageFrac = Mc::clamp((f32)((midT - startT) / 240.0), 0.12f, 1.f);
            Color segCol = COL_GOLD;
            if(!isGhost) {
                segCol = COL_CYAN;
                const StudioHitObj *nearest =
                    findNearestHitObject(this->owner->hitObjects, (i32)std::lround(midT), 320);
                if(nearest != nullptr) {
                    if(vec::length(midP - nearest->pos) <= nearest->radius) {
                        segCol = COL_GREEN;
                    } else if(midT > (f64)nearest->timeMS) {
                        segCol = COL_ORANGE;
                    } else {
                        segCol = COL_CYAN;
                    }
                }
            }
            const u8 alpha = (u8)std::lround((isGhost ? 200.f : 235.f) * ageFrac);
            const vec2 sp0 = osuToScreen(p0);
            const vec2 sp1 = osuToScreen(p1);
            const vec2 dir = sp1 - sp0;
            const f32 len = vec::length(dir);
            if(len < 0.2f) return;

            const vec2 perpNorm{-dir.y / len, dir.x / len};
            const f32 halfW = (isGhost ? 1.05f : 1.30f) * s;
            const vec2 glowPerp = perpNorm * (halfW * 1.85f);
            const vec2 corePerp = perpNorm * halfW;
            const Color glowCol = withAlpha(segCol, (u8)std::lround((f32)alpha * 0.26f));
            const Color coreCol = withAlpha(segCol, alpha);

            g->drawQuad(sp0 - glowPerp, sp1 - glowPerp, sp1 + glowPerp, sp0 + glowPerp, glowCol, glowCol, glowCol,
                        glowCol);
            g->drawQuad(sp0 - corePerp, sp1 - corePerp, sp1 + corePerp, sp0 + corePerp, coreCol, coreCol, coreCol,
                        coreCol);
            drawCircleFilledAndBorder(sp1, halfW, coreCol, COL_TRANSPARENT, 0.f);
        };

        for(; it != frames.end(); ++it) {
            if((f64)it->timeMS > t) break;
            if((f64)it->timeMS > curT) {
                const vec2 nextP{it->x, it->y};
                if(vec::length(osuToScreen(nextP) - osuToScreen(curP)) >= 0.75f) {
                    drawSeg(curT, curP, (f64)it->timeMS, nextP);
                    curT = (f64)it->timeMS;
                    curP = nextP;
                }
            }
        }

        vec2 endP{0.f};
        bool keyHeld = false;
        if(sampleCursorAt(frames, t, endP, keyHeld)) {
            if(t > curT) drawSeg(curT, curP, t, endP);

            Color dotCol = COL_GOLD;
            if(!isGhost) {
                dotCol = COL_CYAN;
                const StudioHitObj *nearest = findNearestHitObject(this->owner->hitObjects, (i32)std::lround(t), 320);
                if(nearest != nullptr) {
                    if(vec::length(endP - nearest->pos) <= nearest->radius) {
                        dotCol = COL_GREEN;
                    } else if(t > (f64)nearest->timeMS) {
                        dotCol = COL_ORANGE;
                    }
                }
            }
            const vec2 scEnd = osuToScreen(endP);
            const f32 dotR = (isGhost ? 4.5f : 5.2f) * s;
            drawCircleFilledAndBorder(scEnd, dotR, dotCol, keyHeld ? Colors::WHITE : COL_TRANSPARENT,
                                      keyHeld ? Mc::max(1.2f, 1.5f * s) : 0.f);
        }
    }

    template <typename ProjFn>
    void drawTapMarkers(const std::vector<StudioTapEvent> &taps, f64 t, bool isGhost, std::string_view ghostName,
                        ProjFn &&osuToScreen, vec2 pfPos, vec2 pfSize, f32 s, std::vector<McRect> &userPillRects) {
        if(taps.empty()) return;

        const i32 tInt = (i32)std::lround(t);
        auto it = std::lower_bound(taps.begin(), taps.end(), tInt - 260,
                                   [](const StudioTapEvent &tap, i32 val) { return tap.timeMS < val; });
        McFont *font = engine->getDefaultFont();
        const f32 pillScale = 0.78f;

        for(; it != taps.end(); ++it) {
            if(it->timeMS > tInt + 260) break;
            const f32 age = 1.f - Mc::clamp((f32)std::abs(it->timeMS - tInt) / 260.f, 0.f, 1.f);
            if(age <= 0.05f) continue;

            const vec2 scPos = osuToScreen(vec2{it->x, it->y});
            const Color baseCol = isGhost ? COL_GOLD : COL_CYAN;
            const Color textDark = isGhost ? COL_GOLD_DARK : COL_CYAN_DARK;
            const u8 a = (u8)std::lround(235.f * age);

            drawCircleFilledAndBorder(scPos, 10.f * s, COL_TRANSPARENT, withAlpha(baseCol, a),
                                      Mc::max(1.5f, 2.2f * s));
            drawCircleFilledAndBorder(scPos, 3.2f * s, withAlpha(baseCol, a), COL_TRANSPARENT, 0.f);

            if(!font) continue;

            std::string keyOrName = isGhost ? std::string(ghostName.empty() ? "Ghost" : ghostName)
                                            : (it->finger == 1 ? this->owner->k1Label : this->owner->k2Label);
            if(isGhost && keyOrName.size() > 10) keyOrName.resize(10);

            std::string pillText = keyOrName;
            const StudioHitObj *nearest = findNearestHitObject(this->owner->hitObjects, it->timeMS, 250);
            if(nearest != nullptr) {
                const i32 deltaRealMs = (i32)std::lround((f32)(it->timeMS - nearest->timeMS) / this->owner->clockRate);
                pillText = fmt::format("{} {}", keyOrName, formatSignedIntMs(deltaRealMs));
            }
            if(!isGhost) {
                if(const auto depthMm = this->owner->findAnalogTapDepth(it->timeMS, it->finger)) {
                    pillText += fmt::format(" | {:.1f}mm", *depthMm);
                }
            }

            const f32 pillW = Mc::max(44.f * s, font->getStringWidth(pillText) * pillScale + 12.f * s);
            const f32 pillH = 18.f * s;
            f32 pillX = scPos.x + 13.f * s;
            f32 pillY = scPos.y - pillH * 0.5f;

            // Clamp inside playfield rect
            pillX = Mc::clamp(pillX, pfPos.x + 6.f * s, pfPos.x + pfSize.x - pillW - 6.f * s);
            pillY = Mc::clamp(pillY, pfPos.y + 34.f * s, pfPos.y + pfSize.y - pillH - 6.f * s);

            McRect pillRect{pillX, pillY, pillW, pillH};
            if(isGhost) {
                for(const auto &ur : userPillRects) {
                    if(pillRect.intersects(ur)) {
                        pillY = ur.getMaxY() + 4.f * s;
                        if(pillY + pillH > pfPos.y + pfSize.y - 6.f * s) {
                            pillY = Mc::max(pfPos.y + 34.f * s, ur.getY() - pillH - 4.f * s);
                        }
                        pillRect = McRect{pillX, pillY, pillW, pillH};
                    }
                }
            } else {
                userPillRects.push_back(pillRect);
            }

            g->setColor(withAlpha(baseCol, a));
            g->fillRectf(Graphics::FillRectOptions{.x = pillRect.getX(),
                                                   .y = pillRect.getY(),
                                                   .width = pillRect.getWidth(),
                                                   .height = pillRect.getHeight(),
                                                   .cornerRadius = 4.f * s});
            drawTextCenterFit(font, pillText, pillRect, withAlpha(textDark, a), pillScale, false);
        }
    }

    void drawOverlayReadout(vec2 pfPos, vec2 pfSize, f32 s, f64 t, const StudioCompareCandidate *ghost) {
        McFont *font = engine->getDefaultFont();
        if(!font) return;

        const f32 pad = 8.f * s;
        const f32 pillH = 24.f * s;
        const f32 textScale = 0.80f;
        const i32 tInt = (i32)std::lround(t);

        // Right pill: MM:SS.cc | 0.20x
        const u32 curU = (u32)Mc::max(0, tInt);
        const std::string timeText =
            fmt::format("{}.{:02d} | {:.2f}x", formatMMSS(curU), (curU % 1000) / 10, this->owner->playbackSpeed);
        const f32 timePillW = Mc::max(90.f * s, font->getStringWidth(timeText) * textScale + 16.f * s);
        const McRect timeRect{pfPos.x + pfSize.x - pad - timePillW, pfPos.y + pad, timePillW, pillH};
        drawCardFrame(timeRect, rgba(20, 25, 30, 224), rgba(255, 255, 255, 30), 6.f * s);
        drawTextCenterFit(font, timeText, timeRect, COL_TEXT, textScale, false);

        // Left pill: You: <Key> +/-XXms (early/late/hit) | Ghost: ...
        std::string youStr = "You: --";
        Color youCol = COL_MUTED;

        // Check miss within +-150ms first
        const CoachMissDetail *nearMiss = nullptr;
        if(!this->owner->misses.empty()) {
            auto mIt = std::lower_bound(this->owner->misses.begin(), this->owner->misses.end(), tInt,
                                        [](const CoachMissDetail &m, i32 val) { return m.clickTimeMS < val; });
            i32 bestD = 151;
            if(mIt != this->owner->misses.end() && std::abs(mIt->clickTimeMS - tInt) < bestD) {
                bestD = std::abs(mIt->clickTimeMS - tInt);
                nearMiss = &(*mIt);
            }
            if(mIt != this->owner->misses.begin()) {
                const auto prev = mIt - 1;
                if(std::abs(prev->clickTimeMS - tInt) < bestD) {
                    nearMiss = &(*prev);
                }
            }
        }

        if(nearMiss != nullptr) {
            if(nearMiss->hasNearestTap) {
                const std::string &kLbl =
                    (nearMiss->nearestTapFinger == 1) ? this->owner->k1Label : this->owner->k2Label;
                const i32 realDelta = (i32)std::lround((f32)nearMiss->tapOffsetMS / this->owner->clockRate);
                youStr = fmt::format("You: {} {} ({})", kLbl, formatSignedIntMs(realDelta), nearMiss->shortReason);
                if(const auto depthMm =
                       this->owner->findAnalogTapDepth(nearMiss->nearestTapMS, nearMiss->nearestTapFinger)) {
                    youStr += fmt::format(" | {:.1f}mm", *depthMm);
                }
            } else {
                youStr = fmt::format("You: ({})", nearMiss->shortReason);
            }
            youCol = COL_RED;
        } else if(const StudioTapEvent *tap = findNearestTap(this->owner->userTaps, tInt, 260)) {
            const std::string &kLbl = (tap->finger == 1) ? this->owner->k1Label : this->owner->k2Label;
            if(const StudioHitObj *obj = findNearestHitObject(this->owner->hitObjects, tap->timeMS, 250)) {
                const i32 delta = (i32)std::lround((f32)(tap->timeMS - obj->timeMS) / this->owner->clockRate);
                const char *tag = std::abs(delta) <= 12 ? "hit" : (delta < 0 ? "early" : "late");
                youStr = fmt::format("You: {} {} ({})", kLbl, formatSignedIntMs(delta), tag);
                youCol = std::abs(delta) <= 12 ? COL_GREEN : COL_YELLOW;
            } else {
                youStr = fmt::format("You: {}", kLbl);
                youCol = COL_CYAN;
            }
            if(const auto depthMm = this->owner->findAnalogTapDepth(tap->timeMS, tap->finger)) {
                youStr += fmt::format(" | {:.1f}mm", *depthMm);
            }
        }

        std::string ghostStr;
        std::string fullLeft = youStr;
        if(ghost != nullptr) {
            ghostStr = fmt::format("{}: --", ghost->playerName);
            if(const StudioTapEvent *gtap = findNearestTap(ghost->taps, tInt, 260)) {
                if(const StudioHitObj *obj = findNearestHitObject(this->owner->hitObjects, gtap->timeMS, 250)) {
                    const i32 delta = (i32)std::lround((f32)(gtap->timeMS - obj->timeMS) / this->owner->clockRate);
                    const char *tag = std::abs(delta) <= 12 ? "hit" : (delta < 0 ? "early" : "late");
                    ghostStr = fmt::format("{}: {} ({})", ghost->playerName, formatSignedIntMs(delta), tag);
                } else {
                    ghostStr = fmt::format("{}: tap", ghost->playerName);
                }
            }
            fullLeft += "  |  " + ghostStr;
        }

        const f32 maxLeftW = Mc::max(80.f, timeRect.getX() - (pfPos.x + pad * 2.f));
        const f32 rawFullW = font->getStringWidth(fullLeft) * textScale;
        const f32 desiredW = Mc::min(maxLeftW, rawFullW + 18.f * s);
        const McRect leftRect{pfPos.x + pad, pfPos.y + pad, desiredW, pillH};
        drawCardFrame(leftRect, rgba(20, 25, 30, 224), rgba(255, 255, 255, 30), 6.f * s);

        const f32 baseline = leftRect.getY() + (leftRect.getHeight() + font->getHeight() * textScale) * 0.5f - 1.f;
        const f32 availTxtW = Mc::max(10.f, desiredW - 18.f * s);
        if(ghost == nullptr) {
            drawTextFit(font, youStr, leftRect.getX() + 9.f * s, baseline, availTxtW, youCol, textScale, false);
        } else {
            const f32 fitRatio = (rawFullW > availTxtW && rawFullW > 1.f) ? (availTxtW / rawFullW) : 1.f;
            const f32 scaledText = textScale * fitRatio;
            const f32 youW = font->getStringWidth(youStr) * scaledText;
            const std::string sep = "  |  ";
            const f32 sepW = font->getStringWidth(sep) * scaledText;
            f32 tx = leftRect.getX() + 9.f * s;
            drawTextFit(font, youStr, tx, baseline, availTxtW, youCol, scaledText, false);
            tx += youW;
            drawTextFit(font, sep, tx, baseline, availTxtW, COL_MUTED, scaledText, false);
            tx += sepW;
            drawTextFit(font, ghostStr, tx, baseline, Mc::max(4.f, leftRect.getMaxX() - 9.f * s - tx), COL_GOLD,
                        scaledText, false);
        }
    }

    StudioScreen *owner{nullptr};
    vec2 camCenter{256.f, 192.f};
    f32 camZoom{1.f};
};

// ============================================================================
// TimelineElement: 48-bucket heatbar + miss ticks + draggable slice handles
// ============================================================================
class StudioScreen::TimelineElement final : public CBaseUIElement {
   public:
    explicit TimelineElement(StudioScreen *owner) : CBaseUIElement(0, 0, 0, 0, "studio_timeline"), owner(owner) {}

    [[nodiscard]] bool isDraggingPlayhead() const { return this->dragMode != DragMode::NONE; }

    void draw() override {
        if(!this->bVisible || this->owner == nullptr) return;
        const vec2 pos = this->getPos();
        const vec2 size = this->getSize();
        if(size.x < 40.f || size.y < 20.f) return;

        const f32 s = Osu::getUIScale();
        drawCardFrame(McRect{pos.x, pos.y, size.x, size.y}, COL_TIMELINE_BG, COL_BTN_BORDER, 6.f * s);

        const f32 padX = 6.f * s;
        const f32 innerW = Mc::max(10.f, size.x - padX * 2.f);
        const f32 innerX = pos.x + padX;
        const f32 heatBottom = pos.y + size.y - 5.f * s;
        const f32 heatMaxH = Mc::max(12.f, size.y * 0.56f);

        // 48 miss-density heatbars
        const f32 slotW = innerW / 48.f;
        const f32 barGap = Mc::min(2.f * s, slotW * 0.25f);
        const f32 barW = Mc::max(1.5f, slotW - barGap);
        for(size_t i = 0; i < 48; i++) {
            const u32 c = this->owner->heatBuckets[i];
            f32 hFrac = 0.24f;
            Color col = rgba(52, 211, 153, 56);
            if(c == 1) {
                hFrac = 0.58f;
                col = rgba(251, 191, 36, 130);
            } else if(c >= 2) {
                hFrac = Mc::min(1.0f, 0.72f + (f32)(c - 2) * 0.14f);
                col = rgba(251, 113, 133, 190);
            }
            const f32 bh = heatMaxH * hFrac;
            const f32 bx = innerX + (f32)i * slotW;
            g->setColor(col);
            g->fillRectf(bx, heatBottom - bh, barW, bh);
        }

        const f32 totalLen = (f32)Mc::max<u32>(this->owner->totalLengthMS, 1u);

        // Red miss tick marks along the top
        const f32 tickH = 10.f * s;
        const f32 tickW = Mc::max(2.5f, 3.f * s);
        g->setColor(COL_RED);
        for(const auto &m : this->owner->misses) {
            const f32 frac = Mc::clamp((f32)m.clickTimeMS / totalLen, 0.f, 1.f);
            const f32 tx = innerX + frac * innerW - tickW * 0.5f;
            g->fillRectf(tx, pos.y + 4.f * s, tickW, tickH);
        }

        // Highlighted green slice range [sliceStartMS .. sliceEndMS]
        const f32 inFrac = Mc::clamp((f32)this->owner->sliceStartMS / totalLen, 0.f, 1.f);
        const f32 outFrac = Mc::clamp((f32)this->owner->sliceEndMS / totalLen, inFrac, 1.f);
        const f32 xIn = innerX + inFrac * innerW;
        const f32 xOut = innerX + outFrac * innerW;
        const f32 sliceW = Mc::max(2.f, xOut - xIn);
        const f32 edgeGrab = 12.f * s;
        const f32 mx = mouse->getPos().x;
        const bool isSliceHovered = this->isMouseInside() && (mx >= xIn - edgeGrab && mx <= xOut + edgeGrab);
        const bool isSliceActive = (this->dragMode == DragMode::SLICE_IN || this->dragMode == DragMode::SLICE_OUT ||
                                    this->dragMode == DragMode::MOVE_SLICE);

        g->setColor((isSliceHovered || isSliceActive) ? rgba(52, 211, 153, 85) : rgba(16, 185, 129, 55));
        g->fillRectf(xIn, pos.y + 2.f, sliceW, size.y - 4.f);
        g->setColor(COL_GREEN);
        g->fillRectf(xIn, pos.y + 2.f, sliceW, 2.f);
        g->fillRectf(xIn, pos.y + size.y - 4.f, sliceW, 2.f);

        // Subtle center move-grip when slice is wide enough
        if((xOut - xIn) >= 34.f * s) {
            const f32 centerX = (xIn + xOut) * 0.5f;
            const f32 gripH = 18.f * s;
            const f32 gripY = pos.y + (size.y - gripH) * 0.5f;
            const f32 gripW = Mc::max(1.5f, 2.f * s);
            const f32 gripSpacing = 4.5f * s;
            g->setColor((isSliceHovered || isSliceActive) ? rgba(236, 253, 245, 200) : rgba(167, 243, 208, 130));
            for(int k = -1; k <= 1; k++) {
                g->fillRectf(centerX + (f32)k * gripSpacing - gripW * 0.5f, gripY, gripW, gripH);
            }
        }

        // Two chunky draggable green handle bars with vertical dark grip notches
        const f32 handleW = 10.f * s;
        auto drawHandle = [&](f32 cx) {
            const f32 hx = Mc::clamp(cx - handleW * 0.5f, pos.x + 1.f, pos.x + size.x - handleW - 1.f);
            g->setColor((isSliceHovered || isSliceActive) ? COL_GREEN : COL_GREEN_BTN);
            g->fillRectf(Graphics::FillRectOptions{
                .x = hx, .y = pos.y + 1.f, .width = handleW, .height = size.y - 2.f, .cornerRadius = 3.f * s});
            g->setColor(COL_GREEN_DARK);
            const f32 notchW = Mc::max(1.5f, 1.6f * s);
            const f32 notchH = size.y * 0.42f;
            const f32 notchY = pos.y + (size.y - notchH) * 0.5f;
            g->fillRectf(hx + handleW * 0.34f - notchW * 0.5f, notchY, notchW, notchH);
            g->fillRectf(hx + handleW * 0.66f - notchW * 0.5f, notchY, notchW, notchH);
        };
        drawHandle(xIn);
        drawHandle(xOut);

        // Thick cyan vertical playhead line
        const f32 curFrac = Mc::clamp((f32)(this->owner->currentTimeMS / (f64)totalLen), 0.f, 1.f);
        const f32 xCur = innerX + curFrac * innerW;
        const f32 playheadW = Mc::max(2.5f, 3.f * s);
        g->setColor(COL_CYAN);
        g->fillRectf(xCur - playheadW * 0.5f, pos.y + 1.f, playheadW, size.y - 2.f);
    }

   protected:
    void onMouseDownInside(MouseButtonFlags buttons) override {
        if(!flags::has<MouseButtonFlags::MF_LEFT>(buttons) || this->owner == nullptr) return;
        const vec2 pos = this->getPos();
        const vec2 size = this->getSize();
        const f32 s = Osu::getUIScale();
        const f32 padX = 6.f * s;
        const f32 innerW = Mc::max(10.f, size.x - padX * 2.f);
        const f32 innerX = pos.x + padX;
        const f32 totalLen = (f32)Mc::max<u32>(this->owner->totalLengthMS, 1u);

        const f32 xIn = innerX + Mc::clamp((f32)this->owner->sliceStartMS / totalLen, 0.f, 1.f) * innerW;
        const f32 xOut = innerX + Mc::clamp((f32)this->owner->sliceEndMS / totalLen, 0.f, 1.f) * innerW;
        const f32 mx = mouse->getPos().x;
        const f32 edgeGrab = 12.f * s;

        if((xOut - xIn) >= 32.f * s) {
            if(mx >= xIn - edgeGrab && mx <= xIn + edgeGrab * 0.65f) {
                this->dragMode = DragMode::SLICE_IN;
            } else if(mx >= xOut - edgeGrab * 0.65f && mx <= xOut + edgeGrab) {
                this->dragMode = DragMode::SLICE_OUT;
            } else if(mx > xIn + edgeGrab * 0.65f && mx < xOut - edgeGrab * 0.65f) {
                this->dragMode = DragMode::MOVE_SLICE;
            } else {
                this->dragMode = DragMode::PLAYHEAD;
            }
        } else {
            if(mx >= xIn && mx <= xOut) {
                this->dragMode = DragMode::MOVE_SLICE;
            } else if(mx >= xIn - edgeGrab && mx < xIn) {
                this->dragMode = DragMode::SLICE_IN;
            } else if(mx > xOut && mx <= xOut + edgeGrab) {
                this->dragMode = DragMode::SLICE_OUT;
            } else {
                this->dragMode = DragMode::PLAYHEAD;
            }
        }

        this->dragStartMouseX = mx;
        this->dragStartInMS = this->owner->sliceStartMS;
        this->dragStartOutMS = this->owner->sliceEndMS;

        this->lockCapture();
        if(this->dragMode != DragMode::MOVE_SLICE) {
            this->applyMouseX(mx);
        }
    }

    void onCapturedMouseMove() override {
        if(this->dragMode != DragMode::NONE) {
            this->applyMouseX(mouse->getPos().x);
        }
    }

    void onMouseUpInside(MouseButtonFlags /*buttons*/) override { this->dragMode = DragMode::NONE; }
    void onMouseUpOutside(MouseButtonFlags /*buttons*/) override { this->dragMode = DragMode::NONE; }
    void onMouseCancel() override { this->dragMode = DragMode::NONE; }

   private:
    enum class DragMode : u8 { NONE, SLICE_IN, SLICE_OUT, MOVE_SLICE, PLAYHEAD };

    void applyMouseX(f32 mx) {
        if(this->owner == nullptr) return;
        const vec2 pos = this->getPos();
        const vec2 size = this->getSize();
        const f32 s = Osu::getUIScale();
        const f32 padX = 6.f * s;
        const f32 innerW = Mc::max(10.f, size.x - padX * 2.f);
        const u32 totalMS = Mc::max<u32>(this->owner->totalLengthMS, 1u);

        if(this->dragMode == DragMode::MOVE_SLICE) {
            const u32 span = (this->dragStartOutMS >= this->dragStartInMS)
                                 ? (this->dragStartOutMS - this->dragStartInMS)
                                 : 0u;
            const f64 deltaMS = ((f64)(mx - this->dragStartMouseX) / (f64)innerW) * (f64)totalMS;
            const f64 maxIn = (f64)((totalMS > span) ? (totalMS - span) : 0u);
            const u32 newIn = (u32)std::lround(Mc::clamp((f64)this->dragStartInMS + deltaMS, 0.0, maxIn));
            const u32 newOut = Mc::min(totalMS, newIn + span);
            this->owner->sliceStartMS = newIn;
            this->owner->sliceEndMS = newOut;
            this->owner->currentTimeMS = (f64)this->owner->sliceStartMS;
            this->owner->syncStudioMusic(true);
            this->owner->updateFullMapButton();
            return;
        }

        const f32 frac = Mc::clamp((mx - (pos.x + padX)) / innerW, 0.f, 1.f);
        const u32 ms = (u32)std::lround(frac * (f32)totalMS);
        const u32 minGap = Mc::min<u32>(1000u, totalMS);

        if(this->dragMode == DragMode::SLICE_IN) {
            this->owner->sliceStartMS = (this->owner->sliceEndMS > minGap)
                                            ? Mc::min(ms, this->owner->sliceEndMS - minGap)
                                            : 0u;
            this->owner->currentTimeMS = (f64)this->owner->sliceStartMS;
        } else if(this->dragMode == DragMode::SLICE_OUT) {
            this->owner->sliceEndMS = Mc::clamp(ms, Mc::min(totalMS, this->owner->sliceStartMS + minGap), totalMS);
            this->owner->currentTimeMS = (f64)this->owner->sliceEndMS;
        } else if(this->dragMode == DragMode::PLAYHEAD) {
            this->owner->currentTimeMS = (f64)ms;
        }
        this->owner->syncStudioMusic(true);
        if(this->dragMode == DragMode::SLICE_IN || this->dragMode == DragMode::SLICE_OUT) {
            this->owner->updateFullMapButton();
        }
    }

    StudioScreen *owner{nullptr};
    DragMode dragMode{DragMode::NONE};
    f32 dragStartMouseX{0.f};
    u32 dragStartInMS{0};
    u32 dragStartOutMS{0};
};

// ============================================================================
// StudioScreen lifecycle & setup
// ============================================================================
StudioScreen::StudioScreen() : ScreenBackable() {
    this->backButton->setVisible(false);

    // Top bar buttons
    this->audioBtn = new FlatButton("Audio: Off");
    this->audioBtn->setStyle(COL_BTN_BG, COL_BTN_BORDER, COL_TEXT, 5.f, 0.85f);
    this->audioBtn->setClickCallback([this] {
        soundEngine->play(osu->getSkin()->s_click_button);
        this->toggleAudio();
    });
    this->addBaseUIElement(this->audioBtn);

    this->zoomBtn = new FlatButton("Zoom: Whole Map");
    this->zoomBtn->setStyle(COL_BTN_BG, COL_BTN_BORDER, COL_TEXT, 5.f, 0.85f);
    this->zoomBtn->setClickCallback([this] {
        soundEngine->play(osu->getSkin()->s_click_button);
        this->zoomCloseUp = !this->zoomCloseUp;
        this->updateZoomLabel();
    });
    this->addBaseUIElement(this->zoomBtn);

    this->backBtn = new FlatButton("Back");
    this->backBtn->setStyle(COL_BTN_BG, COL_BTN_BORDER, COL_TEXT, 5.f, 0.85f);
    this->backBtn->setClickCallback([this] {
        soundEngine->play(osu->getSkin()->s_menu_back);
        this->onBack();
    });
    this->addBaseUIElement(this->backBtn);

    // Playfield & Timeline
    this->playfield = new PlayfieldElement(this);
    this->addBaseUIElement(this->playfield);

    this->timeline = new TimelineElement(this);
    this->addBaseUIElement(this->timeline);

    // Transport step buttons: -5s, -1s, -10ms, +10ms, +1s, +5s
    const std::array<const char *, 6> stepLabels{"-5s", "-1s", "-10ms", "+10ms", "+1s", "+5s"};
    const std::array<i32, 6> stepDeltas{-5000, -1000, -10, 10, 1000, 5000};
    for(size_t i = 0; i < 6; i++) {
        auto *btn = new FlatButton(stepLabels[i]);
        btn->setStyle(COL_BTN_BG, COL_BTN_BORDER, COL_TEXT, 6.f, 0.94f);
        const i32 delta = stepDeltas[i];
        btn->setClickCallback([this, delta] {
            soundEngine->play(osu->getSkin()->s_click_button);
            this->stepTime(delta);
        });
        this->stepBtns[i] = btn;
        this->addBaseUIElement(btn);
    }

    this->playPauseBtn = new FlatButton("Pause");
    this->playPauseBtn->setStyle(COL_CYAN, COL_CYAN, COL_CYAN_DARK, 6.f, 0.98f);
    this->playPauseBtn->setClickCallback([this] {
        soundEngine->play(osu->getSkin()->s_click_button);
        this->togglePlayPause();
    });
    this->addBaseUIElement(this->playPauseBtn);

    this->prevMissBtn = new FlatButton("< Miss");
    this->prevMissBtn->setStyle(COL_BTN_BG, COL_BTN_BORDER, COL_TEXT, 6.f, 0.94f);
    this->prevMissBtn->setClickCallback([this] {
        soundEngine->play(osu->getSkin()->s_click_button);
        this->jumpToMiss(false);
    });
    this->addBaseUIElement(this->prevMissBtn);

    this->nextMissBtn = new FlatButton("Miss >");
    this->nextMissBtn->setStyle(COL_BTN_BG, COL_BTN_BORDER, COL_TEXT, 6.f, 0.94f);
    this->nextMissBtn->setClickCallback([this] {
        soundEngine->play(osu->getSkin()->s_click_button);
        this->jumpToMiss(true);
    });
    this->addBaseUIElement(this->nextMissBtn);

    const std::array<const char *, 4> spdLabels{"0.1x", "0.2x", "0.5x", "1.0x"};
    const std::array<f32, 4> spdVals{0.10f, 0.20f, 0.50f, 1.00f};
    for(size_t i = 0; i < 4; i++) {
        auto *btn = new FlatButton(spdLabels[i]);
        const f32 spd = spdVals[i];
        btn->setClickCallback([this, spd] {
            soundEngine->play(osu->getSkin()->s_click_button);
            this->setPlaybackSpeed(spd);
        });
        this->speedBtns[i] = btn;
        this->addBaseUIElement(btn);
    }

    // Slice controls
    this->sliceSpeedSlider = new UISlider(0, 0, 100, 34, "studio_slice_speed");
    this->sliceSpeedSlider->setBounds(0.50f, 2.00f);
    this->sliceSpeedSlider->setAllowMouseWheel(false);
    this->sliceSpeedSlider->setLiveUpdate(true);
    this->sliceSpeedSlider->setAnimated(false);
    this->sliceSpeedSlider->setFrameColor(COL_GREEN);
    this->sliceSpeedSlider->setOutlineColor(rgba(16, 185, 129, 130));
    this->sliceSpeedSlider->setLineOutlineSize(Mc::max(1, (int)std::lround(1.5f * Osu::getUIScale())));
    this->sliceSpeedSlider->setInitialValue(this->sliceSpeed);
    this->sliceSpeedSlider->setChangeCallback(SA::MakeDelegate<&StudioScreen::onSliceSpeedChanged>(this));
    this->addBaseUIElement(this->sliceSpeedSlider);

    this->sliceLoopCheck = new UICheckbox(0, 0, 76, 30, "studio_slice_loop", "Loop");
    this->sliceLoopCheck->setDrawBackground(false);
    this->sliceLoopCheck->setDrawFrame(false);
    this->sliceLoopCheck->setFrameColor(COL_CYAN);
    this->sliceLoopCheck->setTextColor(COL_TEXT);
    this->sliceLoopCheck->setChecked(this->sliceLoop, false);
    this->sliceLoopCheck->setChangeCallback(SA::MakeDelegate<&StudioScreen::onSliceLoopChanged>(this));
    this->addBaseUIElement(this->sliceLoopCheck);

    this->playSliceBtn = new FlatButton("Play Slice");
    this->playSliceBtn->setStyle(COL_GREEN, COL_GREEN, COL_GREEN_DARK, 6.f, 1.00f);
    this->playSliceBtn->setClickCallback([this] {
        soundEngine->play(osu->getSkin()->s_click_button);
        this->launchPlaySlice();
    });
    this->addBaseUIElement(this->playSliceBtn);

    this->fullMapSliceBtn = new FlatButton("Full Map");
    this->fullMapSliceBtn->setStyle(COL_BTN_BG, COL_BTN_BORDER, COL_TEXT, 6.f, 0.94f);
    this->fullMapSliceBtn->setClickCallback([this] {
        soundEngine->play(osu->getSkin()->s_click_button);
        this->setFullMapSlice();
    });
    this->addBaseUIElement(this->fullMapSliceBtn);

    this->sliceWorstChokeBtn = new FlatButton("Worst Choke");
    this->sliceWorstChokeBtn->setStyle(COL_BTN_BG, COL_BTN_BORDER, COL_TEXT, 6.f, 0.94f);
    this->sliceWorstChokeBtn->setClickCallback([this] {
        soundEngine->play(osu->getSkin()->s_click_button);
        if(this->report.hasWorstChoke) this->setSmartSliceRange(this->report.chokeStartMS, this->report.chokeEndMS);
    });
    this->addBaseUIElement(this->sliceWorstChokeBtn);

    for(size_t i = 0; i < this->sliceKiaiBtns.size(); ++i) {
        auto *btn = new FlatButton(fmt::format("Kiai {}", i + 1));
        btn->setStyle(COL_BTN_BG, COL_BTN_BORDER, COL_TEXT, 6.f, 0.94f);
        btn->setVisible(false);
        btn->setClickCallback([this, i] {
            soundEngine->play(osu->getSkin()->s_click_button);
            if(i < this->report.kiaiSections.size()) {
                const auto &section = this->report.kiaiSections[i];
                this->setSmartSliceRange(section.startMS, section.endMS);
            }
        });
        this->sliceKiaiBtns[i] = btn;
        this->addBaseUIElement(btn);
    }

    for(size_t i = 0; i < this->sliceSpeedPresetBtns.size(); ++i) {
        auto *btn = new FlatButton(fmt::format("{:.2f}x", this->sliceSpeedPresetValues[i]));
        btn->setClickCallback([this, i] {
            soundEngine->play(osu->getSkin()->s_click_button);
            this->setSliceSpeedPreset(this->sliceSpeedPresetValues[i]);
        });
        this->sliceSpeedPresetBtns[i] = btn;
        this->addBaseUIElement(btn);
    }
    this->updateSliceSpeedPresetButtons();

    for(size_t i = 0; i < this->freshStyleBtns.size(); ++i) {
        const auto style = static_cast<CoachHabits::CoachMapStyle>(i);
        auto *btn = this->freshStyleBtns[i] = new FlatButton(CoachHabits::mapStyleLabel(style));
        btn->setClickCallback([this, style] {
            soundEngine->play(osu->getSkin()->s_click_button);
            this->freshMapStyle = style;
            this->refreshTabVisibility();
        });
        this->addBaseUIElement(btn);
    }
    this->freshSimilarMapBtn = new FlatButton("Fresh Similar Map");
    this->freshSimilarMapBtn->setClickCallback([this] {
        soundEngine->play(osu->getSkin()->s_click_button);
        if(this->beatmap == nullptr) return;

        const auto picked = CoachHabits::pickFreshSimilarMapWithStyle(
            this->beatmap, this->score.mods, CoachHabits::getSessionTracker(), this->freshMapStyle);
        DatabaseBeatmap *candidate = picked.map;
        if(candidate == nullptr) {
            if(ui != nullptr && ui->getNotificationOverlay() != nullptr) {
                ui->getNotificationOverlay()->addToast("No fresh similar map is available.", ToastClr::INFO);
            }
            return;
        }

        this->stopStudioMusic(false);
        if(ui == nullptr || ui->getSongBrowser() == nullptr ||
           !ui->getSongBrowser()->selectAndOpenBeatmap(candidate)) {
            if(ui != nullptr && ui->getNotificationOverlay() != nullptr) {
                ui->getNotificationOverlay()->addToast("Could not open the similar map.", ToastClr::INFO);
            }
            return;
        }
        ui->setScreen(ui->getSongBrowser());
        if(auto *overlay = ui->getNotificationOverlay()) {
            overlay->addToast(fmt::format("Fresh {}: {:.2f}* | {} BPM", CoachHabits::mapStyleLabel(picked.matchedStyle),
                                          picked.stars, std::lround(picked.effectiveBpm)), ToastClr::INFO);
        }
    });
    this->freshSimilarMapBtn->setStyle(COL_SELECTED, COL_CYAN_BTN, COL_CYAN, 6.f, 0.94f);
    this->addBaseUIElement(this->freshSimilarMapBtn);

    // Right column tabs
    this->tabAnalysisBtn = new FlatButton("Analysis");
    this->tabAnalysisBtn->setClickCallback([this] {
        soundEngine->play(osu->getSkin()->s_click_button);
        this->activeRightTab = RightTab::ANALYSIS;
        this->refreshTabVisibility();
    });
    this->addBaseUIElement(this->tabAnalysisBtn);

    this->tabAiBtn = new FlatButton("AI Map");
    this->tabAiBtn->setClickCallback([this] {
        soundEngine->play(osu->getSkin()->s_click_button);
        this->activeRightTab = RightTab::AI_MAP;
        this->refreshTabVisibility();
    });
    this->addBaseUIElement(this->tabAiBtn);

    // Analysis Tab widgets
    this->compareSelectBtn = new FlatButton("Compare: None v");
    this->compareSelectBtn->setStyle(COL_SUBBOX_BG, rgba(252, 211, 77, 90), rgb(0xfde68a), 6.f, 0.86f,
                                     TEXT_JUSTIFICATION::LEFT);
    this->compareSelectBtn->setClickCallback([this] {
        soundEngine->play(osu->getSkin()->s_click_button);
        this->openCompareMenu();
    });
    this->addBaseUIElement(this->compareSelectBtn);

    this->missRowBtns[0] = new MissRowElement(this, CoachMissKind::LEFT_EARLY, "Left Circle Early", COL_YELLOW);
    this->missRowBtns[1] = new MissRowElement(this, CoachMissKind::TAPPED_EARLY, "Tapped Before Circle", COL_RED);
    this->missRowBtns[2] = new MissRowElement(this, CoachMissKind::MISSED_AIM, "Missed Aim", COL_CYAN);
    this->missRowBtns[3] = new MissRowElement(this, CoachMissKind::NO_TAP, "Didn't Tap", COL_GRAY);
    for(auto *row : this->missRowBtns) {
        this->addBaseUIElement(row);
    }

    // AI Map Tab widgets
    auto makeAiSlider = [this](const char *name, f32 minV, f32 maxV, f32 initV) -> UISlider * {
        auto *sl = new UISlider(0, 0, 100, 18, name);
        sl->setBounds(minV, maxV);
        sl->setAllowMouseWheel(false);
        sl->setLiveUpdate(true);
        sl->setAnimated(false);
        sl->setFrameColor(COL_CYAN);
        sl->setInitialValue(initV);
        sl->setChangeCallback(SA::MakeDelegate<&StudioScreen::onAiSliderChanged>(this));
        this->addBaseUIElement(sl);
        return sl;
    };

    this->aiStarSlider = makeAiSlider("studio_ai_stars", 5.5f, 10.5f, this->aiStars);

    const std::array<const char *, 4> styleLabels{"Jumps", "Alt / Control", "Bursts / Streams", "Tech"};
    const std::array<AiStyle, 4> styleEnums{AiStyle::JUMPS, AiStyle::ALT, AiStyle::STREAMS, AiStyle::TECH};
    for(size_t i = 0; i < 4; i++) {
        auto *btn = new FlatButton(styleLabels[i]);
        const AiStyle st = styleEnums[i];
        btn->setClickCallback([this, st] {
            soundEngine->play(osu->getSkin()->s_click_button);
            this->aiStyle = st;
            this->updateStyleButtons();
        });
        this->aiStyleBtns[i] = btn;
        this->addBaseUIElement(btn);
    }

    this->aiArSlider = makeAiSlider("studio_ai_ar", 8.0f, 10.0f, this->aiAR);
    this->aiCsSlider = makeAiSlider("studio_ai_cs", 3.0f, 6.0f, this->aiCS);
    this->aiOdSlider = makeAiSlider("studio_ai_od", 7.0f, 10.0f, this->aiOD);

    this->aiUseTimingCheck = new UICheckbox(0, 0, 200, 22, "studio_ai_timing", "Use original map timing");
    this->aiUseTimingCheck->setDrawBackground(false);
    this->aiUseTimingCheck->setDrawFrame(false);
    this->aiUseTimingCheck->setFrameColor(COL_CYAN);
    this->aiUseTimingCheck->setTextColor(COL_TEXT);
    this->aiUseTimingCheck->setChecked(this->aiUseTiming, false);
    this->aiUseTimingCheck->setChangeCallback(SA::MakeDelegate<&StudioScreen::onAiUseTimingChanged>(this));
    this->addBaseUIElement(this->aiUseTimingCheck);

    this->aiGenerateBtn = new FlatButton("Generate Diff");
    this->aiGenerateBtn->setStyle(COL_CYAN_BTN, COL_CYAN, COL_CYAN_DARK, 6.f, 0.94f, TEXT_JUSTIFICATION::CENTERED,
                                  true);
    this->aiGenerateBtn->setClickCallback([this] {
        soundEngine->play(osu->getSkin()->s_click_button);
        this->startAiGeneration();
    });
    this->addBaseUIElement(this->aiGenerateBtn);

    // Context menu added last so it draws and hit-tests above all controls
    this->compareMenu = new UIContextMenu(0, 0, 200, 0, "studio_compare_menu");
    this->compareMenu->setBackgroundColor(argb(242, 30, 37, 43));
    this->compareMenu->setFrameColor(rgba(252, 211, 77, 130));
    this->compareMenu->setDrawsOnTop(true);
    this->addBaseUIElement(this->compareMenu);

    this->updateSpeedButtons();
    this->updateStyleButtons();
    this->updatePlayPauseLabel();
    this->updateAudioButton();
    this->updateZoomLabel();
    this->refreshTabVisibility();
    this->updateLayout();
}

StudioScreen::~StudioScreen() {
    this->stopStudioMusic(true);
    this->studioMusic.unload();
    this->studioMusic.releaseMap();
    this->closeAiProcess();
}

void StudioScreen::closeAiProcess() {
#ifdef MCENGINE_PLATFORM_WINDOWS
    if(this->aiProcessHandle != nullptr) {
        CloseHandle(static_cast<HANDLE>(this->aiProcessHandle));
        this->aiProcessHandle = nullptr;
    }
#endif
}

void StudioScreen::openForScore(const FinishedScore &newScore,
                                const CoachHabits::CoachHabitStatus *liveHabitStatus) {
    this->score = newScore;
    if(liveHabitStatus != nullptr) {
        this->liveHabitStatus = *liveHabitStatus;
    } else {
        this->liveHabitStatus.reset();
        const std::string md5(this->score.beatmap_hash.to_chars().string());
        if(!md5.empty()) {
            const auto records = CoachHabits::loadColdRuns(CoachHabits::coldRunsFilePath());
            for(auto it = records.rbegin(); it != records.rend(); ++it) {
                if(it->md5 != md5) continue;
                CoachHabits::CoachHabitStatus saved;
                saved.hasPreviousColdRun = true;
                saved.previousDate = it->date;
                const f32 curAcc = computeScoreAccuracy(this->score);
                saved.deltaAcc = curAcc - it->acc;
                saved.deltaMisses = (int)this->score.numMisses - it->misses;
                saved.deltaUR = this->score.unstableRate - it->ur;
                this->liveHabitStatus = saved;
                break;
            }
        }
    }
    this->score.map = nullptr;
    if(this->score.replay.empty() && this->score.has_possible_replay()) {
        Replay::load_from_disk(this->score, false);
    }

    this->beatmap = db->getBeatmapDifficulty(this->score.beatmap_hash);
    this->clockRate = Replay::Mods::is_playable_speed(this->score.mods.speed) ? this->score.mods.speed : 1.0f;
    CoachAnalyzer::getBoundKeyLabels(this->k1Label, this->k2Label);
    this->report = CoachAnalyzer::analyzeReplayDetailed(this->score, this->beatmap, &this->misses);

    // Replay frames are already recorded in the score's HR playfield space (matching osuCoords2Pixels)
    extractReplayTrack(this->score, false, this->userFrames, this->userTaps);

    // Build lightweight hitobject render cache via GameplayJudge
    this->hitObjects.clear();
    this->maxHitObjectDurationMS = 0;
    this->approachTimeMS = 600.f;
    if(this->beatmap != nullptr) {
        LiveScore simScore(true);
        simScore.mods = this->score.mods;
        GameplayJudge simJudge(this->beatmap, simScore, nullptr, nullptr);
        if(!simJudge.load()) {
            const auto &objs = simJudge.getHitObjects();
            const f32 radius = simJudge.fHitcircleDiameter * 0.5f;
            this->approachTimeMS = simJudge.getApproachTime();
            this->hitObjects.reserve(objs.size());
            for(size_t i = 0; i < objs.size(); i++) {
                if(objs.types[i] == neomod::HitObjectType::SPINNER) continue;
                StudioHitObj obj;
                obj.timeMS = objs.clickTimes[i];
                obj.endTimeMS = objs.endTimes[i];
                obj.pos = simJudge.osuCoords2Pixels(objs.positions[i]);
                obj.radius = radius;
                obj.comboNumber = StudioReplayGeometry::comboNumberAt(objs.comboNumbers, i);
                obj.isSlider = (objs.types[i] == neomod::HitObjectType::SLIDER);
                this->maxHitObjectDurationMS = Mc::max(this->maxHitObjectDurationMS, obj.endTimeMS - obj.timeMS);
                if(obj.isSlider) {
                    const auto &slider = objs.sliderAt(i);
                    obj.repeatCount = Mc::max(1, slider.repeat);
                    const auto rawPoints = slider.curve.getPoints();
                    obj.sliderPoints = StudioReplayGeometry::transformSliderPoints(
                        std::span<const vec2>{rawPoints}, slider.stackOffset,
                        [&](vec2 point) { return simJudge.osuCoords2Pixels(point); });
                    obj.sliderEndPos = simJudge.osuCoords2Pixels(slider.curve.pointAt(1.f) - slider.stackOffset);
                }
                this->hitObjects.push_back(obj);
            }
        }
    }

    u32 len = (this->beatmap != nullptr) ? this->beatmap->getLengthMS() : 0u;
    if(!this->hitObjects.empty()) {
        len = Mc::max(len, (u32)Mc::max(0, this->hitObjects.back().endTimeMS) + 1500u);
    }
    if(!this->userFrames.empty()) {
        len = Mc::max(len, (u32)Mc::max(0, this->userFrames.back().timeMS));
    }
    this->totalLengthMS = Mc::max<u32>(len, 10000u);

    if(this->sliceWorstChokeBtn != nullptr) this->sliceWorstChokeBtn->setEnabled(this->report.hasWorstChoke);
    for(size_t i = 0; i < this->sliceKiaiBtns.size(); ++i) {
        const bool hasSection = i < this->report.kiaiSections.size();
        this->sliceKiaiBtns[i]->setVisible(hasSection);
        if(hasSection) {
            const std::string label = this->report.kiaiSections.size() == 1
                                          ? "Main Kiai"
                                          : this->report.kiaiSections[i].label;
            this->sliceKiaiBtns[i]->setText(label);
        }
    }
    const bool showRetryNudge = this->liveHabitStatus.has_value() && this->liveHabitStatus->showRetryNudge;
    this->freshSimilarMapBtn->setEnabled(this->beatmap != nullptr);
    this->freshSimilarMapBtn->setStyle(showRetryNudge ? rgb(0x432f23) : COL_SELECTED,
                                       showRetryNudge ? rgb(0xd97706) : COL_CYAN_BTN,
                                       showRetryNudge ? rgb(0xfcd34d) : COL_CYAN, 6.f,
                                       showRetryNudge ? 1.00f : 0.94f);
    this->analogData = DrunkDeerAnalog::loadRunData(this->score.beatmap_hash, this->score.unix_timestamp);
    this->analogSmallJumpMm = 0.f;
    this->analogBigJumpMm = 0.f;
    if(this->analogData.valid && this->hitObjects.size() >= 2 && !this->analogData.taps.empty()) {
        f64 smallSum = 0.0;
        i32 smallCount = 0;
        f64 bigSum = 0.0;
        i32 bigCount = 0;

        for(size_t i = 1; i < this->hitObjects.size(); ++i) {
            const StudioHitObj &prev = this->hitObjects[i - 1];
            const StudioHitObj &curr = this->hitObjects[i];
            if(curr.isSlider) continue;

            const i32 prevT = prev.isSlider ? prev.endTimeMS : prev.timeMS;
            const f32 realDtMS = static_cast<f32>(curr.timeMS - prevT) / this->clockRate;
            if(realDtMS < 120.f || realDtMS > 350.f) continue;

            const f32 dist = vec::length(curr.pos - prev.pos);
            const bool isSmall = (dist < 140.f);
            const bool isBig = (dist >= 220.f);
            if(!isSmall && !isBig) continue;

            if(const auto depth = this->findAnalogTapDepth(curr.timeMS, 0)) {
                if(isSmall) {
                    smallSum += *depth;
                    smallCount++;
                } else {
                    bigSum += *depth;
                    bigCount++;
                }
            }
        }

        if(smallCount >= 5 && bigCount >= 5) {
            this->analogSmallJumpMm = static_cast<f32>(smallSum / static_cast<f64>(smallCount));
            this->analogBigJumpMm = static_cast<f32>(bigSum / static_cast<f64>(bigCount));
        }
    }

    // Compute 48 miss-density heatbar buckets across [0, totalLengthMS]
    this->heatBuckets.fill(0);
    for(const auto &m : this->misses) {
        const f32 frac = Mc::clamp((f32)Mc::max(0, m.clickTimeMS) / (f32)this->totalLengthMS, 0.f, 0.9999f);
        const size_t bucket = Mc::min<size_t>(47, (size_t)(frac * 48.f));
        this->heatBuckets[bucket]++;
    }

    // Playback & zoom defaults
    this->currentTimeMS = !this->misses.empty() ? (f64)Mc::max(0, this->misses.front().clickTimeMS) : 0.0;
    this->playbackSpeed = 0.20f;
    this->isPlaying = !this->misses.empty();
    this->zoomCloseUp = false;
    // setVisible loads and seeks the track when Studio takes over from results.
    this->audioEnabled = this->beatmap != nullptr;
    this->updateAudioButton();

    // Default slice around top choke cluster
    if(!this->report.chokeSpots.empty()) {
        this->sliceStartMS = Mc::min(this->report.chokeSpots[0].startMS, this->totalLengthMS > 1000u ? this->totalLengthMS - 1000u : 0u);
        this->sliceEndMS = Mc::min(this->totalLengthMS, Mc::max(this->sliceStartMS + 2000u, this->report.chokeSpots[0].endMS));
    } else {
        this->sliceStartMS = 0u;
        this->sliceEndMS = Mc::min<u32>(20000u, this->totalLengthMS);
    }
    if(this->sliceEndMS < this->sliceStartMS + 1000u) {
        this->sliceEndMS = Mc::min(this->totalLengthMS, this->sliceStartMS + 1000u);
    }
    this->updateFullMapButton();

    this->sliceSpeedPresetValues = CoachAnalyzer::sliceSpeedPresetsForClockRate(this->clockRate);
    for(size_t i = 0; i < this->sliceSpeedPresetBtns.size(); ++i) {
        if(this->sliceSpeedPresetBtns[i] != nullptr) {
            this->sliceSpeedPresetBtns[i]->setText(fmt::format("{:.2f}x", this->sliceSpeedPresetValues[i]));
        }
    }
    this->sliceSpeed = this->sliceSpeedPresetValues[0];
    this->sliceLoop = true;
    this->sliceSpeedSlider->setValue(this->sliceSpeed, false, false);
    this->updateSliceSpeedPresetButtons();
    this->sliceLoopCheck->setChecked(this->sliceLoop, false);

    // Update miss row counts
    this->missRowBtns[0]->setCount(this->report.leftEarlyCount);
    this->missRowBtns[1]->setCount(this->report.tappedEarlyCount);
    this->missRowBtns[2]->setCount(this->report.missedAimCount);
    this->missRowBtns[3]->setCount(this->report.noTapCount);

    // Discover compare replay candidates
    this->discoverCompareCandidates();
    this->compareIndex = 0;
    this->missCategoryCursor = 0;
    this->updateCompareButtonLabel();

    this->activeRightTab = RightTab::ANALYSIS;
    this->refreshTabVisibility();
    this->updatePlayPauseLabel();
    this->updateZoomLabel();
    this->updateSpeedButtons();
    this->updateLayout();
    if(this->playfield != nullptr) this->playfield->snapCamera();
}

void StudioScreen::discoverCompareCandidates() {
    this->compareCandidates.clear();

    StudioCompareCandidate noneCand;
    noneCand.isNone = true;
    noneCand.label = "None";
    this->compareCandidates.push_back(std::move(noneCand));

    // 1. Local scores from db->getScores()
    if(db != nullptr) {
        Sync::shared_lock lock(db->scores_mtx);
        const auto &scoreMap = db->getScores();
        if(const auto it = scoreMap.find(this->score.beatmap_hash); it != scoreMap.end()) {
            for(const auto &cand : it->second) {
                if(cand.unix_timestamp == this->score.unix_timestamp && cand.score == this->score.score) continue;
                if(cand.replay.empty() && !cand.has_possible_replay()) continue;

                StudioCompareCandidate item;
                item.score = cand;
                item.score.map = nullptr;
                item.playerName = cand.playerName.empty() ? "Player" : cand.playerName;
                const f32 acc = computeScoreAccuracy(cand);
                const std::string modsStr = ScoreButton::getModsStringForDisplay(cand.mods);

                const bool isOwnRun = (!this->score.playerName.empty() && item.playerName == this->score.playerName);
                item.label = fmt::format("{}{} - {:.2f}% - {}x", item.playerName, isOwnRun ? " (prev)" : "", acc,
                                         cand.numMisses);
                if(!modsStr.empty()) item.label += fmt::format(" [{}]", modsStr);

                this->compareCandidates.push_back(std::move(item));
            }
        }
    }

    // 2. External .osr files in <osu_folder>/Replays (fallback D:\Games\Osu!\Replays)
    std::error_code ec;
    std::filesystem::path replaysDir;
    const std::string osuFolder = cv::osu_folder.getString();
    if(!osuFolder.empty()) {
        const std::filesystem::path configured = Mc::getFsPath(osuFolder) / "Replays";
        if(std::filesystem::is_directory(configured, ec)) {
            replaysDir = configured;
        }
    }
    if(replaysDir.empty()) {
        const std::filesystem::path fallback = LR"(D:\Games\Osu!\Replays)";
        if(std::filesystem::is_directory(fallback, ec)) {
            replaysDir = fallback;
        }
    }

    if(!replaysDir.empty()) {
        for(const auto &entry : std::filesystem::directory_iterator(replaysDir, ec)) {
            if(ec) break;
            if(!entry.is_regular_file(ec)) continue;
            const auto ext = entry.path().extension().wstring();
            if(ext != L".osr" && ext != L".OSR") continue;

            StudioCompareCandidate osrCand;
            if(!scanOsrHeader(entry.path(), this->score.beatmap_hash, osrCand)) continue;

            // Skip exact duplicate of current score
            if(osrCand.score.score == this->score.score && osrCand.score.numMisses == this->score.numMisses &&
               osrCand.playerName == this->score.playerName) {
                continue;
            }
            // Skip duplicate of an already-listed local candidate
            bool dup = false;
            for(size_t i = 1; i < this->compareCandidates.size(); i++) {
                const auto &ex = this->compareCandidates[i];
                if(ex.score.score == osrCand.score.score && ex.score.numMisses == osrCand.score.numMisses &&
                   ex.playerName == osrCand.playerName) {
                    dup = true;
                    break;
                }
            }
            if(dup) continue;

            this->compareCandidates.push_back(std::move(osrCand));
        }
    }
}

void StudioScreen::openCompareMenu() {
    if(this->compareMenu == nullptr || this->compareSelectBtn == nullptr) return;
    if(this->compareMenu->isVisible()) {
        this->compareMenu->setVisible2(false);
        return;
    }

    const vec2 btnPos = this->compareSelectBtn->getPos();
    const vec2 btnSize = this->compareSelectBtn->getSize();
    this->compareMenu->setPos(btnPos.x, btnPos.y + btnSize.y + 2.f);
    this->compareMenu->setRelPos(btnPos.x, btnPos.y + btnSize.y + 2.f);
    this->compareMenu->begin((int)Mc::max(180.f, btnSize.x), false, true);
    for(size_t i = 0; i < this->compareCandidates.size(); i++) {
        this->compareMenu->addButton(this->compareCandidates[i].label, (int)i);
    }
    this->compareMenu->setClickCallback(SA::MakeDelegate<&StudioScreen::onCompareMenuClicked>(this));
    using namespace flags::operators;
    this->compareMenu->end(false, UIContextMenu::EndStyle::CLAMP_BOUNDS | UIContextMenu::EndStyle::STANDALONE_SCROLL);
    this->compareMenu->clampToRightScreenEdge();
    this->compareMenu->clampToBottomScreenEdge();
}

void StudioScreen::selectCompareCandidate(size_t index) {
    if(index >= this->compareCandidates.size()) return;
    if(index == 0) {
        this->compareIndex = 0;
        this->updateCompareButtonLabel();
        return;
    }

    auto &cand = this->compareCandidates[index];
    if(!cand.loaded) {
        bool ok = true;
        if(cand.isExternalOsr) {
            ok = Replay::load_osr(cand.osrPath, cand.score);
        } else if(cand.score.replay.empty()) {
            ok = Replay::load_from_disk(cand.score, false);
        }

        if(!ok || cand.score.replay.empty()) {
            if(ui != nullptr && ui->getNotificationOverlay() != nullptr) {
                ui->getNotificationOverlay()->addToast("Could not load compare replay.", ToastClr::ERROR);
            }
            this->compareIndex = 0;
            this->updateCompareButtonLabel();
            return;
        }

        // The .osr may have changed since listing; never analyze a different map as this one.
        if(cand.score.beatmap_hash != this->score.beatmap_hash) {
            if(ui != nullptr && ui->getNotificationOverlay() != nullptr) {
                ui->getNotificationOverlay()->addToast("This replay belongs to a different beatmap.", ToastClr::ERROR);
            }
            this->compareIndex = 0;
            this->updateCompareButtonLabel();
            return;
        }

        const bool flipGhostY =
            (cand.score.mods.has(ModFlags::HardRock) != this->score.mods.has(ModFlags::HardRock));
        extractReplayTrack(cand.score, flipGhostY, cand.frames, cand.taps);
        cand.report = CoachAnalyzer::analyzeReplayDetailed(cand.score, this->beatmap, nullptr);
        cand.loaded = true;
    }

    this->compareIndex = index;
    this->updateCompareButtonLabel();
}

void StudioScreen::updateCompareButtonLabel() {
    if(this->compareSelectBtn == nullptr) return;
    if(this->compareIndex == 0 || this->compareIndex >= this->compareCandidates.size()) {
        this->compareSelectBtn->setText("Compare: None v");
    } else {
        this->compareSelectBtn->setText(this->compareCandidates[this->compareIndex].label + " v");
    }
}

void StudioScreen::refreshTabVisibility() {
    const bool isAnalysis = (this->activeRightTab == RightTab::ANALYSIS);

    if(this->tabAnalysisBtn != nullptr) {
        this->tabAnalysisBtn->setStyle(isAnalysis ? COL_SELECTED : COL_BTN_BG,
                                       isAnalysis ? COL_CYAN_BTN : COL_BTN_BORDER,
                                       isAnalysis ? COL_TEXT : COL_MUTED, 6.f, 0.88f);
    }
    if(this->tabAiBtn != nullptr) {
        this->tabAiBtn->setStyle(!isAnalysis ? COL_SELECTED : COL_BTN_BG,
                                 !isAnalysis ? COL_CYAN_BTN : COL_BTN_BORDER,
                                 !isAnalysis ? COL_TEXT : COL_MUTED, 6.f, 0.88f);
    }

    if(this->compareSelectBtn != nullptr) this->compareSelectBtn->setVisible(isAnalysis);
    if(this->sliceWorstChokeBtn != nullptr) this->sliceWorstChokeBtn->setVisible(isAnalysis);
    for(size_t i = 0; i < this->sliceKiaiBtns.size(); ++i) {
        if(this->sliceKiaiBtns[i] != nullptr) {
            this->sliceKiaiBtns[i]->setVisible(isAnalysis && i < this->report.kiaiSections.size());
        }
    }
    for(auto *btn : this->sliceSpeedPresetBtns) {
        if(btn != nullptr) btn->setVisible(isAnalysis);
    }
    for(size_t i = 0; i < this->freshStyleBtns.size(); ++i) {
        auto *btn = this->freshStyleBtns[i];
        if(!btn) continue;
        btn->setVisible(isAnalysis);
        const bool active = this->freshMapStyle == static_cast<CoachHabits::CoachMapStyle>(i);
        btn->setStyle(active ? COL_SELECTED : COL_BTN_BG, active ? COL_CYAN_BTN : COL_BTN_BORDER,
                      active ? COL_CYAN : COL_TEXT, 8.f, 0.78f);
    }
    if(this->freshSimilarMapBtn != nullptr) this->freshSimilarMapBtn->setVisible(isAnalysis);
    for(auto *row : this->missRowBtns) {
        if(row != nullptr) row->setVisible(isAnalysis && row->hasCount());
    }
    if(!isAnalysis && this->compareMenu != nullptr && this->compareMenu->isVisible()) {
        this->compareMenu->setVisible2(false);
    }

    if(this->aiStarSlider != nullptr) this->aiStarSlider->setVisible(!isAnalysis);
    for(auto *btn : this->aiStyleBtns) {
        if(btn != nullptr) btn->setVisible(!isAnalysis);
    }
    if(this->aiArSlider != nullptr) this->aiArSlider->setVisible(!isAnalysis);
    if(this->aiCsSlider != nullptr) this->aiCsSlider->setVisible(!isAnalysis);
    if(this->aiOdSlider != nullptr) this->aiOdSlider->setVisible(!isAnalysis);
    if(this->aiUseTimingCheck != nullptr) this->aiUseTimingCheck->setVisible(!isAnalysis);
    if(this->aiGenerateBtn != nullptr) this->aiGenerateBtn->setVisible(!isAnalysis);
}

void StudioScreen::updatePlayPauseLabel() {
    if(this->playPauseBtn == nullptr) return;
    this->playPauseBtn->setText(this->isPlaying ? "Pause" : "Play");
}

void StudioScreen::updateZoomLabel() {
    if(this->zoomBtn == nullptr) return;
    this->zoomBtn->setText(this->zoomCloseUp ? "Zoom: Close-Up" : "Zoom: Whole Map");
}

void StudioScreen::updateAudioButton() {
    if(this->audioBtn == nullptr) return;
    this->audioBtn->setText(this->audioEnabled ? "Audio: On" : "Audio: Off");
    this->audioBtn->setStyle(this->audioEnabled ? COL_SELECTED : COL_BTN_BG,
                             this->audioEnabled ? COL_CYAN_BTN : COL_BTN_BORDER,
                             this->audioEnabled ? COL_CYAN : COL_TEXT, 5.f,
                             this->audioEnabled ? 0.92f : 0.85f);
}

void StudioScreen::loadStudioMusic() {
    if(this->beatmap == nullptr) {
        this->audioEnabled = false;
        this->updateAudioButton();
        this->stopStudioMusic(true);
        return;
    }

    this->studioMusic.pause();
    const auto result = this->studioMusic.load(this->beatmap, true);
    this->studioMusic.setVirtualTime(true);
    this->studioMusic.setLoop(false);
    this->studioMusic.setRate(StudioAudioSync::computeStudioAudioRate(this->playbackSpeed, this->clockRate), true);
    this->mapOffsetMS = this->studioMusic.getOffset(this->beatmap, this->beatmap->getVersion());
    this->studioMusicLoaded = result != MusicTrack::Loaded::NO_AUDIO;
    if(!this->studioMusicLoaded) {
        this->audioEnabled = false;
        this->updateAudioButton();
        this->studioMusic.unload();
        this->studioMusic.releaseMap();
        this->stopStudioMusic(true);
    }
}

void StudioScreen::syncStudioMusic(bool forceSeek) {
    if(!this->audioEnabled || !this->studioMusicLoaded || this->beatmap == nullptr) return;

    this->studioMusic.setRate(StudioAudioSync::computeStudioAudioRate(this->playbackSpeed, this->clockRate), true);
    this->mapOffsetMS = this->studioMusic.getOffset(this->beatmap, this->beatmap->getVersion());
    if(forceSeek || StudioAudioSync::shouldResyncStudioAudio(this->currentTimeMS, this->studioMusic.getTime(),
                                                             this->mapOffsetMS)) {
        this->studioMusic.setPosition(StudioAudioSync::chartTimeToAudioPosMS(this->currentTimeMS, this->mapOffsetMS));
    }

    if(!this->sharedMusicWasPlaying && osu != nullptr && osu->getMusicTrack()->isPlaying()) {
        this->sharedMusicWasPlaying = true;
        osu->getMusicTrack()->pause();
    }
    if(this->isPlaying) {
        this->studioMusic.play();
    } else {
        this->studioMusic.pause();
    }
}

void StudioScreen::stopStudioMusic(bool resumeSharedTrack) {
    this->studioMusic.pause();
    if(resumeSharedTrack && this->sharedMusicWasPlaying && osu != nullptr) osu->getMusicTrack()->play();
    this->sharedMusicWasPlaying = false;
}

void StudioScreen::toggleAudio() {
    this->audioEnabled = !this->audioEnabled;
    this->updateAudioButton();
    if(this->audioEnabled) {
        if(osu != nullptr && osu->getMusicTrack()->isPlaying()) {
            this->sharedMusicWasPlaying = true;
            osu->getMusicTrack()->pause();
        }
        this->loadStudioMusic();
        if(!this->studioMusicLoaded) this->stopStudioMusic(true);
        this->syncStudioMusic(true);
    } else {
        this->stopStudioMusic(true);
    }
}

void StudioScreen::updateSpeedButtons() {
    const std::array<f32, 4> spdVals{0.10f, 0.20f, 0.50f, 1.00f};
    for(size_t i = 0; i < 4; i++) {
        if(this->speedBtns[i] == nullptr) continue;
        const bool active = std::abs(this->playbackSpeed - spdVals[i]) < 0.01f;
        this->speedBtns[i]->setStyle(active ? COL_SELECTED : COL_BTN_BG,
                                     active ? COL_CYAN_BTN : COL_BTN_BORDER,
                                     active ? COL_CYAN : COL_TEXT, 6.f, 0.92f);
    }
}

void StudioScreen::updateStyleButtons() {
    const std::array<AiStyle, 4> styles{AiStyle::JUMPS, AiStyle::ALT, AiStyle::STREAMS, AiStyle::TECH};
    for(size_t i = 0; i < 4; i++) {
        if(this->aiStyleBtns[i] == nullptr) continue;
        const bool active = (this->aiStyle == styles[i]);
        this->aiStyleBtns[i]->setStyle(active ? COL_SELECTED : COL_BTN_BG,
                                       active ? COL_CYAN_BTN : COL_BTN_BORDER,
                                       active ? COL_TEXT : COL_TEXT, 6.f, 0.85f);
    }
}

void StudioScreen::stepTime(i32 deltaMS) {
    this->currentTimeMS = Mc::clamp(this->currentTimeMS + (f64)deltaMS, 0.0, (f64)this->totalLengthMS);
    this->syncStudioMusic(true);
}

void StudioScreen::setPlaybackSpeed(f32 speed) {
    this->playbackSpeed = speed;
    this->updateSpeedButtons();
    this->syncStudioMusic(true);
}

void StudioScreen::togglePlayPause() {
    this->isPlaying = !this->isPlaying;
    this->updatePlayPauseLabel();
    this->syncStudioMusic(this->isPlaying);
}

void StudioScreen::jumpToMiss(bool next) {
    if(this->misses.empty()) return;
    const i32 cur = (i32)std::lround(this->currentTimeMS);
    if(next) {
        for(const auto &m : this->misses) {
            if(m.clickTimeMS > cur + 150) {
                this->currentTimeMS = (f64)Mc::max(0, m.clickTimeMS);
                this->moveSliceToMiss(static_cast<u32>(Mc::max(0, m.clickTimeMS)));
                this->syncStudioMusic(true);
                return;
            }
        }
        this->currentTimeMS = (f64)Mc::max(0, this->misses.front().clickTimeMS);
        this->moveSliceToMiss(static_cast<u32>(Mc::max(0, this->misses.front().clickTimeMS)));
        this->syncStudioMusic(true);
    } else {
        for(auto it = this->misses.rbegin(); it != this->misses.rend(); ++it) {
            if(it->clickTimeMS < cur - 150) {
                this->currentTimeMS = (f64)Mc::max(0, it->clickTimeMS);
                this->moveSliceToMiss(static_cast<u32>(Mc::max(0, it->clickTimeMS)));
                this->syncStudioMusic(true);
                return;
            }
        }
        this->currentTimeMS = (f64)Mc::max(0, this->misses.back().clickTimeMS);
        this->moveSliceToMiss(static_cast<u32>(Mc::max(0, this->misses.back().clickTimeMS)));
        this->syncStudioMusic(true);
    }
}

void StudioScreen::jumpToMissCategory(CoachMissKind kind) {
    if(this->misses.empty()) return;
    const i32 cur = (i32)std::lround(this->currentTimeMS);
    const CoachMissDetail *firstMatch = nullptr;
    for(const auto &m : this->misses) {
        if(m.kind != kind) continue;
        if(firstMatch == nullptr) firstMatch = &m;
        if(m.clickTimeMS > cur + 150) {
            this->currentTimeMS = (f64)Mc::max(0, m.clickTimeMS);
            this->moveSliceToMiss(static_cast<u32>(Mc::max(0, m.clickTimeMS)));
            this->syncStudioMusic(true);
            return;
        }
    }
    if(firstMatch != nullptr) {
        this->currentTimeMS = (f64)Mc::max(0, firstMatch->clickTimeMS);
        this->moveSliceToMiss(static_cast<u32>(Mc::max(0, firstMatch->clickTimeMS)));
        this->syncStudioMusic(true);
    }
}

void StudioScreen::setSmartSliceRange(u32 startMS, u32 endMS) {
    const auto range = CoachAnalyzer::normalizeSmartSliceRange(startMS, endMS, this->getEffectiveSliceMapLengthMS());
    this->sliceStartMS = range.first;
    this->sliceEndMS = range.second;
    this->currentTimeMS = static_cast<f64>(this->sliceStartMS);
    this->isPlaying = false;
    this->updatePlayPauseLabel();
    this->syncStudioMusic(true);
    this->updateFullMapButton();
}

u32 StudioScreen::getEffectiveSliceMapLengthMS() const {
    u32 mapLengthMS = this->beatmap != nullptr ? this->beatmap->getLengthMS() : this->totalLengthMS;
    if(mapLengthMS == 0) mapLengthMS = this->totalLengthMS;
    return mapLengthMS;
}

void StudioScreen::moveSliceToMiss(u32 targetMS) {
    const auto range = CoachAnalyzer::sliceWindowForMiss(
        targetMS, this->sliceStartMS, this->sliceEndMS, this->getEffectiveSliceMapLengthMS());
    this->sliceStartMS = range.first;
    this->sliceEndMS = range.second;
    this->updateFullMapButton();
}

void StudioScreen::setFullMapSlice() {
    this->setSmartSliceRange(0u, this->getEffectiveSliceMapLengthMS());
}

void StudioScreen::updateFullMapButton() {
    if(this->fullMapSliceBtn == nullptr) return;
    const u32 mapLengthMS = this->getEffectiveSliceMapLengthMS();
    const bool active = (mapLengthMS > 0u && this->sliceStartMS == 0u && this->sliceEndMS >= mapLengthMS);
    if(active) {
        this->fullMapSliceBtn->setStyle(COL_GREEN_BTN, COL_GREEN, COL_GREEN_DARK, 6.f, 1.00f);
    } else {
        this->fullMapSliceBtn->setStyle(COL_BTN_BG, COL_BTN_BORDER, COL_TEXT, 6.f, 0.94f);
    }
}

void StudioScreen::setSliceSpeedPreset(f32 speed) {
    this->sliceSpeed = Mc::clamp(speed, 0.50f, 2.00f);
    if(this->sliceSpeedSlider != nullptr) this->sliceSpeedSlider->setValue(this->sliceSpeed, false, false);
    this->updateSliceSpeedPresetButtons();
}

void StudioScreen::updateSliceSpeedPresetButtons() {
    for(size_t i = 0; i < this->sliceSpeedPresetBtns.size(); ++i) {
        if(this->sliceSpeedPresetBtns[i] == nullptr) continue;
        const bool active = std::abs(this->sliceSpeed - this->sliceSpeedPresetValues[i]) < 0.001f;
        this->sliceSpeedPresetBtns[i]->setStyle(active ? COL_GREEN_BTN : COL_BTN_BG,
                                                active ? COL_GREEN : COL_BTN_BORDER,
                                                active ? COL_GREEN_DARK : COL_TEXT, 6.f, active ? 1.00f : 0.94f);
    }
}

void StudioScreen::launchPlaySlice() {
    if(this->beatmap == nullptr) {
        if(ui != nullptr && ui->getNotificationOverlay() != nullptr) {
            ui->getNotificationOverlay()->addToast("Beatmap not found for slice playback.", ToastClr::ERROR);
        }
        return;
    }
    auto *mi = osu->getMapInterface();
    if(mi == nullptr) return;
    if(mi->getBeatmap() != this->beatmap) {
        mi->selectBeatmap(this->beatmap);
    }
    this->isPlaying = false;
    this->updatePlayPauseLabel();
    u32 mapLengthMS = this->beatmap->getLengthMS();
    if(mapLengthMS == 0) mapLengthMS = this->totalLengthMS;
    const auto range = CoachAnalyzer::normalizeSmartSliceRange(this->sliceStartMS, this->sliceEndMS, mapLengthMS);
    this->sliceStartMS = range.first;
    this->sliceEndMS = range.second;
    this->stopStudioMusic(false);
    this->sharedMusicWasPlaying = false;
    mi->playSlice(this->sliceStartMS, this->sliceEndMS, this->sliceSpeed, this->sliceLoop);
}

void StudioScreen::startAiGeneration() {
    if(this->aiProcessHandle != nullptr) return;

    if(this->beatmap == nullptr) {
        this->aiHasStatus = true;
        this->aiStatusState = "error";
        this->aiStatusProgress = 0.f;
        this->aiStatusMessage = "Beatmap file unavailable.";
        return;
    }

#ifdef MCENGINE_PLATFORM_WINDOWS
    const std::string pythonExe = R"(D:\Documentos\osu\Mapperatorinator\.venv\Scripts\python.exe)";
    if(!Environment::fileExists(pythonExe)) {
        this->aiHasStatus = true;
        this->aiStatusState = "error";
        this->aiStatusProgress = 0.f;
        this->aiStatusMessage = "Python venv not found for Mapperatorinator.";
        return;
    }

    const std::string scriptPath = resolveAiMapperScriptPath();
    if(scriptPath.empty()) {
        this->aiHasStatus = true;
        this->aiStatusState = "error";
        this->aiStatusProgress = 0.f;
        this->aiStatusMessage = "run_ai_mapper.py not found.";
        return;
    }

    const std::string audioPath = this->beatmap->getFullSoundFilePath();
    const std::string beatmapPath = std::string(this->beatmap->getFilePath());
    std::string outputDir = std::string(this->beatmap->getFolder());
    while(outputDir.size() > 3 && (outputDir.back() == '/' || outputDir.back() == '\\')) {
        outputDir.pop_back();
    }

    std::error_code ec;
    const std::filesystem::path cacheDir = Mc::getFsPath(Mc::Paths::cache());
    std::filesystem::create_directories(cacheDir, ec);
    const std::filesystem::path statusPath = cacheDir / "studio_ai_map_status.json";
    std::filesystem::remove(statusPath, ec);
    this->aiStatusJsonPath = UniString::to_utf8(statusPath.wstring());

    std::string baseLeaf = UniString::to_utf8(Mc::getFsPath(outputDir).filename().wstring());
    if(baseLeaf.empty()) baseLeaf = "AI_Map";
    if(baseLeaf.ends_with(" [AI]")) {
        this->aiNeomodRelFolder = baseLeaf;
    } else {
        this->aiNeomodRelFolder = baseLeaf + " [AI]";
    }
    const std::filesystem::path neomodMapsDir =
        Mc::getFsPath(Mc::Paths::maps()) / Mc::getFsPath(this->aiNeomodRelFolder);

    const char *styleStr = "jumps";
    const char *styleLabel = "Jumps";
    switch(this->aiStyle) {
        case AiStyle::JUMPS:
            styleStr = "jumps";
            styleLabel = "Jumps";
            break;
        case AiStyle::ALT:
            styleStr = "alt";
            styleLabel = "Alt";
            break;
        case AiStyle::STREAMS:
            styleStr = "streams";
            styleLabel = "Streams";
            break;
        case AiStyle::TECH:
            styleStr = "tech";
            styleLabel = "Tech";
            break;
    }
    const std::string_view titleView = this->beatmap->getTitle();
    this->aiExpectedTitle =
        fmt::format("{} [AI {} {:.1f}*]", titleView.empty() ? "Beatmap" : titleView, styleLabel, this->aiStars);

    std::vector<std::wstring> args;
    args.push_back(UniString::to_wide(pythonExe));
    args.push_back(UniString::to_wide(scriptPath));
    args.push_back(L"--audio");
    args.push_back(UniString::to_wide(audioPath));
    args.push_back(L"--beatmap");
    args.push_back(UniString::to_wide(beatmapPath));
    args.push_back(L"--output-dir");
    args.push_back(UniString::to_wide(outputDir));
    args.push_back(L"--neomod-maps-dir");
    args.push_back(neomodMapsDir.wstring());
    args.push_back(L"--stars");
    args.push_back(UniString::to_wide(fmt::format("{:.1f}", this->aiStars)));
    args.push_back(L"--style");
    args.push_back(UniString::to_wide(styleStr));
    args.push_back(L"--ar");
    args.push_back(UniString::to_wide(fmt::format("{:.1f}", this->aiAR)));
    args.push_back(L"--cs");
    args.push_back(UniString::to_wide(fmt::format("{:.1f}", this->aiCS)));
    args.push_back(L"--od");
    args.push_back(UniString::to_wide(fmt::format("{:.1f}", this->aiOD)));
    args.push_back(this->aiUseTiming ? L"--use-timing" : L"--no-use-timing");
    args.push_back(L"--status-json");
    args.push_back(statusPath.wstring());

    std::wstring cmdLine;
    for(size_t i = 0; i < args.size(); i++) {
        if(i > 0) cmdLine.push_back(L' ');
        cmdLine += quoteWindowsArg(args[i]);
    }

    STARTUPINFOW si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    const std::wstring pythonW = UniString::to_wide(pythonExe);

    if(!CreateProcessW(pythonW.c_str(), cmdLine.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si,
                       &pi)) {
        this->aiHasStatus = true;
        this->aiStatusState = "error";
        this->aiStatusProgress = 0.f;
        this->aiStatusMessage = fmt::format("Failed to start AI mapper (error {}).", GetLastError());
        return;
    }

    CloseHandle(pi.hThread);
    this->aiProcessHandle = static_cast<void *>(pi.hProcess);
    this->aiHasStatus = true;
    this->aiStatusState = "running";
    this->aiStatusProgress = 0.02f;
    this->aiStatusMessage = "Starting...";
    this->aiLastPollTime = engine->getTime();
    if(this->aiGenerateBtn != nullptr) this->aiGenerateBtn->setEnabled(false);
#else
    this->aiHasStatus = true;
    this->aiStatusState = "error";
    this->aiStatusProgress = 0.f;
    this->aiStatusMessage = "AI map generation is only supported on Windows.";
#endif
}

void StudioScreen::pollAiStatus() {
#ifdef MCENGINE_PLATFORM_WINDOWS
    if(this->aiProcessHandle == nullptr) return;

    const f64 now = engine->getTime();
    if(now - this->aiLastPollTime < 0.25) return;
    this->aiLastPollTime = now;

    bool parsedStatus = false;
    if(!this->aiStatusJsonPath.empty() && Environment::fileExists(this->aiStatusJsonPath)) {
        File f(this->aiStatusJsonPath);
        if(f.canRead() && f.getFileSize() > 0) {
            const uSz sz = f.getFileSize();
            auto buf = f.takeFileBuffer();
            if(buf) {
                rapidjson::Document doc;
                doc.Parse<rapidjson::kParseIterativeFlag>((const char *)buf.get(), sz);
                if(!doc.HasParseError() && doc.IsObject()) {
                    parsedStatus = true;
                    if(auto it = doc.FindMember("state"); it != doc.MemberEnd() && it->value.IsString()) {
                        this->aiStatusState.assign(it->value.GetString(), it->value.GetStringLength());
                    }
                    if(auto it = doc.FindMember("progress"); it != doc.MemberEnd() && it->value.IsNumber()) {
                        this->aiStatusProgress = Mc::clamp((f32)it->value.GetDouble(), 0.f, 1.f);
                    }
                    if(auto it = doc.FindMember("message"); it != doc.MemberEnd() && it->value.IsString()) {
                        this->aiStatusMessage.assign(it->value.GetString(), it->value.GetStringLength());
                    }
                }
            }
        }
    }

    const DWORD waitRes = WaitForSingleObject(static_cast<HANDLE>(this->aiProcessHandle), 0);
    const bool exited = (waitRes == WAIT_OBJECT_0);

    if(this->aiStatusState == "done") {
        this->closeAiProcess();
        if(this->aiGenerateBtn != nullptr) this->aiGenerateBtn->setEnabled(true);
        this->aiStatusProgress = 1.0f;
        this->aiStatusMessage = "Done - diff added to Song Select.";

        if(!this->aiNeomodRelFolder.empty() && db != nullptr) {
            const std::string absFolder = Mc::Paths::maps() + "/" + this->aiNeomodRelFolder + "/";
            auto r = db->reconcileFolder(MapRoot::Neomod, this->aiNeomodRelFolder, Database::ReconcileMode::PerFile, -1,
                                         Database::parseFolderDiffs(absFolder, false));
            if(ui != nullptr && ui->getSongBrowser() != nullptr) {
                ui->getSongBrowser()->applyReconcile(r);
            }
            if(auto *refreshed = db->getBeatmapDifficulty(this->score.beatmap_hash)) {
                this->beatmap = refreshed;
            }
        }
        if(ui != nullptr && ui->getNotificationOverlay() != nullptr) {
            const std::string toastMsg = this->aiExpectedTitle.empty() ? "AI diff ready in Song Select."
                                                                       : ("AI diff ready: " + this->aiExpectedTitle);
            ui->getNotificationOverlay()->addToast(toastMsg, ToastClr::SUCCESS);
        }
    } else if(this->aiStatusState == "error" || (exited && this->aiStatusState != "done")) {
        DWORD exitCode = 0;
        if(exited) GetExitCodeProcess(static_cast<HANDLE>(this->aiProcessHandle), &exitCode);
        this->closeAiProcess();
        if(this->aiGenerateBtn != nullptr) this->aiGenerateBtn->setEnabled(true);
        this->aiStatusState = "error";
        if(!parsedStatus || this->aiStatusMessage.empty()) {
            this->aiStatusMessage = fmt::format("AI generation failed (exit code {}).", exitCode);
        }
        if(!this->bVisible && ui != nullptr && ui->getNotificationOverlay() != nullptr) {
            std::string toastErr = "AI map generation failed.";
            if(!this->aiStatusMessage.empty()) {
                std::string_view sv = this->aiStatusMessage;
                while(!sv.empty() && (sv.back() == '\n' || sv.back() == '\r')) sv.remove_suffix(1);
                if(const size_t nl = sv.find_last_of('\n'); nl != std::string_view::npos) {
                    sv.remove_prefix(nl + 1);
                }
                if(!sv.empty()) {
                    if(sv.size() > 120) sv = sv.substr(0, 120);
                    toastErr = fmt::format("AI map generation failed: {}", sv);
                }
            }
            ui->getNotificationOverlay()->addToast(toastErr, ToastClr::ERROR);
        }
    }
#endif
}

void StudioScreen::onSliceSpeedChanged(CBaseUISlider *slider) {
    if(slider == nullptr) return;
    const f32 snapped = std::round(slider->getFloat() * 20.f) / 20.f;
    this->sliceSpeed = Mc::clamp(snapped, 0.50f, 2.00f);
    this->updateSliceSpeedPresetButtons();
}

void StudioScreen::onSliceLoopChanged(CBaseUICheckbox *cb) {
    if(cb != nullptr) this->sliceLoop = cb->isChecked();
}

void StudioScreen::onAiSliderChanged(CBaseUISlider *slider) {
    if(slider == nullptr) return;
    const f32 snapped = std::round(slider->getFloat() * 10.f) / 10.f;
    if(slider == this->aiStarSlider) {
        this->aiStars = Mc::clamp(snapped, 5.5f, 10.5f);
    } else if(slider == this->aiArSlider) {
        this->aiAR = Mc::clamp(snapped, 8.0f, 10.0f);
    } else if(slider == this->aiCsSlider) {
        this->aiCS = Mc::clamp(snapped, 3.0f, 6.0f);
    } else if(slider == this->aiOdSlider) {
        this->aiOD = Mc::clamp(snapped, 7.0f, 10.0f);
    }
}

void StudioScreen::onAiUseTimingChanged(CBaseUICheckbox *cb) {
    if(cb != nullptr) this->aiUseTiming = cb->isChecked();
}

void StudioScreen::onCompareMenuClicked(std::string_view /*text*/, int id) {
    if(id >= 0 && (size_t)id < this->compareCandidates.size()) {
        this->selectCompareCandidate((size_t)id);
        this->updateLayout();
    }
}

void StudioScreen::onBack() {
    this->stopStudioMusic(true);
    ui->setScreen(ui->getRankingScreenBase());
}

CBaseUIElement *StudioScreen::getTextTarget(CBaseUIElement *focus) {
    if(!this->bVisible) return nullptr;
    if(this->compareMenu != nullptr && this->compareMenu->isVisible()) {
        if(auto *menuSearch = this->compareMenu->getSearchTextbox()) return menuSearch;
    }
    return UIScreen::getTextTarget(focus);
}

void StudioScreen::updateLayout() {
    const vec2 screenSize = osu->getVirtScreenSize();
    this->setSize(screenSize);

    const f32 s = Osu::getUIScale();
    const f32 topBarH = 56.f * s;
    const f32 outerPad = 12.f * s;
    const f32 colGap = 10.f * s;
    const f32 innerGap = 8.f * s;

    const f32 topOffset = ThemeManager::isLazer() ? LazerToolbar::HEIGHT : 0.f;
    this->topBarRect = McRect{0.f, topOffset, screenSize.x, topBarH};

    // Top bar right buttons
    const f32 backW = 76.f * s;
    const f32 zoomW = 136.f * s;
    const f32 audioW = 88.f * s;
    const f32 topBtnH = 28.f * s;
    const f32 topBtnY = topOffset + (topBarH - topBtnH) * 0.5f;
    this->backBtn->setRelPos(screenSize.x - outerPad - backW, topBtnY);
    this->backBtn->setSize(backW, topBtnH);
    this->zoomBtn->setRelPos(screenSize.x - outerPad - backW - 8.f * s - zoomW, topBtnY);
    this->zoomBtn->setSize(zoomW, topBtnH);
    this->audioBtn->setRelPos(screenSize.x - outerPad - backW - 8.f * s - zoomW - 8.f * s - audioW, topBtnY);
    this->audioBtn->setSize(audioW, topBtnH);

    // Two-column grid (~74% left / ~26% right)
    const f32 contentY = this->topBarRect.getY() + this->topBarRect.getHeight() + 10.f * s;
    const f32 contentW = Mc::max(320.f, screenSize.x - outerPad * 2.f);
    const f32 contentH = Mc::max(240.f, screenSize.y - contentY - outerPad);
    const f32 rightW = Mc::clamp(contentW * 0.26f, Mc::min(320.f * s, contentW * 0.40f), 460.f * s);
    const f32 leftW = contentW - colGap - rightW;
    const f32 leftX = outerPad;
    const f32 rightX = leftX + leftW + colGap;

    // Left column: Playfield (top) + chunky osu!-cursor-friendly Transport panel (bottom)
    const f32 transportH = 194.f * s;
    const f32 pfH = Mc::max(140.f, contentH - transportH - innerGap);
    this->playfieldRect = McRect{leftX, contentY, leftW, pfH};
    this->playfield->setRelPos(leftX, contentY);
    this->playfield->setSize(leftW, pfH);

    const f32 trY = contentY + pfH + innerGap;
    this->transportRect = McRect{leftX, trY, leftW, transportH};

    // Transport Row 1: left step buttons + Play/Pause, right miss/speed buttons
    const f32 trPad = 12.f * s;
    const f32 trPadY = 14.f * s;
    const f32 trRowGap = 12.f * s;
    const f32 row1Y = trY + trPadY;
    const f32 row1H = 36.f * s;
    const f32 btnGap = 6.f * s;

    // Compute proportional widths so Row 1 never overlaps even at narrow widths
    const std::array<f32, 7> leftWeights{48.f, 48.f, 62.f, 76.f, 62.f, 48.f, 48.f};
    const std::array<f32, 6> rightWeights{72.f, 72.f, 48.f, 48.f, 48.f, 48.f};
    const f32 totalWeightW = 728.f;
    const f32 availRow1W = Mc::max(120.f, leftW - trPad * 2.f - 12.f * btnGap - 12.f * s);
    const f32 wScale = Mc::min(1.0f * s, availRow1W / totalWeightW);

    f32 cx = leftX + trPad;
    for(size_t i = 0; i < 3; i++) {
        const f32 bw = leftWeights[i] * wScale;
        this->stepBtns[i]->setRelPos(cx, row1Y);
        this->stepBtns[i]->setSize(bw, row1H);
        cx += bw + btnGap;
    }
    {
        const f32 bw = leftWeights[3] * wScale;
        this->playPauseBtn->setRelPos(cx, row1Y);
        this->playPauseBtn->setSize(bw, row1H);
        cx += bw + btnGap;
    }
    for(size_t i = 3; i < 6; i++) {
        const f32 bw = leftWeights[i + 1] * wScale;
        this->stepBtns[i]->setRelPos(cx, row1Y);
        this->stepBtns[i]->setSize(bw, row1H);
        cx += bw + btnGap;
    }

    f32 rightGroupW = 6.f * btnGap;
    for(f32 rw : rightWeights) rightGroupW += rw * wScale;
    f32 rx = leftX + leftW - trPad - rightGroupW;
    rx = Mc::max(rx, cx + 6.f * s);

    this->prevMissBtn->setRelPos(rx, row1Y);
    this->prevMissBtn->setSize(rightWeights[0] * wScale, row1H);
    rx += rightWeights[0] * wScale + btnGap;

    this->nextMissBtn->setRelPos(rx, row1Y);
    this->nextMissBtn->setSize(rightWeights[1] * wScale, row1H);
    rx += rightWeights[1] * wScale + btnGap * 2.f;

    for(size_t i = 0; i < 4; i++) {
        const f32 bw = rightWeights[2 + i] * wScale;
        this->speedBtns[i]->setRelPos(rx, row1Y);
        this->speedBtns[i]->setSize(bw, row1H);
        rx += bw + btnGap;
    }

    // Transport Row 2: Chunky Timeline
    const f32 tlY = row1Y + row1H + trRowGap;
    const f32 tlH = 64.f * s;
    this->timeline->setRelPos(leftX + trPad, tlY);
    this->timeline->setSize(leftW - trPad * 2.f, tlH);

    // Transport Row 3: Slice range pill + Full Map + Speed slider + Loop + Play Slice button
    const f32 row3Y = tlY + tlH + trRowGap;
    const f32 row3H = 38.f * s;
    const f32 pillH = 34.f * s;
    const f32 slicePillW = Mc::min(200.f * s, (leftW - trPad * 2.f) * 0.26f);
    this->slicePillRect = McRect{leftX + trPad, row3Y + (row3H - pillH) * 0.5f, slicePillW, pillH};

    const f32 fullMapW = 86.f * s;
    const f32 fullMapX = this->slicePillRect.getMaxX() + 8.f * s;
    this->fullMapSliceBtn->setRelPos(fullMapX, this->slicePillRect.getY());
    this->fullMapSliceBtn->setSize(fullMapW, pillH);

    const f32 playSliceW = 128.f * s;
    this->playSliceBtn->setRelPos(leftX + leftW - trPad - playSliceW, row3Y);
    this->playSliceBtn->setSize(playSliceW, row3H);

    const f32 loopW = 76.f * s;
    const f32 loopH = 30.f * s;
    const f32 loopX = this->playSliceBtn->getRelPos().x - 10.f * s - loopW;
    this->sliceLoopCheck->setRelPos(loopX, row3Y + (row3H - loopH) * 0.5f);
    this->sliceLoopCheck->setSize(loopW, loopH);

    const f32 speedLblW = 54.f * s;
    const f32 speedValW = 52.f * s;
    const f32 speedAreaX = fullMapX + fullMapW + 10.f * s;
    this->sliceSpeedLabelRect = McRect{speedAreaX, row3Y, speedLblW, row3H};
    const f32 sliderX = speedAreaX + speedLblW;
    const f32 sliderW = Mc::max(64.f * s, loopX - 8.f * s - speedValW - sliderX);
    const f32 sliderH = 34.f * s;

    this->sliceSpeedSlider->setLineOutlineSize(Mc::max(1, (int)std::lround(1.5f * s)));
    this->sliceSpeedSlider->setBlockSize(22.f * s, 22.f * s);
    this->sliceSpeedSlider->setRelPos(sliderX, row3Y + (row3H - sliderH) * 0.5f);
    this->sliceSpeedSlider->setSize(sliderW, sliderH);
    this->sliceSpeedTextRect = McRect{sliderX + sliderW + 6.f * s, row3Y, speedValW, row3H};

    // Right column
    this->rightColRect = McRect{rightX, contentY, rightW, contentH};
    const f32 tabH = 28.f * s;
    const f32 tabGap = 6.f * s;
    const f32 tabW = (rightW - tabGap) * 0.5f;
    this->tabAnalysisBtn->setRelPos(rightX, contentY);
    this->tabAnalysisBtn->setSize(tabW, tabH);
    this->tabAiBtn->setRelPos(rightX + tabW + tabGap, contentY);
    this->tabAiBtn->setSize(tabW, tabH);

    const f32 cardsTopY = contentY + tabH + innerGap;
    const f32 cardPad = 10.f * s;
    const f32 cardInnerW = rightW - cardPad * 2.f;

    // Analysis tab cards
    const bool hasGhost = (this->compareIndex > 0 && this->compareIndex < this->compareCandidates.size() &&
                           this->compareCandidates[this->compareIndex].loaded);
    const f32 cmpCardH = hasGhost ? 254.f * s : 68.f * s;
    this->compareCardRect = McRect{rightX, cardsTopY, rightW, cmpCardH};
    this->compareSelectBtn->setRelPos(rightX + cardPad, cardsTopY + 28.f * s);
    this->compareSelectBtn->setSize(cardInnerW, 28.f * s);

    const f32 tapCardY = cardsTopY + cmpCardH + innerGap;
    const bool hasAnalog = this->analogData.valid;
    const bool hasAnalogJumps = hasAnalog && (this->analogSmallJumpMm > 0.f && this->analogBigJumpMm > 0.f);
    const bool hasJumpSpeed = (this->report.mapEffectiveBpm > 0.f && this->report.jumpTapBpm > 0.f);
    const bool hasBurstSpeed = (this->report.mapEffectiveBpm > 0.f && this->report.burstTapBpm > 0.f);
    const int speedRows = (hasJumpSpeed ? 1 : 0) + (hasBurstSpeed ? 1 : 0);
    f32 tapCardH = (hasAnalog ? (hasAnalogJumps ? 236.f * s : 216.f * s) : 152.f * s) + (f32)speedRows * 20.f * s;
    const f32 contentBottom = contentY + contentH;
    const u32 missRowCount = this->report.leftEarlyCount + this->report.tappedEarlyCount +
                             this->report.missedAimCount + this->report.noTapCount;
    const f32 minimumMissCardH = missRowCount > 0 ? 154.f * s : 54.f * s;
    const f32 fullMissY = tapCardY + tapCardH + innerGap;
    const f32 fullSpaceForNewCards = contentBottom - fullMissY - minimumMissCardH - innerGap * 2.f;
    this->compactTappingCard = fullSpaceForNewCards < 144.f * s;
    if(this->compactTappingCard) tapCardH = 152.f * s;
    this->tappingCardRect = McRect{rightX, tapCardY, rightW, tapCardH};

    const f32 missCardY = tapCardY + tapCardH + innerGap;
    const f32 missCardH = missRowCount > 0 ? 154.f * s : 54.f * s;
    this->missesCardRect = McRect{rightX, missCardY, rightW, missCardH};

    const f32 rowStartY = missCardY + 44.f * s;
    const f32 rowH = 24.f * s;
    const f32 rowGap = 2.f * s;
    for(size_t i = 0; i < 4; i++) {
        this->missRowBtns[i]->setRelPos(rightX + cardPad, rowStartY + (f32)i * (rowH + rowGap));
        this->missRowBtns[i]->setSize(cardInnerW, rowH);
    }

    const f32 newCardsAvailable = Mc::max(0.f, contentBottom - missCardY - missCardH - innerGap * 2.f);
    const f32 quickCardH = Mc::min(92.f * s, newCardsAvailable * 0.42f);
    const f32 habitsCardH = Mc::min(156.f * s, newCardsAvailable - quickCardH);
    const f32 quickCardY = missCardY + missCardH + innerGap;
    const f32 habitsCardY = quickCardY + quickCardH + innerGap;
    this->quickSliceCardRect = McRect{rightX, quickCardY, rightW, quickCardH};
    this->sessionHabitsCardRect = McRect{rightX, habitsCardY, rightW, habitsCardH};

    const f32 quickX = rightX + cardPad;
    const f32 quickW = cardInnerW;
    const f32 quickRow1Y = quickCardY + 23.f * s;
    const f32 quickRowH = Mc::min(24.f * s, Mc::max(14.f * s, (quickCardH - 36.f * s) * 0.5f));
    const size_t visibleKiaiCount = Mc::min(this->report.kiaiSections.size(), this->sliceKiaiBtns.size());
    const f32 quickButtonGap = 4.f * s;
    const size_t quickButtonCount = 1 + visibleKiaiCount;
    const f32 quickButtonsW = quickW - (f32)(quickButtonCount - 1) * quickButtonGap;
    const f32 worstW = visibleKiaiCount > 0 ? quickButtonsW * 0.32f : quickButtonsW;
    this->sliceWorstChokeBtn->setRelPos(quickX, quickRow1Y);
    this->sliceWorstChokeBtn->setSize(worstW, quickRowH);
    f32 kiaiX = quickX + worstW + quickButtonGap;
    const f32 kiaiW = visibleKiaiCount > 0
                          ? (quickButtonsW - worstW) / (f32)visibleKiaiCount
                          : 0.f;
    for(size_t i = 0; i < this->sliceKiaiBtns.size(); ++i) {
        if(i >= visibleKiaiCount) continue;
        this->sliceKiaiBtns[i]->setRelPos(kiaiX, quickRow1Y);
        this->sliceKiaiBtns[i]->setSize(kiaiW, quickRowH);
        kiaiX += kiaiW + quickButtonGap;
    }
    const f32 quickRow2Y = quickRow1Y + quickRowH + 4.f * s;
    const f32 speedGap = 5.f * s;
    const f32 speedW = (quickW - speedGap * 2.f) / 3.f;
    for(size_t i = 0; i < this->sliceSpeedPresetBtns.size(); ++i) {
        this->sliceSpeedPresetBtns[i]->setRelPos(quickX + (f32)i * (speedW + speedGap), quickRow2Y);
        this->sliceSpeedPresetBtns[i]->setSize(speedW, quickRowH);
    }

    const bool tightHabits = habitsCardH < 96.f * s;
    const f32 habitButtonH = (tightHabits ? 18.f : 22.f) * s;
    const f32 styleH = (tightHabits ? 16.f : 20.f) * s;
    const f32 styleGap = (tightHabits ? 3.f : 4.f) * s;
    const f32 styleY = habitsCardY + habitsCardH - 6.f * s - habitButtonH - styleGap - styleH;
    const f32 styleW = (cardInnerW - 3.f * styleGap) / 4.f;
    for(size_t i = 0; i < this->freshStyleBtns.size(); ++i) {
        this->freshStyleBtns[i]->setRelPos(rightX + cardPad + (f32)i * (styleW + styleGap), styleY);
        this->freshStyleBtns[i]->setSize(styleW, styleH);
    }
    this->freshSimilarMapBtn->setRelPos(rightX + cardPad,
                                        habitsCardY + habitsCardH - 6.f * s - habitButtonH);
    this->freshSimilarMapBtn->setSize(cardInnerW, habitButtonH);

    // AI Map tab card
    const f32 aiCardH = Mc::min(392.f * s, contentY + contentH - cardsTopY);
    this->aiCardRect = McRect{rightX, cardsTopY, rightW, aiCardH};

    f32 ay = cardsTopY + 30.f * s;
    const f32 starBoxH = 48.f * s;
    this->aiStarsBoxRect = McRect{rightX + cardPad, ay, cardInnerW, starBoxH};
    this->aiStarSlider->setRelPos(rightX + cardPad + 8.f * s, ay + 24.f * s);
    this->aiStarSlider->setSize(cardInnerW - 16.f * s, 18.f * s);
    this->aiStarSlider->setBlockSize(13.f * s, 13.f * s);
    ay += starBoxH + 8.f * s;

    this->aiStyleLabelRect = McRect{rightX + cardPad, ay, cardInnerW, 16.f * s};
    ay += 18.f * s;

    const f32 stBtnW = (cardInnerW - 6.f * s) * 0.5f;
    const f32 stBtnH = 26.f * s;
    for(size_t i = 0; i < 4; i++) {
        const size_t col = i % 2;
        const size_t row = i / 2;
        this->aiStyleBtns[i]->setRelPos(rightX + cardPad + (f32)col * (stBtnW + 6.f * s),
                                        ay + (f32)row * (stBtnH + 5.f * s));
        this->aiStyleBtns[i]->setSize(stBtnW, stBtnH);
    }
    ay += stBtnH * 2.f + 5.f * s + 8.f * s;

    const f32 miniGap = 6.f * s;
    const f32 miniW = (cardInnerW - miniGap * 2.f) / 3.f;
    const f32 miniH = 48.f * s;
    this->aiArBoxRect = McRect{rightX + cardPad, ay, miniW, miniH};
    this->aiCsBoxRect = McRect{rightX + cardPad + miniW + miniGap, ay, miniW, miniH};
    this->aiOdBoxRect = McRect{rightX + cardPad + (miniW + miniGap) * 2.f, ay, miniW, miniH};

    this->aiArSlider->setRelPos(this->aiArBoxRect.getX() + 6.f * s, ay + 24.f * s);
    this->aiArSlider->setSize(miniW - 12.f * s, 18.f * s);
    this->aiArSlider->setBlockSize(12.f * s, 12.f * s);

    this->aiCsSlider->setRelPos(this->aiCsBoxRect.getX() + 6.f * s, ay + 24.f * s);
    this->aiCsSlider->setSize(miniW - 12.f * s, 18.f * s);
    this->aiCsSlider->setBlockSize(12.f * s, 12.f * s);

    this->aiOdSlider->setRelPos(this->aiOdBoxRect.getX() + 6.f * s, ay + 24.f * s);
    this->aiOdSlider->setSize(miniW - 12.f * s, 18.f * s);
    this->aiOdSlider->setBlockSize(12.f * s, 12.f * s);
    ay += miniH + 8.f * s;

    this->aiUseTimingCheck->setRelPos(rightX + cardPad, ay);
    this->aiUseTimingCheck->setSize(cardInnerW, 24.f * s);
    ay += 28.f * s;

    this->aiGenerateBtn->setRelPos(rightX + cardPad, ay);
    this->aiGenerateBtn->setSize(cardInnerW, 32.f * s);
    ay += 38.f * s;

    this->aiProgressRect = McRect{rightX + cardPad, ay, cardInnerW, 30.f * s};

    this->update_pos();
}

CBaseUIContainer *StudioScreen::setVisible(bool visible) {
    if(!visible) this->stopStudioMusic(true);
    ScreenBackable::setVisible(visible);
    this->backButton->setVisible(false);
    if(visible) {
        CoachAnalyzer::getBoundKeyLabels(this->k1Label, this->k2Label);
        this->refreshTabVisibility();
        this->updateLayout();
        if(this->audioEnabled) {
            this->loadStudioMusic();
            this->syncStudioMusic(true);
        }
    } else if(this->compareMenu != nullptr) {
        this->compareMenu->setVisible2(false);
    }
    return this;
}

void StudioScreen::tick() {
    UIScreen::tick();
    if(this->studioMusicLoaded) this->studioMusic.update();
    if(!this->bVisible) return;

    if(this->isPlaying && !(this->timeline != nullptr && this->timeline->isDraggingPlayhead())) {
        const f64 dtMS = engine->getFrameTime() * 1000.0 * (f64)this->playbackSpeed * (f64)this->clockRate;
        this->currentTimeMS += dtMS;
        if(this->currentTimeMS > (f64)this->totalLengthMS) {
            this->currentTimeMS = 0.0;
        }
    }

    if(this->audioEnabled && this->studioMusicLoaded) {
        if(this->isPlaying && !(this->timeline != nullptr && this->timeline->isDraggingPlayhead()) &&
           StudioAudioSync::shouldResyncStudioAudio(this->currentTimeMS, this->studioMusic.getTime(),
                                                    this->mapOffsetMS)) {
            this->syncStudioMusic(true);
        } else if(this->isPlaying != this->studioMusic.isPlaying()) {
            this->syncStudioMusic(this->isPlaying);
        }
    }

    this->pollAiStatus();
}

void StudioScreen::updateInput(CBaseUIEventCtx &c) {
    if(!this->bVisible) return;
    UIScreen::updateInput(c);
}

void StudioScreen::onKeyDown(KeyboardEvent &e) {
    if(!this->bVisible) return;

    if(this->compareMenu != nullptr && this->compareMenu->isVisible()) {
        ScreenBackable::onKeyDown(e);
        return;
    }

    if(e == KEY_SPACE && !e.isRepeat()) {
        this->togglePlayPause();
        e.consume();
        return;
    }
    if(e == KEY_LEFT) {
        this->stepTime(-10);
        e.consume();
        return;
    }
    if(e == KEY_RIGHT) {
        this->stepTime(10);
        e.consume();
        return;
    }
    if(e == MC_SCANCODE_LEFTBRACKET && !e.isRepeat()) {
        this->jumpToMiss(false);
        e.consume();
        return;
    }
    if(e == MC_SCANCODE_RIGHTBRACKET && !e.isRepeat()) {
        this->jumpToMiss(true);
        e.consume();
        return;
    }

    ScreenBackable::onKeyDown(e);
}

void StudioScreen::draw() {
    if(!this->bVisible) return;

    const vec2 screenSize = osu->getVirtScreenSize();
    const f32 s = Osu::getUIScale();

    // Full-screen dark studio backdrop
    g->setColor(COL_STUDIO_BG);
    g->fillRect(0.f, 0.f, screenSize.x, screenSize.y);

    // Top bar
    g->setColor(COL_TOPBAR_BG);
    g->fillRect(0.f, this->topBarRect.getY(), screenSize.x, this->topBarRect.getHeight());
    g->setColor(COL_BORDER);
    g->fillRectf(0.f, this->topBarRect.getY() + this->topBarRect.getHeight(), screenSize.x, 1.f);

    McFont *boldFont = osu->getSongBrowserFontBold();
    McFont *smallFont = engine->getDefaultFont();

    if(boldFont && smallFont) {
        std::string titleText = "Post-Match Studio";
        if(this->beatmap != nullptr) {
            titleText = fmt::format("{} - {} [{}]", this->beatmap->getArtist(), this->beatmap->getTitle(),
                                    this->beatmap->getDifficultyName());
        }
        std::string modsStr = ScoreButton::getModsStringForDisplay(this->score.mods);
        if(modsStr.empty()) modsStr = "NM";

        const f32 pad = 12.f * s;
        const f32 rightButtonsLeft = this->audioBtn->getPos().x - 10.f * s;
        const f32 modsPillW = Mc::max(32.f * s, smallFont->getStringWidth(modsStr) * 0.80f + 14.f * s);
        const f32 titleMaxW = Mc::max(0.f, rightButtonsLeft - pad - modsPillW - 10.f * s);
        const f32 titleScale = 0.62f;
        const f32 titleDrawnW = Mc::min(titleMaxW, boldFont->getStringWidth(titleText) * titleScale);

        const f32 headerY = this->topBarRect.getY();
        drawTextFit(boldFont, titleText, pad, headerY + 25.f * s, titleMaxW, COL_TEXT, titleScale);

        const McRect modsPill{pad + titleDrawnW + 8.f * s, headerY + 10.f * s, modsPillW, 18.f * s};
        const bool isNM = (modsStr == "NM");
        drawCardFrame(modsPill, isNM ? rgba(139, 154, 178, 28) : rgba(104, 204, 244, 34),
                      isNM ? rgba(139, 154, 178, 70) : rgba(104, 204, 244, 90), 5.f * s);
        drawTextCenterFit(smallFont, modsStr, modsPill, isNM ? COL_MUTED : COL_CYAN, 0.78f, false);

        f32 stars = this->score.ppv2_total_stars;
        if(stars <= 0.f && this->beatmap != nullptr && db != nullptr) {
            stars = db->get_star_rating(this->score.beatmap_hash, this->score.mods.flags, this->score.mods.speed);
            if(stars <= 0.f) stars = this->beatmap->getStarsNomod();
        }
        const i32 bpm =
            this->beatmap != nullptr ? (i32)std::lround((f32)this->beatmap->getMostCommonBPM() * this->clockRate) : 0;
        const f32 acc = computeScoreAccuracy(this->score);

        const std::string subLine = fmt::format("{:.2f}* | {} BPM | {:.2f}% | {} misses | UR {:.0f}", stars, bpm, acc,
                                                this->report.totalMisses, this->report.urOverall);
        drawTextFit(smallFont, subLine, pad, headerY + 45.f * s, rightButtonsLeft - pad, COL_MUTED, 0.88f, false);
    }

    // Transport panel container
    drawCardFrame(this->transportRect, COL_PANEL_BG, COL_BORDER, 8.f * s);

    if(smallFont) {
        // Slice range pill
        const u32 durSec = (this->sliceEndMS > this->sliceStartMS)
                               ? (u32)std::lround((f32)(this->sliceEndMS - this->sliceStartMS) / 1000.f)
                               : 0u;
        const std::string sliceText =
            fmt::format("{} -> {} ({}s)", formatMMSS(this->sliceStartMS), formatMMSS(this->sliceEndMS), durSec);
        drawCardFrame(this->slicePillRect, rgba(52, 211, 153, 30), rgba(52, 211, 153, 85), 6.f * s);
        drawTextCenterFit(smallFont, sliceText, this->slicePillRect, COL_GREEN, 0.90f, false);

        // Speed label & bold live readout
        const f32 r3Baseline =
            this->slicePillRect.getY() + (this->slicePillRect.getHeight() + smallFont->getHeight() * 0.92f) * 0.5f - 1.f;
        drawTextFit(smallFont, "Speed:", this->sliceSpeedLabelRect.getX(), r3Baseline,
                    this->sliceSpeedLabelRect.getWidth(), COL_MUTED, 0.92f, false);
        McFont *valFont = boldFont ? boldFont : smallFont;
        const f32 valScale = boldFont ? 0.54f : 0.96f;
        const f32 valBaseline =
            this->sliceSpeedTextRect.getY() +
            (this->sliceSpeedTextRect.getHeight() + valFont->getHeight() * valScale) * 0.5f - 1.f;
        drawTextFit(valFont, fmt::format("{:.2f}x", this->sliceSpeed), this->sliceSpeedTextRect.getX(), valBaseline,
                    this->sliceSpeedTextRect.getWidth(), COL_GREEN, valScale, false);
    }

    // Right column cards
    if(this->activeRightTab == RightTab::ANALYSIS && smallFont) {
        const f32 cardPad = 10.f * s;
        const f32 hdrScale = 0.80f;
        const f32 bodyScale = 0.88f;

        // Card 1: COMPARE REPLAY
        drawCardFrame(this->compareCardRect, COL_CARD_BG, COL_BORDER, 8.f * s);
        drawTextFit(smallFont, "COMPARE REPLAY", this->compareCardRect.getX() + cardPad,
                    this->compareCardRect.getY() + 19.f * s, this->compareCardRect.getWidth() - cardPad * 2.f,
                    COL_MUTED, hdrScale, false);

        if(this->compareIndex > 0 && this->compareIndex < this->compareCandidates.size() &&
           this->compareCandidates[this->compareIndex].loaded) {
            const auto &comparison = this->compareCandidates[this->compareIndex];
            // Score metadata and analyzed input samples are distinct sources. A real zero is not a missing sample.
            const auto missing = std::string("\xe2\x80\x94");
            const auto valuesFor = [&](const FinishedScore &sc, const CoachReport &r) {
                const bool hasJudgements = sc.num300s + sc.num100s + sc.num50s + sc.numMisses > 0;
                const auto value = [&](bool present, f32 number, auto formatter) {
                    return present && std::isfinite(number) ? formatter(number) : missing;
                };
                const auto whole = [](f32 number) { return fmt::format("{:.0f}", number); };
                const auto hold = [](f32 ms) { return fmt::format("{:.0f} ms", ms); };
                const auto bpm = [](f32 speed) { return fmt::format("{:.0f} BPM", speed); };
                auto mods = ScoreButton::getModsStringForDisplay(sc.mods);
                if(mods.empty()) mods = "NM";
                return std::array{
                    hasJudgements ? fmt::format("{:.2f}%", computeScoreAccuracy(sc)) : missing,
                    std::move(mods),
                    value(r.timingSampleCount >= 2, r.urOverall, whole),
                    value(r.timingSampleCount > 0, r.meanOffsetMs, formatSignedMs),
                    value(r.k1HitCount > 0, r.k1MeanErrMs, formatSignedMs),
                    value(r.k2HitCount > 0, r.k2MeanErrMs, formatSignedMs),
                    value(r.k1HoldSampleCount > 0, r.medianHoldK1Ms, hold),
                    value(r.k2HoldSampleCount > 0, r.medianHoldK2Ms, hold),
                    value(r.jumpTapBpm > 0.f, r.jumpTapBpm, bpm),
                    value(r.burstTapBpm > 0.f, r.burstTapBpm, bpm),
                    hasJudgements ? fmt::format("{}", sc.numMisses) : missing,
                };
            };
            const std::array labels{"Accuracy", "Mods", "UR", "Avg offset", "K1 delay", "K2 delay",
                                    "K1 hold", "K2 hold", "Jump tap speed", "Burst tap speed", "Misses (score)"};
            const auto base = valuesFor(this->score, this->report);
            const auto selected = valuesFor(comparison.score, comparison.report);

            const f32 x = this->compareCardRect.getX() + cardPad;
            const f32 w = this->compareCardRect.getWidth() - cardPad * 2.f;
            const f32 labelW = w * .34f;
            const f32 colW = (w - labelW) * .5f;
            const f32 pad = 6.f * s;
            const f32 headerY = this->compareSelectBtn->getPos().y + this->compareSelectBtn->getSize().y + 7.f * s;
            const f32 headerH = 20.f * s;
            const f32 rowH = 14.4f * s;
            const f32 baseX = x + labelW, selectedX = baseX + colW;
            const f32 valueW = colW - pad * 2.f;
            g->setColor(withAlpha(COL_CYAN, 25));
            g->fillRectf(baseX, headerY, colW, headerH);
            g->setColor(withAlpha(COL_GOLD, 25));
            g->fillRectf(selectedX, headerY, colW, headerH);
            drawTextCenterFit(smallFont, "BASE REPLAY", McRect{baseX, headerY, colW, headerH}, COL_CYAN,
                              hdrScale, false);
            drawTextCenterFit(smallFont, "SELECTED REPLAY", McRect{selectedX, headerY, colW, headerH}, COL_GOLD,
                              hdrScale, false);

            for(size_t i = 0; i < labels.size(); ++i) {
                const f32 y = headerY + headerH + (f32)i * rowH;
                if(i % 2 == 0) {
                    g->setColor(rgba(255, 255, 255, 8));
                    g->fillRectf(x, y, w, rowH);
                }
                const f32 baseline = y + rowH * .78f;
                drawTextFit(smallFont, labels[i], x + pad, baseline, labelW - pad * 2.f, COL_MUTED, hdrScale, false);
                drawTextRightFit(smallFont, base[i], baseX + colW - pad, baseline, valueW,
                                 base[i] == missing ? COL_GRAY : COL_TEXT, hdrScale, false);
                drawTextRightFit(smallFont, selected[i], selectedX + colW - pad, baseline, valueW,
                                 selected[i] == missing ? COL_GRAY : COL_TEXT, hdrScale, false);
            }
        }

        // Card 2: TAPPING
        drawCardFrame(this->tappingCardRect, COL_CARD_BG, COL_BORDER, 8.f * s);
        {
            const f32 xL = this->tappingCardRect.getX() + cardPad;
            const f32 xR = this->tappingCardRect.getMaxX() - cardPad;
            const f32 innerW = this->tappingCardRect.getWidth() - cardPad * 2.f;

            drawTextFit(smallFont, "TAPPING", xL, this->tappingCardRect.getY() + 19.f * s, innerW * 0.5f, COL_MUTED,
                        hdrScale, false);
            drawTextRightFit(smallFont, fmt::format("UR {:.0f}", this->report.urOverall), xR,
                             this->tappingCardRect.getY() + 19.f * s, innerW * 0.45f, COL_MUTED, hdrScale, false);

            // Row 1: K1 | K2 | Gap
            const f32 r1Y = this->tappingCardRect.getY() + 44.f * s;
            const std::string k1Text = fmt::format("{} {}", this->k1Label, formatSignedMs(this->report.k1MeanErrMs));
            const std::string k2Text = fmt::format("{} {}", this->k2Label, formatSignedMs(this->report.k2MeanErrMs));

            const f32 gap = this->report.fingerBalanceGapMs;
            const Color gapCol = (gap <= 2.5f) ? COL_GREEN : (gap <= 5.0f ? COL_YELLOW : COL_RED);
            const Color gapBg = (gap <= 2.5f) ? rgba(52, 211, 153, 30)
                                              : (gap <= 5.0f ? rgba(251, 191, 36, 30) : rgba(251, 113, 133, 30));
            const std::string gapText = fmt::format("Gap {:.1f}ms", gap);
            const f32 gapPillW = Mc::min(innerW * 0.31f, smallFont->getStringWidth(gapText) * 0.80f + 12.f * s);
            const McRect gapPill{xR - gapPillW, r1Y - 14.f * s, gapPillW, 18.f * s};
            drawCardFrame(gapPill, gapBg, withAlpha(gapCol, 90), 5.f * s);
            drawTextCenterFit(smallFont, gapText, gapPill, gapCol, 0.78f, false);

            const f32 k1MaxW = innerW * 0.32f;
            const f32 k2X = xL + innerW * 0.34f;
            const f32 k2MaxW = Mc::max(16.f, gapPill.getX() - 6.f * s - k2X);
            drawTextFit(smallFont, k1Text, xL, r1Y, k1MaxW, COL_TEXT, bodyScale, false);
            drawTextFit(smallFont, k2Text, k2X, r1Y, k2MaxW, COL_TEXT, bodyScale, false);

            // Row 2: Avg Hit Offset + osu!-style visual error bar
            const f32 r2Y = this->tappingCardRect.getY() + 72.f * s;
            const char *dir = std::abs(this->report.meanOffsetMs) < 0.05f ? "on beat"
                              : (this->report.meanOffsetMs < 0.f ? "early" : "late");
            const Color offCol = std::abs(this->report.meanOffsetMs) <= 4.f ? COL_GREEN
                                 : (std::abs(this->report.meanOffsetMs) <= 10.f ? COL_YELLOW : COL_RED);
            drawTextFit(smallFont, "Avg Hit Offset", xL, r2Y, innerW * 0.5f, COL_MUTED, 0.82f, false);
            drawTextRightFit(smallFont, fmt::format("{} {}", formatSignedMs(this->report.meanOffsetMs), dir), xR, r2Y,
                             innerW * 0.5f, offCol, 0.84f, false);

            const f32 barY = r2Y + 8.f * s;
            const f32 barH = 10.f * s;
            g->fillGradient(vec2{xL, barY}, vec2{innerW * 0.5f, barH}, rgba(104, 204, 244, 56), rgba(52, 211, 153, 76),
                            rgba(104, 204, 244, 56), rgba(52, 211, 153, 76));
            g->fillGradient(vec2{xL + innerW * 0.5f, barY}, vec2{innerW * 0.5f, barH}, rgba(52, 211, 153, 76),
                            rgba(251, 191, 36, 56), rgba(52, 211, 153, 76), rgba(251, 191, 36, 56));
            g->setColor(rgba(255, 255, 255, 24));
            g->drawRectf(xL, barY, innerW, barH);

            // Center tick
            g->setColor(rgba(255, 255, 255, 160));
            g->fillRectf(xL + innerW * 0.5f - 1.f, barY, 2.f, barH);

            // Offset marker clamped to [-30, +30]ms
            const f32 norm = (Mc::clamp(this->report.meanOffsetMs, -30.f, 30.f) + 30.f) / 60.f;
            const f32 markW = 4.f * s;
            const f32 markX = xL + norm * innerW - markW * 0.5f;
            g->setColor(offCol);
            g->fillRectf(Graphics::FillRectOptions{
                .x = markX, .y = barY - 2.f * s, .width = markW, .height = barH + 4.f * s, .cornerRadius = 2.f});

            const f32 lblY = barY + barH + 14.f * s;
            drawTextFit(smallFont, "-30ms early", xL, lblY, innerW * 0.38f, COL_GRAY, 0.74f, false);
            drawTextCenterFit(smallFont, "0", McRect{xL + innerW * 0.42f, barY + barH, innerW * 0.16f, 16.f * s},
                              COL_GRAY, 0.74f, false);
            drawTextRightFit(smallFont, "+30ms late", xR, lblY, innerW * 0.38f, COL_GRAY, 0.74f, false);

            // Row 3: Hold
            const f32 r3Y = this->tappingCardRect.getY() + 138.f * s;
            drawTextFit(smallFont, "Hold", xL, r3Y, innerW * 0.30f, COL_MUTED, bodyScale, false);
            const std::string holdVal = fmt::format("{} {:.0f}ms | {} {:.0f}ms", this->k1Label,
                                                    this->report.medianHoldK1Ms, this->k2Label,
                                                    this->report.medianHoldK2Ms);
            drawTextRightFit(smallFont, holdVal, xR, r3Y, innerW * 0.70f, COL_TEXT, bodyScale, false);

            f32 curTapY = r3Y;
            auto drawSpeedRow = [&](std::string_view label, f32 tapBpm) {
                curTapY += 20.f * s;
                const f32 mapBpm = this->report.mapEffectiveBpm;
                const f32 delta = tapBpm - mapBpm;
                const f32 absDelta = std::abs(delta);
                const Color spdCol = (absDelta <= 4.0f) ? COL_GREEN : (absDelta <= 10.0f ? COL_YELLOW : COL_RED);
                const int tapInt = (int)std::lround(tapBpm);
                const int mapInt = (int)std::lround(mapBpm);
                const int deltaInt = tapInt - mapInt;
                const std::string valText =
                    (absDelta < 2.0f)
                        ? fmt::format("{} / {} BPM (on pace)", tapInt, mapInt)
                        : fmt::format("{} / {} BPM ({}{} {})", tapInt, mapInt, deltaInt > 0 ? "+" : "", deltaInt,
                                      deltaInt < 0 ? "slow" : "fast");
                drawTextFit(smallFont, label, xL, curTapY, innerW * 0.34f, COL_MUTED, bodyScale, false);
                drawTextRightFit(smallFont, valText, xR, curTapY, innerW * 0.66f, spdCol, bodyScale, false);
            };
            if(!this->compactTappingCard) {
                if(this->report.mapEffectiveBpm > 0.f && this->report.jumpTapBpm > 0.f) {
                    drawSpeedRow("Tap Speed", this->report.jumpTapBpm);
                }
                if(this->report.mapEffectiveBpm > 0.f && this->report.burstTapBpm > 0.f) {
                    drawSpeedRow("Burst Speed", this->report.burstTapBpm);
                }

                if(this->analogData.valid) {
                const f32 divY = curTapY + 12.f * s;
                g->setColor(rgba(255, 255, 255, 20));
                g->fillRectf(xL, divY, innerW, 1.f);

                const f32 hdrY = divY + 15.f * s;
                drawTextFit(smallFont, "TAP DEPTH", xL, hdrY, innerW, COL_MUTED, 0.74f, false);

                const f32 d1Y = hdrY + 19.f * s;
                drawTextFit(smallFont, "Avg Depth", xL, d1Y, innerW * 0.36f, COL_MUTED, bodyScale, false);
                const std::string avgDepthVal =
                    fmt::format("{} {:.1f}mm | {} {:.1f}mm", this->k1Label, this->analogData.avgPeakK1Mm,
                                this->k2Label, this->analogData.avgPeakK2Mm);
                drawTextRightFit(smallFont, avgDepthVal, xR, d1Y, innerW * 0.64f, COL_TEXT, bodyScale, false);

                const f32 d2Y = d1Y + 20.f * s;
                drawTextFit(smallFont, "Bottom-Out (>=3.5mm)", xL, d2Y, innerW * 0.68f, COL_MUTED, bodyScale, false);
                const f32 bo = this->analogData.bottomOutPct;
                const Color boCol = (bo < 20.f) ? COL_GREEN : (bo <= 50.f ? COL_YELLOW : COL_RED);
                drawTextRightFit(smallFont, fmt::format("{:.0f}%", bo), xR, d2Y, innerW * 0.30f, boCol, bodyScale,
                                 false);

                if(this->analogSmallJumpMm > 0.f && this->analogBigJumpMm > 0.f) {
                    const f32 d3Y = d2Y + 20.f * s;
                    drawTextFit(smallFont, "Small -> Big Jumps", xL, d3Y, innerW * 0.56f, COL_MUTED, bodyScale, false);
                    const f32 delta = this->analogBigJumpMm - this->analogSmallJumpMm;
                    const Color jmpCol =
                        (this->analogBigJumpMm >= 3.5f) ? COL_RED : (delta >= 0.35f ? COL_YELLOW : COL_GREEN);
                    drawTextRightFit(smallFont,
                                     fmt::format("{:.1f}mm -> {:.1f}mm", this->analogSmallJumpMm,
                                                 this->analogBigJumpMm),
                                     xR, d3Y, innerW * 0.44f, jmpCol, bodyScale, false);
                }
                }
            }
        }

        // Card 3: MISSES BREAKDOWN
        drawCardFrame(this->missesCardRect, COL_CARD_BG, COL_BORDER, 8.f * s);
        {
            const f32 xL = this->missesCardRect.getX() + cardPad;
            const f32 xR = this->missesCardRect.getMaxX() - cardPad;
            const f32 innerW = this->missesCardRect.getWidth() - cardPad * 2.f;

            drawTextFit(smallFont, "MISSES BREAKDOWN", xL, this->missesCardRect.getY() + 19.f * s, innerW * 0.65f,
                        COL_MUTED, hdrScale, false);
            drawTextRightFit(smallFont, fmt::format("{} total", this->report.totalMisses), xR,
                             this->missesCardRect.getY() + 19.f * s, innerW * 0.35f, COL_MUTED, hdrScale, false);

            // Stacked horizontal bar
            const f32 sbarY = this->missesCardRect.getY() + 30.f * s;
            const f32 sbarH = 7.f * s;
            g->setColor(COL_SUBBOX_BG);
            g->fillRectf(Graphics::FillRectOptions{
                .x = xL, .y = sbarY, .width = innerW, .height = sbarH, .cornerRadius = sbarH * 0.5f});

            const u32 sumCat = this->report.leftEarlyCount + this->report.tappedEarlyCount +
                               this->report.missedAimCount + this->report.noTapCount;
            if(sumCat > 0) {
                const std::array<std::pair<u32, Color>, 4> segs{{
                    {this->report.leftEarlyCount, COL_YELLOW},
                    {this->report.tappedEarlyCount, COL_RED},
                    {this->report.missedAimCount, COL_CYAN},
                    {this->report.noTapCount, COL_GRAY},
                }};
                f32 sx = xL;
                for(const auto &[cnt, col] : segs) {
                    if(cnt == 0) continue;
                    const f32 sw = innerW * ((f32)cnt / (f32)sumCat);
                    g->setColor(col);
                    g->fillRectf(sx, sbarY, sw, sbarH);
                    sx += sw;
                }
            } else {
                g->setColor(COL_GREEN);
                g->fillRectf(Graphics::FillRectOptions{
                    .x = xL, .y = sbarY, .width = innerW, .height = sbarH, .cornerRadius = sbarH * 0.5f});
            }
        }

        // Card 4: QUICK SLICE
        drawCardFrame(this->quickSliceCardRect, COL_CARD_BG, COL_BORDER, 8.f * s);
        {
            const f32 xL = this->quickSliceCardRect.getX() + cardPad;
            const f32 innerW = this->quickSliceCardRect.getWidth() - cardPad * 2.f;
            drawTextFit(smallFont, "QUICK SLICE", xL, this->quickSliceCardRect.getY() + 17.f * s,
                        innerW * 0.72f, COL_MUTED, hdrScale, false);
        }

        // Card 5: SESSION & HABITS
        drawCardFrame(this->sessionHabitsCardRect, COL_CARD_BG, COL_BORDER, 8.f * s);
        {
            const f32 xL = this->sessionHabitsCardRect.getX() + cardPad;
            const f32 xR = this->sessionHabitsCardRect.getMaxX() - cardPad;
            const f32 innerW = this->sessionHabitsCardRect.getWidth() - cardPad * 2.f;
            const CoachHabits::CoachHabitStatus *status =
                this->liveHabitStatus.has_value() ? &*this->liveHabitStatus : nullptr;
            const bool coldRun = status != nullptr && status->isColdFirstRunToday;
            const bool retryNudge = status != nullptr && status->showRetryNudge;
            const bool retryWarning = status != nullptr && status->consecutiveRetries >= 3;
            const bool hasSavedBaseline = status != nullptr && status->hasPreviousColdRun && !coldRun &&
                                          status->consecutiveRetries == 0;
            const std::string shortPrevDate =
                (status != nullptr && status->previousDate.size() >= 10)
                    ? status->previousDate.substr(5)
                    : (status != nullptr ? status->previousDate : std::string{});
            const std::string pillText = status == nullptr
                                             ? "No Baseline"
                                             : (coldRun ? "Cold 1st Run"
                                                        : (hasSavedBaseline
                                                               ? fmt::format("vs {}", shortPrevDate)
                                                               : fmt::format("Retry #{}", Mc::max(1, status->consecutiveRetries))));
            const f32 pillW = Mc::min(innerW * 0.49f, Mc::max(84.f * s, smallFont->getStringWidth(pillText) * 0.76f));
            const f32 pillH = 18.f * s;
            const McRect pill{xR - pillW, this->sessionHabitsCardRect.getY() + 6.f * s, pillW, pillH};
            const Color pillBg = coldRun ? rgba(6, 78, 59, 210)
                                         : (retryWarning ? rgba(120, 53, 15, 190)
                                                         : (hasSavedBaseline ? COL_SELECTED : rgba(35, 42, 44, 220)));
            const Color pillBorder = coldRun ? rgb(0x34d399)
                                             : (retryWarning ? rgb(0xd97706)
                                                             : (hasSavedBaseline ? COL_CYAN_BTN : COL_BTN_BORDER));
            const Color pillTextColor = coldRun ? rgb(0xa7f3d0)
                                                : (retryWarning ? rgb(0xfde68a) : COL_TEXT);
            const f32 textBottom = this->freshStyleBtns.front()->getRelPos().y - 3.f * s;
            if(pill.getMaxY() <= textBottom) {
                if(ThemeManager::isLazer()) {
                    constexpr f32 pShear = Lazer::SongSelectStyle::SHEAR_X;
                    const f32 pw = pill.getWidth() - pShear * pillH;
                    const f32 pr = Mc::min(pillH * 0.30f, pw * 0.5f);
                    Lazer::SongSelectStyle::drawRoundedSheared(pill.getX(), pill.getY(), pw, pillH, pr, pShear,
                                                               pillBorder);
                    Lazer::SongSelectStyle::drawRoundedSheared(pill.getX() + 1.f + pShear, pill.getY() + 1.f,
                                                               pw - 2.f, pillH - 2.f, Mc::max(0.f, pr - 1.f), pShear,
                                                               pillBg);
                    drawTextCenterFit(smallFont, pillText,
                                      McRect{pill.getX() + pShear * pillH * 0.5f, pill.getY(), pw, pillH},
                                      pillTextColor, 0.75f, false);
                } else {
                    drawCardFrame(pill, pillBg, pillBorder, pillH * 0.5f);
                    drawTextCenterFit(smallFont, pillText, pill, pillTextColor, 0.75f, false);
                }
                drawTextFit(smallFont, "SESSION & HABITS", xL, this->sessionHabitsCardRect.getY() + 18.f * s,
                            Mc::max(1.f, innerW - pillW - 8.f * s), COL_MUTED, hdrScale, false);
            }

            std::string detailText;
            if(status != nullptr && status->hasPreviousColdRun) {
                detailText = fmt::format("vs {}: {:+.1f}% acc / {:+}m / {:+.0f} UR", shortPrevDate,
                                         status->deltaAcc, status->deltaMisses, status->deltaUR);
            } else if(coldRun) {
                detailText = "First cold run logged today";
            } else {
                detailText = "Finish a live run on this map to log baseline";
            }
            const f32 detailY = this->sessionHabitsCardRect.getY() + 35.f * s;
            if(detailY + 3.f * s <= textBottom)
                drawTextFit(smallFont, detailText, xL, detailY, innerW, COL_TEXT, 0.76f, false);

            if(retryNudge && this->sessionHabitsCardRect.getY() + 53.f * s <= textBottom) {
                const f32 nudgeY = this->sessionHabitsCardRect.getY() + 39.f * s;
                const f32 nudgeH = 14.f * s;
                g->setColor(rgba(120, 53, 15, 88));
                g->fillRectf(Graphics::FillRectOptions{.x = xL,
                                                     .y = nudgeY,
                                                     .width = innerW,
                                                     .height = nudgeH,
                                                     .cornerRadius = 4.f * s});
                drawTextFit(smallFont, "3+ retries in a row rarely carry over tomorrow", xL + 5.f * s,
                            nudgeY + nudgeH * 0.76f, innerW - 10.f * s, rgb(0xfed7aa), 0.72f, false);
            }
        }
    } else if(this->activeRightTab == RightTab::AI_MAP && smallFont) {
        const f32 cardPad = 10.f * s;
        drawCardFrame(this->aiCardRect, COL_CARD_BG, COL_BORDER, 8.f * s);
        const f32 xL = this->aiCardRect.getX() + cardPad;
        const f32 xR = this->aiCardRect.getMaxX() - cardPad;
        const f32 innerW = this->aiCardRect.getWidth() - cardPad * 2.f;

        drawTextFit(smallFont, "AI MAP", xL, this->aiCardRect.getY() + 19.f * s, innerW * 0.4f, COL_MUTED, 0.80f,
                    false);
        drawTextRightFit(smallFont, "Mapperatorinator v32", xR, this->aiCardRect.getY() + 19.f * s, innerW * 0.6f,
                         COL_MUTED, 0.78f, false);

        // Star rating box
        drawCardFrame(this->aiStarsBoxRect, COL_SUBBOX_BG, COL_BTN_BORDER, 6.f * s);
        drawTextFit(smallFont, "Star Rating", this->aiStarsBoxRect.getX() + 8.f * s,
                    this->aiStarsBoxRect.getY() + 18.f * s, innerW * 0.55f, COL_TEXT, 0.82f, false);
        drawTextRightFit(smallFont, fmt::format("{:.1f}*", this->aiStars), this->aiStarsBoxRect.getMaxX() - 8.f * s,
                         this->aiStarsBoxRect.getY() + 18.f * s, innerW * 0.35f, COL_CYAN, 0.86f, false);

        // Style label
        drawTextFit(smallFont, "STYLE", this->aiStyleLabelRect.getX(), this->aiStyleLabelRect.getY() + 13.f * s,
                    innerW, COL_MUTED, 0.78f, false);

        // 3 mini slider boxes
        auto drawMiniBox = [&](const McRect &box, std::string_view lbl, f32 val) {
            drawCardFrame(box, COL_SUBBOX_BG, COL_BTN_BORDER, 6.f * s);
            drawTextFit(smallFont, lbl, box.getX() + 7.f * s, box.getY() + 17.f * s, box.getWidth() * 0.45f,
                        COL_TEXT, 0.80f, false);
            drawTextRightFit(smallFont, fmt::format("{:.1f}", val), box.getMaxX() - 7.f * s, box.getY() + 17.f * s,
                             box.getWidth() * 0.45f, COL_TEXT, 0.82f, false);
        };
        drawMiniBox(this->aiArBoxRect, "AR", this->aiAR);
        drawMiniBox(this->aiCsBoxRect, "CS", this->aiCS);
        drawMiniBox(this->aiOdBoxRect, "OD", this->aiOD);

        // Progress bar + status
        if(this->aiHasStatus) {
            const Color msgCol = (this->aiStatusState == "error")
                                     ? COL_RED
                                     : (this->aiStatusState == "done" ? COL_GREEN : COL_CYAN);
            const f32 py = this->aiProgressRect.getY();
            drawTextFit(smallFont, this->aiStatusMessage, this->aiProgressRect.getX(), py + 13.f * s,
                        this->aiProgressRect.getWidth() * 0.82f, msgCol, 0.80f, false);
            const int pct = (int)std::lround(Mc::clamp(this->aiStatusProgress, 0.f, 1.f) * 100.f);
            drawTextRightFit(smallFont, fmt::format("{}%", pct), this->aiProgressRect.getMaxX(), py + 13.f * s,
                             this->aiProgressRect.getWidth() * 0.18f, COL_TEXT, 0.80f, false);

            const f32 barY = py + 20.f * s;
            const f32 barH = 5.f * s;
            g->setColor(COL_SUBBOX_BG);
            g->fillRectf(Graphics::FillRectOptions{.x = this->aiProgressRect.getX(),
                                                   .y = barY,
                                                   .width = this->aiProgressRect.getWidth(),
                                                   .height = barH,
                                                   .cornerRadius = barH * 0.5f});
            const f32 fillW = this->aiProgressRect.getWidth() * Mc::clamp(this->aiStatusProgress, 0.f, 1.f);
            if(fillW > 0.5f) {
                g->setColor(msgCol);
                g->fillRectf(Graphics::FillRectOptions{
                    .x = this->aiProgressRect.getX(), .y = barY, .width = fillW, .height = barH, .cornerRadius = barH * 0.5f});
            }
        }
    }

    UIScreen::draw();
}

std::optional<f32> StudioScreen::findAnalogTapDepth(i32 tapTimeMS, i32 finger) const {
    if(!this->analogData.valid || this->analogData.taps.empty()) return std::nullopt;

    constexpr i32 WINDOW_MS = 65;
    auto it = std::lower_bound(this->analogData.taps.begin(), this->analogData.taps.end(), tapTimeMS - WINDOW_MS,
                               [](const AnalogTapRecord &t, i32 val) { return t.timeMS < val; });
    const AnalogTapRecord *best = nullptr;
    i32 bestDiff = WINDOW_MS + 1;
    for(; it != this->analogData.taps.end(); ++it) {
        if(it->timeMS > tapTimeMS + WINDOW_MS) break;
        if(finger != 0 && it->finger != finger) continue;
        const i32 diff = std::abs(it->timeMS - tapTimeMS);
        if(diff < bestDiff) {
            bestDiff = diff;
            best = &(*it);
        }
    }
    if(best == nullptr) return std::nullopt;
    return best->peakMm;
}
