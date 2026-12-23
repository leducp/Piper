#ifndef PIPER_ENGINE_STEPS_CLAMP_STEP_H
#define PIPER_ENGINE_STEPS_CLAMP_STEP_H

#include <string>

#include "piper/engine/step.h"
#include "step/member.h"

namespace piper::engine::step
{
    // Saturates `in` to the closed range [min, max], using member bounds.
    template<typename T>
    class Clamp final : public Step
    {
    public:
        static std::string type_name() { return std::string("clamp") + type_suffix<T>(); }

        std::error_code declare_io() override
        {
            return first_error({ declare_input("in", in_),
                                 declare_output("out", out_) });
        }

        std::error_code on_mode_change(HashedString) override
        {
            if (std::error_code const error = first_error({ load_member(*this, "min", min_),
                                                            load_member(*this, "max", max_) }))
            {
                return error;
            }
            if (min_ > max_)
            {
                return invalid_member("min");
            }
            return {};
        }

        std::error_code compute(HashedString) override
        {
            T const v = input(in_)->get();
            if (v < min_)
            {
                out_ = min_;
            }
            else if (v > max_)
            {
                out_ = max_;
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
        T           min_{};
        T           max_{};
    };
}

#endif
