#ifndef PIPER_APP_PROBES_H
#define PIPER_APP_PROBES_H

#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "piper/app/scope_capture.h"
#include "piper/engine/engine.h"
#include "piper/errors.h"
#include "piper/graph.h"
#include "piper/link.h"

namespace piper::studio
{
    // An output pin the scope reads; studio state, never part of the graph.
    struct Probe
    {
        NodeId      node{invalid_node_id};
        std::string pin;

        bool operator==(Probe const&) const = default;
    };

    struct ProbeTarget
    {
        std::optional<Probe> probe;
        // Why it cannot be probed; empty when it can.
        std::string          blocker;
    };

    // The output a link starting at `from` carries, through net labels under the engine's rules.
    ProbeTarget probe_at(Graph const& graph, PinRef const& from);

    // Why the pin cannot be probed; empty when it can.
    std::string probe_blocker(Graph const& graph, Probe const& probe);

    // "node.pin"; empty when the node is gone.
    std::string probe_name(Graph const& graph, Probe const& probe);

    // Identifies the probe's scope channel; stays the same when its node is renamed.
    std::string probe_channel_id(Probe const& probe);

    // "node_id:pin", stable across saves of the pipeline file.
    std::string probe_text(Probe const& probe);
    result<Probe> probe_from_text(std::string_view text);

    // Reads the output by the pin's data type; valid until the engine is
    // rebuilt. The error says why there is nothing to read.
    result<std::function<double()>, std::string> probe_reader(engine::Engine const& engine, Graph const& graph,
                                                              Probe const& probe);

    // Probes of one document in the order they were added, each under the name it was last seen with.
    class Probes
    {
    public:
        struct Entry
        {
            Probe       probe;
            std::string name;
            // Its pin is missing: kept, unread, until an undo restores it.
            bool        dormant{false};
        };

        // std::errc::file_exists when already probed, invalid_argument when not probeable.
        std::error_code add(Graph const& graph, Probe probe);
        std::error_code remove(Probe const& probe);
        Entry const* find(Probe const& probe) const;
        Entry const* find_channel(std::string_view id) const;
        std::vector<Entry> const& entries() const { return entries_; }

        // Follows node renames; returns the probes that just became dormant or came back.
        std::vector<Entry> refresh(Graph const& graph);
        void prune_dormant();

    private:
        std::vector<Entry> entries_;
    };

    // Adds the probe's channel to a capture of this engine; returns why it reads nothing, if so.
    std::string attach_probe(scope::Capture& capture, scope::Readers& readers, engine::Engine const& engine,
                             Graph const& graph, Probes::Entry const& entry);
}

#endif
