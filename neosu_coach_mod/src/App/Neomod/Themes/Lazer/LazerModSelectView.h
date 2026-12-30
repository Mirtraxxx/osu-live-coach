#pragma once
// The lazer mod selection screen's backdrop, panels, stat boxes, speed ring and footer. ModSelector owns the state
// and the mod buttons.

#include "Themes/Lazer/LazerModSelectControls.h"
#include "Themes/Lazer/LazerModSelectMath.h"

#include "CBaseUIContainer.h"
#include "Color.h"

#include <string>
#include <string_view>

class CBaseUIButton;
class DatabaseBeatmap;

namespace Lazer {

class ModSelectView final : public CBaseUIContainer {
    NOCOPY_NOMOVE(ModSelectView)
   public:
    class FooterButton;
    enum class FooterKind : u8 { BACK, RESET, EXPERIMENTAL, DONE };

    explicit ModSelectView(ModSelectHost *host);
    ~ModSelectView() override = default;

    void layout(const ModSelectMath::Layout &l);
    [[nodiscard]] const ModSelectMath::Layout &getLayout() const { return this->metrics; }

    [[nodiscard]] CBaseUIButton *getButton(FooterKind kind) const;

    // reads what the stat boxes and the ring show
    void refresh();
    void setSpeedPresets(std::span<const f32> speeds);
    void onOpen();

    // the gray layer over the map's background, and the title, by how far the screen has opened
    void drawBackdrop(f32 anim, const DatabaseBeatmap *map);
    // the three rows of mods, without the buttons themselves
    void drawRows() const;
    // the stat boxes under the rows
    void drawStats() const;
    // the panel on the right, with the speed ring and the preset chips
    void drawSlab() const;
    void drawFooter(f32 anim, bool experimentalOn, std::string_view multiplier, Color multiplierColour);

   private:
    void drawPanel(const McRect &box, f32 radius) const;
    void updateSubtitle(const DatabaseBeatmap *map);
    void layoutPresets();
    void refreshPresets();

    ModSelectMath::Layout metrics{};
    ModSelectHost *host;
    ModSelectValues values{};
    std::array<StatBox *, ModSelectMath::STATS> statBoxes{};
    std::array<StatLock *, 2> locks{};  // AR, OD
    SpeedRing *ring{nullptr};
    std::array<PresetChip *, ModSelectMath::MAX_CHIPS> chips{};
    PresetChip *plus{nullptr};
    std::array<f32, ModSelectMath::MAX_CHIPS> presets{};
    size_t presetCount{0};
    f32 chipText{0.f};
    bool chipSuffix{true};
    FooterButton *back, *reset, *experimental, *done;

    // "artist - title" of the selected map, and as much of it as fits
    std::string subtitle;
    std::string shownSubtitle;
    f32 shownSubtitleUnit{0.f};
};

}  // namespace Lazer
