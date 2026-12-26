#include <chrono>
#include <filesystem>
#include <string>

#include "piper/app/autosave.h"

#include "piper/app/file_lock.h"
#include "piper/app/settings.h"
#include "piper/file.h"
#include "piper/serialize_v2.h"

namespace piper::studio
{
    constexpr char const* lock_suffix = ".lock";

    std::string autosave_dir()
    {
        return user_path("XDG_DATA_HOME", "/.local/share", "autosave");
    }

    result<std::shared_ptr<void>> lock_autosave(std::string const& path)
    {
        auto lock = lock_file(path + lock_suffix);
        if (not lock and lock.error() != std::errc::device_or_resource_busy)
        {
            return std::shared_ptr<void>{};
        }
        return lock;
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
        auto        lock = doc.autosave_lock;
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
            auto const taken = lock_autosave(path);
            if (not taken)
            {
                return taken.error();
            }
            lock = *taken;
        }
        if (std::error_code const error = write_file(path, v2::serialize(doc.graph, doc.pipeline_name)))
        {
            if (doc.autosave_path.empty())
            {
                std::filesystem::remove(path + lock_suffix, ec);
            }
            return error;
        }
        doc.autosave_path    = path;
        doc.autosave_lock    = lock;
        doc.last_autosave_at = std::chrono::steady_clock::now();
        return {};
    }

    // The lock goes last: until then no other studio takes the file.
    std::error_code remove_autosave(std::string const& path)
    {
        std::error_code ec;
        std::filesystem::remove(path, ec);
        if (not ec)
        {
            std::filesystem::remove(path + lock_suffix, ec);
        }
        return ec;
    }

    std::error_code autosave_remove(Document& doc)
    {
        std::error_code ec;
        if (not doc.autosave_path.empty())
        {
            ec = remove_autosave(doc.autosave_path);
            doc.autosave_path.clear();
            doc.autosave_lock.reset();
        }
        return ec;
    }

    std::error_code autosave_discard(std::string const& path)
    {
        auto const lock = lock_autosave(path);
        if (not lock)
        {
            return lock.error();
        }
        return remove_autosave(path);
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
            if (not entry.is_regular_file() or entry.path().extension() != ".piper")
            {
                continue;
            }
            std::string const path = entry.path().string();
            if (lock_autosave(path))
            {
                out.push_back(path);
            }
        }
        return out;
    }
}
