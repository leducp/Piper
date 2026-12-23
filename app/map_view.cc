#include <algorithm>

#include "piper/app/map_view.h"

namespace piper::studio
{
    Box merge(Box const& a, Box const& b)
    {
        return Box{ Point{ std::min(a.min.x, b.min.x), std::min(a.min.y, b.min.y) },
                    Point{ std::max(a.max.x, b.max.x), std::max(a.max.y, b.max.y) } };
    }

    Box intersect(Box const& a, Box const& b)
    {
        Box r{ Point{ std::max(a.min.x, b.min.x), std::max(a.min.y, b.min.y) },
               Point{ std::min(a.max.x, b.max.x), std::min(a.max.y, b.max.y) } };
        if (r.width() < 0.0f or r.height() < 0.0f)
        {
            return Box{ r.min, r.min };
        }
        return r;
    }

    Point nearest(Box const& box, Point p)
    {
        return Point{ std::clamp(p.x, box.min.x, box.max.x), std::clamp(p.y, box.min.y, box.max.y) };
    }

    Point MapTransform::to_map(Point canvas) const
    {
        return Point{ offset.x + canvas.x * scale, offset.y + canvas.y * scale };
    }

    Point MapTransform::to_canvas(Point map) const
    {
        return Point{ (map.x - offset.x) / scale, (map.y - offset.y) / scale };
    }

    Box MapTransform::to_map(Box const& canvas) const
    {
        return Box{ to_map(canvas.min), to_map(canvas.max) };
    }

    MapTransform fit_map(Box const& content, Box const& map, float inset)
    {
        float const w = std::max(content.width(), 1.0f);
        float const h = std::max(content.height(), 1.0f);
        float const room_w = std::max(map.width() - 2.0f * inset, 1.0f);
        float const room_h = std::max(map.height() - 2.0f * inset, 1.0f);

        MapTransform t;
        t.scale = std::min(room_w / w, room_h / h);
        Point const c = content.centre();
        Point const m = map.centre();
        t.offset = Point{ m.x - c.x * t.scale, m.y - c.y * t.scale };
        return t;
    }

    bool shows_all(Box const& view, Box const& graph)
    {
        return view.contains(graph.min) and view.contains(graph.max);
    }
}
