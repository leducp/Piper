#include <string>

#include "piper/engine/errors.h"

namespace piper::engine
{
    class EngineCategory final : public std::error_category
    {
    public:
        char const* name() const noexcept override { return "piper.engine"; }

        std::string message(int value) const override
        {
            switch (static_cast<EngineError>(value))
            {
                case EngineError::UnknownProfile: { return "the graph has no profile of that name"; }
                case EngineError::DuplicateStep:  { return "a step of that type is already registered"; }
            }
            return "unknown engine error";
        }

        std::error_condition default_error_condition(int value) const noexcept override
        {
            switch (static_cast<EngineError>(value))
            {
                case EngineError::UnknownProfile: { return std::errc::no_such_file_or_directory; }
                case EngineError::DuplicateStep:  { return std::errc::file_exists; }
            }
            return { value, *this };
        }
    };

    constinit EngineCategory const the_engine_category{};

    std::error_category const& engine_category()
    {
        return the_engine_category;
    }

    std::error_code make_error_code(EngineError e)
    {
        return { static_cast<int>(e), engine_category() };
    }
}
