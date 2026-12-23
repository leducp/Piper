#ifndef PIPER_ENGINE_STEPS_MEMBER_H
#define PIPER_ENGINE_STEPS_MEMBER_H

#include <array>
#include <charconv>
#include <cmath>
#include <limits>
#include <locale>
#include <sstream>
#include <string>
#include <string_view>
#include <system_error>
#include <type_traits>

#include "piper/engine/errors.h"
#include "piper/engine/step.h"
#include "piper/vec.h"

namespace piper::engine
{
    // The whole text must be one value that fits T, blanks around it aside,
    // written the same way in every locale.
    template<typename T>
    result<T> parse_scalar(std::string_view text)
    {
        constexpr std::string_view blanks = " \t\n\r\f\v";
        auto const first = text.find_first_not_of(blanks);
        if (first == std::string_view::npos)
        {
            return std::unexpected(EngineError::InvalidMember);
        }
        text = text.substr(first, text.find_last_not_of(blanks) - first + 1);

        T value{};
        if constexpr (std::is_same_v<T, bool>)
        {
            value = (text == "true" or text == "1");
            if (not value and text != "false" and text != "0")
            {
                return std::unexpected(EngineError::InvalidMember);
            }
        }
        else if constexpr (std::is_integral_v<T>)
        {
            if (text.starts_with('+') and not text.starts_with("+-"))
            {
                text.remove_prefix(1);
            }
            char const* const end = text.data() + text.size();
            auto const parsed = std::from_chars(text.data(), end, value);
            if (parsed.ec != std::errc{} or parsed.ptr != end)
            {
                return std::unexpected(EngineError::InvalidMember);
            }
        }
        else
        {
            static_assert(std::is_floating_point_v<T>, "parse_scalar<T>: unsupported T");
            if (text == "inf")
            {
                return std::numeric_limits<T>::infinity();
            }
            if (text == "-inf")
            {
                return -std::numeric_limits<T>::infinity();
            }
            std::istringstream stream{ std::string(text) };
            stream.imbue(std::locale::classic());
            stream >> value;
            if (stream.fail() or not stream.eof() or std::isnan(value))
            {
                return std::unexpected(EngineError::InvalidMember);
            }
        }
        return value;
    }

    // "x,y" or "x,y,z".
    template<std::size_t N>
    result<std::array<float, N>> parse_components(std::string_view text)
    {
        std::array<float, N> values{};
        for (std::size_t i = 0; i < N; ++i)
        {
            auto const comma = text.find(',');
            bool const last  = (i + 1 == N);
            if (last != (comma == std::string_view::npos))
            {
                return std::unexpected(EngineError::InvalidMember);
            }
            auto const value = parse_scalar<float>(text.substr(0, comma));
            if (not value)
            {
                return std::unexpected(value.error());
            }
            values[i] = *value;
            if (not last)
            {
                text.remove_prefix(comma + 1);
            }
        }
        return values;
    }

    template<typename T>
    result<T> parse_member(std::string_view text)
    {
        if constexpr (std::is_same_v<T, piper::Vec2<float>>)
        {
            return parse_components<2>(text).transform([](auto const& v) { return T{ v[0], v[1] }; });
        }
        else if constexpr (std::is_same_v<T, piper::Vec3<float>>)
        {
            return parse_components<3>(text).transform([](auto const& v) { return T{ v[0], v[1], v[2] }; });
        }
        else
        {
            return parse_scalar<T>(text);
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
        auto const value = parse_member<T>(text->get());
        if (not value)
        {
            return step.invalid_member(name);
        }
        out = *value;
        return {};
    }
}

#endif
