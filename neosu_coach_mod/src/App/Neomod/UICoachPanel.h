#pragma once
#include "CBaseUIElement.h"
#include "CoachAnalyzer.h"

class UICoachPanel final : public CBaseUIElement {
   public:
    UICoachPanel();

    void draw() override;

    void setReport(CoachReport newReport);
    [[nodiscard]] const CoachReport &getReport() const { return this->report; }

   private:
    CoachReport report;
};
