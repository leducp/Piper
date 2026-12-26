#ifndef PIPER_APP_SETTINGS_H
#define PIPER_APP_SETTINGS_H

#include <map>
#include <optional>
#include <string>
#include <system_error>
#include <vector>

#include "piper/app/live_timeline.h"

namespace piper::studio
{
    // By file (settings_file_key), then by pipeline name. Saving replaces only
    // the pipelines listed; an empty value removes one.
    template<typename T>
    using PerPipeline = std::map<std::string, std::map<std::string, T>>;

    // Default values are not stored.
    struct PipelineTiming
    {
        nanoseconds                        tick{LiveTimeline::default_tick};
        std::map<std::string, StageTiming> stages;
    };

    struct Settings
    {
        std::optional<std::string>              font_path;
        std::optional<float>                    font_size;
        std::optional<int>                      window_x;
        std::optional<int>                      window_y;
        std::optional<int>                      window_w;
        std::optional<int>                      window_h;
        // Recent files MRU. Most-recent first; capped at ~10 by callers.
        std::optional<std::vector<std::string>> recent_files;
        // Probed pins.
        std::optional<PerPipeline<std::vector<std::string>>> probes;
        std::optional<PerPipeline<PipelineTiming>>           timing;
    };

    // One key per file, however its path was written.
    std::string settings_file_key(std::string const& path);

    // `$variable/piper/name`, else `$HOME<under_home>/piper/name`; empty when neither is set.
    std::string user_path(char const* variable, char const* under_home, char const* name);

    // Path of the user-settings JSON file (XDG-aware). Empty if neither
    // $XDG_CONFIG_HOME nor $HOME is set.
    std::string settings_path();

    // Reads the JSON at `path`. Missing file -> empty Settings; malformed
    // JSON -> empty Settings + a stderr warning.
    Settings load_settings(std::string const& path = settings_path());

    // Why the file at `path` cannot be used: not readable, or not a JSON object.
    // No error when it is missing.
    std::error_code check_settings(std::string const& path = settings_path());

    // Writes the JSON to `path`, keeping what `settings` does not set. A file that
    // check_settings() refuses is first moved to `path`.bad.
    std::error_code save_settings(Settings const& settings, std::string const& path = settings_path());
}

#endif
