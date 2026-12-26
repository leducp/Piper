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
    // Edits that fail change nothing and say why with a GraphError.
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
        // restore an exact id).
        std::error_code insert_node(Node const& node);

        std::error_code remove_node(NodeId id);

        // Both ends must exist. Type compatibility is the caller's
        // responsibility.
        result<LinkId> add_link(PinRef const& from, PinRef const& to, std::string const& data_type);

        // Re-insert a fully-formed Link.
        std::error_code insert_link(Link const& link);

        std::error_code remove_link(LinkId id);

        std::error_code set_attr_value(NodeId id,
                                       std::string_view attr_name,
                                       std::string const& value);
        std::error_code set_attr_stages(NodeId id,
                                        std::string_view attr_name,
                                        std::vector<std::string> const& stages);
        std::error_code set_attr_flip_side(NodeId id,
                                           std::string_view attr_name,
                                           bool flip);

        std::error_code move_node(NodeId id, Point pos);
        std::error_code set_node_stage(NodeId id, std::string const& stage);
        std::error_code rename_node(NodeId id, std::string const& new_name);
        std::error_code set_node_note(NodeId id, std::string const& note);

        // A duplicate name keeps the existing entry.
        std::error_code add_stage(Stage const& stage);
        // Does NOT cascade to nodes.
        std::error_code remove_stage(std::string_view name);

        std::error_code set_stage_color(std::string_view name, rgba color);

        // Drops `name` at the slot currently occupied by `target`
        // (drag-drop semantics): if `name` was above `target`, it
        // lands just after `target`'s old position; if `name` was
        // below, it lands just before. Empty / unknown `target`
        // appends `name` to the end.
        std::error_code move_stage_to(std::string_view name, std::string_view target);

        // Re-insert a stage at a specific index. Used by undo to
        // restore a removed stage at its original position. Index is
        // clamped into range.
        std::error_code insert_stage_at(Stage const& stage, std::size_t index);

        // Reorder stages in place to match `order` (names only).
        // Names not present in the current stage list are skipped;
        // current stages whose name is not in `order` are appended
        // to the end in their existing relative order. Used by undo
        // for reorder commands.
        void set_stages_order(std::vector<std::string> const& order);

        // Re-insert a profile at a specific index. Used by undo to
        // restore a removed profile at its original position.
        std::error_code insert_profile_at(Profile const& profile, std::size_t index);

        // A duplicate name keeps the existing entry.
        std::error_code add_profile(Profile const& profile);
        std::error_code remove_profile(std::string_view name);

        // Loader entry point. Empty `profiles` keeps a single empty "default"
        // profile; an unknown `default_name` selects the first profile.
        void replace_profiles(std::vector<Profile> profiles, std::string_view default_name);

        // In-place edit of a single (profile, node) -> mode cell.
        // Empty mode erases the entry. Preserves profile order in
        // the graph (unlike remove + add which would reorder).
        std::error_code set_node_mode(std::string_view   profile,
                                      NodeId             node_id,
                                      std::string const& mode);

        // (profile name, mode) for every profile that has an entry for node_id.
        std::vector<std::pair<std::string, std::string>> node_modes(NodeId node_id) const;

        // Node mode list. The last mode cannot be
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
        std::error_code insert_annotation(Annotation const& a);
        std::error_code insert_annotation_at(Annotation const& a, std::size_t index);
        std::error_code remove_annotation(AnnotationId id);
        std::error_code set_annotation_pos(AnnotationId id, Point pos);
        std::error_code set_annotation_size(AnnotationId id, Point size);
        std::error_code set_annotation_text(AnnotationId id, std::string const& text);
        std::error_code set_annotation_color(AnnotationId id, rgba color);
        Annotation const* find_annotation(AnnotationId id) const;
        Annotation*       find_annotation_mut(AnnotationId id);

        // Net labels: wiring affordance, not a computation. `add_label`
        // generates a fresh id from the same counter as nodes so PinRef
        // can address labels with no schema change.
        LabelId      add_label(LabelKind kind, std::string const& name, Point pos);
        std::error_code insert_label(Label const& l);
        std::error_code insert_label_at(Label const& l, std::size_t index);
        std::error_code remove_label(LabelId id);
        std::error_code set_label_name(LabelId id, std::string const& name);
        std::error_code set_label_pos(LabelId id, Point pos);
        std::error_code set_label_color(LabelId id, rgba color);
        Label const* find_label(LabelId id) const;
        Label*       find_label_mut(LabelId id);

        // Enforces "color follows name" across all same-name label
        // clusters: each cluster adopts the color of its first label
        // in labels(). Empty-named labels are treated as singletons. Returns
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

        // UnknownNode or UnknownAttribute when a link cannot end on `ref`: an
        // attribute of a node, or label_pin_name of a label.
        std::error_code check_pin(PinRef const& ref) const;

    private:
        // The attribute, to edit in place.
        result<Attribute*> attribute(NodeId id, std::string_view name);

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

    // 0 means "none", and the largest value would wrap the counter of new ids to it.
    bool is_valid_id(uint64_t id);

    // nullptr when no stage has this name.
    Stage const* find_stage(Graph const& graph, std::string_view name);

    // nullptr when there is no such node or attribute.
    Attribute const* find_attribute(Graph const& graph, NodeId node, std::string_view name);

    // True when the node's home stage or one of its pin stages is declared on
    // the graph; the engine never runs any other node.
    bool is_scheduled(Graph const& graph, Node const& node);
}

#endif
