#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <string>

#include "piper/app/autosave.h"

#include "piper/file.h"
#include "piper/serialize_v2.h"

namespace piper::studio
{
    std::string autosave_dir()
    {
        char const* xdg = std::getenv("XDG_DATA_HOME");
        if (xdg != nullptr and *xdg != '\0')
        {
            return std::string(xdg) + "/piper/autosave";
        }
        char const* home = std::getenv("HOME");
        if (home != nullptr and *home != '\0')
        {
            return std::string(home) + "/.local/share/piper/autosave";
        }
        return std::string{};
    }

    std::error_code autosave_write(Document& doc)
    {
        std::string const dir = autosave_dir();
        if (dir.empty())
        {
            return std::make_error_code(std::errc::no_such_file_or_directory);
        }
        std::error_code ec;
        std::filesystem::create_directories(dir, ec);
        if (ec)
        {
            return ec;
        }
        std::string path = doc.autosave_path;
        if (path.empty())
        {
            // Unique among running editors and the files waiting for recovery.
            auto stamp = std::chrono::system_clock::now().time_since_epoch().count();
            do
            {
                path = dir + "/session-" + std::to_string(stamp) + "-" + std::to_string(doc.session_id) + ".piper";
                ++stamp;
            }
            while (std::filesystem::exists(path, ec));
        }
        if (std::error_code const error = write_file(path, v2::serialize(doc.graph, doc.pipeline_name)))
        {
            return error;
        }
        doc.autosave_path    = path;
        doc.last_autosave_at = std::chrono::steady_clock::now();
        return {};
    }

    std::error_code autosave_remove(Document& doc)
    {
        std::error_code ec;
        if (not doc.autosave_path.empty())
        {
            std::filesystem::remove(doc.autosave_path, ec);
            doc.autosave_path.clear();
        }
        return ec;
    }

    std::vector<std::string> scan_autosave_dir()
    {
        std::vector<std::string> out;
        std::string const dir = autosave_dir();
        if (dir.empty())
        {
            return out;
        }
        std::error_code ec;
        if (not std::filesystem::is_directory(dir, ec))
        {
            return out;
        }
        for (auto const& entry : std::filesystem::directory_iterator(dir, ec))
        {
            if (entry.is_regular_file() and entry.path().extension() == ".piper")
            {
                out.push_back(entry.path().string());
            }
        }
        return out;
    }
}
