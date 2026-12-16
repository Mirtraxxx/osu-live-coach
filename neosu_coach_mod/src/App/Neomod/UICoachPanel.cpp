#include "UICoachPanel.h"

#include "Algorithms.h"
#include "Engine.h"
#include "Font.h"
#include "Graphics.h"
#include "Osu.h"

#include <fmt/format.h>

#include <cmath>
#include <string>
#include <string_view>

namespace {
constexpr Color COL_CARD_BG = rgba(14, 18, 26, 225);
constexpr Color COL_CARD_BORDER = rgba(255, 255, 255, 34);
constexpr Color COL_SUBBOX_BG = rgba(255, 255, 255, 14);
constexpr Color COL_GREEN = rgb(0x34d399);
constexpr Color COL_YELLOW = rgb(0xf59e0b);
constexpr Color COL_RED = rgb(0xfb7185);
constexpr Color COL_CYAN = rgb(0x38bdf8);
constexpr Color COL_SLATE = rgb(0x64748b);
constexpr Color COL_MUTED = rgb(0x94a3b8);
constexpr Color COL_TEXT = rgb(0xf1f5f9);

[[nodiscard]] Color statusColor(CoachStatus s) {
    switch(s) {
        case CoachStatus::GREEN:
            return COL_GREEN;
        case CoachStatus::YELLOW:
            return COL_YELLOW;
        case CoachStatus::RED:
            return COL_RED;
    }
    return COL_GREEN;
}

[[nodiscard]] std::string_view statusLabel(CoachStatus s) {
    switch(s) {
        case CoachStatus::GREEN:
            return "GOOD";
        case CoachStatus::YELLOW:
            return "WATCH";
        case CoachStatus::RED:
            return "FOCUS";
    }
    return "GOOD";
}

[[nodiscard]] Color metricColorLessIsBetter(f32 val, f32 greenMax, f32 yellowMax) {
    if(val < greenMax) return COL_GREEN;
    if(val < yellowMax) return COL_YELLOW;
    return COL_RED;
}

void drawTextFit(McFont *font, std::string_view text, f32 x, f32 baselineY, f32 maxWidth, Color color,
                 f32 baseScale = 1.0f) {
    if(!font || text.empty() || maxWidth <= 1.f) return;
    const f32 rawWidth = font->getStringWidth(text) * baseScale;
    const f32 fitScale = (rawWidth > maxWidth) ? baseScale * (maxWidth / rawWidth) : baseScale;

    g->pushTransform();
    g->scale(fitScale, fitScale);
    g->translate((i32)std::round(x), (i32)std::round(baselineY));
    g->drawString(font, text, TextFX{.col_text = color, .offs_px = 1.f});
    g->popTransform();
}
}  // namespace

UICoachPanel::UICoachPanel() : CBaseUIElement(0, 0, 0, 0, "coachPanel") {
    this->setVisible(false);
}

void UICoachPanel::setReport(CoachReport newReport) {
    this->report = std::move(newReport);
}

void UICoachPanel::draw() {
    if(!this->bVisible || !this->report.valid) return;

    const vec2 pos = this->getPos();
    const vec2 size = this->getSize();
    if(size.x < 100.f || size.y < 100.f) return;

    const f32 s = Osu::getUIScale();
    const f32 pad = 14.f * s;
    const f32 innerW = size.x - pad * 2.f;
    const f32 radius = 10.f * s;

    McFont *smallFont = engine->getDefaultFont();
    McFont *bodyFont = osu->getSubTitleFont();
    McFont *boldFont = osu->getSongBrowserFontBold();
    if(!smallFont || !bodyFont || !boldFont) return;

    // Outer card background + subtle border
    g->setColor(COL_CARD_BG);
    g->fillRoundedRect(pos, size, (int)std::round(radius));
    g->setColor(COL_CARD_BORDER);
    g->drawRoundedRect(pos, size, (int)std::round(radius));

    const Color overallCol = statusColor(this->report.overallStatus);
    f32 y = pos.y + pad;

    // 1. Header: "LIVE COACH" + traffic-light pill
    const f32 headerScale = 0.72f;
    const f32 headerH = boldFont->getHeight() * headerScale;
    drawTextFit(boldFont, "LIVE COACH", pos.x + pad, y + headerH, innerW * 0.65f, COL_TEXT, headerScale);

    const std::string_view badgeText = statusLabel(this->report.overallStatus);
    const f32 badgeTextW = smallFont->getStringWidth(badgeText);
    const f32 badgeW = badgeTextW + 18.f * s;
    const f32 badgeH = smallFont->getHeight() + 8.f * s;
    const vec2 badgePos{pos.x + size.x - pad - badgeW, y + (headerH - badgeH) * 0.5f};

    g->setColor(rgba(overallCol.r, overallCol.g, overallCol.b, (u8)42));
    g->fillRoundedRect(badgePos, vec2{badgeW, badgeH}, (int)std::round(badgeH * 0.5f));
    g->setColor(rgba(overallCol.r, overallCol.g, overallCol.b, (u8)180));
    g->drawRoundedRect(badgePos, vec2{badgeW, badgeH}, (int)std::round(badgeH * 0.5f));
    drawTextFit(smallFont, badgeText, badgePos.x + (badgeW - badgeTextW) * 0.5f,
                badgePos.y + (badgeH + smallFont->getHeight()) * 0.5f - 1.f, badgeW - 6.f * s, overallCol);

    y += headerH + 10.f * s;

    // Thin divider
    g->setColor(rgba(255, 255, 255, 22));
    g->fillRectf(pos.x + pad, y, innerW, 1.f);
    y += 10.f * s;

    // 2. Why You Missed
    drawTextFit(smallFont, "WHY YOU MISSED", pos.x + pad, y + smallFont->getHeight(), innerW, COL_MUTED, 0.9f);
    y += smallFont->getHeight() * 0.9f + 4.f * s;

    const f32 bodyScale = 0.85f;
    const f32 bodyH = bodyFont->getHeight() * bodyScale;
    drawTextFit(bodyFont, this->report.whyMissedHeadline, pos.x + pad, y + bodyH, innerW, COL_TEXT, bodyScale);
    y += bodyH + 6.f * s;

    // Horizontal stacked miss bar
    const f32 barH = 8.f * s;
    g->setColor(rgba(255, 255, 255, 18));
    g->fillRoundedRect(vec2{pos.x + pad, y}, vec2{innerW, barH}, (int)std::round(barH * 0.5f));

    if(this->report.totalMisses == 0) {
        g->setColor(COL_GREEN);
        g->fillRoundedRect(vec2{pos.x + pad, y}, vec2{innerW, barH}, (int)std::round(barH * 0.5f));
    } else {
        const u32 sumBuckets = this->report.leftEarlyCount + this->report.tappedEarlyCount +
                               this->report.missedAimCount + this->report.noTapCount;
        if(sumBuckets > 0) {
            struct Seg {
                u32 count;
                Color color;
            };
            const std::array<Seg, 4> segs{{
                {.count = this->report.leftEarlyCount, .color = COL_YELLOW},
                {.count = this->report.tappedEarlyCount, .color = COL_CYAN},
                {.count = this->report.missedAimCount, .color = COL_RED},
                {.count = this->report.noTapCount, .color = COL_SLATE},
            }};
            f32 curX = pos.x + pad;
            for(const auto &seg : segs) {
                if(seg.count == 0) continue;
                const f32 segW = innerW * ((f32)seg.count / (f32)sumBuckets);
                g->setColor(seg.color);
                g->fillRectf(curX, y, segW, barH);
                curX += segW;
            }
        }
    }
    y += barH + 5.f * s;

    if(this->report.totalMisses > 0) {
        const std::string legend = fmt::format(
            "Left Early: {}   Tapped Early: {}   Aim: {}   No Tap: {}", this->report.leftEarlyCount,
            this->report.tappedEarlyCount, this->report.missedAimCount, this->report.noTapCount);
        drawTextFit(smallFont, legend, pos.x + pad, y + smallFont->getHeight() * 0.85f, innerW, COL_MUTED, 0.85f);
    } else {
        drawTextFit(smallFont, "All circles hit cleanly", pos.x + pad, y + smallFont->getHeight() * 0.85f, innerW,
                    COL_GREEN, 0.85f);
    }
    y += smallFont->getHeight() * 0.85f + 10.f * s;

    // 3. Timing (UR): Jump UR & Burst UR side-by-side boxes
    const f32 colGap = 8.f * s;
    const f32 colW = (innerW - colGap) * 0.5f;
    const f32 boxH = smallFont->getHeight() * 0.85f + bodyH + 14.f * s;

    auto drawStatBox = [&](f32 bx, f32 by, f32 bw, f32 bh, std::string_view label, std::string_view value,
                           std::string_view goal, Color valCol) {
        g->setColor(COL_SUBBOX_BG);
        g->fillRoundedRect(vec2{bx, by}, vec2{bw, bh}, (int)std::round(6.f * s));
        const f32 p = 8.f * s;
        drawTextFit(smallFont, label, bx + p, by + p * 0.7f + smallFont->getHeight() * 0.82f, bw - p * 2.f,
                    COL_MUTED, 0.82f);
        const f32 valY = by + bh - p * 0.7f;
        drawTextFit(bodyFont, value, bx + p, valY, (bw - p * 2.f) * 0.56f, valCol, 0.82f);
        const f32 goalW = smallFont->getStringWidth(goal) * 0.78f;
        const f32 maxGoalW = (bw - p * 2.f) * 0.42f;
        const f32 drawnGoalW = Mc::min(goalW, maxGoalW);
        drawTextFit(smallFont, goal, bx + bw - p - drawnGoalW, valY - 1.f, maxGoalW, COL_MUTED, 0.78f);
    };

    const std::string jumpStr =
        this->report.jumpSampleCount >= 2 ? fmt::format("{:.0f}", this->report.urJump) : "--";
    const Color jumpCol =
        this->report.jumpSampleCount >= 2 ? metricColorLessIsBetter(this->report.urJump, 115.f, 145.f) : COL_MUTED;
    drawStatBox(pos.x + pad, y, colW, boxH, "JUMP UR", jumpStr, "Goal <115", jumpCol);

    const std::string streamStr =
        this->report.streamSampleCount >= 2 ? fmt::format("{:.0f}", this->report.urStream) : "--";
    const Color streamCol =
        this->report.streamSampleCount >= 2 ? metricColorLessIsBetter(this->report.urStream, 140.f, 170.f) : COL_MUTED;
    drawStatBox(pos.x + pad + colW + colGap, y, colW, boxH, "BURST UR", streamStr, "Goal <140", streamCol);

    y += boxH + 8.f * s;

    // 4. Left vs Right Finger
    const f32 fingerBoxH = smallFont->getHeight() * 2.5f + 16.f * s;
    g->setColor(COL_SUBBOX_BG);
    g->fillRoundedRect(vec2{pos.x + pad, y}, vec2{innerW, fingerBoxH}, (int)std::round(6.f * s));

    const f32 fp = 8.f * s;
    const f32 line1Y = y + fp + smallFont->getHeight() * 0.9f;
    const Color gapCol = (this->report.k1HitCount > 0 && this->report.k2HitCount > 0)
                             ? metricColorLessIsBetter(this->report.fingerBalanceGapMs, 2.51f, 4.5f)
                             : COL_MUTED;
    const std::string fingerGapStr =
        (this->report.k1HitCount > 0 && this->report.k2HitCount > 0)
            ? fmt::format("K1 / K2 Gap: {:.1f}ms (Goal <=2.5ms)   Share: {:.0f}/{:.0f}%",
                          this->report.fingerBalanceGapMs, this->report.k1SharePct, this->report.k2SharePct)
            : fmt::format("K1 / K2 Share: {:.0f}/{:.0f}%", this->report.k1SharePct, this->report.k2SharePct);
    drawTextFit(smallFont, fingerGapStr, pos.x + pad + fp, line1Y, innerW - fp * 2.f, gapCol, 0.9f);

    const f32 line2Y = line1Y + smallFont->getHeight() * 1.15f;
    const Color mashCol = metricColorLessIsBetter(this->report.doubleTapMashPct, 2.0f, 3.5f);
    const std::string holdStr =
        fmt::format("Hold: {:.0f} / {:.0f}ms   Overlap: {:.0f}%   Mashing: {:.1f}% (Goal <2%)",
                    this->report.medianHoldK1Ms, this->report.medianHoldK2Ms, this->report.keyOverlapPct,
                    this->report.doubleTapMashPct);
    drawTextFit(smallFont, holdStr, pos.x + pad + fp, line2Y, innerW - fp * 2.f, mashCol, 0.9f);

    y += fingerBoxH + 10.f * s;

    // 5. DO THIS NEXT Banner (fills remaining space cleanly at bottom of card)
    const f32 bannerH = Mc::max(smallFont->getHeight() * 2.4f + 12.f * s, pos.y + size.y - pad - y);
    g->setColor(rgba(overallCol.r, overallCol.g, overallCol.b, (u8)32));
    g->fillRoundedRect(vec2{pos.x + pad, y}, vec2{innerW, bannerH}, (int)std::round(6.f * s));
    g->setColor(rgba(overallCol.r, overallCol.g, overallCol.b, (u8)140));
    g->drawRoundedRect(vec2{pos.x + pad, y}, vec2{innerW, bannerH}, (int)std::round(6.f * s));
    // Accent bar on left
    g->setColor(overallCol);
    g->fillRectf(pos.x + pad, y + 4.f * s, 3.5f * s, bannerH - 8.f * s);

    const f32 bp = 10.f * s;
    drawTextFit(smallFont, "DO THIS NEXT", pos.x + pad + bp, y + 6.f * s + smallFont->getHeight() * 0.85f,
                innerW - bp * 1.5f, overallCol, 0.85f);
    drawTextFit(bodyFont, this->report.nextActionHeadline, pos.x + pad + bp,
                y + bannerH - 8.f * s, innerW - bp * 1.5f, COL_TEXT, 0.82f);
}
