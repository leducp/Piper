#ifndef PIPER_ENGINE_STEPS_QUANTIZE_STEP_H
#define PIPER_ENGINE_STEPS_QUANTIZE_STEP_H

#include <cmath>
#include <string>

#include "piper/engine/step.h"

namespace piper::engine::step
{
    // Rounds to the nearest multiple of `step`; step <= 0 passes through.
    template<typename T>
    class Quantize final : public Step
    {
    public:
        static std::string type_name() { return std::string("quantize") + type_suffix<T>(); }

        void declare_io() override
        {
            in_ = declare_input<T>("in");
            declare_output<T>("out", out_);
        }

        void on_mode_change(HashedString) override
        {
            step_ = std::stod(member("step"));
        }

        void compute(HashedString) override
        {
            double const in = static_cast<double>(input(in_));
            if (step_ <= 0.0)
            {
                out_ = static_cast<T>(in);
                return;
            }
            out_ = static_cast<T>(step_ * std::round(in / step_));
        }

    private:
        InputRef<T> in_;
        T           out_{};
        double      step_{0.0};
    };
}

#endif
