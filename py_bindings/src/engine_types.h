#ifndef PIPER_PY_ENGINE_TYPES_H
#define PIPER_PY_ENGINE_TYPES_H

#include <stdint.h>
#include <stdexcept>
#include <string>

#include "piper/engine/engine.h"
#include "piper/engine/hashed_string.h"

// Owns its name: a Python step may keep the stage or mode it is given.
struct PyHashedString
{
    PyHashedString() = default;
    PyHashedString(piper::engine::HashedString s) : name{ s.name }, id{ s.id } {}

    operator piper::engine::HashedString() const { return { name }; }

    std::string name;
    uint64_t    id{0};
};

// Python code called by the engine, or another thread, may call it back.
struct PyEngine : piper::engine::Engine
{
    int users{0};   // ticks and mode changes in progress, -1 for a build; under the GIL
};

class EngineUse
{
public:
    EngineUse(PyEngine& engine, bool exclusive)
        : engine_{ engine }
    {
        if (engine.users < 0 or (exclusive and engine.users > 0))
        {
            throw std::runtime_error("the engine is busy: build() and set_clock() cannot overlap "
                                     "a tick, a profile change or another build()");
        }
        if (exclusive)
        {
            engine.users = -1;
            return;
        }
        ++engine.users;
    }
    EngineUse(EngineUse const&) = delete;
    EngineUse& operator=(EngineUse const&) = delete;

    ~EngineUse()
    {
        if (engine_.users < 0)
        {
            engine_.users = 0;
            return;
        }
        --engine_.users;
    }

private:
    PyEngine& engine_;
};

#endif
