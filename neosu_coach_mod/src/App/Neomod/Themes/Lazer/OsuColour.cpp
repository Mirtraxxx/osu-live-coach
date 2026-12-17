#include "Themes/Lazer/OsuColour.h"

#include <algorithm>

namespace Lazer {

Color OsuColour::ForStarDifficulty(double starDifficulty) {
    if(starDifficulty < 2.0) return rgb(79, 192, 255);
    if(starDifficulty < 2.7) return rgb(79, 255, 213);
    if(starDifficulty < 4.0) return rgb(124, 255, 79);
    if(starDifficulty < 5.3) return rgb(246, 240, 92);
    if(starDifficulty < 6.5) return rgb(255, 78, 111);
    if(starDifficulty < 8.0) return rgb(198, 69, 184);
    return rgb(101, 99, 222);
}

}  // namespace Lazer
