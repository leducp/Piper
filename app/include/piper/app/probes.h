#ifndef PIPER_APP_PROBES_H
#define PIPER_APP_PROBES_H

#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "piper/engine/engine.h"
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

    // The output a link starting at `from` carries, through net labels; nullopt when there is none.
    std::optional<Probe> probe_at(Graph const& graph, PinRef const& from);

    // Why the pin cannot be probed; empty when it can.
    std::string probe_blocker(Graph const& graph, Probe const& probe);

    // "node.pin"; empty when the node is gone.
    std::string probe_name(Graph const& graph, Probe const& probe);

    struct ProbeReader
    {
        std::function<double()> read;
        // Why `read` is empty.
        std::string             error;
    };

    // "node_id:pin", stable across saves of the pipeline file.
    std::string probe_text(Probe const& probe);
    std::optional<Probe> probe_from_text(std::string_view text);

    // Reads the output by the pin's data type; valid until the engine is rebuilt.
    ProbeReader probe_reader(engine::Engine const& engine, Graph const& graph, Probe const& probe);

    // Probes of one document in the order they were added, each under the name it was last seen with.
    class Probes
    {
    public:
        struct Entry
        {
            Probe       probe;
            std::string name;
        };

        // A probe renamed (`to` set) or dropped (`to` empty).
        struct Change
        {
            std::string from;
            std::string to;
        };

        // False when already probed or not probeable.
        bool add(Graph const& graph, Probe probe);
        bool remove(Probe const& probe);
        Entry const* find(Probe const& probe) const;
        Entry const* find(std::string_view name) const;
        std::vector<Entry> const& entries() const { return entries_; }

        // Follows node renames; drops probes whose node or pin is gone.
        std::vector<Change> refresh(Graph const& graph);

    private:
        std::vector<Entry> entries_;
    };
}

#endif
