#ifndef PIPER_OBSERVED_H
#define PIPER_OBSERVED_H

#include <string_view>
#include <unordered_set>
#include <vector>

#include "piper/graph.h"
#include "piper/node.h"
#include "piper/profile.h"
#include "piper/registry.h"

namespace piper
{
    // nullptr when no profile has this name.
    Profile const* find_profile(Graph const& graph, std::string_view name);

    // True when `profile` sets the node to "disable"; false for a null profile.
    bool is_disabled(Profile const* profile, NodeId node);

    // Nodes and labels whose output reaches something observed (a named
    // external output or a probe node) in `profile`. Disabled nodes and nodes
    // with no declared home or pin stage never run: they are neither observed
    // nor walked through. Selection inside a node is ignored. `read` adds
    // nodes read from outside the graph.
    std::unordered_set<NodeId> observed_nodes(Graph const& graph, NodeRegistry const& reg,
                                              Profile const* profile,
                                              std::vector<NodeId> const& read = {});
}

#endif
