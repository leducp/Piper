#include <algorithm>

#include "piper/app/live_timeline.h"

namespace piper::studio
{
    LiveTimeline::LiveTimeline()
        : rng_{ std::random_device{}() }
    {
    }

    LiveTimeline::LiveTimeline(uint32_t seed)
        : rng_{ seed }
    {
    }

    void LiveTimeline::set_tick_period(nanoseconds period, nanoseconds wall)
    {
        period_ = std::max(period, nanoseconds{ 1 });
        resume(wall);
    }

    StageTiming LiveTimeline::timing(std::string_view stage) const
    {
        auto const it = stages_.find(stage);
        if (it == stages_.end())
        {
            return StageTiming{};
        }
        return it->second.timing;
    }

    void LiveTimeline::set_timing(std::string_view name, StageTiming timing)
    {
        timing.period = std::max(timing.period, 1);
        timing.jitter = std::max(timing.jitter, 0);
        stage(name).timing = timing;
    }

    void LiveTimeline::restart(nanoseconds wall)
    {
        tick_ = 0;
        time_ = nanoseconds{ 0 };
        for (auto& [name, s] : stages_)
        {
            s.scheduled = false;
        }
        resume(wall);
    }

    void LiveTimeline::resume(nanoseconds wall)
    {
        anchor_wall_ = wall;
        anchor_time_ = time_;
        anchor_tick_ = tick_;
    }

    uint64_t LiveTimeline::due_ticks(nanoseconds wall)
    {
        if (wall <= anchor_wall_)
        {
            return 0;
        }
        uint64_t const target = anchor_tick_ + static_cast<uint64_t>((wall - anchor_wall_) / period_);
        if (target <= tick_)
        {
            return 0;
        }
        uint64_t const max_batch = std::max<uint64_t>(1, static_cast<uint64_t>(max_catch_up / period_));
        if (target - tick_ > max_batch)
        {
            resume(wall - static_cast<int64_t>(max_batch) * period_);
            return max_batch;
        }
        return target - tick_;
    }

    void LiveTimeline::advance()
    {
        ++tick_;
        time_ = anchor_time_ + static_cast<int64_t>(tick_ - anchor_tick_) * period_;
    }

    bool LiveTimeline::fires(std::string_view name)
    {
        Stage& s = stage(name);
        if (not s.scheduled)
        {
            s.scheduled = true;
            s.grid      = tick_;
            s.next      = tick_;
        }
        if (tick_ < s.next)
        {
            return false;
        }

        uint64_t const period = static_cast<uint64_t>(s.timing.period);
        uint64_t const jitter = static_cast<uint64_t>(s.timing.jitter);
        s.grid += period;
        // Window already in the past after a timing change: restart the grid from here.
        if (s.grid + jitter <= tick_)
        {
            s.grid = tick_ + period;
        }
        int64_t next = static_cast<int64_t>(s.grid);
        if (s.timing.jitter > 0)
        {
            std::uniform_int_distribution<int> draw{ -s.timing.jitter, s.timing.jitter };
            next += draw(rng_);
        }
        s.next = std::max(static_cast<uint64_t>(std::max<int64_t>(next, 0)), tick_ + 1);
        return true;
    }

    LiveTimeline::Stage& LiveTimeline::stage(std::string_view name)
    {
        auto it = stages_.find(name);
        if (it == stages_.end())
        {
            it = stages_.emplace(std::string{ name }, Stage{}).first;
        }
        return it->second;
    }
}
