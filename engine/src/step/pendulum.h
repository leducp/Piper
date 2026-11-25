#ifndef PIPER_ENGINE_STEPS_PENDULUM_STEP_H
#define PIPER_ENGINE_STEPS_PENDULUM_STEP_H

#include <cmath>
#include <stdexcept>
#include <string>

#include "piper/engine/step.h"

namespace piper::engine::step
{
    template<typename T>
    class Pendulum final : public Step
    {
    public:
        static std::string type_name() { return std::string("pendulum") + type_suffix<T>(); }

        void declare_io() override
        {
            declare_input<T>("torque");
            declare_output<T>("theta", out_);
            velocity_ = 0.0;
            started_ = false;
        }

        void on_mode_change(HashedString) override
        {
            double const mass = std::stod(member("m"));
            double const length = std::stod(member("l"));
            double const friction = std::stod(member("nu_f"));
            double const dt = std::stod(member("dt"));
            double const initial_theta = std::stod(member("initial_theta"));
            if (not (std::isfinite(mass) and mass > 0.0 and
                     std::isfinite(length) and length > 0.0 and
                     std::isfinite(friction) and friction >= 0.0 and
                     std::isfinite(dt) and dt > 0.0 and std::isfinite(initial_theta)))
            {
                throw std::invalid_argument("pendulum requires finite members, with m, l, and dt positive and nu_f nonnegative");
            }
            mass_ = mass;
            length_ = length;
            friction_ = friction;
            dt_ = dt;

            // Publish the initial angle before the controller's first tick.
            if (not started_)
            {
                theta_ = initial_theta;
                out_ = static_cast<T>(theta_);
            }
        }

        void compute(HashedString) override
        {
            constexpr double gravity = 9.81;
            double const torque = input<T>("torque");
            double const acceleration = (mass_ * gravity * std::sin(theta_)
                                         + torque - friction_ * velocity_)
                                        / (mass_ * length_ * length_);

            // Semi-implicit Euler uses the updated velocity for the angle.
            velocity_ += dt_ * acceleration;
            theta_ += dt_ * velocity_;
            out_ = static_cast<T>(theta_);
            started_ = true;
        }

    private:
        T out_{};
        double theta_{};
        double velocity_{};
        double mass_{};
        double length_{};
        double friction_{};
        double dt_{};
        bool started_{false};
    };
}

#endif
