#ifndef PIPER_FILE_H
#define PIPER_FILE_H

#include <filesystem>
#include <string>
#include <string_view>
#include <system_error>

#include "piper/errors.h"

namespace piper
{
    result<std::string> read_file(std::filesystem::path const& path);

    enum class Backup { No, Yes };

    // Replaces `path` only once `text` is entirely on disk: on failure the old
    // file and its backup stay as they were. With Backup::Yes, the old file
    // becomes `<path>.bak`.
    std::error_code write_file(std::filesystem::path const& path, std::string_view text, Backup backup = Backup::No);
}

#endif
