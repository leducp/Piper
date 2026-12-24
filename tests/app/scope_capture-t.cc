#include <gtest/gtest.h>

#include <cmath>
#include <limits>
#include <numbers>
#include <string>
#include <vector>

#include "piper/app/scope_capture.h"
#include "piper/app/scope_measure.h"
#include "piper/app/scope_scale.h"

using namespace piper::studio::scope;

namespace piper_app_test
{
    constexpr double tick = 0.001;

    // One channel "a" and one stage "control"; value(t) per base tick from `from` to `to`.
    template<typename Fn>
    void feed(Capture& capture, double from, double to, Fn value)
    {
        for (long k = std::lround(from / tick); k <= std::lround(to / tick); ++k)
        {
            double const t = double(k) * tick;
            double const v[] = { double(value(t)) };
            capture.record(t, 0, v);
        }
    }

    Capture triggered_on_a(Sweep sweep)
    {
        Capture capture;
        capture.restart({ "a" }, { "control" });
        capture.set_timebase(0.1);
        Trigger trigger;
        trigger.name  = "a";
        trigger.label = "a";
        trigger.level = 0.5;
        trigger.pre   = 0.2;
        trigger.sweep = sweep;
        capture.set_trigger(trigger);
        capture.set_mode(Mode::triggered);
        return capture;
    }

    double spike_at(double t, double at)
    {
        if (std::abs(t - at) < tick / 2)
        {
            return 5.0;
        }
        return 0.0;
    }
}

using piper_app_test::feed;
using piper_app_test::spike_at;
using piper_app_test::tick;
using piper_app_test::triggered_on_a;

TEST(ScopeCapture, EnvelopeKeepsAOneTickSpike)
{
    Capture capture;
    capture.restart({ "a" }, {});
    feed(capture, tick, 10.0, [](double t) { return spike_at(t, 4.321); });

    std::vector<Column> const cols = envelope(capture.history(), 0, Segment{ 0.0, 10.0, 0.0 }, 10.0, 100);
    int spikes = 0;
    for (auto const& c : cols)
    {
        ASSERT_TRUE(c.any);
        if (c.max == 5.0)
        {
            ++spikes;
        }
        EXPECT_EQ(c.min, 0.0);
    }
    EXPECT_EQ(spikes, 1);
    EXPECT_EQ(cols[43].max, 5.0);
}

TEST(ScopeCapture, OneTickSpikeTriggers)
{
    Capture capture = triggered_on_a(Sweep::normal);
    feed(capture, tick, 2.1, [](double t) { return spike_at(t, 1.234); });

    Window const w = capture.window();
    EXPECT_EQ(w.view, View::triggered);
    ASSERT_TRUE(w.trigger.has_value());
    EXPECT_NEAR(*w.trigger, 1.234, 1e-9);
    ASSERT_EQ(w.segments.size(), 1u);
    EXPECT_NEAR(w.segments[0].origin, 1.234 - 0.2, 1e-9);
    EXPECT_TRUE(capture.take_log().empty());
}

TEST(ScopeCapture, NormalSweepWaitsWithoutTrigger)
{
    Capture capture = triggered_on_a(Sweep::normal);
    feed(capture, tick, 1.0, [](double) { return 0.0; });
    Window const w = capture.window();
    EXPECT_EQ(w.view, View::waiting);
    EXPECT_TRUE(w.waiting);
    EXPECT_TRUE(w.segments.empty());
}

TEST(ScopeCapture, AutoSweepFreeRunsWithoutTrigger)
{
    Capture capture = triggered_on_a(Sweep::automatic);
    feed(capture, tick, 1.0, [](double t) { return spike_at(t, 0.1); });
    feed(capture, 1.0 + tick, 3.0, [](double) { return 0.0; });
    Window const w = capture.window();
    EXPECT_EQ(w.view, View::free_run);
    EXPECT_FALSE(w.trigger.has_value());
}

TEST(ScopeCapture, HoldoffIgnoresCloseTriggers)
{
    Capture capture = triggered_on_a(Sweep::normal);
    Trigger trigger = capture.trigger();
    trigger.holdoff = 1.0;
    capture.set_trigger(trigger);
    // Rising edges every 0.3 s from 0.3: after 0.3, the next accepted is at 1.5.
    for (int k = 1; k <= 2400; ++k)
    {
        double const v[] = { double(k >= 200 and k % 300 < 150) };
        capture.record(k * tick, 0, v);
    }
    ASSERT_TRUE(capture.window().trigger.has_value());
    EXPECT_NEAR(*capture.window().trigger, 1.5, 1e-9);
}

TEST(ScopeCapture, StageEventTriggers)
{
    Capture capture;
    capture.restart({ "a" }, { "control", "sample" });
    capture.set_timebase(0.01);
    Trigger trigger;
    trigger.source = Source::stage;
    trigger.name   = "sample";
    trigger.sweep  = Sweep::normal;
    capture.set_trigger(trigger);
    capture.set_mode(Mode::triggered);
    for (int k = 1; k <= 300; ++k)
    {
        double const v[] = { 0.0 };
        uint64_t fired = 1;
        if (k == 120)
        {
            fired |= 2;
        }
        capture.record(k * tick, fired, v);
    }
    ASSERT_TRUE(capture.window().trigger.has_value());
    EXPECT_NEAR(*capture.window().trigger, 0.120, 1e-9);
}

TEST(ScopeCapture, SingleLatchesTheFirstEventThenStops)
{
    Capture capture = triggered_on_a(Sweep::automatic);
    feed(capture, tick, 0.5, [](double t) { return spike_at(t, 0.3); });
    capture.arm_single();
    EXPECT_EQ(capture.single(), Single::armed);
    feed(capture, 0.5 + tick, 1.5, [](double t) { return spike_at(t, 0.6) + spike_at(t, 0.65); });

    EXPECT_FALSE(capture.running());
    EXPECT_EQ(capture.single(), Single::idle);
    Window const w = capture.window();
    EXPECT_EQ(w.view, View::stopped);
    ASSERT_TRUE(w.trigger.has_value());
    EXPECT_NEAR(*w.trigger, 0.6, 1e-9);
    EXPECT_NEAR(w.segments[0].from, 0.6 - 0.2, 1e-9);
    EXPECT_NEAR(w.segments[0].to, 0.6 + 0.8, 1e-9);
    ASSERT_EQ(capture.take_log().size(), 1u);

    // Later events do not move a completed single.
    feed(capture, 1.5 + tick, 2.5, [](double t) { return spike_at(t, 2.0); });
    EXPECT_NEAR(*capture.window().trigger, 0.6, 1e-9);
}

TEST(ScopeCapture, SingleWaitsForThePostTriggerPart)
{
    Capture capture = triggered_on_a(Sweep::automatic);
    capture.arm_single();
    feed(capture, tick, 0.75, [](double t) { return spike_at(t, 0.5); });
    EXPECT_EQ(capture.single(), Single::triggered);
    EXPECT_TRUE(capture.running());
    feed(capture, 0.75 + tick, 1.35, [](double) { return 0.0; });
    EXPECT_EQ(capture.single(), Single::idle);
    EXPECT_FALSE(capture.running());
}

TEST(ScopeCapture, SingleNeedsAnArmableSource)
{
    std::vector<std::string> stages;
    for (int i = 0; i < 70; ++i)
    {
        stages.push_back("s" + std::to_string(i));
    }
    Capture capture;
    capture.restart({ "a" }, stages);
    Trigger trigger;
    trigger.source = Source::stage;
    trigger.name   = "s63";
    capture.set_trigger(trigger);
    EXPECT_TRUE(capture.source_blocker().empty());

    trigger.name = "s64";
    capture.set_trigger(trigger);
    EXPECT_NE(capture.source_blocker().find("64"), std::string::npos);
    capture.arm_single();
    EXPECT_EQ(capture.single(), Single::idle);
    std::vector<LogEntry> const log = capture.take_log();
    ASSERT_EQ(log.size(), 1u);
    EXPECT_EQ(log[0].severity, piper::Diagnostic::Severity::Warning);

    trigger.name = "gone";
    capture.set_trigger(trigger);
    EXPECT_NE(capture.source_blocker().find("not in this run"), std::string::npos);
}

TEST(ScopeCapture, StopModeChangeAndRestartCancelSingle)
{
    Capture capture = triggered_on_a(Sweep::automatic);
    capture.arm_single();
    capture.stop();
    EXPECT_EQ(capture.single(), Single::idle);

    capture.arm_single();
    capture.set_mode(Mode::roll);
    EXPECT_EQ(capture.single(), Single::idle);

    capture.arm_single();
    capture.restart({ "a" }, {});
    EXPECT_EQ(capture.single(), Single::idle);
    EXPECT_EQ(capture.take_log().size(), 3u);

    // A cancelled arm never latches.
    feed(capture, tick, 1.0, [](double t) { return spike_at(t, 0.2); });
    EXPECT_TRUE(capture.running());
}

TEST(ScopeCapture, StoppedCaptureSurvivesTrimming)
{
    Capture capture;
    capture.restart({ "a" }, {});
    capture.set_mode(Mode::roll);
    feed(capture, tick, 2.0, [](double t) { return t; });
    capture.stop();
    feed(capture, 2.0 + tick, 60.0, [](double t) { return t; });

    EXPECT_GT(capture.history().time.front(), 30.0);
    Window const w = capture.window();
    EXPECT_EQ(w.view, View::stopped);
    ASSERT_TRUE(w.data->value_at(0, 1.5).has_value());
    EXPECT_NEAR(*w.data->value_at(0, 1.5), 1.5, 1e-6);
}

TEST(ScopeCapture, HeldNormalCaptureSurvivesTrimming)
{
    Capture capture = triggered_on_a(Sweep::normal);
    feed(capture, tick, 60.0, [](double t) { return spike_at(t, 1.0); });

    EXPECT_GT(capture.history().time.front(), 30.0);
    Window const w = capture.window();
    EXPECT_EQ(w.view, View::triggered);
    EXPECT_TRUE(w.waiting);
    ASSERT_TRUE(w.trigger.has_value());
    EXPECT_NEAR(*w.trigger, 1.0, 1e-9);
    ASSERT_TRUE(w.data->value_at(0, 1.0).has_value());
    EXPECT_EQ(*w.data->value_at(0, 1.0), 5.0);

    capture.stop();
    ASSERT_TRUE(capture.window().data->value_at(0, 1.0).has_value());
}

TEST(ScopeCapture, StopFreezesTheHeldCaptureOfAnEarlierRun)
{
    Capture capture = triggered_on_a(Sweep::normal);
    feed(capture, tick, 2.1, [](double t) { return spike_at(t, 1.0); });
    // Same timestamps, other values, no trigger.
    capture.restart({ "a" }, { "control" });
    feed(capture, tick, 2.1, [](double) { return -1.0; });
    ASSERT_EQ(capture.window().view, View::triggered);

    capture.stop();
    Window const w = capture.window();
    EXPECT_EQ(w.view, View::stopped);
    ASSERT_TRUE(w.trigger.has_value());
    EXPECT_NEAR(*w.trigger, 1.0, 1e-9);
    ASSERT_TRUE(w.data->value_at(0, 1.0).has_value());
    EXPECT_EQ(*w.data->value_at(0, 1.0), 5.0);
    ASSERT_TRUE(w.data->value_at(0, 0.9).has_value());
    EXPECT_EQ(*w.data->value_at(0, 0.9), 0.0);
}

TEST(ScopeCapture, StopWhileSingleArmedFreezesTheHeldCapture)
{
    Capture capture = triggered_on_a(Sweep::automatic);
    feed(capture, tick, 2.1, [](double t) { return spike_at(t, 1.0); });
    feed(capture, 2.1 + tick, 6.0, [](double) { return 0.0; });
    capture.arm_single();
    ASSERT_TRUE(capture.window().trigger.has_value());

    capture.stop();
    Window const w = capture.window();
    ASSERT_TRUE(w.trigger.has_value());
    EXPECT_NEAR(*w.trigger, 1.0, 1e-9);
    EXPECT_NEAR(w.segments[0].from, 0.8, 1e-9);
}

TEST(ScopeCapture, MissingTriggerSourceFallsBackAndLogs)
{
    Capture capture = triggered_on_a(Sweep::normal);
    std::vector<Signal> const channels = { { "b", "out b" } };
    std::vector<std::string> const stages   = { "control" };
    capture.check_source(channels, stages);
    EXPECT_EQ(capture.trigger().source, Source::channel);
    EXPECT_EQ(capture.trigger().name, "b");
    std::vector<LogEntry> log = capture.take_log();
    ASSERT_EQ(log.size(), 1u);
    EXPECT_EQ(log[0].severity, piper::Diagnostic::Severity::Warning);
    EXPECT_NE(log[0].text.find("'a'"), std::string::npos);
    EXPECT_NE(log[0].text.find("'out b'"), std::string::npos);

    // Same channel under a new label: followed silently.
    std::vector<Signal> const renamed = { { "b", "speed" } };
    capture.check_source(renamed, stages);
    EXPECT_EQ(capture.trigger().label, "speed");
    EXPECT_TRUE(capture.take_log().empty());

    capture.check_source({}, stages);
    EXPECT_EQ(capture.trigger().source, Source::stage);
    EXPECT_EQ(capture.trigger().name, "control");
    EXPECT_EQ(capture.take_log().size(), 1u);

    // Present source: nothing changes, nothing logged.
    capture.check_source({}, stages);
    EXPECT_TRUE(capture.take_log().empty());
}

TEST(ScopeCapture, LosingTheLastSourceCancelsAnArmedSingle)
{
    Capture capture = triggered_on_a(Sweep::automatic);
    capture.arm_single();
    ASSERT_EQ(capture.single(), Single::armed);

    capture.check_source({}, {});
    EXPECT_EQ(capture.single(), Single::idle);
    EXPECT_TRUE(capture.trigger().name.empty());
    std::vector<LogEntry> const log = capture.take_log();
    ASSERT_EQ(log.size(), 2u);
    EXPECT_EQ(log[0].severity, piper::Diagnostic::Severity::Warning);
    EXPECT_NE(log[1].text.find("single cancelled"), std::string::npos);
}

TEST(ScopeCapture, LosingTheLastSourceCancelsALatchedSingle)
{
    Capture capture = triggered_on_a(Sweep::automatic);
    capture.arm_single();
    feed(capture, tick, 0.75, [](double t) { return spike_at(t, 0.5); });
    ASSERT_EQ(capture.single(), Single::triggered);

    capture.check_source({}, {});
    EXPECT_EQ(capture.single(), Single::idle);
    std::vector<LogEntry> const log = capture.take_log();
    ASSERT_EQ(log.size(), 2u);
    EXPECT_NE(log[1].text.find("single cancelled"), std::string::npos);

    feed(capture, 0.75 + tick, 2.0, [](double) { return 0.0; });
    EXPECT_TRUE(capture.running());
    EXPECT_TRUE(capture.take_log().empty());
}

TEST(ScopeCapture, FirstSourceIsPickedSilently)
{
    Capture capture;
    capture.restart({ "a" }, {});
    std::vector<Signal> const channels = { { "a", "a" } };
    capture.check_source(channels, {});
    EXPECT_EQ(capture.trigger().name, "a");
    EXPECT_TRUE(capture.take_log().empty());
}

TEST(ScopeCapture, CursorOutsideDataHasNoValue)
{
    Capture capture;
    capture.restart({ "a" }, {});
    feed(capture, 1.0, 2.5, [](double t) { return t; });
    Samples const& h = capture.history();
    EXPECT_FALSE(h.value_at(0, 0.5).has_value());
    EXPECT_FALSE(h.value_at(0, 2.7).has_value());
    ASSERT_TRUE(h.value_at(0, 1.5).has_value());
    EXPECT_NEAR(*h.value_at(0, 1.5), 1.5, 1e-6);

    // Scan: nothing is drawn in the gap ahead of the write cursor.
    capture.set_timebase(0.1);
    Window const w = capture.window();
    ASSERT_EQ(w.view, View::scan);
    ASSERT_EQ(w.segments.size(), 2u);
    EXPECT_FALSE(w.time_at(w.write + 0.01).has_value());
    EXPECT_TRUE(w.time_at(w.write / 2.0).has_value());
    EXPECT_TRUE(w.time_at(0.99).has_value());
}

TEST(ScopeCapture, CursorIntervalUsesTheResolvedTimes)
{
    Capture capture;
    capture.restart({ "a" }, {});
    capture.set_timebase(0.1);
    feed(capture, 1.0, 2.5, [](double t) { return t; });

    // Scan at t = 2.5: 0.3 is on the new sweep (2.3), 0.6 on the old one (1.6).
    Window const w = capture.window();
    ASSERT_EQ(w.view, View::scan);
    ASSERT_TRUE(w.interval(0.3, 0.6).has_value());
    EXPECT_NEAR(*w.interval(0.3, 0.6), -0.7, 1e-9);
    EXPECT_FALSE(w.interval(0.3, 0.51).has_value());

    // Stopped and zoomed out past the data.
    capture.set_mode(Mode::roll);
    capture.stop();
    capture.zoom(4.0, 1.0);
    Window const z = capture.window();
    EXPECT_FALSE(z.time_at(0.0).has_value());
    EXPECT_FALSE(z.interval(0.0, 1.0).has_value());
    ASSERT_TRUE(z.interval(0.75, 1.0).has_value());
    EXPECT_NEAR(*z.interval(0.75, 1.0), 1.0, 1e-9);
}

TEST(ScopeCapture, MeasuresAKnownSine)
{
    Capture capture;
    capture.restart({ "a" }, {});
    feed(capture, tick, 2.0, [](double t) { return 1.0 + 2.0 * std::sin(2.0 * std::numbers::pi * 5.0 * t); });
    Measurements const m = measure(capture.history(), 0, 0.0, 2.0);
    EXPECT_EQ(m.count, 2000u);
    EXPECT_NEAR(m.min, -1.0, 1e-3);
    EXPECT_NEAR(m.max, 3.0, 1e-3);
    EXPECT_NEAR(m.peak_to_peak, 4.0, 2e-3);
    EXPECT_NEAR(m.mean, 1.0, 1e-3);
    EXPECT_NEAR(m.rms, std::sqrt(3.0), 1e-3);
    ASSERT_TRUE(m.frequency.has_value());
    EXPECT_NEAR(*m.frequency, 5.0, 0.01);

    EXPECT_EQ(measure(capture.history(), 0, 5.0, 6.0).count, 0u);
}

TEST(ScopeCapture, ExtentIsMinAndMaxWithoutGaps)
{
    Capture capture;
    capture.restart({ "a", "b" }, {});
    for (int k = 1; k <= 100; ++k)
    {
        double const v[] = { double(k), std::numeric_limits<double>::quiet_NaN() };
        capture.record(k * tick, 0, v);
    }
    Extent const e = extent(capture.history(), 0, 0.0105, 0.0505);
    EXPECT_EQ(e.count, 40u);
    EXPECT_EQ(e.min, 11.0);
    EXPECT_EQ(e.max, 50.0);
    EXPECT_EQ(extent(capture.history(), 1, 0.0, 1.0).count, 0u);
    EXPECT_EQ(extent(capture.history(), 2, 0.0, 1.0).count, 0u);
}

TEST(ScopeCapture, FrozenPictureNeverChanges)
{
    Capture capture;
    capture.restart({ "a" }, {});
    feed(capture, tick, 1.0, [](double t) { return t; });
    uint64_t const live = capture.window().revision;

    capture.stop();
    Window const stopped = capture.window();
    EXPECT_NE(stopped.revision, live);
    feed(capture, 1.0 + tick, 60.0, [](double t) { return t; });
    Window const later = capture.window();
    EXPECT_EQ(later.revision, stopped.revision);
    EXPECT_EQ(later.data, stopped.data);
    EXPECT_EQ(later.segments, stopped.segments);

    capture.run();
    capture.stop();
    EXPECT_NE(capture.window().revision, stopped.revision);
}

TEST(ScopeCapture, HeldPictureIsCopiedOnlyWhenTheHistoryDropsIt)
{
    Capture capture = triggered_on_a(Sweep::normal);
    feed(capture, tick, 5.0, [](double t) { return spike_at(t, 1.0); });
    Window const held = capture.window();
    ASSERT_EQ(held.view, View::triggered);
    EXPECT_EQ(held.data, &capture.history());

    feed(capture, 5.0 + tick, 30.0, [](double) { return 0.0; });
    Window const saved = capture.window();
    EXPECT_NE(saved.data, &capture.history());
    EXPECT_NE(saved.revision, held.revision);
    EXPECT_EQ(saved.data->value_at(0, 1.0), 5.0);
}

TEST(ScopeCapture, CounterStepsPastFloatPrecisionTrigger)
{
    Capture capture = triggered_on_a(Sweep::normal);
    Trigger trigger = capture.trigger();
    trigger.level   = 16'777'217.0;
    capture.set_trigger(trigger);
    feed(capture, tick, 2.0, [](double t) { return 16'777'216.0 + std::floor(t); });
    ASSERT_TRUE(capture.window().trigger.has_value());
    EXPECT_NEAR(*capture.window().trigger, 1.0, 1e-9);
}

TEST(ScopeCapture, ConstantSignalHasNoFrequency)
{
    Capture capture;
    capture.restart({ "a" }, {});
    feed(capture, tick, 1.0, [](double) { return 3.0; });
    Measurements const m = measure(capture.history(), 0, 0.0, 1.0);
    EXPECT_EQ(m.peak_to_peak, 0.0);
    EXPECT_FALSE(m.frequency.has_value());
}

TEST(ScopeCapture, BrowseZoomsAroundThePointer)
{
    Capture capture;
    capture.restart({ "a" }, {});
    capture.set_mode(Mode::roll);
    capture.set_timebase(0.1);
    feed(capture, tick, 5.0, [](double t) { return t; });

    // Live: the wheel changes the timebase.
    capture.zoom(0.5, 0.5);
    EXPECT_TRUE(capture.running());
    EXPECT_NEAR(capture.timebase(), 0.05, 1e-12);
    capture.zoom(2.0, 0.5);

    // Live: panning back freezes the picture.
    capture.pan(-0.25);
    EXPECT_FALSE(capture.running());
    EXPECT_NEAR(capture.window().segments[0].from, 3.75, 1e-9);
    capture.pan(0.25);
    ASSERT_NEAR(capture.window().segments[0].from, 4.0, 1e-9);
    capture.zoom(0.5, 0.25);
    Window w = capture.window();
    EXPECT_NEAR(w.span, 0.5, 1e-12);
    EXPECT_NEAR(*w.time_at(0.25), 4.25, 1e-9);
    capture.pan(-1.0);
    w = capture.window();
    EXPECT_NEAR(w.segments[0].from, 3.625, 1e-9);

    capture.run();
    EXPECT_EQ(capture.window().view, View::roll);
}

TEST(ScopeCapture, TimebaseStepsZoomAStoppedCapture)
{
    Capture capture;
    capture.restart({ "a" }, {});
    capture.set_mode(Mode::roll);
    capture.set_timebase(0.1);
    feed(capture, tick, 5.0, [](double t) { return t; });

    capture.step_timebase(1);
    EXPECT_DOUBLE_EQ(capture.timebase(), 0.2);
    capture.step_timebase(-1);
    EXPECT_DOUBLE_EQ(capture.timebase(), 0.1);

    capture.stop();
    capture.zoom(0.8, 0.5);
    ASSERT_NEAR(capture.window().span, 0.8, 1e-12);
    double const centre = capture.window().segments[0].from + 0.4;

    capture.step_timebase(1);
    Window w = capture.window();
    EXPECT_NEAR(w.span, 1.0, 1e-12);
    EXPECT_NEAR(w.segments[0].from + w.span / 2.0, centre, 1e-9);
    capture.step_timebase(-1);
    EXPECT_NEAR(capture.window().span, 0.5, 1e-12);
    // The live timebase is untouched until Run.
    EXPECT_DOUBLE_EQ(capture.timebase(), 0.1);
    capture.run();
    EXPECT_NEAR(capture.window().span, 1.0, 1e-12);
}

TEST(ScopeScale, OneTwoFiveLadder)
{
    EXPECT_DOUBLE_EQ(ceil_125(0.3), 0.5);
    EXPECT_DOUBLE_EQ(ceil_125(1.0), 1.0);
    EXPECT_DOUBLE_EQ(ceil_125(1.01), 2.0);
    EXPECT_DOUBLE_EQ(ceil_125(7.0), 10.0);
    EXPECT_DOUBLE_EQ(step_125(1.0, 1), 2.0);
    EXPECT_DOUBLE_EQ(step_125(1.0, -1), 0.5);
    EXPECT_DOUBLE_EQ(step_125(0.05, 2), 0.2);
    EXPECT_NEAR(step_125(0.1, -3), 0.01, 1e-15);
}

TEST(ScopeScale, FitCentresTheSignal)
{
    Scale const s = fit(-1.0, 3.0);
    EXPECT_DOUBLE_EQ(s.per_division, 1.0);
    EXPECT_DOUBLE_EQ(s.offset, -1.0);
    Scale const flat = fit(5.0, 5.0);
    EXPECT_DOUBLE_EQ(flat.per_division, 1.0);
    EXPECT_DOUBLE_EQ(flat.offset, -5.0);
    EXPECT_DOUBLE_EQ(fit_timebase(5.0, 0.1), 0.05);
    EXPECT_DOUBLE_EQ(fit_timebase(std::nullopt, 0.1), 0.1);
}

TEST(ScopeScale, AutoRangeGrowsAtOnceAndShrinksAfterSettling)
{
    AutoRange range;
    EXPECT_TRUE(range.update(-1.0, 1.0, 0.0));
    double const first = range.scale().per_division;

    EXPECT_TRUE(range.update(-10.0, 10.0, 0.1));
    double const grown = range.scale().per_division;
    EXPECT_GT(grown, first);

    EXPECT_FALSE(range.update(-1.0, 1.0, 0.2));
    EXPECT_FALSE(range.update(-1.0, 1.0, 1.5));
    // A larger excursion inside the screen restarts the settling.
    EXPECT_FALSE(range.update(-9.0, 9.0, 1.6));
    EXPECT_FALSE(range.update(-1.0, 1.0, 1.7));
    EXPECT_FALSE(range.update(-1.0, 1.0, 3.6));
    EXPECT_TRUE(range.update(-1.0, 1.0, 3.8));
    EXPECT_DOUBLE_EQ(range.scale().per_division, first);
}

TEST(ScopeCapture, ChannelsJoinAndLeaveDuringARun)
{
    Capture capture;
    capture.restart({ "a" }, { "control" });
    double const one[] = { 1.0 };
    capture.record(0.0, 0, one);
    EXPECT_EQ(capture.add_channel("b"), 1u);
    double const two[] = { 1.0, 2.0 };
    capture.record(0.001, 0, two);
    Samples const& h = capture.history();
    ASSERT_EQ(h.values.size(), 2u);
    EXPECT_TRUE(std::isnan(h.values[1][0]));
    EXPECT_EQ(h.values[1][1], 2.0);

    EXPECT_EQ(capture.remove_channel("a"), 0u);
    EXPECT_EQ(capture.remove_channel("a").error(), std::errc::no_such_file_or_directory);
    ASSERT_EQ(capture.history().ids.size(), 1u);
    EXPECT_EQ(capture.history().ids[0], "b");
    EXPECT_EQ(capture.latest("b"), 2.0);
}

TEST(ScopeCapture, ReadersLeaveWithTheirChannel)
{
    // An external output named "gain.out" next to a probe on gain.out.
    std::string const external = external_id("gain.out");
    Capture capture;
    Readers readers;
    capture.restart({}, {});
    attach(capture, readers, external, [] { return 1.0; });
    attach(capture, readers, "probe:7:out", [] { return 2.0; });
    detach(capture, readers, "probe:7:out");
    detach(capture, readers, "probe:7:out");
    ASSERT_EQ(readers.size(), 1u);
    EXPECT_EQ(readers[0](), 1.0);
    EXPECT_EQ(capture.history().ids, std::vector<std::string>{ external });

    readers.clear();
    detach(capture, readers, external);
    EXPECT_TRUE(capture.history().ids.empty());
}
