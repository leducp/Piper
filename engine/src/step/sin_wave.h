#ifndef PIPER_ENGINE_STEPS_SIN_WAVE_STEP_H
#define PIPER_ENGINE_STEPS_SIN_WAVE_STEP_H

#include <cmath>
#include <numbers>
#include <string>

#include "piper/engine/step.h"
#include "step/member.h"

namespace piper::engine::step
{
    // Phase advances by `frequency * dt` per compute() call, not by now(). If the
    // node is active on N stages, the wave steps N times per period --
    // by design, so multi-stage tagging scales the effective rate.
    template<typename T>
    class SinWave final : public Step
    {
    public:
        static std::string type_name() { return std::string("sin_wave") + type_suffix<T>(); }

        std::error_code declare_io() override
        {
            return first_error({ declare_input("dt_in", dt_in_, /*optional=*/true),
                                 declare_output("out", out_) });
        }

        std::error_code on_mode_change(HashedString) override
        {
            return first_error({ load_member(*this, "frequency", frequency_),
                                 load_member(*this, "amplitude", amplitude_),
                                 load_member(*this, "phase", phase_),
                                 load_member(*this, "dt", dt_member_) });
        }

        std::error_code compute(HashedString) override
        {
            double const dt = resolve_dt(dt_in_, dt_member_);
            double const angle = 2.0 * std::numbers::pi_v<double> * cycles_ + phase_;
            out_ = static_cast<T>(amplitude_ * std::sin(angle));
            cycles_ += frequency_ * dt;
            cycles_ -= std::floor(cycles_);
            return {};
        }

    private:
        InputRef<T> dt_in_;
        T           out_{};
        double      cycles_{0.0};
        double      frequency_{1.0};
        double      amplitude_{1.0};
        double      phase_{0.0};
        double      dt_member_{0.001};
    };
}

#endif
