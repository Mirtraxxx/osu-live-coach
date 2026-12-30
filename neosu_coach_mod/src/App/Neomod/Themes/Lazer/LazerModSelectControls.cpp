#include "Themes/Lazer/LazerModSelectControls.h"

#include "Engine.h"
#include "Environment.h"
#include "Font.h"
#include "Graphics.h"
#include "Icons.h"
#include "Keyboard.h"
#include "KeyboardEvent.h"
#include "Mouse.h"
#include "Osu.h"
#include "Paths.h"
#include "ResourceManager.h"
#include "Skin.h"
#include "SoundEngine.h"
#include "SpeedPresets.h"
#include "TooltipOverlay.h"
#include "UI.h"
#include "UniString.h"
#include "i18n.h"

#include <fmt/format.h>

#include <iterator>
#include <utility>

namespace Lazer {
namespace M = ModSelectMath;
using Draw::Align;
using Draw::Painter;

namespace {

constexpr f32 LEAN = -M::SHEAR;
constexpr Color TEXT = rgb(0xf2f1f1);
constexpr Color DARK = rgb(0x1c2428);
constexpr Color PANEL = rgb(0x333c40);

// (in the screen's colours, not in linear space, as the design has it)
[[nodiscard]] Color blend(Color a, Color b, f32 t) {
    const auto channel = [t](u8 x, u8 y) { return static_cast<u8>(std::lerp((f32)x, (f32)y, t) + .5f); };
    return rgb(channel(a.r, b.r), channel(a.g, b.g), channel(a.b, b.b));
}

[[nodiscard]] size_t difficultyIndex(Stat stat) { return static_cast<size_t>(stat) - static_cast<size_t>(Stat::CS); }

// The big speed number is far larger than the shared fonts are made for, and would be blurry with them: it has its own,
// made at the size it is shown in.
[[nodiscard]] McFont *numberFont(f32 unit) {
    static constexpr std::array<char32_t, 13> CHARS{U'0', U'1', U'2', U'3', U'4', U'5', U'6',
                                                    U'7', U'8', U'9', U'.', U'x', U'H'};  // (H: to measure)
    static int loadedSize = 0;
    static McFont *font = nullptr;

    const int size = std::clamp((int)std::lround(64.f * unit), 16, 256);
    if(font == nullptr) {
        const bool torus = Environment::fileExists(Mc::Paths::fonts() + "/Torus-SemiBold.otf");
        font = resourceManager->loadFont(torus ? "Torus-SemiBold" : "SourceSansPro-Semibold", "FONT_LAZER_MODSEL_NUMBER",
                                         CHARS, size, true, 96);
        loadedSize = size;
    } else if(size != loadedSize) {
        font->setSize(size);
        font->reload();
        loadedSize = size;
    }
    return font->isReady() ? font : osu->getLazerFontSemi();
}

[[nodiscard]] f32 stepped(f32 value) { return std::round(value * 100.f) / 100.f; }

}  // namespace

// ---- stat boxes

StatBox::StatBox(ModSelectHost *host, const ModSelectValues *values, Stat stat, std::string name)
    : CBaseUIElement(0.f, 0.f, 0.f, 0.f, std::move(name)), host(host), values(values), stat(stat) {
    this->bHandleRightMouse = stat >= Stat::CS;
}

bool StatBox::isEditable() const {
    return this->stat >= Stat::CS && this->values->difficulty[difficultyIndex(this->stat)].enabled;
}

std::optional<CURSORTYPE> StatBox::getCursorShape() {
    if(!this->isEditable()) return std::nullopt;
    return CURSORTYPE::CURSOR_SIZE_V;
}

void StatBox::paint(const Painter &painter, f32 unit) {
    this->unit = unit;
    if(!this->bVisible) return;

    static constexpr std::array<Color, 6> COLOURS{rgb(0x66ccff), rgb(0x66ccff), rgb(0xb2ff66),
                                                  rgb(0xffd966), rgb(0xff9966), rgb(0xff6666)};
    static constexpr std::array<std::string_view, 6> LABELS{"BPM", "LENGTH", "CS", "AR", "OD", "HP"};

    const size_t i = static_cast<size_t>(this->stat);
    const bool difficulty = this->stat >= Stat::CS;
    const ModSelectValues::Difficulty value =
        difficulty ? this->values->difficulty[difficultyIndex(this->stat)] : ModSelectValues::Difficulty{};
    const bool dimmed = difficulty && !value.enabled;

    // format only what changed
    i64 key = -2;
    if(this->values->hasMap) {
        if(this->stat == Stat::BPM) key = this->values->bpm;
        else if(this->stat == Stat::LENGTH) key = this->values->lengthSeconds;
        else key = std::llround(value.shown * 100.f) * 2 + (value.fine ? 1 : 0);
    }
    if(key != this->textKey) {
        this->textKey = key;
        this->text.clear();
        auto out = std::back_inserter(this->text);
        if(!this->values->hasMap) this->text = "-";
        else if(this->stat == Stat::BPM) fmt::format_to(out, "{}", this->values->bpm);
        else if(this->stat == Stat::LENGTH)
            fmt::format_to(out, "{}:{:02}", this->values->lengthSeconds / 60, this->values->lengthSeconds % 60);
        else fmt::format_to(out, "{:.{}f}", value.shown, value.fine ? 2 : 1);
    }

    const McRect &r = this->getRect();
    const f32 x = r.getX(), y = r.getY(), w = r.getWidth(), h = r.getHeight();
    const f32 left = x + M::SHEAR * h * .5f;

    Color colour = COLOURS[i];
    Color fill = blend(DARK, colour, value.overridden ? 1.f : .22f);
    Color border = value.overridden ? blend(colour, Colors::WHITE, .55f) : colour;
    Color label = value.overridden ? DARK : colour;
    Color number = value.overridden ? DARK : TEXT;
    if(dimmed) {
        for(Color *c : {&fill, &border}) *c = blend(*c, PANEL, .6f);
        for(Color *c : {&label, &number}) *c = blend(*c, PANEL, .4f);
    } else if(difficulty && !value.overridden && (this->isMouseInside() || this->dragging)) {
        fill = blend(DARK, colour, .34f);
    }

    painter.bordered(left, y, w, h, 7.f * unit, fill, border, 2.f * unit, LEAN);
    painter.text(osu->getLazerFontSemi(), this->stat == Stat::LENGTH ? std::string_view{_("LENGTH")} : LABELS[i], x + 13.f * unit, y + 22.f * unit, 16.f * unit, label, Align::LEFT,
                 0.f, false);
    painter.text(osu->getLazerFont(), this->text, x + 13.f * unit, y + 47.f * unit, 26.f * unit, number, Align::LEFT,
                 0.f, false);
}

void StatBox::updateInput(CBaseUIEventCtx &c) {
    CBaseUIElement::updateInput(c);
    if(!this->bVisible || this->stat < Stat::CS || (!this->isMouseInside() && !this->dragging)) return;

    TooltipOverlay *tooltip = ui->getTooltipOverlay();
    tooltip->begin();
    switch(this->stat) {
        case Stat::CS:
            tooltip->addLine(std::string{_("Circle Size (higher number = smaller circles).")});
            break;
        case Stat::AR:
            tooltip->addLine(std::string{_("Approach Rate (higher number = faster circles).")});
            break;
        case Stat::OD:
            tooltip->addLine(std::string{_("Overall Difficulty (higher number = harder accuracy).")});
            break;
        default:
            tooltip->addLine(std::string{_("Hit/Health Points (higher number = harder survival).")});
            break;
    }
    if(this->isEditable()) {
        tooltip->addLine(std::string{_("Drag up or down to set your own value.")});
        tooltip->addLine(std::string{_("Right click to go back to the map's value.")});
        tooltip->addLine(std::string{_("Hold [ALT] to slide in 0.01 increments.")});
    }
    tooltip->end();
}

void StatBox::onMouseDownInside(MouseButtonFlags buttons) {
    if(!flags::has<MouseButtonFlags::MF_LEFT>(buttons) || !this->isEditable()) return;
    this->dragging = true;
    this->moved = false;
    this->startY = mouse->getPos().y;
    this->startValue = this->host->getOverrideStart(this->stat);
    this->sent = this->values->difficulty[difficultyIndex(this->stat)].overridden ? this->startValue : -1.f;
    this->lockCapture();
}

void StatBox::drag() {
    const f32 up = (this->startY - mouse->getPos().y) / this->unit;
    // (a click alone sets nothing)
    if(!this->moved && std::abs(up) < 2.f) return;
    this->moved = true;
    const f32 value = M::dragValue(this->startValue, up, keyboard->isAltDown());
    if(value == this->sent || !this->isEditable()) return;
    this->sent = value;
    this->host->setOverride(this->stat, value);
}

void StatBox::endDrag() {
    if(!this->dragging) return;
    this->dragging = false;
    if(this->moved) this->host->finishChange();
}

void StatBox::onCapturedMouseMove() {
    if(this->dragging) this->drag();
}

void StatBox::onMouseUpInside(MouseButtonFlags buttons) {
    if(flags::has<MouseButtonFlags::MF_LEFT>(buttons)) {
        this->onMouseUpOutside(buttons);
    } else if(flags::has<MouseButtonFlags::MF_RIGHT>(buttons) && !this->dragging && this->isEditable() &&
              this->host->clearOverride(this->stat)) {
        soundEngine->play(osu->getSkin()->s_check_off);
        this->host->finishChange();
    }
}

void StatBox::onMouseUpOutside(MouseButtonFlags buttons) {
    if(!flags::has<MouseButtonFlags::MF_LEFT>(buttons) || !this->dragging) return;
    this->drag();
    this->endDrag();
}

void StatBox::onMouseCancel() { this->endDrag(); }

void StatBox::onKeyDown(KeyboardEvent &e) {
    if(!this->bVisible || !this->isEditable() || !this->isMouseInside()) return;
    if(!(e == KEY_LEFT) && !(e == KEY_RIGHT)) return;

    const f32 step = keyboard->isAltDown() ? .01f : .1f;
    const f32 from = this->host->getOverrideStart(this->stat);
    this->host->setOverride(this->stat,
                            std::clamp(stepped(from + (e == KEY_LEFT ? -step : step)), 0.f, M::STAT_MAX));
    this->host->finishChange();
    e.consume();
}

// ---- lock

StatLock::StatLock(ModSelectHost *host, const ModSelectValues *values, Stat stat, std::string name)
    : CBaseUIElement(0.f, 0.f, 0.f, 0.f, std::move(name)), host(host), values(values), stat(stat) {}

void StatLock::paint(f32 unit) {
    if(!this->bVisible) return;

    static const std::string LOCKED = UniString::to_utf8(std::u32string_view{U"\uf023", 1});
    static const std::string UNLOCKED = UniString::to_utf8(std::u32string_view{U"\uf09c", 1});

    const auto &value = this->values->difficulty[difficultyIndex(this->stat)];
    const std::string_view glyph = value.locked ? LOCKED : UNLOCKED;
    Color colour = value.overridden ? DARK : TEXT;
    f32 alpha = value.locked ? 1.f : (this->isMouseInside() ? .9f : .6f);
    if(!value.enabled) alpha = .25f;

    McFont *font = osu->getFontIcons();
    const f32 scale = 13.f * unit / font->getHeight();
    const vec2 centre = this->getPos() + this->getSize() * .5f;
    g->setColor(Draw::faded(colour, alpha));
    Draw::pushPlaced(scale, scale,
                     {centre.x - font->getStringWidth(glyph) * scale * .5f, centre.y + font->getHeight() * scale * .4f});
    g->drawString(font, glyph);
    g->popTransform();
}

void StatLock::updateInput(CBaseUIEventCtx &c) {
    CBaseUIElement::updateInput(c);
    if(!this->bVisible || !this->isMouseInside()) return;

    TooltipOverlay *tooltip = ui->getTooltipOverlay();
    tooltip->begin();
    tooltip->addLine(std::string{this->values->difficulty[difficultyIndex(this->stat)].locked
                                     ? _("Locked: this value stays the same at any speed. Click to unlock.")
                                     : _("Lock: keep this value the same at any speed.")});
    tooltip->end();
}

void StatLock::onMouseUpInside(MouseButtonFlags buttons) {
    if(!flags::has<MouseButtonFlags::MF_LEFT>(buttons)) return;
    if(this->values->difficulty[difficultyIndex(this->stat)].enabled) this->host->toggleLock(this->stat);
}

// ---- preset chips

PresetChip::PresetChip(ModSelectHost *host, const ModSelectValues *values, bool save, std::string name)
    : CBaseUIElement(0.f, 0.f, 0.f, 0.f, std::move(name)), host(host), values(values), save(save) {
    this->bHandleRightMouse = !save;
}

void PresetChip::setPreset(f32 speed) {
    this->speed = speed;
    this->text = SpeedPresets::formatPreset(speed);
}

void PresetChip::refresh() {
    bool enabled = this->values->speedEnabled;
    if(this->save) {
        // (the console can set speeds which can't be saved)
        enabled = enabled && !this->presentSaved && this->savedCount < M::MAX_CHIPS &&
                  SpeedPresets::normalizeSpeed(this->values->speed) > 0.f;
    }
    if(enabled != this->isEnabled()) this->setEnabled(enabled);
}

void PresetChip::paint(const Painter &painter, f32 unit, f32 textSize, bool suffix) {
    if(!this->bVisible) return;

    const McRect &r = this->getRect();
    const f32 w = r.getWidth(), h = r.getHeight();
    const bool active = !this->save && std::abs(this->speed - this->values->speed) <= SpeedPresets::MATCH_EPS;
    const bool hover = this->isEnabled() && this->isMouseInside();

    Painter p = painter;
    // (the "+" fades as in the design, the chips less so that their speeds stay readable)
    if(!this->isEnabled()) p.alpha *= this->save ? .35f : .45f;

    Color fill = hover ? rgb(0x56646a) : rgb(0x434f54);
    if(active) {
        fill = M::speedColour(this->speed);
        if(hover) fill = blend(fill, Colors::WHITE, .25f);
    }
    p.box(r.getX() + M::SHEAR * h * .5f, r.getY(), w, h, 7.f * unit, fill, LEAN);

    std::string_view label = this->save ? std::string_view{"+"} : std::string_view{this->text};
    if(!this->save && !suffix && label.ends_with('x')) label.remove_suffix(1);
    const f32 size = this->save ? 20.f * unit : textSize * 1.12f;
    p.text(osu->getLazerFontSemi(), label, r.getX() + w * .5f, r.getY() + h * .5f + size * .28f, size,
           active ? DARK : TEXT, Align::CENTER, 0.f, false);
}

void PresetChip::updateInput(CBaseUIEventCtx &c) {
    CBaseUIElement::updateInput(c);
    // (also while disabled, to say why)
    if(!this->bVisible || !this->getRect().contains(mouse->getPos())) return;

    TooltipOverlay *tooltip = ui->getTooltipOverlay();
    tooltip->begin();
    if(!this->values->speedEnabled) {
        tooltip->addLine(std::string{_("You can't change the speed here.")});
    } else if(!this->save) {
        tooltip->addLine(std::string{_("Left click: use this speed (again for 1x).")});
        tooltip->addLine(std::string{_("Right click: remove it.")});
    } else {
        const std::string present = SpeedPresets::formatPreset(this->values->speed);
        if(this->presentSaved) {
            tooltip->addLine(tformat("{:s} is already saved.", present));
        } else if(this->savedCount >= M::MAX_CHIPS) {
            tooltip->addLine(std::string{_("12 speeds are saved. Right click one to remove it.")});
        } else {
            tooltip->addLine(tformat("Save {:s} as a preset.", present));
        }
    }
    tooltip->end();
}

void PresetChip::onMouseInside() {
    if(this->isEnabled()) soundEngine->play(osu->getSkin()->s_hover_button);
}

void PresetChip::onMouseUpInside(MouseButtonFlags buttons) {
    if(!this->isEnabled()) return;
    if(flags::has<MouseButtonFlags::MF_LEFT>(buttons)) {
        soundEngine->play(osu->getSkin()->s_click_button);
        if(this->save) {
            this->host->saveCurrentSpeedPreset();
        } else {
            this->host->applySpeedPreset(this->speed);
        }
    } else if(flags::has<MouseButtonFlags::MF_RIGHT>(buttons) && !this->save) {
        soundEngine->play(osu->getSkin()->s_check_off);
        this->host->removeSpeedPreset(this->speed);
    }
}

// ---- speed ring

SpeedRing::SpeedRing(ModSelectHost *host, const ModSelectValues *values)
    : CBaseUIElement(0.f, 0.f, 0.f, 0.f, std::string{"modsel_ring"}), host(host), values(values) {
    this->bHandleRightMouse = true;
    this->presets.reserve(M::MAX_CHIPS);
}

void SpeedRing::layout(const M::Layout &l) {
    this->metrics = l;
    this->dirty = true;
}

void SpeedRing::setPresets(std::span<const f32> speeds) {
    this->presets.assign(speeds.begin(), speeds.end());
    this->dirty = true;
}

f32 SpeedRing::mouseAngle() const {
    const vec2 d = mouse->getPos() - this->metrics.ringCenter;
    return std::atan2(d.x, -d.y);
}

void SpeedRing::onMouseDownInside(MouseButtonFlags buttons) {
    if(!flags::has<MouseButtonFlags::MF_LEFT>(buttons) || !this->values->speedEnabled) return;

    // only the track takes it: not the middle, nor the gap at the bottom
    const vec2 d = mouse->getPos() - this->metrics.ringCenter;
    const f32 distance = std::hypot(d.x, d.y);
    const f32 reach = this->metrics.knobRadius + 4.f * this->metrics.unit;
    const f32 angle = this->mouseAngle();
    const f32 cap = this->metrics.ringStroke * .5f / this->metrics.ringRadius;
    if(std::abs(distance - this->metrics.ringRadius) > reach || std::abs(angle) > M::RING_SWEEP * .5f + cap) return;

    this->dragging = true;
    this->changed = false;
    this->dragSpeed = this->values->speed;
    this->lockCapture();
    this->dragTo(M::angleToSpeed(angle));
}

void SpeedRing::dragTo(f32 speed) {
    speed = M::snapSpeed(speed, this->presets);
    if(speed == this->dragSpeed || !this->values->speedEnabled) return;
    this->dragSpeed = speed;
    this->changed = true;
    this->host->setSpeed(speed);
}

void SpeedRing::onCapturedMouseMove() {
    if(this->dragging) this->dragTo(M::angleToSpeed(this->mouseAngle(), this->dragSpeed));
}

void SpeedRing::endDrag() {
    if(!this->dragging) return;
    this->dragging = false;
    if(this->changed) this->host->finishChange();
}

void SpeedRing::onMouseUpInside(MouseButtonFlags buttons) {
    if(flags::has<MouseButtonFlags::MF_LEFT>(buttons)) {
        this->onMouseUpOutside(buttons);
    } else if(flags::has<MouseButtonFlags::MF_RIGHT>(buttons) && !this->dragging && this->values->speedEnabled) {
        soundEngine->play(osu->getSkin()->s_check_off);
        this->host->setSpeed(1.f);
        this->host->finishChange();
    }
}

void SpeedRing::onMouseUpOutside(MouseButtonFlags buttons) {
    if(!flags::has<MouseButtonFlags::MF_LEFT>(buttons) || !this->dragging) return;
    this->onCapturedMouseMove();
    this->endDrag();
}

void SpeedRing::onMouseCancel() { this->endDrag(); }

void SpeedRing::onKeyDown(KeyboardEvent &e) {
    if(!this->bVisible || !this->values->speedEnabled || !this->isMouseInside()) return;
    if(!(e == KEY_LEFT) && !(e == KEY_RIGHT)) return;

    const f32 step = keyboard->isAltDown() ? .01f : .05f;
    const f32 speed = stepped(this->values->speed + (e == KEY_LEFT ? -step : step));
    this->host->setSpeed(std::clamp(speed, M::RING_MIN_SPEED, M::RING_MAX_SPEED));
    this->host->finishChange();
    e.consume();
}

void SpeedRing::build() {
    const M::Layout &l = this->metrics;
    const f32 u = l.unit, radius = l.ringRadius, half = l.ringStroke * .5f;
    const vec2 c = l.ringCenter;
    const f32 speed = this->builtSpeed;

    const Color dim = PANEL;
    const auto tone = [&](Color colour) { return this->builtEnabled ? colour : blend(colour, dim, .6f); };
    const Color colour = tone(M::speedColour(speed));
    const Color dark = tone(rgb(0x1c2225));
    const auto at = [&](f32 angle, f32 r) { return c + vec2{std::sin(angle), -std::cos(angle)} * r; };

    constexpr int SEGMENTS = 96;
    constexpr f32 START = -M::RING_SWEEP * .5f, END = M::RING_SWEEP * .5f;
    const f32 to = M::speedToAngle(speed);

    this->track.clear();
    this->track.arc(c, radius - half, radius + half, START, END, dark, SEGMENTS);
    this->track.disc(at(START, radius), half, dark, 32);
    this->track.disc(at(END, radius), half, dark, 32);
    this->track.arc(c, radius - half, radius + half, START, to, colour,
                    std::max(1, (int)(SEGMENTS * (to - START) / M::RING_SWEEP)));
    this->track.disc(at(START, radius), half, colour, 32);
    this->track.disc(at(to, radius), half, colour, 32);
    for(const f32 preset : this->presets) {
        if(preset < M::RING_MIN_SPEED || preset > M::RING_MAX_SPEED) continue;
        this->track.disc(at(M::speedToAngle(preset), radius), 4.5f * u,
                         preset <= speed + .001f ? dark : tone(rgb(0xc9d6da)), 16);
    }

    // (without overlaps, as it's drawn see-through: the caps are half discs)
    constexpr f32 HALF = PI_F;
    this->wave.clear();
    this->wave.arc(c, radius - half, radius + half, START, to, colour,
                   std::max(1, (int)(SEGMENTS * (to - START) / M::RING_SWEEP)));
    this->wave.arc(at(START, radius), 0.f, half, START + HALF, START + 2.f * HALF, colour, 16);
    this->wave.arc(at(to, radius), 0.f, half, to, to + HALF, colour, 16);

    this->knob.clear();
    this->knob.disc(at(to, radius), l.knobRadius, tone(Colors::WHITE), 48);
    this->knob.disc(at(to, radius), l.knobRadius * 12.f / 21.f, colour, 32);
}

void SpeedRing::paint(const Painter &painter) {
    if(!this->bVisible) return;

    const f32 speed = this->dragging ? this->dragSpeed : this->values->speed;
    if(this->first || this->dragging) {
        this->first = false;
        this->target = speed;
        this->shown.stop();
        this->shown = speed;
    } else if(speed != this->target) {
        this->target = speed;
        this->shown.set(speed, .2f, anim::QuadOut);
    }

    if(const f32 knobSpeed = this->shown;
       this->dirty || knobSpeed != this->builtSpeed || this->values->speedEnabled != this->builtEnabled) {
        this->dirty = false;
        this->builtSpeed = knobSpeed;
        this->builtEnabled = this->values->speedEnabled;
        this->build();
    }

    const M::Layout &l = this->metrics;
    const f32 u = l.unit;
    const vec2 c = l.ringCenter;

    // on each beat a wave leaves the ring, from behind the track
    if(this->values->beatPhase >= 0.f) {
        const M::Wave pulse = M::beatWave(this->values->beatPhase);
        this->wave.draw(pulse.opacity, pulse.scale, c);
    }
    this->track.draw();

    static constexpr std::array<std::string_view, 9> LABELS{"0.5", "0.75", "1",    "1.25", "1.5",
                                                            "1.75", "2",   "2.25", "2.5"};
    for(size_t i = 0; i < LABELS.size(); ++i) {
        const f32 angle = M::speedToAngle(M::RING_MIN_SPEED + .25f * (f32)i);
        const vec2 at = c + vec2{std::sin(angle), -std::cos(angle)} * l.labelRadius;
        painter.text(osu->getLazerFontSemi(), LABELS[i], at.x, at.y + 5.f * u, 18.f * u, rgb(0xb9c6ca), Align::CENTER,
                     0.f, false);
    }

    this->knob.draw();

    if(speed != this->numberSpeed) {
        this->numberSpeed = speed;
        this->number.clear();
        fmt::format_to(std::back_inserter(this->number), "{:.2f}", speed);
        if(this->number.back() == '0') this->number.pop_back();
        this->number += 'x';
    }
    if(const i32 value = this->values->hasMap ? this->values->bpm : -2; value != this->bpmValue) {
        this->bpmValue = value;
        this->bpm.clear();
        if(value >= 0) fmt::format_to(std::back_inserter(this->bpm), "{} BPM", value);
    }

    // the decimal point stays where it is, so that the number doesn't move as it changes
    McFont *font = numberFont(u);
    const f32 size = 108.f * u;
    // (centred for the common "1.2x" and "2.5x")
    const f32 whole = (painter.textWidth(font, "1", size) + painter.textWidth(font, "2", size)) * .5f;
    const f32 point = c.x + (whole - painter.textWidth(font, ".0x", size)) * .5f;
    const std::string_view number = this->number;
    const size_t dot = number.find('.');
    const f32 baseline = c.y + 25.f * u;
    painter.text(font, number.substr(0, dot), point, baseline, size, Draw::TEXT_GRADIENT, Align::RIGHT, 0.f, false);
    painter.text(font, number.substr(dot), point, baseline, size, Draw::TEXT_GRADIENT, Align::LEFT, 0.f, false);
    painter.text(osu->getLazerFontSemi(), this->bpm, c.x, c.y + 57.f * u, 25.f * u, rgb(0xd3e0e4), Align::CENTER, 0.f, false);
}

}  // namespace Lazer
