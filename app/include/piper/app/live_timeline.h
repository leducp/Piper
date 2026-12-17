#ifndef PIPER_APP_LIVE_TIMELINE_H
#define PIPER_APP_LIVE_TIMELINE_H

#include <chrono>
#include <cstdint>
#include <functional>
#include <map>
#include <random>
#include <string>
#include <string_view>

namespace piper::studio
{
    using std::chrono::nanoseconds;

    // The stage runs every `period` base ticks, each run drawn within
    // +/- `jitter` ticks of the nominal grid.
    struct StageTiming
    {
        int period{1};
        int jitter{0};
    };

    // Base ticks of a live run, paced on a wall clock. Wall times are any
    // monotonic count of nanoseconds; time() is the engine's clock.
    class LiveTimeline
    {
    public:
        LiveTimeline();
        LiveTimeline(uint32_t seed);

        static constexpr nanoseconds max_catch_up{ 100'000'000 };

        nanoseconds tick_period() const { return period_; }
        // Takes effect from `wall` without moving time().
        void set_tick_period(nanoseconds period, nanoseconds wall);

        StageTiming timing(std::string_view stage) const;
        void set_timing(std::string_view stage, StageTiming timing);

        // Time back to zero, stage grids cleared; timings are kept.
        void restart(nanoseconds wall);
        // Re-paces from `wall` without moving time(), e.g. after a pause.
        void resume(nanoseconds wall);

        // Base ticks to run so time() catches up with `wall`. A backlog
        // beyond max_catch_up is dropped: time() then lags the wall clock.
        uint64_t due_ticks(nanoseconds wall);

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

        Stage& stage(std::string_view name);

        std::map<std::string, Stage, std::less<>> stages_;
        std::mt19937 rng_;
        nanoseconds  period_{ 1'000'000 };
        nanoseconds  anchor_wall_{ 0 };
        nanoseconds  anchor_time_{ 0 };
        uint64_t     anchor_tick_{ 0 };
        uint64_t     tick_{ 0 };
        nanoseconds  time_{ 0 };
    };
}

#endif
