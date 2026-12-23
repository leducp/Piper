#ifndef PIPER_ENGINE_STEPS_TRIANGLE_WAVE_STEP_H
#define PIPER_ENGINE_STEPS_TRIANGLE_WAVE_STEP_H

#include <cmath>
#include <numbers>
#include <string>

#include "piper/engine/step.h"

namespace piper::engine::step
{
    // Same time base and phase convention as SinWave: starts at 0, rising.
    template<typename T>
    class TriangleWave final : public Step
    {
    public:
        static std::string type_name() { return std::string("triangle_wave") + type_suffix<T>(); }

        void declare_io() override
        {
            dt_in_ = declare_input<T>("dt_in", /*optional=*/true);
            declare_output<T>("out", out_);
        }

        void on_mode_change(HashedString) override
        {
            frequency_ = std::stod(member("frequency"));
            amplitude_ = std::stod(member("amplitude"));
            phase_     = std::stod(member("phase"));
            dt_member_ = std::stod(member("dt"));
        }

        void compute(HashedString) override
        {
            double const dt     = resolve_dt(dt_in_, dt_member_);
            double const cycles = frequency_ * t_ + phase_ / (2.0 * std::numbers::pi_v<double>) + 0.25;
            double const frac   = cycles - std::floor(cycles);
            out_ = static_cast<T>(amplitude_ * (1.0 - 4.0 * std::abs(frac - 0.5)));
            t_ += dt;
        }

    private:
        InputRef<T> dt_in_;
        T           out_{};
        double      t_{0.0};
        double      frequency_{1.0};
        double      amplitude_{1.0};
        double      phase_{0.0};
        double      dt_member_{0.001};
    };
}

#endif
