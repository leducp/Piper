#ifndef PIPER_APP_SCOPE_CSV_H
#define PIPER_APP_SCOPE_CSV_H

#include <ostream>
#include <string>
#include <system_error>

#include "piper/app/scope.h"

namespace piper::studio::scope
{
    // Why there is nothing to export; empty when there is.
    std::string csv_blocker(Capture const& capture);

    // One row per base tick: the time in seconds, the shown channels, then 0 or 1
    // for each stage that ran. The picture when stopped, else the whole history.
    // A channel reads "nan" before it joined the run.
    void write_csv(std::ostream& out, Scope const& scope);
    std::error_code save_csv(std::string const& path, Scope const& scope);
}

#endif
