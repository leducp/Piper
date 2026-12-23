#ifndef PIPER_APP_SCOPE_CAPTURE_H
#define PIPER_APP_SCOPE_CAPTURE_H

#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "piper/diagnostic.h"
#include "piper/errors.h"

namespace piper::studio::scope
{
    constexpr int horizontal_divisions = 10;
    constexpr int vertical_divisions   = 8;
    // One `fired` bit per stage: later stages cannot trigger.
    constexpr std::size_t max_trigger_stages = 64;

    // What a channel reads. The id is tagged by kind: an external output named
    // "gain.out" and a probe on gain.out are two channels with one label.
    struct Signal
    {
        std::string id;
        std::string label;
        bool        probe{false};
    };

    std::string external_id(std::string_view name);

    // Base ticks of a run: one sample per tick for every channel. Bit i of
    // `fired` is set when stages[i] ran on that tick.
    struct Samples
    {
        // Channel ids.
        std::vector<std::string>         ids;
        std::vector<std::string>         stages;
        std::vector<double>              time;
        std::vector<uint64_t>            fired;
        std::vector<std::vector<double>> values;

        std::size_t size() const   { return time.size(); }
        bool        empty() const  { return time.empty(); }
        result<std::size_t> channel(std::string_view id) const;
        result<std::size_t> stage(std::string_view name) const;
        // First sample at or after t.
        std::size_t lower_bound(double t) const;
        // First sample after t.
        std::size_t upper_bound(double t) const;
        // Copy of the samples with time in [t0, t1].
        Samples slice(double t0, double t1) const;
        // Value held at t (the latest sample at or before t); not found outside the data.
        result<double> value_at(std::size_t channel, double t) const;
    };

    // Samples with time in [from, to] are drawn at screen fraction (t - origin) / span.
    struct Segment
    {
        double from;
        double to;
        double origin;

        bool operator==(Segment const&) const = default;
    };

    enum class View
    {
        empty,
        scan,
        roll,
        triggered,
        free_run,
        waiting,
        stopped,
    };

    struct Window
    {
        View                  view{View::empty};
        Samples const*        data{nullptr};
        // Changes when samples already shown through `data` are dropped or replaced.
        uint64_t              revision{0};
        double                span{1.0};
        std::vector<Segment>  segments;
        // Scan write position as a screen fraction; negative elsewhere.
        double                write{-1.0};
        std::optional<double> trigger;
        // Normal sweep with no recent trigger: the held capture stays on screen.
        bool                  waiting{false};

        // Time drawn at screen fraction f; not found in the scan gap or off the data.
        result<double> time_at(double fraction) const;
        // time_at(to) - time_at(from); not found when either has no time.
        result<double> interval(double from, double to) const;
        // Contiguous time range on screen, for measurements.
        std::pair<double, double> range() const;
    };

    enum class Mode
    {
        scan,
        roll,
        triggered,
    };

    enum class Sweep
    {
        automatic,
        normal,
    };

    enum class Edge
    {
        rising,
        falling,
    };

    enum class Source
    {
        channel,
        stage,
    };

    struct Trigger
    {
        Source      source{Source::channel};
        // The channel's id or the stage's name, and what messages call it.
        std::string name;
        std::string label;
        double      level{0.0};
        Edge        edge{Edge::rising};
        // Fraction of the window before the trigger.
        double      pre{0.2};
        double      holdoff{0.0};
        Sweep       sweep{Sweep::automatic};
    };

    enum class Single
    {
        idle,
        armed,
        // Latched; completing the post-trigger part.
        triggered,
    };

    struct LogEntry
    {
        Diagnostic::Severity severity;
        std::string          text;
    };

    // Acquisition, triggering and held captures of the scope. Times are in
    // seconds of the run's clock.
    class Capture
    {
    public:
        static constexpr double history_seconds = 20.0;
        static constexpr std::size_t max_samples = 1'000'000;
        static constexpr double min_timebase = 1.0e-4;
        static constexpr double max_timebase = 2.0;

        // New run: history dropped and laid out for these channels and stages.
        // A held capture stays on screen; a pending Single is cancelled.
        void restart(std::vector<std::string> channels, std::vector<std::string> stages);
        // values[i] is channels[i]; bit i of fired is stages[i].
        void record(double time, uint64_t fired, std::span<double const> values);
        // Joins the run with no samples before now; returns its index.
        std::size_t add_channel(std::string id);
        // Returns the index the channel had.
        result<std::size_t> remove_channel(std::string_view id);

        Samples const& history() const { return history_; }
        // Not found until the channel has a sample.
        result<double> latest(std::string_view channel_id) const;

        double timebase() const { return timebase_; }
        double span() const     { return timebase_ * horizontal_divisions; }
        void   set_timebase(double seconds_per_division);
        // Next 1-2-5 seconds per division of what is shown: the live timebase,
        // or the stopped view zoomed around its centre.
        void   step_timebase(int steps);

        Mode mode() const { return mode_; }
        // Back to live; cancels a pending Single.
        void set_mode(Mode mode);

        Trigger const& trigger() const { return trigger_; }
        // Restarts the trigger search; a pending Single re-arms, or is cancelled without a source.
        void set_trigger(Trigger trigger);
        // Falls back to the first channel, else the first stage, when the
        // trigger source is not among these; logs the change. Follows its label.
        void check_source(std::span<Signal const> channels, std::span<std::string const> stages);

        // Why the trigger source cannot be armed; empty when it can.
        std::string source_blocker() const;

        bool   running() const { return not stopped_; }
        // Back to live: drops the held view and cancels a pending Single.
        void   run();
        // Pins what is on screen; the view becomes browsable.
        void   stop();
        void   arm_single();
        Single single() const { return single_; }
        // Logs why when a Single was pending.
        void   cancel_single(char const* why);

        // Around a screen fraction. Live, changes the timebase.
        void zoom(double factor, double fraction);
        // Browses the history: a live picture freezes first.
        void pan(double fraction);
        // Undoes zoom() and pan(): back to the last timebase chosen otherwise, and
        // to live when pan() froze the picture. A capture stopped on purpose stays.
        void reset_view();

        Window window() const;

        // Messages since the last call, oldest first.
        std::vector<LogEntry> take_log();

    private:
        bool   hit(std::size_t index);
        double post() const { return (1.0 - trigger_.pre) * span(); }
        void   resolve_source();
        // Drops the pinned picture.
        void   go_live();
        void   trim();
        // Copies the held capture out of the history before its samples go.
        void   save_held();
        Window live_window() const;
        void   pin(Window const& shown);

        Samples               history_;
        double                timebase_{0.1};
        // The timebase zoom() started from.
        double                chosen_timebase_{0.1};
        Mode                  mode_{Mode::scan};
        Trigger               trigger_;
        std::optional<std::size_t> source_index_;
        // Seconds acquired, monotonic across restarts.
        double                clock_{0.0};
        std::optional<double> last_time_;
        uint64_t              revision_{0};

        bool                  stopped_{false};
        // Stopped by pan(), not on purpose.
        bool                  browsing_{false};
        Samples               pinned_;
        double                pinned_t0_{0.0};
        double                pinned_span_{1.0};
        double                chosen_span_{1.0};
        std::optional<double> pinned_trigger_;

        // Triggered sweep: capture in progress, then the latest complete one,
        // read from the history until it is saved to held_.
        std::optional<double> pending_;
        double                rearm_at_{0.0};
        Samples               held_;
        bool                  held_saved_{false};
        std::optional<double> held_trigger_;
        double                held_clock_{0.0};

        Single                single_{Single::idle};
        double                single_at_{0.0};

        std::vector<LogEntry> log_;
    };

    // One reader per capture channel, in the same order.
    using Readers = std::vector<std::function<double()>>;

    void attach(Capture& capture, Readers& readers, std::string id, std::function<double()> read);
    void detach(Capture& capture, Readers& readers, std::string_view id);

    struct Measurements
    {
        std::size_t count{0};
        double      min{0.0};
        double      max{0.0};
        double      peak_to_peak{0.0};
        double      mean{0.0};
        double      rms{0.0};
        // Rising crossings of the mean with 10 % pk-pk hysteresis; none without two of them.
        std::optional<double> frequency;
    };

    Measurements measure(Samples const& data, std::size_t channel, double t0, double t1);

    struct Extent
    {
        std::size_t count{0};
        double      min{0.0};
        double      max{0.0};
    };

    // Min and max only, for ranging.
    Extent extent(Samples const& data, std::size_t channel, double t0, double t1);

    // Per pixel column min/max, so a one-sample spike always reaches the screen.
    struct Column
    {
        bool   any{false};
        double first{0.0};
        double last{0.0};
        double min{0.0};
        double max{0.0};
    };

    // Columns of one segment over `columns` pixels spanning `span` seconds.
    std::vector<Column> envelope(Samples const& data, std::size_t channel, Segment const& segment,
                                 double span, int columns);

    // 1-2-5 ladder.
    double ceil_125(double value);
    double step_125(double value, int steps);

    // Units per division and offset in divisions.
    struct Scale
    {
        double per_division{1.0};
        double offset{0.0};
    };

    // Fits [lo, hi] into six of the eight divisions, offset snapped to half a division.
    Scale fit(double lo, double hi);
    // Timebase showing about two periods; the current one without a frequency.
    double fit_timebase(std::optional<double> frequency, double current);

    // Grows the scale as soon as the signal leaves the screen; shrinks it only
    // after the signal stayed inside a smaller scale for `settle` seconds.
    class AutoRange
    {
    public:
        static constexpr double settle = 2.0;

        // Returns true when the scale changed.
        bool update(double lo, double hi, double now);
        void reset() { valid_ = false; shrink_since_.reset(); }
        Scale const& scale() const { return scale_; }

    private:
        bool                  valid_{false};
        Scale                 scale_;
        std::optional<double> shrink_since_;
    };
}

#endif
