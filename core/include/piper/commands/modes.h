#ifndef PIPER_COMMANDS_MODES_H
#define PIPER_COMMANDS_MODES_H

#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "piper/command.h"
#include "piper/node.h"
#include "piper/profile.h"

namespace piper
{
    // ---- Profile CRUD ----

    class AddProfileCommand : public Command
    {
    public:
        explicit AddProfileCommand(Profile const& profile) : profile_(profile) {}

        void apply(Graph& g)  override;
        void revert(Graph& g) override;

    private:
        Profile profile_;
        bool    added_{false};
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

    // (attribute, its overloads) for each attribute of a node.
    using ModeOverloads = std::vector<std::pair<std::string, std::map<std::string, std::string>>>;

    class AddNodeModeCommand : public Command
    {
    public:
        AddNodeModeCommand(NodeId node_id, std::string const& mode)
            : node_id_(node_id), mode_(mode) {}

        void apply(Graph& g)  override;
        void revert(Graph& g) override;

    private:
        NodeId        node_id_;
        std::string   mode_;
        ModeOverloads overloads_;
        bool          added_{false};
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
        NodeId        node_id_;
        std::string   mode_;
        std::size_t   index_{0};
        ModeOverloads overloads_;
        bool          removed_{false};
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
        ModeOverloads            overloads_;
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
