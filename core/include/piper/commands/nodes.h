#ifndef PIPER_COMMANDS_NODES_H
#define PIPER_COMMANDS_NODES_H

#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "piper/command.h"
#include "piper/commands/set_field.h"
#include "piper/link.h"
#include "piper/node.h"
#include "piper/node_type.h"

namespace piper
{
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
        Affects::Display, Merge::Yes, NodeId>;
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
}

#endif
