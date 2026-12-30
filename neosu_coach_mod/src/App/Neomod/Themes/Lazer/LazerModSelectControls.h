#pragma once
// The lazer mod selection's stat boxes and speed ring. They show and change values through ModSelectHost.

#include "Themes/Lazer/LazerModSelectMath.h"
#include "Themes/Lazer/LazerPainter.h"

#include "AnimationHandler.h"
#include "CBaseUIElement.h"

#include <string>
#include <vector>

namespace Lazer {

enum class Stat : u8 { BPM, LENGTH, CS, AR, OD, HP };

// what the boxes and the ring show
struct ModSelectValues {
    // CS, AR, OD or HP, with the mods, the speed and the override
    struct Difficulty {
        f32 shown{0.f};
        bool overridden{false};
        bool fine{false};  // the override has hundredths
        bool enabled{false};
        bool locked{false};
    };

    bool hasMap{false};
    i32 bpm{0};
    i32 lengthSeconds{0};
    f32 speed{1.f};
    bool speedEnabled{false};
    f32 beatPhase{-1.f};  // how far into the beat of the playing music, -1 for no pulse
    std::array<Difficulty, 4> difficulty{};
};

class ModSelectHost {
   public:
    [[nodiscard]] virtual ModSelectValues getLazerValues() const = 0;
    // what a drag or an arrow key starts from: the override, else the map's value with the mods
    [[nodiscard]] virtual f32 getOverrideStart(Stat stat) const = 0;
    virtual void setOverride(Stat stat, f32 value) = 0;
    virtual bool clearOverride(Stat stat) = 0;  // false if there was nothing to clear
    virtual void toggleLock(Stat stat) = 0;
    virtual void setSpeed(f32 speed) = 0;
    // a chip: its speed, or 1x again if that is the present one
    virtual void applySpeedPreset(f32 speed) = 0;
    virtual void saveCurrentSpeedPreset() = 0;
    virtual void removeSpeedPreset(f32 speed) = 0;
    // once a drag or a key press is over, for the room
    virtual void finishChange() = 0;

   protected:
    ~ModSelectHost() = default;
};

// BPM and LENGTH only show. The others are dragged up and down, and a right click gives the map's value back.
class StatBox final : public CBaseUIElement {
    NOCOPY_NOMOVE(StatBox)
   public:
    StatBox(ModSelectHost *host, const ModSelectValues *values, Stat stat, std::string name);
    ~StatBox() override = default;

    void draw() override {}
    void paint(const Draw::Painter &painter, f32 unit);

    void updateInput(CBaseUIEventCtx &c) override;
    void onKeyDown(KeyboardEvent &e) override;
    [[nodiscard]] std::optional<CURSORTYPE> getCursorShape() override;

   private:
    void onMouseDownInside(MouseButtonFlags buttons) override;
    void onMouseUpInside(MouseButtonFlags buttons) override;
    void onMouseUpOutside(MouseButtonFlags buttons) override;
    void onCapturedMouseMove() override;
    void onMouseCancel() override;

    [[nodiscard]] bool isEditable() const;
    void drag();
    void endDrag();

    ModSelectHost *host;
    const ModSelectValues *values;
    Stat stat;

    f32 unit{1.f};
    bool dragging{false};
    bool moved{false};
    f32 startY{0.f};
    f32 startValue{0.f};
    f32 sent{-1.f};

    std::string text;
    i64 textKey{-1};
};

// the lock of the AR and OD boxes
class StatLock final : public CBaseUIElement {
    NOCOPY_NOMOVE(StatLock)
   public:
    StatLock(ModSelectHost *host, const ModSelectValues *values, Stat stat, std::string name);
    ~StatLock() override = default;

    void draw() override {}
    void paint(f32 unit);

    void updateInput(CBaseUIEventCtx &c) override;

   private:
    void onMouseUpInside(MouseButtonFlags buttons) override;

    ModSelectHost *host;
    const ModSelectValues *values;
    Stat stat;
};

// a saved speed under the ring (left click uses it, right click removes it), or the "+" which saves the present one
class PresetChip final : public CBaseUIElement {
    NOCOPY_NOMOVE(PresetChip)
   public:
    PresetChip(ModSelectHost *host, const ModSelectValues *values, bool save, std::string name);
    ~PresetChip() override = default;

    void setPreset(f32 speed);
    // for the "+": how many are saved, and whether the present speed is one of them
    void setSaved(size_t count, bool present) {
        this->savedCount = count;
        this->presentSaved = present;
    }
    // enables or disables it according to the values
    void refresh();

    void draw() override {}
    void paint(const Draw::Painter &painter, f32 unit, f32 textSize, bool suffix);

    void updateInput(CBaseUIEventCtx &c) override;

   private:
    void onMouseInside() override;
    void onMouseUpInside(MouseButtonFlags buttons) override;

    ModSelectHost *host;
    const ModSelectValues *values;
    bool save;

    f32 speed{1.f};
    std::string text;  // "1.2x"
    size_t savedCount{0};
    bool presentSaved{false};
};

class SpeedRing final : public CBaseUIElement {
    NOCOPY_NOMOVE(SpeedRing)
   public:
    SpeedRing(ModSelectHost *host, const ModSelectValues *values);
    ~SpeedRing() override = default;

    void layout(const ModSelectMath::Layout &l);
    void setPresets(std::span<const f32> speeds);
    // the next paint takes the speed as it is, without easing to it
    void reset() { this->first = true; }
    // the speed the knob is at
    [[nodiscard]] f32 getShownSpeed() const { return this->shown; }

    void draw() override {}
    void paint(const Draw::Painter &painter);

    void onKeyDown(KeyboardEvent &e) override;

   private:
    void onMouseDownInside(MouseButtonFlags buttons) override;
    void onMouseUpInside(MouseButtonFlags buttons) override;
    void onMouseUpOutside(MouseButtonFlags buttons) override;
    void onCapturedMouseMove() override;
    void onMouseCancel() override;

    [[nodiscard]] f32 mouseAngle() const;
    void dragTo(f32 speed);
    void endDrag();
    void build();

    ModSelectHost *host;
    const ModSelectValues *values;

    ModSelectMath::Layout metrics{};
    std::vector<f32> presets;

    bool dragging{false};
    bool changed{false};
    f32 dragSpeed{1.f};

    AnimFloat shown{1.f};
    f32 target{1.f};
    bool first{true};

    // rebuilt only when what they show changes
    Draw::Mesh wave, track, knob;  // the wave is the played part again, for the beat pulse
    f32 builtSpeed{-1.f};
    bool builtEnabled{true};
    bool dirty{true};

    std::string number, bpm;
    f32 numberSpeed{-1.f};
    i32 bpmValue{-1};
};

}  // namespace Lazer
