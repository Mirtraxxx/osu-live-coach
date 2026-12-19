// Ported from ppy/osu-framework (Copyright (c) ppy Pty Ltd, MIT licence).
// Copyright (c) 2026, WH, All rights reserved.
#include "LazerSpriteText.h"

#include "Engine.h"
#include "Font.h"
#include "Graphics.h"

namespace Lazer::UI {

LazerSpriteText::LazerSpriteText(std::string text, LazerDrawableState initialState)
    : LazerDrawable(initialState), m_text(std::move(text)) {}

void LazerSpriteText::DrawSelf(Graphics* graphics) {
    if(m_text.empty() || engine == nullptr) return;
    McFont* font = engine->getDefaultFont();
    if(font == nullptr) return;

    const auto colour = DrawColour();
    graphics->setColor(argb(static_cast<float>(DrawAlpha() * colour.a), static_cast<float>(colour.r),
                            static_cast<float>(colour.g), static_cast<float>(colour.b)));
    const auto size = DrawSize();
    graphics->pushTransform();
    graphics->translate(0.0f, static_cast<float>(size.y / 2.0 + font->getHeight() / 2.0));
    graphics->drawString(font, m_text);
    graphics->popTransform();
}

}  // namespace Lazer::UI
