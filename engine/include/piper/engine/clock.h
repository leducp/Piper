#ifndef PIPER_ENGINE_CLOCK_H
#define PIPER_ENGINE_CLOCK_H

#include <chrono>
#include <functional>

namespace piper::engine
{
    using std::chrono::nanoseconds;
    // For intervals only: a double second count since a distant epoch loses
    // sub-microsecond resolution.
    using seconds_f = std::chrono::duration<double>;

    // A clock returns the time since its own epoch. Producer timestamps
    // written into the pipeline must come from the same clock as the engine.
    using Clock = std::function<nanoseconds()>;

    // Monotonic: never jumps, epoch unspecified (usually boot).
    nanoseconds monotonic_now();

    // Wall clock since the Unix epoch, shared by synchronized machines.
    nanoseconds since_unix_epoch();
}

#endif
