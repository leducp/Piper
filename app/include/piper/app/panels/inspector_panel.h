#ifndef PIPER_APP_PANELS_INSPECTOR_PANEL_H
#define PIPER_APP_PANELS_INSPECTOR_PANEL_H

#include <string>

#include "piper/app/held_edit.h"
#include "piper/command_stack.h"
#include "piper/graph.h"
#include "piper/node.h"
#include "piper/profile.h"
#include "piper/registry.h"

namespace piper::studio
{
    class InspectorPanel
    {
    public:
        // Returns true if the graph was mutated this frame.
        bool draw(piper::Graph&              graph,
                  piper::NodeRegistry const& registry,
                  piper::CommandStack&       stack,
                  HeldEdit&                  held,
                  NodeId                     selected,
                  std::string const&         active_profile);

    private:
        // The node's mode list; the type's modes cannot be renamed or removed.
        bool draw_modes(piper::Graph&          graph,
                        piper::CommandStack&   stack,
                        piper::Node const&     node,
                        piper::NodeType const* type);

        // Mode picker for the active profile, then members x modes values.
        bool draw_profile_mode(piper::Graph&              graph,
                               piper::NodeRegistry const& registry,
                               piper::CommandStack&       stack,
                               piper::Node const&         node,
                               piper::Profile const&      profile);

        // Default value; per-mode values live in the profile mode table.
        bool draw_member(piper::Graph&           graph,
                         piper::CommandStack&    stack,
                         piper::Node const&      node,
                         piper::Attribute const& attr);

        std::string new_mode_;
    };
}

#endif
