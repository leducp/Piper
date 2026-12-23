#include <cerrno>
#include <fstream>
#include <ios>
#include <sstream>

#include "piper/file.h"

namespace piper
{
    result<std::string> read_file(std::filesystem::path const& path)
    {
        std::error_code ec;
        if (not std::filesystem::exists(path, ec))
        {
            return not_found();
        }
        std::ifstream in{ path, std::ios::binary };
        std::ostringstream text;
        text << in.rdbuf();
        if (not in.is_open() or in.bad())
        {
            return std::unexpected(std::make_error_code(std::errc::io_error));
        }
        return text.str();
    }

    std::error_code write_file(std::filesystem::path const& path, std::string_view text, Backup backup)
    {
        // Renaming over a symbolic link would replace the link, not its file.
        std::error_code       ec;
        std::filesystem::path target = std::filesystem::weakly_canonical(path, ec);
        if (ec)
        {
            target = path;
        }
        std::filesystem::path tmp = target;
        tmp += ".tmp";
        std::filesystem::path bak = target;
        bak += ".bak";

        errno = 0;
        std::ofstream out{ tmp, std::ios::binary };
        out << text;
        // A full disk may show only once the buffer is flushed.
        out.close();
        if (not out)
        {
            std::error_code error = std::make_error_code(std::errc::io_error);
            if (errno != 0)
            {
                error.assign(errno, std::generic_category());
            }
            std::filesystem::remove(tmp, ec);
            return error;
        }

        bool const backed_up = backup == Backup::Yes and std::filesystem::exists(target, ec);
        ec.clear();
        if (backed_up)
        {
            std::filesystem::rename(target, bak, ec);
        }
        if (not ec)
        {
            std::filesystem::rename(tmp, target, ec);
            if (not ec)
            {
                return {};
            }
            if (backed_up)
            {
                std::error_code ignored;
                std::filesystem::rename(bak, target, ignored);
            }
        }
        std::error_code ignored;
        std::filesystem::remove(tmp, ignored);
        return ec;
    }
}
