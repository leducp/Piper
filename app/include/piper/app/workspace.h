#ifndef PIPER_APP_WORKSPACE_H
#define PIPER_APP_WORKSPACE_H

#include <array>
#include <cstddef>
#include <string>
#include <string_view>

#include <imgui.h>

#include "piper/app/session_log.h"
#include "piper/diagnostic.h"

namespace piper::studio
{
    constexpr std::array<Diagnostic::Severity, 3> all_severities{
        Diagnostic::Severity::Error,
        Diagnostic::Severity::Warning,
        Diagnostic::Severity::Info,
    };

    char const* severity_name(Diagnostic::Severity severity);

    // "1 error", "3 warnings", "2 info".
    std::string severity_count(Diagnostic::Severity severity, std::size_t count);

    std::string log_line(SessionLog::Entry const& entry);

    // One segment of a toggle group: optional coloured dot, label, then a
    // muted hint (e.g. the shortcut or a count).
    bool segment_button(char const* id, char const* label, char const* hint,
                        bool selected, ImU32 dot, std::string_view reason);

    // Drag handle between two panels; `direction` is +1 when dragging
    // right / down grows `value`, -1 when it shrinks it.
    void draw_splitter(char const* id, ImVec2 pos, ImVec2 size, float& value,
                       float direction, bool horizontal);
}

#endif
