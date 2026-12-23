#include <algorithm>
#include <cstddef>
#include <filesystem>
#include <memory>
#include <stdint.h>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

#include <imgui.h>
#include <portable-file-dialogs.h>

#include "piper/app/external_io.h"
#include "piper/app/live_engine.h"
#include "piper/app/live_timeline.h"
#include "piper/app/main_window.h"
#include "piper/app/probes.h"
#include "piper/app/scalar_type.h"
#include "piper/app/scope_csv.h"
#include "piper/app/ui.h"
#include "piper/app/workspace.h"

namespace piper::studio
{
    std::string MainWindow::run_blocker(Document const& doc) const
    {
        // The errors of the last build may be gone when it is tried again.
        auto const errors = std::ranges::count_if(doc.problems.of(Diagnostic::Severity::Error), [](Diagnostic const& d)
        {
            return d.kind != Diagnostic::Kind::BuildFailed;
        });
        if (errors > 0)
        {
            return "Fix " + severity_count(Diagnostic::Severity::Error, std::size_t(errors)) + " first (Check, F3)";
        }
        for (Node const& node : doc.graph.nodes())
        {
            if (step_registry_.find(node.type) == nullptr)
            {
                return "The studio cannot run '" + node.name + "': no step is built in for type '" + node.type + "'";
            }
        }
        return {};
    }

    bool MainWindow::build_live_engine(Document& doc, char const* failure)
    {
        refresh_probes(doc);
        // Readers point into the engine being replaced.
        doc.scope.readers.clear();
        doc.engine = std::make_unique<piper::engine::Engine>();
        doc.engine->set_name(doc.pipeline_name);
        LiveTimeline const* timeline = &doc.live_timeline;
        doc.engine->set_clock([timeline] { return timeline->time(); });
        doc.live_timeline.restart(wall_now());
        auto const r = doc.engine->build(doc.graph, step_registry_);
        doc.build_problems.clear();
        doc.lint_dirty = true;
        if (not r.ok)
        {
            std::string msg = failure;
            char const* separator = " ";
            for (auto const& d : r.diagnostics)
            {
                msg += separator + d.message;
                separator = "; ";
            }
            log(Diagnostic::Severity::Error, msg);
            doc.build_problems          = build_problems(r, doc.graph);
            doc.build_problems_revision = doc.command_stack.execution_revision();
            stop_live_engine(doc);
            return false;
        }
        // Apply the UI selection over the graph's default profile.
        if (not apply_live_profile(doc))
        {
            return false;
        }
        doc.engine_built_revision = doc.command_stack.execution_revision();
        // Fresh capture: engine state and time restart from scratch.
        std::vector<std::string> channels;
        piper::engine::Engine const& engine = *doc.engine;
        for_each_external(doc.graph, AttributeSpec::Role::ExternalOutput,
                          [&](Node const&, piper::Attribute const& ext)
        {
            with_scalar_type(ext.data_type, [&]<typename T>()
            {
                if (auto const out = engine.output<T>(ext.value))
                {
                    channels.push_back(scope::external_id(ext.value));
                    doc.scope.readers.push_back([value = *out] { return static_cast<double>(*value); });
                }
            });
        });
        std::vector<std::string> stages;
        for (auto const& stage : engine.stages())
        {
            stages.emplace_back(stage.name);
        }
        doc.scope.capture.restart(std::move(channels), std::move(stages));
        for (Probes::Entry const& entry : doc.probes.entries())
        {
            if (not entry.dormant)
            {
                read_probe(doc, entry);
            }
        }
        // Paced from here so a slow build does not start with a catch-up burst.
        doc.live_timeline.resume(wall_now());
        return true;
    }

    void MainWindow::stop_live_engine(Document& doc)
    {
        // Keeps the scope's history so the Live dock and canvas still
        // show the last capture; its readers point into this engine.
        doc.engine_running        = false;
        doc.scope.readers.clear();
        doc.engine.reset();
        doc.engine_built_revision = 0;
        doc.live_timeline.set_paused(false, wall_now());
    }

    bool MainWindow::apply_live_profile(Document& doc)
    {
        if (doc.engine == nullptr)
        {
            return true;
        }
        std::string const failure = activate_profile(*doc.engine, doc.active_profile);
        if (failure.empty())
        {
            return true;
        }
        stop_live_engine(doc);
        log(Diagnostic::Severity::Error,
            "Live engine stopped: profile '" + doc.active_profile + "' failed: " + failure);
        return false;
    }

    void MainWindow::toggle_engine_run(Document& doc)
    {
        if (doc.engine_running)
        {
            stop_live_engine(doc);
            return;
        }
        std::string const blocked = run_blocker(doc);
        if (not blocked.empty())
        {
            log(Diagnostic::Severity::Warning, "Run refused: " + blocked);
            return;
        }
        if (not build_live_engine(doc, "Engine build failed:"))
        {
            return;
        }
        doc.engine_running = true;
        set_workspace(Workspace::Run);
    }

    void MainWindow::tick_engine_live(Document& doc)
    {
        if (not doc.engine_running or doc.engine == nullptr)
        {
            return;
        }
        // Edits that change what runs trigger a rebuild, resetting integrals and filter history.
        if (doc.command_stack.execution_revision() != doc.engine_built_revision)
        {
            if (not build_live_engine(doc, "Live engine rebuild failed, run stopped:"))
            {
                return;
            }
        }

        // Write Live panel values using each external input's declared type.
        for_each_external(doc.graph, AttributeSpec::Role::ExternalInput,
                          [&](Node const&, piper::Attribute const& ext)
        {
            auto const it = doc.live_input.find(ext.value);
            if (it == doc.live_input.end())
            {
                return;
            }
            with_scalar_type(ext.data_type, [&]<typename T>()
            {
                if (auto const in = doc.engine->input<T>(ext.value))
                {
                    **in = live_value_as<T>(it->second);
                }
            });
        });

        LiveTimeline& timeline = doc.live_timeline;
        uint64_t const due = timeline.due_ticks(wall_now());
        for (uint64_t i = 0; i < due; ++i)
        {
            if (std::error_code const error = run_base_tick(*doc.engine, timeline, doc.scope))
            {
                Diagnostic const problem = step_problem(*doc.engine, doc.graph, error);
                log(Diagnostic::Severity::Error, problem.message);
                doc.build_problems          = { problem };
                doc.build_problems_revision = doc.command_stack.execution_revision();
                doc.lint_dirty              = true;
                stop_live_engine(doc);
                return;
            }
        }
    }

    void MainWindow::add_probe(Document& doc, Probe const& probe)
    {
        std::string const name = probe_name(doc.graph, probe);
        std::string const blocker = probe_blocker(doc.graph, probe);
        if (not blocker.empty())
        {
            log(Diagnostic::Severity::Warning, "Cannot probe " + name + ": " + blocker);
            return;
        }
        if (doc.probes.find(probe) != nullptr)
        {
            log(Diagnostic::Severity::Info, name + " is already on the scope");
            return;
        }
        doc.probes.add(doc.graph, probe);
        log(Diagnostic::Severity::Info, "Probed " + name + " on the scope");
        if (doc.engine != nullptr)
        {
            read_probe(doc, *doc.probes.find(probe));
        }
        observe_probes(doc);
        save_probes(doc);
    }

    void MainWindow::observe_probes(Document& doc)
    {
        std::vector<NodeId> nodes;
        for (Probes::Entry const& entry : doc.probes.entries())
        {
            if (not entry.dormant)
            {
                nodes.push_back(entry.probe.node);
            }
        }
        doc.adapter.set_probed_nodes(std::move(nodes));
        doc.adapter.rebuild();
    }

    void MainWindow::remove_probe(Document& doc, Probe const& probe)
    {
        Probes::Entry const* entry = doc.probes.find(probe);
        if (entry == nullptr)
        {
            return;
        }
        std::string const name = entry->name;
        scope::detach(doc.scope.capture, doc.scope.readers, probe_channel_id(probe));
        doc.probes.remove(probe);
        observe_probes(doc);
        log(Diagnostic::Severity::Info, "Removed probe " + name);
        save_probes(doc);
    }

    void MainWindow::read_probe(Document& doc, Probes::Entry const& entry)
    {
        std::string const error = attach_probe(doc.scope.capture, doc.scope.readers, *doc.engine, doc.graph, entry);
        if (not error.empty())
        {
            log(Diagnostic::Severity::Warning, "Probe " + entry.name + " reads nothing: " + error);
        }
    }

    void MainWindow::refresh_probes(Document& doc)
    {
        if (doc.probes_revision == doc.command_stack.revision())
        {
            return;
        }
        doc.probes_revision = doc.command_stack.revision();
        std::vector<Probes::Entry> const changed = doc.probes.refresh(doc.graph);
        for (Probes::Entry const& entry : changed)
        {
            if (entry.dormant)
            {
                scope::detach(doc.scope.capture, doc.scope.readers, probe_channel_id(entry.probe));
                log(Diagnostic::Severity::Info, "Paused probe " + entry.name + ": its pin is gone");
            }
            else
            {
                log(Diagnostic::Severity::Info, "Probe " + entry.name + " is back with its pin");
            }
        }
        if (not changed.empty())
        {
            observe_probes(doc);
        }
    }

    void MainWindow::draw_scope(Document& doc)
    {
        scope_drop_min_ = ImGui::GetWindowPos();
        scope_drop_max_ = ImVec2{ scope_drop_min_.x + ImGui::GetWindowSize().x,
                                  scope_drop_min_.y + ImGui::GetWindowSize().y };
        canvas::PinId const dragged = doc.editor.dragged_output();
        if (dragged != canvas::invalid_pin_id and ImGui::IsMouseHoveringRect(scope_drop_min_, scope_drop_max_, false))
        {
            ProbeTarget const target = probe_at(doc.graph, doc.adapter.pin_id_to_ref(dragged).value_or(PinRef{}));
            std::string text = "Cannot probe: " + target.blocker;
            ui::ToneColours const* tone = &ui::tone_colours(ui::Tone::idle);
            if (target.blocker.empty())
            {
                text = "Drop to probe " + probe_name(doc.graph, *target.probe);
                tone = &ui::tone_colours(ui::Tone::info);
            }
            ImDrawList* fg = ImGui::GetForegroundDrawList();
            fg->AddRectFilled(scope_drop_min_, scope_drop_max_, tone->fill, ui::scaled(6.0f));
            fg->AddRect(scope_drop_min_, scope_drop_max_, tone->border, ui::scaled(6.0f), 0, ui::scaled(2.0f));
            ImVec2 const size = ImGui::CalcTextSize(text.c_str());
            fg->AddText(ImVec2{ 0.5f * (scope_drop_min_.x + scope_drop_max_.x - size.x),
                                0.5f * (scope_drop_min_.y + scope_drop_max_.y - size.y) },
                        ui::palette().ink, text.c_str());
        }
        std::vector<scope::Signal> signals;
        for_each_external(doc.graph, AttributeSpec::Role::ExternalOutput,
                          [&](Node const&, piper::Attribute const& ext)
        {
            with_scalar_type(ext.data_type, [&]<typename T>()
            {
                signals.push_back({ scope::external_id(ext.value), ext.value });
            });
        });
        std::vector<std::string> stages;
        for (auto const& stage : doc.graph.stages())
        {
            stages.push_back(stage.name);
        }
        for (Probes::Entry const& entry : doc.probes.entries())
        {
            if (not entry.dormant)
            {
                signals.push_back({ probe_channel_id(entry.probe), entry.name, true });
            }
        }
        scope::sync_channels(doc.scope, signals);
        bool const acquiring = doc.engine_running and doc.engine != nullptr;
        std::string const closed = scope::draw(doc.scope, stages, acquiring,
                                               [this](Diagnostic::Severity severity, std::string message)
        {
            log(severity, std::move(message));
        });
        if (doc.scope.export_csv)
        {
            export_scope(doc);
        }
        if (closed.empty())
        {
            return;
        }
        if (Probes::Entry const* entry = doc.probes.find_channel(closed))
        {
            remove_probe(doc, Probe{ entry->probe });
            return;
        }
        for (scope::Signal const& signal : signals)
        {
            if (signal.id == closed)
            {
                log(Diagnostic::Severity::Info,
                    signal.label + " is a named external output: it stays a channel while it is named");
            }
        }
    }

    void MainWindow::export_scope(Document const& doc)
    {
        std::filesystem::path const start = std::filesystem::path{ dialog_start_dir(doc.loaded_path) } / "scope.csv";
        std::string const path = pfd::save_file("Export the scope to CSV", start.string(),
                                                { "CSV", "*.csv", "All files", "*" }).result();
        if (path.empty())
        {
            return;
        }
        if (std::error_code const error = scope::save_csv(path, doc.scope))
        {
            log(Diagnostic::Severity::Error, "Could not export the scope to " + path + ": " + error.message());
            return;
        }
        log(Diagnostic::Severity::Info, "Exported the scope to " + path);
    }
}
