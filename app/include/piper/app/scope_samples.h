#ifndef PIPER_APP_SCOPE_SAMPLES_H
#define PIPER_APP_SCOPE_SAMPLES_H

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "piper/errors.h"

namespace piper::studio::scope
{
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
}

#endif
