#ifndef PIPER_APP_CANVAS_ADAPTER_H
#define PIPER_APP_CANVAS_ADAPTER_H

#include <stdint.h>
#include <span>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "piper/app/rate_view.h"
#include "piper/canvas/graph.h"
#include "piper/canvas/ids.h"
#include "piper/graph.h"
#include "piper/link.h"
#include "piper/registry.h"
#include "piper/theme.h"

namespace piper::studio
{
    // A pin run on other stages than its node.
    struct StagedPin
    {
        canvas::PinId      pin;
        bool               on_left{true};
        std::vector<ImU32> colours;     // one per stage
        std::string        tip;
    };

    // Bridges a piper::Graph + NodeRegistry into a canvas::Graph the
    // editor can render. View-only: rebuild() is called explicitly
    // after host mutations.
    class PiperCanvasGraph : public canvas::Graph
    {
    public:
        PiperCanvasGraph(piper::Graph const&        graph,
                         piper::NodeRegistry const& registry,
                         piper::Theme const&        theme);

        void rebuild();

        // Setting a non-empty stage triggers per-pin dimming on the
        // next rebuild: pins whose attribute is not active in the
        // given stage drop to theme.pin_alpha_inactive, and links
        // inherit the minimum alpha of their two endpoints.
        void set_current_stage(std::string const& stage_name);
        std::string const& current_stage() const { return current_stage_; }

        // Active profile drives per-node body overlay. Empty =
        // no overlay (default visual). Built-in modes: "enable"
        // (default), "disable" (body_alpha drops). Custom modes
        // resolve to body_color via color_for_mode().
        void set_active_profile(std::string const& name);
        std::string const& active_profile() const { return active_profile_; }

        // In the active profile, as of the last rebuild(): nodes and labels
        // feeding something observed, disabled nodes, and nodes with no
        // declared stage. Others are idle.
        // Nodes the studio reads itself count as observed from the next rebuild().
        void set_probed_nodes(std::vector<NodeId> nodes) { probed_ = std::move(nodes); }
        bool observed(NodeId id) const { return observed_.count(id) > 0; }
        bool disabled(NodeId id) const { return disabled_.count(id) > 0; }
        bool unscheduled(NodeId id) const { return unscheduled_.count(id) > 0; }

        // By rate (default): pins, wires and node headers take their stage
        // colour; by type: pins and wires take their data-type colour.
        // Takes effect on the next rebuild().
        void     set_colour_by(ColourBy colour_by) { colour_by_ = colour_by; }
        ColourBy colour_by() const                 { return colour_by_; }

        // Height of one external-output value row in the node body, in
        // canvas units. The app derives it from the current font so the
        // reserved space matches the text drawn there. Takes effect on
        // the next rebuild().
        void  set_probe_row_height(float h) { probe_row_height_ = h; }
        float probe_row_height() const { return probe_row_height_; }

        std::span<canvas::Node const> nodes() const override { return mirror_nodes_; }
        std::span<canvas::Link const> links() const override { return mirror_links_; }
        std::vector<StagedPin> const& staged_pins() const    { return staged_pins_; }

        canvas::Connect can_connect(canvas::Pin const& a,
                                    canvas::Pin const& b) const override;

        // Maps between framework pin ids and domain (node, attr) refs.
        // Returns invalid_pin_id / an empty PinRef for unknowns.
        canvas::PinId  ref_to_pin_id(PinRef const& ref) const;
        PinRef         pin_id_to_ref(canvas::PinId id) const;

    private:
        struct PinKey
        {
            NodeId      node;
            std::string attr;

            bool operator==(PinKey const& other) const
            {
                return node == other.node and attr == other.attr;
            }
        };

        struct PinKeyHash
        {
            std::size_t operator()(PinKey const& k) const noexcept
            {
                std::size_t const h1 = std::hash<uint64_t>{}(k.node);
                std::size_t const h2 = std::hash<std::string>{}(k.attr);
                return h1 ^ (h2 + 0x9e3779b97f4a7c15ULL + (h1 << 6) + (h1 >> 2));
            }
        };

        piper::Graph const&        graph_;
        piper::NodeRegistry const& registry_;
        piper::Theme const&        theme_;

        std::vector<canvas::Node>             mirror_nodes_;
        std::vector<canvas::Link>             mirror_links_;
        std::vector<std::vector<canvas::Pin>> inputs_;
        std::vector<std::vector<canvas::Pin>> outputs_;
        std::vector<std::vector<ImU32>>       header_bands_;
        std::vector<canvas::Pin>              label_pins_;
        std::vector<StagedPin>                staged_pins_;

        std::unordered_map<PinKey, canvas::PinId, PinKeyHash> forward_;
        std::unordered_map<uint64_t, PinRef>                  reverse_;
        uint64_t                                              next_pin_id_{1};
        std::string                                           current_stage_;
        std::string                                           active_profile_;
        std::vector<NodeId>                                   probed_;
        std::unordered_set<NodeId>                            observed_;
        std::unordered_set<NodeId>                            disabled_;
        std::unordered_set<NodeId>                            unscheduled_;
        ColourBy                                              colour_by_{ColourBy::rate};
        float                                                 probe_row_height_{16.0f};
    };
}

#endif
