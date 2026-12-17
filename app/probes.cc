#include <algorithm>
#include <charconv>
#include <exception>

#include "piper/app/probes.h"
#include "piper/app/scalar_type.h"

namespace piper::studio
{
    std::optional<Probe> probe_at(Graph const& graph, PinRef const& from)
    {
        PinRef at = from;
        // A cluster feeds itself only through a malformed file; the bound ends the walk.
        for (int hop = 0; hop < 16; ++hop)
        {
            if (graph.find_node(at.node) != nullptr)
            {
                return Probe{ at.node, at.attr };
            }
            Label const* out = graph.find_label(at.node);
            if (out == nullptr or out->name.empty())
            {
                return std::nullopt;
            }
            std::optional<PinRef> source;
            for (Label const& in : graph.labels())
            {
                if (in.kind != LabelKind::In or in.name != out->name)
                {
                    continue;
                }
                for (Link const& l : graph.links())
                {
                    if (l.to.node == in.id)
                    {
                        source = l.from;
                    }
                }
            }
            if (not source.has_value())
            {
                return std::nullopt;
            }
            at = *source;
        }
        return std::nullopt;
    }

    std::string probe_blocker(Graph const& graph, Probe const& probe)
    {
        Node const* node = graph.find_node(probe.node);
        if (node == nullptr)
        {
            return "Its node is gone";
        }
        Attribute const* attr = node->find_attr(probe.pin);
        if (attr == nullptr or attr->role != AttributeSpec::Role::Output)
        {
            return "'" + node->name + "." + probe.pin + "' is not an output";
        }
        if (not with_scalar_type(attr->data_type, []<typename T>() {}))
        {
            return "'" + attr->data_type + "' values cannot be plotted, only numbers";
        }
        return {};
    }

    std::string probe_name(Graph const& graph, Probe const& probe)
    {
        Node const* node = graph.find_node(probe.node);
        if (node == nullptr)
        {
            return {};
        }
        return node->name + "." + probe.pin;
    }

    std::string probe_text(Probe const& probe)
    {
        return std::to_string(probe.node) + ":" + probe.pin;
    }

    std::optional<Probe> probe_from_text(std::string_view text)
    {
        std::size_t const colon = text.find(':');
        if (colon == std::string_view::npos or colon == 0 or colon + 1 == text.size())
        {
            return std::nullopt;
        }
        NodeId node = 0;
        auto const [end, ec] = std::from_chars(text.data(), text.data() + colon, node);
        if (ec != std::errc{} or end != text.data() + colon)
        {
            return std::nullopt;
        }
        return Probe{ node, std::string{ text.substr(colon + 1) } };
    }

    ProbeReader probe_reader(engine::Engine const& engine, Graph const& graph, Probe const& probe)
    {
        ProbeReader reader;
        reader.error = probe_blocker(graph, probe);
        if (not reader.error.empty())
        {
            return reader;
        }
        engine::Step const* step = engine.step_for(probe.node);
        Attribute const* attr = graph.find_node(probe.node)->find_attr(probe.pin);
        if (step == nullptr or attr == nullptr)
        {
            reader.error = "'" + probe_name(graph, probe) + "' has no step in the engine";
            return reader;
        }
        try
        {
            with_scalar_type(attr->data_type, [&]<typename T>()
            {
                T const* value = &step->output<T>(probe.pin);
                reader.read = [value] { return static_cast<double>(*value); };
            });
        }
        catch (std::exception const& e)
        {
            reader.error = e.what();
        }
        return reader;
    }

    bool Probes::add(Graph const& graph, Probe probe)
    {
        if (find(probe) != nullptr or not probe_blocker(graph, probe).empty())
        {
            return false;
        }
        std::string name = probe_name(graph, probe);
        entries_.push_back(Entry{ std::move(probe), std::move(name) });
        return true;
    }

    bool Probes::remove(Probe const& probe)
    {
        auto const it = std::find_if(entries_.begin(), entries_.end(),
                                     [&](Entry const& e) { return e.probe == probe; });
        if (it == entries_.end())
        {
            return false;
        }
        entries_.erase(it);
        return true;
    }

    Probes::Entry const* Probes::find(Probe const& probe) const
    {
        for (Entry const& e : entries_)
        {
            if (e.probe == probe)
            {
                return &e;
            }
        }
        return nullptr;
    }

    Probes::Entry const* Probes::find(std::string_view name) const
    {
        for (Entry const& e : entries_)
        {
            if (e.name == name)
            {
                return &e;
            }
        }
        return nullptr;
    }

    std::vector<Probes::Change> Probes::refresh(Graph const& graph)
    {
        std::vector<Change> changes;
        std::vector<Entry> kept;
        for (Entry& e : entries_)
        {
            if (not probe_blocker(graph, e.probe).empty())
            {
                changes.push_back(Change{ e.name, {} });
                continue;
            }
            std::string name = probe_name(graph, e.probe);
            if (name != e.name)
            {
                changes.push_back(Change{ e.name, name });
                e.name = std::move(name);
            }
            kept.push_back(std::move(e));
        }
        entries_ = std::move(kept);
        return changes;
    }
}
