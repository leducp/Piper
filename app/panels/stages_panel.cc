#include <memory>

#include <imgui.h>

#include "piper/app/panels/stages_panel.h"

#include "piper/app/ui.h"

#include "piper/commands.h"
#include "piper/stage.h"

namespace piper::studio
{
    std::string stage_add_blocker(piper::Graph const& graph, std::string const& name)
    {
        if (name.empty())
        {
            return "Type a stage name";
        }
        if (find_stage(graph, name) != nullptr)
        {
            return "Stage '" + name + "' already exists";
        }
        return {};
    }

    bool StagesPanel::draw(piper::Graph&        graph,
                            piper::CommandStack& stack,
                            HeldEdit&            held)
    {
        bool dirty = false;

        ImGui::TextUnformatted("Stages");
        ImGui::Separator();

        ImGui::TextUnformatted("All stages (top -> bottom = engine order)");

        // Collect requests and apply after the loop -- swapping or
        // erasing during iteration would skip / double-act.
        std::string to_remove;
        std::string moved;
        std::string target;   // the stage whose place it takes; empty = move to the end

        std::size_t const stage_count = graph.stages().size();
        for (std::size_t i = 0; i < stage_count; ++i)
        {
            piper::Stage const& s = graph.stages()[i];
            ImGui::PushID(s.name.c_str());
            std::string up_reason;
            if (i == 0)
            {
                up_reason = "Already first in run order";
            }
            ui::begin_greyed(up_reason);
            if (ImGui::ArrowButton("##up", ImGuiDir_Up) and i > 0)
            {
                moved  = s.name;
                target = graph.stages()[i - 1].name;
            }
            ui::end_greyed(up_reason);
            ImGui::SameLine();
            std::string down_reason;
            if (i + 1 == stage_count)
            {
                down_reason = "Already last in run order";
            }
            ui::begin_greyed(down_reason);
            if (ImGui::ArrowButton("##down", ImGuiDir_Down) and i + 1 < stage_count)
            {
                moved  = s.name;
                target = graph.stages()[i + 1].name;
            }
            ui::end_greyed(down_reason);
            ImGui::SameLine();
            if (ui::small_button("x", ui::Look::plain, {}, "Remove this stage"))
            {
                to_remove = s.name;
            }
            ImGui::SameLine();
            rgba colour = s.color;
            bool const colour_changed = ui::colour_edit("##color", colour, ImGuiColorEditFlags_NoInputs
                | ImGuiColorEditFlags_NoLabel | ImGuiColorEditFlags_AlphaPreview | ImGuiColorEditFlags_NoAlpha);
            held.follow_last_item();
            if (colour_changed)
            {
                stack.push(std::make_unique<SetStageColorCommand>(s.name, colour), graph);
                dirty = true;
            }
            ImGui::SameLine();
            // Selectable is the canonical drag-source widget. Width
            // -FLT_MIN makes it span the rest of the row.
            ImGui::Selectable(s.name.c_str(), false,
                              ImGuiSelectableFlags_AllowOverlap);
            if (ImGui::BeginDragDropSource(ImGuiDragDropFlags_SourceAllowNullID))
            {
                ImGui::SetDragDropPayload("PIPER_STAGE",
                                          s.name.c_str(),
                                          s.name.size() + 1);
                ImGui::Text("Move %s", s.name.c_str());
                ImGui::EndDragDropSource();
            }
            if (ImGui::BeginDragDropTarget())
            {
                if (auto const* payload = ImGui::AcceptDragDropPayload("PIPER_STAGE"))
                {
                    moved  = static_cast<char const*>(payload->Data);
                    target = s.name;
                }
                ImGui::EndDragDropTarget();
            }
            ImGui::PopID();
        }

        // Drop zone past the last row to drop "to the end".
        ImGui::Dummy(ImVec2{ ImGui::GetContentRegionAvail().x, ui::scaled(6.0f) });
        if (ImGui::BeginDragDropTarget())
        {
            if (auto const* payload = ImGui::AcceptDragDropPayload("PIPER_STAGE"))
            {
                moved = static_cast<char const*>(payload->Data);
                target.clear();
            }
            ImGui::EndDragDropTarget();
        }

        if (not moved.empty())
        {
            stack.push(std::make_unique<MoveStageCommand>(moved, target), graph);
            dirty = true;
        }
        if (not to_remove.empty())
        {
            stack.push(std::make_unique<RemoveStageCommand>(to_remove), graph);
            dirty = true;
        }

        ImGui::Separator();
        ImGui::SetNextItemWidth(ui::scaled(140.0f));
        ImGui::InputTextWithHint("##new_stage", "new stage", add_buf_.data(), add_buf_.size());
        ImGui::SameLine();
        std::string const add_reason = stage_add_blocker(graph, add_buf_.data());
        if (ui::button("Add", ui::Look::plain, add_reason))
        {
            piper::Stage s;
            s.name = add_buf_.data();
            stack.push(std::make_unique<AddStageCommand>(s), graph);
            dirty = true;
            add_buf_.fill('\0');
        }
        return dirty;
    }
}
