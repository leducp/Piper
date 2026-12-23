#ifndef PIPER_ENGINE_STEPS_CONSTANT_STEP_H
#define PIPER_ENGINE_STEPS_CONSTANT_STEP_H

#include <string>

#include "piper/engine/step.h"
#include "step/member.h"

namespace piper::engine::step
{
    template<typename T>
    class Constant final : public Step
    {
    public:
        static std::string type_name() { return std::string("constant") + type_suffix<T>(); }

        std::error_code declare_io() override
        {
            return declare_output("out", out_);
        }

        std::error_code on_mode_change(HashedString) override
        {
            return load_member(*this, "value", out_);
        }

        std::error_code compute(HashedString) override { return {}; }

    private:
        T out_{};
    };
}

#endif
