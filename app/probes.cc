#include <algorithm>
#include <charconv>

#include "piper/app/probes.h"
#include "piper/app/scalar_type.h"
#include "piper/engine/label_resolver.h"

namespace piper::studio
{
    ProbeTarget probe_at(Graph const& graph, PinRef const& from)
    {
        PinRef at = from;
        if (Label const* label = graph.find_label(from.node); label != nullptr)
        {
            auto const source = engine::find_label_source(graph, label->name);
            if (not source)
            {
                return { std::nullopt, source.error().reason };
            }
            at = (*source)->from;
        }
        Probe const probe{ at.node, at.attr };
        return { probe, probe_blocker(graph, probe) };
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

    std::string probe_channel_id(Probe const& probe)
    {
        return "probe:" + probe_text(probe);
    }

    result<Probe> probe_from_text(std::string_view text)
    {
        std::size_t const colon = text.find(':');
        if (colon == std::string_view::npos or colon == 0 or colon + 1 == text.size())
        {
            return std::unexpected(std::make_error_code(std::errc::invalid_argument));
        }
        NodeId node = 0;
        auto const [end, ec] = std::from_chars(text.data(), text.data() + colon, node);
        if (ec != std::errc{} or end != text.data() + colon)
        {
            return std::unexpected(std::make_error_code(std::errc::invalid_argument));
        }
        return Probe{ node, std::string{ text.substr(colon + 1) } };
    }

    result<std::function<double()>, std::string> probe_reader(engine::Engine const& engine, Graph const& graph,
                                                              Probe const& probe)
    {
        std::string const blocker = probe_blocker(graph, probe);
        if (not blocker.empty())
        {
            return std::unexpected(blocker);
        }
        std::function<double()> read;
        Attribute const* attr = graph.find_node(probe.node)->find_attr(probe.pin);
        with_scalar_type(attr->data_type, [&]<typename T>()
        {
            T const* value = engine.output<T>(probe.node, probe.pin);
            if (value != nullptr)
            {
                read = [value] { return static_cast<double>(*value); };
            }
        });
        if (not read)
        {
            return std::unexpected("the engine has no " + attr->data_type + " output '" + probe_name(graph, probe) + "'");
        }
        return read;
    }

    std::error_code Probes::add(Graph const& graph, Probe probe)
    {
        if (find(probe) != nullptr)
        {
            return std::make_error_code(std::errc::file_exists);
        }
        if (not probe_blocker(graph, probe).empty())
        {
            return std::make_error_code(std::errc::invalid_argument);
        }
        std::string name = probe_name(graph, probe);
        entries_.push_back(Entry{ std::move(probe), std::move(name) });
        return {};
    }

    std::error_code Probes::remove(Probe const& probe)
    {
        if (std::erase_if(entries_, [&](Entry const& e) { return e.probe == probe; }) == 0)
        {
            return std::make_error_code(std::errc::no_such_file_or_directory);
        }
        return {};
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

    Probes::Entry const* Probes::find_channel(std::string_view id) const
    {
        for (Entry const& e : entries_)
        {
            if (probe_channel_id(e.probe) == id)
            {
                return &e;
            }
        }
        return nullptr;
    }

    std::vector<Probes::Entry> Probes::refresh(Graph const& graph)
    {
        std::vector<Entry> changed;
        for (Entry& e : entries_)
        {
            bool const dormant = not probe_blocker(graph, e.probe).empty();
            if (not dormant)
            {
                e.name = probe_name(graph, e.probe);
            }
            if (dormant != e.dormant)
            {
                e.dormant = dormant;
                changed.push_back(e);
            }
        }
        return changed;
    }

    void Probes::prune_dormant()
    {
        std::erase_if(entries_, [](Entry const& e) { return e.dormant; });
    }

    std::string attach_probe(scope::Capture& capture, scope::Readers& readers, engine::Engine const& engine,
                             Graph const& graph, Probes::Entry const& entry)
    {
        auto const read = probe_reader(engine, graph, entry.probe);
        if (not read)
        {
            return read.error();
        }
        scope::attach(capture, readers, probe_channel_id(entry.probe), *read);
        return {};
    }
}
