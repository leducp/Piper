#ifndef PIPER_ENGINE_STEPS_WRAPPING_H
#define PIPER_ENGINE_STEPS_WRAPPING_H

#include <type_traits>

namespace piper::engine::step
{
    // op(a, b), modulo 2^N for integers: signed overflow, and uint16_t
    // products promoted to int, are undefined otherwise.
    template<typename T, typename Op>
    T wrapping(Op op, T const& a, T const& b)
    {
        if constexpr (std::is_integral_v<T>)
        {
            using U = std::common_type_t<unsigned int, std::make_unsigned_t<T>>;
            return static_cast<T>(op(static_cast<U>(a), static_cast<U>(b)));
        }
        else
        {
            return op(a, b);
        }
    }
}

#endif
