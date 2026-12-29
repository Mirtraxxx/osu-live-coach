#pragma once

#include <utility>

namespace Lazer {

// The UI ticks every screen before it hands out input, so a tick can only know whether the
// input pass of the *previous* frame reached its screen. Something above (e.g. the toolbar)
// consuming the mouse stops that pass, and the tick has to animate the screen on its own.
class SkippedInput {
   public:
    void onInput() { this->reached = true; }

    // call once per tick
    [[nodiscard]] bool wasSkipped() { return !std::exchange(this->reached, false); }

   private:
    bool reached{true};
};

}  // namespace Lazer
