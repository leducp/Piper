#ifndef PIPER_APP_PANELS_MODE_PICKER_H
#define PIPER_APP_PANELS_MODE_PICKER_H

#include <optional>
#include <string>

#include "piper/node.h"
#include "piper/registry.h"

namespace piper::studio
{
    // "disable (not run)" for disable, "(unset)" for an empty mode.
    std::string mode_label(std::string const& mode);

    // Draws the modes `node` accepts as items of an open combo or menu.
    // Returns the picked mode.
    std::optional<std::string> draw_mode_items(piper::Node const&         node,
                                               piper::NodeRegistry const& registry,
                                               std::string const&         current_mode);

    // Coloured when the mode is disable, unset or not declared by the node.
    std::optional<std::string> mode_combo(char const*                label,
                                          piper::Node const&         node,
                                          piper::NodeRegistry const& registry,
                                          std::string const&         current_mode);
}

#endif
