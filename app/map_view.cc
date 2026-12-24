#include <algorithm>

#include "piper/app/map_view.h"

namespace piper::studio
{
    canvas::Aabb intersect(canvas::Aabb const& a, canvas::Aabb const& b)
    {
        canvas::Aabb r{ ImVec2{ std::max(a.min.x, b.min.x), std::max(a.min.y, b.min.y) },
                        ImVec2{ std::min(a.max.x, b.max.x), std::min(a.max.y, b.max.y) } };
        if (r.width() < 0.0f or r.height() < 0.0f)
        {
            return canvas::Aabb{ r.min, r.min };
        }
        return r;
    }

    ImVec2 nearest(canvas::Aabb const& box, ImVec2 p)
    {
        return ImVec2{ std::clamp(p.x, box.min.x, box.max.x), std::clamp(p.y, box.min.y, box.max.y) };
    }

    ImVec2 MapTransform::to_map(ImVec2 canvas) const
    {
        return ImVec2{ offset.x + canvas.x * scale, offset.y + canvas.y * scale };
    }

    ImVec2 MapTransform::to_canvas(ImVec2 map) const
    {
        return ImVec2{ (map.x - offset.x) / scale, (map.y - offset.y) / scale };
    }

    canvas::Aabb MapTransform::to_map(canvas::Aabb const& canvas) const
    {
        return canvas::Aabb{ to_map(canvas.min), to_map(canvas.max) };
    }

    MapTransform fit_map(canvas::Aabb const& content, canvas::Aabb const& map, float inset)
    {
        float const w = std::max(content.width(), 1.0f);
        float const h = std::max(content.height(), 1.0f);
        float const room_w = std::max(map.width() - 2.0f * inset, 1.0f);
        float const room_h = std::max(map.height() - 2.0f * inset, 1.0f);

        MapTransform t;
        t.scale = std::min(room_w / w, room_h / h);
        ImVec2 const c = content.centre();
        ImVec2 const m = map.centre();
        t.offset = ImVec2{ m.x - c.x * t.scale, m.y - c.y * t.scale };
        return t;
    }

    bool shows_all(canvas::Aabb const& view, canvas::Aabb const& graph)
    {
        return view.contains(graph.min) and view.contains(graph.max);
    }
}
