#ifndef PIPER_ENGINE_STEPS_SQUARE_WAVE_STEP_H
#define PIPER_ENGINE_STEPS_SQUARE_WAVE_STEP_H

#include <cmath>
#include <numbers>
#include <string>

#include "piper/engine/step.h"
#include "step/member.h"

namespace piper::engine::step
{
    // Same time base as SinWave: phase advances by frequency * dt per compute().
    // `phase` is in radians; `duty` is the high fraction of the period.
    template<typename T>
    class SquareWave final : public Step
    {
    public:
        static std::string type_name() { return std::string("square_wave") + type_suffix<T>(); }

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
                                 load_member(*this, "duty", duty_),
                                 load_member(*this, "dt", dt_member_) });
        }

        std::error_code compute(HashedString) override
        {
            double const dt     = resolve_dt(dt_in_, dt_member_);
            double const cycles = cycles_ + phase_ / (2.0 * std::numbers::pi_v<double>);
            double const frac   = cycles - std::floor(cycles);
            double level = -amplitude_;
            if (frac < duty_)
            {
                level = amplitude_;
            }
            out_ = static_cast<T>(level);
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
        double      duty_{0.5};
        double      dt_member_{0.001};
    };
}

#endif
