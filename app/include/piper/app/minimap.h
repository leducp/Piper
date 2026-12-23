#ifndef PIPER_APP_MINIMAP_H
#define PIPER_APP_MINIMAP_H

#include <optional>

#include "piper/app/document.h"
#include "piper/canvas/cull.h"

namespace piper::studio
{
    // Screen rect of the mini-map; nullopt for an empty graph or a canvas too small for it.
    std::optional<canvas::Aabb> minimap_rect(Document const& doc);

    // Graph overview in the canvas pane's bottom-right: click to jump, drag
    // the view, wheel to zoom. Faded while the whole graph is in view.
    // Returns whether the mouse is on it.
    bool draw_minimap(Document& doc, canvas::LayoutMetrics const& layout);
}

#endif
