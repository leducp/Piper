#include "piper/engine/registry.h"

namespace piper::engine
{
    std::error_code StepRegistry::add(std::string type, StepFactory factory)
    {
        if (not factories_.try_emplace(std::move(type), std::move(factory)).second)
        {
            return EngineError::DuplicateStep;
        }
        return {};
    }

    StepFactory const* StepRegistry::find(std::string_view type) const
    {
        auto it = factories_.find(std::string(type));
        if (it == factories_.end())
        {
            return nullptr;
        }
        return &it->second;
    }
}
