#include <algorithm>
#include <utility>

#include "piper/serialize_v2.h"

#include "diagnostic_helpers.h"
#include "piper/modes.h"
#include "serialize_internal.h"

namespace piper::v2
{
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

        if (json const* types = find_section(doc, "types", json::value_t::array, {}, result.diagnostics))
        {
            for (auto const& type_json : *types)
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

                if (json const* attrs = find_section(type_json, "attributes", json::value_t::array,
                                                     "type '" + nt.type + "'", result.diagnostics))
                {
                    for (auto const& attr_json : *attrs)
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
                    result.diagnostics.push_back({
                        .kind    = Diagnostic::Kind::DuplicateTypeName,
                        .message = "duplicate node type '" + nt.type + "'" });
                }
            }
        }

        return result;
    }
}
