#ifndef PIPER_APP_RATE_VIEW_H
#define PIPER_APP_RATE_VIEW_H

#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "piper/app/live_timeline.h"
#include "piper/color.h"
#include "piper/graph.h"
#include "piper/link.h"
#include "piper/node.h"

namespace piper::studio
{
    enum class ColourBy
    {
        rate,
        type,
    };

    // An empty `displayed` stage stands for all stages.
    bool attr_active_in_stage(Node const& node, Attribute const& attr, std::string_view displayed);
    bool node_active_in_stage(Node const& node, std::string_view displayed);

    // The pin's own stages, else its node's stage.
    std::vector<std::string_view> pin_stages(Node const& node, Attribute const& attr);
    // The pin runs on a stage other than its node's.
    bool staged_elsewhere(Node const& node, Attribute const& attr);
    // The displayed stage when the pin runs on it, else the pin's first stage.
    std::string_view pin_stage(Node const& node, Attribute const& attr, std::string_view displayed);

    std::optional<rgba> stage_colour(Graph const& graph, std::string_view stage);

    // The consumer's first read in a tick sees the previous tick's value: the
    // pins share no stage and no producer stage runs before the consumer's
    // earliest stage, in graph order. False when an end is not a node pin.
    bool reads_previous_tick(Graph const& graph, Link const& link);

    // Stage of the consumer pin, else of the producer pin when the consumer
    // is not a node; empty when neither end is a node pin.
    std::string_view wire_stage(Graph const& graph, Link const& link, std::string_view displayed);

    std::string format_rate(double hz);
    // "control 1 kHz", "sample 50 Hz ±3 ticks".
    std::string stage_rate_label(std::string_view stage, StageTiming timing, nanoseconds tick);
}

#endif
