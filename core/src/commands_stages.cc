#include "piper/commands/stages.h"

namespace piper
{
    void AddStageCommand::apply(Graph& g)
    {
        added_ = not g.add_stage(stage_);
    }

    void AddStageCommand::revert(Graph& g)
    {
        if (added_)
        {
            g.remove_stage(stage_.name);
        }
    }

    void RemoveStageCommand::apply(Graph& g)
    {
        if (not snapshot_.has_value())
        {
            for (std::size_t i = 0; i < g.stages().size(); ++i)
            {
                if (g.stages()[i].name == name_)
                {
                    snapshot_       = g.stages()[i];
                    original_index_ = i;
                    break;
                }
            }
        }
        if (snapshot_.has_value())
        {
            g.remove_stage(name_);
        }
    }

    void RemoveStageCommand::revert(Graph& g)
    {
        if (snapshot_.has_value())
        {
            g.insert_stage_at(*snapshot_, original_index_);
        }
    }

    void MoveStageCommand::apply(Graph& g)
    {
        if (not captured_)
        {
            captured_ = true;
            before_order_.clear();
            before_order_.reserve(g.stages().size());
            for (auto const& s : g.stages())
            {
                before_order_.push_back(s.name);
            }
        }
        g.move_stage_to(name_, target_);
    }

    void MoveStageCommand::revert(Graph& g)
    {
        if (captured_)
        {
            g.set_stages_order(before_order_);
        }
    }
}
