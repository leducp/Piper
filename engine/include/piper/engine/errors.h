#ifndef PIPER_ENGINE_ERRORS_H
#define PIPER_ENGINE_ERRORS_H

#include <system_error>
#include <type_traits>

#include "piper/errors.h"

namespace piper::engine
{
    enum class EngineError
    {
        UnknownProfile = 1,
        DuplicateStep,
        NotBuilt,           // pins, members, modes and now() exist from declare_io() to the next build()
        WrongType,
        UnwiredInput,
        UnknownPin,
        UnknownMember,
        InvalidMember,      // the member's text is not a value the step accepts
        UnknownExternal,
        UnknownStage,
        DuplicateInput,
    };

    // Codes compare equal to the std::errc of the same meaning.
    std::error_category const& engine_category();
    // Without side effects: a caller that ignores the error does not pay for it.
    [[gnu::const]] std::error_code make_error_code(EngineError e);
}

template<>
struct std::is_error_code_enum<piper::engine::EngineError> : std::true_type {};

#endif
