#ifndef PIPER_COMMANDS_H
#define PIPER_COMMANDS_H

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

#include "piper/annotation.h"
#include "piper/command.h"
#include "piper/graph.h"
#include "piper/label.h"
#include "piper/link.h"
#include "piper/profile.h"
#include "piper/node.h"
#include "piper/node_type.h"
#include "piper/stage.h"

namespace piper
{
    enum class Affects { Execution, Display };   // see Command::affects_execution()
    enum class Merge   { Yes, No };              // see Command::try_merge()

    // Sets one field of what Find(graph, key...) returns, through
    // Set(graph, key..., value).
    template<typename Value, auto Find, auto Field, auto Set, Affects affects, Merge merge, typename... Key>
    class SetFieldCommand : public Command
    {
    public:
        SetFieldCommand(Key const&... key, Value const& value) : key_(key...), new_value_(value) {}

        void apply(Graph& g) override
        {
            if (not old_value_.has_value())
            {
                auto const find = [&g](Key const&... key) { return std::invoke(Find, g, key...); };
                if (auto const* owner = std::apply(find, key_))
                {
                    old_value_ = owner->*Field;
                }
            }
            set(g, new_value_);
        }

        void revert(Graph& g) override
        {
            if (old_value_.has_value())
            {
                set(g, *old_value_);
                old_value_.reset();
            }
        }

        bool affects_execution() const override { return affects == Affects::Execution; }

        bool try_merge(Command const& next) override
        {
            if (merge == Merge::No or next.merge_tag() != merge_tag())
            {
                return false;
            }
            auto const& other = static_cast<SetFieldCommand const&>(next);
            if (other.key_ != key_)
            {
                return false;
            }
            new_value_ = other.new_value_;
            return true;
        }

        void const* merge_tag() const override
        {
            static int const t{};
            return &t;
        }

    private:
        void set(Graph& g, Value const& value)
        {
            std::apply([&](Key const&... key) { std::invoke(Set, g, key..., value); }, key_);
        }

        std::tuple<Key...>   key_;
        Value                new_value_;
        std::optional<Value> old_value_;
    };

    class AddNodeCommand : public Command
    {
    public:
        AddNodeCommand(NodeType const& type,
                       std::string const& name,
                       std::string const& stage,
                       Point pos);

        void apply(Graph& g)  override;
        void revert(Graph& g) override;

        // Valid only after the first apply; returns invalid_node_id otherwise.
        NodeId node_id() const { return snapshot_.id; }

    private:
        NodeType                                         type_;
        Node                                             snapshot_;
        std::vector<std::pair<std::string, std::string>> modes_;
        bool                                             first_apply_{true};
    };

    class DeleteNodeCommand : public Command
    {
    public:
        explicit DeleteNodeCommand(NodeId id) : id_(id) {}

        void apply(Graph& g)  override;
        void revert(Graph& g) override;

    private:
        NodeId                                           id_;
        std::optional<Node>                              snapshot_;
        std::vector<Link>                                incident_links_;
        std::vector<std::pair<std::string, std::string>> modes_;
    };

    using MoveNodeCommand = SetFieldCommand<
        Point, &Graph::find_node, &Node::pos, &Graph::move_node,
        Affects::Display, Merge::Yes, NodeId>;
    using RenameNodeCommand = SetFieldCommand<
        std::string, &Graph::find_node, &Node::name, &Graph::rename_node,
        Affects::Display, Merge::No, NodeId>;
    using SetNodeNoteCommand = SetFieldCommand<
        std::string, &Graph::find_node, &Node::note, &Graph::set_node_note,
        Affects::Display, Merge::No, NodeId>;
    using SetNodeStageCommand = SetFieldCommand<
        std::string, &Graph::find_node, &Node::stage, &Graph::set_node_stage,
        Affects::Execution, Merge::No, NodeId>;

    // Keyed by node, then attribute name.
    using SetAttributeValueCommand = SetFieldCommand<
        std::string, &find_attribute, &Attribute::value, &Graph::set_attr_value,
        Affects::Execution, Merge::Yes, NodeId, std::string>;
    using SetAttributeStagesCommand = SetFieldCommand<
        std::vector<std::string>, &find_attribute, &Attribute::stages, &Graph::set_attr_stages,
        Affects::Execution, Merge::Yes, NodeId, std::string>;
    using SetPinFlipSideCommand = SetFieldCommand<
        bool, &find_attribute, &Attribute::flip_side, &Graph::set_attr_flip_side,
        Affects::Display, Merge::No, NodeId, std::string>;

    class CreateLinkCommand : public Command
    {
    public:
        CreateLinkCommand(PinRef const& from, PinRef const& to, std::string const& data_type);

        void apply(Graph& g)  override;
        void revert(Graph& g) override;

        // Valid only after the first apply; returns invalid_link_id otherwise.
        LinkId link_id() const { return snapshot_.id; }

    private:
        PinRef      from_;
        PinRef      to_;
        std::string data_type_;
        Link        snapshot_;
        bool        first_apply_{true};
    };

    class DeleteLinkCommand : public Command
    {
    public:
        explicit DeleteLinkCommand(LinkId id) : id_(id) {}

        void apply(Graph& g)  override;
        void revert(Graph& g) override;

    private:
        LinkId              id_;
        std::optional<Link> snapshot_;
    };

    class CompositeCommand : public Command
    {
    public:
        explicit CompositeCommand(std::vector<std::unique_ptr<Command>> children)
            : children_(std::move(children)) {}

        void apply(Graph& g)  override;
        void revert(Graph& g) override;
        bool affects_execution() const override;

        std::size_t size() const { return children_.size(); }

    private:
        std::vector<std::unique_ptr<Command>> children_;
    };

    // ---- Stage CRUD ----

    class AddStageCommand : public Command
    {
    public:
        explicit AddStageCommand(Stage const& stage) : stage_(stage) {}

        void apply(Graph& g)  override;
        void revert(Graph& g) override;

    private:
        Stage stage_;
    };

    class RemoveStageCommand : public Command
    {
    public:
        explicit RemoveStageCommand(std::string const& name) : name_(name) {}

        void apply(Graph& g)  override;
        void revert(Graph& g) override;

    private:
        std::string             name_;
        std::optional<Stage>    snapshot_;
        std::size_t             original_index_{0};
    };

    class MoveStageCommand : public Command
    {
    public:
        MoveStageCommand(std::string const& name, std::string const& target)
            : name_(name), target_(target) {}

        void apply(Graph& g)  override;
        void revert(Graph& g) override;

    private:
        std::string                name_;
        std::string                target_;
        std::vector<std::string>   before_order_;
        bool                       captured_{false};
    };

    using SetStageColorCommand = SetFieldCommand<
        rgba, &find_stage, &Stage::color, &Graph::set_stage_color,
        Affects::Display, Merge::No, std::string>;

    // ---- Annotation CRUD ----

    class AddAnnotationCommand : public Command
    {
    public:
        explicit AddAnnotationCommand(Annotation const& a) : snapshot_(a) {}

        void apply(Graph& g)  override;
        void revert(Graph& g) override;
        bool affects_execution() const override { return false; }

        AnnotationId annotation_id() const { return snapshot_.id; }

    private:
        Annotation snapshot_;
        bool       first_apply_{true};
    };

    class DeleteAnnotationCommand : public Command
    {
    public:
        explicit DeleteAnnotationCommand(AnnotationId id) : id_(id) {}

        void apply(Graph& g)  override;
        void revert(Graph& g) override;
        bool affects_execution() const override { return false; }

    private:
        AnnotationId             id_;
        std::optional<Annotation> snapshot_;
        std::size_t              original_index_{0};
    };

    using SetAnnotationTextCommand = SetFieldCommand<
        std::string, &Graph::find_annotation, &Annotation::text, &Graph::set_annotation_text,
        Affects::Display, Merge::No, AnnotationId>;
    using SetAnnotationPosCommand = SetFieldCommand<
        Point, &Graph::find_annotation, &Annotation::pos, &Graph::set_annotation_pos,
        Affects::Display, Merge::Yes, AnnotationId>;
    using SetAnnotationSizeCommand = SetFieldCommand<
        Point, &Graph::find_annotation, &Annotation::size, &Graph::set_annotation_size,
        Affects::Display, Merge::Yes, AnnotationId>;
    using SetAnnotationColorCommand = SetFieldCommand<
        rgba, &Graph::find_annotation, &Annotation::color, &Graph::set_annotation_color,
        Affects::Display, Merge::Yes, AnnotationId>;

    // ---- Label CRUD ----

    class AddLabelCommand : public Command
    {
    public:
        AddLabelCommand(LabelKind kind, std::string const& name, Point pos)
            : kind_(kind), name_(name), pos_(pos) {}

        void apply(Graph& g)  override;
        void revert(Graph& g) override;

        LabelId label_id() const { return snapshot_.id; }

    private:
        LabelKind   kind_;
        std::string name_;
        Point       pos_;
        Label       snapshot_;
        bool        first_apply_{true};
    };

    class DeleteLabelCommand : public Command
    {
    public:
        explicit DeleteLabelCommand(LabelId id) : id_(id) {}

        void apply(Graph& g)  override;
        void revert(Graph& g) override;

    private:
        LabelId               id_;
        std::optional<Label>  snapshot_;
        std::size_t           original_index_{0};
        std::vector<Link>     incident_links_;
    };

    class SetLabelNameCommand : public Command
    {
    public:
        SetLabelNameCommand(LabelId id, std::string const& name)
            : id_(id), new_name_(name) {}

        void apply(Graph& g)  override;
        void revert(Graph& g) override;

    private:
        LabelId                    id_;
        std::string                new_name_;
        std::optional<std::string> old_name_;
        // Capture the renamed label's pre-rename color so revert can
        // undo any cluster-color inheritance applied by apply().
        std::optional<rgba>        old_color_;
    };

    using MoveLabelCommand = SetFieldCommand<
        Point, &Graph::find_label, &Label::pos, &Graph::set_label_pos,
        Affects::Display, Merge::No, LabelId>;

    // Applies new_color to the entire same-name cluster containing
    // `id` so a Source and its Sinks always share the cluster color.
    // Empty-named labels are treated as a singleton (no fan-out).
    class SetLabelColorCommand : public Command
    {
    public:
        SetLabelColorCommand(LabelId id, rgba color) : id_(id), new_color_(color) {}

        void apply(Graph& g)         override;
        void revert(Graph& g)        override;
        bool affects_execution() const override { return false; }
        bool try_merge(Command const& next) override;
        void const* merge_tag() const override;

    private:
        LabelId                                       id_;
        rgba                                          new_color_;
        std::optional<std::vector<std::pair<LabelId, rgba>>> old_colors_;
    };

    // ---- Profile CRUD ----

    class AddProfileCommand : public Command
    {
    public:
        explicit AddProfileCommand(Profile const& profile) : profile_(profile) {}

        void apply(Graph& g)  override;
        void revert(Graph& g) override;

    private:
        Profile profile_;
    };

    // No-op on the default profile.
    class RemoveProfileCommand : public Command
    {
    public:
        explicit RemoveProfileCommand(std::string const& name) : name_(name) {}

        void apply(Graph& g)  override;
        void revert(Graph& g) override;

    private:
        std::string            name_;
        std::optional<Profile> snapshot_;
        std::size_t            original_index_{0};
    };

    // No-op if name is not a profile.
    class SetDefaultProfileCommand : public Command
    {
    public:
        explicit SetDefaultProfileCommand(std::string const& name) : new_name_(name) {}

        void apply(Graph& g)  override;
        void revert(Graph& g) override;

    private:
        std::string new_name_;
        std::string old_name_;
        bool        captured_{false};
    };

    // Empty new_mode erases the entry. Captures the previous value
    // on first apply so undo restores an unset entry as well.
    class SetNodeModeCommand : public Command
    {
    public:
        SetNodeModeCommand(std::string const& profile,
                           NodeId             node_id,
                           std::string const& new_mode)
            : profile_(profile), node_id_(node_id), new_mode_(new_mode) {}

        void apply(Graph& g)  override;
        void revert(Graph& g) override;

    private:
        std::string                profile_;
        NodeId                     node_id_;
        std::string                new_mode_;
        std::optional<std::string> old_mode_;   // nullopt if was unset
        bool                       captured_{false};
    };

    // ---- Node modes and member overloads ----

    class AddNodeModeCommand : public Command
    {
    public:
        AddNodeModeCommand(NodeId node_id, std::string const& mode)
            : node_id_(node_id), mode_(mode) {}

        void apply(Graph& g)  override;
        void revert(Graph& g) override;

    private:
        NodeId      node_id_;
        std::string mode_;
        bool        added_{false};
    };

    class SetNodeModesCommand : public Command
    {
    public:
        SetNodeModesCommand(NodeId node_id, std::vector<std::string> modes)
            : node_id_(node_id), new_modes_(std::move(modes)) {}

        void apply(Graph& g)  override;
        void revert(Graph& g) override;

    private:
        NodeId                   node_id_;
        std::vector<std::string> new_modes_;
        std::vector<std::string> old_modes_;
    };

    // Undo restores the mode at its position, with its member overloads.
    class RemoveNodeModeCommand : public Command
    {
    public:
        RemoveNodeModeCommand(NodeId node_id, std::string const& mode)
            : node_id_(node_id), mode_(mode) {}

        void apply(Graph& g)  override;
        void revert(Graph& g) override;

    private:
        NodeId                                           node_id_;
        std::string                                      mode_;
        std::size_t                                      index_{0};
        std::vector<std::pair<std::string, std::string>> overloads_;   // (member, value)
        bool                                             removed_{false};
    };

    // Undo leaves profile entries that already named `to` untouched.
    class RenameNodeModeCommand : public Command
    {
    public:
        RenameNodeModeCommand(NodeId node_id, std::string const& from, std::string const& to)
            : node_id_(node_id), from_(from), to_(to) {}

        void apply(Graph& g)  override;
        void revert(Graph& g) override;

    private:
        NodeId                   node_id_;
        std::string              from_;
        std::string              to_;
        std::vector<std::string> profiles_already_to_;
        bool                     renamed_{false};
    };

    // nullopt clears the overload.
    class SetModeOverloadCommand : public Command
    {
    public:
        SetModeOverloadCommand(NodeId                     node_id,
                               std::string const&         attr,
                               std::string const&         mode,
                               std::optional<std::string> value)
            : node_id_(node_id), attr_(attr), mode_(mode), new_value_(std::move(value)) {}

        void apply(Graph& g)  override;
        void revert(Graph& g) override;

    private:
        NodeId                     node_id_;
        std::string                attr_;
        std::string                mode_;
        std::optional<std::string> new_value_;
        std::optional<std::string> old_value_;
        bool                       captured_{false};
    };
}

#endif
