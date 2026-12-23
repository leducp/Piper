#include <algorithm>

#include "piper/serialize_v2.h"

#include "serialize_internal.h"

namespace piper::v2
{
    void check_attribute_drift(Node const& node,
                               NodeType const& spec,
                               std::vector<Diagnostic>& diags)
    {
        std::string const owner = "node " + std::to_string(node.id);
        for (auto const& a : node.attrs)
        {
            auto const s = std::ranges::find(spec.attributes, a.name, &AttributeSpec::name);
            if (s == spec.attributes.end())
            {
                diags.push_back({
                    .kind      = Diagnostic::Kind::AttributeMissing,
                    .message   = owner + " has saved attribute '" + a.name
                               + "' not present in registry type '" + node.type + "'",
                    .node_id   = node.id,
                    .attr_name = a.name });
                continue;
            }
            if (s->data_type != a.data_type)
            {
                diags.push_back({
                    .kind      = Diagnostic::Kind::AttributeDrift,
                    .message   = owner + " attribute '" + a.name + "' saved as '" + a.data_type
                               + "' but registry says '" + s->data_type + "'",
                    .node_id   = node.id,
                    .attr_name = a.name });
            }
            if (s->role != a.role)
            {
                diags.push_back({
                    .kind      = Diagnostic::Kind::AttributeDrift,
                    .message   = owner + " attribute '" + a.name + "' saved as " + role_to_str(a.role)
                               + " but registry type '" + node.type + "' requires " + role_to_str(s->role),
                    .node_id   = node.id,
                    .attr_name = a.name });
            }
        }

        for (auto const& s : spec.attributes)
        {
            if (node.find_attr(s.name) == nullptr)
            {
                diags.push_back({
                    .kind      = Diagnostic::Kind::AttributeAdded,
                    .message   = "registry type '" + node.type + "' has attribute '" + s.name
                               + "' not present in saved " + owner,
                    .node_id   = node.id,
                    .attr_name = s.name });
            }
        }
    }

    void check_stage_references(Graph const& g, std::vector<Diagnostic>& diags)
    {
        for (auto const& n : g.nodes())
        {
            std::string const owner = "node " + std::to_string(n.id);
            if (not n.stage.empty() and find_stage(g, n.stage) == nullptr)
            {
                diags.push_back({
                    .kind    = Diagnostic::Kind::UnknownStageReference,
                    .message = owner + " references unknown stage '" + n.stage + "'",
                    .node_id = n.id });
            }
            for (auto const& a : n.attrs)
            {
                for (auto const& s : a.stages)
                {
                    if (find_stage(g, s) == nullptr)
                    {
                        diags.push_back({
                            .kind      = Diagnostic::Kind::UnknownStageReference,
                            .message   = owner + " attribute '" + a.name
                                       + "' references unknown stage '" + s + "'",
                            .node_id   = n.id,
                            .attr_name = a.name });
                    }
                }
            }
        }
    }
}
