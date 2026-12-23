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
                case EngineError::NotBuilt:       { return "not built yet, or rebuilt since: pins, members, modes and now() are valid from declare_io() to the next build()"; }
                case EngineError::WrongType:      { return "the value has another type"; }
                case EngineError::UnwiredInput:   { return "the input is not wired"; }
                case EngineError::UnknownPin:     { return "the node has no pin of that name"; }
                case EngineError::UnknownMember:  { return "the node has no member of that name"; }
                case EngineError::InvalidMember:  { return "a member value is not valid"; }
                case EngineError::UnknownExternal: { return "no external input or output has that name"; }
                case EngineError::UnknownStage:   { return "the graph has no stage of that name"; }
                case EngineError::DuplicateInput: { return "the input is already declared"; }
            }
            return "unknown engine error";
        }

        std::error_condition default_error_condition(int value) const noexcept override
        {
            switch (static_cast<EngineError>(value))
            {
                case EngineError::UnknownProfile:
                case EngineError::UnwiredInput:
                case EngineError::UnknownPin:
                case EngineError::UnknownMember:
                case EngineError::UnknownExternal:
                case EngineError::UnknownStage:
                {
                    return std::errc::no_such_file_or_directory;
                }
                case EngineError::WrongType:
                case EngineError::InvalidMember:
                {
                    return std::errc::invalid_argument;
                }
                case EngineError::DuplicateStep:
                case EngineError::DuplicateInput:
                {
                    return std::errc::file_exists;
                }
                case EngineError::NotBuilt:
                {
                    return std::errc::operation_not_permitted;
                }
            }
            return { value, *this };
        }
    };

    std::error_category const& engine_category()
    {
        static EngineCategory const category;
        return category;
    }

    std::error_code make_error_code(EngineError e)
    {
        return { static_cast<int>(e), engine_category() };
    }
}
