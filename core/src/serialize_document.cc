#include <cstdlib>
#include <stdexcept>

#include "piper/serialize_v2.h"

#include "diagnostic_helpers.h"
#include "serialize_internal.h"

namespace piper::v2
{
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

    json const* find_section(json const& owner, char const* field, json::value_t expected,
                             std::string const& owner_name, std::vector<Diagnostic>& diags)
    {
        auto const it = owner.find(field);
        if (it == owner.end())
        {
            return nullptr;
        }
        if (it->type() == expected)
        {
            return &*it;
        }
        std::string message = std::string{ "'" } + field + "' is not an " + json(expected).type_name();
        if (not owner_name.empty())
        {
            message = owner_name + ": " + message;
        }
        diags.push_back(schema_error(message));
        return nullptr;
    }

    // Copying and writing a JSON value recurse into it.
    bool check_depth(int depth, json::parse_event_t, json&)
    {
        constexpr int max_depth = 100;
        if (depth > max_depth)
        {
            throw std::runtime_error("malformed JSON: nested more than " + std::to_string(max_depth) + " deep");
        }
        return true;
    }

    json parse_document(std::string_view text)
    {
        json doc;
        int  version = 0;
        try
        {
            doc     = json::parse(text, check_depth);
            version = doc.value("version", 0);
        }
        catch (json::exception const& e)
        {
            throw std::runtime_error(std::string("malformed JSON: ") + e.what());
        }
        if (version != format_version)
        {
            throw std::runtime_error(
                "unsupported V2 format version " + std::to_string(version)
                + " (expected " + std::to_string(format_version) + ")");
        }
        return doc;
    }

    json parse_pipelines(std::string_view text)
    {
        json const doc = parse_document(text);
        auto const it  = doc.find("pipelines");
        if (it == doc.end() or not it->is_array())
        {
            throw std::runtime_error("not a pipeline file: no 'pipelines' array");
        }
        return *it;
    }

    std::vector<std::string> split_bundle(std::string_view jsonstr)
    {
        std::vector<std::string> bundles;
        for (json const& pipeline_json : parse_pipelines(jsonstr))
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
}
