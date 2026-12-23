#include <algorithm>
#include <cmath>

#include <imgui.h>

#include "piper/canvas/cull.h"

namespace piper::canvas
{
    namespace
    {
        // Width of a pin label at the unscaled (zoom 1) font, or 0
        // when the label is empty or no ImGui context is active.
        // Bare ImGui::CalcTextSize works fine at any frame stage as
        // long as a context exists; tests run without one and skip.
        float label_width(std::string_view label)
        {
            if (label.empty() or ImGui::GetCurrentContext() == nullptr)
            {
                return 0.0f;
            }
            return ImGui::CalcTextSize(label.data(),
                                       label.data() + label.size()).x;
        }
    }

    bool pin_on_left(PinKind kind, bool flip_side)
    {
        bool left = (kind == PinKind::Input);
        if (flip_side)
        {
            left = not left;
        }
        return left;
    }

    // Count of pins rendered on the given side (left = true).
    std::size_t pins_on_side(Node const& node, bool left)
    {
        std::size_t n = 0;
        for (auto const& p : node.inputs)
        {
            if (pin_on_left(PinKind::Input, p.flip_side) == left) { ++n; }
        }
        for (auto const& p : node.outputs)
        {
            if (pin_on_left(PinKind::Output, p.flip_side) == left) { ++n; }
        }
        return n;
    }

    // n-th pin on the given side, in encounter order (inputs then
    // outputs). nullptr when the column has fewer than n+1 pins.
    Pin const* nth_pin_on_side(Node const& node, bool left, std::size_t n)
    {
        std::size_t seen = 0;
        for (auto const& p : node.inputs)
        {
            if (pin_on_left(PinKind::Input, p.flip_side) == left)
            {
                if (seen == n) { return &p; }
                ++seen;
            }
        }
        for (auto const& p : node.outputs)
        {
            if (pin_on_left(PinKind::Output, p.flip_side) == left)
            {
                if (seen == n) { return &p; }
                ++seen;
            }
        }
        return nullptr;
    }

    float node_total_width(Node const& node, LayoutMetrics const& metrics)
    {
        float w = std::max(node.body_min_size.x, metrics.min_width);

        // Title must fit in the header; padding matches style.node_padding.x.
        constexpr float title_pad_x = 8.0f;
        float const     title_w     = label_width(node.title);
        if (title_w > 0.0f)
        {
            float const needed = title_w + 2.0f * title_pad_x;
            if (needed > w)
            {
                w = needed;
            }
        }

        // Auto-fit pin labels: each row may carry both an input
        // label (left-anchored) and an output label (right-
        // anchored), so the body must be wide enough that they do
        // not overlap.
        std::size_t const rows = std::max(pins_on_side(node, true),
                                          pins_on_side(node, false));
        for (std::size_t r = 0; r < rows; ++r)
        {
            float in_w  = 0.0f;
            float out_w = 0.0f;
            if (Pin const* lp = nth_pin_on_side(node, true, r); lp != nullptr)
            {
                in_w = label_width(lp->label);
            }
            if (Pin const* rp = nth_pin_on_side(node, false, r); rp != nullptr)
            {
                out_w = label_width(rp->label);
            }
            float const needed = in_w + out_w + metrics.label_padding;
            if (needed > w)
            {
                w = needed;
            }
        }
        return w;
    }

    Aabb node_aabb(Node const& node, LayoutMetrics const& metrics)
    {
        if (node.shape != Shape::Rect)
        {
            // Compact label pentagon: title text + padding, plus the
            // chevron-tip extent on the abstraction side. Padding
            // matches style.node_padding so the title sits flush.
            constexpr float pad_x = 8.0f;
            constexpr float pad_y = 6.0f;
            ImVec2 title_size{ 0.0f, 0.0f };
            if (not node.title.empty() and ImGui::GetCurrentContext() != nullptr)
            {
                title_size = ImGui::CalcTextSize(node.title.data(),
                                                  node.title.data() + node.title.size());
            }
            float const min_dim = metrics.pin_row_height;
            float const body_h  = std::max(title_size.y + 2.0f * pad_y, min_dim);
            float const tip     = body_h * 0.5f;
            float const body_w  = std::max(title_size.x + 2.0f * pad_x, min_dim) + tip;
            return Aabb{
                node.pos,
                ImVec2{ node.pos.x + body_w, node.pos.y + body_h },
            };
        }

        // Body height = pin rows + host-declared extra content,
        // floored by min_body_height so a node with no pins and no
        // extra content still has a clickable body.
        std::size_t const pin_rows      = std::max(pins_on_side(node, true),
                                                   pins_on_side(node, false));
        float const       pin_content_h = float(pin_rows) * metrics.pin_row_height;
        float const       extra         = std::max(0.0f, node.body_min_size.y);
        float const       content_h     = std::max(pin_content_h + extra, metrics.min_body_height);

        float const total_h = metrics.header_height + content_h;
        float const total_w = node_total_width(node, metrics);

        return Aabb{
            node.pos,
            ImVec2{ node.pos.x + total_w, node.pos.y + total_h },
        };
    }

    std::vector<std::size_t> cull_visible(
        std::span<Node const>  nodes,
        Aabb const&            viewport,
        LayoutMetrics const&   metrics)
    {
        std::vector<std::size_t> result;
        result.reserve(nodes.size());
        for (std::size_t i = 0; i < nodes.size(); ++i)
        {
            if (node_aabb(nodes[i], metrics).intersects(viewport))
            {
                result.push_back(i);
            }
        }
        return result;
    }

    ImVec2 pin_center_in_node(Node const& node,
                              PinKind kind,
                              std::size_t index,
                              LayoutMetrics const& metrics)
    {
        if (node.shape != Shape::Rect)
        {
            // Label pentagons hang their single pin on the flat edge
            // (opposite the chevron tip), centered on body mid-height.
            Aabb const a     = node_aabb(node, metrics);
            float const mid_y = (a.min.y + a.max.y) * 0.5f;
            if (node.shape == Shape::LabelIn)
            {
                return ImVec2{ a.min.x, mid_y };
            }
            return ImVec2{ a.max.x, mid_y };
        }
        bool flip = false;
        if (kind == PinKind::Input)
        {
            flip = node.inputs[index].flip_side;
        }
        else
        {
            flip = node.outputs[index].flip_side;
        }
        bool const left = pin_on_left(kind, flip);

        // Row within the pin's side-column: count same-side pins that
        // precede it in encounter order (inputs then outputs).
        std::size_t row   = 0;
        bool        found = false;
        for (std::size_t i = 0; i < node.inputs.size(); ++i)
        {
            if (kind == PinKind::Input and i == index) { found = true; break; }
            if (pin_on_left(PinKind::Input, node.inputs[i].flip_side) == left) { ++row; }
        }
        if (not found)
        {
            for (std::size_t i = 0; i < node.outputs.size(); ++i)
            {
                if (kind == PinKind::Output and i == index) { break; }
                if (pin_on_left(PinKind::Output, node.outputs[i].flip_side) == left) { ++row; }
            }
        }

        float const y = node.pos.y
                      + metrics.header_height
                      + (float(row) + 0.5f) * metrics.pin_row_height;
        if (left)
        {
            return ImVec2{ node.pos.x, y };
        }
        return ImVec2{ node.pos.x + node_total_width(node, metrics), y };
    }

    BezierPoints link_bezier(ImVec2 const& a, ImVec2 const& b, float strength)
    {
        float const ext = std::max(std::abs(b.x - a.x) * 0.5f, strength);
        return BezierPoints{
            a,
            ImVec2{ a.x + ext, a.y },
            ImVec2{ b.x - ext, b.y },
            b,
        };
    }

    ImVec2 bezier_at(BezierPoints const& bez, float t)
    {
        float const u  = 1.0f - t;
        float const b0 = u * u * u;
        float const b1 = 3.0f * u * u * t;
        float const b2 = 3.0f * u * t * t;
        float const b3 = t * t * t;
        return ImVec2{
            b0 * bez.a.x + b1 * bez.c1.x + b2 * bez.c2.x + b3 * bez.b.x,
            b0 * bez.a.y + b1 * bez.c1.y + b2 * bez.c2.y + b3 * bez.b.y,
        };
    }

    result<Segment> clip_segment(Segment const& line, Aabb const& box)
    {
        double const dx = double(line.b.x) - line.a.x;
        double const dy = double(line.b.y) - line.a.y;
        if (not std::isfinite(dx) or not std::isfinite(dy))
        {
            return std::unexpected(std::make_error_code(std::errc::no_such_file_or_directory));
        }
        double t0 = 0.0;
        double t1 = 1.0;
        auto clip_axis = [&](double start, double delta, double lo, double hi)
        {
            if (delta == 0.0)
            {
                return start >= lo and start <= hi;
            }
            double const a = (lo - start) / delta;
            double const b = (hi - start) / delta;
            t0 = std::max(t0, std::min(a, b));
            t1 = std::min(t1, std::max(a, b));
            return t0 <= t1;
        };
        if (not clip_axis(line.a.x, dx, box.min.x, box.max.x)
            or not clip_axis(line.a.y, dy, box.min.y, box.max.y))
        {
            return std::unexpected(std::make_error_code(std::errc::no_such_file_or_directory));
        }
        return Segment{
            ImVec2{ float(line.a.x + dx * t0), float(line.a.y + dy * t0) },
            ImVec2{ float(line.a.x + dx * t1), float(line.a.y + dy * t1) },
        };
    }

    std::vector<Segment> bezier_dashes(BezierPoints const& bez, float dash, float gap, Aabb const& clip)
    {
        constexpr int segments = 48;
        std::vector<Segment> dashes;
        double const period = double(dash) + gap;
        if (not (period > 0.0))
        {
            return dashes;
        }
        double travelled = 0.0;
        ImVec2 prev = bez.a;
        for (int i = 1; i <= segments; ++i)
        {
            ImVec2 const next   = bezier_at(bez, float(i) / float(segments));
            double const length = std::hypot(double(next.x) - prev.x, double(next.y) - prev.y);
            result<Segment> const seen = clip_segment(Segment{ prev, next }, clip);
            if (seen.has_value() and length > 0.0)
            {
                double const skipped = std::hypot(double(seen->a.x) - prev.x, double(seen->a.y) - prev.y);
                double const shown   = std::hypot(double(seen->b.x) - seen->a.x, double(seen->b.y) - seen->a.y);
                double const phase   = std::fmod(travelled + skipped, period);
                double const ux      = (double(next.x) - prev.x) / length;
                double const uy      = (double(next.y) - prev.y) / length;
                int    const count   = int(shown / period) + 2;
                for (int k = 0; k < count; ++k)
                {
                    double const from = std::max(k * period - phase, 0.0);
                    double const to   = std::min(k * period - phase + dash, shown);
                    if (to > from)
                    {
                        dashes.push_back(Segment{
                            ImVec2{ float(seen->a.x + ux * from), float(seen->a.y + uy * from) },
                            ImVec2{ float(seen->a.x + ux * to),   float(seen->a.y + uy * to) },
                        });
                    }
                }
            }
            if (std::isfinite(length))
            {
                travelled += length;
            }
            prev = next;
        }
        return dashes;
    }
}
