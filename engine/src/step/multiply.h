#ifndef PIPER_ENGINE_STEPS_MULTIPLY_STEP_H
#define PIPER_ENGINE_STEPS_MULTIPLY_STEP_H

#include <string>

#include "piper/engine/step.h"

namespace piper::engine::step
{
    template<typename T>
    class Multiply final : public Step
    {
    public:
        static std::string type_name() { return std::string("multiply") + type_suffix<T>(); }

        void declare_io() override
        {
            a_ = declare_input<T>("a");
            b_ = declare_input<T>("b");
            declare_output<T>("out", out_);
        }

        void compute(HashedString) override
        {
            out_ = static_cast<T>(input(a_) * input(b_));
        }

    private:
        InputRef<T> a_;
        InputRef<T> b_;
        T           out_{};
    };
}

#endif
