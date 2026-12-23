#ifndef PIPER_APP_LOAD_DIAGNOSTICS_H
#define PIPER_APP_LOAD_DIAGNOSTICS_H

#include <vector>

#include "piper/diagnostic.h"
#include "piper/graph.h"
#include "piper/registry.h"

namespace piper::studio
{
    // True when the diagnostic is a property of the loaded graph that edits
    // can change; false when it records what the loader dropped or repaired.
    bool describes_graph(Diagnostic::Kind kind);

    // The graph-describing diagnostics of `loaded` that still hold for `graph`.
    std::vector<Diagnostic> still_applying(std::vector<Diagnostic> const& loaded,
                                           Graph const&                   graph,
                                           NodeRegistry const&            registry);
}

#endif
