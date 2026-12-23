#ifndef PIPER_ENGINE_STEPS_PID_STEP_H
#define PIPER_ENGINE_STEPS_PID_STEP_H

#include <string>

#include "piper/engine/step.h"
#include "step/member.h"

namespace piper::engine::step
{
    // Discrete PID with gains supplied as inputs.
    // Derivative on measurement avoids a kick when the setpoint changes.
    // A one-pole low-pass with tau = 10 * dt smooths the derivative.
    // Output is clamped to [out_min, out_max]; at a limit, the integral
    // only moves away from it. A dt that is not positive holds the output.
    //
    //     out = clamp(kp*e + ki*integral - kd * lpf(d_m/dt),
    //                 out_min, out_max)
    template<typename T>
    class Pid final : public Step
    {
    public:
        static std::string type_name() { return std::string("pid") + type_suffix<T>(); }

        std::error_code declare_io() override
        {
            first_tick_ = true;
            return first_error({ declare_input("setpoint", setpoint_),
                                 declare_input("measured", measured_),
                                 declare_input("kp", kp_),
                                 declare_input("ki", ki_),
                                 declare_input("kd", kd_),
                                 declare_input("dt_in", dt_in_, /*optional=*/true),
                                 declare_output("out", out_) });
        }

        std::error_code on_mode_change(HashedString) override
        {
            if (std::error_code const error = first_error({ load_member(*this, "dt", dt_member_),
                                                            load_member(*this, "out_min", out_min_),
                                                            load_member(*this, "out_max", out_max_) }))
            {
                return error;
            }
            if (out_min_ > out_max_)
            {
                return invalid_member("out_min");
            }
            return {};
        }

        std::error_code compute(HashedString) override
        {
            double const dt = resolve_dt(dt_in_, dt_member_);
            if (not (dt > 0.0))
            {
                return {};
            }
            double const m  = input(measured_)->get();
            double const e  = input(setpoint_)->get() - m;
            double const kp = input(kp_)->get();
            double const ki = input(ki_)->get();
            double const kd = input(kd_)->get();

            if (first_tick_)
            {
                prev_measured_ = m;
                d_filtered_    = 0.0;
                first_tick_    = false;
            }
            constexpr double alpha = 1.0 / 11.0;   // dt / (tau + dt)
            d_filtered_ += alpha * ((m - prev_measured_) / dt - d_filtered_);
            prev_measured_ = m;

            double const next_integral = integral_ + e * dt;
            double u = kp * e + ki * next_integral - kd * d_filtered_;
            bool integrate = true;
            if (u > out_max_)
            {
                u         = out_max_;
                integrate = ki * e < 0.0;
            }
            else if (u < out_min_)
            {
                u         = out_min_;
                integrate = ki * e > 0.0;
            }
            if (integrate)
            {
                integral_ = next_integral;
            }
            out_ = static_cast<T>(u);
            return {};
        }

    private:
        InputRef<T> setpoint_;
        InputRef<T> measured_;
        InputRef<T> kp_;
        InputRef<T> ki_;
        InputRef<T> kd_;
        InputRef<T> dt_in_;
        T           out_{};
        double      integral_{0.0};
        double      prev_measured_{0.0};
        double      d_filtered_{0.0};
        double      dt_member_{0.001};
        double      out_min_{-1e30};
        double      out_max_{1e30};
        bool        first_tick_{true};
    };
}

#endif
