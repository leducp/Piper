#include <algorithm>

#include "piper/commands/composite.h"

namespace piper
{
    void CompositeCommand::apply(Graph& g)
    {
        for (auto& child : children_)
        {
            child->apply(g);
        }
    }

    void CompositeCommand::revert(Graph& g)
    {
        for (auto it = children_.rbegin(); it != children_.rend(); ++it)
        {
            (*it)->revert(g);
        }
    }

    bool CompositeCommand::affects_execution() const
    {
        return std::any_of(children_.begin(), children_.end(),
                           [](auto const& child) { return child->affects_execution(); });
    }
}
