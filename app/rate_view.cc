#include <algorithm>
#include <cstdio>

#include "piper/app/rate_view.h"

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
        for (auto const& s : graph.stages())
        {
            if (s.name == stage)
            {
                return s.color;
            }
        }
        return std::nullopt;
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

    std::optional<std::size_t> stage_index(Graph const& graph, std::string_view stage)
    {
        auto const& stages = graph.stages();
        for (std::size_t i = 0; i < stages.size(); ++i)
        {
            if (stages[i].name == stage)
            {
                return i;
            }
        }
        return std::nullopt;
    }

    bool reads_previous_tick(Graph const& graph, Link const& link)
    {
        PinEnd const from = find_pin(graph, link.from);
        PinEnd const to   = find_pin(graph, link.to);
        if (from.node == nullptr or to.node == nullptr)
        {
            return false;
        }
        std::vector<std::string_view> const produced = pin_stages(*from.node, *from.attr);
        std::vector<std::string_view> const consumed = pin_stages(*to.node, *to.attr);
        if (produced.empty() or consumed.empty())
        {
            return false;
        }
        std::optional<std::size_t> first_read;
        for (std::string_view s : consumed)
        {
            if (std::find(produced.begin(), produced.end(), s) != produced.end())
            {
                return false;
            }
            std::optional<std::size_t> const index = stage_index(graph, s);
            if (index.has_value() and (not first_read.has_value() or *index < *first_read))
            {
                first_read = index;
            }
        }
        if (not first_read.has_value())
        {
            return false;
        }
        for (std::string_view s : produced)
        {
            std::optional<std::size_t> const index = stage_index(graph, s);
            if (index.has_value() and *index < *first_read)
            {
                return false;
            }
        }
        return true;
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
