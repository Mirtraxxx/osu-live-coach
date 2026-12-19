#pragma once

#include "App.h"

namespace Mc::Tests {

class CoachFeaturesTest final : public App {
    NOCOPY_NOMOVE(CoachFeaturesTest)
   public:
    CoachFeaturesTest();
    ~CoachFeaturesTest() override = default;

    void update() override;

   private:
    void runTests();

    int m_passes{0};
    int m_failures{0};
    bool m_ran{false};
};

}  // namespace Mc::Tests
