#include "diagnostic_helpers.h"

namespace piper
{
    Diagnostic schema_error(std::string const& message)
    {
        return { .kind = Diagnostic::Kind::SchemaError, .message = message };
    }
}
