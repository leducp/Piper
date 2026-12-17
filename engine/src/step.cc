#include <algorithm>
#include <stdexcept>
#include <string>

#include "piper/engine/step.h"

namespace piper::engine
{
    Step::~Step() = default;

    std::string const& Step::member(std::string_view name) const
    {
        auto it = io_->members.find(name);
        if (it == io_->members.end())
        {
            throw std::out_of_range("Step::member: unknown member '" + std::string(name) + "'");
        }
        return it->second;
    }

    std::vector<HashedString> const& Step::supported_modes() const
    {
        return io_->supported_modes;
    }

    HashedString Step::current_profile() const
    {
        if (io_->current_profile == nullptr)
        {
            return {};
        }
        return *io_->current_profile;
    }

    HashedString Step::current_mode() const
    {
        return io_->current_mode;
    }

    nanoseconds Step::now() const
    {
        return *io_->now;
    }

    bool Step::pin_active(std::string_view name, HashedString stage) const
    {
        auto it = io_->pin_stages.find(name);
        if (it == io_->pin_stages.end())
        {
            throw std::out_of_range("Step::pin_active: unknown pin '" + std::string(name) + "'");
        }
        return std::find(it->second.begin(), it->second.end(), stage.id) != it->second.end();
    }

    uint32_t Step::add_input_slot(std::string_view name, bool (*matches)(std::any const&), bool optional)
    {
        auto [it, inserted] = io_->input_slots.try_emplace(std::string(name));
        if (inserted)
        {
            it->second.index = static_cast<uint32_t>(io_->input_data.size());
            io_->input_data.push_back(nullptr);
        }
        it->second.matches  = matches;
        it->second.optional = optional;
        return it->second.index;
    }

    void Step::throw_unwired_input(uint32_t index) const
    {
        for (auto const& [name, slot] : io_->input_slots)
        {
            if (slot.index == index)
            {
                throw std::out_of_range("Step::input: unwired input '" + name + "'");
            }
        }
        throw std::out_of_range("Step::input: unwired input #" + std::to_string(index));
    }

    OutputSlot& Step::output_slot(std::string_view name)
    {
        auto it = io_->output_slots.find(name);
        if (it == io_->output_slots.end())
        {
            throw std::out_of_range("Step::output: unknown output '" + std::string(name) + "'");
        }
        return it->second;
    }

    OutputSlot const& Step::output_slot(std::string_view name) const
    {
        auto it = io_->output_slots.find(name);
        if (it == io_->output_slots.end())
        {
            throw std::out_of_range("Step::output: unknown output '" + std::string(name) + "'");
        }
        return it->second;
    }
}
