#ifndef PIPER_APP_RATE_OVERLAY_H
#define PIPER_APP_RATE_OVERLAY_H

#include <optional>

#include "piper/app/document.h"
#include "piper/app/rate_view.h"
#include "piper/theme.h"

namespace piper::studio
{
    struct RateOverlayResult
    {
        bool                    hovered{false};  // a chip or the legend is under the mouse
        std::optional<ColourBy> colour_by;       // picked in the legend this frame
        canvas::Aabb            legend;
    };

    // Stage chips on pins run elsewhere than their node, "prev tick" tags on
    // cross-stage wires and the colour legend, over the canvas drawn just
    // before. The legend ends before `right`.
    RateOverlayResult draw_rate_overlay(Document& doc, piper::Theme const& theme, ColourBy colour_by,
                                        float right);
}

#endif
