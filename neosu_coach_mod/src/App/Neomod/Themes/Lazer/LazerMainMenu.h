#pragma once

#include "CBaseUIEventCtx.h"
#include "Themes/Lazer/LazerButtonSystem.h"
#include "Themes/Lazer/LazerOsuLogo.h"
#include "Themes/Lazer/LazerSkippedInput.h"
#include "types.h"

#include <string>
#include <vector>

class Image;

class LazerMainMenu {
   public:
    LazerMainMenu();

    void update(CBaseUIEventCtx &c);
    void tickIfSkipped();
    void draw();
    void onBeat(bool isKiai);
    bool isInInitialState() const { return this->buttons.getState() == LazerButtonSystem::State::Initial; }
    void stepBack();
    void activate();

   private:
    void step(CBaseUIEventCtx &c);

    struct FountainStar {
        float x{0.0f};
        float y{0.0f};
        float vx{0.0f};
        float vy{0.0f};
        float rot{0.0f};
        float vrot{0.0f};
        float scale{1.0f};
        float alpha{1.0f};
    };

    void drawBackground(float w, float h);
    void drawFountains(float w, float h);
    void drawSideFlashes(float w, float h);
    void drawTipDisplay(float w, float h);
    void drawSongTicker(float w, float h);

    LazerOsuLogo logo;
    LazerButtonSystem buttons;
    std::vector<FountainStar> fountainStars;
    Image *fallbackBg{nullptr};
    Image *fountainStarImg{nullptr};
    bool assetsRequested{false};
    float bgDim{1.0f};
    float logoRadiusAnim{0.0f};
    float sideFlashAlpha{0.0f};
    float tipTimer{0.0f};
    int tipIndex{0};
    float logoShiftX{0.0f};
    Lazer::SkippedInput skippedInput;
};
