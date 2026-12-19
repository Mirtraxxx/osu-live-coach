// Copyright (c) 2026, WH, All rights reserved.
#include "LazerTransformTest.h"

#include "../../Neomod/Themes/Lazer/UI/LazerTransform.h"
#include "TestMacros.h"

#include "Engine.h"

#include <array>
#include <cstdlib>

namespace Mc::Tests {

LazerTransformTest::LazerTransformTest() { logRaw("LazerTransformTest created"); }

void LazerTransformTest::update() {
    if(m_done) return;
    m_done = true;

    using Lazer::UI::LazerColour;
    using Lazer::UI::LazerDrawableState;
    using Lazer::UI::LazerEasing;
    using Lazer::UI::LazerTransformable;
    using Lazer::UI::LazerVector2;

    TEST_SECTION("osu-framework easing golden samples");
    // Golden values were produced by a one-off JavaScript calculation that transcribed
    // DefaultEasingFunction.cs:43-185 directly in double precision; they are independent of this C++ code.
    struct EasingSample {
        LazerEasing easing;
        const char* name;
        double expectedAt037;
    };
    constexpr std::array samples{
        EasingSample{LazerEasing::None, "None", 0.37000000000000000},
        EasingSample{LazerEasing::Out, "Out", 0.60309999999999997},
        EasingSample{LazerEasing::In, "In", 0.13689999999999999},
        EasingSample{LazerEasing::InQuad, "InQuad", 0.13689999999999999},
        EasingSample{LazerEasing::OutQuad, "OutQuad", 0.60309999999999997},
        EasingSample{LazerEasing::InOutQuad, "InOutQuad", 0.27379999999999999},
        EasingSample{LazerEasing::InCubic, "InCubic", 0.050652999999999997},
        EasingSample{LazerEasing::OutCubic, "OutCubic", 0.74995299999999998},
        EasingSample{LazerEasing::InOutCubic, "InOutCubic", 0.20261199999999999},
        EasingSample{LazerEasing::InQuart, "InQuart", 0.018741609999999999},
        EasingSample{LazerEasing::OutQuart, "OutQuart", 0.84247039000000001},
        EasingSample{LazerEasing::InOutQuart, "InOutQuart", 0.14993287999999999},
        EasingSample{LazerEasing::InQuint, "InQuint", 0.0069343956999999993},
        EasingSample{LazerEasing::OutQuint, "OutQuint", 0.90075634569999996},
        EasingSample{LazerEasing::InOutQuint, "InOutQuint", 0.11095033119999999},
        EasingSample{LazerEasing::InSine, "InSine", 0.16419263863172973},
        EasingSample{LazerEasing::OutSine, "OutSine", 0.54902281799813180},
        EasingSample{LazerEasing::InOutSine, "InOutSine", 0.30142605468260975},
        EasingSample{LazerEasing::InExpo, "InExpo", 0.012076209318066180},
        EasingSample{LazerEasing::OutExpo, "OutExpo", 0.92341480229094275},
        EasingSample{LazerEasing::InOutExpo, "InOutExpo", 0.082342291298305920},
        EasingSample{LazerEasing::InCirc, "InCirc", 0.070968245967878651},
        EasingSample{LazerEasing::OutCirc, "OutCirc", 0.77659513261415691},
        EasingSample{LazerEasing::InOutCirc, "InOutCirc", 0.16369656558399526},
        EasingSample{LazerEasing::InElastic, "InElastic", 0.010575210818343275},
        EasingSample{LazerEasing::OutElastic, "OutElastic", 0.99177623383828128},
        EasingSample{LazerEasing::OutElasticHalf, "OutElasticHalf", 1.0570017484495424},
        EasingSample{LazerEasing::OutElasticQuarter, "OutElasticQuarter", 1.0277558327502856},
        EasingSample{LazerEasing::InOutElastic, "InOutElastic", -0.072838066027257842},
        EasingSample{LazerEasing::InBack, "InBack", -0.096103170260000023},
        EasingSample{LazerEasing::OutBack, "OutBack", 0.99983512774000005},
        EasingSample{LazerEasing::InOutBack, "InOutBack", 0.017885582514000034},
        EasingSample{LazerEasing::InBounce, "InBounce", 0.19594374999999997},
        EasingSample{LazerEasing::OutBounce, "OutBounce", 0.98280624999999988},
        EasingSample{LazerEasing::InOutBounce, "InOutBounce", 0.24438749999999998},
        EasingSample{LazerEasing::OutPow10, "OutPow10", 0.99379493916114470},
    };
    for(const auto& sample : samples) {
        TEST_ASSERT_NEAR(Lazer::UI::applyLazerEasing(sample.easing, 0.37), sample.expectedAt037, 1e-12,
                         sample.name);
    }

    TEST_SECTION("sequence Then and Delay timing");
    {
        LazerTransformable drawable;
        drawable.FadeOut(100.0, LazerEasing::In).Then(50.0).FadeIn(50.0, LazerEasing::Out);
        drawable.SetClock(150.0);
        TEST_ASSERT_NEAR(drawable.Sample().alpha, 0.0, 1e-12, "FadeIn begins after Then delay");
        drawable.SetClock(175.0);
        TEST_ASSERT_NEAR(drawable.Sample().alpha, 0.75, 1e-12, "FadeIn uses Out easing at halfway");
        drawable.SetClock(200.0);
        TEST_ASSERT_NEAR(drawable.Sample().alpha, 1.0, 1e-12, "sequence reaches final alpha");
    }

    TEST_SECTION("same-member override and grouped axis properties");
    {
        LazerTransformable drawable;
        drawable.MoveTo(LazerVector2{100.0, 100.0}, 100.0);
        drawable.SetClock(40.0);
        drawable.MoveToX(200.0, 100.0);
        drawable.SetClock(90.0);
        auto state = drawable.Sample();
        TEST_ASSERT_NEAR(state.position.x, 145.0, 1e-12,
                         "new X transform reads the live Position at activation time");
        TEST_ASSERT_NEAR(state.position.y, 90.0, 1e-12, "X transform leaves Y transform running");
        drawable.SetClock(140.0);
        state = drawable.Sample();
        TEST_ASSERT_NEAR(state.position.x, 200.0, 1e-12, "X override reaches its own destination");
        TEST_ASSERT_NEAR(state.position.y, 100.0, 1e-12, "original Position reaches its Y destination");
    }
    {
        LazerTransformable drawable;
        auto sequence = drawable.MoveToX(50.0, 100.0);
        sequence.Then(100.0).MoveToX(250.0, 100.0);
        TEST_ASSERT_EQ(drawable.TransformCount(), 2, "future same-member transform is initially queued");
        drawable.MoveToX(100.0, 50.0);
        TEST_ASSERT_EQ(drawable.TransformCount(), 1,
                       "aborting a future transform cancels the rest of its not-yet-started sequence");
    }

    TEST_SECTION("live values, custom members, and delayed sequence scopes");
    {
        LazerTransformable drawable;
        drawable.Alpha(0.0);
        drawable.FadeIn(100.0);
        drawable.SetClock(0.0);
        TEST_ASSERT_NEAR(drawable.Alpha(), 0.0, 1e-12, "FadeIn reads the directly assigned starting Alpha");
        drawable.SetClock(50.0);
        TEST_ASSERT_NEAR(drawable.Alpha(), 0.5, 1e-12, "live Alpha is updated during the transform");

        drawable.SetValue("Pulse", 0.0);
        drawable.TransformTo("Pulse", 1.0, 100.0);
        drawable.SetClock(100.0);
        TEST_ASSERT_NEAR(std::get<double>(drawable.Value("Pulse")), 0.5, 1e-12,
                         "TransformTo interpolates a named custom property");
        drawable.SetClock(150.0);
        TEST_ASSERT_NEAR(std::get<double>(drawable.Value("Pulse")), 1.0, 1e-12,
                         "TransformTo applies the custom end value");

        LazerTransformable delayed;
        delayed.Alpha(0.0);
        {
            auto scope = delayed.BeginDelayedSequence(200.0);
            TEST_ASSERT_NEAR(delayed.TransformStartTime(), 200.0, 1e-12,
                             "BeginDelayedSequence shifts TransformStartTime");
            delayed.FadeIn(100.0);
        }
        TEST_ASSERT_NEAR(delayed.TransformStartTime(), 0.0, 1e-12,
                         "BeginDelayedSequence restores its previous offset");
        delayed.SetClock(150.0);
        TEST_ASSERT_NEAR(delayed.Alpha(), 0.0, 1e-12, "delayed transform has not started early");
        delayed.SetClock(250.0);
        TEST_ASSERT_NEAR(delayed.Alpha(), 0.5, 1e-12, "delayed transform evaluates at its shifted time");
    }

    TEST_SECTION("Delay returns a delayed sequence; AddDelay offsets later sequences");
    {
        LazerTransformable delayed;
        delayed.Alpha(0.0);
        delayed.Delay(100.0).FadeIn(100.0);
        TEST_ASSERT_NEAR(delayed.TransformStartTime(), 0.0, 1e-12,
                         "Delay does not permanently shift the drawable transform start time");
        delayed.SetClock(50.0);
        TEST_ASSERT_NEAR(delayed.Alpha(), 0.0, 1e-12, "Delay sequence does not start before its delay");
        delayed.SetClock(150.0);
        TEST_ASSERT_NEAR(delayed.Alpha(), 0.5, 1e-12, "Delay starts its transform after 100 ms");
        delayed.SetClock(200.0);
        TEST_ASSERT_NEAR(delayed.Alpha(), 1.0, 1e-12, "Delay sequence reaches its final value");

        LazerTransformable addDelayed;
        addDelayed.Alpha(0.0);
        addDelayed.AddDelay(100.0);
        addDelayed.FadeIn(100.0);
        TEST_ASSERT_NEAR(addDelayed.TransformStartTime(), 100.0, 1e-12,
                         "AddDelay permanently offsets later transform sequences");
        addDelayed.SetClock(150.0);
        TEST_ASSERT_NEAR(addDelayed.Alpha(), 0.5, 1e-12, "AddDelay offsets the later transform start");
    }

    TEST_SECTION("override callbacks and sequence completion");
    {
        LazerTransformable drawable;
        int aborted = 0;
        int oldFinally = 0;
        int completed = 0;
        auto oldSequence = drawable.FadeTo(0.0, 100.0);
        oldSequence.OnAbort([&] { ++aborted; }).Finally([&] { ++oldFinally; });
        drawable.SetClock(30.0);

        auto replacement = drawable.FadeTo(1.0, 40.0);
        replacement.OnComplete([&] { ++completed; });
        drawable.SetClock(30.0);
        TEST_ASSERT_EQ(aborted, 1, "activating an override aborts the old sequence once");
        TEST_ASSERT_EQ(oldFinally, 1, "Finally runs once on an aborted sequence");

        drawable.SetClock(70.0);
        drawable.SetClock(90.0);
        TEST_ASSERT_EQ(completed, 1, "OnComplete runs once after all transforms finish");
    }

    TEST_SECTION("infinite loop remains bounded over one hour");
    {
        LazerTransformable drawable;
        auto pulse = drawable.ScaleTo(1.1, 250.0).Then(250.0).ScaleTo(1.0).Loop();
        const std::size_t sequenceTransformCount = drawable.TransformCount();
        TEST_ASSERT_NEAR(pulse.EndTime(), 500.0, 1e-12, "pulse loop has a 500 ms cycle");
        for(int frame = 0; frame < 10000; ++frame) drawable.Advance(360.0);
        TEST_ASSERT_EQ(drawable.Clock(), 3600000.0, "10,000 frames advance the explicit clock by one hour");
        TEST_ASSERT(drawable.TransformCount() <= sequenceTransformCount,
                    "looping transforms are reused instead of accumulated per iteration");
    }

    TEST_SECTION("finite loop, offset, finish, and clear");
    {
        LazerTransformable drawable;
        drawable.MoveToX(10.0, 50.0).Then().MoveToX(0.0, 50.0).Loop(0.0, 2);
        drawable.SetClock(125.0);
        TEST_ASSERT_NEAR(drawable.Sample().position.x, 5.0, 1e-12, "second loop starts at the first loop end");
        drawable.SetClock(175.0);
        TEST_ASSERT_NEAR(drawable.Sample().position.x, 5.0, 1e-12, "second transform in repeated sequence is sampled");

        LazerTransformable infinite;
        infinite.MoveToX(10.0, 50.0).Then().MoveToX(0.0, 50.0).Loop();
        infinite.SetClock(275.0);
        TEST_ASSERT_NEAR(infinite.Sample().position.x, 5.0, 1e-12, "infinite loop samples later iterations");

        LazerTransformable finiteFinished;
        finiteFinished.MoveToX(10.0, 50.0).Then().MoveToX(0.0, 50.0).Loop(0.0, 2);
        finiteFinished.SetClock(200.0);
        finiteFinished.FinishTransforms();
        TEST_ASSERT_NEAR(finiteFinished.Sample().position.x, 0.0, 1e-12,
                         "FinishTransforms flushes a finite loop after its last iteration");
        TEST_ASSERT_EQ(finiteFinished.TransformCount(), 0, "completed finite loop is no longer retained as looping");

        LazerTransformable offset(LazerDrawableState{1.0, LazerVector2{3.0, 4.0}});
        offset.MoveToOffset(LazerVector2{7.0, -2.0});
        TEST_ASSERT_NEAR(offset.Sample().position.x, 10.0, 1e-12, "MoveToOffset adds to its activation position");
        TEST_ASSERT_NEAR(offset.Sample().position.y, 2.0, 1e-12, "MoveToOffset changes both coordinates");

        LazerTransformable finished;
        finished.MoveToX(20.0, 100.0);
        finished.FinishTransforms();
        TEST_ASSERT_NEAR(finished.Sample().position.x, 20.0, 1e-12, "FinishTransforms applies non-looping end value");
        TEST_ASSERT_EQ(finished.TransformCount(), 0, "FinishTransforms removes completed finite transforms");
        finished.FadeTo(0.25);
        finished.ClearTransforms();
        TEST_ASSERT_NEAR(finished.Sample().alpha, 0.25, 1e-12, "ClearTransforms preserves the current sampled state");
        TEST_ASSERT_EQ(finished.TransformCount(), 0, "ClearTransforms removes pending transforms");
    }

    TEST_SECTION("size, scale, rotation, and colour values");
    {
        LazerDrawableState initial;
        initial.size = {10.0, 20.0};
        initial.colour = {0.0, 0.2, 0.4, 0.6};
        LazerTransformable drawable(initial);
        drawable.ScaleTo(2.0).ResizeWidthTo(30.0).ResizeHeightTo(50.0).RotateTo(90.0).FadeColour(
            LazerColour{1.0, 0.8, 0.6, 0.4});
        const auto state = drawable.Sample();
        TEST_ASSERT_NEAR(state.scale.x, 2.0, 1e-12, "uniform ScaleTo updates X");
        TEST_ASSERT_NEAR(state.scale.y, 2.0, 1e-12, "uniform ScaleTo updates Y");
        TEST_ASSERT_NEAR(state.size.x, 30.0, 1e-12, "ResizeWidthTo updates width");
        TEST_ASSERT_NEAR(state.size.y, 50.0, 1e-12, "ResizeHeightTo updates height");
        TEST_ASSERT_NEAR(state.rotation, 90.0, 1e-12, "RotateTo updates rotation");
        TEST_ASSERT_NEAR(state.colour.g, 0.8, 1e-12, "FadeColour interpolates all colour channels");
    }

    TEST_PRINT_RESULTS("LazerTransformTest");
    logRaw("{}: LazerTransformTest", m_failures == 0 ? "PASS" : "FAIL");
    engine->shutdown();
    std::exit(m_failures == 0 ? EXIT_SUCCESS : EXIT_FAILURE);
}

}  // namespace Mc::Tests
