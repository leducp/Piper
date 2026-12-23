#include <algorithm>
#include <cstdio>

#include "piper/app/rate_view.h"
#include "piper/engine/label_resolver.h"

namespace piper::studio
{
    bool attr_active_in_stage(Node const& node, Attribute const& attr, std::string_view displayed)
    {
        if (displayed.empty())
        {
            return true;
        }
        for (std::string_view s : pin_stages(node, attr))
        {
            if (s == displayed)
            {
                return true;
            }
        }
        return false;
    }

    bool node_active_in_stage(Node const& node, std::string_view displayed)
    {
        if (displayed.empty() or node.stage == displayed)
        {
            return true;
        }
        for (auto const& a : node.attrs)
        {
            if (not is_pin(a.role))
            {
                continue;
            }
            for (auto const& s : a.stages)
            {
                if (s == displayed)
                {
                    return true;
                }
            }
        }
        return false;
    }

    std::vector<std::string_view> pin_stages(Node const& node, Attribute const& attr)
    {
        std::vector<std::string_view> stages;
        if (attr.stages.empty())
        {
            if (not node.stage.empty())
            {
                stages.push_back(node.stage);
            }
            return stages;
        }
        for (auto const& s : attr.stages)
        {
            stages.push_back(s);
        }
        return stages;
    }

    bool staged_elsewhere(Node const& node, Attribute const& attr)
    {
        for (auto const& s : attr.stages)
        {
            if (s != node.stage)
            {
                return true;
            }
        }
        return false;
    }

    std::string_view pin_stage(Node const& node, Attribute const& attr, std::string_view displayed)
    {
        std::vector<std::string_view> const stages = pin_stages(node, attr);
        if (stages.empty())
        {
            return {};
        }
        if (std::find(stages.begin(), stages.end(), displayed) != stages.end())
        {
            return displayed;
        }
        return stages.front();
    }

    std::optional<rgba> stage_colour(Graph const& graph, std::string_view stage)
    {
        Stage const* found = find_stage(graph, stage);
        if (found == nullptr)
        {
            return std::nullopt;
        }
        return found->color;
    }

    struct PinEnd
    {
        Node const*      node{nullptr};
        Attribute const* attr{nullptr};
    };

    PinEnd find_pin(Graph const& graph, PinRef const& ref)
    {
        PinEnd end;
        end.node = graph.find_node(ref.node);
        if (end.node != nullptr)
        {
            end.attr = end.node->find_attr(ref.attr);
        }
        if (end.attr == nullptr)
        {
            end.node = nullptr;
        }
        return end;
    }

    // Through a label_out, the output feeding its cluster.
    PinEnd producer_pin(Graph const& graph, Link const& link)
    {
        Label const* label = graph.find_label(link.from.node);
        if (label == nullptr)
        {
            return find_pin(graph, link.from);
        }
        engine::LabelSource const source = engine::find_label_source(graph, label->name);
        if (source.upstream == nullptr)
        {
            return {};
        }
        return find_pin(graph, source.upstream->from);
    }

    std::optional<std::size_t> stage_index(Graph const& graph, std::string_view stage)
    {
        Stage const* found = find_stage(graph, stage);
        if (found == nullptr)
        {
            return std::nullopt;
        }
        return std::size_t(found - graph.stages().data());
    }

    std::vector<std::string_view> previous_tick_stages(Graph const& graph, Link const& link,
                                                       std::string_view displayed)
    {
        PinEnd const from = producer_pin(graph, link);
        PinEnd const to   = find_pin(graph, link.to);
        if (from.node == nullptr or to.node == nullptr)
        {
            return {};
        }
        std::optional<std::size_t> first_write;
        for (std::string_view s : pin_stages(*from.node, *from.attr))
        {
            std::optional<std::size_t> const index = stage_index(graph, s);
            if (index.has_value() and (not first_write.has_value() or *index < *first_write))
            {
                first_write = index;
            }
        }
        if (not first_write.has_value())
        {
            return {};
        }
        std::vector<std::string_view> reads = pin_stages(*to.node, *to.attr);
        if (std::find(reads.begin(), reads.end(), displayed) != reads.end())
        {
            reads = { displayed };
        }
        std::erase_if(reads, [&](std::string_view s)
        {
            std::optional<std::size_t> const index = stage_index(graph, s);
            return not index.has_value() or *index >= *first_write;
        });
        return reads;
    }

    std::string_view wire_stage(Graph const& graph, Link const& link, std::string_view displayed)
    {
        PinEnd const to = find_pin(graph, link.to);
        if (to.node != nullptr)
        {
            return pin_stage(*to.node, *to.attr, displayed);
        }
        PinEnd const from = find_pin(graph, link.from);
        if (from.node != nullptr)
        {
            return pin_stage(*from.node, *from.attr, displayed);
        }
        return {};
    }

    double run_period(Graph const& graph, Node const& node, LiveTimeline const& timeline)
    {
        double runs_per_tick = 0.0;
        for (Stage const& stage : graph.stages())
        {
            if (node_active_in_stage(node, stage.name))
            {
                runs_per_tick += 1.0 / timeline.timing(stage.name).period;
            }
        }
        if (runs_per_tick == 0.0)
        {
            return 0.0;
        }
        return std::chrono::duration<double>(timeline.tick_period()).count() / runs_per_tick;
    }

    std::string join_stages(std::vector<std::string_view> const& stages)
    {
        std::string out;
        for (std::string_view s : stages)
        {
            if (not out.empty())
            {
                out += ", ";
            }
            out += s;
        }
        return out;
    }

    std::string format_rate(double hz)
    {
        char buf[32];
        if (hz >= 1000.0)
        {
            std::snprintf(buf, sizeof(buf), "%.4g kHz", hz / 1000.0);
        }
        else
        {
            std::snprintf(buf, sizeof(buf), "%.4g Hz", hz);
        }
        return buf;
    }

    std::string stage_rate_label(std::string_view stage, StageTiming timing, nanoseconds tick)
    {
        std::string label{ stage };
        double const period_s = std::chrono::duration<double>(tick).count() * std::max(timing.period, 1);
        if (period_s > 0.0)
        {
            label += " " + format_rate(1.0 / period_s);
        }
        if (timing.jitter > 0)
        {
            char const* unit = " ticks";
            if (timing.jitter == 1)
            {
                unit = " tick";
            }
            label += " \u00b1" + std::to_string(timing.jitter) + unit;
        }
        return label;
    }
}
