#ifndef PIPER_ENGINE_STEPS_MEMBER_H
#define PIPER_ENGINE_STEPS_MEMBER_H

#include <stdint.h>
#include <exception>
#include <string>
#include <string_view>
#include <system_error>
#include <type_traits>

#include "piper/engine/errors.h"
#include "piper/engine/step.h"
#include "piper/vec.h"

namespace piper::engine
{
    // Parse a Member string into T. Supported: the scalar widths in
    // piper::BuiltinScalars, plus Vec2<float> / Vec3<float>. Add
    // another branch here when a new built-in T is introduced.
    template<typename T>
    T parse_member_to(std::string const& s)
    {
        if constexpr (std::is_same_v<T, float>)
        {
            return std::stof(s);
        }
        else if constexpr (std::is_same_v<T, double>)
        {
            return std::stod(s);
        }
        else if constexpr (std::is_integral_v<T> and std::is_signed_v<T>)
        {
            return static_cast<T>(std::stoll(s));
        }
        else if constexpr (std::is_integral_v<T> and std::is_unsigned_v<T>)
        {
            // stoull silently wraps a negative literal to a huge value
            // instead of throwing; saturate at 0 so a stray "-1" in a
            // member field cannot publish UINT_MAX.
            std::size_t const first = s.find_first_not_of(" \t\n\r\f\v");
            if (first != std::string::npos and s[first] == '-')
            {
                return T{0};
            }
            return static_cast<T>(std::stoull(s));
        }
        else if constexpr (std::is_same_v<T, piper::Vec2<float>>)
        {
            return piper::parse_vec2f(s);
        }
        else if constexpr (std::is_same_v<T, piper::Vec3<float>>)
        {
            return piper::parse_vec3f(s);
        }
        else
        {
            static_assert(sizeof(T) == 0, "parse_member_to<T>: unsupported T");
        }
    }

    // Parses member `name` of `step` into `out`.
    template<typename T>
    std::error_code load_member(Step const& step, std::string_view name, T& out)
    {
        auto const text = step.member(name);
        if (not text)
        {
            return text.error();
        }
        try
        {
            out = parse_member_to<T>(*text);
        }
        catch (std::exception const&)
        {
            return EngineError::InvalidMember;
        }
        return {};
    }
}

#endif
