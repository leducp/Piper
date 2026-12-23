#ifndef PIPER_ENGINE_STEPS_QUANTIZE_STEP_H
#define PIPER_ENGINE_STEPS_QUANTIZE_STEP_H

#include <cmath>
#include <string>

#include "piper/engine/step.h"
#include "step/member.h"

namespace piper::engine::step
{
    // Rounds to the nearest multiple of `step`; step <= 0 passes through.
    template<typename T>
    class Quantize final : public Step
    {
    public:
        static std::string type_name() { return std::string("quantize") + type_suffix<T>(); }

        std::error_code declare_io() override
        {
            return first_error({ declare_input("in", in_),
                                 declare_output("out", out_) });
        }

        std::error_code on_mode_change(HashedString) override
        {
            return load_member(*this, "step", step_);
        }

        std::error_code compute(HashedString) override
        {
            double const in = static_cast<double>(input(in_)->get());
            if (step_ <= 0.0)
            {
                out_ = static_cast<T>(in);
                return {};
            }
            out_ = static_cast<T>(step_ * std::round(in / step_));
            return {};
        }

    private:
        InputRef<T> in_;
        T           out_{};
        double      step_{0.0};
    };
}

#endif
