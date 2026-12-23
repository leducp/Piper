#ifndef PIPER_APP_SCOPE_VIEW_H
#define PIPER_APP_SCOPE_VIEW_H

#include <optional>
#include <string>
#include <vector>

#include "piper/app/scope.h"
#include "piper/app/scope_capture.h"

// Shared by the parts of the scope panel.
namespace piper::studio::scope
{
    std::string format_seconds(double seconds);
    // A dash when there is no value.
    std::string format_reading(std::optional<double> value);

    // nullptr when there is no channel.
    Channel* selected_channel(Scope& scope);
    // Records what a cache is computed from; true when it has to be recomputed.
    bool refresh(Picture& cached, Window const& shown, int columns);
    char const* channel_close_tip(Channel const& c);
    // Middle press and release over the same channel closes it; returns it then.
    std::string middle_close(Scope& scope, std::string const& over);

    void draw_toolbar(Scope& scope, Window const& shown, bool acquiring, Log const& log);
    void draw_trigger_bar(Scope& scope, std::vector<std::string> const& stages);
    // Sets `close` to the channel middle-clicked, if any.
    void draw_screen(Scope& scope, Window const& shown, std::string& close);
}

#endif
