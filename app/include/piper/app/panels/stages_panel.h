#ifndef PIPER_APP_PANELS_STAGES_PANEL_H
#define PIPER_APP_PANELS_STAGES_PANEL_H

#include <array>
#include <string>

#include "piper/app/held_edit.h"
#include "piper/command_stack.h"
#include "piper/graph.h"

namespace piper::studio
{
    // Stage CRUD. Stage mutations flow through the host's CommandStack
    // so they undo with the rest.
    class StagesPanel
    {
    public:
        // Returns true when the graph's stage list mutated this frame
        // (host should rebuild the canvas adapter to reflect dim
        // updates that depend on stage membership).
        bool draw(piper::Graph&        graph,
                  piper::CommandStack& stack,
                  HeldEdit&            held);

    private:
        std::array<char, 64> add_buf_{};
    };
}

#endif
