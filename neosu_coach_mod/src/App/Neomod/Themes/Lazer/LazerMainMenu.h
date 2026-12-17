#pragma once

#include "CBaseUIEventCtx.h"
#include "Themes/Lazer/LazerButtonSystem.h"
#include "Themes/Lazer/LazerOsuLogo.h"

#include <string>

class LazerMainMenu {
   public:
    LazerMainMenu();

    void update(CBaseUIEventCtx &c);
    void draw();
    void onBeat(bool isKiai);

   private:
    void drawSideFlashes(float w, float h);
    void drawTipDisplay(float w, float h);
    void drawSongTicker(float w, float h);

    LazerOsuLogo logo;
    LazerButtonSystem buttons;
    float sideFlashAlpha{0.0f};
    float tipTimer{0.0f};
    int tipIndex{0};
    float logoShiftX{0.0f};
};
