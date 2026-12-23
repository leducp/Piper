#ifndef PIPER_ENGINE_STEPS_CAST_STEP_H
#define PIPER_ENGINE_STEPS_CAST_STEP_H

#include <limits>
#include <string>
#include <type_traits>

#include "piper/engine/step.h"

namespace piper::engine::step
{
    // Named by both ends: the destination alone does not identify the
    // conversion once more than two scalar types exist.
    // Floating point to integer truncates and saturates; NaN gives 0.
    template<typename From, typename To>
    class Cast final : public Step
    {
    public:
        static std::string type_name()
        {
            return std::string("cast<") + piper::data_type_string<From>()
                 + "," + piper::data_type_string<To>() + ">";
        }

        std::error_code declare_io() override
        {
            return first_error({ declare_input("in", in_),
                                 declare_output("out", out_) });
        }

        std::error_code compute(HashedString) override
        {
            From const v = input(in_)->get();
            if constexpr (std::is_floating_point_v<From> and std::is_integral_v<To>)
            {
                using Limits = std::numeric_limits<To>;
                if (v >= static_cast<From>(Limits::max()))
                {
                    out_ = Limits::max();
                    return {};
                }
                if (v <= static_cast<From>(Limits::min()))
                {
                    out_ = Limits::min();
                    return {};
                }
                if (v != v)
                {
                    out_ = 0;
                    return {};
                }
            }
            out_ = static_cast<To>(v);
            return {};
        }

    private:
        InputRef<From> in_;
        To             out_{};
    };
}

#endif
