#ifndef PIPER_APP_AUTOSAVE_H
#define PIPER_APP_AUTOSAVE_H

#include <memory>
#include <string>
#include <system_error>
#include <vector>

#include "piper/app/document.h"

namespace piper::studio
{
    // XDG-aware autosave directory. Empty when neither XDG_DATA_HOME
    // nor HOME is set in the environment.
    std::string autosave_dir();

    // Writes to `doc.autosave_path`, or to a new file when it is empty.
    // Updates `doc.autosave_path` and `doc.last_autosave_at` on success.
    // A failure leaves doc unchanged.
    std::error_code autosave_write(Document& doc);

    // Removes `doc.autosave_path` from disk if non-empty and clears it.
    std::error_code autosave_remove(Document& doc);

    // Held by the studio that owns the autosave at `path`, see lock_file(). Fails
    // only when another one has it: null where the folder does not allow locks.
    result<std::shared_ptr<void>> lock_autosave(std::string const& path);

    // Removes an autosave left behind, unless lock_autosave() fails.
    std::error_code autosave_discard(std::string const& path);

    // The autosaves left behind, e.g. by a crash: no running studio has them.
    std::vector<std::string> scan_autosave_dir();
}

#endif
