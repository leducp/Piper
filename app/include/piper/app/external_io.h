#ifndef PIPER_APP_EXTERNAL_IO_H
#define PIPER_APP_EXTERNAL_IO_H

#include <limits>
#include <stdint.h>
#include <type_traits>

#include "piper/app/document.h"
#include "piper/attribute.h"
#include "piper/graph.h"

namespace piper::studio
{
    // Visit named external I/O attributes of the requested role.
    template<typename Fn>
    void for_each_external(piper::Graph const& graph, AttributeSpec::Role role, Fn&& fn)
    {
        for (auto const& n : graph.nodes())
        {
            for (auto const& a : n.attrs)
            {
                if (a.role == role and not a.value.empty())
                {
                    fn(n, a);
                }
            }
        }
    }

    // Reads back the slider field that carries T, saturating rather
    // than wrapping so a stored value from a wider sibling type cannot
    // reappear as garbage after the user retypes a pin.
    template<typename T>
    T live_value_as(LiveInputValue const& v)
    {
        if constexpr (std::is_floating_point_v<T>)
        {
            return static_cast<T>(v.as_double);
        }
        else if constexpr (std::is_signed_v<T>)
        {
            int64_t const lo = static_cast<int64_t>(std::numeric_limits<T>::min());
            int64_t const hi = static_cast<int64_t>(std::numeric_limits<T>::max());
            if (v.as_signed < lo) { return std::numeric_limits<T>::min(); }
            if (v.as_signed > hi) { return std::numeric_limits<T>::max(); }
            return static_cast<T>(v.as_signed);
        }
        else
        {
            uint64_t const hi = static_cast<uint64_t>(std::numeric_limits<T>::max());
            if (v.as_unsigned > hi) { return std::numeric_limits<T>::max(); }
            return static_cast<T>(v.as_unsigned);
        }
    }
}

#endif
