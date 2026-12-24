#include <algorithm>

#include "piper/graph.h"

namespace piper
{
    std::error_code Graph::add_stage(Stage const& stage)
    {
        if (find_stage(*this, stage.name) != nullptr)
        {
            return GraphError::DuplicateStage;
        }
        Stage added = stage;
        // Past this index, the hues give no colour that is not already below it.
        constexpr int palette_end = 4096;
        for (int i = 0; added.color == rgba{}; ++i)
        {
            rgba const candidate = pastel_from_hue_index(i);
            if (i == palette_end or not std::ranges::contains(stages_, candidate, &Stage::color))
            {
                added.color = candidate;
            }
        }
        stages_.push_back(added);
        return {};
    }

    std::error_code Graph::remove_stage(std::string_view name)
    {
        if (std::erase_if(stages_, [name](Stage const& s) { return s.name == name; }) == 0)
        {
            return GraphError::UnknownStage;
        }
        return {};
    }

    std::error_code Graph::set_stage_color(std::string_view name, rgba color)
    {
        auto const it = std::ranges::find(stages_, name, &Stage::name);
        if (it == stages_.end())
        {
            return GraphError::UnknownStage;
        }
        it->color = color;
        return {};
    }

    std::error_code Graph::insert_stage_at(Stage const& stage, std::size_t index)
    {
        if (find_stage(*this, stage.name) != nullptr)
        {
            return GraphError::DuplicateStage;
        }
        stages_.insert(stages_.begin() + std::ptrdiff_t(std::min(index, stages_.size())), stage);
        return {};
    }

    void Graph::set_stages_order(std::vector<std::string> const& order)
    {
        std::vector<Stage> reordered;
        reordered.reserve(stages_.size());
        for (auto const& name : order)
        {
            auto it = std::find_if(stages_.begin(), stages_.end(),
                                   [name](Stage const& s) { return s.name == name; });
            if (it == stages_.end())
            {
                continue;
            }
            reordered.push_back(std::move(*it));
            stages_.erase(it);
        }
        for (auto& leftover : stages_)
        {
            reordered.push_back(std::move(leftover));
        }
        stages_ = std::move(reordered);
    }

    std::error_code Graph::move_stage_to(std::string_view name, std::string_view target)
    {
        // Capture indices BEFORE the erase so the insertion point is
        // computed in original-coordinate space. Inserting at
        // tgt_idx in the post-erase vector lands the moved stage:
        //   - after target  when src was above target (src < tgt)
        //   - before target when src was below target (src > tgt)
        // matching typical drag-drop semantics.
        int src_idx = -1;
        int tgt_idx = -1;
        for (std::size_t i = 0; i < stages_.size(); ++i)
        {
            if (stages_[i].name == name)
            {
                src_idx = int(i);
            }
            if (not target.empty() and stages_[i].name == target)
            {
                tgt_idx = int(i);
            }
        }
        if (src_idx < 0)
        {
            return GraphError::UnknownStage;
        }
        if (src_idx == tgt_idx)
        {
            return {};
        }

        Stage moved = std::move(stages_[src_idx]);
        stages_.erase(stages_.begin() + src_idx);

        if (tgt_idx < 0)
        {
            stages_.push_back(std::move(moved));
            return {};
        }
        stages_.insert(stages_.begin() + tgt_idx, std::move(moved));
        return {};
    }

    Stage const* find_stage(Graph const& graph, std::string_view name)
    {
        for (Stage const& stage : graph.stages())
        {
            if (stage.name == name)
            {
                return &stage;
            }
        }
        return nullptr;
    }

    bool is_scheduled(Graph const& graph, Node const& node)
    {
        auto const declared = [&](std::string const& name) { return find_stage(graph, name) != nullptr; };
        return declared(node.stage)
            or std::any_of(node.attrs.begin(), node.attrs.end(), [&](Attribute const& a)
               {
                   return is_pin(a.role) and std::any_of(a.stages.begin(), a.stages.end(), declared);
               });
    }
}
