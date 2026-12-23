#ifndef PIPER_APP_SETTINGS_H
#define PIPER_APP_SETTINGS_H

#include <map>
#include <optional>
#include <string>
#include <vector>

namespace piper::studio
{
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
        // Probed pins by file (settings_file_key), then by pipeline name.
        // Saving replaces only the pipelines listed; an empty list removes one.
        using PipelineProbes = std::map<std::string, std::vector<std::string>>;
        std::optional<std::map<std::string, PipelineProbes>> probes;
    };

    // One key per file, however its path was written.
    std::string settings_file_key(std::string const& path);

    // Path of the user-settings JSON file (XDG-aware). Empty if neither
    // $XDG_CONFIG_HOME nor $HOME is set.
    std::string settings_path();

    // Reads the JSON at `path`. Missing file -> empty Settings; malformed
    // JSON -> empty Settings + a stderr warning.
    Settings load_settings(std::string const& path = settings_path());

    // Writes the JSON to `path`. Best-effort: failures log to
    // stderr but do not throw.
    void save_settings(Settings const& settings, std::string const& path = settings_path());
}

#endif
