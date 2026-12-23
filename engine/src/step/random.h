#ifndef PIPER_ENGINE_STEPS_RANDOM_STEP_H
#define PIPER_ENGINE_STEPS_RANDOM_STEP_H

#include <cstdint>
#include <random>
#include <string>

#include "piper/engine/step.h"
#include "step/member.h"

namespace piper::engine::step
{
    class Random final : public Step
    {
    public:
        static std::string type_name() { return "random"; }

        std::error_code declare_io() override
        {
            return declare_output("out", out_);
        }

        // Reseeds only when the seed changes, so a mode switch keeps the sequence.
        std::error_code on_mode_change(HashedString) override
        {
            int32_t number = 0;
            if (std::error_code const error = first_error({ load_member(*this, "seed", number),
                                                            load_member(*this, "min", min_),
                                                            load_member(*this, "max", max_) }))
            {
                return error;
            }
            if (min_ > max_)
            {
                return invalid_member("min");
            }
            auto const seed = static_cast<uint32_t>(number);
            if (not seeded_ or seed != seed_)
            {
                rng_.seed(seed);
                seed_   = seed;
                seeded_ = true;
            }
            return {};
        }

        std::error_code compute(HashedString) override
        {
            std::uniform_real_distribution<float> dist(min_, max_);
            out_ = dist(rng_);
            return {};
        }

    private:
        float        out_{};
        float        min_{0.0f};
        float        max_{1.0f};
        std::mt19937 rng_;
        uint32_t     seed_{0};
        bool         seeded_{false};
    };
}

#endif
