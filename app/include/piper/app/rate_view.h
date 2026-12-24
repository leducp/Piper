#ifndef PIPER_APP_RATE_VIEW_H
#define PIPER_APP_RATE_VIEW_H

#include <string>
#include <string_view>
#include <vector>

#include "piper/app/live_timeline.h"
#include "piper/color.h"
#include "piper/errors.h"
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

    // Both null when the pin does not exist.
    struct PinEnd
    {
        Node const*      node{nullptr};
        Attribute const* attr{nullptr};
    };
    PinEnd find_pin(Graph const& graph, PinRef const& ref);
    // Data type of the output the wire leaves, else the one saved with the wire.
    std::string wire_type(Graph const& graph, Link const& link);

    // An empty `displayed` stage stands for all stages.
    bool attr_active_in_stage(Node const& node, Attribute const& attr, std::string_view displayed);
    bool node_active_in_stage(Node const& node, std::string_view displayed);

    // The pin's own stages, else its node's stage.
    std::vector<std::string_view> pin_stages(Node const& node, Attribute const& attr);
    // The pin runs on a stage other than its node's.
    bool staged_elsewhere(Node const& node, Attribute const& attr);
    // The displayed stage when the pin runs on it, else the pin's first stage.
    std::string_view pin_stage(Node const& node, Attribute const& attr, std::string_view displayed);

    result<rgba> stage_colour(Graph const& graph, std::string_view stage);

    // Stages on which the consumer reads the previous tick's value: those that
    // run before every stage of the producer, in graph order. Only the
    // displayed stage counts when the consumer runs on it. A wire out of a label
    // carries the output feeding the label; a wire into one is never a read.
    std::vector<std::string_view> previous_tick_stages(Graph const& graph, Link const& link,
                                                       std::string_view displayed);

    // Stage of the consumer pin, else of the producer pin when the consumer
    // is not a node; empty when neither end is a node pin.
    std::string_view wire_stage(Graph const& graph, Link const& link, std::string_view displayed);

    // Mean seconds between two runs of the node, jitter aside: it runs once
    // each time one of its stages does. 0 when none does.
    double run_period(Graph const& graph, Node const& node, LiveTimeline const& timeline);

    // "control, sample".
    std::string join_stages(std::vector<std::string_view> const& stages);
    std::string format_rate(double hz);
    // "control 1 kHz", "sample 50 Hz ±3 ticks".
    std::string stage_rate_label(std::string_view stage, StageTiming timing, nanoseconds tick);
}

#endif
