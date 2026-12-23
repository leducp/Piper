#include "piper/registry.h"

#include "piper/modes.h"

namespace piper
{
    std::error_code NodeRegistry::add(NodeType const& type)
    {
        if (not is_clean_mode_list(type.modes))
        {
            return GraphError::InvalidModeList;
        }
        if (not types_.emplace(type.type, type).second)
        {
            return GraphError::DuplicateType;
        }
        return {};
    }

    std::error_code NodeRegistry::add(std::string library, NodeType const& type)
    {
        if (std::error_code const error = add(type))
        {
            return error;
        }
        if (not library.empty())
        {
            library_of_.emplace(type.type, std::move(library));
        }
        return {};
    }

    std::string_view NodeRegistry::library_of(std::string_view type_name) const
    {
        auto it = library_of_.find(std::string(type_name));
        if (it == library_of_.end())
        {
            return {};
        }
        return it->second;
    }

    NodeType const* NodeRegistry::find(std::string_view type_name) const
    {
        auto it = types_.find(std::string(type_name));
        if (it == types_.end())
        {
            return nullptr;
        }
        return &it->second;
    }

    std::vector<NodeType const*> NodeRegistry::all() const
    {
        std::vector<NodeType const*> result;
        result.reserve(types_.size());
        for (auto const& kv : types_)
        {
            result.push_back(&kv.second);
        }
        return result;
    }
}
