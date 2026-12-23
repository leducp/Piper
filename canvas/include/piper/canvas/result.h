#ifndef PIPER_CANVAS_RESULT_H
#define PIPER_CANVAS_RESULT_H

#include <expected>
#include <system_error>

namespace piper::canvas
{
    // Same type as piper::result: the canvas does not depend on piper_core.
    template<typename T, typename E = std::error_code>
    using result = std::expected<T, E>;
}

#endif
