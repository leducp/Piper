#ifndef PIPER_ENGINE_STEPS_CYCLIC_ERROR_STEP_H
#define PIPER_ENGINE_STEPS_CYCLIC_ERROR_STEP_H

#include <array>
#include <cmath>
#include <numbers>
#include <string>

#include "piper/engine/step.h"
#include "step/member.h"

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

        std::error_code declare_io() override
        {
            return first_error({ declare_input("dt_in", dt_in_, /*optional=*/true),
                                 declare_output("out", out_) });
        }

        std::error_code on_mode_change(HashedString) override
        {
            for (std::size_t i = 0; i < harmonics_.size(); ++i)
            {
                std::string const n = std::to_string(i + 1);
                if (std::error_code const error = first_error({
                        load_member(*this, "order_" + n, harmonics_[i].order),
                        load_member(*this, "amplitude_" + n, harmonics_[i].amplitude),
                        load_member(*this, "phase_" + n, harmonics_[i].phase) }))
                {
                    return error;
                }
            }
            auto const wrap = member("wrap");
            if (not wrap)
            {
                return wrap.error();
            }
            wrap_ = (wrap->get() == "true" or wrap->get() == "1");
            if (std::error_code const error = first_error({ load_member(*this, "speed", speed_),
                                                            load_member(*this, "ratio", ratio_),
                                                            load_member(*this, "dt", dt_member_) }))
            {
                return error;
            }
            if (ratio_ == 0.0)
            {
                return EngineError::InvalidMember;
            }
            return {};
        }

        std::error_code compute(HashedString) override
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
            return {};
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
