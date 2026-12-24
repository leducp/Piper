#ifndef PIPER_COMMANDS_SET_FIELD_H
#define PIPER_COMMANDS_SET_FIELD_H

#include <functional>
#include <optional>
#include <tuple>

#include "piper/command.h"
#include "piper/graph.h"

namespace piper
{
    enum class Affects { Execution, Display };   // see Command::affects_execution()
    enum class Merge   { Yes, No };              // see Command::try_merge()

    // Sets one field of what Find(graph, key...) returns, through
    // Set(graph, key..., value).
    template<typename Value, auto Find, auto Field, auto Set, Affects affects, Merge merge, typename... Key>
    class SetFieldCommand : public Command
    {
    public:
        SetFieldCommand(Key const&... key, Value const& value) : key_(key...), new_value_(value) {}

        void apply(Graph& g) override
        {
            if (not old_value_.has_value())
            {
                auto const find = [&g](Key const&... key) { return std::invoke(Find, g, key...); };
                if (auto const* owner = std::apply(find, key_))
                {
                    old_value_ = owner->*Field;
                }
            }
            set(g, new_value_);
        }

        void revert(Graph& g) override
        {
            if (old_value_.has_value())
            {
                set(g, *old_value_);
                old_value_.reset();
            }
        }

        bool affects_execution() const override { return affects == Affects::Execution; }

        bool changes_nothing() const override { return old_value_ == new_value_; }

        bool try_merge(Command const& next) override
        {
            if (merge == Merge::No or next.merge_tag() != merge_tag())
            {
                return false;
            }
            auto const& other = static_cast<SetFieldCommand const&>(next);
            if (other.key_ != key_)
            {
                return false;
            }
            new_value_ = other.new_value_;
            return true;
        }

        void const* merge_tag() const override
        {
            static int const t{};
            return &t;
        }

    private:
        void set(Graph& g, Value const& value)
        {
            std::apply([&](Key const&... key) { std::invoke(Set, g, key..., value); }, key_);
        }

        std::tuple<Key...>   key_;
        Value                new_value_;
        std::optional<Value> old_value_;
    };
}

#endif
