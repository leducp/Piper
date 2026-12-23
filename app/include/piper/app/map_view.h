#ifndef PIPER_APP_MAP_VIEW_H
#define PIPER_APP_MAP_VIEW_H

#include "piper/node.h"

namespace piper::studio
{
    struct Box
    {
        Point min;
        Point max;

        float width() const  { return max.x - min.x; }
        float height() const { return max.y - min.y; }
        Point centre() const { return Point{ (min.x + max.x) * 0.5f, (min.y + max.y) * 0.5f }; }
        bool  contains(Point p) const
        {
            return p.x >= min.x and p.x <= max.x and p.y >= min.y and p.y <= max.y;
        }
    };

    Box merge(Box const& a, Box const& b);
    // Empty box when they do not overlap.
    Box intersect(Box const& a, Box const& b);

    // Point of `box` closest to `p`.
    Point nearest(Box const& box, Point p);

    // Canvas to mini-map: map = offset + canvas * scale.
    struct MapTransform
    {
        float scale{1.0f};
        Point offset;

        Point to_map(Point canvas) const;
        Point to_canvas(Point map) const;
        Box   to_map(Box const& canvas) const;
    };

    // Fits `content` centred in `map`, `inset` from each side.
    MapTransform fit_map(Box const& content, Box const& map, float inset);

    // The view already shows all of `graph`: the mini-map adds nothing.
    bool shows_all(Box const& view, Box const& graph);
}

#endif
