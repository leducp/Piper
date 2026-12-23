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
    // Output is clamped to [out_min, out_max]; the integral is frozen
    // whenever the tentative output exceeds those limits.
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
            return first_error({ load_member(*this, "dt", dt_member_),
                                 load_member(*this, "out_min", out_min_),
                                 load_member(*this, "out_max", out_max_) });
        }

        std::error_code compute(HashedString) override
        {
            T const sp = input(setpoint_)->get();
            T const m  = input(measured_)->get();
            T const kp = input(kp_)->get();
            T const ki = input(ki_)->get();
            T const kd = input(kd_)->get();

            double const dt = resolve_dt(dt_in_, dt_member_);

            T const e = static_cast<T>(sp - m);

            if (first_tick_)
            {
                prev_measured_  = m;
                d_filtered_     = T{};
                first_tick_     = false;
            }
            T const d_raw =
                static_cast<T>((m - prev_measured_) / static_cast<T>(dt));
            prev_measured_ = m;

            // 1-pole LPF on the derivative; alpha = dt / (tau + dt).
            double const derivative_tau = 10.0 * dt;
            double const alpha = dt / (derivative_tau + dt);
            d_filtered_ = static_cast<T>(d_filtered_
                                          + static_cast<T>(alpha)
                                            * (d_raw - d_filtered_));

            // Tentative integral + tentative output. If the result
            // saturates, freeze the integral so it can't keep growing
            // against an output limit (anti-windup).
            T const next_integral =
                static_cast<T>(integral_ + e * static_cast<T>(dt));
            T const u_unsat =
                static_cast<T>(kp * e + ki * next_integral - kd * d_filtered_);

            T u = u_unsat;
            bool saturated = false;
            if (u_unsat > static_cast<T>(out_max_))
            {
                u         = static_cast<T>(out_max_);
                saturated = true;
            }
            else if (u_unsat < static_cast<T>(out_min_))
            {
                u         = static_cast<T>(out_min_);
                saturated = true;
            }
            if (not saturated)
            {
                integral_ = next_integral;
            }
            out_ = u;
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
        T           integral_{};
        T           prev_measured_{};
        T           d_filtered_{};
        double      dt_member_{0.001};
        double      out_min_{-1e30};
        double      out_max_{1e30};
        bool        first_tick_{true};
    };
}

#endif
