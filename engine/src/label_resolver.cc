#include <map>
#include <string>
#include <unordered_set>

#include "piper/engine/label_resolver.h"

#include "piper/label.h"

namespace piper::engine
{
    BuildDiagnostic make_label_diagnostic(BuildDiagnostic::Kind kind,
                                          std::string           message,
                                          piper::NodeId         id)
    {
        BuildDiagnostic d;
        d.kind      = kind;
        d.message   = std::move(message);
        d.node_id   = id;
        d.attr_name = piper::label_pin_name;
        return d;
    }

    LabelSource find_label_source(piper::Graph const& graph, std::string const& name)
    {
        if (name.empty())
        {
            return { nullptr, "the label has no name", {} };
        }
        std::vector<piper::NodeId> sources;
        std::vector<piper::NodeId> sinks;
        for (auto const& l : graph.labels())
        {
            if (l.name != name) { continue; }
            if (l.kind == piper::LabelKind::In) { sources.push_back(l.id); }
            else                                { sinks.push_back(l.id);   }
        }

        if (sources.size() > 1)
        {
            return { nullptr, "label cluster '" + name + "' has multiple label_in nodes", sources };
        }
        if (sources.empty())
        {
            if (not sinks.empty()) { sinks.resize(1); }
            return { nullptr, "label cluster '" + name + "' has label_out(s) but no label_in", sinks };
        }
        if (sinks.empty())
        {
            return { nullptr, "label cluster '" + name + "' has label_in but no label_out", sources };
        }
        for (auto const& l : graph.links())
        {
            if (l.to.node != sources.front()) { continue; }
            if (graph.find_label(l.from.node) != nullptr)
            {
                return { nullptr, "label cluster '" + name + "' is fed by another label", sources };
            }
            return { &l, {}, {} };
        }
        return { nullptr, "label_in '" + name + "' has no wired source", sources };
    }

    std::vector<piper::Link>
    resolve_label_clusters(piper::Graph const&            graph,
                           std::vector<BuildDiagnostic>&  diags,
                           bool&                          has_error)
    {
        std::map<std::string, std::vector<piper::Label const*>> sinks_by_name;
        std::unordered_set<piper::NodeId> label_ids;
        for (auto const& l : graph.labels())
        {
            label_ids.insert(l.id);
            if (l.name.empty()) { continue; }
            auto& sinks = sinks_by_name[l.name];
            if (l.kind == piper::LabelKind::Out) { sinks.push_back(&l); }
        }

        std::vector<piper::Link> effective;
        effective.reserve(graph.links().size());
        for (auto const& l : graph.links())
        {
            if (label_ids.count(l.from.node) == 0
                and label_ids.count(l.to.node) == 0)
            {
                effective.push_back(l);
            }
        }

        for (auto const& [name, sinks] : sinks_by_name)
        {
            LabelSource const source = find_label_source(graph, name);
            if (source.upstream == nullptr)
            {
                for (piper::NodeId id : source.labels)
                {
                    diags.push_back(make_label_diagnostic(
                        BuildDiagnostic::Kind::UnresolvedInput, source.error, id));
                }
                has_error = true;
                continue;
            }

            for (piper::Label const* sink : sinks)
            {
                for (auto const& l : graph.links())
                {
                    if (l.from.node != sink->id) { continue; }
                    if (label_ids.count(l.to.node) > 0)
                    {
                        diags.push_back(make_label_diagnostic(
                            BuildDiagnostic::Kind::UnresolvedInput,
                            "label cluster '" + name + "' feeds another label",
                            sink->id));
                        has_error = true;
                        continue;
                    }
                    piper::Link synthetic{};
                    synthetic.id        = piper::invalid_link_id;
                    synthetic.from      = source.upstream->from;
                    synthetic.to        = l.to;
                    synthetic.data_type = source.upstream->data_type;
                    effective.push_back(synthetic);
                }
            }
        }

        return effective;
    }
}
