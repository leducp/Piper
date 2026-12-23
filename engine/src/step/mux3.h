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

        std::error_code declare_io() override
        {
            return first_error({ declare_input("in0", in0_),
                                 declare_input("in1", in1_),
                                 declare_input("in2", in2_),
                                 declare_input("select", select_),
                                 declare_output("out", out_) });
        }

        std::error_code compute(HashedString) override
        {
            int32_t const sel = input(select_)->get();
            if (sel <= 0)
            {
                out_ = input(in0_)->get();
            }
            else if (sel == 1)
            {
                out_ = input(in1_)->get();
            }
            else
            {
                out_ = input(in2_)->get();
            }
            return {};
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
