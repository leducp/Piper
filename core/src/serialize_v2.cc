#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <limits>
#include <stdexcept>
#include <utility>

#include <nlohmann/json.hpp>

#include "piper/serialize_v2.h"

#include "diagnostic_helpers.h"
#include "piper/attribute.h"
#include "piper/builtin_types.h"
#include "piper/color.h"
#include "piper/link.h"
#include "piper/modes.h"
#include "piper/profile.h"
#include "piper/rgba_io.h"
#include "piper/stage.h"

namespace piper::v2
{
    using nlohmann::json;

    char const* role_to_str(AttributeSpec::Role r)
    {
        switch (r)
        {
            case AttributeSpec::Role::Input:
            {
                return "input";
            }
            case AttributeSpec::Role::Output:
            {
                return "output";
            }
            case AttributeSpec::Role::Member:
            {
                return "member";
            }
            case AttributeSpec::Role::ExternalInput:
            {
                return "external_input";
            }
            case AttributeSpec::Role::ExternalOutput:
            {
                return "external_output";
            }
        }
        std::abort();   // exhaustive switch over scoped enum
    }

    result<AttributeSpec::Role> role_from_str(std::string_view s)
    {
        if (s == "input")
        {
            return AttributeSpec::Role::Input;
        }
        if (s == "output")
        {
            return AttributeSpec::Role::Output;
        }
        if (s == "member")
        {
            return AttributeSpec::Role::Member;
        }
        if (s == "external_input")
        {
            return AttributeSpec::Role::ExternalInput;
        }
        if (s == "external_output")
        {
            return AttributeSpec::Role::ExternalOutput;
        }
        return std::unexpected(std::make_error_code(std::errc::invalid_argument));
    }

    template<typename... Ts>
    bool matches_any_tag(std::string_view dt, TypeList<Ts...>)
    {
        return ((dt == data_type_string<Ts>()) or ...);
    }

    // A member of a numeric type is written as a JSON number rather
    // than a quoted string. Missing a tag here is silent: the value
    // round-trips as a string and only shows up as a type change in
    // the file.
    bool is_numeric_data_type(std::string_view dt)
    {
        if (matches_any_tag(dt, BuiltinScalars{}))
        {
            return true;
        }
        // Spellings used by hand-written / v1-era catalogs.
        return dt == "uint"
            or dt == "int32"  or dt == "int64"
            or dt == "uint32" or dt == "uint64"
            or dt == "long"   or dt == "ulong"
            or dt == "size";
    }

    // Encode an Attribute's stringly-typed in-memory value into the JSON
    // shape dictated by data_type. Numerics become JSON numbers, "bool"
    // becomes a JSON boolean; everything else (and any parse failure)
    // falls back to a verbatim JSON string so user content is never lost.
    json encode_attr_value(std::string const& value, std::string const& data_type)
    {
        if (is_numeric_data_type(data_type))
        {
            json parsed = json::parse(value, nullptr, false);
            if (parsed.is_number())
            {
                return parsed;
            }
            return value;
        }
        if (data_type == "bool")
        {
            if (value == "true")
            {
                return true;
            }
            if (value == "false")
            {
                return false;
            }
            return value;
        }
        return value;
    }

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

    json write_pipeline_body(Graph const& g, std::string const& name)
    {
        json doc;
        if (not name.empty())
        {
            doc["name"] = name;
        }

        if (not g.meta().empty())
        {
            json meta_json = json::object();
            for (auto const& [k, v] : g.meta())
            {
                meta_json[k] = v;
            }
            doc["meta"] = meta_json;
        }

        if (not g.default_profile_name().empty())
        {
            doc["default_profile"] = g.default_profile_name();
        }

        doc["nodes"]   = json::array();
        doc["links"]   = json::array();
        doc["stages"]  = json::array();
        doc["profiles"] = json::array();

        for (auto const& n : g.nodes())
        {
            json node_json;
            node_json["id"]    = n.id;
            node_json["type"]  = n.type;
            node_json["name"]  = n.name;
            node_json["stage"] = n.stage;
            if (not n.note.empty())
            {
                node_json["note"] = n.note;
            }
            node_json["pos"]   = json::array({ n.pos.x, n.pos.y });
            if (n.modes != std::vector<std::string>{ "enable" })
            {
                node_json["modes"] = n.modes;
            }

            json attrs_json = json::array();
            for (auto const& a : n.attrs)
            {
                json attr_json;
                attr_json["name"]      = a.name;
                attr_json["data_type"] = a.data_type;
                attr_json["role"]      = role_to_str(a.role);
                if (not a.value.empty())
                {
                    // External names stay strings, even when they look numeric.
                    if (is_external(a.role))
                    {
                        attr_json["value"] = a.value;
                    }
                    else
                    {
                        attr_json["value"] = encode_attr_value(a.value, a.data_type);
                    }
                }
                if (not a.mode_overloads.empty())
                {
                    json overloads = json::object();
                    for (auto const& [mode, value] : a.mode_overloads)
                    {
                        overloads[mode] = encode_attr_value(value, a.data_type);
                    }
                    attr_json["mode_overloads"] = overloads;
                }
                if (not a.stages.empty())
                {
                    attr_json["stages"] = a.stages;
                }
                if (a.flip_side)
                {
                    attr_json["flip_side"] = true;
                }
                attrs_json.push_back(attr_json);
            }
            node_json["attrs"] = attrs_json;
            doc["nodes"].push_back(node_json);
        }

        for (auto const& l : g.links())
        {
            json link_json;
            link_json["id"]        = l.id;
            link_json["from"]      = json::object({ {"node", l.from.node}, {"attr", l.from.attr} });
            link_json["to"]        = json::object({ {"node", l.to.node},   {"attr", l.to.attr}   });
            link_json["data_type"] = l.data_type;
            doc["links"].push_back(link_json);
        }

        for (auto const& s : g.stages())
        {
            json stage_json;
            stage_json["name"]  = s.name;
            stage_json["color"] = format_rgba(s.color);
            doc["stages"].push_back(stage_json);
        }

        for (auto const& m : g.profiles())
        {
            json profile_json;
            profile_json["name"] = m.name;

            // Sort per_node by NodeId so output is deterministic across runs.
            std::vector<std::pair<NodeId, std::string>> entries(
                m.per_node.begin(), m.per_node.end());
            std::sort(entries.begin(), entries.end(),
                      [](auto const& a, auto const& b) { return a.first < b.first; });

            json per_node_json = json::array();
            for (auto const& [node_id, mode] : entries)
            {
                per_node_json.push_back(json::object({ {"node", node_id}, {"mode", mode} }));
            }
            profile_json["per_node"] = per_node_json;
            doc["profiles"].push_back(profile_json);
        }

        if (not g.annotations().empty())
        {
            doc["annotations"] = json::array();
            for (auto const& a : g.annotations())
            {
                json an;
                an["id"]    = a.id;
                an["pos"]   = json::array({ a.pos.x,  a.pos.y  });
                an["size"]  = json::array({ a.size.x, a.size.y });
                an["color"] = format_rgba(a.color);
                if (not a.text.empty())
                {
                    an["text"] = a.text;
                }
                doc["annotations"].push_back(an);
            }
        }

        if (not g.labels().empty())
        {
            doc["labels"] = json::array();
            for (auto const& l : g.labels())
            {
                json lj;
                lj["id"]  = l.id;
                std::string kind_str{"out"};
                if (l.kind == LabelKind::In) { kind_str = "in"; }
                lj["kind"]  = kind_str;
                lj["name"]  = l.name;
                lj["pos"]   = json::array({ l.pos.x, l.pos.y });
                lj["color"] = format_rgba(l.color);
                doc["labels"].push_back(lj);
            }
        }

        return doc;
    }

    std::string serialize_bundle(std::vector<PipelineRef> const& pipelines)
    {
        json doc;
        doc["version"]   = format_version;
        doc["pipelines"] = json::array();
        for (auto const& p : pipelines)
        {
            if (p.graph == nullptr)
            {
                continue;
            }
            doc["pipelines"].push_back(write_pipeline_body(*p.graph, p.name));
        }
        return doc.dump(2);
    }

    std::string serialize(Graph const& g, std::string const& name)
    {
        return serialize_bundle({ PipelineRef{ name, &g } });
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

    // Walks both directions: saved attrs missing from spec -> AttributeMissing,
    // spec attrs missing from saved -> AttributeAdded, type drift -> AttributeDrift.
    void check_attribute_drift(Node const& node,
                               NodeType const& spec,
                               std::vector<Diagnostic>& diags)
    {
        for (auto const& a : node.attrs)
        {
            AttributeSpec const* s = nullptr;
            for (auto const& candidate : spec.attributes)
            {
                if (candidate.name == a.name)
                {
                    s = &candidate;
                    break;
                }
            }
            if (s == nullptr)
            {
                Diagnostic d;
                d.kind      = Diagnostic::Kind::AttributeMissing;
                d.message   = "node " + std::to_string(node.id) + " has saved attribute '"
                              + a.name + "' not present in registry type '" + node.type + "'";
                d.node_id   = node.id;
                d.attr_name = a.name;
                diags.push_back(d);
                continue;
            }
            if (s->data_type != a.data_type)
            {
                Diagnostic d;
                d.kind      = Diagnostic::Kind::AttributeDrift;
                d.message   = "node " + std::to_string(node.id) + " attribute '" + a.name
                              + "' saved as '" + a.data_type + "' but registry says '"
                              + s->data_type + "'";
                d.node_id   = node.id;
                d.attr_name = a.name;
                diags.push_back(d);
            }
            if (s->role != a.role)
            {
                Diagnostic d;
                d.kind      = Diagnostic::Kind::AttributeDrift;
                d.message   = "node " + std::to_string(node.id) + " attribute '" + a.name
                              + "' saved as " + role_to_str(a.role) + " but registry type '"
                              + node.type + "' requires " + role_to_str(s->role);
                d.node_id   = node.id;
                d.attr_name = a.name;
                diags.push_back(d);
            }
        }

        for (auto const& s : spec.attributes)
        {
            bool found = false;
            for (auto const& a : node.attrs)
            {
                if (a.name == s.name)
                {
                    found = true;
                    break;
                }
            }
            if (not found)
            {
                Diagnostic d;
                d.kind      = Diagnostic::Kind::AttributeAdded;
                d.message   = "registry type '" + node.type + "' has attribute '"
                              + s.name + "' not present in saved node "
                              + std::to_string(node.id);
                d.node_id   = node.id;
                d.attr_name = s.name;
                diags.push_back(d);
            }
        }
    }

    void check_stage_references(Graph const& g, std::vector<Diagnostic>& diags)
    {
        auto known = [&](std::string const& name)
        {
            for (auto const& s : g.stages())
            {
                if (s.name == name)
                {
                    return true;
                }
            }
            return false;
        };

        for (auto const& n : g.nodes())
        {
            if (not n.stage.empty() and not known(n.stage))
            {
                Diagnostic d;
                d.kind    = Diagnostic::Kind::UnknownStageReference;
                d.message = "node " + std::to_string(n.id) + " references unknown stage '"
                            + n.stage + "'";
                d.node_id = n.id;
                diags.push_back(d);
            }
            for (auto const& a : n.attrs)
            {
                for (auto const& s : a.stages)
                {
                    if (not known(s))
                    {
                        Diagnostic d;
                        d.kind      = Diagnostic::Kind::UnknownStageReference;
                        d.message   = "node " + std::to_string(n.id) + " attribute '"
                                      + a.name + "' references unknown stage '" + s + "'";
                        d.node_id   = n.id;
                        d.attr_name = a.name;
                        diags.push_back(d);
                    }
                }
            }
        }
    }

    Pipeline parse_pipeline_body(json const& doc, NodeRegistry const& registry)
    {
        Pipeline result;
        NodeId max_node_id = 0;
        LinkId max_link_id = 0;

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

        std::string default_profile;
        if (auto it = doc.find("default_profile"); it != doc.end() and it->is_string())
        {
            default_profile = it->get<std::string>();
        }

        for_each_entry(doc, "stages", result.diagnostics, [&](json const& stage_json)
        {
            if (not stage_json.contains("name"))
            {
                result.diagnostics.push_back(schema_error("stage missing 'name'"));
                return;
            }
            Stage s;
            s.name = stage_json.at("name").get<std::string>();
            if (auto color_it = stage_json.find("color"); color_it != stage_json.end() and color_it->is_string())
            {
                auto parsed = parse_rgba(color_it->get<std::string>());
                if (parsed.has_value())
                {
                    s.color = *parsed;
                }
                else
                {
                    result.diagnostics.push_back(schema_error(
                        "stage '" + s.name + "' has malformed color"));
                }
            }
            if (result.graph.add_stage(s))
            {
                Diagnostic d;
                d.kind    = Diagnostic::Kind::DuplicateStageName;
                d.message = "duplicate stage name '" + s.name + "'";
                result.diagnostics.push_back(d);
            }
        });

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

                // Old saves carry labels as Node entries. Convert them
                // to first-class Label entities so links pointing at
                // them resolve correctly via Graph::find_label.
                if (node.type == "label_in" or node.type == "label_out")
                {
                    Label l;
                    l.id   = node.id;
                    l.kind = LabelKind::Out;
                    if (node.type == "label_in") { l.kind = LabelKind::In; }
                    Attribute const* na = node.find_attr("name");
                    if (na != nullptr) { l.name = na->value; }
                    l.pos = node.pos;
                    if (node.id > max_node_id) { max_node_id = node.id; }
                    if (result.graph.insert_label(l))
                    {
                        result.diagnostics.push_back(schema_error(
                            "duplicate id " + std::to_string(node.id)
                            + " (migrating label-as-node)"));
                    }
                    continue;
                }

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
                    Diagnostic d;
                    d.kind    = Diagnostic::Kind::UnknownNodeType;
                    d.message = "node " + std::to_string(node.id) + " has unknown type '"
                                + node.type + "'";
                    d.node_id = node.id;
                    result.diagnostics.push_back(d);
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

                if (node.id > max_node_id)
                {
                    max_node_id = node.id;
                }

                if (result.graph.insert_node(node))
                {
                    Diagnostic d;
                    d.kind    = Diagnostic::Kind::DuplicateNodeId;
                    d.message = "duplicate node id " + std::to_string(node.id);
                    d.node_id = node.id;
                    result.diagnostics.push_back(d);
                }
            }
        }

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
            if (auto cit = lj.find("color"); cit != lj.end() and cit->is_string())
            {
                auto parsed = parse_rgba(cit->get<std::string>());
                if (parsed.has_value())
                {
                    l.color = *parsed;
                }
                else
                {
                    result.diagnostics.push_back(schema_error(
                        "label '" + l.name + "' has malformed color"));
                }
            }
            if (max_node_id < l.id)
            {
                max_node_id = l.id;
            }
            if (result.graph.insert_label(l))
            {
                result.diagnostics.push_back(schema_error(
                    "duplicate label id " + std::to_string(l.id)));
            }
        });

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

                if (link.id > max_link_id)
                {
                    max_link_id = link.id;
                }

                Label const* from_label = result.graph.find_label(link.from.node);
                Label const* to_label   = result.graph.find_label(link.to.node);
                Node const* from_node = nullptr;
                Node const* to_node   = nullptr;
                if (from_label == nullptr)
                {
                    from_node = result.graph.find_node(link.from.node);
                }
                if (to_label == nullptr)
                {
                    to_node = result.graph.find_node(link.to.node);
                }

                bool const from_known = (from_label != nullptr or from_node != nullptr);
                bool const to_known   = (to_label != nullptr or to_node != nullptr);
                if (not from_known or not to_known)
                {
                    Diagnostic d;
                    d.kind    = Diagnostic::Kind::LinkOrphanedNode;
                    d.message = "link " + std::to_string(link.id) + " references unknown node";
                    d.link_id = link.id;
                    result.diagnostics.push_back(d);
                    continue;
                }

                // Migrate old saves: pre-Label, the label-as-node had
                // attrs "in"/"out". Rewrite to the unified "pin" name.
                if (from_label != nullptr and link.from.attr != label_pin_name)
                {
                    link.from.attr = label_pin_name;
                }
                if (to_label != nullptr and link.to.attr != label_pin_name)
                {
                    link.to.attr = label_pin_name;
                }

                Attribute const* from_attr = nullptr;
                Attribute const* to_attr   = nullptr;
                if (from_node != nullptr) { from_attr = from_node->find_attr(link.from.attr); }
                if (to_node   != nullptr) { to_attr   = to_node->find_attr(link.to.attr);   }

                if ((from_node != nullptr and from_attr == nullptr)
                    or (to_node != nullptr and to_attr == nullptr))
                {
                    Diagnostic d;
                    d.kind    = Diagnostic::Kind::LinkOrphanedAttribute;
                    d.message = "link " + std::to_string(link.id) + " references unknown attribute";
                    d.link_id = link.id;
                    result.diagnostics.push_back(d);
                    continue;
                }

                // Type-mismatch check applies only when both ends are
                // real Node pins; label pins are wildcards.
                bool type_mismatch = false;
                if (from_attr != nullptr and to_attr != nullptr)
                {
                    if (not link.data_type.empty()
                        and (link.data_type != from_attr->data_type
                             or link.data_type != to_attr->data_type))
                    {
                        type_mismatch = true;
                    }
                    else if (from_attr->data_type != to_attr->data_type)
                    {
                        type_mismatch = true;
                    }
                }

                if (type_mismatch)
                {
                    Diagnostic d;
                    d.kind    = Diagnostic::Kind::LinkTypeMismatch;
                    d.link_id = link.id;
                    if (not link.data_type.empty())
                    {
                        d.message = "link " + std::to_string(link.id) + " declared data_type '"
                                    + link.data_type + "' but endpoints are '"
                                    + from_attr->data_type + "' and '" + to_attr->data_type + "'";
                    }
                    else
                    {
                        d.message = "link " + std::to_string(link.id)
                                    + " endpoints have mismatched types: '"
                                    + from_attr->data_type + "' vs '" + to_attr->data_type + "'";
                    }
                    result.diagnostics.push_back(d);
                }

                // LinkTypeMismatch only: insertion proceeds -- the editor
                // surfaces the diagnostic and lets the user re-route.
                // (LinkOrphanedNode and LinkOrphanedAttribute above used
                // `continue` and dropped the link entirely.) Engine
                // consumers must check LoadResult::diagnostics before
                // trusting any link.
                if (result.graph.insert_link(link))
                {
                    Diagnostic d;
                    d.kind    = Diagnostic::Kind::DuplicateLinkId;
                    d.message = "duplicate link id " + std::to_string(link.id);
                    d.link_id = link.id;
                    result.diagnostics.push_back(d);
                }
            }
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
                    Diagnostic d;
                    d.kind    = Diagnostic::Kind::OrphanProfileReference;
                    d.message = "profile '" + m.name + "' references unknown node "
                                + std::to_string(nid);
                    d.node_id = nid;
                    result.diagnostics.push_back(d);
                }
                m.per_node[nid] = mode;
            });

            bool duplicate = false;
            for (auto const& existing : profiles)
            {
                if (existing.name == m.name)
                {
                    duplicate = true;
                    break;
                }
            }
            if (duplicate)
            {
                Diagnostic d;
                d.kind    = Diagnostic::Kind::DuplicateProfileName;
                d.message = "duplicate profile name '" + m.name + "'";
                result.diagnostics.push_back(d);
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
            Diagnostic d;
            d.kind    = Diagnostic::Kind::DefaultProfileRepaired;
            d.message = "default profile '" + default_profile + "' does not exist; using '"
                      + result.graph.default_profile_name() + "'";
            result.diagnostics.push_back(d);
        }

        check_stage_references(result.graph, result.diagnostics);

        AnnotationId max_annotation_id = invalid_annotation_id;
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
            if (a.id > max_annotation_id)
            {
                max_annotation_id = a.id;
            }
            if (result.graph.insert_annotation(a))
            {
                result.diagnostics.push_back(schema_error(
                    "duplicate annotation id " + std::to_string(a.id)));
            }
        });

        result.graph.reserve_ids_above(max_node_id, max_link_id);
        result.graph.reserve_annotation_id_above(max_annotation_id);
        // Enforce per-cluster color invariant on load. Files written
        // by older code (no `color` field), externally authored
        // packs, or v2->v3 migrated label-as-node entries can land
        // with mismatched colors in the same cluster; this normalises
        // them using the first-by-id label's color and surfaces an
        // info diagnostic when anything actually changed so callers
        // can let the user know.
        std::size_t const repaired = result.graph.repair_label_clusters();
        if (repaired > 0)
        {
            Diagnostic d;
            d.kind    = Diagnostic::Kind::LabelClusterRepaired;
            d.message = "normalised label color across "
                      + std::to_string(repaired)
                      + " label(s) to enforce per-cluster color";
            result.diagnostics.push_back(d);
        }
        return result;
    }

    json parse_document(std::string_view text)
    {
        json doc;
        int  version = 0;
        try
        {
            doc     = json::parse(text);
            version = doc.value("version", 0);
        }
        catch (json::exception const& e)
        {
            throw std::runtime_error(std::string("malformed JSON: ") + e.what());
        }
        if (version < min_supported_version or version > format_version)
        {
            throw std::runtime_error(
                "unsupported V2 format version " + std::to_string(version)
                + " (supported: " + std::to_string(min_supported_version)
                + ".." + std::to_string(format_version) + ")");
        }
        return doc;
    }

    std::vector<std::string> split_bundle(std::string_view jsonstr)
    {
        json const doc = parse_document(jsonstr);
        json pipelines = json::array({ doc });
        if (auto const it = doc.find("pipelines"); it != doc.end() and it->is_array())
        {
            pipelines = *it;
        }
        std::vector<std::string> bundles;
        for (json const& pipeline_json : pipelines)
        {
            json const single = { { "version", format_version }, { "pipelines", json::array({ pipeline_json }) } };
            bundles.push_back(single.dump());
        }
        return bundles;
    }

    std::string join_bundles(std::vector<std::string> const& bundles)
    {
        json pipelines = json::array();
        for (std::string const& bundle : bundles)
        {
            json const doc = json::parse(bundle);
            json const& entries = doc.at("pipelines");
            pipelines.insert(pipelines.end(), entries.begin(), entries.end());
        }
        json const joined = { { "version", format_version }, { "pipelines", pipelines } };
        return joined.dump(2);
    }

    BundleLoadResult deserialize_bundle(std::string_view     jsonstr,
                                         NodeRegistry const& registry)
    {
        json const doc = parse_document(jsonstr);

        BundleLoadResult result;

        auto pipelines_it = doc.find("pipelines");
        if (pipelines_it != doc.end() and pipelines_it->is_array())
        {
            for (auto const& pipeline_json : *pipelines_it)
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

        // Unwrapped shape: top-level doc is itself a single pipeline.
        // Preserved so legacy single-pipeline files still load.
        result.pipelines.push_back(parse_pipeline_body(doc, registry));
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

    // ---- Registry (engine's node-type catalog) ----

    std::string serialize_registry(NodeRegistry const& reg)
    {
        json doc;
        doc["version"] = format_version;
        doc["types"]   = json::array();

        // Sort by type name so output is stable across runs.
        auto types = reg.all();
        std::sort(types.begin(), types.end(),
                  [](NodeType const* a, NodeType const* b) { return a->type < b->type; });

        for (auto const* nt : types)
        {
            json type_json;
            type_json["type"] = nt->type;
            auto const lib = reg.library_of(nt->type);
            if (not lib.empty())
            {
                type_json["library"] = std::string{lib};
            }
            if (not nt->category.empty())
            {
                type_json["category"] = nt->category;
            }
            if (not nt->help.empty())
            {
                type_json["help"] = nt->help;
            }

            json attrs_json = json::array();
            for (auto const& spec : nt->attributes)
            {
                json attr_json;
                attr_json["name"]      = spec.name;
                attr_json["data_type"] = spec.data_type;
                attr_json["role"]      = role_to_str(spec.role);
                if (not spec.default_value.empty())
                {
                    attr_json["default_value"] = spec.default_value;
                }
                if (spec.is_optional)
                {
                    attr_json["optional"] = true;
                }
                attrs_json.push_back(attr_json);
            }
            type_json["attributes"] = attrs_json;
            if (not nt->modes.empty())
            {
                type_json["modes"] = nt->modes;
            }
            doc["types"].push_back(type_json);
        }

        return doc.dump(2);
    }

    result<AttributeSpec, Diagnostic> parse_attribute_spec(json const& attr_json, std::string const& type_name)
    {
        if (not attr_json.contains("name") or not attr_json.contains("data_type") or not attr_json.contains("role"))
        {
            return std::unexpected(schema_error(
                "type '" + type_name + "' attribute missing required field"));
        }
        AttributeSpec out;
        try
        {
            out.name      = attr_json.at("name").get<std::string>();
            out.data_type = attr_json.at("data_type").get<std::string>();
            std::string role_str = attr_json.at("role").get<std::string>();
            result<AttributeSpec::Role> const role = role_from_str(role_str);
            if (not role)
            {
                return std::unexpected(schema_error(
                    "type '" + type_name + "' attribute '" + out.name
                    + "' has unknown role '" + role_str + "'"));
            }
            out.role          = *role;
            out.default_value = attr_json.value("default_value", std::string{});
            out.is_optional   = attr_json.value("optional",  false);
        }
        catch (json::exception const& e)
        {
            return std::unexpected(schema_error(
                std::string("attribute parse error: ") + e.what()));
        }
        return out;
    }

    RegistryLoadResult deserialize_registry(std::string_view jsonstr)
    {
        json const doc = parse_document(jsonstr);

        RegistryLoadResult result;

        if (auto it = doc.find("types"); it != doc.end() and it->is_array())
        {
            for (auto const& type_json : *it)
            {
                if (not type_json.contains("type"))
                {
                    result.diagnostics.push_back(schema_error("type missing 'type' field"));
                    continue;
                }

                NodeType    nt;
                std::string library;
                try
                {
                    nt.type     = type_json.at("type").get<std::string>();
                    library     = type_json.value("library",  std::string{});
                    nt.category = type_json.value("category", std::string{});
                    nt.help     = type_json.value("help",     std::string{});
                    nt.modes    = type_json.value("modes",    std::vector<std::string>{});
                }
                catch (json::exception const& e)
                {
                    result.diagnostics.push_back(schema_error(
                        std::string("type parse error: ") + e.what()));
                    continue;
                }

                if (auto attrs_it = type_json.find("attributes"); attrs_it != type_json.end() and attrs_it->is_array())
                {
                    for (auto const& attr_json : *attrs_it)
                    {
                        auto const spec = parse_attribute_spec(attr_json, nt.type);
                        if (not spec)
                        {
                            result.diagnostics.push_back(spec.error());
                            continue;
                        }
                        nt.attributes.push_back(*spec);
                    }
                }

                if (not is_clean_mode_list(nt.modes))
                {
                    result.diagnostics.push_back(schema_error(
                        "type '" + nt.type + "' declares \"disable\", an empty or a duplicate mode"));
                    continue;
                }
                if (result.registry.add(std::move(library), nt))
                {
                    Diagnostic d;
                    d.kind    = Diagnostic::Kind::DuplicateTypeName;
                    d.message = "duplicate node type '" + nt.type + "'";
                    result.diagnostics.push_back(d);
                }
            }
        }

        return result;
    }
}
