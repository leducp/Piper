#include <algorithm>
#include <any>
#include <deque>
#include <exception>
#include <map>
#include <set>
#include <unordered_set>
#include <utility>

#include "piper/engine/engine.h"

#include "piper/attribute.h"
#include "piper/engine/label_resolver.h"
#include "piper/link.h"
#include "piper/modes.h"
#include "piper/stage.h"

namespace piper::engine
{
    BuildDiagnostic make_build_diagnostic(BuildDiagnostic::Kind kind,
                                          std::string         message,
                                          piper::NodeId       node_id   = piper::invalid_node_id,
                                          std::string         attr_name = {},
                                          piper::LinkId       link_id   = piper::invalid_link_id)
    {
        BuildDiagnostic d;
        d.kind      = kind;
        d.message   = std::move(message);
        d.node_id   = node_id;
        d.attr_name = std::move(attr_name);
        d.link_id   = link_id;
        return d;
    }

    Engine::Engine(Engine&& other)
    {
        *this = std::move(other);
    }

    Engine::~Engine()
    {
        release_steps();
    }

    void Engine::release_steps()
    {
        ok_ = false;
        per_stage_order_.clear();
        external_inputs_.clear();
        external_outputs_.clear();
        // A step's destructor may reach this engine or another of its steps.
        decltype(blocks_) released;
        released.swap(blocks_);
        for (auto& [id, block] : released)
        {
            block.step->release(block);
        }
    }

    Engine& Engine::operator=(Engine&& other)
    {
        if (this == &other)
        {
            return *this;
        }
        release_steps();
        blocks_               = std::move(other.blocks_);
        stage_names_          = std::move(other.stage_names_);
        stage_data_           = std::move(other.stage_data_);
        per_stage_order_      = std::move(other.per_stage_order_);
        external_inputs_      = std::move(other.external_inputs_);
        external_outputs_     = std::move(other.external_outputs_);
        current_profile_name_ = std::move(other.current_profile_name_);
        profile_modes_        = std::move(other.profile_modes_);
        name_                 = std::move(other.name_);
        clock_                = std::move(other.clock_);
        now_                  = other.now_;
        ok_                   = other.ok_;
        failed_node_          = other.failed_node_;

        current_profile_ = HashedString{};
        if (not current_profile_name_.empty())
        {
            current_profile_ = HashedString{current_profile_name_};
        }
        for (auto& [id, block] : blocks_)
        {
            block.current_profile = &current_profile_;
            block.now             = &now_;
        }

        other.current_profile_ = HashedString{};
        other.clock_           = monotonic_now;
        other.ok_              = false;
        return *this;
    }

    Engine::BuildResult Engine::build(piper::Graph const& graph,
                                      StepRegistry const& step_reg)
    {
        BuildResult result;
        result.ok = false;

        now_ = clock_();
        release_steps();
        stage_names_.clear();
        stage_data_.clear();
        current_profile_name_.clear();
        current_profile_ = HashedString{};
        profile_modes_.clear();
        failed_node_ = piper::invalid_node_id;

        // ---- Snapshot stages ----
        // stage_names_ is reserved before the loop so the strings keep
        // stable addresses; stage_data_ holds string_views into them.
        stage_names_.reserve(graph.stages().size());
        stage_data_.reserve(graph.stages().size());
        for (auto const& s : graph.stages())
        {
            stage_names_.push_back(s.name);
            stage_data_.emplace_back(stage_names_.back());  // computes id via hash_name
        }
        per_stage_order_.resize(stage_names_.size());

        // Helper: linear scan for a stage name -> index. Used during
        // build only; build is not on the hot path.
        auto stage_index_of = [&](std::string_view name) -> std::size_t
        {
            for (std::size_t i = 0; i < stage_data_.size(); ++i)
            {
                if (stage_data_[i].name == name)
                {
                    return i;
                }
            }
            return stage_data_.size();
        };

        bool has_error = false;

        // ---- Construct steps and call declare_io ----
        blocks_.reserve(graph.nodes().size());
        for (auto const& node : graph.nodes())
        {
            auto const* factory = step_reg.find(node.type);
            if (factory == nullptr)
            {
                result.diagnostics.push_back(
                    make_build_diagnostic(BuildDiagnostic::Kind::UnknownStepFactory,
                              "no factory registered for type '" + node.type + "'",
                              node.id));
                has_error = true;
                continue;
            }

            auto step_ptr = (*factory)();
            if (not step_ptr)
            {
                result.diagnostics.push_back(
                    make_build_diagnostic(BuildDiagnostic::Kind::UnknownStepFactory,
                              "factory for type '" + node.type + "' returned null",
                              node.id));
                has_error = true;
                continue;
            }

            auto [it, inserted] = blocks_.emplace(node.id, IoBlock{});
            auto& block         = it->second;
            block.node          = node.id;
            block.step          = std::move(step_ptr);

            for (auto const& attr : node.attrs)
            {
                if (attr.role != piper::AttributeSpec::Role::Member)
                {
                    continue;
                }
                block.members.emplace(attr.name, attr.value);
                block.member_defaults.emplace(attr.name, attr.value);
                for (auto const& [mode, value] : attr.mode_overloads)
                {
                    block.member_overloads[mode][attr.name] = value;
                }
            }

            block.mode_names = piper::clean_modes(node.modes);
            if (block.mode_names.empty())
            {
                block.mode_names.push_back("enable");
            }
            for (auto const& mode : block.mode_names)
            {
                block.supported_modes.emplace_back(mode);
            }

            block.current_profile = &current_profile_;
            block.now             = &now_;
            for (auto const& attr : node.attrs)
            {
                if (not piper::is_pin(attr.role))
                {
                    continue;
                }
                std::vector<std::string> names = attr.stages;
                if (names.empty())
                {
                    names.push_back(node.stage);
                }
                auto& ids = block.pin_stages[attr.name];
                for (auto const& name : names)
                {
                    auto const idx = stage_index_of(name);
                    if (idx < stage_data_.size())
                    {
                        ids.push_back(stage_data_[idx].id);
                    }
                }
            }
            block.step->init(block);
            std::string failure;
            try
            {
                if (std::error_code const error = block.step->declare_io())
                {
                    failure = "declare_io failed: " + error.message();
                }
            }
            catch (std::exception const& e)
            {
                failure = std::string{"declare_io threw: "} + e.what();
            }
            if (not failure.empty())
            {
                result.diagnostics.push_back(
                    make_build_diagnostic(BuildDiagnostic::Kind::StepDeclareIoFailed, failure, node.id));
                has_error = true;
                continue;
            }

            // Validate every mode's values, then settle on the defaults until
            // a profile picks the node's mode.
            std::vector<std::string> modes = block.mode_names;
            modes.emplace_back();
            for (auto const& mode : modes)
            {
                block.mode_buf     = mode;
                block.current_mode = HashedString{block.mode_buf};
                try
                {
                    if (std::error_code const error = apply_mode(block))
                    {
                        failure = "on_mode_change failed for mode '" + mode + "': ";
                        if (not block.invalid_member.empty())
                        {
                            failure += "member '" + block.invalid_member + "': ";
                        }
                        failure += error.message();
                    }
                }
                catch (std::exception const& e)
                {
                    failure = "on_mode_change threw for mode '" + mode + "': " + e.what();
                }
                if (not failure.empty())
                {
                    result.diagnostics.push_back(
                        make_build_diagnostic(BuildDiagnostic::Kind::ModeChangeFailed, failure, node.id,
                                              block.invalid_member));
                    has_error = true;
                    failure.clear();
                }
            }
        }

        std::vector<piper::Link> effective_links =
            resolve_label_clusters(graph, result.diagnostics, has_error);

        // ---- Wire links ----
        for (auto const& link : effective_links)
        {
            auto src_it = blocks_.find(link.from.node);
            auto dst_it = blocks_.find(link.to.node);
            if (src_it == blocks_.end() or dst_it == blocks_.end())
            {
                continue;
            }

            auto& src_block = src_it->second;
            auto& dst_block = dst_it->second;

            auto out_it = src_block.output_slots.find(link.from.attr);
            if (out_it == src_block.output_slots.end())
            {
                result.diagnostics.push_back(
                    make_build_diagnostic(BuildDiagnostic::Kind::UnresolvedInput,
                              "link source '" + link.from.attr + "' is not a published output",
                              link.from.node, link.from.attr, link.id));
                has_error = true;
                continue;
            }

            auto in_it = dst_block.input_slots.find(link.to.attr);
            if (in_it == dst_block.input_slots.end())
            {
                result.diagnostics.push_back(
                    make_build_diagnostic(BuildDiagnostic::Kind::UnresolvedInput,
                              "link target '" + link.to.attr + "' is not a declared input",
                              link.to.node, link.to.attr, link.id));
                has_error = true;
                continue;
            }

            if (in_it->second.matches == nullptr
                or not in_it->second.matches(out_it->second.ref_any))
            {
                result.diagnostics.push_back(
                    make_build_diagnostic(BuildDiagnostic::Kind::TypeMismatchAtLink,
                              "producer / consumer pin types differ on link of data_type '"
                                  + link.data_type + "'",
                              link.to.node, link.to.attr, link.id));
                has_error = true;
                continue;
            }

            dst_block.inputs[link.to.attr] = out_it->second.ref_any;
            dst_block.input_data[in_it->second.index] = out_it->second.data;
        }

        // Index external I/O storage by the names saved in the attributes.
        for (auto const& node : graph.nodes())
        {
            auto block_it = blocks_.find(node.id);
            if (block_it == blocks_.end())
            {
                continue;
            }
            auto& block = block_it->second;

            auto conflict = [&](std::string message, std::string const& attr_name)
            {
                result.diagnostics.push_back(
                    make_build_diagnostic(BuildDiagnostic::Kind::ExternalIoConflict,
                                          std::move(message), node.id, attr_name));
                has_error = true;
            };

            // Each step declaration must match a graph attribute with the same role.
            auto check_declared = [&](auto const& declared,
                                      piper::AttributeSpec::Role role,
                                      char const* what)
            {
                for (auto const& [attr_name, slot] : declared)
                {
                    piper::Attribute const* a = node.find_attr(attr_name);
                    if (a == nullptr or a->role != role)
                    {
                        conflict(std::string{"step declares "} + what + " '" + attr_name
                                     + "' but the node has no " + what + " attribute of that name",
                                 attr_name);
                    }
                }
            };
            check_declared(block.external_inputs,
                           piper::AttributeSpec::Role::ExternalInput, "external input");
            check_declared(block.external_outputs,
                           piper::AttributeSpec::Role::ExternalOutput, "external output");

            for (auto const& attr : node.attrs)
            {
                if (not piper::is_external(attr.role))
                {
                    continue;
                }
                bool const is_input = attr.role == piper::AttributeSpec::Role::ExternalInput;
                char const* what         = "external output";
                char const* declare_call = " (declare_external_output)";
                auto const* declared     = &block.external_outputs;
                ExternalTable* table     = &external_outputs_;
                if (is_input)
                {
                    what         = "external input";
                    declare_call = " (declare_external_input)";
                    declared     = &block.external_inputs;
                    table        = &external_inputs_;
                }

                if (block.input_slots.count(attr.name) != 0
                    or block.output_slots.count(attr.name) != 0)
                {
                    conflict(std::string{what} + " '" + attr.name
                                 + "' is declared by the step as a linkable pin",
                             attr.name);
                    continue;
                }

                auto slot_it = declared->find(attr.name);
                if (slot_it == declared->end())
                {
                    conflict(std::string{what} + " '" + attr.name + "' is not declared by the step"
                                 + declare_call,
                             attr.name);
                    continue;
                }

                if (attr.data_type != slot_it->second.data_type)
                {
                    conflict(std::string{what} + " '" + attr.name + "' is declared as '"
                                 + attr.data_type + "' in the graph, but the step exposes '"
                                 + slot_it->second.data_type + "'",
                             attr.name);
                    continue;
                }

                if (attr.value.empty())
                {
                    // Unnamed external I/O is valid: it is just not exported.
                    continue;
                }

                if (not table->emplace(attr.value, &slot_it->second).second)
                {
                    conflict("duplicate " + std::string{what} + " name '" + attr.value + "'",
                             attr.name);
                }
            }
        }

        // ---- Active stages per step ----
        for (auto const& node : graph.nodes())
        {
            auto block_it = blocks_.find(node.id);
            if (block_it == blocks_.end())
            {
                continue;
            }
            auto& block = block_it->second;

            std::unordered_set<uint16_t> active;

            auto absorb_stage = [&](std::string const& s, std::string const& attr_name)
            {
                if (s.empty())
                {
                    return;
                }
                auto idx = stage_index_of(s);
                if (idx == stage_data_.size())
                {
                    result.diagnostics.push_back(
                        make_build_diagnostic(BuildDiagnostic::Kind::UnknownStageOnPin,
                                  "stage '" + s + "' is not declared on the graph",
                                  node.id, attr_name));
                    // An undeclared pin stage silently zeroes pin_active for
                    // every stage, dropping the edge from all ordering graphs
                    // and disarming cycle detection -- fail the build instead.
                    has_error = true;
                    return;
                }
                active.insert(static_cast<uint16_t>(idx));
            };

            absorb_stage(node.stage, std::string{});

            for (auto const& attr : node.attrs)
            {
                if (piper::is_pin(attr.role))
                {
                    for (auto const& s : attr.stages)
                    {
                        absorb_stage(s, attr.name);
                    }
                }
            }

            if (active.empty())
            {
                result.diagnostics.push_back(
                    make_build_diagnostic(BuildDiagnostic::Kind::NodeNeverScheduled,
                              "node has no active stage",
                              node.id));
            }

            block.active_stage_indices.assign(active.begin(), active.end());
            std::sort(block.active_stage_indices.begin(), block.active_stage_indices.end());

            // A scheduled step reading a declared, non-optional input
            // that no link wired dereferences an error on first read
            // -- fail the build so no host (studio or embedder) ticks
            // into a crash.
            if (not active.empty())
            {
                for (auto const& [in_name, slot] : block.input_slots)
                {
                    if (slot.optional or block.inputs.count(in_name) != 0)
                    {
                        continue;
                    }
                    result.diagnostics.push_back(
                        make_build_diagnostic(BuildDiagnostic::Kind::UnresolvedInput,
                                  "required input '" + in_name + "' has no wired source",
                                  node.id, in_name));
                    has_error = true;
                }
            }
        }

        // ---- Per-stage topo sort (Kahn) ----
        // A link orders a stage only when BOTH of its pins are active
        // there -- a pin with explicit stages is active on those, else it
        // inherits its node's home stage. Filtering by node membership
        // alone would drag e.g. a write-staged back-link between two
        // read+write nodes into the read stage and report a false cycle
        // (see tests/engine/cross_stage_link-t.cc).
        auto pin_active = [this](piper::PinRef const& pin, uint64_t stage_id)
        {
            auto const& pin_stages = blocks_.at(pin.node).pin_stages;
            auto const it = pin_stages.find(pin.attr);
            return it != pin_stages.end()
                and std::find(it->second.begin(), it->second.end(), stage_id) != it->second.end();
        };

        // Use ordered containers so the resulting tick order is
        // deterministic across runs and platforms.
        for (uint16_t s = 0; s < stage_data_.size(); ++s)
        {
            std::set<piper::NodeId> in_subgraph;
            for (auto const& [id, block] : blocks_)
            {
                auto const& v = block.active_stage_indices;
                if (std::binary_search(v.begin(), v.end(), s))
                {
                    in_subgraph.insert(id);
                }
            }

            std::map<piper::NodeId, std::vector<piper::NodeId>> succ;
            std::map<piper::NodeId, std::size_t>                in_degree;
            for (auto id : in_subgraph)
            {
                in_degree[id] = 0;
            }
            for (auto const& link : effective_links)
            {
                if (in_subgraph.count(link.from.node) == 0
                    or in_subgraph.count(link.to.node) == 0)
                {
                    continue;
                }
                if (not pin_active(link.from, stage_data_[s].id)
                    or not pin_active(link.to, stage_data_[s].id))
                {
                    continue;
                }
                succ[link.from.node].push_back(link.to.node);
                ++in_degree[link.to.node];
            }
            // Sort successor lists so peers with equal precedence are
            // dequeued in NodeId order, not in the user's link-creation
            // order.
            for (auto& [_, v] : succ)
            {
                std::sort(v.begin(), v.end());
            }

            std::deque<piper::NodeId> ready;
            for (auto const& [id, deg] : in_degree)
            {
                if (deg == 0)
                {
                    ready.push_back(id);
                }
            }

            std::vector<piper::NodeId> order;
            order.reserve(in_subgraph.size());
            while (not ready.empty())
            {
                auto id = ready.front();
                ready.pop_front();
                order.push_back(id);
                auto sit = succ.find(id);
                if (sit == succ.end())
                {
                    continue;
                }
                for (auto next : sit->second)
                {
                    auto& d = in_degree[next];
                    --d;
                    if (d == 0)
                    {
                        ready.push_back(next);
                    }
                }
            }

            if (order.size() != in_subgraph.size())
            {
                std::set<piper::NodeId> remaining(in_subgraph.begin(), in_subgraph.end());
                for (auto id : order)
                {
                    remaining.erase(id);
                }
                // Prefer a real link (one carried by graph.links()) as the
                // witness. Synthetic links bypassing label clusters carry
                // invalid_link_id and would surface a non-actionable
                // Problems-panel row.
                piper::LinkId witness = piper::invalid_link_id;
                for (auto const& link : effective_links)
                {
                    if (link.id == piper::invalid_link_id) { continue; }
                    if (remaining.count(link.from.node) != 0
                        and remaining.count(link.to.node) != 0)
                    {
                        witness = link.id;
                        break;
                    }
                }
                // If only synthetic links close the cycle, fall back to a
                // remaining node so the diagnostic can at least navigate.
                piper::NodeId witness_node = piper::invalid_node_id;
                if (witness == piper::invalid_link_id and not remaining.empty())
                {
                    witness_node = *remaining.begin();
                }
                std::string message = "cycle detected in stage '" + stage_names_[s] + "'";
                result.diagnostics.push_back(
                    make_build_diagnostic(BuildDiagnostic::Kind::CycleDetected,
                              message,
                              witness_node, std::string{}, witness));
                has_error = true;
            }

            for (auto id : order)
            {
                per_stage_order_[s].push_back(&blocks_.at(id));
            }
        }

        // ---- Snapshot profiles ----
        for (auto const& mp : graph.profiles())
        {
            for (auto const& node : graph.nodes())
            {
                auto const it = mp.per_node.find(node.id);
                if (it == mp.per_node.end() or it->second.empty())
                {
                    result.diagnostics.push_back(
                        make_build_diagnostic(BuildDiagnostic::Kind::InvalidProfile,
                                  "node '" + node.name + "' has no mode in profile '" + mp.name + "'",
                                  node.id));
                    has_error = true;
                }
            }
            profile_modes_.emplace(mp.name, mp.per_node);
        }
        if (profile_modes_.count(graph.default_profile_name()) == 0)
        {
            result.diagnostics.push_back(
                make_build_diagnostic(BuildDiagnostic::Kind::InvalidProfile,
                          "default profile '" + graph.default_profile_name() + "' does not exist"));
            has_error = true;
        }
        else if (not has_error)
        {
            std::string failure;
            try
            {
                if (std::error_code const error = set_profile(graph.default_profile_name()))
                {
                    failure = "on_mode_change failed: " + error.message();
                }
            }
            catch (std::exception const& ex)
            {
                failure = std::string{"on_mode_change threw: "} + ex.what();
            }
            if (not failure.empty())
            {
                result.diagnostics.push_back(
                    make_build_diagnostic(BuildDiagnostic::Kind::ModeChangeFailed, failure, failed_node_));
                has_error = true;
            }
        }

        ok_ = not has_error;
        result.ok = ok_;
        return result;
    }

    std::error_code Engine::set_profile(std::string_view name)
    {
        auto const profile = profile_modes_.find(std::string{ name });
        if (profile == profile_modes_.end())
        {
            return EngineError::UnknownProfile;
        }
        current_profile_name_.assign(name.begin(), name.end());
        current_profile_ = HashedString{current_profile_name_};

        for (auto& [id, block] : blocks_)
        {
            std::string mode;
            auto const it = profile->second.find(id);
            if (it != profile->second.end())
            {
                mode = it->second;
            }
            block.disabled = mode == "disable";
            if (mode == block.mode_buf)
            {
                continue;
            }
            block.mode_buf     = mode;
            block.current_mode = HashedString{block.mode_buf};
            if (mode != "disable")
            {
                bool const was_ok = ok_;
                ok_ = false;
                if (std::error_code const error = apply_mode(block))
                {
                    return error;
                }
                ok_ = was_ok;
            }
        }
        return {};
    }

    std::error_code Engine::apply_mode(IoBlock& block)
    {
        block.members = block.member_defaults;
        auto const it = block.member_overloads.find(block.mode_buf);
        if (it != block.member_overloads.end())
        {
            for (auto const& [name, value] : it->second)
            {
                block.members[name] = value;
            }
        }
        block.invalid_member.clear();
        block.step->init(block);
        std::error_code const error = block.step->on_mode_change(block.current_mode);
        if (error)
        {
            failed_node_ = block.node;
        }
        return error;
    }

    std::error_code Engine::tick_at(std::size_t idx)
    {
        HashedString const& stage = stage_data_[idx];
        auto const&  order = per_stage_order_[idx];
        for (IoBlock* block : order)
        {
            if (block->disabled)
            {
                continue;
            }
            // Rebind before compute: a step instance may be shared by
            // several engines (hardware singletons); input()/output()
            // must resolve against THIS engine's wiring.
            block->step->init(*block);
            if (std::error_code const error = block->step->compute(stage))
            {
                failed_node_ = block->node;
                return error;
            }
        }
        return {};
    }

    std::error_code Engine::tick(HashedString current)
    {
        if (not ok_)
        {
            return EngineError::NotBuilt;
        }
        // Hash-id compare: one uint64 per iteration. stage_data_ is
        // typically <10 entries, so linear is faster than a hash map
        // and avoids any allocation.
        for (std::size_t i = 0; i < stage_data_.size(); ++i)
        {
            if (stage_data_[i].id == current.id)
            {
                now_ = clock_();
                return tick_at(i);
            }
        }
        return EngineError::UnknownStage;
    }

    std::error_code Engine::play()
    {
        if (not ok_)
        {
            return EngineError::NotBuilt;
        }
        now_ = clock_();
        for (std::size_t i = 0; i < stage_data_.size(); ++i)
        {
            if (std::error_code const error = tick_at(i))
            {
                return error;
            }
        }
        return {};
    }

    Step* Engine::step_for(piper::NodeId id)
    {
        auto it = blocks_.find(id);
        if (it == blocks_.end())
        {
            return nullptr;
        }
        return it->second.step.get();
    }

    Step const* Engine::step_for(piper::NodeId id) const
    {
        auto it = blocks_.find(id);
        if (it == blocks_.end())
        {
            return nullptr;
        }
        return it->second.step.get();
    }

    std::shared_ptr<Step> Engine::shared_step_for(piper::NodeId id) const
    {
        auto it = blocks_.find(id);
        if (it == blocks_.end())
        {
            return nullptr;
        }
        return it->second.step;
    }

    std::vector<HashedString> const& Engine::stages() const
    {
        return stage_data_;
    }

    ExternalSlot const* Engine::find_external(ExternalTable const& table,
                                              std::string_view name)
    {
        auto it = table.find(name);
        if (it == table.end())
        {
            return nullptr;
        }
        return it->second;
    }

    OutputSlot const* Engine::find_output(piper::NodeId id, std::string_view pin) const
    {
        auto const block = blocks_.find(id);
        if (block == blocks_.end())
        {
            return nullptr;
        }
        auto const slot = block->second.output_slots.find(pin);
        if (slot == block->second.output_slots.end())
        {
            return nullptr;
        }
        return &slot->second;
    }
}
