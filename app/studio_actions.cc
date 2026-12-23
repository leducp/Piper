#include <functional>
#include <string>
#include <utility>
#include <vector>

#include "piper/app/main_window.h"
#include "piper/app/palette.h"
#include "piper/app/scope_csv.h"

namespace piper::studio
{
    void MainWindow::open_palette(std::string const& group)
    {
        if (palette_.open and palette_.group == group)
        {
            palette_.closing = true;
            return;
        }
        bool const shown = palette_.open;
        palette_         = PaletteState{};
        palette_.open    = true;
        palette_.opening = not shown;
        palette_.focus   = true;
        palette_.group   = group;
    }

    void MainWindow::run_palette(Document& doc)
    {
        if (palette_.open)
        {
            std::vector<Action> const actions = palette_actions(doc);
            std::function<void()> const run = draw_palette(palette_, actions,
                [this](Diagnostic::Severity severity, std::string message) { log(severity, std::move(message)); });
            if (run)
            {
                run();
            }
        }
    }

    void MainWindow::run_shortcuts()
    {
        // From the last frame: a popup or a field that takes the key still blocked it then.
        std::array<bool, 3> const reachable{ true, canvas_hovered_, active()->scope.hovered };
        for (Action const& action : actions_)
        {
            for (ImGuiKeyChord const chord : action.chords)
            {
                if (chord == 0 or not reachable[std::size_t(action.area)]
                    or not ImGui::Shortcut(chord, ImGuiInputFlags_RouteAlways))
                {
                    continue;
                }
                if (action.reason.empty())
                {
                    action.run();
                }
                else
                {
                    log(Diagnostic::Severity::Info, action.label + ": " + action.reason);
                }
            }
        }
    }

    std::vector<Action> MainWindow::menu_actions(Document& doc)
    {
        std::vector<Action> actions;
        auto const add = [&](std::string id, std::string group, std::string label, std::array<ImGuiKeyChord, 2> chords,
                             std::string reason, std::function<void()> run)
        {
            Action action;
            action.id     = std::move(id);
            action.group  = std::move(group);
            action.label  = std::move(label);
            action.chords = chords;
            action.reason = std::move(reason);
            action.run    = std::move(run);
            actions.push_back(std::move(action));
            return &actions.back();
        };
        Document* d = &doc;

        add("workspace.edit", "workspace", "Edit workspace", { ImGuiKey_F1 }, {},
            [this] { set_workspace(Workspace::Edit); })->checked = workspace_ == Workspace::Edit;
        add("workspace.run", "workspace", "Run workspace", { ImGuiKey_F2 }, {},
            [this] { set_workspace(Workspace::Run); })->checked = workspace_ == Workspace::Run;
        add("workspace.check", "workspace", "Check workspace", { ImGuiKey_F3 }, {},
            [this] { set_workspace(Workspace::Check); })->checked = workspace_ == Workspace::Check;

        std::string run_label = "Run engine";
        std::string run_reason;
        if (doc.engine_running)
        {
            run_label = "Stop engine";
        }
        else
        {
            run_reason = run_blocker(doc);
        }
        add("engine.run", "engine", run_label, {}, run_reason, [this, d] { toggle_engine_run(*d); });

        std::string pause_label = "Pause engine";
        std::string pause_reason;
        std::string step_reason;
        if (not doc.engine_running)
        {
            pause_reason = "The engine is not running";
            step_reason  = pause_reason;
        }
        else if (doc.live_timeline.paused())
        {
            pause_label = "Resume engine";
        }
        else
        {
            step_reason = "Pause the engine first";
        }
        add("engine.pause", "engine", pause_label, { ImGuiKey_F6 }, pause_reason,
            [d] { d->live_timeline.set_paused(not d->live_timeline.paused(), wall_now()); });
        add("engine.step", "engine", "Step one base tick", { ImGuiKey_F10 }, step_reason,
            [d] { d->live_timeline.step(); });

        std::string tab_reason;
        if (documents_.size() < 2)
        {
            tab_reason = "Only one tab is open";
        }
        add("file.new", "file", "New tab", { ImGuiMod_Ctrl | ImGuiKey_T }, {}, [this] { add_untitled_document(); });
        add("file.open", "file", "Open...", {}, {}, [this, d] { open_file(*d); });
        add("file.save", "file", "Save", { ImGuiMod_Ctrl | ImGuiKey_S }, {}, [this, d] { save(*d); });
        add("file.save_as", "file", "Save As...", {}, {}, [this, d] { save_as(*d); });
        add("file.node_types", "file", "Load node types...", {}, {}, [this, d] { load_node_types(*d); });
        add("file.next_tab", "file", "Next tab", { ImGuiMod_Ctrl | ImGuiKey_Tab }, tab_reason,
            [this] { active_doc_idx_ = (active_doc_idx_ + 1) % int(documents_.size()); });
        add("file.close", "file", "Close tab", { ImGuiMod_Ctrl | ImGuiKey_W }, {},
            [this] { request_close(active_doc_idx_); });
        add("file.quit", "file", "Quit", { ImGuiMod_Ctrl | ImGuiKey_Q }, {}, [this] { request_quit(); });

        std::string undo_reason;
        if (not doc.command_stack.can_undo())
        {
            undo_reason = "Nothing to undo";
        }
        std::string redo_reason;
        if (not doc.command_stack.can_redo())
        {
            redo_reason = "Nothing to redo";
        }
        std::string nodes_reason;
        if (doc.editor.selection_ids().empty())
        {
            nodes_reason = "No node or label is selected";
        }
        std::string delete_reason;
        if (doc.editor.selection_ids().empty() and doc.editor.selected_link() == canvas::invalid_link_id)
        {
            delete_reason = "Nothing is selected";
        }
        std::string paste_reason;
        if (clipboard_.nodes.empty() and clipboard_.labels.empty())
        {
            paste_reason = "No node or label was copied";
        }
        add("edit.undo", "edit", "Undo", { ImGuiMod_Ctrl | ImGuiKey_Z }, undo_reason,
            [d] { d->command_stack.undo(d->graph); d->edited(); })->area = KeyArea::canvas;
        add("edit.redo", "edit", "Redo", { ImGuiMod_Ctrl | ImGuiMod_Shift | ImGuiKey_Z, ImGuiMod_Ctrl | ImGuiKey_Y },
            redo_reason, [d] { d->command_stack.redo(d->graph); d->edited(); })->area = KeyArea::canvas;
        add("edit.cut", "edit", "Cut", { ImGuiMod_Ctrl | ImGuiKey_X }, nodes_reason,
            [d] { d->editor.request(canvas::Event::CutRequested); })->area = KeyArea::canvas;
        add("edit.copy", "edit", "Copy", { ImGuiMod_Ctrl | ImGuiKey_C }, nodes_reason,
            [d] { d->editor.request(canvas::Event::CopyRequested); })->area = KeyArea::canvas;
        add("edit.paste", "edit", "Paste", { ImGuiMod_Ctrl | ImGuiKey_V }, paste_reason,
            [d] { d->editor.request(canvas::Event::PasteRequested); })->area = KeyArea::canvas;
        add("edit.duplicate", "edit", "Duplicate", { ImGuiMod_Ctrl | ImGuiKey_D }, nodes_reason,
            [d] { d->editor.request(canvas::Event::DuplicateRequested); })->area = KeyArea::canvas;
        add("edit.delete", "edit", "Delete selection", { ImGuiKey_Delete, ImGuiKey_Backspace }, delete_reason,
            [d] { d->editor.delete_selection(); })->area = KeyArea::canvas;

        std::string const align_reason = arrange_blocker(doc, 2);
        struct Align
        {
            char const* id;
            char const* label;
            AlignMode   mode;
        };
        Align const aligns[] = {
            { "align.left",     "Align left",                 AlignMode::Left    },
            { "align.right",    "Align right",                AlignMode::Right   },
            { "align.top",      "Align top",                  AlignMode::Top     },
            { "align.bottom",   "Align bottom",               AlignMode::Bottom  },
            { "align.centre_h", "Align centres horizontally", AlignMode::CenterH },
            { "align.centre_v", "Align centres vertically",   AlignMode::CenterV },
        };
        for (Align const& a : aligns)
        {
            AlignMode const mode = a.mode;
            add(a.id, "arrange", a.label, {}, align_reason, [this, d, mode] { align_selection(*d, mode); });
        }
        std::string const distribute_reason = arrange_blocker(doc, 3);
        add("distribute.h", "arrange", "Distribute horizontally", {}, distribute_reason,
            [this, d] { distribute_selection(*d, true); });
        add("distribute.v", "arrange", "Distribute vertically", {}, distribute_reason,
            [this, d] { distribute_selection(*d, false); });

        std::string fit_reason;
        if (doc.graph.nodes().empty())
        {
            fit_reason = "Nothing to fit: the pipeline is empty";
        }
        add("view.fit", "view", "Fit view", { ImGuiKey_F }, fit_reason,
            [d] { d->editor.zoom_to_fit(d->editor.selection_ids()); })->area = KeyArea::canvas;
        std::string const inspector_reason = inspector_blocker();
        bool inspector_on = false;
        if (inspector_reason.empty())
        {
            inspector_on = layouts_[std::size_t(workspace_)].inspector_open;
        }
        add("view.inspector", "view", "Inspector", { ImGuiMod_Ctrl | ImGuiKey_B }, inspector_reason,
            [this] { toggle_inspector(); })->checked = inspector_on;
        add("view.snap", "view", "Snap to grid", { ImGuiMod_Ctrl | ImGuiKey_G }, {}, [this] { toggle_snap(); })
            ->checked = canvas_style_.snap_to_grid;
        Action* minimap = add("view.minimap", "view", "Mini-map", { ImGuiKey_M }, {},
                              [this] { minimap_visible_ = not minimap_visible_; });
        minimap->checked = minimap_visible_;
        minimap->area    = KeyArea::canvas;
        add("view.colour_rate", "view", "Colour by rate", {}, {},
            [this] { set_colour_by(ColourBy::rate); })->checked = colour_by_ == ColourBy::rate;
        add("view.colour_type", "view", "Colour by type", {}, {},
            [this] { set_colour_by(ColourBy::type); })->checked = colour_by_ == ColourBy::type;
        add("view.find", "view", "Go to node...", { ImGuiMod_Ctrl | ImGuiKey_F }, {}, [this] { open_palette("go to"); });
        add("view.palette", "view", "Command palette...", { ImGuiMod_Ctrl | ImGuiKey_K }, {},
            [this] { open_palette({}); });
        add("view.font", "view", "Font...", {}, {}, [this] { font_picker_open_ = true; });

        std::string const stage_reason = stages_blocker(doc);
        add("stage.prev", "stage", "Previous stage", { ImGuiMod_Alt | ImGuiKey_LeftArrow }, stage_reason,
            [this, d] { step_stage(*d, -1); });
        add("stage.next", "stage", "Next stage", { ImGuiMod_Alt | ImGuiKey_RightArrow }, stage_reason,
            [this, d] { step_stage(*d, 1); });
        // Stopping the cycle is always allowed.
        std::string cycle_reason;
        if (not stage_cycle_active_)
        {
            cycle_reason = stage_reason;
        }
        add("stage.cycle", "stage", "Cycle stages every 2 s", {}, cycle_reason,
            [this] { toggle_stage_cycle(); })->checked = stage_cycle_active_;

        std::string scope_reason;
        if (workspace_ != Workspace::Run)
        {
            scope_reason = "The scope is in the Run workspace";
        }
        add("scope.reset", "scope", "Reset the scope's view", { ImGuiKey_Escape }, scope_reason,
            [d] { d->scope.capture.reset_view(); })->area = KeyArea::scope;
        add("scope.csv", "scope", "Export the scope to CSV...", {}, scope::csv_blocker(doc.scope.capture),
            [this, d] { export_scope(*d); });

        add("help.shortcuts", "help", "Shortcuts...", {}, {}, [this] { shortcuts_open_ = true; });
        add("help.about", "help", "About Piper...", {}, {}, [this] { about_open_ = true; });
        return actions;
    }

    std::vector<Action> MainWindow::palette_actions(Document& doc)
    {
        std::vector<Action> actions = menu_actions(doc);
        Document* d = &doc;
        auto const add = [&](std::string id, std::string group, std::string label, std::function<void()> run)
        {
            Action action;
            action.id    = std::move(id);
            action.group = std::move(group);
            action.label = std::move(label);
            action.run   = std::move(run);
            actions.push_back(std::move(action));
            return &actions.back();
        };

        for (auto const& profile : doc.graph.profiles())
        {
            std::string const name = profile.name;
            add("profile." + name, "profile", "Activate profile " + name,
                [this, d, name] { select_profile(*d, name); })->checked = name == doc.active_profile;
        }
        std::string const stage_reason = stages_blocker(doc);
        add("stage.all", "stage", "Show all stages", [this, d] { select_stage(*d, {}); })->reason = stage_reason;
        for (auto const& stage : doc.graph.stages())
        {
            std::string const name = stage.name;
            add("stage.show." + name, "stage", "Show stage " + name, [this, d, name] { select_stage(*d, name); })
                ->checked = name == doc.current_stage;
        }

        for (auto const& node : doc.graph.nodes())
        {
            for (auto const& attr : node.attrs)
            {
                if (attr.role != AttributeSpec::Role::Output)
                {
                    continue;
                }
                Probe const probe{ node.id, attr.name };
                std::string const name = node.name + "." + attr.name;
                if (doc.probes.find(probe) != nullptr)
                {
                    add("probe.remove." + name, "probe", "Remove probe " + name,
                        [this, d, probe] { remove_probe(*d, probe); });
                    continue;
                }
                add("probe." + name, "probe", "Probe " + name, [this, d, probe]
                {
                    add_probe(*d, probe);
                    set_workspace(Workspace::Run);
                })->reason = probe_blocker(doc.graph, probe);
            }
        }
        for (auto const& node : doc.graph.nodes())
        {
            NodeId const id = node.id;
            add("goto." + std::to_string(id), "go to", node.name + "  (" + node.type + ")",
                [this, d, id] { select_and_centre(*d, id); });
        }
        for (NodeType const* type : registry_.all())
        {
            add("add." + type->type, "add node", type->type, [this, d, type]
            {
                auto const vp = d->editor.viewport();
                ImVec2 const centre{ vp.origin_screen.x + vp.size_screen.x * 0.5f,
                                     vp.origin_screen.y + vp.size_screen.y * 0.5f };
                add_node_at(*d, *type, d->editor.screen_to_canvas(centre));
            });
        }
        return actions;
    }
}
