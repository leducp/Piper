#ifndef PIPER_ENGINE_STEPS_MUX3_STEP_H
#define PIPER_ENGINE_STEPS_MUX3_STEP_H

#include <cstdint>
#include <string>

#include "piper/engine/step.h"

namespace piper::engine::step
{
    // Three-input typed multiplexer with an int32_t selector. The
    // selector saturates at 0 and 2 -- out-of-range values pick in0
    // or in2 rather than producing undefined output.
    template<typename T>
    class Mux3 final : public Step
    {
    public:
        static std::string type_name() { return std::string("mux3") + type_suffix<T>(); }

        void declare_io() override
        {
            in0_    = declare_input<T>("in0");
            in1_    = declare_input<T>("in1");
            in2_    = declare_input<T>("in2");
            select_ = declare_input<int32_t>("select");
            declare_output<T>("out", out_);
        }

        void compute(HashedString) override
        {
            int32_t const sel = input(select_);
            if (sel <= 0)
            {
                out_ = input(in0_);
            }
            else if (sel == 1)
            {
                out_ = input(in1_);
            }
            else
            {
                out_ = input(in2_);
            }
        }

    private:
        InputRef<T>       in0_;
        InputRef<T>       in1_;
        InputRef<T>       in2_;
        InputRef<int32_t> select_;
        T                 out_{};
    };
}

#endif
