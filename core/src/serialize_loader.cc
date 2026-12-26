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

    Diagnostic invalid_id(char const* what, uint64_t id)
    {
        return schema_error(std::string{ what } + " id " + std::to_string(id) + " is missing or reserved");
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

    // `color` is kept when the field is missing or malformed; only the latter is reported.
    void parse_color(json const& entry, std::string const& owner, rgba& color, std::vector<Diagnostic>& diags)
    {
        auto const it = entry.find("color");
        if (it == entry.end())
        {
            return;
        }
        if (it->is_string())
        {
            if (auto const parsed = parse_rgba(it->get<std::string>()))
            {
                color = *parsed;
                return;
            }
        }
        diags.push_back(schema_error(owner + " has malformed color"));
    }

    // A malformed entry is reported and the others are still read.
    template<typename F>
    void for_each_entry(json const& owner, char const* field, std::vector<Diagnostic>& diags, F const& read)
    {
        json const* entries = find_section(owner, field, json::value_t::array, {}, diags);
        if (entries == nullptr)
        {
            return;
        }
        for (auto const& entry : *entries)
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

            std::string const owner = "node " + std::to_string(out.id);
            parse_point(node_json, "pos", owner, out.pos, diags);

            if (json const* attrs = find_section(node_json, "attrs", json::value_t::array, owner, diags))
            {
                for (auto const& attr_json : *attrs)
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
                    if (json const* overloads = find_section(attr_json, "mode_overloads", json::value_t::object, owner, diags))
                    {
                        for (auto const& [mode, value] : overloads->items())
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
        if (json const* nodes = find_section(doc, "nodes", json::value_t::array, {}, result.diagnostics))
        {
            for (auto const& node_json : *nodes)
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

                std::error_code const refused = result.graph.insert_node(node);
                if (refused == GraphError::InvalidId)
                {
                    result.diagnostics.push_back(invalid_id("node", node.id));
                }
                else if (refused)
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
            if (not is_valid_id(l.id))
            {
                result.diagnostics.push_back(invalid_id("label", l.id));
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
        if (json const* links = find_section(doc, "links", json::value_t::array, {}, result.diagnostics))
        {
            for (auto const& link_json : *links)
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
                bool const            second  = std::ranges::contains(result.graph.links(), link.to, &Link::to);
                std::error_code const refused = result.graph.insert_link(link);
                if (refused == GraphError::InvalidId)
                {
                    result.diagnostics.push_back(invalid_id("link", link.id));
                }
                else if (refused)
                {
                    result.diagnostics.push_back({
                        .kind    = Diagnostic::Kind::DuplicateLinkId,
                        .message = "duplicate link id " + std::to_string(link.id),
                        .link_id = link.id });
                }
                else if (second)
                {
                    result.diagnostics.push_back({
                        .kind      = Diagnostic::Kind::InputLinkedTwice,
                        .message   = "link " + std::to_string(link.id) + " is not the only one into '" + link.to.attr
                                   + "' of node " + std::to_string(link.to.node),
                        .node_id   = link.to.node,
                        .attr_name = link.to.attr,
                        .link_id   = link.id });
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
            if (not is_valid_id(a.id))
            {
                result.diagnostics.push_back(invalid_id("annotation", a.id));
                return;
            }
            std::string const owner = "annotation " + std::to_string(a.id);
            parse_point(an, "pos", owner, a.pos, result.diagnostics);
            parse_point(an, "size", owner, a.size, result.diagnostics);
            parse_color(an, owner, a.color, result.diagnostics);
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

        if (json const* meta = find_section(doc, "meta", json::value_t::object, {}, result.diagnostics))
        {
            for (auto const& [k, v] : meta->items())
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
