#ifndef PIPER_ENGINE_STEPS_MULTIPLY_STEP_H
#define PIPER_ENGINE_STEPS_MULTIPLY_STEP_H

#include <functional>
#include <string>

#include "piper/engine/step.h"
#include "step/wrapping.h"

namespace piper::engine::step
{
    template<typename T>
    class Multiply final : public Step
    {
    public:
        static std::string type_name() { return std::string("multiply") + type_suffix<T>(); }

        std::error_code declare_io() override
        {
            return first_error({ declare_input("a", a_),
                                 declare_input("b", b_),
                                 declare_output("out", out_) });
        }

        std::error_code compute(HashedString) override
        {
            out_ = wrapping<T>(std::multiplies<>{}, input(a_)->get(), input(b_)->get());
            return {};
        }

    private:
        InputRef<T> a_;
        InputRef<T> b_;
        T           out_{};
    };
}

#endif
