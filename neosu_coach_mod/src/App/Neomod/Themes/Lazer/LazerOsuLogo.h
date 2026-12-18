#pragma once

#include "Color.h"
#include "Vectors.h"
#include "types.h"

#include <array>
#include <vector>

class Image;

class LazerOsuLogo {
   public:
    static constexpr int VIS_BARS = 200;
    static constexpr int VIS_ROUNDS = 5;
    static constexpr float DECAY_PER_MS = 0.0024f;
    static constexpr float TIME_BETWEEN_UPDATES_MS = 50.0f;
    static constexpr float SCALE_ADJUST = 0.94f;

    LazerOsuLogo();
    void update(float dt, vec2 center, float baseRadius, bool isHovered);
    void drawVisualisation(vec2 center, float baseRadius, float alpha = 1.0f);
    void draw(vec2 center, float baseRadius, float alpha = 1.0f);
    void triggerClick();
    void triggerBeat(bool isKiai);
    void triggerImpact();

   private:
    struct Triangle {
        float x{0.0f};
        float y{0.0f};
        float size{20.0f};
        float speed{20.0f};
        float alpha{0.15f};
    };

    void updateVisualisation(float dt);
    void drawDisc(vec2 center, float radius, float alpha);
    void drawTriangles(vec2 center, float radius, float alpha);
    void drawRings(vec2 center, float radius, float alpha);

    std::array<float, VIS_BARS> visBins{};
    std::vector<Triangle> triangles;
    Image *logoImg{nullptr};
    bool logoImgRequested{false};
    int indexOffset{0};
    bool kiaiActive{false};
    float visUpdateAccumMs{0.0f};
    float visualizerAlpha{0.5f};
    float beatScale{1.0f};
    float hoverScale{1.0f};
    float rippleProgress{1.0f};
    float kiaiFlash{0.0f};
    float clickFlash{0.0f};
    float impactRingProgress{1.0f};
    float rotation{0.0f};
};
