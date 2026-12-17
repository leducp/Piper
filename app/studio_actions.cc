#include <string>
#include <vector>

#include "piper/app/main_window.h"
#include "piper/app/palette.h"

namespace piper::studio
{
    void MainWindow::undo(Document& doc)
    {
        if (not doc.command_stack.can_undo())
        {
            return;
        }
        doc.command_stack.undo(doc.graph);
        doc.dirty      = true;
        doc.lint_dirty = true;
        doc.adapter.rebuild();
    }

    void MainWindow::redo(Document& doc)
    {
        if (not doc.command_stack.can_redo())
        {
            return;
        }
        doc.command_stack.redo(doc.graph);
        doc.dirty      = true;
        doc.lint_dirty = true;
        doc.adapter.rebuild();
    }

    void MainWindow::open_find()
    {
        find_open_     = true;
        find_focus_    = true;
        find_buf_.clear();
        find_selected_ = 0;
    }

    void MainWindow::toggle_palette()
    {
        if (palette_.open)
        {
            palette_.closing = true;
            return;
        }
        palette_.open     = true;
        palette_.opening  = true;
        palette_.query.clear();
        palette_.selected = 0;
    }

    std::vector<Action> MainWindow::menu_actions(Document& doc)
    {
        std::vector<Action> actions;
        auto const add = [&](std::string id, std::string group, std::string label, std::string shortcut,
                             std::string reason, std::function<void()> run)
        {
            Action action;
            action.id       = std::move(id);
            action.group    = std::move(group);
            action.label    = std::move(label);
            action.shortcut = std::move(shortcut);
            action.reason   = std::move(reason);
            action.run      = std::move(run);
            actions.push_back(std::move(action));
            return &actions.back();
        };
        Document* d = &doc;

        add("workspace.edit", "workspace", "Edit workspace", "F1", {},
            [this] { set_workspace(Workspace::Edit); })->checked = workspace_ == Workspace::Edit;
        add("workspace.run", "workspace", "Run workspace", "F2", {},
            [this] { set_workspace(Workspace::Run); })->checked = workspace_ == Workspace::Run;
        add("workspace.check", "workspace", "Check workspace", "F3", {},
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

        add("file.new", "file", "New tab", "Ctrl+T", {}, [this] { add_untitled_document(); });
        add("file.save", "file", "Save", "Ctrl+S", {}, [this, d] { save(*d); });
        add("file.close", "file", "Close tab", "Ctrl+W", {}, [this] { request_close(active_doc_idx_); });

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
        add("edit.undo", "edit", "Undo", "Ctrl+Z", undo_reason, [this, d] { undo(*d); });
        add("edit.redo", "edit", "Redo", "Ctrl+Shift+Z", redo_reason, [this, d] { redo(*d); });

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
        add("view.fit", "view", "Fit view", "F", fit_reason,
            [d] { d->editor.zoom_to_fit(d->editor.selection_ids()); });
        std::string const inspector_reason = inspector_blocker();
        bool inspector_on = false;
        if (inspector_reason.empty())
        {
            inspector_on = layouts_[std::size_t(workspace_)].inspector_open;
        }
        add("view.inspector", "view", "Inspector", "Ctrl+B", inspector_reason,
            [this] { toggle_inspector(); })->checked = inspector_on;
        add("view.snap", "view", "Snap to grid", "Ctrl+G", {}, [this] { toggle_snap(); })->checked =
            canvas_style_.snap_to_grid;
        add("view.minimap", "view", "Mini-map", "M", {},
            [this] { minimap_visible_ = not minimap_visible_; })->checked = minimap_visible_;
        add("view.colour_rate", "view", "Colour by rate", {}, {},
            [this] { set_colour_by(ColourBy::rate); })->checked = colour_by_ == ColourBy::rate;
        add("view.colour_type", "view", "Colour by type", {}, {},
            [this] { set_colour_by(ColourBy::type); })->checked = colour_by_ == ColourBy::type;
        add("view.find", "view", "Find node...", "Ctrl+F", {}, [this] { open_find(); });
        add("view.palette", "view", "Command palette...", "Ctrl+K", {}, [this] { toggle_palette(); });

        std::string const stage_reason = stages_blocker(doc);
        add("stage.next", "stage", "Next stage", "Alt+Right", stage_reason, [this, d] { goto_next_stage(*d); });
        add("stage.prev", "stage", "Previous stage", "Alt+Left", stage_reason, [this, d] { goto_prev_stage(*d); });
        std::string cycle_reason;
        if (not stage_cycle_active_)
        {
            cycle_reason = stage_reason;
        }
        add("stage.cycle", "stage", "Cycle stages every 2 s", {}, cycle_reason,
            [this] { toggle_stage_cycle(); })->checked = stage_cycle_active_;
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
                Probe const probe{ node.id, attr.name };
                if (attr.role != AttributeSpec::Role::Output or not probe_blocker(doc.graph, probe).empty())
                {
                    continue;
                }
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
                });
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
