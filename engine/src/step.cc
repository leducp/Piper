#include <algorithm>
#include <string>

#include "piper/engine/step.h"

namespace piper::engine
{
    Step::~Step() = default;

    result<std::reference_wrapper<std::string const>> Step::member(std::string_view name) const
    {
        if (io_ == nullptr)
        {
            return std::unexpected(EngineError::NotBuilt);
        }
        auto const it = io_->members.find(name);
        if (it == io_->members.end())
        {
            return std::unexpected(EngineError::UnknownMember);
        }
        return it->second;
    }

    std::error_code Step::invalid_member(std::string_view name) const
    {
        if (io_ == nullptr)
        {
            return EngineError::NotBuilt;
        }
        if (io_->invalid_member.empty())
        {
            io_->invalid_member = name;
        }
        return EngineError::InvalidMember;
    }

    result<std::span<HashedString const>> Step::supported_modes() const
    {
        if (io_ == nullptr)
        {
            return std::unexpected(EngineError::NotBuilt);
        }
        return io_->supported_modes;
    }

    result<HashedString> Step::current_profile() const
    {
        if (io_ == nullptr)
        {
            return std::unexpected(EngineError::NotBuilt);
        }
        if (io_->current_profile == nullptr)
        {
            return {};
        }
        return *io_->current_profile;
    }

    result<HashedString> Step::current_mode() const
    {
        if (io_ == nullptr)
        {
            return std::unexpected(EngineError::NotBuilt);
        }
        return io_->current_mode;
    }

    result<nanoseconds> Step::now() const
    {
        if (io_ == nullptr)
        {
            return std::unexpected(EngineError::NotBuilt);
        }
        return *io_->now;
    }

    result<bool> Step::pin_active(std::string_view name, HashedString stage) const
    {
        if (io_ == nullptr)
        {
            return std::unexpected(EngineError::NotBuilt);
        }
        auto const it = io_->pin_stages.find(name);
        if (it == io_->pin_stages.end())
        {
            return std::unexpected(EngineError::UnknownPin);
        }
        return std::ranges::contains(it->second, stage.id);
    }

    result<uint32_t> Step::add_input_slot(std::string_view name, bool (*matches)(std::any const&), bool optional)
    {
        if (io_ == nullptr)
        {
            return std::unexpected(EngineError::NotBuilt);
        }
        auto const index = static_cast<uint32_t>(io_->input_data.size());
        if (not io_->input_slots.try_emplace(std::string(name), InputSlot{ matches, optional, index }).second)
        {
            return std::unexpected(EngineError::DuplicateInput);
        }
        io_->input_data.push_back(nullptr);
        return index;
    }
}
