#ifndef PIPER_ERRORS_H
#define PIPER_ERRORS_H

#include <expected>
#include <initializer_list>
#include <system_error>
#include <type_traits>

namespace piper
{
    // A value or why there is none. A function without a value returns std::error_code.
    template<typename T, typename E = std::error_code>
    using result = std::expected<T, E>;

    // std::errc::no_such_file_or_directory, for a result with nothing to give.
    std::unexpected<std::error_code> not_found();

    // The first failure of several calls made in order; no error when all worked.
    std::error_code first_error(std::initializer_list<std::error_code> errors);

    enum class GraphError
    {
        UnknownNode = 1,
        UnknownAttribute,
        UnknownMode,
        InvalidModeName,    // empty or "disable"
        DuplicateMode,
        LastMode,           // a node keeps at least one mode
        InvalidModeList,    // empty, or holds an empty name, "disable" or a duplicate
        UnknownProfile,
        DefaultProfile,     // the default profile cannot be removed
        UnknownLink,
        UnknownStage,
        UnknownAnnotation,
        UnknownLabel,
        InvalidId,          // 0 or the largest value, see is_valid_id()
        DuplicateId,
        DuplicateStage,
        DuplicateProfile,
        DuplicateType,
    };

    // Codes compare equal to the std::errc of the same meaning, e.g. an
    // unknown node to std::errc::no_such_file_or_directory.
    std::error_category const& graph_category();
    std::error_code make_error_code(GraphError e);
}

template<>
struct std::is_error_code_enum<piper::GraphError> : std::true_type {};

#endif
