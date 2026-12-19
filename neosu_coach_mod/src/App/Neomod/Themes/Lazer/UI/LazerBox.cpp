// Ported from ppy/osu-framework (Copyright (c) ppy Pty Ltd, MIT licence).
// Copyright (c) 2026, WH, All rights reserved.
#include "LazerBox.h"

#include "Graphics.h"

namespace Lazer::UI {

void LazerBox::DrawSelf(Graphics* graphics) {
    const auto colour = DrawColour();
    graphics->setColor(argb(static_cast<float>(DrawAlpha() * colour.a), static_cast<float>(colour.r),
                            static_cast<float>(colour.g), static_cast<float>(colour.b)));
    const auto size = DrawSize();
    graphics->fillRectf(0.0f, 0.0f, static_cast<float>(size.x), static_cast<float>(size.y));
}

}  // namespace Lazer::UI
