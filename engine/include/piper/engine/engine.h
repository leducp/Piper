#ifndef PIPER_ENGINE_ENGINE_H
#define PIPER_ENGINE_ENGINE_H

#include <cstddef>
#include <functional>
#include <map>
#include <memory>
#include <stdint.h>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "piper/graph.h"
#include "piper/node.h"

#include "piper/engine/clock.h"
#include "piper/engine/diagnostic.h"
#include "piper/engine/errors.h"
#include "piper/engine/hashed_string.h"
#include "piper/engine/registry.h"
#include "piper/engine/step.h"

namespace piper::engine
{
    class Engine
    {
    public:
        struct BuildResult
        {
            bool                          ok{false};
            std::vector<BuildDiagnostic>  diagnostics;
        };

        Engine() = default;
        ~Engine();
        Engine(Engine const&) = delete;
        Engine& operator=(Engine const&) = delete;
        // Steps hold pointers into their engine: a move re-points them.
        Engine(Engine&& other);
        Engine& operator=(Engine&& other);

        // Optional human-readable label for this engine instance. The
        // engine never interprets it; it is a convenience for the host
        // to tell instances apart (e.g. many engines in a vector).
        // Survives build().
        std::string const& name() const { return name_; }
        void set_name(std::string name) { name_ = std::move(name); }

        BuildResult build(piper::Graph const& graph,
                          StepRegistry const& step_reg);

        // Runs the steps of one stage and stops at the first that fails,
        // with its error; failed_node() tells which. NotBuilt when build()
        // did not succeed, UnknownStage when `stage` is not one of the
        // graph's. An exception from a Step's compute() propagates.
        // Comparison is by HashedString::id, so hashing happens once on the
        // caller side (or when the HashedString is constructed from a
        // string_view).
        std::error_code tick(HashedString stage);

        // Calls tick() once for each stage, in graph order. Iterates
        // pre-resolved indices internally -- no per-stage scan or
        // hashing. The clock is read once for the whole pass. Stops at the
        // first step that fails, like tick().
        std::error_code play();

        // Node of the last step that returned an error or threw, from compute()
        // or on_mode_change(); invalid_node_id when none did since build().
        piper::NodeId failed_node() const { return failed_node_; }

        // Source of Step::now(), read once at the start of each build(),
        // tick() and play(). Defaults to monotonic_now; survives build().
        void set_clock(Clock clock) { clock_ = std::move(clock); }

        // Time read at the start of the latest build(), tick() or play().
        nanoseconds now() const { return now_; }

        // Switch the active profile by name. Each node whose mode changes
        // gets that mode's member values and on_mode_change(); an error or
        // an exception from it stops the engine until the next build().
        // Nodes whose mode is "disable" in the profile are skipped on
        // subsequent ticks; their outputs hold the value from their last
        // compute() (their initial value on a fresh build). An unknown name returns
        // EngineError::UnknownProfile and keeps the current profile; a stopped
        // engine returns NotBuilt.
        std::error_code set_profile(std::string_view name);
        HashedString current_profile() const { return current_profile_; }

        // Look up step storage by the external attribute's value.
        // The returned pointer is non-owning and valid until the next build().
        // UnknownExternal if the name is missing, WrongType if its C++ type
        // differs from T.
        template<typename T>
        result<T*> input(std::string_view name)
        {
            return slot_data<T>(find_external(external_inputs_, name), EngineError::UnknownExternal);
        }

        template<typename T>
        result<T const*> output(std::string_view name) const
        {
            return slot_data<T const>(find_external(external_outputs_, name), EngineError::UnknownExternal);
        }

        // Any declared output pin, by node and pin name, through this engine's
        // own I/O block: right for a step shared with another engine too.
        // Same lifetime as above; UnknownPin when there is none.
        template<typename T>
        result<T const*> output(piper::NodeId id, std::string_view pin) const
        {
            return slot_data<T const>(find_output(id, pin), EngineError::UnknownPin);
        }

        // Pointer invalidated by build(). Returns nullptr for unknown ids.
        Step*       step_for(piper::NodeId id);
        Step const* step_for(piper::NodeId id) const;

        // The same, but keeps the step alive. Its accessors return NotBuilt
        // after the next build().
        std::shared_ptr<Step> shared_step_for(piper::NodeId id) const;

        // Views into engine-owned storage; invalidated by build().
        std::vector<HashedString> const& stages() const;

    private:
        std::unordered_map<piper::NodeId, IoBlock>                    blocks_;
        std::vector<std::string>                                      stage_names_;   // owns the strings
        std::vector<HashedString>                                     stage_data_;    // {string_view into stage_names_, hash}
        std::vector<std::vector<IoBlock*>>                            per_stage_order_;    // into blocks_
        // Separate input and output maps, keyed by external name.
        // Slot addresses remain valid until blocks_ is cleared.
        // std::less<> allows string_view lookups without allocating.
        using ExternalTable = std::map<std::string, ExternalSlot const*, std::less<>>;
        ExternalTable                                                 external_inputs_;
        ExternalTable                                                 external_outputs_;
        // current_profile_ borrows current_profile_name_. IoBlocks point
        // to current_profile_, whose address stays stable across set_profile().
        // Profiles are copied from the graph.
        std::string                                                   current_profile_name_;
        HashedString                                                  current_profile_{};
        std::unordered_map<std::string,
            std::unordered_map<piper::NodeId, std::string>>           profile_modes_;
        std::string                                                   name_;
        Clock                                                         clock_{monotonic_now};
        // IoBlocks point to now_; its address is stable like current_profile_.
        nanoseconds                                                   now_{0};
        bool                                                          ok_{false};
        piper::NodeId                                                 failed_node_{piper::invalid_node_id};
        // Every member above must be moved in operator=(Engine&&).

        // Destroys the blocks. A step may outlive its own.
        void release_steps();

        // The steps of build(), in order.
        void snapshot_stages(piper::Graph const& graph);
        void create_steps(piper::Graph const& graph, StepRegistry const& step_reg, BuildResult& result);
        void wire_links(std::vector<piper::Link> const& links, BuildResult& result);
        // By the names saved in the attributes.
        void index_external_io(piper::Graph const& graph, BuildResult& result);
        void find_active_stages(piper::Graph const& graph, BuildResult& result);
        // Per-stage topological sort (Kahn).
        void order_steps(std::vector<piper::Link> const& links, BuildResult& result);
        void load_profiles(piper::Graph const& graph, BuildResult& result);

        // Reports an error that makes the build fail.
        static void fail(BuildResult& result, BuildDiagnostic diagnostic);
        // stage_data_.size() when the graph has no such stage.
        std::size_t stage_index(std::string_view name) const;

        // Internal direct-dispatch tick. Bypasses the hash compare
        // since play() already knows the index.
        std::error_code tick_at(std::size_t idx);

        // set_profile(), on an engine being built too.
        std::error_code apply_profile(std::string_view name);

        // Loads block.mode_buf's member values and calls on_mode_change().
        std::error_code apply_mode(IoBlock& block);

        template<typename T, typename SlotT>
        static result<T*> slot_data(SlotT const* slot, EngineError missing)
        {
            if (slot == nullptr)
            {
                return std::unexpected(missing);
            }
            auto const* ref = std::any_cast<std::reference_wrapper<T>>(&slot->ref_any);
            if (ref == nullptr)
            {
                return std::unexpected(EngineError::WrongType);
            }
            return &ref->get();
        }

        static ExternalSlot const* find_external(ExternalTable const& table,
                                                 std::string_view name);
        OutputSlot const* find_output(piper::NodeId id, std::string_view pin) const;
    };
}

#endif
