#ifndef PIPER_ENGINE_STEPS_LOW_PASS_STEP_H
#define PIPER_ENGINE_STEPS_LOW_PASS_STEP_H

#include <numbers>
#include <string>

#include "piper/engine/step.h"
#include "step/member.h"

namespace piper::engine::step
{
    template<typename T>
    class LowPass final : public Step
    {
    public:
        static std::string type_name() { return std::string("low_pass") + type_suffix<T>(); }

        std::error_code declare_io() override
        {
            return first_error({ declare_input("in", in_),
                                 declare_input("dt_in", dt_in_, /*optional=*/true),
                                 declare_output("out", out_) });
        }

        std::error_code on_mode_change(HashedString) override
        {
            return first_error({ load_member(*this, "cutoff", cutoff_),
                                 load_member(*this, "dt", dt_member_) });
        }

        std::error_code compute(HashedString) override
        {
            T const in         = input(in_)->get();
            double const dt    = resolve_dt(dt_in_, dt_member_);
            double const tau   = 1.0 / (2.0 * std::numbers::pi_v<double> * cutoff_);
            double const alpha = dt / (tau + dt);
            double const next  = static_cast<double>(out_)
                               + alpha * (static_cast<double>(in) - static_cast<double>(out_));
            out_ = static_cast<T>(next);
            return {};
        }

    private:
        InputRef<T> in_;
        InputRef<T> dt_in_;
        T           out_{};
        double      cutoff_{10.0};
        double      dt_member_{0.001};
    };
}

#endif
