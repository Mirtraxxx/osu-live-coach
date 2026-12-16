#pragma once

#include "types.h"

namespace AutoGamma {
void applyForGameplay(f32 effectiveAR);
void restore();
void onFocusChanged(bool focused);
void shutdown();
}  // namespace AutoGamma
