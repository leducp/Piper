#include <string>

#include "piper/errors.h"

namespace piper
{
    class GraphCategory final : public std::error_category
    {
    public:
        char const* name() const noexcept override { return "piper.graph"; }

        std::string message(int value) const override
        {
            switch (static_cast<GraphError>(value))
            {
                case GraphError::UnknownNode:      { return "unknown node"; }
                case GraphError::UnknownAttribute: { return "unknown attribute"; }
                case GraphError::UnknownMode:      { return "unknown mode"; }
                case GraphError::InvalidModeName:  { return "a mode name cannot be empty or \"disable\""; }
                case GraphError::DuplicateMode:    { return "the node already has this mode"; }
                case GraphError::LastMode:         { return "a node keeps at least one mode"; }
                case GraphError::InvalidModeList:  { return "a mode list must be non-empty, without empty names, \"disable\" or duplicates"; }
                case GraphError::UnknownProfile:   { return "unknown profile"; }
                case GraphError::DefaultProfile:   { return "the default profile cannot be removed"; }
                case GraphError::UnknownLink:      { return "unknown link"; }
                case GraphError::UnknownStage:     { return "unknown stage"; }
                case GraphError::UnknownAnnotation: { return "unknown annotation"; }
                case GraphError::UnknownLabel:     { return "unknown label"; }
                case GraphError::InvalidId:        { return "0 and the largest value are not valid ids"; }
                case GraphError::DuplicateId:      { return "the graph already uses this id"; }
                case GraphError::DuplicateStage:   { return "the graph already has a stage of that name"; }
                case GraphError::DuplicateProfile: { return "the graph already has a profile of that name"; }
                case GraphError::DuplicateType:    { return "a node type of that name is already registered"; }
            }
            return "unknown graph error";
        }

        std::error_condition default_error_condition(int value) const noexcept override
        {
            switch (static_cast<GraphError>(value))
            {
                case GraphError::UnknownNode:
                case GraphError::UnknownAttribute:
                case GraphError::UnknownMode:
                case GraphError::UnknownProfile:
                case GraphError::UnknownLink:
                case GraphError::UnknownStage:
                case GraphError::UnknownAnnotation:
                case GraphError::UnknownLabel:
                {
                    return std::errc::no_such_file_or_directory;
                }
                case GraphError::InvalidModeName:
                case GraphError::InvalidModeList:
                case GraphError::InvalidId:
                {
                    return std::errc::invalid_argument;
                }
                case GraphError::DuplicateMode:
                case GraphError::DuplicateId:
                case GraphError::DuplicateStage:
                case GraphError::DuplicateProfile:
                case GraphError::DuplicateType:
                {
                    return std::errc::file_exists;
                }
                case GraphError::LastMode:
                case GraphError::DefaultProfile:
                {
                    return std::errc::operation_not_permitted;
                }
            }
            return { value, *this };
        }
    };

    std::unexpected<std::error_code> not_found()
    {
        return std::unexpected(std::make_error_code(std::errc::no_such_file_or_directory));
    }

    std::error_code first_error(std::initializer_list<std::error_code> errors)
    {
        for (std::error_code const& error : errors)
        {
            if (error)
            {
                return error;
            }
        }
        return {};
    }

    std::error_category const& graph_category()
    {
        static GraphCategory const category;
        return category;
    }

    std::error_code make_error_code(GraphError e)
    {
        return { static_cast<int>(e), graph_category() };
    }
}
