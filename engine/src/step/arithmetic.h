#ifndef PIPER_ENGINE_STEPS_ARITHMETIC_STEP_H
#define PIPER_ENGINE_STEPS_ARITHMETIC_STEP_H

#include <functional>
#include <string>

#include "piper/engine/step.h"
#include "step/wrapping.h"

namespace piper::engine::step
{
    // out = a Op b.
    template<typename T, typename Op>
    class Arithmetic final : public Step
    {
    public:
        static std::string type_name() { return std::string(Op::name) + type_suffix<T>(); }

        std::error_code declare_io() override
        {
            return first_error({ declare_input("a", a_),
                                 declare_input("b", b_),
                                 declare_output("out", out_) });
        }

        std::error_code compute(HashedString) override
        {
            out_ = wrapping<T>(Op{}, input(a_)->get(), input(b_)->get());
            return {};
        }

    private:
        InputRef<T> a_;
        InputRef<T> b_;
        T           out_{};
    };

    struct Plus       : std::plus<>       { static constexpr char const* name = "add"; };
    struct Minus      : std::minus<>      { static constexpr char const* name = "subtract"; };
    struct Multiplies : std::multiplies<> { static constexpr char const* name = "multiply"; };

    template<typename T> using Add      = Arithmetic<T, Plus>;
    template<typename T> using Subtract = Arithmetic<T, Minus>;
    template<typename T> using Multiply = Arithmetic<T, Multiplies>;
}

#endif
