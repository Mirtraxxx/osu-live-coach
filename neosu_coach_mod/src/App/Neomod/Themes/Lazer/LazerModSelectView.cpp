#include "Themes/Lazer/LazerModSelectView.h"

#include "Themes/Lazer/LazerPainter.h"

#include "AnimationHandler.h"
#include "BackgroundImageHandler.h"
#include "CBaseUIButton.h"
#include "DatabaseBeatmap.h"
#include "Engine.h"
#include "Font.h"
#include "Graphics.h"
#include "Image.h"
#include "Osu.h"
#include "Skin.h"
#include "SoundEngine.h"
#include "SpeedPresets.h"
#include "i18n.h"

namespace Lazer {
namespace M = ModSelectMath;
using Draw::Align;
using Draw::Painter;

namespace {

// the slant of Painter's boxes: the bottom is this much of the height further left than the top
constexpr f32 LEAN = -M::SHEAR;

constexpr Color TEXT = rgb(0xf2f1f1);
constexpr Color DARK = rgb(0x1c2428);

// a box given before shearing about its centre, as the layout has them
void sheared(const Painter &p, const McRect &r, f32 radius, Color color) {
    p.box(r.getX() + M::SHEAR * r.getHeight() * .5f, r.getY(), r.getWidth(), r.getHeight(), radius, color, LEAN);
}

}  // namespace

class ModSelectView::FooterButton final : public CBaseUIButton {
    NOCOPY_NOMOVE(FooterButton)
   public:
    FooterButton(FooterKind kind, std::string name) : CBaseUIButton(0.f, 0.f, 0.f, 0.f, std::move(name), ""), kind(kind) {}
    ~FooterButton() override = default;

    void draw() override {}

    // lit: experimental mods are on
    void paint(const Painter &painter, f32 unit, bool lit) {
        if(!this->bVisible) return;

        if(const bool hover = this->isMouseInside(); hover != this->bHovered) {
            this->bHovered = hover;
            this->fLift.set(hover ? 1.f : 0.f, .12f, anim::QuadOut);
        }

        McRect r = this->getRect();
        r.setPosY(r.getY() - 3.f * unit * this->fLift);
        const f32 x = r.getX(), y = r.getY(), w = r.getWidth(), h = r.getHeight();
        const f32 cx = x + w * .5f;
        const f32 left = x + M::SHEAR * h * .5f;
        const f32 radius = 7.f * unit;

        std::string_view label;
        Color text = TEXT;
        f32 size = 20.f * unit;
        switch(this->kind) {
            case FooterKind::BACK:
                label = _("Back");
                painter.bordered(left, y, w, h, radius, rgb(0xde31ae), rgb(0xff86dd), 2.f * unit, LEAN);
                break;
            case FooterKind::DONE:
                label = _("Done");
                text = Colors::WHITE;
                painter.bordered(left, y, w, h, radius, rgb(0x88b300), rgb(0xb2ff66), 2.f * unit, LEAN);
                break;
            case FooterKind::RESET:
            case FooterKind::EXPERIMENTAL: {
                const bool reset = this->kind == FooterKind::RESET;
                label = reset ? _("Reset") : _("Experimental");
                size = 18.f * unit;
                const Color accent = reset ? rgb(0xff6666) : rgb(0xa98cff);
                if(lit) text = DARK;
                sheared(painter, r, radius, lit ? accent : (this->fLift > 0.f ? rgb(0x374145) : rgb(0x2c3438)));
                // a strip of the accent along the bottom
                const f32 strip = 4.f * unit;
                painter.box(left + LEAN * (h - strip), y + h - strip, w, strip, 0.f, accent, LEAN);
                break;
            }
        }
        const f32 cy = this->kind == FooterKind::BACK || this->kind == FooterKind::DONE ? y + h * .5f : y + h * .48f;
        painter.text(osu->getLazerFontSemi(), label, cx, cy + size * .28f, size, text, Align::CENTER, 0.f, false);
    }

   private:
    void onMouseInside() override { soundEngine->play(osu->getSkin()->s_hover_button); }

    FooterKind kind;
    AnimFloat fLift{0.f};
    bool bHovered{false};
};

ModSelectView::ModSelectView(ModSelectHost *host) : CBaseUIContainer(0.f, 0.f, 0.f, 0.f, "modsel_lazer"), host(host) {
    constexpr std::array<std::string_view, M::STATS> NAMES{"modsel_stat_bpm", "modsel_stat_length", "modsel_stat_cs",
                                                           "modsel_stat_ar",  "modsel_stat_od",     "modsel_stat_hp"};
    for(size_t i = 0; i < M::STATS; ++i) {
        this->statBoxes[i] = new StatBox(host, &this->values, static_cast<Stat>(i), std::string{NAMES[i]});
        this->addBaseUIElement(this->statBoxes[i]);
    }
    // (after the boxes, so that they are above them)
    this->locks = {new StatLock(host, &this->values, Stat::AR, "modsel_lock_ar"),
                   new StatLock(host, &this->values, Stat::OD, "modsel_lock_od")};
    for(auto *lock : this->locks) {
        this->addBaseUIElement(lock);
    }
    this->ring = new SpeedRing(host, &this->values);
    this->addBaseUIElement(this->ring);
    // (a fixed pool: removing one needs no reallocation)
    for(size_t i = 0; i < this->chips.size(); ++i) {
        this->chips[i] = new PresetChip(host, &this->values, false, "modsel_chip_" + std::to_string(i));
        this->chips[i]->setVisible(false);
        this->addBaseUIElement(this->chips[i]);
    }
    this->plus = new PresetChip(host, &this->values, true, "modsel_save_preset");
    this->addBaseUIElement(this->plus);

    this->back = new FooterButton(FooterKind::BACK, "modsel_back");
    this->reset = new FooterButton(FooterKind::RESET, "modsel_reset");
    this->experimental = new FooterButton(FooterKind::EXPERIMENTAL, "modsel_experimental_toggle");
    this->done = new FooterButton(FooterKind::DONE, "modsel_done");
    for(auto *button : {this->back, this->reset, this->experimental, this->done}) {
        this->addBaseUIElement(button);
    }
}

CBaseUIButton *ModSelectView::getButton(FooterKind kind) const {
    switch(kind) {
        case FooterKind::BACK:
            return this->back;
        case FooterKind::RESET:
            return this->reset;
        case FooterKind::EXPERIMENTAL:
            return this->experimental;
        case FooterKind::DONE:
            return this->done;
    }
    return nullptr;
}

void ModSelectView::layout(const M::Layout &l) {
    this->metrics = l;
    const auto place = [](FooterButton *button, const McRect &r) {
        button->setRelPos(r.getX(), r.getY());
        button->setSize(r.getSize());
    };
    place(this->back, l.back);
    place(this->reset, l.reset);
    place(this->experimental, l.experimental);
    place(this->done, l.done);
    // a room with only the grid's mods has no experimental ones
    this->experimental->setVisible(!l.gridOnly);

    const auto placeElement = [](CBaseUIElement *element, const McRect &r, bool visible) {
        element->setRelPos(r.getX(), r.getY());
        element->setSize(r.getSize());
        element->setVisible(visible);
    };
    const f32 u = l.unit;
    for(size_t i = 0; i < M::STATS; ++i) {
        placeElement(this->statBoxes[i], l.stats[i], !l.gridOnly);
    }
    for(size_t i = 0; i < this->locks.size(); ++i) {
        // in the box's top right corner
        const McRect &box = l.stats[static_cast<size_t>(Stat::AR) + i];
        placeElement(this->locks[i], McRect{box.getX() + box.getWidth() - 20.f * u, box.getY() + 3.f * u, 24.f * u, 24.f * u},
                     !l.gridOnly);
    }
    // the square around the knob's travel: it ends above the chips
    const f32 reach = l.ringRadius + l.knobRadius;
    const f32 bottom = l.ringRadius * std::sin(PI_F * .25f) + l.knobRadius;
    placeElement(this->ring, McRect{l.ringCenter.x - reach, l.ringCenter.y - reach, 2.f * reach, reach + bottom},
                 !l.gridOnly);
    this->ring->layout(l);
    placeElement(this->plus, l.plus, !l.gridOnly);
    this->layoutPresets();
}

void ModSelectView::setSpeedPresets(std::span<const f32> speeds) {
    this->presetCount = std::min(speeds.size(), this->presets.size());
    std::copy_n(speeds.begin(), this->presetCount, this->presets.begin());
    for(size_t i = 0; i < this->presetCount; ++i) {
        this->chips[i]->setPreset(this->presets[i]);
    }
    this->ring->setPresets(speeds);
    this->layoutPresets();
    this->refreshPresets();
}

// the chips are a row under the ring, as wide as how many there are allows
void ModSelectView::layoutPresets() {
    const M::ChipLayout row = M::layoutChips(this->metrics, this->presetCount);
    this->chipText = row.textSize;
    this->chipSuffix = row.suffix;
    for(size_t i = 0; i < this->chips.size(); ++i) {
        this->chips[i]->setVisible(i < row.count);
        if(i >= row.count) continue;
        this->chips[i]->setRelPos(row.chips[i].getX(), row.chips[i].getY());
        this->chips[i]->setSize(row.chips[i].getSize());
    }
    this->update_pos();
}

void ModSelectView::refreshPresets() {
    bool present = false;
    for(size_t i = 0; i < this->presetCount; ++i) {
        present |= std::abs(this->presets[i] - this->values.speed) <= SpeedPresets::MATCH_EPS;
        this->chips[i]->refresh();
    }
    this->plus->setSaved(this->presetCount, present);
    this->plus->refresh();
}

void ModSelectView::updateSubtitle(const DatabaseBeatmap *map) {
    const std::string_view artist = map ? map->getArtist() : std::string_view{};
    const std::string_view title = map ? map->getTitle() : std::string_view{};
    constexpr std::string_view DASH = " - ";

    const std::string_view cached = this->subtitle;
    const bool same = map ? cached.size() == artist.size() + DASH.size() + title.size() && cached.starts_with(artist) &&
                                cached.ends_with(title)
                          : cached.empty();
    if(same && this->shownSubtitleUnit == this->metrics.unit) return;

    if(!same) {
        this->subtitle.clear();
        if(map) this->subtitle.append(artist).append(DASH).append(title);
    }

    McFont *font = osu->getLazerFont();
    if(!font->isReady()) return;
    this->shownSubtitleUnit = this->metrics.unit;
    const f32 scale = Draw::fontScale(font, 18.f * this->metrics.unit) * Draw::fontSqueeze(font);
    const f32 most = 620.f * this->metrics.unit;
    this->shownSubtitle = font->getStringWidth(this->subtitle) * scale > most
                              ? std::string{font->ellipsize(this->subtitle, most / scale)}
                              : this->subtitle;
}

void ModSelectView::refresh() {
    this->values = this->host->getLazerValues();
    this->refreshPresets();
}

void ModSelectView::onOpen() {
    this->refresh();
    this->ring->reset();
}

void ModSelectView::drawBackdrop(f32 anim, const DatabaseBeatmap *map) {
    const M::Layout &l = this->metrics;
    const f32 u = l.unit;
    constexpr Color GRAY = rgb(0x23282b);
    // (what is beneath is hidden once fully open)
    g->setColor(Draw::faded(GRAY, anim));
    g->fillRectf(0.f, 0.f, l.width, l.height);

    const Image *image = map ? osu->getBackgroundImageHandler()->getLoadBackgroundImage(map, true, false) : nullptr;
    if(image != nullptr && image->isReady() && image->getWidth() > 0 && image->getHeight() > 0) {
        const f32 scale = Osu::getImageScaleToFillResolution(image, vec2{l.width, l.height});
        g->setColor(Draw::faded(Colors::WHITE, anim));
        g->pushTransform();
        g->scale(scale, scale);
        g->translate(l.width * .5f, l.height * .5f);
        g->drawImage(image);
        g->popTransform();

        g->setColor(Draw::faded(GRAY, .86f * anim));
        g->fillRectf(0.f, 0.f, l.width, l.height);
    }

    this->updateSubtitle(map);

    Painter p{1.f};
    p.alpha = anim;
    p.text(osu->getLazerFontSemi(), _("Mod Select"), l.title.x, l.title.y + 23.f * u, 31.f * u, TEXT);
    p.text(osu->getLazerFont(), this->shownSubtitle, l.title.x, l.title.y + 42.f * u, 18.f * u, rgb(0xb9c6ca));
}

void ModSelectView::drawPanel(const McRect &box, f32 radius) const {
    const Painter p{1.f};
    const f32 h = box.getHeight();
    const f32 x = box.getX() + M::SHEAR * h * .5f;
    p.shadow(x, box.getY() + 3.f * this->metrics.unit, box.getWidth(), h, radius, LEAN);
    p.box(x, box.getY(), box.getWidth(), h, radius, rgb(0x333c40), LEAN);
    p.fade(x, box.getY(), box.getWidth(), h, radius, rgb(0x2d3539), LEAN, true);
}

void ModSelectView::drawRows() const {
    const M::Layout &l = this->metrics;
    const f32 u = l.unit;
    const Painter p{1.f};
    const std::array<std::string_view, M::ROWS> headings{_("Difficulty Reduction"), _("Difficulty Increase"),
                                                         _("Automation / Conversion")};
    for(size_t i = 0; i < M::ROWS; ++i) {
        this->drawPanel(l.rows[i], 9.f * u);
        p.text(osu->getLazerFontSemi(), headings[i], 40.f * u, l.rows[i].getY() + 21.f * u, 16.2f * u, rgb(0xe6eef0));
    }
}

void ModSelectView::drawStats() const {
    if(this->metrics.gridOnly) return;
    const f32 u = this->metrics.unit;
    this->drawPanel(this->metrics.statRow, 9.f * u);
    const Painter p{1.f};
    for(auto *box : this->statBoxes) {
        box->paint(p, u);
    }
    for(auto *lock : this->locks) {
        lock->paint(u);
    }
}

void ModSelectView::drawSlab() const {
    if(this->metrics.gridOnly) return;
    const M::Layout &l = this->metrics;
    const Painter p{1.f};

    // gray on the left, taking the speed's colour towards the right
    const McRect &box = l.slab;
    const f32 h = box.getHeight(), w = box.getWidth(), radius = 14.f * l.unit;
    const f32 x = box.getX() + M::SHEAR * h * .5f;
    const Color speed = M::speedColour(this->ring->getShownSpeed());
    const auto tint = [](u8 from, u8 to) { return static_cast<u8>(std::lerp((f32)from, (f32)to, .38f) + .5f); };
    p.shadow(x, box.getY() + 3.f * l.unit, w, h, radius, LEAN);
    p.box(x, box.getY(), w, h, radius, rgb(0x333c40), LEAN);
    p.fade(x + w * .3f, box.getY(), w * .7f, h, radius, rgb(tint(0x2d, speed.r), tint(0x35, speed.g), tint(0x39, speed.b)),
           LEAN, true);

    this->ring->paint(p);

    const f32 u = l.unit;
    for(size_t i = 0; i < this->presetCount; ++i) {
        this->chips[i]->paint(p, u, this->chipText, this->chipSuffix);
    }
    this->plus->paint(p, u, 0.f, false);
}

void ModSelectView::drawFooter(f32 anim, bool experimentalOn, std::string_view multiplier, Color multiplierColour) {
    const M::Layout &l = this->metrics;
    const f32 u = l.unit;
    Painter p{1.f};
    p.alpha = anim;
    p.box(l.footerBar.getX(), l.footerBar.getY(), l.footerBar.getWidth(), l.footerBar.getHeight(), 0.f, rgb(0x222026));

    this->back->paint(p, u, false);
    this->reset->paint(p, u, false);
    this->experimental->paint(p, u, experimentalOn);
    this->done->paint(p, u, false);

    const f32 size = 18.f * u;
    p.text(osu->getLazerFontSemi(), multiplier, l.done.getX() - 22.f * u,
           l.footerBar.getY() + l.footerBar.getHeight() * .5f + size * .28f, size, multiplierColour, Align::RIGHT);
}

}  // namespace Lazer
