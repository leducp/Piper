#ifndef PIPER_RGBA_IO_H
#define PIPER_RGBA_IO_H

#include <string>
#include <string_view>

#include "piper/color.h"
#include "piper/errors.h"

namespace piper
{
    // Accepts "#RRGGBBAA" (alpha mandatory, case-insensitive), else std::errc::invalid_argument.
    result<rgba> parse_rgba(std::string_view s);

    // Emits "#RRGGBBAA" upper-case.
    std::string format_rgba(rgba c);
}

#endif
