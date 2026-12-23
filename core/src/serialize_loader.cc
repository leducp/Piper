#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>

#include "piper/serialize_v2.h"

#include "diagnostic_helpers.h"
#include "piper/modes.h"
#include "piper/rgba_io.h"
#include "serialize_internal.h"

namespace piper::v2
{
    // Inverse of encode_attr_value. Numbers, bools, arrays, and objects
    // are dump()'d to canonical JSON text; strings come back verbatim.
    std::string decode_attr_value(json const& v)
    {
        if (v.is_null())
        {
            return std::string{};
        }
        if (v.is_string())
        {
            return v.get<std::string>();
        }
        return v.dump();
    }

    // `point` is kept when the field is missing or malformed; only the latter is reported.
    void parse_point(json const& entry, char const* field, std::string const& owner,
                     Point& point, std::vector<Diagnostic>& diags)
    {
        auto const it = entry.find(field);
        if (it == entry.end())
        {
            return;
        }
        if (it->is_array() and it->size() == 2 and it->at(0).is_number() and it->at(1).is_number())
        {
            constexpr double limit = std::numeric_limits<float>::max();
            double const x = it->at(0).get<double>();
            double const y = it->at(1).get<double>();
            if (std::abs(x) <= limit and std::abs(y) <= limit)
            {
                point = Point{ float(x), float(y) };
                return;
            }
        }
        diags.push_back(schema_error(owner + " has malformed '" + field + "' (expected [x, y])"));
    }

    // `color` is kept when the field is missing or malformed; only a bad string is reported.
    void parse_color(json const& entry, std::string const& owner, rgba& color, std::vector<Diagnostic>& diags)
    {
        auto const it = entry.find("color");
        if (it == entry.end() or not it->is_string())
        {
            return;
        }
        auto const parsed = parse_rgba(it->get<std::string>());
        if (not parsed)
        {
            diags.push_back(schema_error(owner + " has malformed color"));
            return;
        }
        color = *parsed;
    }

    // A malformed entry is reported and the others are still read.
    template<typename F>
    void for_each_entry(json const& owner, char const* field, std::vector<Diagnostic>& diags, F const& read)
    {
        auto const it = owner.find(field);
        if (it == owner.end() or not it->is_array())
        {
            return;
        }
        for (auto const& entry : *it)
        {
            try
            {
                read(entry);
            }
            catch (json::exception const& e)
            {
                diags.push_back(schema_error(std::string("malformed entry in '") + field + "': " + e.what()));
            }
        }
    }

    // `diags` gets what is wrong in a node that is kept.
    result<Node, Diagnostic> parse_node(json const& node_json, std::vector<Diagnostic>& diags)
    {
        if (not node_json.contains("id") or not node_json.contains("type"))
        {
            return std::unexpected(schema_error("node missing required 'id' or 'type' field"));
        }
        Node out;
        try
        {
            out.id    = node_json.at("id").get<NodeId>();
            out.type  = node_json.at("type").get<std::string>();
            out.name  = node_json.value("name",  std::string{});
            out.stage = node_json.value("stage", std::string{});
            out.note  = node_json.value("note",  std::string{});
            out.modes = node_json.value("modes", std::vector<std::string>{ "enable" });

            parse_point(node_json, "pos", "node " + std::to_string(out.id), out.pos, diags);

            if (auto attrs_it = node_json.find("attrs"); attrs_it != node_json.end() and attrs_it->is_array())
            {
                for (auto const& attr_json : *attrs_it)
                {
                    if (not attr_json.contains("name") or not attr_json.contains("data_type") or not attr_json.contains("role"))
                    {
                        diags.push_back(schema_error(
                            "attribute on node " + std::to_string(out.id)
                            + " missing required 'name', 'data_type', or 'role'"));
                        continue;
                    }
                    Attribute a;
                    a.name      = attr_json.at("name").get<std::string>();
                    a.data_type = attr_json.at("data_type").get<std::string>();
                    std::string role_str = attr_json.at("role").get<std::string>();
                    result<AttributeSpec::Role> const role = role_from_str(role_str);
                    if (not role)
                    {
                        diags.push_back(schema_error(
                            "attribute '" + a.name + "' on node " + std::to_string(out.id)
                            + " has unknown role '" + role_str + "'"));
                        continue;
                    }
                    a.role = *role;
                    if (auto val_it = attr_json.find("value"); val_it != attr_json.end())
                    {
                        a.value = decode_attr_value(*val_it);
                    }
                    if (auto ov_it = attr_json.find("mode_overloads"); ov_it != attr_json.end() and ov_it->is_object())
                    {
                        for (auto const& [mode, value] : ov_it->items())
                        {
                            a.mode_overloads[mode] = decode_attr_value(value);
                        }
                    }
                    a.stages = attr_json.value("stages", std::vector<std::string>{});
                    a.flip_side = attr_json.value("flip_side", false);
                    out.attrs.push_back(a);
                }
            }
        }
        catch (json::exception const& e)
        {
            return std::unexpected(schema_error(std::string("node parse error: ") + e.what()));
        }
        return out;
    }

    result<Link, Diagnostic> parse_link(json const& link_json)
    {
        if (not link_json.contains("id") or not link_json.contains("from") or not link_json.contains("to"))
        {
            return std::unexpected(schema_error("link missing required 'id', 'from', or 'to'"));
        }
        Link out;
        try
        {
            out.id = link_json.at("id").get<LinkId>();
            out.from.node = link_json.at("from").at("node").get<NodeId>();
            out.from.attr = link_json.at("from").at("attr").get<std::string>();
            out.to.node   = link_json.at("to").at("node").get<NodeId>();
            out.to.attr   = link_json.at("to").at("attr").get<std::string>();
            out.data_type = link_json.value("data_type", std::string{});
        }
        catch (json::exception const& e)
        {
            return std::unexpected(schema_error(std::string("link parse error: ") + e.what()));
        }
        return out;
    }

    void parse_stages(json const& doc, Pipeline& result)
    {
        for_each_entry(doc, "stages", result.diagnostics, [&](json const& stage_json)
        {
            if (not stage_json.contains("name"))
            {
                result.diagnostics.push_back(schema_error("stage missing 'name'"));
                return;
            }
            Stage s;
            s.name = stage_json.at("name").get<std::string>();
            parse_color(stage_json, "stage '" + s.name + "'", s.color, result.diagnostics);
            if (result.graph.add_stage(s))
            {
                result.diagnostics.push_back({
                    .kind    = Diagnostic::Kind::DuplicateStageName,
                    .message = "duplicate stage name '" + s.name + "'" });
            }
        });
    }

    void parse_nodes(json const& doc, NodeRegistry const& registry, Pipeline& result)
    {
        if (auto it = doc.find("nodes"); it != doc.end() and it->is_array())
        {
            for (auto const& node_json : *it)
            {
                auto parsed = parse_node(node_json, result.diagnostics);
                if (not parsed)
                {
                    result.diagnostics.push_back(parsed.error());
                    continue;
                }
                Node& node = *parsed;

                if (not is_clean_mode_list(node.modes))
                {
                    Diagnostic d = schema_error("node " + std::to_string(node.id)
                                                + " lists \"disable\", an empty or a duplicate mode; dropped");
                    d.node_id = node.id;
                    result.diagnostics.push_back(d);
                }

                NodeType const* spec = registry.find(node.type);
                if (spec == nullptr)
                {
                    result.diagnostics.push_back({
                        .kind    = Diagnostic::Kind::UnknownNodeType,
                        .message = "node " + std::to_string(node.id) + " has unknown type '" + node.type + "'",
                        .node_id = node.id });
                }
                else
                {
                    check_attribute_drift(node, *spec, result.diagnostics);
                    std::vector<std::string> merged = spec->modes;
                    merged.insert(merged.end(), node.modes.begin(), node.modes.end());
                    node.modes = std::move(merged);
                }
                node.modes = clean_modes(node.modes);
                if (node.modes.empty())
                {
                    node.modes.push_back("enable");
                }

                if (result.graph.insert_node(node))
                {
                    result.diagnostics.push_back({
                        .kind    = Diagnostic::Kind::DuplicateNodeId,
                        .message = "duplicate node id " + std::to_string(node.id),
                        .node_id = node.id });
                }
            }
        }
    }

    void parse_labels(json const& doc, Pipeline& result)
    {
        for_each_entry(doc, "labels", result.diagnostics, [&](json const& lj)
        {
            Label l;
            if (lj.contains("id"))
            {
                l.id = lj.at("id").get<LabelId>();
            }
            if (l.id == invalid_label_id)
            {
                result.diagnostics.push_back(schema_error("label missing 'id'"));
                return;
            }
            std::string kind_str{"in"};
            if (auto kit = lj.find("kind"); kit != lj.end() and kit->is_string())
            {
                kind_str = kit->get<std::string>();
            }
            l.kind = LabelKind::In;
            if (kind_str == "out") { l.kind = LabelKind::Out; }
            if (auto nit = lj.find("name"); nit != lj.end() and nit->is_string())
            {
                l.name = nit->get<std::string>();
            }
            parse_point(lj, "pos", "label " + std::to_string(l.id), l.pos, result.diagnostics);
            parse_color(lj, "label '" + l.name + "'", l.color, result.diagnostics);
            if (result.graph.insert_label(l))
            {
                result.diagnostics.push_back(schema_error(
                    "duplicate label id " + std::to_string(l.id)));
            }
        });
    }

    void parse_links(json const& doc, Pipeline& result)
    {
        if (auto it = doc.find("links"); it != doc.end() and it->is_array())
        {
            for (auto const& link_json : *it)
            {
                auto parsed = parse_link(link_json);
                if (not parsed)
                {
                    result.diagnostics.push_back(parsed.error());
                    continue;
                }
                Link& link = *parsed;

                std::error_code const from_error = result.graph.check_pin(link.from);
                std::error_code const to_error   = result.graph.check_pin(link.to);
                if (from_error == GraphError::UnknownNode or to_error == GraphError::UnknownNode)
                {
                    result.diagnostics.push_back({
                        .kind    = Diagnostic::Kind::LinkOrphanedNode,
                        .message = "link " + std::to_string(link.id) + " references unknown node",
                        .link_id = link.id });
                    continue;
                }
                if (from_error or to_error)
                {
                    result.diagnostics.push_back({
                        .kind    = Diagnostic::Kind::LinkOrphanedAttribute,
                        .message = "link " + std::to_string(link.id) + " references unknown attribute",
                        .link_id = link.id });
                    continue;
                }

                // Label pins have no type: they are wildcards.
                Attribute const* from_attr = find_attribute(result.graph, link.from.node, link.from.attr);
                Attribute const* to_attr   = find_attribute(result.graph, link.to.node, link.to.attr);
                if (from_attr != nullptr and to_attr != nullptr)
                {
                    std::string const& from_type = from_attr->data_type;
                    std::string const& to_type   = to_attr->data_type;
                    std::string message;
                    if (link.data_type.empty() and from_type != to_type)
                    {
                        message = " endpoints have mismatched types: '" + from_type + "' vs '" + to_type + "'";
                    }
                    else if (not link.data_type.empty()
                             and (link.data_type != from_type or link.data_type != to_type))
                    {
                        message = " declared data_type '" + link.data_type + "' but endpoints are '"
                                + from_type + "' and '" + to_type + "'";
                    }
                    if (not message.empty())
                    {
                        result.diagnostics.push_back({
                            .kind    = Diagnostic::Kind::LinkTypeMismatch,
                            .message = "link " + std::to_string(link.id) + message,
                            .link_id = link.id });
                    }
                }

                // LinkTypeMismatch only: insertion proceeds -- the editor
                // surfaces the diagnostic and lets the user re-route. Engine
                // consumers must check LoadResult::diagnostics before
                // trusting any link.
                if (result.graph.insert_link(link))
                {
                    result.diagnostics.push_back({
                        .kind    = Diagnostic::Kind::DuplicateLinkId,
                        .message = "duplicate link id " + std::to_string(link.id),
                        .link_id = link.id });
                }
            }
        }
    }

    void parse_profiles(json const& doc, NodeRegistry const& registry, Pipeline& result)
    {
        std::string default_profile;
        if (auto it = doc.find("default_profile"); it != doc.end() and it->is_string())
        {
            default_profile = it->get<std::string>();
        }

        std::vector<Profile> profiles;
        for_each_entry(doc, "profiles", result.diagnostics, [&](json const& profile_json)
        {
            if (not profile_json.contains("name"))
            {
                result.diagnostics.push_back(schema_error("profile missing 'name'"));
                return;
            }
            Profile m;
            m.name = profile_json.at("name").get<std::string>();

            for_each_entry(profile_json, "per_node", result.diagnostics, [&](json const& entry)
            {
                if (not entry.contains("node") or not entry.contains("mode"))
                {
                    result.diagnostics.push_back(schema_error(
                        "profile '" + m.name + "' per_node entry missing 'node' or 'mode'"));
                    return;
                }
                NodeId nid       = entry.at("node").get<NodeId>();
                std::string mode = entry.at("mode").get<std::string>();

                if (result.graph.find_node(nid) == nullptr)
                {
                    result.diagnostics.push_back({
                        .kind    = Diagnostic::Kind::OrphanProfileReference,
                        .message = "profile '" + m.name + "' references unknown node " + std::to_string(nid),
                        .node_id = nid });
                }
                m.per_node[nid] = mode;
            });

            if (std::ranges::contains(profiles, m.name, &Profile::name))
            {
                result.diagnostics.push_back({
                    .kind    = Diagnostic::Kind::DuplicateProfileName,
                    .message = "duplicate profile name '" + m.name + "'" });
                return;
            }
            profiles.push_back(std::move(m));
        });

        bool const has_profiles = not profiles.empty();
        result.graph.replace_profiles(std::move(profiles), default_profile);
        if (not has_profiles)
        {
            for (auto const& node : result.graph.nodes())
            {
                result.graph.set_node_mode(result.graph.default_profile_name(), node.id,
                                           modes_of(node, registry).front());
            }
        }
        else if (result.graph.default_profile_name() != default_profile)
        {
            result.diagnostics.push_back({
                .kind    = Diagnostic::Kind::DefaultProfileRepaired,
                .message = "default profile '" + default_profile + "' does not exist; using '"
                         + result.graph.default_profile_name() + "'" });
        }
    }

    void parse_annotations(json const& doc, Pipeline& result)
    {
        for_each_entry(doc, "annotations", result.diagnostics, [&](json const& an)
        {
            Annotation a;
            if (an.contains("id"))
            {
                a.id = an.at("id").get<AnnotationId>();
            }
            if (a.id == invalid_annotation_id)
            {
                result.diagnostics.push_back(schema_error("annotation missing 'id'"));
                return;
            }
            std::string const owner = "annotation " + std::to_string(a.id);
            parse_point(an, "pos", owner, a.pos, result.diagnostics);
            parse_point(an, "size", owner, a.size, result.diagnostics);
            if (auto cit = an.find("color"); cit != an.end() and cit->is_string())
            {
                auto parsed = parse_rgba(cit->get<std::string>());
                if (parsed.has_value())
                {
                    a.color = *parsed;
                }
            }
            if (auto tit = an.find("text"); tit != an.end() and tit->is_string())
            {
                a.text = tit->get<std::string>();
            }
            if (result.graph.insert_annotation(a))
            {
                result.diagnostics.push_back(schema_error(
                    "duplicate annotation id " + std::to_string(a.id)));
            }
        });
    }

    Pipeline parse_pipeline_body(json const& doc, NodeRegistry const& registry)
    {
        Pipeline result;

        if (auto it = doc.find("name"); it != doc.end() and it->is_string())
        {
            result.name = it->get<std::string>();
        }

        if (auto it = doc.find("meta"); it != doc.end() and it->is_object())
        {
            for (auto const& [k, v] : it->items())
            {
                if (v.is_string())
                {
                    result.graph.meta()[k] = v.get<std::string>();
                }
                else
                {
                    result.graph.meta()[k] = v.dump();
                }
            }
        }

        // Links end on nodes and labels, profiles name nodes.
        parse_stages(doc, result);
        parse_nodes(doc, registry, result);
        parse_labels(doc, result);
        parse_links(doc, result);
        parse_profiles(doc, registry, result);
        check_stage_references(result.graph, result.diagnostics);
        parse_annotations(doc, result);

        // Files written by hand may give the labels of one name several colors.
        std::size_t const repaired = result.graph.repair_label_clusters();
        if (repaired > 0)
        {
            result.diagnostics.push_back({
                .kind    = Diagnostic::Kind::LabelClusterRepaired,
                .message = "normalised label color across " + std::to_string(repaired)
                         + " label(s) to enforce per-cluster color" });
        }
        return result;
    }

    BundleLoadResult deserialize_bundle(std::string_view     jsonstr,
                                         NodeRegistry const& registry)
    {
        BundleLoadResult result;
        for (json const& pipeline_json : parse_pipelines(jsonstr))
        {
            if (not pipeline_json.is_object())
            {
                result.diagnostics.push_back(schema_error("bundle 'pipelines' entry is not an object"));
                continue;
            }
            result.pipelines.push_back(parse_pipeline_body(pipeline_json, registry));
        }
        return result;
    }

    LoadResult deserialize(std::string_view jsonstr, NodeRegistry const& registry)
    {
        BundleLoadResult bundle = deserialize_bundle(jsonstr, registry);
        LoadResult       result;
        // Top-level diagnostics surface alongside the first pipeline's
        // so single-pipeline callers see schema errors against the
        // bundle wrapper.
        result.diagnostics = std::move(bundle.diagnostics);
        if (not bundle.pipelines.empty())
        {
            Pipeline& first = bundle.pipelines.front();
            result.graph    = std::move(first.graph);
            result.diagnostics.insert(result.diagnostics.end(),
                                       first.diagnostics.begin(),
                                       first.diagnostics.end());
        }
        return result;
    }
}
