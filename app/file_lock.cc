#include "piper/app/file_lock.h"

#if defined(_WIN32)
#include <filesystem>
#include <windows.h>
#else
#include <cerrno>
#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>
#endif

namespace piper::studio
{
#if defined(_WIN32)
    result<std::shared_ptr<void>> lock_file(std::string const& path)
    {
        // Sharing only deletion refuses a second open.
        HANDLE const file = CreateFileW(std::filesystem::path(path).c_str(), GENERIC_READ | GENERIC_WRITE,
                                        FILE_SHARE_DELETE, nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (file == INVALID_HANDLE_VALUE)
        {
            DWORD const error = GetLastError();
            if (error == ERROR_SHARING_VIOLATION)
            {
                return std::unexpected(std::make_error_code(std::errc::device_or_resource_busy));
            }
            return std::unexpected(std::error_code(int(error), std::system_category()));
        }
        return std::shared_ptr<void>(file, CloseHandle);
    }
#else
    result<std::shared_ptr<void>> lock_file(std::string const& path)
    {
        int const file = open(path.c_str(), O_RDWR | O_CREAT | O_CLOEXEC, 0600);
        if (file < 0)
        {
            return std::unexpected(std::error_code(errno, std::generic_category()));
        }
        // Not fcntl(): its locks do not exclude the process that holds them.
        if (flock(file, LOCK_EX | LOCK_NB) != 0)
        {
            std::error_code error(errno, std::generic_category());
            close(file);
            if (error == std::errc::operation_would_block)
            {
                error = std::make_error_code(std::errc::device_or_resource_busy);
            }
            return std::unexpected(error);
        }
        return std::shared_ptr<void>(nullptr, [file](void*) { close(file); });
    }
#endif
}
