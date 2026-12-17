#ifndef PIPER_APP_PANELS_PROFILES_PANEL_H
#define PIPER_APP_PANELS_PROFILES_PANEL_H

#include <array>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

#include "piper/command.h"
#include "piper/command_stack.h"
#include "piper/graph.h"
#include "piper/registry.h"

namespace piper::studio
{
    // One card per profile, described relative to the default profile.
    // Edits go through the CommandStack.
    class ProfilesPanel
    {
    public:
        // Returns true when graph profiles or the active profile
        // selection mutated this frame.
        bool draw(piper::Graph&              graph,
                  piper::NodeRegistry const& registry,
                  piper::CommandStack&       stack,
                  std::string&               active_profile);

        // The card under the mouse during the last draw(); empty when none.
        std::string const& hovered_profile() const { return hovered_; }

    private:
        // Nodes listed on every card: those whose mode differs between
        // profiles, those added by hand, or all of them.
        std::vector<NodeId> listed_nodes(piper::Graph const& graph) const;

        std::unique_ptr<Command> draw_card(piper::Graph const&        graph,
                                           piper::NodeRegistry const& registry,
                                           piper::Profile const&      profile,
                                           piper::Profile const&      base,
                                           std::string const&         active_profile,
                                           std::vector<NodeId> const& listed,
                                           std::string&               hovered);

        // Persistent edit buffer for the "Add profile" InputText so
        // the text survives across frames; cleared on Add.
        std::array<char, 64> add_buf_{};
        bool                 show_all_{false};
        std::unordered_map<piper::Graph const*, std::vector<NodeId>> added_;
        std::string          hovered_;
    };
}

#endif
