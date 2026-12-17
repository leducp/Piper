#ifndef PIPER_APP_SCALAR_TYPE_H
#define PIPER_APP_SCALAR_TYPE_H

#include <string_view>
#include <utility>

#include "piper/builtin_types.h"

namespace piper::studio
{
    // Invokes fn.template operator()<T>() for the builtin scalar whose
    // canonical tag is `tag`, so a pin type read off a Node at runtime
    // reaches the correctly-typed Engine::input<T> / Step::output<T>.
    // Returns false when no builtin scalar carries that tag.
    template<typename Fn, typename... Ts>
    bool with_scalar_type(std::string_view tag, Fn&& fn, piper::TypeList<Ts...>)
    {
        bool matched = false;
        auto const try_one = [&]<typename T>()
        {
            if (not matched and tag == piper::data_type_string<T>())
            {
                matched = true;
                fn.template operator()<T>();
            }
        };
        (try_one.template operator()<Ts>(), ...);
        return matched;
    }

    template<typename Fn>
    bool with_scalar_type(std::string_view tag, Fn&& fn)
    {
        return with_scalar_type(tag, std::forward<Fn>(fn), piper::BuiltinScalars{});
    }
}

#endif
