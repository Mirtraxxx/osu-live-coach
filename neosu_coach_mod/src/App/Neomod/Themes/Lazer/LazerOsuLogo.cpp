#include "LazerOsuLogo.h"

#include "Engine.h"
#include "Graphics.h"
#include "Image.h"
#include "MusicTrack.h"
#include "Osu.h"
#include "ResourceManager.h"
#include "VertexArrayObject.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>

LazerOsuLogo::LazerOsuLogo() {
    this->triangles.reserve(28);
    for(int i = 0; i < 28; i++) {
        Triangle t;
        t.x = (static_cast<float>(std::rand() % 2000) / 1000.0f) - 1.0f;
        t.y = (static_cast<float>(std::rand() % 2000) / 1000.0f) - 1.0f;
        t.size = 0.08f + static_cast<float>(std::rand() % 160) / 1000.0f;
        t.speed = 0.14f + static_cast<float>(std::rand() % 200) / 1000.0f;
        t.alpha = 0.05f + static_cast<float>(std::rand() % 110) / 1000.0f;
        this->triangles.push_back(t);
    }
}

void LazerOsuLogo::triggerClick() {
    this->clickFlash = 0.4f;
    this->beatScale = 0.94f;
}

void LazerOsuLogo::triggerImpact() {
    this->impactRingProgress = 0.0f;
}

void LazerOsuLogo::triggerBeat(bool isKiai) {
    this->kiaiActive = isKiai;
    this->beatScale = isKiai ? 1.055f : 1.028f;
    this->rippleProgress = 0.0f;
    if(isKiai) {
        this->kiaiFlash = 0.2f;
        this->visualizerAlpha = 0.9f;
    }
}

void LazerOsuLogo::updateVisualisation(float dt) {
    const float dtMs = dt * 1000.0f;
    this->visUpdateAccumMs += dtMs;

    const float decayFactor = dtMs * DECAY_PER_MS;
    for(int i = 0; i < VIS_BARS; i++) {
        this->visBins[i] = std::max(0.0f, this->visBins[i] - decayFactor * (this->visBins[i] + 0.03f));
    }

    if(this->visUpdateAccumMs >= TIME_BETWEEN_UPDATES_MS) {
        this->visUpdateAccumMs -= TIME_BETWEEN_UPDATES_MS;
        this->indexOffset = (this->indexOffset + 5) % VIS_BARS;

        const float kiaiMultiplier = this->kiaiActive ? 1.0f : 0.5f;
        std::array<float, VIS_BARS> fft{};
        bool hasFft = false;
        if(osu != nullptr && osu->getMusicTrack() != nullptr && osu->getMusicTrack()->getSpectrum(fft)) {
            for(int i = 0; i < VIS_BARS; i++) {
                if(fft[i] > 0.0001f) {
                    hasFft = true;
                    break;
                }
            }
        }

        const float timeSec = static_cast<float>(engine->getTime());
        for(int i = 0; i < VIS_BARS; i++) {
            float target = 0.0f;
            if(hasFft) {
                target = fft[i] * kiaiMultiplier;
            } else {
                const float wave = 0.5f + 0.5f * std::sin(timeSec * 3.1f + static_cast<float>(i) * 0.21f);
                const float harmonic = 0.5f + 0.5f * std::cos(timeSec * 5.7f + static_cast<float>(i) * 0.47f);
                target = (0.12f + 0.38f * wave * harmonic) * kiaiMultiplier;
            }
            const int idx = (i + this->indexOffset) % VIS_BARS;
            if(target > this->visBins[idx]) {
                this->visBins[idx] = target;
            }
        }
    }
}

void LazerOsuLogo::update(float dt, vec2 /*center*/, float /*baseRadius*/, bool isHovered) {
    if(!this->logoImgRequested) {
        this->logoImgRequested = true;
        this->logoImg = resourceManager->loadImage("lazer_logo.png", "LAZER_LOGO", true);
    }

    const float targetHover = isHovered ? 1.08f : 1.0f;
    this->hoverScale += (targetHover - this->hoverScale) * std::min(1.0f, dt * 12.0f);
    this->beatScale += (1.0f - this->beatScale) * std::min(1.0f, dt * 10.0f);
    this->visualizerAlpha += (0.5f - this->visualizerAlpha) * std::min(1.0f, dt * 4.0f);

    if(this->rippleProgress < 1.0f) {
        this->rippleProgress = std::min(1.0f, this->rippleProgress + dt * 1.4f);
    }
    if(this->impactRingProgress < 1.0f) {
        this->impactRingProgress = std::min(1.0f, this->impactRingProgress + dt * 4.0f); // 250ms
    }
    if(this->kiaiFlash > 0.0f) {
        this->kiaiFlash = std::max(0.0f, this->kiaiFlash - dt * 1.6f);
    }
    if(this->clickFlash > 0.0f) {
        this->clickFlash = std::max(0.0f, this->clickFlash - dt * 2.4f);
    }

    this->rotation += dt * 0.04f;
    const float triBoost = 1.0f + std::max(0.0f, this->beatScale - 1.0f) * 14.0f;
    for(auto &t : this->triangles) {
        t.y -= t.speed * triBoost * dt;
        if(t.y < -1.25f) {
            t.y = 1.25f;
            t.x = (static_cast<float>(std::rand() % 2000) / 1000.0f) - 1.0f;
        }
    }

    this->updateVisualisation(dt);
}

void LazerOsuLogo::drawVisualisation(vec2 center, float radius, float alpha) {
    const float effectiveAlpha = 0.2f * this->visualizerAlpha * alpha;
    if(effectiveAlpha <= 0.001f) return;

    const float diameter = radius * 2.0f;
    const float maxBarLen = 600.0f * (diameter / 1024.0f);
    const int totalSteps = VIS_BARS;
    const float stepAngle = (2.0f * 3.14159265f) / static_cast<float>(totalSteps);

    const Color col = rgba(0xFFFFFF, effectiveAlpha);
    const float halfWidth = 1.25f;
    auto vao = VertexArrayObject::temp(DrawPrimitive::TRIANGLES);

    g->setBlendMode(DrawBlendMode::ADDITIVE);
    for(int r = 0; r < VIS_ROUNDS; r++) {
        const float roundOffset = static_cast<float>(r) * (2.0f * 3.14159265f / static_cast<float>(VIS_ROUNDS));
        for(int i = 0; i < totalSteps; i++) {
            const float amp = this->visBins[(i + r * (VIS_BARS / VIS_ROUNDS)) % VIS_BARS];
            if(amp < 0.002f) continue;
            const float barLen = amp * maxBarLen;
            const float angle = static_cast<float>(i) * stepAngle + roundOffset + this->rotation;
            const float cosA = std::cos(angle);
            const float sinA = std::sin(angle);
            const float nx = -sinA * halfWidth;
            const float ny = cosA * halfWidth;
            const float r0 = radius * SCALE_ADJUST;
            const float r1 = r0 + barLen;

            const float x0 = center.x + cosA * r0;
            const float y0 = center.y + sinA * r0;
            const float x1 = center.x + cosA * r1;
            const float y1 = center.y + sinA * r1;

            vao->addVertex(x0 - nx, y0 - ny, 0.0f);
            vao->addColor(col);
            vao->addVertex(x0 + nx, y0 + ny, 0.0f);
            vao->addColor(col);
            vao->addVertex(x1 + nx, y1 + ny, 0.0f);
            vao->addColor(col);

            vao->addVertex(x0 - nx, y0 - ny, 0.0f);
            vao->addColor(col);
            vao->addVertex(x1 + nx, y1 + ny, 0.0f);
            vao->addColor(col);
            vao->addVertex(x1 - nx, y1 - ny, 0.0f);
            vao->addColor(col);
        }
    }
    g->drawVAO(vao.get());
    g->setBlendMode(DrawBlendMode::ALPHA);
}

void LazerOsuLogo::drawDisc(vec2 center, float radius, float alpha) {
    const float discRadius = radius * SCALE_ADJUST;
    const int segments = 72;
    const Color topCol = rgba(0xFF66AB, alpha);
    const Color botCol = rgba(0xCC5289, alpha);
    auto vao = VertexArrayObject::temp(DrawPrimitive::TRIANGLES);

    for(int i = 0; i < segments; i++) {
        const float a0 = (static_cast<float>(i) / static_cast<float>(segments)) * 2.0f * 3.14159265f;
        const float a1 = (static_cast<float>(i + 1) / static_cast<float>(segments)) * 2.0f * 3.14159265f;
        const float midY = 0.5f * (std::sin(a0) + std::sin(a1));
        const float t = 0.5f * (midY + 1.0f);
        const u8 r = static_cast<u8>(topCol.r + (botCol.r - topCol.r) * t);
        const u8 gCol = static_cast<u8>(topCol.g + (botCol.g - topCol.g) * t);
        const u8 b = static_cast<u8>(topCol.b + (botCol.b - topCol.b) * t);
        const Color segCol = rgba(r, gCol, b, alpha);

        vao->addVertex(center.x, center.y, 0.0f);
        vao->addColor(segCol);
        vao->addVertex(center.x + std::cos(a0) * discRadius, center.y + std::sin(a0) * discRadius, 0.0f);
        vao->addColor(segCol);
        vao->addVertex(center.x + std::cos(a1) * discRadius, center.y + std::sin(a1) * discRadius, 0.0f);
        vao->addColor(segCol);
    }
    g->drawVAO(vao.get());
}

void LazerOsuLogo::drawTriangles(vec2 center, float radius, float alpha) {
    const float discRadius = radius * SCALE_ADJUST;
    auto vao = VertexArrayObject::temp(DrawPrimitive::TRIANGLES);
    for(const auto &t : this->triangles) {
        const float px = center.x + t.x * discRadius * 0.85f;
        const float py = center.y + t.y * discRadius * 0.85f;
        const float dx = px - center.x;
        const float dy = py - center.y;
        const float triHalf = t.size * discRadius;
        if(dx * dx + dy * dy > (discRadius - triHalf * 0.5f) * (discRadius - triHalf * 0.5f)) continue;

        const Color col = rgba(0xB6346F, t.alpha * alpha);
        vao->addVertex(px, py - triHalf, 0.0f);
        vao->addColor(col);
        vao->addVertex(px - triHalf * 0.866f, py + triHalf * 0.5f, 0.0f);
        vao->addColor(col);
        vao->addVertex(px + triHalf * 0.866f, py + triHalf * 0.5f, 0.0f);
        vao->addColor(col);
    }
    g->drawVAO(vao.get());
}

void LazerOsuLogo::drawRings(vec2 center, float radius, float alpha) {
    if(this->impactRingProgress < 1.0f) {
        const float p = this->impactRingProgress;
        const float ease = 1.0f - std::pow(1.0f - p, 3.0f);
        const float ringRadius = radius * (SCALE_ADJUST + (1.12f - SCALE_ADJUST) * ease);
        const float innerRadius = std::max(0.0f, ringRadius - 5.0f);
        const float ringAlpha = (1.0f - p) * alpha;
        const Color col = rgba(0xFFFFFF, ringAlpha);
        const int segs = 64;
        auto vao = VertexArrayObject::temp(DrawPrimitive::TRIANGLES);
        for(int i = 0; i < segs; i++) {
            const float a0 = (static_cast<float>(i) / static_cast<float>(segs)) * 2.0f * 3.14159265f;
            const float a1 = (static_cast<float>(i + 1) / static_cast<float>(segs)) * 2.0f * 3.14159265f;
            const float c0 = std::cos(a0), s0 = std::sin(a0);
            const float c1 = std::cos(a1), s1 = std::sin(a1);

            vao->addVertex(center.x + c0 * innerRadius, center.y + s0 * innerRadius, 0.0f);
            vao->addColor(col);
            vao->addVertex(center.x + c0 * ringRadius, center.y + s0 * ringRadius, 0.0f);
            vao->addColor(col);
            vao->addVertex(center.x + c1 * ringRadius, center.y + s1 * ringRadius, 0.0f);
            vao->addColor(col);

            vao->addVertex(center.x + c0 * innerRadius, center.y + s0 * innerRadius, 0.0f);
            vao->addColor(col);
            vao->addVertex(center.x + c1 * ringRadius, center.y + s1 * ringRadius, 0.0f);
            vao->addColor(col);
            vao->addVertex(center.x + c1 * innerRadius, center.y + s1 * innerRadius, 0.0f);
            vao->addColor(col);
        }
        g->drawVAO(vao.get());
    }
}

void LazerOsuLogo::draw(vec2 center, float baseRadius, float alpha) {
    if(alpha <= 0.001f || baseRadius <= 1.0f) return;

    const float radius = baseRadius * this->hoverScale * this->beatScale;

    // 1. LogoVisualisation (behind disc)
    this->drawVisualisation(center, radius, alpha);

    // 2. Ripple (lazer_logo.png additive)
    if(this->rippleProgress < 1.0f && this->logoImg != nullptr && this->logoImg->isReady()) {
        const float rp = this->rippleProgress;
        const float rippleScale = 1.0f + 0.04f * rp;
        const float rippleAlpha = 0.15f * (1.0f - rp) * alpha;
        const float rDiameter = radius * 2.0f * rippleScale;
        g->setBlendMode(DrawBlendMode::ADDITIVE);
        g->setColor(rgba(0xFFFFFF, rippleAlpha));
        g->pushTransform();
        g->scale(rDiameter / static_cast<float>(this->logoImg->getWidth()),
                 rDiameter / static_cast<float>(this->logoImg->getHeight()));
        g->translate(center.x, center.y);
        g->drawImage(this->logoImg);
        g->popTransform();
        g->setBlendMode(DrawBlendMode::ALPHA);
    }

    // 3. Pink vertical gradient disc (0.94f)
    this->drawDisc(center, radius, alpha);

    // 4. TrianglesV2 inside disc
    this->drawTriangles(center, radius, alpha);

    // 5. Flash layer (additive white on click / kiai beat)
    const float totalFlash = std::min(1.0f, this->clickFlash + this->kiaiFlash);
    if(totalFlash > 0.001f) {
        const float discRadius = radius * SCALE_ADJUST;
        const Color col = rgba(0xFFFFFF, totalFlash * alpha);
        g->setBlendMode(DrawBlendMode::ADDITIVE);
        auto vao = VertexArrayObject::temp(DrawPrimitive::TRIANGLES);
        const int segs = 48;
        for(int i = 0; i < segs; i++) {
            const float a0 = (static_cast<float>(i) / static_cast<float>(segs)) * 2.0f * 3.14159265f;
            const float a1 = (static_cast<float>(i + 1) / static_cast<float>(segs)) * 2.0f * 3.14159265f;
            vao->addVertex(center.x, center.y, 0.0f);
            vao->addColor(col);
            vao->addVertex(center.x + std::cos(a0) * discRadius, center.y + std::sin(a0) * discRadius, 0.0f);
            vao->addColor(col);
            vao->addVertex(center.x + std::cos(a1) * discRadius, center.y + std::sin(a1) * discRadius, 0.0f);
            vao->addColor(col);
        }
        g->drawVAO(vao.get());
        g->setBlendMode(DrawBlendMode::ALPHA);
    }

    // 6. Official lazer_logo.png sprite
    if(this->logoImg != nullptr && this->logoImg->isReady()) {
        const float diameter = radius * 2.0f;
        g->setColor(rgba(0xFFFFFF, alpha));
        g->pushTransform();
        g->scale(diameter / static_cast<float>(this->logoImg->getWidth()),
                 diameter / static_cast<float>(this->logoImg->getHeight()));
        g->translate(center.x, center.y);
        g->drawImage(this->logoImg);
        g->popTransform();
    } else {
        const float ringRadius = radius * SCALE_ADJUST;
        const float innerRadius = std::max(0.0f, ringRadius - 6.0f);
        const Color col = rgba(0xFFFFFF, alpha);
        const int segs = 64;
        auto vao = VertexArrayObject::temp(DrawPrimitive::TRIANGLES);
        for(int i = 0; i < segs; i++) {
            const float a0 = (static_cast<float>(i) / static_cast<float>(segs)) * 2.0f * 3.14159265f;
            const float a1 = (static_cast<float>(i + 1) / static_cast<float>(segs)) * 2.0f * 3.14159265f;
            const float c0 = std::cos(a0), s0 = std::sin(a0);
            const float c1 = std::cos(a1), s1 = std::sin(a1);

            vao->addVertex(center.x + c0 * innerRadius, center.y + s0 * innerRadius, 0.0f);
            vao->addColor(col);
            vao->addVertex(center.x + c0 * ringRadius, center.y + s0 * ringRadius, 0.0f);
            vao->addColor(col);
            vao->addVertex(center.x + c1 * ringRadius, center.y + s1 * ringRadius, 0.0f);
            vao->addColor(col);

            vao->addVertex(center.x + c0 * innerRadius, center.y + s0 * innerRadius, 0.0f);
            vao->addColor(col);
            vao->addVertex(center.x + c1 * ringRadius, center.y + s1 * ringRadius, 0.0f);
            vao->addColor(col);
            vao->addVertex(center.x + c1 * innerRadius, center.y + s1 * innerRadius, 0.0f);
            vao->addColor(col);
        }
        g->drawVAO(vao.get());
    }

    // 7. Impact ring (Initial -> TopLevel)
    this->drawRings(center, radius, alpha);
}
