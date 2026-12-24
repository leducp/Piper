#include <exception>
#include <utility>

#include "piper/engine/engine.h"

#include "piper/attribute.h"
#include "piper/engine/label_resolver.h"
#include "piper/link.h"
#include "piper/modes.h"

namespace piper::engine
{
    void Engine::fail(BuildResult& result, BuildDiagnostic diagnostic)
    {
        result.diagnostics.push_back(std::move(diagnostic));
        result.ok = false;
    }

    Engine::BuildResult Engine::build(piper::Graph const& graph,
                                      StepRegistry const& step_reg)
    {
        BuildResult result;
        result.ok = true;

        now_ = clock_();
        release_steps();
        stage_names_.clear();
        stage_data_.clear();
        current_profile_name_.clear();
        current_profile_ = HashedString{};
        profile_modes_.clear();
        failed_node_ = piper::invalid_node_id;

        snapshot_stages(graph);
        create_steps(graph, step_reg, result);

        bool label_error = false;
        std::vector<piper::Link> const links =
            resolve_label_clusters(graph, result.diagnostics, label_error);
        if (label_error)
        {
            result.ok = false;
        }

        wire_links(links, result);
        index_external_io(graph, result);
        find_active_stages(graph, result);
        order_steps(links, result);
        load_profiles(graph, result);

        ok_ = result.ok;
        return result;
    }

    void Engine::snapshot_stages(piper::Graph const& graph)
    {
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
    }

    std::size_t Engine::stage_index(std::string_view name) const
    {
        for (std::size_t i = 0; i < stage_data_.size(); ++i)
        {
            if (stage_data_[i].name == name)
            {
                return i;
            }
        }
        return stage_data_.size();
    }

    void Engine::create_steps(piper::Graph const& graph, StepRegistry const& step_reg, BuildResult& result)
    {
        blocks_.reserve(graph.nodes().size());
        for (auto const& node : graph.nodes())
        {
            auto const* factory = step_reg.find(node.type);
            if (factory == nullptr)
            {
                fail(result, { BuildDiagnostic::Kind::UnknownStepFactory,
                               "no factory registered for type '" + node.type + "'",
                               node.id });
                continue;
            }

            std::shared_ptr<Step> step_ptr;
            std::string           factory_failure = "returned null";
            try
            {
                step_ptr = (*factory)();
            }
            catch (std::exception const& e)
            {
                factory_failure = std::string{"threw: "} + e.what();
            }
            if (not step_ptr)
            {
                fail(result, { BuildDiagnostic::Kind::UnknownStepFactory,
                               "factory for type '" + node.type + "' " + factory_failure,
                               node.id });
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
                    auto const idx = stage_index(name);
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
                fail(result, { BuildDiagnostic::Kind::StepDeclareIoFailed, failure, node.id });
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
                    fail(result, { BuildDiagnostic::Kind::ModeChangeFailed, failure, node.id,
                                   block.invalid_member });
                    failure.clear();
                }
            }
        }
    }

    void Engine::wire_links(std::vector<piper::Link> const& links, BuildResult& result)
    {
        for (auto const& link : links)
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
                fail(result, { BuildDiagnostic::Kind::UnresolvedInput,
                               "link source '" + link.from.attr + "' is not a published output",
                               link.from.node, link.from.attr, link.id });
                continue;
            }

            auto in_it = dst_block.input_slots.find(link.to.attr);
            if (in_it == dst_block.input_slots.end())
            {
                fail(result, { BuildDiagnostic::Kind::UnresolvedInput,
                               "link target '" + link.to.attr + "' is not a declared input",
                               link.to.node, link.to.attr, link.id });
                continue;
            }

            if (dst_block.inputs.count(link.to.attr) != 0)
            {
                fail(result, { BuildDiagnostic::Kind::UnresolvedInput,
                               "input '" + link.to.attr + "' has more than one link",
                               link.to.node, link.to.attr, link.id });
                continue;
            }

            if (in_it->second.matches == nullptr
                or not in_it->second.matches(out_it->second.ref_any))
            {
                fail(result, { BuildDiagnostic::Kind::TypeMismatchAtLink,
                               "producer / consumer pin types differ on link of data_type '"
                                   + link.data_type + "'",
                               link.to.node, link.to.attr, link.id });
                continue;
            }

            dst_block.inputs[link.to.attr] = out_it->second.ref_any;
            dst_block.input_data[in_it->second.index] = out_it->second.data;
        }
    }

    void Engine::index_external_io(piper::Graph const& graph, BuildResult& result)
    {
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
                fail(result, { BuildDiagnostic::Kind::ExternalIoConflict,
                               std::move(message), node.id, attr_name });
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
    }

    void Engine::load_profiles(piper::Graph const& graph, BuildResult& result)
    {
        for (auto const& mp : graph.profiles())
        {
            for (auto const& node : graph.nodes())
            {
                auto const it = mp.per_node.find(node.id);
                if (it == mp.per_node.end() or it->second.empty())
                {
                    fail(result, { BuildDiagnostic::Kind::InvalidProfile,
                                   "node '" + node.name + "' has no mode in profile '" + mp.name + "'",
                                   node.id });
                }
            }
            profile_modes_.emplace(mp.name, mp.per_node);
        }
        if (profile_modes_.count(graph.default_profile_name()) == 0)
        {
            fail(result, { BuildDiagnostic::Kind::InvalidProfile,
                           "default profile '" + graph.default_profile_name() + "' does not exist" });
        }
        else if (result.ok)
        {
            std::string failure;
            try
            {
                if (std::error_code const error = apply_profile(graph.default_profile_name()))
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
                fail(result, { BuildDiagnostic::Kind::ModeChangeFailed, failure, failed_node_ });
            }
        }
    }
}
