#ifndef PIPER_APP_CANVAS_OVERLAY_H
#define PIPER_APP_CANVAS_OVERLAY_H

#include <string>
#include <vector>

#include "piper/app/document.h"
#include "piper/registry.h"

namespace piper::studio
{
    struct OverlayOptions
    {
        bool                      problems{false};    // error and warning badges on nodes
        bool                      callouts{false};    // error callouts, and warnings pinned from their badge
        std::string               highlight_profile;  // outline the nodes this profile changes
        std::vector<canvas::Aabb> reserved;           // no callout covers these
    };

    struct OverlayResult
    {
        bool        hovered{false};     // a badge or a callout is under the mouse
        std::string fixed;              // the fix applied this frame, if any
    };

    // Idle / off badges, problem badges and callouts over the canvas drawn
    // just before, in the same window. A callout covers no node; one with no
    // room collapses to its node's badge. Fixes go through the command stack.
    OverlayResult draw_canvas_overlay(Document& doc, NodeRegistry const& registry,
                                      OverlayOptions const& options);

    // The problem's Fix button, greyed when it has no fix; returns the label of the fix applied.
    std::string problem_fix_button(Document& doc, Diagnostic const& problem, NodeRegistry const& registry);
    float problem_fix_width();
}

#endif
