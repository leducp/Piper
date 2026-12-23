#ifndef PIPER_ENGINE_STEPS_ALPHA_BETA_STEP_H
#define PIPER_ENGINE_STEPS_ALPHA_BETA_STEP_H

#include <stdint.h>
#include <string>

#include "piper/engine/step.h"
#include "step/member.h"

namespace piper::engine::step
{
    // Position/velocity tracker. On a stage where `in` is active, predicts
    // to the measurement time and corrects; on a stage where `out` is active,
    // outputs the prediction at now(). Measurement time is `stamp` (int64
    // nanoseconds on the engine's clock) when wired, else now().
    template<typename T>
    class AlphaBeta final : public Step
    {
    public:
        static std::string type_name() { return std::string("alpha_beta") + type_suffix<T>(); }

        std::error_code declare_io() override
        {
            return first_error({ declare_input("in", in_),
                                 declare_input("stamp", stamp_, /*optional=*/true),
                                 declare_output("out", out_) });
        }

        std::error_code on_mode_change(HashedString) override
        {
            return first_error({ load_member(*this, "alpha", alpha_),
                                 load_member(*this, "beta", beta_) });
        }

        std::error_code compute(HashedString stage) override
        {
            result<bool> const measured  = pin_active("in", stage);
            result<bool> const predicted = pin_active("out", stage);
            if (not measured or not predicted)
            {
                return EngineError::UnknownPin;
            }
            if (*measured)
            {
                correct(static_cast<double>(input(in_)->get()), measurement_time());
            }
            if (*predicted and initialized_)
            {
                out_ = static_cast<T>(x_ + v_ * seconds_f(*now() - t_).count());
            }
            return {};
        }

    private:
        nanoseconds measurement_time() const
        {
            if (auto const stamp = input(stamp_))
            {
                return nanoseconds{ stamp->get() };
            }
            return *now();
        }

        void correct(double z, nanoseconds t)
        {
            if (not initialized_)
            {
                x_ = z;
                t_ = t;
                initialized_ = true;
                return;
            }
            double const dt = seconds_f(t - t_).count();
            if (dt <= 0.0)
            {
                return;   // stale or repeated sample
            }
            double const residual = z - (x_ + v_ * dt);
            x_ += v_ * dt + alpha_ * residual;
            v_ += beta_ * residual / dt;
            t_  = t;
        }

        InputRef<T>       in_;
        InputRef<int64_t> stamp_;
        T                 out_{};
        double            alpha_{1.0};
        double            beta_{1.0};
        double            x_{0.0};
        double            v_{0.0};
        nanoseconds       t_{0};
        bool              initialized_{false};
    };
}

#endif
