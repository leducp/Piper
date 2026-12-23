#ifndef PIPER_APP_LIVE_TIMELINE_H
#define PIPER_APP_LIVE_TIMELINE_H

#include <chrono>
#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <random>
#include <string>
#include <string_view>

#include "piper/errors.h"

namespace piper::studio
{
    using std::chrono::nanoseconds;

    // The wall clock that paces the live runs.
    nanoseconds wall_now();

    // The stage runs every `period` base ticks, each run drawn within
    // +/- `jitter` ticks of the nominal grid.
    struct StageTiming
    {
        int period{1};
        int jitter{0};

        bool operator==(StageTiming const&) const = default;
    };

    // Base ticks of a live run, paced on a wall clock. Wall times are any
    // monotonic count of nanoseconds; time() is the engine's clock.
    class LiveTimeline
    {
    public:
        LiveTimeline();
        LiveTimeline(uint32_t seed);

        static constexpr nanoseconds max_catch_up{ 100'000'000 };
        static constexpr nanoseconds default_tick{ 1'000'000 };
        static constexpr nanoseconds min_tick{ 100'000 };
        static constexpr nanoseconds max_tick{ 100'000'000 };

        nanoseconds tick_period() const { return period_; }
        // Clamped to [min_tick, max_tick]; takes effect from `wall` without moving time().
        void set_tick_period(nanoseconds period, nanoseconds wall);

        StageTiming timing(std::string_view stage) const;
        // The stages that do not simply run on every tick.
        std::map<std::string, StageTiming> timings() const;
        // The next run moves to one new period after the last one.
        void set_timing(std::string_view stage, StageTiming timing);

        // Time back to zero, stage grids cleared; timings are kept.
        void restart(nanoseconds wall);
        // Re-paces from `wall` without moving time(), e.g. after a pause.
        void resume(nanoseconds wall);

        // Paused, no tick is due but those asked by step(). A restart stays paused.
        void set_paused(bool paused, nanoseconds wall);
        bool paused() const { return paused_; }
        // One tick for the next due_ticks(); ignored unless paused.
        void step() { step_ = paused_; }

        // Base ticks to run so time() catches up with `wall`. A backlog
        // beyond max_catch_up is dropped: time() then lags the wall clock.
        uint64_t due_ticks(nanoseconds wall);
        // Measured base ticks per second over about the last second when it
        // dropped a backlog; not found when the run keeps up.
        result<double> lagging_hz() const;

        // Starts the next base tick; time() moves one period forward.
        void advance();

        // Whether `stage` runs on the current tick. Draws its next run when it does.
        bool fires(std::string_view stage);

        nanoseconds time() const   { return time_; }
        uint64_t    ticks() const  { return tick_; }

    private:
        struct Stage
        {
            StageTiming timing;
            bool        scheduled{false};
            uint64_t    grid{0};
            uint64_t    next{0};
        };

        Stage&   stage(std::string_view name);
        void     draw_next(Stage& stage);
        void     anchor(nanoseconds wall);
        uint64_t backlog(nanoseconds wall);

        std::map<std::string, Stage, std::less<>> stages_;
        std::mt19937 rng_;
        nanoseconds  period_{ default_tick };
        nanoseconds  anchor_wall_{ 0 };
        nanoseconds  anchor_time_{ 0 };
        uint64_t     anchor_tick_{ 0 };
        uint64_t     tick_{ 0 };
        nanoseconds  time_{ 0 };
        nanoseconds  rate_wall_{ 0 };
        uint64_t     rate_ticks_{ 0 };
        bool         dropped_{ false };
        bool         paused_{ false };
        bool         step_{ false };
        std::optional<double> lagging_hz_;
    };
}

#endif
