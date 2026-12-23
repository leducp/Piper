#include "piper/engine/builtin_steps.h"
#include "piper/engine/engine.h"

int main()
{
    piper::engine::StepRegistry steps;
    piper::engine::register_builtin_steps(steps);
    piper::engine::Engine engine;
    engine.build(piper::Graph{}, steps);
    return engine.play().value();
}
