// Ported from ppy/osu-framework (Copyright (c) ppy Pty Ltd, MIT licence).
// Copyright (c) 2026, WH, All rights reserved.
#pragma once

#include "LazerDrawable.h"

namespace Lazer::UI {

class LazerBox : public LazerDrawable {
   public:
    explicit LazerBox(LazerDrawableState initialState = {}) : LazerDrawable(initialState) {}

   protected:
    void DrawSelf(Graphics* graphics) override;
};

}  // namespace Lazer::UI
