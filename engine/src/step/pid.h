#ifndef PIPER_ENGINE_STEPS_PID_STEP_H
#define PIPER_ENGINE_STEPS_PID_STEP_H

#include <algorithm>
#include <stdexcept>
#include <string>

#include "piper/engine/step.h"

namespace piper::engine::step
{
    // Discrete PID with derivative on measurement to avoid setpoint kick.
    // Anti-windup limits the accumulated integral correction, including Ki.
    template<typename T>
    class Pid final : public Step
    {
    public:
        static std::string type_name() { return std::string("pid") + type_suffix<T>(); }

        void declare_io() override
        {
            declare_input<T>("setpoint");
            declare_input<T>("measured");
            declare_input<T>("kp");
            declare_input<T>("ki");
            declare_input<T>("kd");
            declare_input<T>("dt_in", /*optional=*/true);
            declare_output<T>("out", out_);
            first_tick_ = true;
        }

        void on_mode_change(HashedString) override
        {
            dt_member_ = std::stod(member("dt"));
            double const limit = std::stod(member("integral_antiwindup"));
            if (not (limit >= 0.0))
            {
                throw std::invalid_argument("integral_antiwindup must be nonnegative");
            }
            integral_antiwindup_ = limit;
        }

        void compute(HashedString) override
        {
            double const target   = input<T>("setpoint");
            double const measured = input<T>("measured");
            double const kp       = input<T>("kp");
            double const ki       = input<T>("ki");
            double const kd       = input<T>("kd");
            double const dt       = resolve_dt<T>(dt_member_);
            double const err      = measured - target;

            double velocity = 0.0;
            if (not first_tick_)
            {
                velocity = (measured - prev_measured_) / dt;
            }
            prev_measured_ = measured;
            first_tick_ = false;

            integral_correction_ = std::clamp(integral_correction_ + ki * dt * err,
                                              -integral_antiwindup_, integral_antiwindup_);
            out_ = static_cast<T>(-kp * err - kd * velocity - integral_correction_);
        }

    private:
        T      out_{};
        double integral_correction_{0.0};
        double prev_measured_{0.0};
        double dt_member_{0.001};
        double integral_antiwindup_{};
        bool   first_tick_{true};
    };
}

#endif
