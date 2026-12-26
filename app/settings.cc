#include <cstdio>
#include <cstdlib>
#include <filesystem>

#include <nlohmann/json.hpp>

#include "piper/app/settings.h"
#include "piper/file.h"

namespace piper::studio
{
    std::string user_path(char const* variable, char const* under_home, char const* name)
    {
        char const* folder = std::getenv(variable);
        if (folder != nullptr and *folder != '\0')
        {
            return std::string(folder) + "/piper/" + name;
        }
        char const* home = std::getenv("HOME");
        if (home != nullptr and *home != '\0')
        {
            return std::string(home) + under_home + "/piper/" + name;
        }
        return {};
    }

    std::string settings_path()
    {
        return user_path("XDG_CONFIG_HOME", "/.config", "settings.json");
    }

    std::string settings_file_key(std::string const& path)
    {
        std::error_code ec;
        std::filesystem::path const absolute = std::filesystem::absolute(path, ec);
        if (ec)
        {
            return path;
        }
        std::filesystem::path const canonical = std::filesystem::weakly_canonical(absolute, ec);
        if (ec)
        {
            return absolute.lexically_normal().string();
        }
        return canonical.string();
    }

    void to_json(nlohmann::json& json, StageTiming const& timing)
    {
        json = { { "period", timing.period }, { "jitter", timing.jitter } };
    }

    void from_json(nlohmann::json const& json, StageTiming& timing)
    {
        json.at("period").get_to(timing.period);
        json.at("jitter").get_to(timing.jitter);
    }

    void to_json(nlohmann::json& json, PipelineTiming const& timing)
    {
        json = nlohmann::json::object();
        if (timing.tick != LiveTimeline::default_tick)
        {
            json["tick_ns"] = timing.tick.count();
        }
        if (not timing.stages.empty())
        {
            json["stages"] = timing.stages;
        }
    }

    void from_json(nlohmann::json const& json, PipelineTiming& timing)
    {
        timing.tick   = nanoseconds{ json.value("tick_ns", timing.tick.count()) };
        timing.stages = json.value("stages", timing.stages);
    }

    template<typename T>
    void merge_pipelines(nlohmann::json& all, PerPipeline<T> const& files)
    {
        if (not all.is_object())
        {
            all = nlohmann::json::object();
        }
        for (auto const& [file, pipelines] : files)
        {
            nlohmann::json& saved = all[file];
            if (not saved.is_object())
            {
                saved = nlohmann::json::object();
            }
            for (auto const& [pipeline, value] : pipelines)
            {
                saved[pipeline] = value;
                if (saved[pipeline].empty())
                {
                    saved.erase(pipeline);
                }
            }
            if (saved.empty())
            {
                all.erase(file);
            }
        }
    }

    Settings load_settings(std::string const& path)
    {
        Settings out;
        result<std::string> const text = read_file(path);
        if (not text)
        {
            return out;
        }
        try
        {
            auto const doc = nlohmann::json::parse(*text);
            auto const read_int = [&](char const* key, std::optional<int>& value)
            {
                if (auto it = doc.find(key); it != doc.end() and it->is_number_integer())
                {
                    value = it->get<int>();
                }
            };
            if (auto it = doc.find("font_path"); it != doc.end() and it->is_string())
            {
                out.font_path = it->get<std::string>();
            }
            if (auto it = doc.find("font_size"); it != doc.end() and it->is_number())
            {
                out.font_size = it->get<float>();
            }
            read_int("window_x", out.window_x);
            read_int("window_y", out.window_y);
            read_int("window_w", out.window_w);
            read_int("window_h", out.window_h);
            if (auto it = doc.find("recent_files"); it != doc.end() and it->is_array())
            {
                std::vector<std::string> v;
                for (auto const& entry : *it)
                {
                    if (entry.is_string())
                    {
                        v.push_back(entry.get<std::string>());
                    }
                }
                out.recent_files = std::move(v);
            }
            if (auto it = doc.find("probes"); it != doc.end() and it->is_object())
            {
                PerPipeline<std::vector<std::string>> probes;
                for (auto const& [file, pipelines] : it->items())
                {
                    if (not pipelines.is_object())
                    {
                        continue;
                    }
                    for (auto const& [pipeline, pins] : pipelines.items())
                    {
                        if (not pins.is_array())
                        {
                            continue;
                        }
                        for (auto const& pin : pins)
                        {
                            if (pin.is_string())
                            {
                                probes[file][pipeline].push_back(pin.get<std::string>());
                            }
                        }
                    }
                }
                out.probes = std::move(probes);
            }
            if (auto it = doc.find("timing"); it != doc.end())
            {
                out.timing = it->get<PerPipeline<PipelineTiming>>();
            }
        }
        catch (std::exception const& e)
        {
            std::fprintf(stderr, "settings: parse failed (%s)\n", e.what());
        }
        return out;
    }

    std::error_code check_settings(std::string const& path)
    {
        result<std::string> const text = read_file(path);
        if (not text)
        {
            if (text.error() == std::errc::no_such_file_or_directory)
            {
                return {};
            }
            return text.error();
        }
        if (not nlohmann::json::parse(*text, nullptr, false).is_object())
        {
            return std::make_error_code(std::errc::invalid_argument);
        }
        return {};
    }

    std::error_code save_settings(Settings const& s, std::string const& path)
    {
        if (path.empty())
        {
            return std::make_error_code(std::errc::no_such_file_or_directory);
        }
        std::error_code ec;
        std::filesystem::create_directories(
            std::filesystem::path(path).parent_path(), ec);
        if (ec)
        {
            return ec;
        }

        if (check_settings(path))
        {
            std::filesystem::rename(path, path + ".bad", ec);
            if (ec)
            {
                return ec;
            }
        }

        nlohmann::json doc = nlohmann::json::object();
        // Read-modify-write so partial saves don't clobber other keys.
        if (result<std::string> const existing = read_file(path))
        {
            doc = nlohmann::json::parse(*existing);
        }

        if (s.font_path.has_value())
        {
            doc["font_path"] = *s.font_path;
        }
        if (s.font_size.has_value())
        {
            doc["font_size"] = *s.font_size;
        }
        if (s.window_x.has_value()) { doc["window_x"] = *s.window_x; }
        if (s.window_y.has_value()) { doc["window_y"] = *s.window_y; }
        if (s.window_w.has_value()) { doc["window_w"] = *s.window_w; }
        if (s.window_h.has_value()) { doc["window_h"] = *s.window_h; }
        if (s.recent_files.has_value())
        {
            doc["recent_files"] = *s.recent_files;
        }
        if (s.probes.has_value())
        {
            merge_pipelines(doc["probes"], *s.probes);
        }
        if (s.timing.has_value())
        {
            merge_pipelines(doc["timing"], *s.timing);
        }

        // A path may hold bytes that are not UTF-8.
        return write_file(path, doc.dump(2, ' ', false, nlohmann::json::error_handler_t::replace) + '\n');
    }
}
