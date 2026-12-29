#pragma once

#include "CBaseUIEventCtx.h"
#include "Color.h"
#include "Vectors.h"
#include "types.h"

#include <functional>
#include <string>
#include <vector>

class LazerButtonSystem {
   public:
    static constexpr float BUTTON_WIDTH = 140.0f;
    static constexpr float WEDGE_WIDTH = 20.0f;
    static constexpr float BUTTON_AREA_HEIGHT = 100.0f;
    static constexpr float IDLE_RETURN_SECONDS = 10.0f;

    enum class State {
        Initial,
        TopLevel,
        Play,
        Multi,
        Edit,
    };

    struct Button {
        std::string id;
        std::string iconName;
        char32_t icon{0};
        std::string label;
        Color color{rgb(0x8866CC)};
        bool isLeftSide{false};
        float widthScale{1.0f};
        float hoverAnim{0.0f};
        float pressAnim{0.0f};
        bool hovered{false};
        std::function<void()> onClick;
    };

    LazerButtonSystem();

    void setState(State s);
    State getState() const { return this->state; }

    void update(CBaseUIEventCtx &c, float dt, vec2 logoCenter, float logoRadius);
    void draw(vec2 logoCenter, float logoRadius, float alpha = 1.0f);

    void resetIdleTimer() { this->idleTimer = 0.0f; }
    void triggerFirstRightButton();
    void triggerBeat();

   private:
    void rebuildButtons();
    float buttonWidth(vec2 center, float radius) const;
    void drawParallelogram(float x, float y, float w, float h, Color col);

    State state{State::Initial};
    std::vector<Button> buttons;
    float idleTimer{0.0f};
    float areaExpand{0.0f};
    float beatBounce{0.0f};
    bool beatTiltDir{false};
};
