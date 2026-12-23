#include <algorithm>
#include <functional>

#include <imgui.h>

#include "piper/app/canvas_adapter.h"

#include "piper/app/theme_loader.h"
#include "piper/attribute.h"
#include "piper/canvas/cull.h"
#include "piper/node.h"
#include "piper/node_type.h"
#include "piper/observed.h"

namespace piper::studio
{
    // 0 reserved as a wildcard tag for label pins (data_type "any");
    // the connect rule below treats it as compatible with everything.
    constexpr uint32_t any_type_tag = 0u;

    uint32_t type_tag_of(std::string const& data_type)
    {
        if (data_type == "any" or data_type.empty())
        {
            return any_type_tag;
        }
        std::size_t const h = std::hash<std::string>{}(data_type);
        uint32_t const tag = uint32_t(h);
        if (tag == any_type_tag)
        {
            return 1u;  // collision-avoidance for the wildcard sentinel
        }
        return tag;
    }

    canvas::PinKind kind_of(AttributeSpec::Role r)
    {
        if (r == AttributeSpec::Role::Output)
        {
            return canvas::PinKind::Output;
        }
        return canvas::PinKind::Input;
    }

    PiperCanvasGraph::PiperCanvasGraph(piper::Graph const&        graph,
                                       piper::NodeRegistry const& registry,
                                       piper::Theme const&        theme)
        : graph_(graph)
        , registry_(registry)
        , theme_(theme)
    {
        rebuild();
    }

    void PiperCanvasGraph::set_current_stage(std::string const& stage_name)
    {
        current_stage_ = stage_name;
    }

    void PiperCanvasGraph::set_active_profile(std::string const& name)
    {
        active_profile_ = name;
    }

    ImU32 darken(ImU32 color, float scale)
    {
        if (scale < 0.0f) { scale = 0.0f; }
        if (scale > 1.0f) { scale = 1.0f; }
        uint32_t r = (color >> IM_COL32_R_SHIFT) & 0xFFu;
        uint32_t g = (color >> IM_COL32_G_SHIFT) & 0xFFu;
        uint32_t b = (color >> IM_COL32_B_SHIFT) & 0xFFu;
        uint32_t const a = (color >> IM_COL32_A_SHIFT) & 0xFFu;
        r = uint32_t(float(r) * scale);
        g = uint32_t(float(g) * scale);
        b = uint32_t(float(b) * scale);
        return IM_COL32(r, g, b, a);
    }

    rgba pin_colour(piper::Graph const& graph, piper::Theme const& theme, piper::Node const& node,
                    piper::Attribute const& attr, ColourBy colour_by, std::string const& displayed)
    {
        if (colour_by == ColourBy::rate)
        {
            std::optional<rgba> const c = stage_colour(graph, pin_stage(node, attr, displayed));
            if (c.has_value())
            {
                return *c;
            }
        }
        return color_for_type(theme, attr.data_type);
    }

    rgba wire_colour(piper::Graph const& graph, piper::Theme const& theme, piper::Link const& link,
                     ColourBy colour_by, std::string const& displayed)
    {
        if (colour_by == ColourBy::rate)
        {
            std::optional<rgba> const c = stage_colour(graph, wire_stage(graph, link, displayed));
            if (c.has_value())
            {
                return *c;
            }
        }
        std::string data_type = link.data_type;
        if (piper::Node const* from = graph.find_node(link.from.node); from != nullptr)
        {
            if (piper::Attribute const* attr = from->find_attr(link.from.attr); attr != nullptr)
            {
                data_type = attr->data_type;
            }
        }
        if (data_type.empty() or data_type == "any")
        {
            return rgba::from_components(0xC0, 0xC0, 0xC0, 0xFF);
        }
        return color_for_type(theme, data_type);
    }

    StagedPin staged_pin(piper::Graph const& graph, piper::Theme const& theme, piper::Node const& node,
                         piper::Attribute const& attr, canvas::Pin const& pin)
    {
        std::vector<std::string_view> const stages = pin_stages(node, attr);
        StagedPin staged;
        staged.pin     = pin.id;
        staged.on_left = canvas::pin_on_left(pin.kind, pin.flip_side);
        staged.tip     = node.name + "." + attr.name + " runs on " + join_stages(stages);
        if (not node.stage.empty())
        {
            staged.tip += "; " + node.name + " runs on " + node.stage;
        }
        for (std::string_view const stage : stages)
        {
            staged.colours.push_back(to_imu32(stage_colour(graph, stage).value_or(theme.ui.dim)));
        }
        return staged;
    }

    canvas::Connect PiperCanvasGraph::can_connect(canvas::Pin const& a,
                                                  canvas::Pin const& b) const
    {
        if (a.type_tag == any_type_tag or b.type_tag == any_type_tag)
        {
            return canvas::Connect::Allow;
        }
        if (a.type_tag != b.type_tag)
        {
            return canvas::Connect::TypeMismatch;
        }

        PinRef const ra = pin_id_to_ref(a.id);
        PinRef const rb = pin_id_to_ref(b.id);
        if (not ra.attr.empty() and ra.node == rb.node)
        {
            return canvas::Connect::SameNode;
        }

        // An input pin may have only one source.
        canvas::Pin const* input = nullptr;
        if (a.kind == canvas::PinKind::Input)
        {
            input = &a;
        }
        else if (b.kind == canvas::PinKind::Input)
        {
            input = &b;
        }
        if (input != nullptr)
        {
            PinRef const in_ref = pin_id_to_ref(input->id);
            for (auto const& l : graph_.links())
            {
                if (l.to == in_ref)
                {
                    return canvas::Connect::AlreadyConnected;
                }
            }
        }
        return canvas::Connect::Allow;
    }

    canvas::PinId PiperCanvasGraph::ref_to_pin_id(PinRef const& ref) const
    {
        auto const it = forward_.find(PinKey{ ref.node, ref.attr });
        if (it == forward_.end())
        {
            return canvas::invalid_pin_id;
        }
        return it->second;
    }

    PinRef PiperCanvasGraph::pin_id_to_ref(canvas::PinId id) const
    {
        auto const it = reverse_.find(id.v);
        if (it == reverse_.end())
        {
            return PinRef{};
        }
        return it->second;
    }

    void PiperCanvasGraph::rebuild()
    {
        mirror_nodes_.clear();
        mirror_links_.clear();
        inputs_.clear();
        outputs_.clear();
        header_bands_.clear();
        staged_pins_.clear();
        forward_.clear();
        reverse_.clear();
        next_pin_id_ = 1;

        auto const& src_nodes = graph_.nodes();
        inputs_.resize(src_nodes.size());
        outputs_.resize(src_nodes.size());
        header_bands_.resize(src_nodes.size());
        mirror_nodes_.reserve(src_nodes.size());

        ImU32 const default_header = to_imu32(theme_.node_default_header);
        ImU32 const default_body   = to_imu32(theme_.node_default_body);

        for (std::size_t i = 0; i < src_nodes.size(); ++i)
        {
            piper::Node const& n = src_nodes[i];

            NodeType const* spec = registry_.find(n.type);

            for (auto const& a : n.attrs)
            {
                if (not piper::is_pin(a.role))
                {
                    continue;
                }
                canvas::PinId const pid{ next_pin_id_++ };
                forward_[PinKey{ n.id, a.name }] = pid;
                reverse_[pid.v]                  = PinRef{ n.id, a.name };

                bool  const active   = attr_active_in_stage(n, a, current_stage_);

                bool optional = false;
                if (spec != nullptr and a.role == AttributeSpec::Role::Input)
                {
                    for (auto const& s : spec->attributes)
                    {
                        if (s.name == a.name and s.is_optional)
                        {
                            optional = true;
                            break;
                        }
                    }
                }

                ImU32 pin_rgb = to_imu32(pin_colour(graph_, theme_, n, a, colour_by_, current_stage_));
                if (not active)
                {
                    pin_rgb = darken(pin_rgb, 0.5f);
                }

                canvas::Pin pin{};
                pin.id       = pid;
                pin.kind     = kind_of(a.role);
                pin.label    = a.name;
                pin.color    = pin_rgb;
                pin.type_tag = type_tag_of(a.data_type);
                pin.optional = optional;
                pin.flip_side = a.flip_side;
                if (staged_elsewhere(n, a))
                {
                    staged_pins_.push_back(staged_pin(graph_, theme_, n, a, pin));
                }

                if (a.role == AttributeSpec::Role::Output)
                {
                    outputs_[i].push_back(pin);
                }
                else
                {
                    inputs_[i].push_back(pin);
                }
            }
        }

        // Nodes without a mode in the active profile use the default overlay.
        piper::Profile const* active_profile = nullptr;
        if (not active_profile_.empty())
        {
            active_profile = find_profile(graph_, active_profile_);
        }
        observed_ = observed_nodes(graph_, registry_, active_profile, probed_);
        disabled_.clear();
        unscheduled_.clear();

        // Pin spans below alias inputs_/outputs_ inner vectors; do
        // not push more pins after this point.
        for (std::size_t i = 0; i < src_nodes.size(); ++i)
        {
            piper::Node const& n = src_nodes[i];
            if (not is_scheduled(graph_, n))
            {
                unscheduled_.insert(n.id);
            }

            bool const  active   = node_active_in_stage(n, current_stage_);
            ImU32       header_c = default_header;
            ImU32       body_c   = default_body;
            float       body_a   = 1.0f;

            std::string mode;
            if (active_profile != nullptr)
            {
                auto const it = active_profile->per_node.find(n.id);
                if (it != active_profile->per_node.end())
                {
                    mode = it->second;
                }
            }
            if (mode == "disable")
            {
                disabled_.insert(n.id);
                body_a   = theme_.node_body_alpha_disabled;
                header_c = darken(header_c, 0.6f);
            }
            else
            {
                if (not mode.empty() and mode != "enable")
                {
                    body_c = to_imu32(color_for_mode(theme_, mode));
                }
                if (observed_.count(n.id) == 0)
                {
                    body_a   = theme_.node_body_alpha_idle;
                    header_c = darken(header_c, 0.75f);
                }
            }

            if (not active)
            {
                header_c = darken(header_c, 0.5f);
                body_c   = darken(body_c,   0.6f);
            }

            auto& bands = header_bands_[i];
            bands.clear();
            for (auto const& gs : graph_.stages())
            {
                bool used = (n.stage == gs.name);
                if (not used and colour_by_ == ColourBy::type)
                {
                    for (auto const& a : n.attrs)
                    {
                        if (not piper::is_pin(a.role))
                        {
                            continue;
                        }
                        for (auto const& s : a.stages)
                        {
                            if (s == gs.name)
                            {
                                used = true;
                                break;
                            }
                        }
                        if (used) { break; }
                    }
                }
                if (not used)
                {
                    continue;
                }
                ImU32 c = to_imu32(gs.color);
                bool const band_active =
                    current_stage_.empty() or gs.name == current_stage_;
                if (not band_active)
                {
                    c = darken(c, 0.5f);
                }
                bands.push_back(c);
            }

            canvas::Node cn{};
            cn.id            = canvas::NodeId{ n.id };
            cn.title         = n.name;
            cn.pos           = ImVec2{ n.pos.x, n.pos.y };
            cn.header_color  = header_c;
            cn.header_bands  = bands;
            cn.body_color    = body_c;
            cn.body_alpha    = body_a;
            cn.body_min_size = ImVec2{ 0.0f, 0.0f };
            // Reserve one row per external output, even when stopped,
            // so starting the engine does not change the node's size.
            float probe_lines = 0.0f;
            for (auto const& a : n.attrs)
            {
                if (a.role == AttributeSpec::Role::ExternalOutput)
                {
                    probe_lines += 1.0f;
                }
            }
            cn.body_min_size = ImVec2{ 0.0f, probe_row_height_ * probe_lines };
            cn.inputs        = inputs_[i];
            cn.outputs       = outputs_[i];
            mirror_nodes_.push_back(cn);
        }

        // ----- Label mirrors -----
        // Each Label is rendered as a single-pin pseudo-Node so the
        // canvas's link / hit-test / drag machinery handles it
        // uniformly. The pin is wildcard-typed so any link can connect.
        label_pins_.clear();
        label_pins_.resize(graph_.labels().size());
        rgba const wildcard_color = rgba::from_components(0xC0, 0xC0, 0xC0, 0xFF);
        for (std::size_t i = 0; i < graph_.labels().size(); ++i)
        {
            piper::Label const& lbl = graph_.labels()[i];
            canvas::PinId const pid{ next_pin_id_++ };
            forward_[PinKey{ lbl.id, label_pin_name }] = pid;
            reverse_[pid.v]                            = PinRef{ lbl.id, label_pin_name };

            canvas::Pin& pin = label_pins_[i];
            pin.id   = pid;
            pin.kind = canvas::PinKind::Output;
            if (lbl.kind == LabelKind::In)
            {
                pin.kind = canvas::PinKind::Input;
            }
            // Structural attribute name is `label_pin_name` ("pin") in
            // serialized links; the visible pin label stays empty so
            // the chevron isn't cluttered with the word "pin".
            pin.label    = "";
            pin.color    = to_imu32(wildcard_color);
            pin.type_tag = type_tag_of("any");

            canvas::Node cn{};
            cn.id            = canvas::NodeId{ lbl.id };
            cn.title         = lbl.name;
            cn.pos           = ImVec2{ lbl.pos.x, lbl.pos.y };
            cn.header_color  = to_imu32(lbl.color);
            cn.body_color    = default_body;
            cn.body_alpha    = 1.0f;
            cn.body_min_size = ImVec2{ 0.0f, 0.0f };
            if (lbl.kind == LabelKind::In)
            {
                cn.shape  = canvas::Shape::LabelIn;
                cn.inputs = std::span<canvas::Pin const>{ &label_pins_[i], 1 };
            }
            else
            {
                cn.shape   = canvas::Shape::LabelOut;
                cn.outputs = std::span<canvas::Pin const>{ &label_pins_[i], 1 };
            }
            mirror_nodes_.push_back(cn);
        }

        ImU32 const idle_link = (to_imu32(theme_.ui.dim) & ~IM_COL32_A_MASK) | IM_COL32(0, 0, 0, 0x90);
        for (auto const& l : graph_.links())
        {
            canvas::PinId const from = ref_to_pin_id(l.from);
            canvas::PinId const to   = ref_to_pin_id(l.to);
            if (from == canvas::invalid_pin_id or to == canvas::invalid_pin_id)
            {
                continue;
            }
            ImU32 color = idle_link;
            if (observed_.count(l.from.node) > 0 and observed_.count(l.to.node) > 0)
            {
                color = to_imu32(wire_colour(graph_, theme_, l, colour_by_, current_stage_));
                piper::Node const* consumer = graph_.find_node(l.to.node);
                piper::Attribute const* attr = nullptr;
                if (consumer != nullptr)
                {
                    attr = consumer->find_attr(l.to.attr);
                }
                if (attr != nullptr and not attr_active_in_stage(*consumer, *attr, current_stage_))
                {
                    color = darken(color, 0.5f);
                }
            }
            canvas::Link link{ canvas::LinkId{ l.id }, from, to, color };
            link.dashed = not previous_tick_stages(graph_, l, current_stage_).empty();
            mirror_links_.push_back(link);
        }
    }
}
