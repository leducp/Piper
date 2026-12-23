#ifndef PIPER_APP_SCOPE_H
#define PIPER_APP_SCOPE_H

#include <array>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include <imgui.h>

#include "piper/app/scope_capture.h"
#include "piper/app/scope_measure.h"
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
        Signal      signal;
        // Index into the theme's channel colours, kept for the channel's life.
        std::size_t colour{0};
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
        // The CSV button was clicked in the last draw(); the host asks for a file.
        bool                 export_csv{false};
        // Time cursors as screen fractions; level cursors in divisions from the centre.
        std::array<double, 2> time_cursors{ 0.3, 0.6 };
        std::array<double, 2> level_cursors{ 1.0, -1.0 };
        // Capture revision of the stopped picture last ranged.
        uint64_t             ranged{0};
        // Id of the channel a middle press started on; it closes on release over the same channel.
        std::string          middle_press;
        // Valid until the next engine build.
        Readers              readers;
        std::vector<double>  values;
    };

    using Log = std::function<void(Diagnostic::Severity, std::string)>;

    // Keeps the channel list in step with these signals; settings are kept by id.
    void sync_channels(Scope& scope, std::vector<Signal> const& signals);
    // Samples every reader for one base tick.
    void record(Scope& scope, double time, uint64_t fired);
    ImU32 channel_colour(Channel const& channel);
    // Lowest colour index none of `taken` uses.
    std::size_t free_colour(std::vector<Channel> const& taken);
    // Fits every channel's scale once, and the timebase of a live picture. A
    // stopped picture keeps its samples and its time view.
    void auto_set(Scope& scope, Window const& shown, Log const& log);
    // Toolbar, screen and channel list in the current ImGui window; needs an
    // ImPlot context. `acquiring` while the engine runs and feeds record().
    // Returns the id of the channel middle-clicked to close, if any.
    std::string draw(Scope& scope, std::vector<std::string> const& stages, bool acquiring, Log const& log);
}

#endif
