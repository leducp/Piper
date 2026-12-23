#include <algorithm>

#include "piper/app/live_timeline.h"

namespace piper::studio
{
    nanoseconds wall_now()
    {
        return std::chrono::duration_cast<nanoseconds>(std::chrono::steady_clock::now().time_since_epoch());
    }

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
        period_ = std::clamp(period, min_tick, max_tick);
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

    std::map<std::string, StageTiming> LiveTimeline::timings() const
    {
        std::map<std::string, StageTiming> all;
        for (auto const& [name, s] : stages_)
        {
            if (s.timing != StageTiming{})
            {
                all.emplace(name, s.timing);
            }
        }
        return all;
    }

    void LiveTimeline::set_timing(std::string_view name, StageTiming timing)
    {
        timing.period = std::max(timing.period, 1);
        timing.jitter = std::max(timing.jitter, 0);
        Stage& s = stage(name);
        if (timing == s.timing)
        {
            return;
        }
        if (s.scheduled)
        {
            uint64_t const last = s.grid - static_cast<uint64_t>(s.timing.period);
            s.grid = std::max(last + static_cast<uint64_t>(timing.period), tick_ + 1);
        }
        s.timing = timing;
        draw_next(s);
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
        anchor(wall);
        rate_wall_  = wall;
        rate_ticks_ = 0;
        dropped_    = false;
        lagging_hz_.reset();
    }

    result<double> LiveTimeline::lagging_hz() const
    {
        if (not lagging_hz_)
        {
            return not_found();
        }
        return *lagging_hz_;
    }

    void LiveTimeline::set_paused(bool paused, nanoseconds wall)
    {
        paused_ = paused;
        step_   = false;
        resume(wall);
    }

    void LiveTimeline::anchor(nanoseconds wall)
    {
        anchor_wall_ = wall;
        anchor_time_ = time_;
        anchor_tick_ = tick_;
    }

    uint64_t LiveTimeline::due_ticks(nanoseconds wall)
    {
        if (paused_)
        {
            uint64_t const stepped = step_;
            step_ = false;
            return stepped;
        }
        uint64_t const due = backlog(wall);
        rate_ticks_ += due;
        nanoseconds const elapsed = wall - rate_wall_;
        if (elapsed >= std::chrono::seconds{ 1 })
        {
            lagging_hz_.reset();
            if (dropped_)
            {
                lagging_hz_ = static_cast<double>(rate_ticks_) / std::chrono::duration<double>(elapsed).count();
            }
            rate_wall_  = wall;
            rate_ticks_ = 0;
            dropped_    = false;
        }
        return due;
    }

    uint64_t LiveTimeline::backlog(nanoseconds wall)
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
            dropped_ = true;
            anchor(wall - static_cast<int64_t>(max_batch) * period_);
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

        s.grid += static_cast<uint64_t>(s.timing.period);
        draw_next(s);
        return true;
    }

    void LiveTimeline::draw_next(Stage& s)
    {
        int64_t next = static_cast<int64_t>(s.grid);
        if (s.timing.jitter > 0)
        {
            std::uniform_int_distribution<int> draw{ -s.timing.jitter, s.timing.jitter };
            next += draw(rng_);
        }
        s.next = std::max(static_cast<uint64_t>(std::max<int64_t>(next, 0)), tick_ + 1);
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
