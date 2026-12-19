#pragma once

#include "App.h"

namespace Mc::Tests {

class OsuCollectorTest final : public App {
    NOCOPY_NOMOVE(OsuCollectorTest)
   public:
    OsuCollectorTest();
    ~OsuCollectorTest() override = default;

    void update() override;

   private:
    int m_passes{0};
    int m_failures{0};
    bool m_done{false};
};

}  // namespace Mc::Tests
