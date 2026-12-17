#ifndef PIPER_APP_CANVAS_OVERLAY_H
#define PIPER_APP_CANVAS_OVERLAY_H

#include <string>

#include "piper/app/document.h"
#include "piper/registry.h"

namespace piper::studio
{
    struct OverlayOptions
    {
        bool        problems{false};    // error and warning badges on nodes
        bool        callouts{false};    // error callouts, and warnings pinned from their badge
        std::string highlight_profile;  // outline the nodes this profile changes
    };

    struct OverlayResult
    {
        bool        hovered{false};     // a badge or a callout is under the mouse
        std::string fixed;              // the fix applied this frame, if any
    };

    // Idle / off badges, problem badges and callouts over the canvas drawn
    // just before, in the same window. Fixes go through the command stack.
    OverlayResult draw_canvas_overlay(Document& doc, NodeRegistry const& registry,
                                      OverlayOptions const& options);
}

#endif
