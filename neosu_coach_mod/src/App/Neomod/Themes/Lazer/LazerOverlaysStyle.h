#pragma once
// Header-only osu!lazer styling helpers for Global Overlays:
// Chat, VolumeOverlay, NotificationOverlay, PromptOverlay, OsuDirectScreen, UserStatsScreen.

#include "Color.h"
#include "Engine.h"
#include "Font.h"
#include "Graphics.h"
#include "Osu.h"
#include "Themes/Lazer/LazerToolbar.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>

namespace LazerOverlaysStyle {

// osu!lazer overlay palette
inline constexpr Color CHAT_BG = rgb(0x1A1822);
inline constexpr Color CHAT_TAB_BG = rgb(0x23202D);
inline constexpr Color CHAT_INPUT_BG = rgb(0x14121A);
inline constexpr Color CHAT_ACCENT = rgb(0xFF66AB);

inline constexpr Color VOL_BG = rgb(0x1C1A24);
inline constexpr Color VOL_TRACK = rgb(0x2E2A3B);
inline constexpr Color VOL_MASTER = rgb(0xFF66AB);
inline constexpr Color VOL_EFFECTS = rgb(0x66CCFF);
inline constexpr Color VOL_MUSIC = rgb(0x88B300);

inline constexpr Color TOAST_BG = rgb(0x24212E);
inline constexpr Color TOAST_BG_HOVER = rgb(0x2E2A3B);
inline constexpr Color DIALOG_BG = rgb(0x24212E);
inline constexpr Color ACCENT_PINK = rgb(0xFF66AB);
inline constexpr Color ACCENT_BLUE = rgb(0x66CCFF);
inline constexpr Color ACCENT_GREEN = rgb(0x88B300);
inline constexpr Color ACCENT_RED = rgb(0xFF4455);

inline constexpr Color LISTING_HEADER_BG = rgb(0x1C212A);
inline constexpr Color LISTING_CARD_BG = rgb(0x242B36);
inline constexpr Color PROFILE_BANNER_BG = rgb(0x1E1B26);
inline constexpr Color PROFILE_PANEL_BG = rgb(0x292534);

inline void drawChatOverlayChrome(vec2 tabPos, vec2 tabSize, vec2 bodyPos, vec2 bodySize,
                                  vec2 inputPos, vec2 inputSize) {
    // Main chat body
    g->setColor(Color(CHAT_BG).setA(0.96f));
    g->fillRectf(bodyPos.x, bodyPos.y, bodySize.x, bodySize.y);

    // Channel tab bar
    g->setColor(Color(CHAT_TAB_BG).setA(0.98f));
    g->fillRectf(tabPos.x, tabPos.y, tabSize.x, tabSize.y);

    // Top accent line on tab bar
    g->setColor(Color(CHAT_ACCENT).setA(0.75f));
    g->fillRectf(tabPos.x, tabPos.y, tabSize.x, 2.0f);

    // Sleek input bar
    if(inputSize.x > 0.f && inputSize.y > 0.f) {
        g->setColor(Color(CHAT_INPUT_BG).setA(0.98f));
        g->fillRectf(inputPos.x, inputPos.y, inputSize.x, inputSize.y);
        g->setColor(Color(CHAT_ACCENT).setA(0.55f));
        g->fillRectf(inputPos.x, inputPos.y + inputSize.y - 2.0f, inputSize.x, 2.0f);
    }
}

inline void drawVolumeMeter(vec2 pos, vec2 size, float value, Color fillCol, const char *label,
                            McFont *font, float alpha) {
    if(alpha <= 0.01f) return;
    const float clamped = std::clamp(value, 0.0f, 1.0f);

    // Drop shadow
    g->setColor(rgba(0x000000, 0.35f * alpha));
    g->fillRectf(pos.x + 3.f, pos.y + 4.f, size.x, size.y);

    // Dark pill background
    g->setColor(Color(VOL_BG).setA(0.95f * alpha));
    g->fillRectf(pos.x, pos.y, size.x, size.y);

    // Left accent stripe
    g->setColor(Color(fillCol).setA(0.9f * alpha));
    g->fillRectf(pos.x, pos.y, 4.0f, size.y);

    // Progress bar track
    const float padX = 14.0f;
    const float barH = 6.0f;
    const float barW = std::max(10.0f, size.x - padX * 2.0f);
    const float barX = pos.x + padX;
    const float barY = pos.y + size.y - barH - 10.0f;

    g->setColor(Color(VOL_TRACK).setA(0.9f * alpha));
    g->fillRectf(barX, barY, barW, barH);

    g->setColor(Color(fillCol).setA(alpha));
    g->fillRectf(barX, barY, barW * clamped, barH);

    if(font != nullptr) {
        const float s = 0.85f;
        char buf[64];
        std::snprintf(buf, sizeof(buf), "%s  %d%%", label, static_cast<int>(std::round(clamped * 100.0f)));
        g->setColor(rgba(0xFFFFFF, alpha));
        g->pushTransform();
        g->scale(s, s);
        g->translate(barX, pos.y + 18.0f);
        g->drawString(font, buf);
        g->popTransform();
    }
}

inline void drawToastCard(vec2 pos, vec2 size, Color stripeColor, float alpha, bool hovered) {
    // Drop shadow
    g->setColor(rgba(0x000000, 0.35f * alpha));
    g->fillRectf(pos.x + 3.0f, pos.y + 4.0f, size.x, size.y);

    // Card background
    g->setColor(Color(hovered ? TOAST_BG_HOVER : TOAST_BG).setA(0.96f * alpha));
    g->fillRectf(pos.x, pos.y, size.x, size.y);

    // Left colored stripe
    g->setColor(Color(stripeColor).setA(alpha));
    g->fillRectf(pos.x, pos.y, 4.0f, size.y);
}

inline void drawPromptDialog(vec2 screenSize, vec2 cardPos, vec2 cardSize) {
    // Dimmed backdrop
    g->setColor(rgba(0x000000, 0.68f));
    g->fillRectf(0.0f, 0.0f, screenSize.x, screenSize.y);

    // Drop shadow
    g->setColor(rgba(0x000000, 0.45f));
    g->fillRectf(cardPos.x + 4.0f, cardPos.y + 6.0f, cardSize.x, cardSize.y);

    // Dialog card
    g->setColor(Color(DIALOG_BG).setA(0.98f));
    g->fillRectf(cardPos.x, cardPos.y, cardSize.x, cardSize.y);

    // Top pink accent bar
    g->setColor(ACCENT_PINK);
    g->fillRectf(cardPos.x, cardPos.y, cardSize.x, 4.0f);
}

inline void drawBeatmapListingHeader(vec2 screenSize, McFont *titleFont) {
    const float topY = LazerToolbar::HEIGHT;
    const float headerH = 56.0f;

    g->setColor(Color(LISTING_HEADER_BG).setA(0.96f));
    g->fillRectf(0.0f, topY, screenSize.x, headerH);

    g->setColor(Color(ACCENT_BLUE).setA(0.7f));
    g->fillRectf(0.0f, topY + headerH - 2.0f, screenSize.x, 2.0f);

    if(titleFont != nullptr) {
        const float s = 1.0f;
        g->setColor(rgb(0xFFFFFF));
        g->pushTransform();
        g->scale(s, s);
        g->translate(28.0f, topY + 34.0f);
        g->drawString(titleFont, "Beatmap Listing");
        g->popTransform();
    }
}

inline void drawUserProfileBackdrop(vec2 screenSize) {
    const float topY = LazerToolbar::HEIGHT;
    const float bannerH = 150.0f;

    // Full screen dark base
    g->setColor(rgb(0x14121A));
    g->fillRectf(0.0f, 0.0f, screenSize.x, screenSize.y);

    // Profile banner
    g->setColor(PROFILE_BANNER_BG);
    g->fillRectf(0.0f, topY, screenSize.x, bannerH);

    // Banner bottom accent
    g->setColor(ACCENT_PINK);
    g->fillRectf(0.0f, topY + bannerH - 2.0f, screenSize.x, 2.0f);

    // Stats panel
    g->setColor(PROFILE_PANEL_BG);
    g->fillRectf(0.0f, topY + bannerH, screenSize.x, screenSize.y - (topY + bannerH));
}

}  // namespace LazerOverlaysStyle
