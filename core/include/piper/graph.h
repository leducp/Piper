#ifndef PIPER_GRAPH_H
#define PIPER_GRAPH_H

#include <stdint.h>
#include <map>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

#include "piper/annotation.h"
#include "piper/errors.h"
#include "piper/label.h"
#include "piper/link.h"
#include "piper/profile.h"
#include "piper/node.h"
#include "piper/node_type.h"
#include "piper/stage.h"

namespace piper
{
    // remove_node cascades to incident links and profile entries.
    // remove_stage does NOT cascade -- references in Node::stage and
    // Attribute::stages survive verbatim and are surfaced as
    // UnknownStageReference diagnostics at load time.
    class Graph
    {
    public:
        // Synthesizes Attributes from type.attributes (value defaulted from
        // spec, stages left empty so they inherit Node::stage) and gives the
        // node its first mode in every profile.
        NodeId add_node(NodeType const& type,
                        std::string const& name,
                        std::string const& stage,
                        Point pos);

        // Re-insert a fully-formed Node (used by deserialize and undo to
        // restore an exact id). Returns false if the id already exists.
        bool insert_node(Node const& node);

        // No-op if id is unknown.
        void remove_node(NodeId id);

        // Returns invalid_link_id if either endpoint cannot be resolved.
        // Type compatibility is the caller's responsibility.
        LinkId add_link(PinRef const& from, PinRef const& to, std::string const& data_type);

        // Re-insert a fully-formed Link. Returns false if the id already
        // exists or either endpoint cannot be resolved on the graph.
        bool insert_link(Link const& link);

        void remove_link(LinkId id);

        // Per-attribute mutators. Return false if the node or named
        // attribute does not exist.
        bool set_attr_value(NodeId id,
                            std::string_view attr_name,
                            std::string const& value);
        bool set_attr_stages(NodeId id,
                             std::string_view attr_name,
                             std::vector<std::string> const& stages);
        bool set_attr_flip_side(NodeId id,
                                std::string_view attr_name,
                                bool flip);

        // Per-node mutators. Return false if the node does not exist.
        bool move_node(NodeId id, Point pos);
        bool set_node_stage(NodeId id, std::string const& stage);
        bool rename_node(NodeId id, std::string const& new_name);
        bool set_node_note(NodeId id, std::string const& note);

        // Returns false on duplicate name; existing entry kept.
        bool add_stage(Stage const& stage);
        // No-op if name is unknown. Does NOT cascade to nodes.
        void remove_stage(std::string_view name);

        bool set_stage_color(std::string_view name, rgba color);

        // Adjacent-swap reorder helpers. Return false when name is
        // unknown OR the stage is already at the relevant boundary.
        bool move_stage_up(std::string_view name);
        bool move_stage_down(std::string_view name);

        // Drops `name` at the slot currently occupied by `target`
        // (drag-drop semantics): if `name` was above `target`, it
        // lands just after `target`'s old position; if `name` was
        // below, it lands just before. Empty / unknown `target`
        // appends `name` to the end. Returns false if `name` is
        // unknown or `name == target`.
        bool move_stage_to(std::string_view name, std::string_view target);

        // Re-insert a stage at a specific index. Used by undo to
        // restore a removed stage at its original position. Returns
        // false on duplicate name. Index is clamped into range.
        bool insert_stage_at(Stage const& stage, std::size_t index);

        // Reorder stages in place to match `order` (names only).
        // Names not present in the current stage list are skipped;
        // current stages whose name is not in `order` are appended
        // to the end in their existing relative order. Used by undo
        // for reorder commands.
        void set_stages_order(std::vector<std::string> const& order);

        // Re-insert a profile at a specific index. Used by undo to
        // restore a removed profile at its original position.
        // Returns false on duplicate name.
        bool insert_profile_at(Profile const& profile, std::size_t index);

        // Returns false on duplicate name; existing entry kept.
        bool add_profile(Profile const& profile);
        std::error_code remove_profile(std::string_view name);

        // Loader entry point. Empty `profiles` keeps a single empty "default"
        // profile; an unknown `default_name` selects the first profile.
        void replace_profiles(std::vector<Profile> profiles, std::string_view default_name);

        // In-place edit of a single (profile, node) -> mode cell.
        // Empty mode erases the entry. Preserves profile order in
        // the graph (unlike remove + add which would reorder).
        // Returns false if the profile is unknown.
        bool set_node_mode(std::string_view   profile,
                           NodeId             node_id,
                           std::string const& mode);

        // (profile name, mode) for every profile that has an entry for node_id.
        std::vector<std::pair<std::string, std::string>> node_modes(NodeId node_id) const;

        // Node mode list (errors: GraphError). The last mode cannot be
        // removed. Removing a mode drops its member overloads; renaming one
        // renames its overloads and the profile entries that use it.
        std::error_code add_node_mode(NodeId id, std::string const& mode, std::size_t index);
        // Replaces the whole list; overloads and profile entries are kept.
        std::error_code set_node_modes(NodeId id, std::vector<std::string> const& modes);
        std::error_code remove_node_mode(NodeId id, std::string_view mode);
        std::error_code rename_node_mode(NodeId id, std::string_view from, std::string const& to);

        // Member value used in `mode` instead of the default.
        std::error_code set_mode_overload(NodeId id, std::string_view attr, std::string const& mode,
                                          std::string const& value);
        std::error_code clear_mode_overload(NodeId id, std::string_view attr, std::string_view mode);

        AnnotationId add_annotation(Annotation const& a);
        bool         insert_annotation(Annotation const& a);
        bool         insert_annotation_at(Annotation const& a, std::size_t index);
        void         remove_annotation(AnnotationId id);
        bool         set_annotation_pos(AnnotationId id, Point pos);
        bool         set_annotation_size(AnnotationId id, Point size);
        bool         set_annotation_text(AnnotationId id, std::string const& text);
        bool         set_annotation_color(AnnotationId id, rgba color);
        Annotation const* find_annotation(AnnotationId id) const;
        Annotation*       find_annotation_mut(AnnotationId id);

        // Net labels: wiring affordance, not a computation. `add_label`
        // generates a fresh id from the same counter as nodes so PinRef
        // can address labels with no schema change.
        LabelId      add_label(LabelKind kind, std::string const& name, Point pos);
        bool         insert_label(Label const& l);
        bool         insert_label_at(Label const& l, std::size_t index);
        void         remove_label(LabelId id);
        bool         set_label_name(LabelId id, std::string const& name);
        bool         set_label_pos(LabelId id, Point pos);
        bool         set_label_color(LabelId id, rgba color);
        Label const* find_label(LabelId id) const;
        Label*       find_label_mut(LabelId id);

        // Enforces "color follows name" across all same-name label
        // clusters: each cluster adopts the color of its first label
        // by id. Empty-named labels are treated as singletons. Returns
        // the number of labels whose color changed.
        std::size_t  repair_label_clusters();

        std::vector<Node>        const& nodes()         const { return nodes_;  }
        std::vector<Link>        const& links()         const { return links_;  }
        std::vector<Stage>       const& stages()        const { return stages_; }
        std::vector<Profile>     const& profiles()      const { return profiles_; }
        std::vector<Annotation>  const& annotations()   const { return annotations_; }
        std::vector<Label>       const& labels()        const { return labels_; }

        // A graph always has at least one profile, and the default profile
        // is one of them. A new graph has one empty profile, "default".
        std::string const& default_profile_name() const { return default_profile_name_; }
        std::error_code set_default_profile_name(std::string_view name);

        // Free-form key/value metadata. Sorted by key on emit so file
        // diffs stay stable. V2 does not interpret any key -- the
        // editor and external tools own the schema.
        std::map<std::string, std::string> const& meta() const { return meta_; }
        std::map<std::string, std::string>&       meta()       { return meta_; }

        Node const* find_node(NodeId id) const;
        Link const* find_link(LinkId id) const;

        // Returns nullptr if not found.
        Node* find_node_mut(NodeId id);

        // Forces the next-id counters past the given values. Used by
        // deserialize after loading a graph with sparse / non-monotonic ids.
        void reserve_ids_above(NodeId max_node_id, LinkId max_link_id);
        void reserve_annotation_id_above(AnnotationId id);

    private:
        bool resolve_pin(PinRef const& ref) const;

        std::vector<Node>                  nodes_;
        std::vector<Link>                  links_;
        std::vector<Stage>                 stages_;
        std::vector<Profile>               profiles_{ Profile{ "default", {} } };
        std::vector<Annotation>            annotations_;
        std::vector<Label>                 labels_;
        std::string                        default_profile_name_{ "default" };
        std::map<std::string, std::string> meta_;

        // 0 reserved as invalid_*_id.
        NodeId       next_node_id_{1};
        LinkId       next_link_id_{1};
        AnnotationId next_annotation_id_{1};
    };

    // nullptr when no stage has this name.
    Stage const* find_stage(Graph const& graph, std::string_view name);

    // True when the node's home stage or one of its pin stages is declared on
    // the graph; the engine never runs any other node.
    bool is_scheduled(Graph const& graph, Node const& node);
}

#endif
