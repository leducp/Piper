#ifndef PIPER_APP_LIVE_ENGINE_H
#define PIPER_APP_LIVE_ENGINE_H

#include <string>
#include <string_view>

#include "piper/engine/engine.h"

namespace piper::studio
{
    // Applies `profile` to a built engine. Returns an empty string on
    // success; otherwise why it failed, and the engine must be rebuilt
    // before it runs that profile.
    std::string activate_profile(piper::engine::Engine& engine, std::string_view profile);
}

#endif
