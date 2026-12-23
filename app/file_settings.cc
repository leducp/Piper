#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "piper/app/main_window.h"
#include "piper/app/settings.h"

namespace piper::studio
{
    template<typename T>
    T const* find_pipeline(std::optional<PerPipeline<T>> const& saved, Document const& doc)
    {
        if (not saved.has_value())
        {
            return nullptr;
        }
        auto const file = saved->find(settings_file_key(doc.loaded_path));
        if (file == saved->end())
        {
            return nullptr;
        }
        auto const it = file->second.find(doc.pipeline_name);
        if (it == file->second.end())
        {
            return nullptr;
        }
        return &it->second;
    }

    void MainWindow::save_probes(Document const& doc)
    {
        if (doc.loaded_path.empty())
        {
            return;
        }
        std::vector<std::string> pins;
        for (Probes::Entry const& entry : doc.probes.entries())
        {
            pins.push_back(probe_text(entry.probe));
        }
        Settings s;
        s.probes.emplace();
        (*s.probes)[settings_file_key(doc.loaded_path)][doc.pipeline_name] = std::move(pins);
        save_settings(s);
    }

    void MainWindow::save_timing(Document const& doc)
    {
        if (doc.loaded_path.empty())
        {
            return;
        }
        PipelineTiming timing{ doc.live_timeline.tick_period(), doc.live_timeline.timings() };
        // Until the graph is saved, the file may still hold a stage removed from it.
        if (not doc.dirty)
        {
            std::erase_if(timing.stages, [&](auto const& s) { return find_stage(doc.graph, s.first) == nullptr; });
        }
        Settings s;
        s.timing.emplace();
        (*s.timing)[settings_file_key(doc.loaded_path)][doc.pipeline_name] = std::move(timing);
        save_settings(s);
    }

    void MainWindow::restore_file_settings(Document& doc)
    {
        doc.probes        = Probes{};
        doc.live_timeline = LiveTimeline{};
        Settings const settings = load_settings();
        if (std::vector<std::string> const* pins = find_pipeline(settings.probes, doc))
        {
            for (std::string const& text : *pins)
            {
                std::optional<Probe> const probe = probe_from_text(text);
                if (not probe.has_value() or not doc.probes.add(doc.graph, *probe))
                {
                    log(Diagnostic::Severity::Info, "Dropped a saved probe that no longer matches an output: " + text);
                }
            }
        }
        observe_probes(doc);
        PipelineTiming const* timing = find_pipeline(settings.timing, doc);
        if (timing == nullptr)
        {
            return;
        }
        doc.live_timeline.set_tick_period(timing->tick, wall_now());
        for (auto const& [stage, saved] : timing->stages)
        {
            if (find_stage(doc.graph, stage) == nullptr)
            {
                log(Diagnostic::Severity::Info, "Dropped the saved timing of stage '" + stage + "': it is gone");
                continue;
            }
            doc.live_timeline.set_timing(stage, saved);
        }
    }
}
