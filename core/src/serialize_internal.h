#ifndef PIPER_CORE_SERIALIZE_INTERNAL_H
#define PIPER_CORE_SERIALIZE_INTERNAL_H

#include <string>
#include <string_view>
#include <vector>

#include <nlohmann/json.hpp>

#include "piper/attribute.h"
#include "piper/diagnostic.h"
#include "piper/errors.h"
#include "piper/graph.h"

namespace piper::v2
{
    // Internal to the serialize_*.cc files.
    using nlohmann::json;

    char const*                 role_to_str(AttributeSpec::Role r);
    result<AttributeSpec::Role> role_from_str(std::string_view s);

    // Both throw std::runtime_error, see deserialize_bundle().
    json parse_document(std::string_view text);
    json parse_pipelines(std::string_view text);

    // Null when `field` is missing or not an `expected` (array or object); only the
    // latter is reported, in the name of `owner_name` when it is not empty.
    json const* find_section(json const& owner, char const* field, json::value_t expected,
                             std::string const& owner_name, std::vector<Diagnostic>& diags);

    void check_stage_references(Graph const& g, std::vector<Diagnostic>& diags);
}

#endif
