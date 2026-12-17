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
#include "piper/diagnostic.h"

namespace piper::studio::scope
{
    struct Channel
    {
        std::string name;
        // Reads an output pin probed on the canvas rather than a named external output.
        bool        probe{false};
        // Index into the theme's channel colours, kept for the channel's life.
        std::size_t colour{0};
        bool        on{true};
        Scale       scale;
        // Off once the scale is set by hand or by Auto-set.
        bool        auto_range{true};
        AutoRange   range;
        // Extent auto range last read, and what it was read from.
        struct Ranged
        {
            Samples const* data{nullptr};
            uint64_t       revision{0};
            double         t0{0.0};
            double         t1{0.0};
            Extent         extent;
        };
        std::optional<Ranged> ranged;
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
        // Time cursors as screen fractions; level cursors in divisions from the centre.
        std::array<double, 2> time_cursors{ 0.3, 0.6 };
        std::array<double, 2> level_cursors{ 1.0, -1.0 };
        int                  dragged_cursor{-1};
        // Channel a middle press started on; it closes on release over the same channel.
        std::string          middle_press;
        // One reader per capture channel, valid until the next engine build.
        std::vector<std::function<float()>> readers;
        std::vector<float>                  values;
    };

    using Log = std::function<void(Diagnostic::Severity, std::string)>;

    // Keeps the channel list in step with the graph's named outputs, then the probes; settings kept by name.
    void sync_channels(Scope& scope, std::vector<std::string> const& outputs,
                       std::vector<std::string> const& probes);
    // Samples every reader for one base tick.
    void record(Scope& scope, double time, uint64_t fired);
    ImU32 channel_colour(Channel const& channel);
    // Lowest colour index none of `taken` uses.
    std::size_t free_colour(std::vector<Channel> const& taken);
    // Toolbar, screen and channel list in the current ImGui window; `acquiring`
    // while the engine runs and feeds record(). Returns the channel
    // middle-clicked to close, if any.
    std::string draw(Scope& scope, std::vector<std::string> const& stages, bool acquiring, Log const& log);
}

#endif
