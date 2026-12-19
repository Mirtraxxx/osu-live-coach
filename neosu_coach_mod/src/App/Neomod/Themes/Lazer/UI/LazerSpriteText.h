// Ported from ppy/osu-framework (Copyright (c) ppy Pty Ltd, MIT licence).
// Copyright (c) 2026, WH, All rights reserved.
#pragma once

#include "LazerDrawable.h"

#include <string>

namespace Lazer::UI {

class LazerSpriteText : public LazerDrawable {
   public:
    explicit LazerSpriteText(std::string text = {}, LazerDrawableState initialState = {});
    void Text(std::string value) { m_text = std::move(value); }
    [[nodiscard]] const std::string& Text() const noexcept { return m_text; }

   protected:
    void DrawSelf(Graphics* graphics) override;

   private:
    std::string m_text;
};

}  // namespace Lazer::UI
