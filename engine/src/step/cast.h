#ifndef PIPER_ENGINE_STEPS_CAST_STEP_H
#define PIPER_ENGINE_STEPS_CAST_STEP_H

#include <string>

#include "piper/engine/step.h"

namespace piper::engine::step
{
    // Named by both ends: the destination alone does not identify the
    // conversion once more than two scalar types exist.
    template<typename From, typename To>
    class Cast final : public Step
    {
    public:
        static std::string type_name()
        {
            return std::string("cast<") + piper::data_type_string<From>()
                 + "," + piper::data_type_string<To>() + ">";
        }

        std::error_code declare_io() override
        {
            return first_error({ declare_input("in", in_),
                                 declare_output("out", out_) });
        }

        std::error_code compute(HashedString) override
        {
            out_ = static_cast<To>(input(in_)->get());
            return {};
        }

    private:
        InputRef<From> in_;
        To             out_{};
    };
}

#endif
