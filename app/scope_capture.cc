#include <algorithm>
#include <cmath>
#include <cstdio>
#include <limits>

#include "piper/app/scope_capture.h"

namespace piper::studio::scope
{
    void Capture::restart(std::vector<std::string> channels, std::vector<std::string> stages)
    {
        save_held();
        history_ = Samples{};
        history_.ids  = std::move(channels);
        history_.stages = std::move(stages);
        history_.values.resize(history_.ids.size());
        ++revision_;
        last_time_.reset();
        pending_.reset();
        rearm_at_ = std::numeric_limits<double>::lowest();
        cancel_single("the run restarted");
        resolve_source();
    }

    std::size_t Capture::add_channel(std::string id)
    {
        history_.ids.push_back(std::move(id));
        history_.values.emplace_back(history_.size(), std::numeric_limits<double>::quiet_NaN());
        resolve_source();
        return history_.ids.size() - 1;
    }

    result<std::size_t> Capture::remove_channel(std::string_view id)
    {
        result<std::size_t> const index = history_.channel(id);
        if (index)
        {
            history_.ids.erase(history_.ids.begin() + std::ptrdiff_t(*index));
            history_.values.erase(history_.values.begin() + std::ptrdiff_t(*index));
            resolve_source();
        }
        return index;
    }

    void Capture::record(double time, uint64_t fired, std::span<double const> values)
    {
        history_.time.push_back(time);
        history_.fired.push_back(fired);
        for (std::size_t c = 0; c < history_.values.size(); ++c)
        {
            double v = std::numeric_limits<double>::quiet_NaN();
            if (c < values.size())
            {
                v = values[c];
            }
            history_.values[c].push_back(v);
        }
        if (last_time_ and time > *last_time_)
        {
            clock_ += time - *last_time_;
        }
        last_time_ = time;

        if (not stopped_)
        {
            bool const triggered = hit(history_.size() - 1);
            if (single_ == Single::armed and triggered)
            {
                single_    = Single::triggered;
                single_at_ = time;
            }
            if (single_ == Single::idle and mode_ == Mode::triggered)
            {
                if (triggered and not pending_ and time >= rearm_at_)
                {
                    pending_  = time;
                    rearm_at_ = time + trigger_.holdoff;
                }
                if (pending_ and time >= *pending_ + post())
                {
                    held_         = Samples{};
                    held_saved_   = false;
                    held_trigger_ = pending_;
                    held_clock_   = clock_;
                    pending_.reset();
                }
            }
            if (single_ == Single::triggered and time >= single_at_ + post())
            {
                ++revision_;
                pinned_         = history_;
                pinned_span_    = span();
                chosen_span_    = chosen_timebase_ * horizontal_divisions;
                pinned_t0_      = single_at_ - trigger_.pre * span();
                pinned_trigger_ = single_at_;
                stopped_        = true;
                single_         = Single::idle;
                char text[96];
                std::snprintf(text, sizeof(text), "Scope: single capture triggered at t = %.4f s", single_at_);
                log_.push_back({ Diagnostic::Severity::Info, text });
            }
        }
        trim();
    }

    result<double> Capture::latest(std::string_view channel) const
    {
        result<std::size_t> const index = history_.channel(channel);
        if (not index or history_.empty())
        {
            return not_found();
        }
        double const v = history_.values[*index].back();
        if (std::isnan(v))
        {
            return not_found();
        }
        return v;
    }

    void Capture::set_timebase(double seconds_per_division)
    {
        timebase_        = std::clamp(seconds_per_division, min_timebase, max_timebase);
        chosen_timebase_ = timebase_;
        pending_.reset();
    }

    void Capture::step_timebase(int steps)
    {
        if (steps == 0)
        {
            return;
        }
        double shown = timebase_;
        if (stopped_)
        {
            shown = pinned_span_ / horizontal_divisions;
        }
        // A zoomed view sits between two ladder values: the first step lands on the nearer one.
        constexpr double nudge = 1.0e-4;
        double target = step_125(ceil_125(shown * (1.0 + nudge)), steps - 1);
        if (steps < 0)
        {
            target = step_125(ceil_125(shown * (1.0 - nudge)), steps);
        }
        target = std::clamp(target, min_timebase, max_timebase);
        if (not stopped_)
        {
            set_timebase(target);
            return;
        }
        zoom(target / shown, 0.5);
        chosen_span_ = pinned_span_;
    }

    void Capture::set_mode(Mode mode)
    {
        if (mode != mode_)
        {
            cancel_single("the sweep mode changed");
        }
        mode_ = mode;
        go_live();
        pending_.reset();
        held_ = Samples{};
        held_trigger_.reset();
    }

    void Capture::set_trigger(Trigger trigger)
    {
        trigger.pre     = std::clamp(trigger.pre, 0.0, 1.0);
        trigger.holdoff = std::max(0.0, trigger.holdoff);
        trigger_        = std::move(trigger);
        resolve_source();
        pending_.reset();
        rearm_at_ = std::numeric_limits<double>::lowest();
        if (single_ == Single::idle)
        {
            return;
        }
        if (not source_index_)
        {
            cancel_single("no trigger source to arm on");
            return;
        }
        single_ = Single::armed;
    }

    void Capture::check_source(std::span<Signal const> channels, std::span<std::string const> stages)
    {
        if (trigger_.source == Source::stage)
        {
            if (std::find(stages.begin(), stages.end(), trigger_.name) != stages.end())
            {
                return;
            }
        }
        else
        {
            auto const it = std::find_if(channels.begin(), channels.end(),
                                         [&](Signal const& s) { return s.id == trigger_.name; });
            if (it != channels.end())
            {
                trigger_.label = it->label;
                return;
            }
        }
        Trigger next = trigger_;
        if (not channels.empty())
        {
            next.source = Source::channel;
            next.name   = channels.front().id;
            next.label  = channels.front().label;
        }
        else if (not stages.empty())
        {
            next.source = Source::stage;
            next.name   = stages.front();
            next.label  = stages.front();
        }
        else
        {
            next.name.clear();
            next.label.clear();
        }
        if (next.source == trigger_.source and next.name == trigger_.name)
        {
            return;
        }
        if (not trigger_.name.empty())
        {
            std::string text = "Scope: trigger source '" + trigger_.label + "' is gone or switched off; ";
            if (next.name.empty())
            {
                text += "nothing left to trigger on";
            }
            else if (next.source == Source::stage)
            {
                text += "triggering on stage '" + next.label + "'";
            }
            else
            {
                text += "triggering on '" + next.label + "'";
            }
            log_.push_back({ Diagnostic::Severity::Warning, std::move(text) });
        }
        set_trigger(std::move(next));
    }

    void Capture::go_live()
    {
        stopped_  = false;
        browsing_ = false;
        pinned_   = Samples{};
        pinned_trigger_.reset();
    }

    void Capture::run()
    {
        cancel_single("acquisition restarted");
        go_live();
    }

    void Capture::stop()
    {
        if (stopped_)
        {
            return;
        }
        Window const shown = live_window();
        cancel_single("acquisition stopped");
        pin(shown);
    }

    std::string Capture::source_blocker() const
    {
        if (source_index_)
        {
            return {};
        }
        if (trigger_.name.empty())
        {
            return "Nothing to trigger on: no channel shown and no stage";
        }
        if (trigger_.source == Source::stage and history_.stage(trigger_.name))
        {
            return "Stage '" + trigger_.label + "' cannot trigger: only the first 64 stages can";
        }
        return "Trigger source '" + trigger_.label + "' is not in this run";
    }

    void Capture::arm_single()
    {
        std::string const blocked = source_blocker();
        if (not blocked.empty())
        {
            log_.push_back({ Diagnostic::Severity::Warning, "Scope: single not armed: " + blocked });
            return;
        }
        if (mode_ != Mode::triggered)
        {
            set_mode(Mode::triggered);
        }
        go_live();
        pending_.reset();
        single_ = Single::armed;
    }

    void Capture::zoom(double factor, double fraction)
    {
        if (not stopped_)
        {
            timebase_ = std::clamp(timebase_ * factor, min_timebase, max_timebase);
            pending_.reset();
            return;
        }
        double const centre = pinned_t0_ + fraction * pinned_span_;
        double const span   = std::clamp(pinned_span_ * factor, min_timebase * horizontal_divisions,
                                         2.0 * history_seconds);
        pinned_t0_   = centre - fraction * span;
        pinned_span_ = span;
    }

    void Capture::pan(double fraction)
    {
        if (not stopped_)
        {
            stop();
            browsing_ = true;
        }
        pinned_t0_ += fraction * pinned_span_;
    }

    void Capture::reset_view()
    {
        if (timebase_ != chosen_timebase_)
        {
            set_timebase(chosen_timebase_);
        }
        if (browsing_)
        {
            run();
            return;
        }
        if (not stopped_ or pinned_.empty())
        {
            return;
        }
        pinned_span_ = chosen_span_;
        pinned_t0_   = pinned_.time.back() - pinned_span_;
        if (pinned_trigger_)
        {
            pinned_t0_ = *pinned_trigger_ - trigger_.pre * pinned_span_;
        }
    }

    Window Capture::window() const
    {
        if (not stopped_)
        {
            return live_window();
        }
        Window w;
        w.view     = View::stopped;
        w.data     = &pinned_;
        w.revision = revision_;
        w.span     = pinned_span_;
        w.segments = { Segment{ pinned_t0_, pinned_t0_ + pinned_span_, pinned_t0_ } };
        w.trigger  = pinned_trigger_;
        return w;
    }

    std::vector<LogEntry> Capture::take_log()
    {
        std::vector<LogEntry> out;
        out.swap(log_);
        return out;
    }

    bool Capture::hit(std::size_t index)
    {
        if (not source_index_)
        {
            return false;
        }
        if (trigger_.source == Source::stage)
        {
            return ((history_.fired[index] >> *source_index_) & 1u) != 0;
        }
        if (index == 0)
        {
            return false;
        }
        std::vector<double> const& v = history_.values[*source_index_];
        double const a = v[index - 1];
        double const b = v[index];
        if (std::isnan(a) or std::isnan(b))
        {
            return false;
        }
        if (trigger_.edge == Edge::rising)
        {
            return a < trigger_.level and b >= trigger_.level;
        }
        return a > trigger_.level and b <= trigger_.level;
    }

    void Capture::resolve_source()
    {
        source_index_.reset();
        if (trigger_.source == Source::stage)
        {
            result<std::size_t> const stage = history_.stage(trigger_.name);
            if (stage and *stage < max_trigger_stages)
            {
                source_index_ = *stage;
            }
        }
        else if (result<std::size_t> const channel = history_.channel(trigger_.name))
        {
            source_index_ = *channel;
        }
    }

    void Capture::trim()
    {
        constexpr double slack = 5.0;
        if (history_.empty())
        {
            return;
        }
        double const newest = history_.time.back();
        if (newest - history_.time.front() <= history_seconds + slack and history_.size() <= max_samples)
        {
            return;
        }
        std::size_t cut = history_.lower_bound(newest - history_seconds);
        std::size_t const keep = max_samples * 3 / 4;
        if (history_.size() - cut > keep)
        {
            cut = history_.size() - keep;
        }
        if (held_trigger_ and history_.lower_bound(*held_trigger_ - trigger_.pre * span()) < cut)
        {
            save_held();
        }
        auto const erase = [cut](auto& v) { v.erase(v.begin(), v.begin() + std::ptrdiff_t(cut)); };
        erase(history_.time);
        erase(history_.fired);
        for (auto& v : history_.values)
        {
            erase(v);
        }
    }

    void Capture::save_held()
    {
        if (not held_trigger_ or held_saved_)
        {
            return;
        }
        ++revision_;
        held_       = history_.slice(*held_trigger_ - trigger_.pre * span(), *held_trigger_ + post());
        held_saved_ = true;
    }

    void Capture::cancel_single(char const* why)
    {
        if (single_ == Single::idle)
        {
            return;
        }
        single_ = Single::idle;
        log_.push_back({ Diagnostic::Severity::Info, std::string("Scope: single cancelled, ") + why });
    }

    Window Capture::live_window() const
    {
        Window w;
        w.data     = &history_;
        w.revision = revision_;
        w.span     = span();
        double const span = w.span;

        bool const held_recent = held_trigger_ and clock_ - held_clock_ <= 2.0 * span + trigger_.holdoff;
        auto const show_held = [&](bool waiting)
        {
            double const t = *held_trigger_;
            w.view     = View::triggered;
            if (held_saved_)
            {
                w.data = &held_;
            }
            w.segments = { Segment{ t - trigger_.pre * span, t + post(), t - trigger_.pre * span } };
            w.trigger  = t;
            w.waiting  = waiting;
        };

        if (single_ != Single::idle)
        {
            w.view    = View::waiting;
            w.waiting = true;
            if (held_trigger_)
            {
                show_held(true);
            }
            return w;
        }
        if (mode_ == Mode::triggered)
        {
            if (held_trigger_ and (trigger_.sweep == Sweep::normal or held_recent))
            {
                show_held(not held_recent);
                return w;
            }
            if (trigger_.sweep == Sweep::normal)
            {
                w.view    = View::waiting;
                w.waiting = true;
                return w;
            }
        }
        if (history_.empty())
        {
            return w;
        }

        double const now = history_.time.back();
        if (mode_ == Mode::scan)
        {
            double const start = std::floor(now / span) * span;
            double const gap   = 0.025 * span;
            w.view     = View::scan;
            w.segments = { Segment{ start, now, start } };
            if (now - span + gap < start)
            {
                w.segments.push_back(Segment{ now - span + gap, start, start - span });
            }
            w.write = (now - start) / span;
            return w;
        }
        w.view = View::roll;
        if (mode_ == Mode::triggered)
        {
            w.view = View::free_run;
        }
        w.segments = { Segment{ now - span, now, now - span } };
        return w;
    }

    void Capture::pin(Window const& shown)
    {
        ++revision_;
        pinned_trigger_ = shown.trigger;
        pinned_span_    = shown.span;
        chosen_span_    = chosen_timebase_ * horizontal_divisions;
        pinned_t0_      = 0.0;
        if (not shown.segments.empty())
        {
            pinned_t0_ = shown.segments.front().origin;
        }
        if (shown.view == View::scan and not history_.empty())
        {
            pinned_t0_ = history_.time.back() - shown.span;
        }
        pinned_  = *shown.data;
        stopped_ = true;
    }

    void attach(Capture& capture, Readers& readers, std::string id, std::function<double()> read)
    {
        capture.add_channel(std::move(id));
        readers.push_back(std::move(read));
    }

    void detach(Capture& capture, Readers& readers, std::string_view id)
    {
        result<std::size_t> const index = capture.remove_channel(id);
        // Without an engine the capture keeps its channels but has no reader.
        if (index and *index < readers.size())
        {
            readers.erase(readers.begin() + std::ptrdiff_t(*index));
        }
    }
}
