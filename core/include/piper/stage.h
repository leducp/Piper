#ifndef PIPER_STAGE_H
#define PIPER_STAGE_H

#include <string>

#include "piper/color.h"

namespace piper
{
    struct Stage
    {
        std::string name;
        // Unset (0): Graph::add_stage picks the next free palette colour.
        rgba        color{};
    };
}

#endif
