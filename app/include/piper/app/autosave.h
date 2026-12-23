#ifndef PIPER_APP_AUTOSAVE_H
#define PIPER_APP_AUTOSAVE_H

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

    // Returns the list of `.piper` files currently sitting in the
    // autosave directory (typically leftover from a previous session
    // that crashed before they could be cleaned up).
    std::vector<std::string> scan_autosave_dir();
}

#endif
