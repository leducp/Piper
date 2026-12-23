#ifndef PIPER_ENGINE_STEPS_CYCLIC_ERROR_STEP_H
#define PIPER_ENGINE_STEPS_CYCLIC_ERROR_STEP_H

#include <array>
#include <cmath>
#include <numbers>
#include <stdexcept>
#include <string>

#include "piper/engine/step.h"

namespace piper::engine::step
{
    // Position of a rotating shaft through a reduction, with errors locked
    // to the input angle theta = 2 pi speed t:
    //   out = theta / ratio + sum_k amplitude_k sin(order_k theta + phase_k)
    // Same time base as SinWave: t advances by dt per compute().
    template<typename T>
    class CyclicError final : public Step
    {
    public:
        static std::string type_name() { return std::string("cyclic_error") + type_suffix<T>(); }

        void declare_io() override
        {
            dt_in_ = declare_input<T>("dt_in", /*optional=*/true);
            declare_output<T>("out", out_);
        }

        void on_mode_change(HashedString) override
        {
            speed_ = std::stod(member("speed"));
            ratio_ = std::stod(member("ratio"));
            if (ratio_ == 0.0)
            {
                throw std::invalid_argument("cyclic_error: ratio must not be 0");
            }
            for (std::size_t i = 0; i < harmonics_.size(); ++i)
            {
                std::string const n = std::to_string(i + 1);
                harmonics_[i].order     = std::stod(member("order_" + n));
                harmonics_[i].amplitude = std::stod(member("amplitude_" + n));
                harmonics_[i].phase     = std::stod(member("phase_" + n));
            }
            std::string const& wrap = member("wrap");
            wrap_ = (wrap == "true" or wrap == "1");
            dt_member_ = std::stod(member("dt"));
        }

        void compute(HashedString) override
        {
            constexpr double two_pi = 2.0 * std::numbers::pi_v<double>;
            double const dt    = resolve_dt(dt_in_, dt_member_);
            double const theta = two_pi * speed_ * t_;
            double position = theta / ratio_;
            for (auto const& h : harmonics_)
            {
                position += h.amplitude * std::sin(h.order * theta + h.phase);
            }
            if (wrap_)
            {
                position -= two_pi * std::floor(position / two_pi);
            }
            out_ = static_cast<T>(position);
            t_ += dt;
        }

    private:
        struct Harmonic
        {
            double order{0.0};
            double amplitude{0.0};
            double phase{0.0};
        };

        InputRef<T>             dt_in_;
        T                       out_{};
        double                  t_{0.0};
        double                  speed_{1.0};
        double                  ratio_{1.0};
        std::array<Harmonic, 3> harmonics_{};
        bool                    wrap_{false};
        double                  dt_member_{0.001};
    };
}

#endif
