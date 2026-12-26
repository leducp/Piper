#ifndef PIPER_APP_FILE_LOCK_H
#define PIPER_APP_FILE_LOCK_H

#include <memory>
#include <string>

#include "piper/errors.h"

namespace piper::studio
{
    // Locks the file at `path`, created when missing. The system frees the lock
    // when the last copy of the pointer goes or the process ends, even in a crash.
    // std::errc::device_or_resource_busy when it is locked already.
    result<std::shared_ptr<void>> lock_file(std::string const& path);
}

#endif
