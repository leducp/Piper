#ifndef PIPER_APP_MAP_VIEW_H
#define PIPER_APP_MAP_VIEW_H

#include "piper/canvas/aabb.h"

namespace piper::studio
{
    // Empty box when they do not overlap.
    canvas::Aabb intersect(canvas::Aabb const& a, canvas::Aabb const& b);

    // Point of `box` closest to `p`.
    ImVec2 nearest(canvas::Aabb const& box, ImVec2 p);

    // Canvas to mini-map: map = offset + canvas * scale.
    struct MapTransform
    {
        float  scale{1.0f};
        ImVec2 offset;

        ImVec2 to_map(ImVec2 canvas) const;
        ImVec2 to_canvas(ImVec2 map) const;
        canvas::Aabb to_map(canvas::Aabb const& canvas) const;
    };

    // Fits `content` centred in `map`, `inset` from each side.
    MapTransform fit_map(canvas::Aabb const& content, canvas::Aabb const& map, float inset);

    // The view already shows all of `graph`: the mini-map adds nothing.
    bool shows_all(canvas::Aabb const& view, canvas::Aabb const& graph);
}

#endif
