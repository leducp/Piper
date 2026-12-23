#include <algorithm>
#include <utility>

#include "piper/serialize_v2.h"

#include "piper/builtin_types.h"
#include "piper/rgba_io.h"
#include "serialize_internal.h"

namespace piper::v2
{
    template<typename... Ts>
    bool matches_any_tag(std::string_view dt, TypeList<Ts...>)
    {
        return ((dt == data_type_string<Ts>()) or ...);
    }

    // Encode an Attribute's stringly-typed in-memory value into the JSON
    // shape dictated by data_type. Numerics become JSON numbers, "bool"
    // becomes a JSON boolean; everything else (and any parse failure)
    // falls back to a verbatim JSON string so user content is never lost.
    json encode_attr_value(std::string const& value, std::string const& data_type)
    {
        if (matches_any_tag(data_type, BuiltinScalars{}))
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
}
