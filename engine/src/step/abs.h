#ifndef PIPER_ENGINE_STEPS_ABS_STEP_H
#define PIPER_ENGINE_STEPS_ABS_STEP_H

#include <cmath>
#include <functional>
#include <string>
#include <type_traits>

#include "piper/engine/step.h"
#include "step/wrapping.h"

namespace piper::engine::step
{
    template<typename T>
    class Abs final : public Step
    {
    public:
        static std::string type_name() { return std::string("abs") + type_suffix<T>(); }

        std::error_code declare_io() override
        {
            return first_error({ declare_input("in", in_),
                                 declare_output("out", out_) });
        }

        std::error_code compute(HashedString) override
        {
            T const v = input(in_)->get();
            if constexpr (std::is_floating_point_v<T>)
            {
                out_ = std::fabs(v);
            }
            else if (v < T{0})
            {
                out_ = wrapping<T>(std::minus<>{}, T{0}, v);
            }
            else
            {
                out_ = v;
            }
            return {};
        }

    private:
        InputRef<T> in_;
        T           out_{};
    };
}

#endif
