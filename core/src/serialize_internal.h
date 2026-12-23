#ifndef PIPER_CORE_SERIALIZE_INTERNAL_H
#define PIPER_CORE_SERIALIZE_INTERNAL_H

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

    void check_stage_references(Graph const& g, std::vector<Diagnostic>& diags);
}

#endif
