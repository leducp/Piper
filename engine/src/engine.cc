#include <utility>

#include "piper/engine/engine.h"

namespace piper::engine
{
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

    std::error_code Engine::set_profile(std::string_view name)
    {
        if (not ok_)
        {
            return EngineError::NotBuilt;
        }
        return apply_profile(name);
    }

    std::error_code Engine::apply_profile(std::string_view name)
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
        try
        {
            std::error_code const error = block.step->on_mode_change(block.current_mode);
            if (error)
            {
                failed_node_ = block.node;
            }
            return error;
        }
        catch (...)
        {
            failed_node_ = block.node;
            throw;
        }
    }

    std::error_code Engine::tick_at(std::size_t idx)
    {
        HashedString const& stage = stage_data_[idx];
        auto const&  order = per_stage_order_[idx];
        piper::NodeId running = piper::invalid_node_id;
        try
        {
            for (IoBlock* block : order)
            {
                if (block->disabled)
                {
                    continue;
                }
                running = block->node;
                // Rebind before compute: a step instance may be shared by
                // several engines (hardware singletons); input()/output()
                // must resolve against THIS engine's wiring.
                block->step->init(*block);
                if (std::error_code const error = block->step->compute(stage))
                {
                    failed_node_ = running;
                    return error;
                }
            }
        }
        catch (...)
        {
            failed_node_ = running;
            throw;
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
