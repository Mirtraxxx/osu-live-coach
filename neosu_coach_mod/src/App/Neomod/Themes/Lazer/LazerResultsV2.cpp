// Ported from ppy/osu (Copyright (c) ppy Pty Ltd, MIT licence): osu.Game/Screens/RankingV2, and
// osu.Game.Rulesets.Osu/Statistics/AccuracyHeatmap.cs. Sizes and positions are in osu!lazer units.
#include "Themes/Lazer/LazerResultsV2.h"

#include "Themes/Lazer/LazerPainter.h"
#include "Themes/Lazer/LazerSongSelectStyle.h"
#include "Themes/Lazer/LazerToolbar.h"
#include "Themes/Lazer/OsuColour.h"
#include "Themes/Lazer/OverlayColourProvider.h"
#include "Themes/Lazer/UI/LazerEasing.h"

#include "BackgroundImageHandler.h"
#include "DatabaseBeatmap.h"
#include "Engine.h"
#include "Environment.h"
#include "Font.h"
#include "GameplayJudge.h"
#include "HitObjects.h"
#include "Graphics.h"
#include "Image.h"
#include "Osu.h"
#include "OsuConVars.h"
#include "Paths.h"
#include "RenderTarget.h"
#include "ResourceManager.h"
#include "SString.h"
#include "UIAvatar.h"
#include "score.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>

namespace LazerResultsV2 {

namespace {

using Lazer::UI::applyLazerEasing;
using Lazer::UI::LazerEasing;
using namespace Lazer::Draw;

constexpr f32 SHEAR = -.2f;  // the bottom is moved by this much of the height
constexpr f32 CORNER = 7.f;
constexpr f32 FOOTER = 50.f;

// main screen
constexpr f32 SCORE_PANEL_RIGHT = 685.9f;  // of its top edge
constexpr f32 RANK_SIZE = 540.f;
constexpr f32 RING_DIAMETER = 460.f;

// statistics
constexpr f32 PAGE_PADDING = 30.f;
constexpr f32 LEFT_COLUMN = 300.f;
constexpr f32 GAP = 10.f;
constexpr f32 PANEL_HEIGHT = 254.7f;
constexpr f32 LOCAL_ROW_HEIGHT = 56.f;
constexpr f32 LOCAL_ROW_GAP = 6.f;

constexpr std::array<Color, 4> HIT_COLOURS{rgb(0x66ccff), rgb(0x88b300), rgb(0xffcc22), rgb(0xed1121)};
constexpr std::array<std::string_view, 4> HIT_NAMES{"GREAT", "OK", "MEH", "MISS"};

const Lazer::OverlayColourProvider &colours() {
    static const Lazer::OverlayColourProvider provider{Lazer::OverlayColourScheme::Blue};
    return provider;
}

struct GradientStop {
    f32 at;
    Color color;
};

template <size_t N>
[[nodiscard]] Color sample(const std::array<GradientStop, N> &stops, f32 at) {
    if(at <= stops.front().at) return stops.front().color;
    for(size_t i = 1; i < N; ++i) {
        if(at < stops[i].at) {
            return mix(stops[i - 1].color, stops[i].color, (at - stops[i - 1].at) / (stops[i].at - stops[i - 1].at));
        }
    }
    return stops.back().color;
}

[[nodiscard]] Color starColour(f32 stars) {
    static constexpr std::array<GradientStop, 12> SPECTRUM{{
        {.1f, rgb(0x4290fb)},
        {1.25f, rgb(0x4fc0ff)},
        {2.f, rgb(0x4fffd5)},
        {2.5f, rgb(0x7cff4f)},
        {3.3f, rgb(0xf6f05c)},
        {4.2f, rgb(0xff8068)},
        {4.9f, rgb(0xff4e6f)},
        {5.8f, rgb(0xc645b8)},
        {6.7f, rgb(0x6563de)},
        {7.7f, rgb(0x18158e)},
        {9.f, rgb(0x000000)},
        {10.f, rgb(0x000000)},
    }};
    return stars < .1f ? rgb(0xaaaaaa) : sample(SPECTRUM, stars);
}

[[nodiscard]] Color starTextColour(f32 stars) {
    static constexpr std::array<GradientStop, 5> SPECTRUM{{
        {9.f, rgb(0xf6f05c)},
        {9.9f, rgb(0xff8068)},
        {10.6f, rgb(0xff4e6f)},
        {11.5f, rgb(0xc645b8)},
        {12.4f, rgb(0x6563de)},
    }};
    if(stars < 6.5f) return rgba(0x000000, .75f);
    return stars < 9.f ? ORANGE1 : sample(SPECTRUM, stars);
}

[[nodiscard]] Color difficultyColour(f32 stars) { return stars < 6.5f ? starColour(stars) : starTextColour(stars); }

[[nodiscard]] Color rankGlowColour(ScoreGrade grade) {
    switch(grade) {
        case ScoreGrade::XH: return rgb(0xb6b6b6);
        case ScoreGrade::X: return rgb(0xffac12);
        case ScoreGrade::SH: return rgb(0x848484);
        case ScoreGrade::S: return rgb(0xff7930);
        case ScoreGrade::A: return rgb(0x66d80c);
        case ScoreGrade::B: return rgb(0x0367ee);
        case ScoreGrade::C: return rgb(0xc017df);
        case ScoreGrade::D: return rgb(0xdd0011);
        default: return rgb(0x3f3f3f);
    }
}

[[nodiscard]] const Image *rankImage(ScoreGrade grade) {
    static constexpr std::array<std::string_view, 8> NAMES{"ranking-XH", "ranking-SH", "ranking-X", "ranking-S",
                                                           "ranking-A",  "ranking-B",  "ranking-C", "ranking-D"};
    const size_t index = std::min(static_cast<size_t>(grade), NAMES.size() - 1);
    return icon(NAMES[index]);
}

[[nodiscard]] McFont *displayFont() {
    // no such light font comes with the client: it's used when the player has it
    static McFont *font = [] {
        for(const char *name : {"Torus-Light", "Torus-Regular"}) {
            if(Environment::fileExists(Mc::Paths::fonts() + "/" + name + ".otf")) {
                return resourceManager->loadFont(name, "FONT_LAZER_RESULTS_DISPLAY", 92, true, 96);
            }
        }
        return resourceManager->loadFont("SourceSansPro-Regular", "FONT_LAZER_RESULTS_DISPLAY", 92, true, 96);
    }();
    return font->isReady() ? font : osu->getLazerFont();
}

const Fill PERFECT_GRADIENT{rgb(0x00ffaa), rgb(0xff9ad7)};

constexpr std::array<Color, 4> PERFECT_CORNERS{rgb(0x00ffaa), rgb(0x7cf6ff), rgb(0x7cf6ff), rgb(0xff9ad7)};

[[nodiscard]] std::string upper(std::string text) {
    std::ranges::transform(text, text.begin(), [](char c) { return c >= 'a' && c <= 'z' ? (char)(c - 32) : c; });
    return text;
}

}  // namespace

// the shared painter, with the pieces only this screen draws
struct View::Painter : Lazer::Draw::Painter {
    [[nodiscard]] Painter moved(f32 x, f32 y, f32 opacity = 1.f) const {
        return {Lazer::Draw::Painter::moved(x, y, opacity)};
    }

    // returns the width
    f32 starPill(f32 x, f32 cy, f32 stars, f32 scale) const {
        auto *font = osu->getLazerFontBold();
        const std::string value = fmt::format("{:.2f}", std::floor(stars * 100.f + .001f) / 100.f);
        const f32 size = 14.4f * scale;
        const f32 textW = std::max(25.f * scale, this->textWidth(font, value, size));
        const f32 h = 18.6f * scale, w = textW + 26.f * scale;
        const Color text = starTextColour(stars);
        this->box(x, cy - h * .5f, w, h, h * .5f, starColour(stars));
        const vec2 star = this->at(x + 12.f * scale, cy + .3f * scale);
        Mesh mesh;
        const auto corner = [&](int i) {
            const f32 angle = (f32)i * PI_F / 5.f, radius = (i % 2 == 0 ? 4.6f : 2.2f) * scale * this->unit;
            return star + vec2{std::sin(angle), -std::cos(angle)} * radius;
        };
        const Color tone = this->tone(text);
        for(int i = 0; i < 10; ++i) {
            mesh.triangle(star, corner(i), corner(i + 1), tone);
            mesh.line(corner(i), corner(i + 1), .5f * scale * this->unit, tone, tone);
        }
        mesh.draw();
        this->text(font, value, x + 18.5f * scale + textW * .5f, cy + size * .28f, size, text, Align::CENTER, 0.f, false);
        return w;
    }

    void difficulty(const Data &data, f32 x, f32 baseline, f32 nameSize, f32 mappedBySize, f32 right) const {
        const Color colour = difficultyColour(data.stars);
        auto *semi = osu->getLazerFontSemi();
        x += this->text(semi, data.difficulty, x, baseline, nameSize, colour, Align::LEFT, (right - x) * .6f);
        x += this->text(osu->getLazerFont(), " mapped by ", x, baseline, mappedBySize, colour);
        if(right > x) this->text(semi, data.creator, x, baseline, mappedBySize, colour, Align::LEFT, right - x);
    }

    void rank(ScoreGrade grade, f32 cx, f32 cy, f32 w, f32 h, f32 scale, Color color) const {
        this->image(rankImage(grade), cx, cy, w * scale, h * scale, color);
    }

    // a titled dark panel of the statistics
    void panel(std::string_view title, f32 x, f32 y, f32 w, f32 h) const {
        this->box(x, y, w, h, 5.f, rgba(0x000000, .6f));
        const f32 titleWidth =
            this->text(osu->getLazerFontBold(), title, x + 10.f, y + 23.f, 16.f, Colors::WHITE);
        this->box(x + 10.f, y + 29.4f, titleWidth, 2.f, 0.f, colours().Colour1());
    }

    f32 statistic(std::string_view caption, std::string_view value, f32 x, f32 y, f32 maxWidth) const {
        this->text(osu->getLazerFontBold(), caption, x, y + 13.4f, 16.f, colours().Content2(), Align::LEFT, maxWidth);
        return this->text(osu->getLazerFont(), value, x, y + 34.8f, 24.f, TEXT_GRADIENT, Align::LEFT, maxWidth);
    }
};

ReplayStats collectReplayStats(const FinishedScore &score, const DatabaseBeatmap *map) {
    ReplayStats stats;
    if(map == nullptr || score.replay.size() < 2) return stats;

    struct Listener final : public GameplayJudge::Listener {
        void onHitResult(i32 object, LiveHitResult hit, i32 delta, bool timed) override {
            const auto &objects = this->judge->getHitObjects();
            if(!timed || object < 0 || (size_t)object >= objects.size() || this->judged[object]) return;
            u8 kind = 3;
            if(hit == LiveHitResult::HIT_300) {
                kind = 0;
            } else if(hit == LiveHitResult::HIT_100) {
                kind = 1;
            } else if(hit == LiveHitResult::HIT_50) {
                kind = 2;
            } else if(hit != LiveHitResult::HIT_MISS) {
                return;
            }
            this->judged[object] = true;
            if(kind < 3) this->stats->errors.push_back({(f32)delta / this->speed, kind});
            if(object == 0 || objects[object].isSpinner()) return;

            // AccuracyHeatmap.FindRelativeHitPosition()
            const vec2 from =
                this->judge->osuCoords2Pixels(objects.rawPosAt(object - 1, objects.endTimes[object - 1]));
            const vec2 to = this->judge->osuCoords2Pixels(objects.positions[object]);
            const vec2 cursor = this->judge->getCursorPos();
            const f32 cursorAngle = std::atan2(to.y - cursor.y, cursor.x - to.x);
            const f32 fromAngle = std::atan2(to.y - from.y, from.x - to.x);
            const f32 distance = std::hypot(cursor.x - to.x, cursor.y - to.y) /
                                 std::max(1.f, this->judge->fHitcircleDiameter * .5f);
            const f32 angle = fromAngle - cursorAngle - PI_F / 4.f;
            this->stats->aim.push_back(vec2{std::cos(angle), std::sin(angle)} * -distance);
        }

        ReplayStats *stats{nullptr};
        GameplayJudge *judge{nullptr};
        std::vector<b8> judged;
        f32 speed{1.f};
    };

    LiveScore liveScore{true};
    liveScore.mods = score.mods;
    Listener listener;
    GameplayJudge judge{const_cast<DatabaseBeatmap *>(map), liveScore, nullptr, &listener};
    if(judge.load() || judge.getHitObjects().empty()) return stats;
    judge.replay = score.replay;

    listener.stats = &stats;
    listener.judge = &judge;
    listener.judged.resize(judge.getHitObjects().size());
    listener.speed = Replay::Mods::is_playable_speed(score.mods.speed) ? score.mods.speed : 1.f;

    stats.maxCombo = judge.iMaxPossibleCombo;
    for(const auto type : judge.getHitObjects().types) ++stats.objects[static_cast<size_t>(type)];

    constexpr int SAMPLES = 300;
    const f64 start = judge.getHitObjects().clickTimes.front();
    const f64 end = judge.getHitObjects().endTimes.back();
    stats.health.reserve(SAMPLES + 1);
    for(int i = 0; i <= SAMPLES; ++i) {
        const f64 progress = (f64)i / SAMPLES;
        judge.simulate_to((i32)std::lround(start + (end - start) * progress));
        stats.health.emplace_back((f32)progress, (f32)std::clamp(judge.getHealth(), 0.0, 1.0));
    }
    judge.simulate_to(std::numeric_limits<i32>::max());
    return stats;
}

void sortMods(std::vector<std::string> &mods) {
    std::ranges::stable_sort(mods, {}, [](const std::string &name) {
        const ModLook *look = modLook(name);
        return look ? look - modLook("EZ") : std::numeric_limits<std::ptrdiff_t>::max();
    });
}

View::View() = default;
View::~View() {
    if(this->mainCache != nullptr) {
        if(resourceManager != nullptr) resourceManager->destroyResource(this->mainCache);
        this->mainCache = nullptr;
    }
}

void View::loadAvatar() {
    this->avatar.reset();
    if(this->data.playerId > 0) {
        this->avatar = std::make_unique<UIAvatar>(nullptr, this->data.playerId, 0.f, 0.f, 64.f, 64.f);
    }
}

const Image *View::getAvatar() const {
    if(this->avatar) {
        if(const Image *image = this->avatar->image(); image != nullptr && image->isReady()) return image;
    }
    return icon("avatar-guest");
}

void View::setPage(Page newPage, bool instant) {
    if(newPage != Page::MAIN) this->lastPage = newPage;
    this->page = newPage;
    this->scrollTarget = newPage == Page::MAIN ? 0.f : this->pageHeight;
    if(instant) this->scroll = this->scrollTarget;
}

void View::scrollBy(f32 amount) {
    const f64 now = engine->getTime();
    const bool sameGesture = now - this->lastScrollInput < .2;
    this->lastScrollInput = now;

    if(this->page == Page::MAIN) {
        if(amount > 0.f && !sameGesture) this->setPage(this->lastPage);
        return;
    }
    if(amount < 0.f && this->scrollTarget <= this->pageHeight + .5f) {
        // one flick through a page doesn't leave it as well
        if(!sameGesture) this->setPage(Page::MAIN);
        return;
    }
    const f32 end = this->pageHeight + std::max(0.f, this->contentHeight - (this->height - FOOTER));
    this->scrollTarget = std::clamp(this->scrollTarget + amount, this->pageHeight, end);
}

void View::updateGeometry() {
    const f32 screenW = std::max(1.f, (f32)osu->getVirtScreenWidth());
    const f32 screenH = std::max(1.f, (f32)osu->getVirtScreenHeight());
    this->unit = std::max(.2f, std::min(screenW / 1240.f, screenH / 768.f));
    this->width = screenW / this->unit;
    this->height = screenH / this->unit;
    this->top = LazerToolbar::HEIGHT / this->unit;

    const f32 previous = this->pageHeight;
    this->pageHeight = this->height;
    if(this->page != Page::MAIN && previous != this->pageHeight) {
        this->scroll += this->pageHeight - previous;
        this->scrollTarget += this->pageHeight - previous;
    }
}

void View::update() {
    this->updateGeometry();

    const f32 distance = this->scrollTarget - this->scroll;
    this->scroll = std::abs(distance) < .3f
                       ? this->scrollTarget
                       : this->scroll + distance * (1.f - std::exp(-(f32)engine->getFrameTime() * 13.f));
}

namespace {
// how much of the ring is filled: a rank lost to misses doesn't reach into the segment of the rank above
[[nodiscard]] f32 ringProgress(const Data &data) {
    if(data.grade == ScoreGrade::X || data.grade == ScoreGrade::XH) return 1.f;
    f32 limit = .99f;
    if(data.grade == ScoreGrade::A) limit = .95f;
    if(data.grade == ScoreGrade::B) limit = .9f;
    if(data.grade == ScoreGrade::C) limit = .8f;
    if(data.grade == ScoreGrade::D) limit = .7f;
    return std::min(data.accuracy, limit);
}
}  // namespace

namespace {
void hashMix(u64 &h, u64 v) {
    h ^= v;
    h *= 1099511628211ULL;
}
void hashStr(u64 &h, std::string_view s) {
    hashMix(h, s.size());
    for(unsigned char ch : s) hashMix(h, ch);
}
void hashF32(u64 &h, f32 v) {
    u32 bits = 0;
    std::memcpy(&bits, &v, sizeof(bits));
    hashMix(h, bits);
}
void hashF64(u64 &h, f64 v) {
    u64 bits = 0;
    std::memcpy(&bits, &v, sizeof(bits));
    hashMix(h, bits);
}
[[nodiscard]] u64 computeMainKey(const Data &d, f32 screenW, f32 screenH, f32 unit, f32 top, bool compactRank,
                                 const Image *background, const Image *avatar, Page page,
                                 const View::FooterStates *footer) {
    u64 h = 14695981039346656037ULL;
    hashF32(h, screenW);
    hashF32(h, screenH);
    hashF32(h, unit);
    hashF32(h, top);
    hashMix(h, compactRank ? 1ULL : 0ULL);
    hashMix(h, static_cast<u64>(page));
    hashMix(h, reinterpret_cast<uintptr_t>(background));
    hashMix(h, (background && background->isReady()) ? 1ULL : 0ULL);
    hashMix(h, reinterpret_cast<uintptr_t>(avatar));
    hashMix(h, (avatar && avatar->isReady()) ? 1ULL : 0ULL);
    const McFont *df = displayFont();
    hashMix(h, reinterpret_cast<uintptr_t>(df));
    hashMix(h, (df && df->isReady()) ? 1ULL : 0ULL);
    hashStr(h, d.title);
    hashStr(h, d.artist);
    hashStr(h, d.difficulty);
    hashStr(h, d.creator);
    hashF32(h, d.stars);
    hashStr(h, d.player);
    hashStr(h, d.date);
    hashStr(h, d.position);
    hashMix(h, d.score);
    hashF32(h, d.accuracy);
    hashMix(h, static_cast<u64>(d.combo));
    hashMix(h, static_cast<u64>(d.maxCombo));
    for(i32 hit : d.hits) hashMix(h, static_cast<u64>(hit));
    hashMix(h, static_cast<u64>(d.grade));
    hashMix(h, d.personalBest ? 1ULL : 0ULL);
    hashMix(h, d.mods.size());
    for(const std::string &mod : d.mods) hashStr(h, mod);
    hashF64(h, d.pp);
    hashF64(h, d.perfectPP);
    hashMix(h, footer != nullptr ? 1ULL : 0ULL);
    if(footer != nullptr) {
        for(const auto &btn : *footer) {
            hashMix(h, (btn.visible ? 1ULL : 0ULL) | (btn.enabled ? 2ULL : 0ULL) | (btn.hovered ? 4ULL : 0ULL));
            if(btn.visible) {
                hashF32(h, btn.rect.getX());
                hashF32(h, btn.rect.getY());
                hashF32(h, btn.rect.getWidth());
                hashF32(h, btn.rect.getHeight());
            }
        }
    }
    return h;
}
}  // namespace

bool View::draw(const DatabaseBeatmap *map, const FooterStates *footer) {
    this->updateGeometry();
    const f32 screenW = osu->getVirtScreenWidth(), screenH = osu->getVirtScreenHeight();

    const Image *background =
        cv::draw_rankingscreen_background_image.getBool() && map != nullptr
            ? osu->getBackgroundImageHandler()->getLoadBackgroundImage(map)
            : nullptr;
    if(background != nullptr && !background->isReady()) {
        background = nullptr;
    }

    const auto drawBackground = [&] {
        g->setColor(colours().Background6());
        g->fillRectf(0.f, 0.f, screenW, screenH);
        if(background != nullptr) {
            const f32 scale = Osu::getImageScaleToFillResolution(background, osu->getVirtScreenSize());
            g->setColor(Colors::WHITE);
            g->pushTransform();
            g->scale(scale, scale);
            g->translate(screenW * .5f, screenH * .5f);
            g->drawImage(background);
            g->popTransform();
        }
    };

    // Fast path: when stationary on the main page at native resolution, cache the entire static
    // background + main panel + rank ring (+ footer when singleplayer) into an opaque RenderTarget.
    const vec2 res = g->getResolution();
    if(this->scroll <= 0.5f && screenW > 0.f && screenH > 0.f && std::abs(screenW - res.x) < 1.f &&
       std::abs(screenH - res.y) < 1.f) {
        const Image *avatarImg = this->getAvatar();
        const u64 key = computeMainKey(this->data, screenW, screenH, this->unit, this->top, this->compactRank,
                                       background, avatarImg, this->page, footer);
        const int rtW = static_cast<int>(screenW);
        const int rtH = static_cast<int>(screenH);
        if(!this->mainCache) {
            this->mainCache = resourceManager->createRenderTarget(0, 0, rtW, rtH);
            this->mainCacheValid = false;
        } else if(static_cast<int>(this->mainCache->getWidth()) != rtW ||
                  static_cast<int>(this->mainCache->getHeight()) != rtH) {
            this->mainCache->rebuild(0, 0, rtW, rtH);
            this->mainCacheValid = false;
        }
        if(this->mainCache && this->mainCache->isReady()) {
            if(!this->mainCacheValid || key != this->mainCacheKey) {
                this->mainCache->enable(true);
                drawBackground();
                Painter p{{.unit = this->unit, .origin = {0.f, 0.f}, .alpha = 1.f}};
                this->drawMain(p);
                if(footer != nullptr) this->drawFooter(*footer);
                this->mainCache->disable();
                this->mainCacheKey = key;
                this->mainCacheValid = true;
            }
            g->setBlending(false);
            this->mainCache->draw(0, 0);
            g->setBlending(true);
            return footer != nullptr;
        }
    }

    drawBackground();

    const f32 extended = std::clamp(this->scroll / std::max(1.f, this->pageHeight), 0.f, 1.f);
    if(extended > 0.f) {
        g->setColor(rgba(0x000000, .6f * extended));
        g->fillRectf(0.f, 0.f, screenW, screenH);
    }

    Painter p{{.unit = this->unit, .origin = {0.f, 0.f}, .alpha = 1.f}};
    if(this->scroll < this->pageHeight - 1.f) this->drawMain(p.moved(0.f, -this->scroll));
    if(this->scroll > 1.f) {
        const Painter pageP = p.moved(0.f, this->pageHeight - this->scroll);
        if(this->lastPage == Page::RANKING) {
            this->drawLocalScores(pageP, background);
        } else {
            this->drawStatistics(pageP, background);
        }
    }
    return false;
}

void View::drawMain(const Painter &screen) const {
    auto *body = osu->getLazerFont(), *semi = osu->getLazerFontSemi(), *bold = osu->getLazerFontBold();
    const Data &d = this->data;
    const auto &c = colours();

    // the toolbar covers the empty top of the map panel, unless the window is small
    const f32 down = std::max(0.f, this->top - 38.f);
    const Painter lowered = screen.moved(0.f, down);

    {  // map
        const Painter &p = lowered;
        p.shadow(-47.f, -7.f, 600.f, 150.f, CORNER, SHEAR);
        p.box(-47.f, -7.f, 600.f, 150.f, CORNER, faded(c.Background3(), .9f), SHEAR);
        p.box(-69.f, 103.f, 600.f, 40.f, CORNER, c.Background5(), SHEAR);
        p.text(body, d.title, 7.5f, 64.9f, 36.f, Colors::WHITE, Align::LEFT, 505.f);
        p.text(semi, d.artist, 7.5f, 89.6f, 24.f, Colors::WHITE, Align::LEFT, 500.f);
        const Color difficulty = difficultyColour(d.stars);
        p.image(icon("RulesetOsu"), 19.8f, 123.f, 24.f, 24.f, difficulty);
        const f32 pill = d.stars > 0.f ? p.starPill(37.6f, 123.f, d.stars, 1.2f) : 0.f;
        p.difficulty(d, 37.6f + pill + 7.f, 129.5f, 22.f, 18.f, 510.f);
    }

    {  // player
        const Painter &p = lowered;
        p.shadow(-79.2f, 154.f, 600.f, 60.f, CORNER, SHEAR);
        p.box(-79.2f, 154.f, 600.f, 60.f, CORNER, c.Background4(), SHEAR);
        p.fade(140.f, 154.f, 380.8f, 60.f, CORNER, rgba(0x222729, .45f), SHEAR, true);
        if(!d.position.empty()) p.text(semi, d.position, 96.f, 190.2f, 22.f, Colors::WHITE, Align::RIGHT, 84.f);
        p.box(111.5f, 154.f, 60.f, 60.f, CORNER, Colors::WHITE, SHEAR, this->getAvatar());
        p.text(semi, d.player, 177.f, 181.5f, 24.f, Colors::WHITE, Align::LEFT, 325.f);
        p.text(body, "Achieved on " + d.date, 177.f, 202.6f, 20.f, c.Content2(), Align::LEFT, 325.f);
    }

    const bool fullCombo = d.maxCombo > 0 && d.combo >= d.maxCombo && d.hits[3] == 0;
    {  // total score
        const Painter &p = lowered;
        p.shadow(-80.f, 226.f, SCORE_PANEL_RIGHT + 80.f, 115.f, CORNER, SHEAR);
        p.box(-80.f, 226.f, SCORE_PANEL_RIGHT + 80.f, 115.f, CORNER, faded(c.Background5(), .98f), SHEAR);

        const size_t digits = std::to_string(d.score).size();
        const f32 size = 120.f * 7.f / (f32)std::max<size_t>(7, digits);
        const f32 baseline = 283.4f + size * .28f;

        // digits of one width
        auto *font = displayFont();
        const f32 digitWidth = p.textWidth(font, "0", size);
        const f32 commaWidth = digitWidth * .3f;
        const std::string text = SString::thousands(d.score);
        f32 total = 0.f;
        for(const char ch : text) total += ch >= '0' && ch <= '9' ? digitWidth : commaWidth;
        f32 x = 559.4f - total;
        for(const char &ch : text) {
            const bool digit = ch >= '0' && ch <= '9';
            const f32 advance = digit ? digitWidth : commaWidth;
            p.text(font, std::string_view{&ch, 1}, x + advance * .5f, baseline, size, TEXT_GRADIENT, Align::CENTER);
            x += advance;
        }

        if(fullCombo) {
            for(const char *name : {"perfect-star", "perfect-sparkle", "perfect-text"}) {
                p.badge(icon(name), 611.9f, 283.5f, 75.f, PERFECT_CORNERS);
            }
        }
        if(d.personalBest) {
            constexpr std::string_view label = "PERSONAL BEST";
            const f32 textW = p.textWidth(bold, label, 16.f);
            const f32 w = textW + 28.f, h = 23.f;
            const Painter badge = p.moved(638.f - w * .5f + h * .1f, 226.f - h * .5f);
            badge.shadow(0.f, 0.f, w, h, CORNER, SHEAR);
            badge.box(0.f, 0.f, w, h, CORNER, rgb(0xffb800), SHEAR);
            badge.fade(0.f, 0.f, w, h, CORNER, rgb(0xffe7a8), SHEAR, false, false);
            badge.text(bold, label, w * .5f - h * .1f, h * .5f + 4.5f, 16.f, c.Background5(),
                       Align::CENTER, 0.f, false);
        }
    }

    {  // statistics
        const auto cell = [&](f32 x, f32 y, f32 w, f32 size, std::string_view caption, std::string_view value,
                              std::string_view max, const Color *accent, bool perfect, f32 opacity) {
            const f32 h = size * 2.f - 2.f;
            const Painter p = lowered.moved(x, y, opacity);
            p.shadow(0.f, 0.f, w, h, CORNER, SHEAR);
            Fill captionFill = c.Content1(), valueFill = TEXT_GRADIENT;
            if(perfect) {
                p.box(0.f, 0.f, w, h, CORNER, rgb(0x7cf6ff), SHEAR);
                p.fade(0.f, 0.f, w, h, CORNER, rgb(0x00ffaa), SHEAR, true, false);
                p.fade(0.f, 0.f, w, h, CORNER, rgb(0xff9ad7), SHEAR, true);
                p.box(1.6f, 2.f, w - 4.1f, h - 4.f, 5.f, mix(c.Background5(), rgb(0x7cf6ff), .05f), SHEAR);
                captionFill = valueFill = PERFECT_GRADIENT;
            } else if(accent != nullptr) {
                p.bordered(0.f, 0.f, w, h, CORNER, mix(c.Background5(), *accent, .05f), *accent, 2.f, SHEAR);
                captionFill = valueFill = *accent;
            } else {
                p.box(0.f, 0.f, w, h, CORNER, c.Background5(), SHEAR);
            }
            p.text(bold, caption, 5.5f, 4.4f + (size - 12.f) * .84f, size - 12.f, captionFill, Align::LEFT, w - 18.f);
            const f32 baseline = size - 10.f + size * .84f;
            const f32 valueW = p.text(body, value, 5.5f, baseline, size, valueFill);
            if(!max.empty()) p.text(body, "/ " + std::string(max), 10.5f + valueW, baseline, 20.f, valueFill);
        };

        cell(68.f, 354.f, 182.2f, 36.f, "ACCURACY", fmt::format("{:.2f}%", d.accuracy * 100.f), {}, nullptr,
             d.accuracy >= 1.f, 1.f);
        cell(255.2f, 354.f, 182.2f, 36.f, "MAX COMBO", SString::thousands(d.combo),
             d.maxCombo > 0 ? SString::thousands(d.maxCombo) + "x" : std::string{}, nullptr, fullCombo, 1.f);
        const bool knowsPP = d.pp >= 0.0, knowsMax = knowsPP && d.perfectPP >= 0.0;
        const std::string ppText = knowsPP ? SString::thousands((u64)std::llround(d.pp)) : std::string{"-"};
        cell(442.4f, 354.f, 182.2f, 36.f, "PERFORMANCE", knowsPP && !knowsMax ? ppText + "pp" : ppText,
             knowsMax ? SString::thousands((u64)std::llround(d.perfectPP)) + "pp" : std::string{}, nullptr, false,
             knowsPP ? 1.f : .5f);
        for(size_t i = 0; i < d.hits.size(); ++i) {
            cell(53.f + 140.4f * (f32)i, 429.f, 135.4f, 32.f, HIT_NAMES[i], SString::thousands(d.hits[i]), {},
                 &HIT_COLOURS[i], false, 1.f);
        }

        if(!d.mods.empty()) {
            const Painter p = lowered.moved(36.f, 516.f);
            const f32 step = 42.7f, iconW = 37.2f;
            const f32 content = std::max(42.f, step * (f32)(d.mods.size() - 1) + iconW);
            p.shadow(0.f, 0.f, content + 26.4f, 62.f, CORNER, SHEAR);
            p.box(0.f, 0.f, content + 26.4f, 62.f, CORNER, c.Background5(), SHEAR);
            p.text(bold, "MODS", 7.f, 18.f, 16.f, Colors::WHITE);
            for(size_t i = 0; i < d.mods.size(); ++i) {
                p.mod(d.mods[i], 7.f + step * (f32)i + iconW * .5f, 39.6f, iconW);
            }
        }
    }

    this->drawRank(screen);
}

void View::drawRank(const Painter &screen) const {
    const Data &d = this->data;
    const f32 scale = this->compactRank ? .42f : 1.f;
    const f32 size = RANK_SIZE * scale;
    const f32 centerY = this->compactRank ? this->top + 12.f + size * .5f : this->height * .5f - 25.f;
    const f32 left = this->width - size;
    const Painter p = screen.moved(left, centerY - size * .5f);
    const Color glow = rankGlowColour(d.grade);

    const f32 panelX = size * .1f, panelW = size * 1.2f, radius = 28.f * scale;
    p.shadow(panelX, 0.f, panelW, size, radius, SHEAR);
    p.box(panelX, 0.f, panelW, size, radius, faded(colours().Background5(), .96f), SHEAR);

    g->setBlendMode(DrawBlendMode::ADDITIVE);
    p.fade(panelX, 0.f, panelW, size, radius, faded(glow, .4f), SHEAR, true);
    g->setBlendMode(DrawBlendMode::ALPHA);

    // GradedCirclesV2: every rank has its part, with round ends over the next one's start
    const f32 progress = ringProgress(d);
    const vec2 center = p.at(size * .5f, size * .5f);
    const f32 outer = RING_DIAMETER * .5f * scale * this->unit, thickness = outer * .1f;
    struct Part {
        f32 from, to;
        Color colour;
    };
    static constexpr std::array<Part, 7> PARTS{{
        {0.f, .35f, rgb(0xff5a5a)},
        {.99f, 1.f, rgb(0xde31ae)},
        {.95f, .99f, rgb(0x02b5c3)},
        {.9f, .95f, rgb(0x88da20)},
        {.8f, .9f, rgb(0xe3b130)},
        {.7f, .8f, rgb(0xff8e5d)},
        {.35f, .7f, rgb(0xff5a5a)},
    }};
    for(const Part &part : PARTS) {
        if(progress <= part.from) continue;
        Mesh mesh;
        const f32 from = part.from * 2.f * PI_F, to = std::min(progress, part.to) * 2.f * PI_F;
        const Color colour = p.tone(part.colour);
        mesh.arc(center, outer - thickness, outer, from, to, colour, std::max(2, (int)((to - from) * 24.f)));
        for(const bool end : {false, true}) {
            // the half behind an end is covered by the part itself
            const f32 angle = end ? to : from;
            const vec2 cap = center + vec2{std::sin(angle), -std::cos(angle)} * (outer - thickness * .5f);
            const f32 first = end ? angle : angle + PI_F;
            mesh.arc(cap, 0.f, thickness * .5f, first, first + PI_F, colour, 16);
        }
        mesh.draw();
    }

    const f32 fit = RING_DIAMETER * .66f * scale;
    p.rank(d.grade, size * .5f, size * .5f, fit, fit, d.grade <= ScoreGrade::S ? 1.1f : 1.f, Colors::WHITE);
}

f32 View::drawPageHeader(const Painter &p, const Image *background) const {
    auto *body = osu->getLazerFont(), *semi = osu->getLazerFontSemi();
    const Data &d = this->data;
    const auto &c = colours();
    const f32 x = PAGE_PADDING, y = this->top + 20.f, right = this->width - PAGE_PADDING, w = right - x;

    p.box(x, y, w, 85.f, 20.f, background != nullptr ? Colors::WHITE : c.Background4(), 0.f, background);
    p.box(x, y, w, 85.f, 20.f, rgba(0x000000, .2f));
    p.fade(x, y, w, 85.f, 20.f, rgba(0x000000, .35f), 0.f, true, false);

    // the counts and the difficulty settings
    const f32 boxW = std::min(658.f, w * .56f), boxX = right - 5.f - boxW;
    p.box(boxX, y + 5.f, boxW, 75.f, 15.f, faded(c.Background6(), .8f));
    const f32 innerX = boxX + 15.f, innerW = boxW - 30.f;
    const f32 pill = d.stars > 0.f ? p.starPill(innerX, y + 19.5f, d.stars, 1.f) + 6.f : 0.f;
    p.difficulty(d, innerX + pill, y + 25.f, 18.f, 16.f, right - 20.f);
    const f32 columnW = (innerW - 30.f - 6.f * 5.f) / 7.f;
    const Color accent = difficultyColour(d.stars);
    for(size_t i = 0; i < d.attributes.size(); ++i) {
        const Data::Attribute &a = d.attributes[i];
        const f32 ax = innerX + (f32)i * (columnW + 5.f) + (i >= 3 ? 30.f : 0.f);
        const f32 base = std::clamp(a.base / std::max(.001f, a.max), 0.f, 1.f);
        const f32 value = std::clamp(a.value / std::max(.001f, a.max), 0.f, 1.f);
        p.box(ax, y + 40.7f, columnW, 2.f, 0.f, Colors::BLACK);
        const int change = a.value > a.base + .005f ? 1 : a.value < a.base - .005f ? -1 : 0;
        const Color changed = change > 0 ? RED1 : LIME1;
        if(change != 0) p.box(ax, y + 40.7f, columnW * std::max(base, value), 2.f, 0.f, changed);
        p.box(ax, y + 40.7f, columnW * std::min(base, value), 2.f, 0.f, accent);
        p.text(semi, a.label, ax, y + 56.4f, 14.f, c.Content2(), Align::LEFT, columnW + 3.f);
        const f32 valueW = p.text(body, a.text, ax, y + 71.7f, 16.f, change != 0 ? changed : c.Content1());
        if(change != 0) {
            const f32 tx = ax + valueW + 6.f, ty = y + 64.6f, up = change > 0 ? -1.f : 1.f;
            Mesh mesh;
            mesh.triangle(p.at(tx - 4.2f, ty - up * 2.3f), p.at(tx + 4.2f, ty - up * 2.3f), p.at(tx, ty + up * 2.3f),
                          p.tone(changed));
            mesh.draw();
        }
    }
    p.text(body, d.title, x + 20.f, y + 43.6f, 32.f, Colors::WHITE, Align::LEFT, boxX - x - 35.f);
    p.text(semi, d.artist, x + 20.f, y + 64.f, 18.f, Colors::WHITE, Align::LEFT, boxX - x - 35.f);
    return y + 90.f;
}

void View::drawStatistics(const Painter &p, const Image *background) {
    auto *body = osu->getLazerFont(), *semi = osu->getLazerFontSemi(), *bold = osu->getLazerFontBold();
    const Data &d = this->data;
    const auto &c = colours();
    const f32 x = PAGE_PADDING, right = this->width - PAGE_PADDING, w = right - x;
    f32 y = this->drawPageHeader(p, background);

    {  // player
        p.box(x, y, w, 50.f, 20.f, faded(c.Background5(), .9f));
        if(!d.position.empty()) p.text(semi, d.position, x + 188.f, y + 33.f, 28.f, Colors::WHITE, Align::RIGHT, 170.f);
        p.box(x + 200.f, y, 50.f, 50.f, 5.f, Colors::WHITE, 0.f, this->getAvatar());
        const f32 dateW = std::max(p.textWidth(body, d.date, 16.f), p.textWidth(body, "Achieved on", 14.f));
        const f32 dateX = right - 30.f - dateW;
        p.text(semi, d.player, x + 260.f, y + 30.f, 18.f, Colors::WHITE, Align::LEFT, dateX - x - 280.f);
        p.text(body, "Achieved on", dateX, y + 21.4f, 14.f, c.Content2());
        p.text(body, d.date, dateX, y + 36.7f, 16.f, Colors::WHITE);
        y += 55.f;
    }

    const f32 bodyTop = y + 70.f, contentTop = bodyTop + 15.f;
    const f32 leftX = x + 15.f, rightX = leftX + LEFT_COLUMN + GAP, rightW = right - 15.f - rightX;
    const f32 rankingH = !d.showOverallRanking            ? 0.f
                         : d.overallRankingStatus.empty() ? 40.f + 55.f * std::ceil((f32)d.overallRanking.size() / 2.f)
                                                          : 72.f;
    const f32 leftH = (rankingH > 0.f ? rankingH + GAP : 0.f) + 136.f + GAP + 293.f;
    const f32 bodyH = std::max(leftH, PANEL_HEIGHT * 2.f + GAP) + 30.f;

    {  // score
        p.box(x, y, w, 70.f + 40.f, 20.f, c.Background4());
        p.box(x, bodyTop, w, bodyH, 20.f, c.Background5());
        p.rank(d.grade, x + 40.f, y + 33.6f, 58.f, 58.f, 1.f, Colors::WHITE);
        auto *display = displayFont();
        const f32 size = d.score >= 10000000 ? 46.f : 54.f;
        f32 cx = x + 81.f;
        cx += p.text(display, SString::thousands(d.score), cx, y + 47.f, size, TEXT_GRADIENT) + 16.f;
        if(!d.mods.empty()) {
            p.text(bold, "MODS", cx, y + 25.6f, 16.f, c.Content2());
            for(size_t i = d.mods.size(); i-- > 0;) p.mod(d.mods[i], cx + 14.2f + 13.4f * (f32)i, y + 42.f, 28.4f);
            cx += std::max(p.textWidth(bold, "MODS", 16.f), 28.4f + 13.4f * (f32)(d.mods.size() - 1)) + 16.f;
        }
        p.text(bold, "MULTIPLIER", cx, y + 25.6f, 16.f, c.Content2());
        const Color multiplier = d.modMultiplier > 1.001 ? RED1 : d.modMultiplier < .999 ? LIME1 : Colors::WHITE;
        p.text(body, fmt::format("{:.2f}x", d.modMultiplier), cx, y + 51.f, 24.f,
               Fill{mix(multiplier, Colors::WHITE, .35f), multiplier});

        f32 hx = right - 25.f;
        for(size_t i = d.hits.size(); i-- > 0;) {
            const std::string count = SString::thousands(d.hits[i]);
            hx -= std::max({40.f, p.textWidth(bold, HIT_NAMES[i], 16.f), p.textWidth(body, count, 24.f)});
            p.text(bold, HIT_NAMES[i], hx, y + 28.4f, 16.f, HIT_COLOURS[i]);
            p.text(body, count, hx, y + 49.6f, 24.f, TEXT_GRADIENT);
            hx -= 10.f;
        }
    }

    f32 ly = contentTop;
    if(rankingH > 0.f) {
        p.panel("Overall Ranking", leftX, ly, LEFT_COLUMN, rankingH);
        if(!d.overallRankingStatus.empty()) {
            p.text(body, d.overallRankingStatus, leftX + 10.f, ly + 55.f, 16.f, c.Content1(), Align::LEFT, 280.f);
        } else {
            for(size_t i = 0; i < d.overallRanking.size(); ++i) {
                const StatChange &stat = d.overallRanking[i];
                const f32 sx = leftX + 10.f + (i % 2 == 0 ? 0.f : 145.f), sy = ly + 38.f + 55.f * (f32)(i / 2);
                p.text(bold, upper(stat.caption), sx, sy + 12.f, 13.f, c.Content2(), Align::LEFT, 135.f);
                p.text(body, stat.value, sx, sy + 30.f, 20.f, TEXT_GRADIENT, Align::LEFT, 135.f);
                p.text(semi, stat.difference, sx, sy + 44.f, 14.f,
                       stat.direction > 0   ? GREEN1
                       : stat.direction < 0 ? RED1
                                            : c.Light2(),
                       Align::LEFT, 135.f);
            }
        }
        ly += rankingH + GAP;
    }

    const auto early = [](f32 ms) {
        if(std::abs(ms) < .005f) return std::string{"0 ms"};
        return fmt::format("{:.2f} ms {}", std::abs(ms), ms < 0.f ? "early" : "late");
    };
    {
        p.panel("Timing", leftX, ly, LEFT_COLUMN, 136.f);
        const bool known = d.hasReplay && !d.replay.errors.empty();
        p.statistic("AVERAGE HIT ERROR", known ? early(d.averageError) : "-", leftX + 10.f, ly + 45.f, 158.f);
        p.statistic("UNSTABLE RATE", d.unstableRate > 0.f ? fmt::format("{:.2f}", d.unstableRate) : "-", leftX + 10.f,
                    ly + 88.f, 158.f);
        // (ours: how early each key taps)
        for(size_t i = 0; i < d.keys.size(); ++i) {
            if(!known || !d.keys[i].used) continue;
            p.statistic("KEY " + upper(d.keys[i].label), early(d.keys[i].averageError), leftX + 172.f,
                        ly + 45.f + 43.f * (f32)i, 124.f);
        }
        ly += 136.f + GAP;
    }

    {  // PerformanceBreakdownChartV2
        p.panel("Performance Breakdown", leftX, ly, LEFT_COLUMN, 293.f);
        const vec2 pie{leftX + 150.f, ly + 145.5f};
        Mesh mesh;
        mesh.disc(p.at(pie.x, pie.y), 75.f * this->unit, p.tone(c.Background4()), 72);
        const f32 slice = d.skills.empty() ? 0.f : 2.f * PI_F / (f32)d.skills.size();
        const auto colourOf = [](std::string_view name) {
            return name == "Accuracy" ? PINK1 : name == "Aim" ? BLUE1 : name == "Speed" ? DARK_ORANGE1
                   : name == "Reading" ? LIME1 : PURPLE1;
        };
        const auto ratioOf = [](const SkillPP &skill) {
            return skill.perfect > 0.0 ? std::clamp((f32)(skill.achieved / skill.perfect), 0.f, 1.f) : 0.f;
        };
        for(size_t i = 0; i < d.skills.size(); ++i) {
            const f32 middle = slice * ((f32)i + .5f), r = 70.f * ratioOf(d.skills[i]);
            if(r <= .2f) continue;
            const vec2 apart = pie + vec2{std::sin(middle), -std::cos(middle)} * 1.9f;
            const f32 half = slice * .5f;
            mesh.arc(p.at(apart.x, apart.y), 0.f, r * this->unit, middle - half, middle + half,
                     p.tone(colourOf(d.skills[i].name)), 24);
        }
        mesh.draw();
        for(size_t i = 0; i < d.skills.size(); ++i) {
            const SkillPP &skill = d.skills[i];
            const f32 middle = slice * ((f32)i + .5f), ratio = ratioOf(skill);
            const vec2 dir{std::sin(middle), -std::cos(middle)};
            const Color colour = colourOf(skill.name);
            p.text(semi, skill.name, pie.x + dir.x * 80.f, pie.y + dir.y * 80.f + 4.5f + (dir.y < 0.f ? -8.f : 8.f), 16.f,
                   colour, dir.x < 0.f ? Align::RIGHT : Align::LEFT);
            // inside of a large slice, next to a small one
            const std::string percent = fmt::format("{:.0f}%", ratio * 100.f);
            if(ratio > .6f) {
                p.text(body, percent, pie.x + dir.x * 40.f, pie.y + dir.y * 40.f + 3.4f, 12.f, c.Background6(),
                       Align::CENTER, 0.f, false);
            } else {
                const f32 r = 70.f * ratio + 3.f;
                p.text(body, percent, pie.x + dir.x * r + (dir.x < 0.f ? -11.f : 11.f),
                       pie.y + dir.y * r + (dir.y < 0.f ? -8.f : 8.f) + 3.4f, 12.f, colour, Align::CENTER);
            }
        }
        const bool known = d.pp >= 0.0 && d.perfectPP > 0.0;
        if(d.skills.empty()) {
            p.text(body, known ? "" : "Calculating...", pie.x, pie.y + 5.f, 16.f, c.Content2(), Align::CENTER);
        }
        p.text(semi, "Achieved PP", leftX + 10.f, ly + 265.3f, 18.f, Colors::WHITE);
        p.text(semi, known ? fmt::format("{:.0f} / {:.0f}pp", d.pp, d.perfectPP) : d.pp >= 0.0 ? fmt::format("{:.0f}pp", d.pp) : "-",
               leftX + LEFT_COLUMN - 10.f, ly + 265.3f, 18.f, Colors::WHITE, Align::RIGHT);
        p.box(leftX + 10.f, ly + 274.f, LEFT_COLUMN - 20.f, 10.f, 3.f, mix(Colors::BLACK, c.Colour1(), .05f));
        const f32 filled = known ? (f32)std::clamp(d.pp / d.perfectPP, 0.0, 1.0) * (LEFT_COLUMN - 20.f) : 0.f;
        if(filled > 1.f) p.box(leftX + 10.f, ly + 274.f, filled, 10.f, 3.f, c.Colour1());
    }

    if(!d.hasReplay) {
        p.panel("Extended Statistics", rightX, contentTop, rightW, PANEL_HEIGHT);
        p.text(semi, "There is no replay of this score, so its aim, timing and health are not known.",
               rightX + rightW * .5f, contentTop + PANEL_HEIGHT * .5f + 5.f, 18.f, c.Content2(), Align::CENTER,
               rightW - 30.f);
    } else {
        const f32 half = (rightW - GAP) * .5f, secondX = rightX + half + GAP;
        this->drawHeatmap(p, rightX, contentTop, half);
        this->drawTimingDistribution(p, secondX, contentTop, half);
        this->drawHealth(p, rightX, contentTop + PANEL_HEIGHT + GAP, rightW);
    }

    this->contentHeight = bodyTop + bodyH + 20.f;
}

void View::drawHeatmap(const Painter &p, f32 x, f32 y, f32 w) const {
    p.panel("Accuracy Heatmap", x, y, w, PANEL_HEIGHT);
    constexpr int GRID = 33;
    constexpr f32 INNER = .8f, BOX = 100.f;  // half of its size
    const vec2 middle{x + w * .5f, y + 145.5f};
    const vec2 center = p.at(middle.x, middle.y);
    const f32 ring = BOX * INNER * this->unit;

    std::array<std::array<u16, GRID>, GRID> counts{};
    int peak = 1;
    for(const vec2 &hit : this->data.replay.aim) {
        const f32 local = (GRID - 1) * .5f;
        const int column = (int)std::lround(local + local * INNER * hit.x);
        const int row = (int)std::lround(local + local * INNER * hit.y);
        if(column < 0 || row < 0 || column >= GRID || row >= GRID) continue;
        peak = std::max(peak, (int)++counts[row][column]);
    }

    Mesh mesh;
    mesh.disc(center, ring, p.tone(rgb(0x202624)), 72);
    const f32 pitch = 2.f * BOX / GRID * this->unit;
    for(int row = 0; row < GRID; ++row) {
        for(int column = 0; column < GRID; ++column) {
            const int count = counts[row][column];
            if(count == 0) continue;
            const vec2 offset{(f32)column + .5f - GRID * .5f, (f32)row + .5f - GRID * .5f};
            const vec2 at = center + offset * pitch;
            const f32 amount = .2f * std::min(1.f, (f32)count / 10.f) + .8f * (f32)count / (f32)peak;
            const f32 alpha =
                std::min(1.f, (f32)applyLazerEasing(LazerEasing::OutQuint, amount) / .95f);
            if(std::hypot(offset.x, offset.y) <= GRID * .5f * INNER) {
                mesh.disc(at, pitch * .39f, p.tone(rgba(0x66ffcc, alpha)), 10);
            } else {
                const f32 arm = pitch * .3f;
                const Color miss = p.tone(rgba(0xff6666, std::max(.35f, alpha)));
                mesh.line(at - vec2{arm, arm}, at + vec2{arm, arm}, pitch * .16f, miss, miss);
                mesh.line(at + vec2{-arm, arm}, at + vec2{arm, -arm}, pitch * .16f, miss, miss);
            }
        }
    }
    const Color white = p.tone(Colors::WHITE), dim = p.tone(rgba(0xffffff, .5f));
    const f32 reach = 69.8f * this->unit, stroke = std::max(1.f, 1.1f * this->unit), head = 8.5f * this->unit;
    mesh.arc(center, ring - stroke, ring + stroke * .3f, 0.f, 2.f * PI_F, white, 96);
    mesh.line(center - vec2{reach, reach}, center + vec2{reach, reach}, stroke, dim, dim);
    const vec2 tip = center + vec2{reach, -reach};
    mesh.line(center + vec2{-reach, reach}, tip, stroke, white, white);
    mesh.line(tip, tip - vec2{head, 0.f}, stroke, white, white);
    mesh.line(tip, tip + vec2{0.f, head}, stroke, white, white);
    mesh.draw();

    auto *body = osu->getLazerFont();
    p.text(body, "Overshoot", middle.x + 72.3f, middle.y - 74.7f, 12.f, Colors::WHITE);
    p.text(body, "Undershoot", middle.x - 72.3f, middle.y + 81.8f, 12.f, Colors::WHITE, Align::RIGHT);
}

void View::drawTimingDistribution(const Painter &p, f32 x, f32 y, f32 w) const {
    p.panel("Timing Distribution", x, y, w, PANEL_HEIGHT);
    constexpr int SIDE = 50, BINS = SIDE * 2 + 1;
    const auto &errors = this->data.replay.errors;

    f32 largest = 0.f;
    for(const HitError &error : errors) largest = std::max(largest, std::abs(error.ms));
    const f32 binSize = std::max(1.f, std::ceil(largest / SIDE));
    std::array<std::array<int, 3>, BINS> bins{};
    int peak = 1;
    for(const HitError &error : errors) {
        const int bin = std::clamp((int)std::lround(error.ms / binSize), -SIDE, SIDE) + SIDE;
        ++bins[bin][std::min<size_t>(error.kind, 2)];
        peak = std::max(peak, bins[bin][0] + bins[bin][1] + bins[bin][2]);
    }

    const f32 innerX = x + 15.f, pitch = (w - 30.f) / BINS, barW = pitch * .8f;
    const f32 bottom = y + 232.4f, range = 186.4f;
    Mesh mesh;
    const auto bar = [&](f32 cx, f32 from, f32 to, Color color) {
        const Color tone = p.tone(color);
        const f32 r = barW * .5f;
        const f32 height = std::max(to - from, barW * .9f);
        mesh.line(p.at(cx, bottom - from - (from > 0.f ? 0.f : r * .8f)), p.at(cx, bottom - from - height + r),
                  barW * this->unit - .6f, tone, tone);
        mesh.disc(p.at(cx, bottom - from - height + r), r * this->unit - .3f, tone, 8);
        if(from <= 0.f) mesh.disc(p.at(cx, bottom - r * .8f), r * this->unit - .3f, tone, 8);
    };
    for(int i = 0; i < BINS; ++i) {
        const f32 cx = innerX + pitch * ((f32)i + .5f);
        const auto &bin = bins[i];
        const int total = bin[0] + bin[1] + bin[2];
        if(total == 0) {
            bar(cx, 0.f, 0.f, i == SIDE ? Colors::WHITE : rgb(0x808080));
            continue;
        }
        // the worse results reach higher, so they are drawn first
        int height = total;
        for(int kind = 2; kind >= 0; --kind) {
            if(bin[kind] > 0) bar(cx, 0.f, range * (f32)height / (f32)peak, i == SIDE ? Colors::WHITE : HIT_COLOURS[kind]);
            height -= bin[kind];
        }
    }
    const f32 middle = innerX + pitch * (SIDE + .5f);
    const Color pink = p.tone(rgb(0xffc0cb));
    mesh.disc(p.at(middle, bottom - range - 3.6f), 1.7f * this->unit, pink, 10);
    mesh.disc(p.at(middle, bottom + 3.f), 1.7f * this->unit, pink, 10);
    mesh.draw();

    auto *semi = osu->getLazerFontSemi();
    p.text(semi, "0", middle, y + 246.4f, 14.f, rgb(0xffc0cb), Align::CENTER);
    for(int i = 1; i <= 5; ++i) {
        const f32 offset = pitch * 10.f * (f32)i;
        const Color colour = rgba(0xffffff, 1.f - (f32)i / 5.f * .8f);
        p.text(semi, fmt::format("-{:.0f}", binSize * 10.f * (f32)i), middle - offset, y + 242.9f, 14.f, colour,
               Align::CENTER, 0.f, false);
        p.text(semi, fmt::format("+{:.0f}", binSize * 10.f * (f32)i), middle + offset, y + 242.9f, 14.f, colour,
               Align::CENTER, 0.f, false);
    }
}

void View::drawHealth(const Painter &p, f32 x, f32 y, f32 w) const {
    p.panel("Health", x, y, w, PANEL_HEIGHT);
    const f32 left = x + 50.f, right = x + w - 10.f, top = y + 50.8f, bottom = y + 241.5f;
    const auto colourAt = [](f32 health) { return mix(rgb(0xed1121), rgb(0xffcc22), health); };
    auto *body = osu->getLazerFont();

    Mesh mesh;
    for(int i = 0; i <= 4; ++i) {
        const f32 health = (f32)i / 4.f, ly = std::lerp(bottom, top, health);
        const Color colour = p.tone(faded(colourAt(health), i % 2 == 0 ? .5f : .2f));
        mesh.line(p.at(left, ly), p.at(right, ly), .6f * this->unit, colour, colour);
        if(i % 2 == 0) {
            p.text(body, fmt::format("{}%", i * 25), x + 10.f, ly + 5.f, 16.f, colourAt(health));
        }
    }
    const auto &health = this->data.replay.health;
    for(size_t i = 1; i < health.size(); ++i) {
        const auto at = [&](const vec2 &point) {
            return p.at(std::lerp(left, right, point.x), std::lerp(bottom, top, point.y));
        };
        mesh.line(at(health[i - 1]), at(health[i]), 1.4f * this->unit, p.tone(colourAt(health[i - 1].y)),
                  p.tone(colourAt(health[i].y)));
    }
    mesh.draw();
}

void View::drawLocalScores(const Painter &p, const Image *background) {
    auto *body = osu->getLazerFont(), *semi = osu->getLazerFontSemi(), *bold = osu->getLazerFontBold();
    const auto &c = colours();
    const f32 x = PAGE_PADDING, right = this->width - PAGE_PADDING, w = right - x;
    const f32 y = this->drawPageHeader(p, background);
    const auto &scores = this->data.localScores;

    const f32 listH = scores.empty() ? 60.f : (f32)scores.size() * (LOCAL_ROW_HEIGHT + LOCAL_ROW_GAP);
    p.box(x, y, w, listH + 59.f, 20.f, c.Background5());
    const f32 titleW = p.text(bold, "Local Ranking", x + 20.f, y + 27.f, 18.f, Colors::WHITE);
    p.box(x + 20.f, y + 34.f, titleW, 2.f, 0.f, GREEN1);
    if(scores.empty()) {
        p.text(body, "No scores of this map are saved yet.", this->width * .5f, y + 75.f, 18.f, c.Content2(),
               Align::CENTER);
    }
    this->localScoresTop = y + 47.f;
    for(size_t i = 0; i < scores.size(); ++i) {
        const LocalScore &score = scores[i];
        const f32 ry = this->localScoresTop + (f32)i * (LOCAL_ROW_HEIGHT + LOCAL_ROW_GAP);
        const f32 cy = ry + LOCAL_ROW_HEIGHT * .5f;
        Color fill = score.selected ? c.Background2() : c.Background4();
        if(score.hovered) fill = Lazer::SongSelectStyle::lighten(fill, .08f);
        const f32 rowX = x + 15.f + LOCAL_ROW_HEIGHT * .2f, rowW = w - 30.f - LOCAL_ROW_HEIGHT * .2f;
        p.shadow(rowX, ry, rowW, LOCAL_ROW_HEIGHT, CORNER, SHEAR);
        p.box(rowX, ry, rowW, LOCAL_ROW_HEIGHT, CORNER, fill, SHEAR);
        p.fade(rowX, ry, rowW, LOCAL_ROW_HEIGHT, CORNER, faded(rankGlowColour(score.grade), .22f), SHEAR, true);
        if(score.selected) p.box(rowX, ry, 6.f, LOCAL_ROW_HEIGHT, 3.f, GREEN1, SHEAR);

        p.text(semi, fmt::format("#{}", i + 1), rowX + 38.f, cy + 6.2f, 22.f, i == 0 ? ORANGE1 : c.Content1(),
               Align::CENTER);
        p.rank(score.grade, rowX + 92.f, cy, 46.f, 46.f, 1.f, Colors::WHITE);
        const f32 nameX = rowX + 130.f, valuesX = rowX + rowW - 30.f, nameW = (valuesX - nameX) * .5f;
        p.text(semi, score.player, nameX, cy - 2.f, 20.f, Colors::WHITE, Align::LEFT, nameW);
        p.text(body, score.details, nameX, cy + 16.f, 15.f, c.Content2(), Align::LEFT, nameW);
        p.text(body, score.score, valuesX, cy + 1.f, 28.f, TEXT_GRADIENT, Align::RIGHT);
        p.text(body, score.accuracy, valuesX, cy + 18.f, 15.f, c.Content2(), Align::RIGHT);
    }
    this->contentHeight = y + listH + 59.f + 20.f;
}

McRect View::getLocalScoreRect(size_t index) const {
    if(this->page != Page::RANKING || index >= this->data.localScores.size()) return McRect{0.f, 0.f, 0.f, 0.f};
    const f32 y = this->localScoresTop + (f32)index * (LOCAL_ROW_HEIGHT + LOCAL_ROW_GAP) + this->pageHeight - this->scroll;
    // what the footer covers isn't there to click
    const f32 visible = std::min(LOCAL_ROW_HEIGHT, this->height - FOOTER - 15.f - y);
    if(visible <= 0.f) return McRect{0.f, 0.f, 0.f, 0.f};
    return McRect{(PAGE_PADDING + 15.f) * this->unit, y * this->unit, (this->width - 2.f * PAGE_PADDING - 30.f) * this->unit,
                  visible * this->unit};
}

McRect View::getRankRect() const {
    const f32 size = RANK_SIZE * (this->compactRank ? .42f : 1.f);
    const f32 centerY = this->compactRank ? this->top + 12.f + size * .5f : this->height * .5f - 25.f;
    return McRect{(this->width - size) * this->unit, (centerY - size * .5f - this->scroll) * this->unit,
                  size * this->unit, size * this->unit};
}

McRect View::getMultiplayerRect() const {
    const f32 y = this->top + 24.f + RANK_SIZE * .42f, x = SCORE_PANEL_RIGHT + 14.f;
    return McRect{x * this->unit, (y - this->scroll) * this->unit, (this->width - x - 12.f) * this->unit,
                  (this->height - FOOTER - 24.f - y) * this->unit};
}

McRect View::getFooterRect(FooterButton button, const FooterVisibility &visible) const {
    constexpr f32 EDGE = 12.f, SPACING = 7.f;
    const auto rect = [this](f32 x, f32 y, f32 w, f32 h) {
        return McRect{x * this->unit, y * this->unit, w * this->unit, h * this->unit};
    };
    if(button == FooterButton::BACK) return rect(EDGE + 7.f, this->height - EDGE - 50.f, 240.f, 50.f);

    if(button == FooterButton::WATCH || button == FooterButton::RETRY) {
        f32 x = this->width - EDGE - 150.f - 5.f;
        if(button == FooterButton::WATCH && visible[(size_t)FooterButton::RETRY]) x -= 160.f + SPACING;
        return rect(x, this->height - EDGE - 50.f, 150.f, 50.f);
    }
    f32 x = EDGE + 240.f + 60.f - 7.5f;
    for(size_t i = (size_t)FooterButton::RANKING; i < (size_t)button; ++i) {
        if(visible[i]) x += 116.f + SPACING;
    }
    return rect(x, this->height - 65.f, 116.f, 75.f);
}

void View::drawFooter(const FooterStates &buttons) const {
    auto *body = osu->getLazerFont();
    const auto &c = colours();
    const Painter p{{.unit = this->unit}};
    g->setColor(c.Background5());
    g->fillRectf(0.f, (this->height - FOOTER) * this->unit, osu->getVirtScreenWidth(), FOOTER * this->unit + 1.f);

    struct Look {
        std::string_view label;
        std::string_view icon;
        Color dark, light;
    };
    static constexpr std::array<Look, (size_t)FooterButton::COUNT> LOOKS{{
        {"Back", "", rgb(0xde31ae), rgb(0xff86dd)},
        {"Ranking", "ranking", GREEN1, GREEN1},
        {"More statistics", "information", BLUE1, BLUE1},
        {"Open Studio", "metronome", PINK1, PINK1},
        {"Watch replay", "reel", rgb(0x7fcc33), rgb(0x4c6b2e)},
        {"Play again", "arrow-cycle", rgb(0x3399cc), rgb(0x2e576b)},
    }};

    for(size_t i = 0; i < buttons.size(); ++i) {
        const FooterState &button = buttons[i];
        if(!button.visible) continue;
        const auto kind = (FooterButton)i;
        const Look &look = LOOKS[i];
        const f32 x = button.rect.getX() / this->unit, y = button.rect.getY() / this->unit;
        const f32 w = button.rect.getWidth() / this->unit, h = button.rect.getHeight() / this->unit;
        const f32 topX = x + h * .1f;  // the slanted shape has the button's width in its middle
        const f32 brighter = button.hovered && button.enabled ? .2f : 0.f;
        const auto lit = [brighter](Color color) { return Lazer::SongSelectStyle::lighten(color, brighter); };

        if(kind == FooterButton::RANKING || kind == FooterButton::STATISTICS || kind == FooterButton::STUDIO) {
            const bool active = (kind == FooterButton::RANKING && this->page == Page::RANKING) ||
                                (kind == FooterButton::STATISTICS && this->page == Page::STATISTICS);
            p.shadow(topX, y, w, h, 10.f, SHEAR);
            p.box(topX, y, w, h, 10.f, active ? look.dark : lit(c.Background3()), SHEAR);
            if(!active) p.fade(topX, y, w, h, 10.f, faded(look.dark, .2f), SHEAR, false);
            const Color text = active ? c.Background6() : c.Content1();
            const Painter content = p.moved(topX + 50.4f, y, button.enabled ? 1.f : .4f);
            content.image(icon(look.icon), 0.f, 18.5f, 16.f, 16.f, active ? c.Background6() : look.dark);
            content.text(body, look.label, 0.f, 48.f, 16.f, text, Align::CENTER, 104.f, !active);
            content.box(-55.6f, 63.f, 100.f, 5.f, 2.f, active ? c.Background6() : look.dark);
            continue;
        }

        const Color dark = button.enabled ? lit(look.dark) : c.Background3();
        const Color light = button.enabled ? lit(look.light) : c.Background2();
        p.shadow(topX, y, w, h, CORNER, SHEAR);
        // the border goes from the dark to the light colour
        p.box(topX, y, w, h, CORNER, dark, SHEAR);
        p.fade(topX, y, w, h, CORNER, light, SHEAR, false);
        p.box(topX + 1.6f, y + 2.f, w - 4.1f, h - 4.f, 5.f, dark, SHEAR);
        const f32 cx = topX - h * .1f + w * .5f, cy = y + h * .5f;
        const Color text = button.enabled ? Colors::WHITE : rgba(0xffffff, .4f);
        if(kind == FooterButton::BACK) {
            Mesh mesh;
            const vec2 tip = p.at(98.9f, cy + .3f);
            const vec2 arm = vec2{6.6f, 6.6f} * this->unit;
            const Color white = p.tone(text);
            mesh.line(tip + vec2{-.8f, .8f} * this->unit, tip + vec2{arm.x, -arm.y}, 3.3f * this->unit, white, white);
            mesh.line(tip - vec2{.8f, .8f} * this->unit, tip + arm, 3.3f * this->unit, white, white);
            mesh.draw();
            p.text(body, look.label, 148.f, cy + 5.4f, 17.f, text, Align::CENTER);
        } else {
            p.text(body, look.label, cx - 10.f, cy + 5.4f, 17.f, text, Align::CENTER, 100.f);
            p.image(icon(look.icon), cx + 50.f, cy, 20.f, 20.f, text);
        }
    }
}

}  // namespace LazerResultsV2
