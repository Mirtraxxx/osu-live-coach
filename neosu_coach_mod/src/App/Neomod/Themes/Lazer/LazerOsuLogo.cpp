#include "Themes/Lazer/LazerOsuLogo.h"

#include "Font.h"
#include "Graphics.h"
#include "MusicTrack.h"
#include "Osu.h"
#include "Themes/Lazer/OsuColour.h"
#include "VertexArrayObject.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>

namespace {
constexpr float LAZER_PI = 3.14159265358979323846f;
constexpr float LAZER_TWO_PI = LAZER_PI * 2.0f;

Color lerpColor(Color a, Color b, float t) {
    return rgba(a.Rf() + (b.Rf() - a.Rf()) * t,
                a.Gf() + (b.Gf() - a.Gf()) * t,
                a.Bf() + (b.Bf() - a.Bf()) * t,
                a.Af() + (b.Af() - a.Af()) * t);
}
}  // namespace

LazerOsuLogo::LazerOsuLogo() {
    this->triangles.reserve(28);
    for(int i = 0; i < 28; ++i) {
        Triangle t;
        t.x = (static_cast<float>(std::rand() % 200) / 100.0f) - 1.0f;
        t.y = (static_cast<float>(std::rand() % 200) / 100.0f) - 1.0f;
        t.size = 0.08f + static_cast<float>(std::rand() % 18) * 0.01f;
        t.speed = 0.06f + static_cast<float>(std::rand() % 15) * 0.01f;
        t.alpha = 0.08f + static_cast<float>(std::rand() % 12) * 0.01f;
        this->triangles.push_back(t);
    }
}

void LazerOsuLogo::triggerClick() {
    this->rippleProgress = 0.0f;
    this->beatScale = 1.08f;
}

void LazerOsuLogo::triggerBeat(bool isKiai) {
    this->beatScale = isKiai ? 1.07f : 1.035f;
    if(isKiai) {
        this->kiaiFlash = 0.45f;
        this->impactRingProgress = 0.0f;
    }

    // Fallback pulse when audio backend uses a decoding mixer (e.g. ASIO/WASAPI) without live FFT
    float maxBin = 0.0f;
    for(float b : this->visBins) maxBin = std::max(maxBin, b);
    if(maxBin < 0.02f) {
        const float amp = isKiai ? 0.55f : 0.30f;
        for(int i = 0; i < VIS_BARS; ++i) {
            const float phase = LAZER_TWO_PI * static_cast<float>(i) / static_cast<float>(VIS_BARS);
            const float wave = 0.5f + 0.5f * std::sin(phase * 3.0f + this->rotation * 4.0f);
            this->visBins[i] = std::max(this->visBins[i], amp * (0.35f + 0.65f * wave));
        }
    }
}

void LazerOsuLogo::updateVisualisation(float dt) {
    const float dtMs = dt * 1000.0f;
    const float decay = DECAY_PER_MS * dtMs;
    for(float &b : this->visBins) {
        b = std::max(0.0f, b - decay);
    }

    this->visUpdateAccumMs += dtMs;
    if(this->visUpdateAccumMs < TIME_BETWEEN_UPDATES_MS) return;
    this->visUpdateAccumMs = std::fmod(this->visUpdateAccumMs, TIME_BETWEEN_UPDATES_MS);

    float fft[256]{};
    if(osu && osu->getMusicTrack() && osu->getMusicTrack()->getSpectrum(fft)) {
        for(int i = 0; i < VIS_BARS; ++i) {
            const int fftIdx = (i * 128) / VIS_BARS;
            const float val = std::clamp(fft[fftIdx] * 2.5f, 0.0f, 1.0f);
            if(val > this->visBins[i]) {
                this->visBins[i] = val;
            }
        }
    }
}

void LazerOsuLogo::update(float dt, vec2 /*center*/, float /*baseRadius*/, bool isHovered) {
    this->updateVisualisation(dt);

    const float targetHover = isHovered ? 1.06f : 1.0f;
    this->hoverScale += (targetHover - this->hoverScale) * std::min(1.0f, dt * 12.0f);
    this->beatScale += (1.0f - this->beatScale) * std::min(1.0f, dt * 10.0f);

    if(this->rippleProgress < 1.0f) {
        this->rippleProgress = std::min(1.0f, this->rippleProgress + dt * 1.8f);
    }
    if(this->impactRingProgress < 1.0f) {
        this->impactRingProgress = std::min(1.0f, this->impactRingProgress + dt * 1.4f);
    }
    if(this->kiaiFlash > 0.0f) {
        this->kiaiFlash = std::max(0.0f, this->kiaiFlash - dt * 2.2f);
    }

    this->rotation += dt * 0.05f;
    for(auto &t : this->triangles) {
        t.y -= t.speed * dt;
        if(t.y < -1.1f) {
            t.y = 1.1f;
            t.x = (static_cast<float>(std::rand() % 200) / 100.0f) - 1.0f;
        }
    }
}

void LazerOsuLogo::drawDisc(vec2 center, float radius, float alpha) {
    auto vao = VertexArrayObject::temp(DrawPrimitive::TRIANGLES);
    const int segs = 64;
    const Color topCol = Color(Lazer::OsuColour::Pink).setA(alpha);
    const Color botCol = Color(Lazer::OsuColour::PinkDark).setA(alpha);

    for(int i = 0; i < segs; ++i) {
        const float a0 = LAZER_TWO_PI * static_cast<float>(i) / segs;
        const float a1 = LAZER_TWO_PI * static_cast<float>(i + 1) / segs;
        const vec2 p0 = center + vec2(std::cos(a0), std::sin(a0)) * radius;
        const vec2 p1 = center + vec2(std::cos(a1), std::sin(a1)) * radius;

        const float t0 = 0.5f + 0.5f * std::sin(a0);
        const float t1 = 0.5f + 0.5f * std::sin(a1);
        const Color c0 = lerpColor(topCol, botCol, t0);
        const Color c1 = lerpColor(topCol, botCol, t1);
        const Color cc = lerpColor(topCol, botCol, 0.5f);

        vao->addVertex(center.x, center.y, 0.0f);
        vao->addColor(cc);
        vao->addVertex(p0.x, p0.y, 0.0f);
        vao->addColor(c0);
        vao->addVertex(p1.x, p1.y, 0.0f);
        vao->addColor(c1);
    }

    // Crisp white outer border ring (~6% of radius)
    const float innerR = radius * 0.94f;
    const Color borderCol = rgba(1.0f, 1.0f, 1.0f, alpha);
    for(int i = 0; i < segs; ++i) {
        const float a0 = LAZER_TWO_PI * static_cast<float>(i) / segs;
        const float a1 = LAZER_TWO_PI * static_cast<float>(i + 1) / segs;
        const vec2 d0(std::cos(a0), std::sin(a0));
        const vec2 d1(std::cos(a1), std::sin(a1));
        const vec2 i0 = center + d0 * innerR;
        const vec2 i1 = center + d1 * innerR;
        const vec2 o0 = center + d0 * radius;
        const vec2 o1 = center + d1 * radius;

        vao->addVertex(i0.x, i0.y, 0.0f);
        vao->addColor(borderCol);
        vao->addVertex(i1.x, i1.y, 0.0f);
        vao->addColor(borderCol);
        vao->addVertex(o1.x, o1.y, 0.0f);
        vao->addColor(borderCol);

        vao->addVertex(i0.x, i0.y, 0.0f);
        vao->addColor(borderCol);
        vao->addVertex(o1.x, o1.y, 0.0f);
        vao->addColor(borderCol);
        vao->addVertex(o0.x, o0.y, 0.0f);
        vao->addColor(borderCol);
    }

    g->drawVAO(vao.get());
}

void LazerOsuLogo::drawTriangles(vec2 center, float radius, float alpha) {
    auto vao = VertexArrayObject::temp(DrawPrimitive::TRIANGLES);
    for(const auto &t : this->triangles) {
        const float px = center.x + t.x * radius * 0.75f;
        const float py = center.y + t.y * radius * 0.75f;
        const float dist = std::hypot(px - center.x, py - center.y);
        if(dist > radius * 0.85f) continue;

        const float s = t.size * radius;
        const Color c = Color(Lazer::OsuColour::PinkLighter).setA(t.alpha * alpha);
        vao->addVertex(px, py - s, 0.0f);
        vao->addColor(c);
        vao->addVertex(px - s * 0.866f, py + s * 0.5f, 0.0f);
        vao->addColor(c);
        vao->addVertex(px + s * 0.866f, py + s * 0.5f, 0.0f);
        vao->addColor(c);
    }
    g->drawVAO(vao.get());
}

void LazerOsuLogo::drawVisualisation(vec2 center, float radius, float alpha) {
    auto vao = VertexArrayObject::temp(DrawPrimitive::TRIANGLES);
    const Color barCol = rgba(1.0f, 1.0f, 1.0f, 0.20f * alpha);
    const float barWidth = (LAZER_TWO_PI * radius) / static_cast<float>(VIS_BARS) * 0.55f;

    for(int r = 0; r < VIS_ROUNDS; ++r) {
        const float roundOffset = LAZER_TWO_PI * static_cast<float>(r) / static_cast<float>(VIS_ROUNDS);
        for(int i = 0; i < VIS_BARS; ++i) {
            const float val = this->visBins[i];
            if(val <= 0.005f) continue;

            const float angle = this->rotation + roundOffset + LAZER_TWO_PI * static_cast<float>(i) / static_cast<float>(VIS_BARS);
            const vec2 dir(std::cos(angle), std::sin(angle));
            const vec2 perp(-dir.y, dir.x);
            const float len = val * radius * 0.42f;

            const vec2 inner0 = center + dir * radius - perp * (barWidth * 0.5f);
            const vec2 inner1 = center + dir * radius + perp * (barWidth * 0.5f);
            const vec2 outer0 = center + dir * (radius + len) - perp * (barWidth * 0.5f);
            const vec2 outer1 = center + dir * (radius + len) + perp * (barWidth * 0.5f);

            vao->addVertex(inner0.x, inner0.y, 0.0f);
            vao->addColor(barCol);
            vao->addVertex(inner1.x, inner1.y, 0.0f);
            vao->addColor(barCol);
            vao->addVertex(outer1.x, outer1.y, 0.0f);
            vao->addColor(barCol);

            vao->addVertex(inner0.x, inner0.y, 0.0f);
            vao->addColor(barCol);
            vao->addVertex(outer1.x, outer1.y, 0.0f);
            vao->addColor(barCol);
            vao->addVertex(outer0.x, outer0.y, 0.0f);
            vao->addColor(barCol);
        }
    }
    g->setBlendMode(DrawBlendMode::ADDITIVE);
    g->drawVAO(vao.get());
    g->setBlendMode(DrawBlendMode::ALPHA);
}

void LazerOsuLogo::drawRings(vec2 center, float radius, float alpha) {
    auto drawRing = [&](float progress, float maxExpand, float thickness, Color col) {
        if(progress >= 1.0f) return;
        const float r = radius + progress * maxExpand;
        const float a = (1.0f - progress) * alpha;
        const Color c = col.setA(a);
        auto vao = VertexArrayObject::temp(DrawPrimitive::TRIANGLES);
        const int segs = 48;
        for(int i = 0; i < segs; ++i) {
            const float a0 = LAZER_TWO_PI * static_cast<float>(i) / segs;
            const float a1 = LAZER_TWO_PI * static_cast<float>(i + 1) / segs;
            const vec2 d0(std::cos(a0), std::sin(a0));
            const vec2 d1(std::cos(a1), std::sin(a1));
            const vec2 i0 = center + d0 * r;
            const vec2 i1 = center + d1 * r;
            const vec2 o0 = center + d0 * (r + thickness);
            const vec2 o1 = center + d1 * (r + thickness);

            vao->addVertex(i0.x, i0.y, 0.0f);
            vao->addColor(c);
            vao->addVertex(i1.x, i1.y, 0.0f);
            vao->addColor(c);
            vao->addVertex(o1.x, o1.y, 0.0f);
            vao->addColor(c);

            vao->addVertex(i0.x, i0.y, 0.0f);
            vao->addColor(c);
            vao->addVertex(o1.x, o1.y, 0.0f);
            vao->addColor(c);
            vao->addVertex(o0.x, o0.y, 0.0f);
            vao->addColor(c);
        }
        g->drawVAO(vao.get());
    };

    drawRing(this->rippleProgress, radius * 0.45f, 4.0f, Lazer::OsuColour::PinkLighter);
    drawRing(this->impactRingProgress, radius * 0.65f, 6.0f, Lazer::OsuColour::PinkLight);
}

void LazerOsuLogo::draw(vec2 center, float baseRadius, float alpha) {
    const float r = baseRadius * this->hoverScale * this->beatScale;

    this->drawVisualisation(center, r, alpha);
    this->drawDisc(center, r, alpha);
    this->drawTriangles(center, r, alpha);
    this->drawRings(center, r, alpha);

    if(this->kiaiFlash > 0.01f) {
        this->drawDisc(center, r, this->kiaiFlash * alpha);
    }

    McFont *font = osu->getTitleFont();
    if(font) {
        const char *text = "osu!";
        const float tw = font->getStringWidth(text);
        const float th = font->getHeight();
        const float scale = (th > 0.0f) ? (r * 0.48f / th) : 1.0f;
        g->setColor(Color(Lazer::OsuColour::GrayF).setA(alpha));
        g->pushTransform();
        g->scale(scale, scale);
        g->translate(center.x - (tw * scale) * 0.5f, center.y + (th * scale) * 0.35f);
        g->drawString(font, text);
        g->popTransform();
    }
}
