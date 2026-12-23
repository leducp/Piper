#include <algorithm>
#include <cstddef>
#include <iterator>
#include <map>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <unordered_set>
#include <utility>
#include <vector>

#include <imgui.h>

#include "piper/app/canvas_overlay.h"
#include "piper/app/load_diagnostics.h"
#include "piper/app/live_engine.h"
#include "piper/app/main_window.h"
#include "piper/app/problem_fix.h"
#include "piper/app/session_log.h"
#include "piper/app/ui.h"
#include "piper/app/workspace.h"
#include "piper/modes.h"

namespace piper::studio
{
    std::vector<std::pair<NodeId, std::string>>
    MainWindow::unwired_required_inputs(Document const& doc) const
    {
        std::set<std::pair<NodeId, std::string>> connected;
        for (auto const& l : doc.graph.links())
        {
            connected.insert({ l.to.node,   l.to.attr });
            connected.insert({ l.from.node, l.from.attr });
        }

        std::vector<std::pair<NodeId, std::string>> missing;
        for (auto const& n : doc.graph.nodes())
        {
            if (not is_scheduled(doc.graph, n))
            {
                continue;
            }
            // Optional inputs set is_optional in the spec and the step
            // falls back when unwired (e.g. dt_in on sin_wave/low_pass/pid).
            NodeType const* spec = registry_.find(n.type);
            for (auto const& a : n.attrs)
            {
                if (a.role != AttributeSpec::Role::Input)
                {
                    continue;
                }
                bool optional = false;
                if (spec != nullptr)
                {
                    for (auto const& s : spec->attributes)
                    {
                        if (s.name == a.name and s.is_optional)
                        {
                            optional = true;
                            break;
                        }
                    }
                }
                if (optional)
                {
                    continue;
                }
                if (connected.count({ n.id, a.name }) == 0)
                {
                    missing.push_back({ n.id, a.name });
                }
            }
        }
        return missing;
    }

    void MainWindow::refresh_problems(Document& doc)
    {
        if (not doc.lint_dirty)
        {
            return;
        }
        doc.lint_dirty = false;
        std::vector<Diagnostic> problems;
        auto const add = [&](Diagnostic::Kind kind, Node const& node, std::string attr, std::string message)
        {
            Diagnostic d;
            d.kind      = kind;
            d.message   = std::move(message);
            d.node_id   = node.id;
            d.attr_name = std::move(attr);
            problems.push_back(std::move(d));
        };

        std::set<std::pair<NodeId, std::string>> connected;
        for (auto const& l : doc.graph.links())
        {
            connected.insert({ l.from.node, l.from.attr });
            connected.insert({ l.to.node,   l.to.attr });
        }

        bool const stages_defined = not doc.graph.stages().empty();

        for (auto const& n : doc.graph.nodes())
        {
            if (stages_defined and n.stage.empty() and not is_scheduled(doc.graph, n))
            {
                add(Diagnostic::Kind::NodeWithoutStage, n, {}, "node '" + n.name + "' has no stage");
            }

            bool any_io        = false;
            bool any_connected = false;
            for (auto const& a : n.attrs)
            {
                if (not piper::is_pin(a.role))
                {
                    continue;
                }
                any_io = true;
                if (connected.count({ n.id, a.name }) > 0)
                {
                    any_connected = true;
                    break;
                }
            }
            if (any_io and not any_connected)
            {
                add(Diagnostic::Kind::DisconnectedNode, n, {}, "node '" + n.name + "' is disconnected");
            }
        }

        for (auto& d : check_profile_modes(doc.graph, registry_))
        {
            problems.push_back(std::move(d));
        }

        // Unnamed external I/O is not exported (a warning, not a build
        // error). Names must be unique within each direction.
        std::map<std::string, std::size_t> ext_in_uses;
        std::map<std::string, std::size_t> ext_out_uses;
        for (auto const& n : doc.graph.nodes())
        {
            for (auto const& a : n.attrs)
            {
                if (not piper::is_external(a.role))
                {
                    continue;
                }
                bool const is_input = a.role == AttributeSpec::Role::ExternalInput;
                if (a.value.empty())
                {
                    std::string what = "external output '";
                    if (is_input)
                    {
                        what = "external input '";
                    }
                    add(Diagnostic::Kind::UnnamedExternal, n, a.name,
                        what + n.name + "." + a.name + "' has no external name -- not exported to the host");
                    continue;
                }
                auto* uses = &ext_out_uses;
                if (is_input)
                {
                    uses = &ext_in_uses;
                }
                ++(*uses)[a.value];
            }
        }
        for (auto const& n : doc.graph.nodes())
        {
            for (auto const& a : n.attrs)
            {
                if (not piper::is_external(a.role) or a.value.empty())
                {
                    continue;
                }
                auto* uses        = &ext_out_uses;
                std::string what  = "external output";
                if (a.role == AttributeSpec::Role::ExternalInput)
                {
                    uses = &ext_in_uses;
                    what = "external input";
                }
                if ((*uses)[a.value] < 2)
                {
                    continue;
                }
                add(Diagnostic::Kind::DuplicateExternalName, n, a.name,
                    what + " name '" + a.value + "' is used more than once");
            }
        }

        for (auto const& [nid, attr] : unwired_required_inputs(doc))
        {
            Node const& n = *doc.graph.find_node(nid);
            add(Diagnostic::Kind::UnwiredInput, n, attr, "input '" + n.name + "." + attr + "' has no source");
        }

        for (Node const& n : doc.graph.nodes())
        {
            if (std::optional<Diagnostic> d = check_timestep(n, doc.graph, doc.active_profile, doc.live_timeline))
            {
                problems.push_back(std::move(*d));
            }
            // An unknown type is a load error already.
            if (step_registry_.find(n.type) == nullptr and registry_.find(n.type) != nullptr)
            {
                add(Diagnostic::Kind::MissingStep, n, {}, "no step is built in for type '" + n.type + "': the studio cannot run it");
            }
        }

        std::ranges::move(still_applying(doc.load_diagnostics, doc.graph, registry_), std::back_inserter(problems));
        if (doc.build_problems_revision == doc.command_stack.execution_revision())
        {
            add_build_problems(problems, doc.build_problems);
        }
        doc.problems.assign(std::move(problems));

        std::unordered_set<std::string> keys;
        for (Diagnostic const& d : doc.problems.all())
        {
            keys.insert(problem_key(d));
        }
        std::erase_if(doc.pinned_problems, [&](std::string const& key) { return keys.count(key) == 0; });
    }

    std::size_t severity_index(Diagnostic::Severity severity)
    {
        return static_cast<std::size_t>(severity);
    }

    void MainWindow::draw_check_side(Document& doc)
    {
        std::string const problem_count = std::to_string(doc.problems.all().size());
        std::string const log_count     = std::to_string(log_.entries().size());
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing,
                            ImVec2{ ui::scaled(2.0f), ImGui::GetStyle().ItemSpacing.y });
        if (segment_button("##check_problems", "Problems", problem_count.c_str(),
                           check_tab_ == CheckTab::Problems, 0, {}))
        {
            check_tab_ = CheckTab::Problems;
        }
        ImGui::SetItemTooltip("What the lints, the load and the last engine build found in this pipeline");
        ImGui::SameLine();
        if (segment_button("##check_log", "Log", log_count.c_str(), check_tab_ == CheckTab::Log, 0, {}))
        {
            check_tab_ = CheckTab::Log;
        }
        ImGui::SetItemTooltip("Messages of this session: saves, loads, engine builds");
        ImGui::PopStyleVar();
        ImGui::Separator();
        switch (check_tab_)
        {
            case CheckTab::Problems:
            {
                draw_problems(doc);
                break;
            }
            case CheckTab::Log:
            {
                draw_log();
                break;
            }
        }
    }

    void MainWindow::draw_problems(Document& doc)
    {
        ImGui::AlignTextToFramePadding();
        ui::muted("Show");
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing,
                            ImVec2{ ui::scaled(2.0f), ImGui::GetStyle().ItemSpacing.y });
        for (Diagnostic::Severity severity : all_severities)
        {
            std::size_t const i = severity_index(severity);
            std::size_t const count = doc.problems.of(severity).size();
            ImGui::SameLine();
            std::string const label = severity_count(severity, count);
            std::string reason;
            if (count == 0)
            {
                reason = "Nothing to show or hide: " + label;
            }
            ImGui::PushID(int(i));
            if (segment_button("##show", label.c_str(), nullptr, problems_shown_[i],
                               ui::tone_colour(ui::severity_tone(severity)), reason))
            {
                problems_shown_[i] = not problems_shown_[i];
            }
            ImGui::PopID();
        }
        ImGui::PopStyleVar();
        ImGui::Spacing();

        ImGuiStyle const& style = ImGui::GetStyle();
        float const line = ImGui::GetTextLineHeight();
        bool any_shown = false;
        int row = 0;
        for (Diagnostic::Severity severity : all_severities)
        {
            std::span<Diagnostic const> const problems = doc.problems.of(severity);
            if (not problems_shown_[severity_index(severity)] or problems.empty())
            {
                continue;
            }
            any_shown = true;
            ImGui::Spacing();
            ui::pill(severity_count(severity, problems.size()).c_str(), ui::severity_tone(severity));

            for (Diagnostic const& d : problems)
            {
                Link const* link = doc.graph.find_link(d.link_id);
                std::string target;
                std::string where;
                if (Node const* node = doc.graph.find_node(d.node_id))
                {
                    target = node->name;
                    where  = node->name;
                    if (not d.attr_name.empty())
                    {
                        where += "." + d.attr_name;
                    }
                }
                else if (Label const* label = doc.graph.find_label(d.node_id))
                {
                    target = "label " + label->name;
                    where  = target;
                }
                if (link != nullptr)
                {
                    target = "its wire";
                }
                std::string const key = d.message + '\n' + std::to_string(d.node_id);
                bool const selected = problem_selected_ == key;

                float fix_w = 0.0f;
                if (severity != Diagnostic::Severity::Info)
                {
                    fix_w = problem_fix_width() + style.ItemSpacing.x;
                }
                float const indent = line + style.ItemSpacing.x;
                float const wrap_w = std::max(ImGui::GetContentRegionAvail().x - indent - fix_w, 40.0f);
                float height = ImGui::CalcTextSize(d.message.c_str(), nullptr, false, wrap_w).y;
                if (not where.empty())
                {
                    height += style.ItemSpacing.y + line;
                }

                ImGui::PushID(row++);
                ImVec2 const p = ImGui::GetCursorScreenPos();
                if (ImGui::Selectable("##problem", selected, ImGuiSelectableFlags_AllowOverlap,
                                      ImVec2{ 0.0f, height }))
                {
                    problem_selected_ = key;
                    if (link != nullptr)
                    {
                        select_and_centre(doc, *link);
                    }
                    else if (not target.empty())
                    {
                        select_and_centre(doc, d.node_id);
                    }
                }
                if (not target.empty())
                {
                    ImGui::SetItemTooltip("Select and centre %s", target.c_str());
                }

                if (severity != Diagnostic::Severity::Info)
                {
                    ImGui::SetCursorScreenPos(ImVec2{ p.x + indent + wrap_w + style.ItemSpacing.x, p.y });
                    std::string const fixed = problem_fix_button(doc, d, registry_);
                    if (not fixed.empty())
                    {
                        log(Diagnostic::Severity::Info, "Fixed: " + fixed);
                    }
                }

                float const glyph = line * 0.9f;
                ui::severity_glyph(ImGui::GetWindowDrawList(), ImVec2{ p.x + glyph * 0.5f, p.y + line * 0.5f }, glyph,
                                   severity);

                ImGui::SetCursorScreenPos(ImVec2{ p.x + indent, p.y });
                ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + wrap_w);
                ImGui::TextUnformatted(d.message.c_str());
                ImGui::PopTextWrapPos();
                if (not where.empty())
                {
                    ImGui::SetCursorScreenPos(ImVec2{ p.x + indent, ImGui::GetCursorScreenPos().y });
                    ui::muted(where.c_str());
                }
                ImGui::PopID();
            }
        }

        ImGui::Spacing();
        if (doc.problems.all().empty())
        {
            ui::muted("No problems.");
        }
        else if (not any_shown)
        {
            ui::muted("All problems are hidden by the severity filter.");
        }
        ImGui::Spacing();
        ui::note("Click a problem to select and centre its node; Fix applies the one obvious fix.");
    }

    void MainWindow::draw_log()
    {
        std::string empty_reason;
        if (log_.entries().empty())
        {
            empty_reason = "The log is empty";
        }
        if (ui::small_button("Copy", ui::Look::plain, empty_reason, "Copy the log to the clipboard"))
        {
            std::string all;
            for (SessionLog::Entry const& entry : log_.entries())
            {
                all += log_line(entry) + "  [" + severity_name(entry.severity) + "]\n";
            }
            ImGui::SetClipboardText(all.c_str());
        }
        ImGui::SameLine();
        if (ui::small_button("Clear", ui::Look::plain, empty_reason))
        {
            log_.clear();
        }
        ImGui::Spacing();

        if (ImGui::BeginChild("##log_lines", ImVec2{ 0.0f, 0.0f }, ImGuiChildFlags_Borders))
        {
            bool const follow = ImGui::GetScrollY() >= ImGui::GetScrollMaxY() - 1.0f;
            if (log_.entries().empty())
            {
                ui::muted("No messages.");
            }
            ImGui::PushTextWrapPos(0.0f);
            for (SessionLog::Entry const& entry : log_.entries())
            {
                ui::Tone tone = ui::Tone::idle;
                ImU32 ink = ui::palette().ink;
                if (entry.severity != Diagnostic::Severity::Info)
                {
                    tone = ui::severity_tone(entry.severity);
                    ink  = ui::tone_colour(tone);
                }
                ui::dot(tone);
                ImGui::SameLine();
                ImGui::PushStyleColor(ImGuiCol_Text, ink);
                ImGui::TextUnformatted(log_line(entry).c_str());
                ImGui::PopStyleColor();
            }
            ImGui::PopTextWrapPos();
            if (follow)
            {
                ImGui::SetScrollHereY(1.0f);
            }
        }
        ImGui::EndChild();
    }
}
