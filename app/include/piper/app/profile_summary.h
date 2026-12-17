#ifndef PIPER_APP_PROFILE_SUMMARY_H
#define PIPER_APP_PROFILE_SUMMARY_H

#include <string>
#include <vector>

#include "piper/attribute.h"
#include "piper/graph.h"
#include "piper/node.h"
#include "piper/profile.h"
#include "piper/registry.h"

namespace piper::studio
{
    // Empty when the profile has no mode for the node.
    std::string mode_in(Profile const& profile, NodeId node);

    // The member's overload for `mode`, else its default.
    std::string member_in(Attribute const& member, std::string const& mode);

    // True when a profile can pick something other than "enable" or "disable".
    bool has_mode_choice(Node const& node, NodeRegistry const& reg);

    // "tight (value = 2)": the mode, then each member that has a value per mode;
    // "(unset)" for an empty mode.
    std::string describe_mode(Node const& node, std::string const& mode);

    // Nodes `profile` runs differently from `base`. For the base itself:
    // the nodes with a mode choice, and the disabled ones.
    std::vector<NodeId> profile_changes(Graph const& graph, NodeRegistry const& reg,
                                        Profile const& profile, Profile const& base);

    // "loose — kp: loose (value = 0.5); ki: loose" relative to `base`.
    std::string profile_summary(Graph const& graph, NodeRegistry const& reg,
                                Profile const& profile, Profile const& base);

    std::vector<std::string> disabled_names(Graph const& graph, Profile const& profile);

    // Nodes whose mode is not the same in every profile.
    std::vector<NodeId> nodes_differing(Graph const& graph);

    // "<name> copy", then "<name> copy 2", ... until unused.
    std::string duplicate_name(Graph const& graph, std::string const& name);
}

#endif
