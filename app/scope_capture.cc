#include <algorithm>
#include <cmath>
#include <cstdio>
#include <limits>

#include "piper/app/scope_capture.h"

namespace piper::studio::scope
{
    std::string external_id(std::string_view name)
    {
        return "external:" + std::string{ name };
    }

    int Samples::channel(std::string_view id) const
    {
        for (std::size_t i = 0; i < ids.size(); ++i)
        {
            if (ids[i] == id)
            {
                return int(i);
            }
        }
        return -1;
    }

    int Samples::stage(std::string_view name) const
    {
        for (std::size_t i = 0; i < stages.size(); ++i)
        {
            if (stages[i] == name)
            {
                return int(i);
            }
        }
        return -1;
    }

    std::size_t Samples::lower_bound(double t) const
    {
        return std::size_t(std::lower_bound(time.begin(), time.end(), t) - time.begin());
    }

    std::size_t Samples::upper_bound(double t) const
    {
        return std::size_t(std::upper_bound(time.begin(), time.end(), t) - time.begin());
    }

    Samples Samples::slice(double t0, double t1) const
    {
        Samples out;
        out.ids    = ids;
        out.stages = stages;
        std::size_t const i0 = lower_bound(t0);
        std::size_t const i1 = std::max(i0, upper_bound(t1));
        out.time.assign(time.begin() + std::ptrdiff_t(i0), time.begin() + std::ptrdiff_t(i1));
        out.fired.assign(fired.begin() + std::ptrdiff_t(i0), fired.begin() + std::ptrdiff_t(i1));
        out.values.resize(values.size());
        for (std::size_t c = 0; c < values.size(); ++c)
        {
            out.values[c].assign(values[c].begin() + std::ptrdiff_t(i0), values[c].begin() + std::ptrdiff_t(i1));
        }
        return out;
    }

    std::optional<double> Samples::value_at(int channel, double t) const
    {
        if (channel < 0 or std::size_t(channel) >= values.size() or empty())
        {
            return std::nullopt;
        }
        if (t < time.front() or t > time.back())
        {
            return std::nullopt;
        }
        double const v = values[std::size_t(channel)][upper_bound(t) - 1];
        if (std::isnan(v))
        {
            return std::nullopt;
        }
        return v;
    }

    std::optional<double> Window::time_at(double fraction) const
    {
        for (auto const& s : segments)
        {
            double const t = s.origin + fraction * span;
            if (t < s.from or t > s.to)
            {
                continue;
            }
            if (data == nullptr or data->empty() or t < data->time.front() or t > data->time.back())
            {
                return std::nullopt;
            }
            return t;
        }
        return std::nullopt;
    }

    std::optional<double> Window::interval(double from, double to) const
    {
        std::optional<double> const a = time_at(from);
        std::optional<double> const b = time_at(to);
        if (not a or not b)
        {
            return std::nullopt;
        }
        return *b - *a;
    }

    std::pair<double, double> Window::range() const
    {
        if (segments.empty())
        {
            return { 0.0, 0.0 };
        }
        double lo = segments.front().from;
        double hi = segments.front().to;
        for (auto const& s : segments)
        {
            lo = std::min(lo, s.from);
            hi = std::max(hi, s.to);
        }
        return { lo, hi };
    }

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

    int Capture::remove_channel(std::string_view id)
    {
        int const c = history_.channel(id);
        if (c < 0)
        {
            return -1;
        }
        history_.ids.erase(history_.ids.begin() + c);
        history_.values.erase(history_.values.begin() + c);
        resolve_source();
        return c;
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

    std::optional<double> Capture::latest(std::string_view channel) const
    {
        int const c = history_.channel(channel);
        if (c < 0 or history_.empty())
        {
            return std::nullopt;
        }
        double const v = history_.values[std::size_t(c)].back();
        if (std::isnan(v))
        {
            return std::nullopt;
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
        mode_     = mode;
        stopped_  = false;
        browsing_ = false;
        pinned_  = Samples{};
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
        if (source_index_ < 0)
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

    void Capture::run()
    {
        cancel_single("acquisition restarted");
        stopped_  = false;
        browsing_ = false;
        pinned_   = Samples{};
        pinned_trigger_.reset();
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
        if (source_index_ >= 0)
        {
            return {};
        }
        if (trigger_.name.empty())
        {
            return "Nothing to trigger on: no channel shown and no stage";
        }
        if (trigger_.source == Source::stage and history_.stage(trigger_.name) >= int(max_trigger_stages))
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
        stopped_  = false;
        browsing_ = false;
        pinned_   = Samples{};
        pinned_trigger_.reset();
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
        if (source_index_ < 0)
        {
            return false;
        }
        if (trigger_.source == Source::stage)
        {
            return ((history_.fired[index] >> unsigned(source_index_)) & 1u) != 0;
        }
        if (index == 0)
        {
            return false;
        }
        std::vector<double> const& v = history_.values[std::size_t(source_index_)];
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
        source_index_ = -1;
        if (trigger_.name.empty())
        {
            return;
        }
        if (trigger_.source == Source::stage)
        {
            int const s = history_.stage(trigger_.name);
            if (s < int(max_trigger_stages))
            {
                source_index_ = s;
            }
            return;
        }
        source_index_ = history_.channel(trigger_.name);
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

    Extent extent(Samples const& data, int channel, double t0, double t1)
    {
        Extent e;
        if (channel < 0 or std::size_t(channel) >= data.values.size())
        {
            return e;
        }
        std::vector<double> const& v = data.values[std::size_t(channel)];
        std::size_t const i0 = data.lower_bound(t0);
        std::size_t const i1 = std::max(i0, data.upper_bound(t1));
        for (std::size_t i = i0; i < i1; ++i)
        {
            double const x = v[i];
            if (std::isnan(x))
            {
                continue;
            }
            if (e.count == 0)
            {
                e.min = x;
                e.max = x;
            }
            e.min = std::min(e.min, x);
            e.max = std::max(e.max, x);
            ++e.count;
        }
        return e;
    }

    void attach(Capture& capture, Readers& readers, std::string id, std::function<double()> read)
    {
        capture.add_channel(std::move(id));
        readers.push_back(std::move(read));
    }

    void detach(Capture& capture, Readers& readers, std::string_view id)
    {
        int const c = capture.remove_channel(id);
        // Without an engine the capture keeps its channels but has no reader.
        if (c >= 0 and std::size_t(c) < readers.size())
        {
            readers.erase(readers.begin() + c);
        }
    }

    Measurements measure(Samples const& data, int channel, double t0, double t1)
    {
        Measurements m;
        if (channel < 0 or std::size_t(channel) >= data.values.size())
        {
            return m;
        }
        std::vector<double> const& v = data.values[std::size_t(channel)];
        std::size_t const i0 = data.lower_bound(t0);
        std::size_t const i1 = std::max(i0, data.upper_bound(t1));
        double sum     = 0.0;
        double squares = 0.0;
        for (std::size_t i = i0; i < i1; ++i)
        {
            double const x = v[i];
            if (std::isnan(x))
            {
                continue;
            }
            if (m.count == 0)
            {
                m.min = x;
                m.max = x;
            }
            m.min = std::min(m.min, x);
            m.max = std::max(m.max, x);
            sum     += x;
            squares += x * x;
            ++m.count;
        }
        if (m.count == 0)
        {
            return m;
        }
        m.mean         = sum / double(m.count);
        m.rms          = std::sqrt(squares / double(m.count));
        m.peak_to_peak = m.max - m.min;
        if (not (m.peak_to_peak > 0.0))
        {
            return m;
        }

        double const hysteresis = 0.1 * m.peak_to_peak;
        bool   below  = false;
        double first  = 0.0;
        double last   = 0.0;
        int    rising = 0;
        for (std::size_t i = i0; i < i1; ++i)
        {
            double const x = v[i] - m.mean;
            if (std::isnan(x))
            {
                continue;
            }
            if (x < -hysteresis)
            {
                below = true;
            }
            if (below and x > hysteresis)
            {
                below = false;
                if (rising == 0)
                {
                    first = data.time[i];
                }
                last = data.time[i];
                ++rising;
            }
        }
        if (rising >= 2 and last > first)
        {
            m.frequency = double(rising - 1) / (last - first);
        }
        return m;
    }

    std::vector<Column> envelope(Samples const& data, int channel, Segment const& segment,
                                 double span, int columns)
    {
        std::vector<Column> out(std::size_t(std::max(columns, 0)));
        if (channel < 0 or std::size_t(channel) >= data.values.size() or columns <= 0 or not (span > 0.0))
        {
            return out;
        }
        std::vector<double> const& v = data.values[std::size_t(channel)];
        std::size_t const end = data.upper_bound(segment.to);
        std::size_t i = data.lower_bound(segment.from);
        int const from = int((segment.from - segment.origin) / span * double(columns));
        for (int c = std::max(from, 0); c < columns and i < end; ++c)
        {
            std::size_t next = end;
            if (c + 1 < columns)
            {
                next = std::min(end, data.lower_bound(segment.origin + double(c + 1) / double(columns) * span));
            }
            std::size_t begin = i;
            double lo = std::numeric_limits<double>::infinity();
            double hi = -lo;
            // NaN compares false: it never wins.
            for (; i < next; ++i)
            {
                lo = std::min(lo, v[i]);
                hi = std::max(hi, v[i]);
            }
            if (lo > hi)
            {
                continue;
            }
            std::size_t last = next - 1;
            while (std::isnan(v[begin]))
            {
                ++begin;
            }
            while (std::isnan(v[last]))
            {
                --last;
            }
            out[std::size_t(c)] = Column{ true, v[begin], v[last], lo, hi };
        }
        return out;
    }

    double ladder_value(long index)
    {
        constexpr double mantissa[] = { 1.0, 2.0, 5.0 };
        long decade = index / 3;
        long step   = index % 3;
        if (step < 0)
        {
            step   += 3;
            decade -= 1;
        }
        return mantissa[step] * std::pow(10.0, double(decade));
    }

    long ladder_index(double value)
    {
        double const decade = std::floor(std::log10(value));
        double const m      = value / std::pow(10.0, decade);
        long const base     = long(decade) * 3;
        constexpr double tolerance = 1.0e-9;
        if (m <= 1.0 + tolerance)
        {
            return base;
        }
        if (m <= 2.0 + tolerance)
        {
            return base + 1;
        }
        if (m <= 5.0 + tolerance)
        {
            return base + 2;
        }
        return base + 3;
    }

    double ceil_125(double value)
    {
        if (not (value > 0.0) or std::isinf(value))
        {
            return 1.0;
        }
        return ladder_value(ladder_index(value));
    }

    double step_125(double value, int steps)
    {
        if (not (value > 0.0) or std::isinf(value))
        {
            return 1.0;
        }
        return ladder_value(ladder_index(value) + steps);
    }

    Scale fit(double lo, double hi)
    {
        double range = hi - lo;
        if (not (range > 0.0))
        {
            range = std::max(std::abs(lo), std::abs(hi));
        }
        if (not (range > 0.0))
        {
            range = 1.0;
        }
        Scale s;
        s.per_division = ceil_125(range / 6.0);
        s.offset       = 0.0 - std::round((lo + hi) / 2.0 / s.per_division * 2.0) / 2.0;
        return s;
    }

    double fit_timebase(std::optional<double> frequency, double current)
    {
        if (not frequency or not (*frequency > 0.0))
        {
            return current;
        }
        double const wanted = 2.0 / (*frequency * horizontal_divisions);
        return std::clamp(ceil_125(wanted), Capture::min_timebase, Capture::max_timebase);
    }

    bool AutoRange::update(double lo, double hi, double now)
    {
        if (not (lo <= hi))
        {
            return false;
        }
        Scale const wanted = fit(lo, hi);
        if (not valid_)
        {
            valid_ = true;
            scale_ = wanted;
            shrink_since_.reset();
            return true;
        }
        double const half   = vertical_divisions / 2.0;
        double const top    = (half - scale_.offset) * scale_.per_division;
        double const bottom = (-half - scale_.offset) * scale_.per_division;
        if (lo < bottom or hi > top)
        {
            scale_ = wanted;
            shrink_since_.reset();
            return true;
        }
        if (wanted.per_division >= scale_.per_division)
        {
            shrink_since_.reset();
            return false;
        }
        if (not shrink_since_)
        {
            shrink_since_ = now;
            return false;
        }
        if (now - *shrink_since_ < settle)
        {
            return false;
        }
        scale_ = wanted;
        shrink_since_.reset();
        return true;
    }
}
