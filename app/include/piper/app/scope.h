#ifndef PIPER_APP_SCOPE_H
#define PIPER_APP_SCOPE_H

#include <array>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "piper/app/scope_capture.h"
#include "piper/diagnostic.h"

namespace piper::studio::scope
{
    // What a cached drawing or measurement was computed from.
    struct Picture
    {
        Samples const*       data{nullptr};
        uint64_t             revision{0};
        double               span{0.0};
        std::vector<Segment> segments;
        int                  columns{0};

        bool operator==(Picture const&) const = default;
    };

    // Screen fraction and value.
    struct TracePoint
    {
        double x;
        double y;
    };

    struct Channel
    {
        std::string name;
        bool        on{true};
        Scale       scale;
        // Off once the scale is set by hand or by Auto-set.
        bool        auto_range{true};
        AutoRange   range;
        Picture     traced;
        // One line per screen segment.
        std::vector<std::vector<TracePoint>> lines;
        Picture      measured;
        Measurements measurements;
    };

    enum class Cursors
    {
        off,
        time,
        level,
    };

    // Oscilloscope of one document.
    struct Scope
    {
        Capture              capture;
        std::vector<Channel> channels;
        int                  selected{0};
        Cursors              cursors{Cursors::off};
        // The mouse was over the screen when last drawn, with no popup open and no field being edited.
        bool                 hovered{false};
        // Time cursors as screen fractions; level cursors in divisions from the centre.
        std::array<double, 2> time_cursors{ 0.3, 0.6 };
        std::array<double, 2> level_cursors{ 1.0, -1.0 };
        // Capture revision of the stopped picture last ranged.
        uint64_t             ranged{0};
        // One reader per capture channel, valid until the next engine build.
        std::vector<std::function<double()>> readers;
        std::vector<double>                  values;
    };

    using Log = std::function<void(Diagnostic::Severity, std::string)>;

    // Keeps the channel list in step with the graph's named outputs, settings kept by name.
    void sync_channels(Scope& scope, std::vector<std::string> const& outputs);
    // Samples every reader for one base tick.
    void record(Scope& scope, double time, uint64_t fired);
    // Fits every channel's scale once, and the timebase of a live picture. A
    // stopped picture keeps its samples and its time view.
    void auto_set(Scope& scope, Window const& shown, Log const& log);
    // Toolbar, screen and channel list in the current ImGui window; needs an
    // ImPlot context. `acquiring` while the engine runs and feeds record().
    void draw(Scope& scope, std::vector<std::string> const& stages, bool acquiring, Log const& log);
}

#endif
