#include "piper/engine/clock.h"

#ifndef _WIN32
#include <time.h>
#endif

namespace piper::engine
{
#if defined(_WIN32)
    nanoseconds monotonic_now()
    {
        return std::chrono::duration_cast<nanoseconds>(
            std::chrono::steady_clock::now().time_since_epoch());
    }

    nanoseconds since_unix_epoch()
    {
        return std::chrono::duration_cast<nanoseconds>(
            std::chrono::system_clock::now().time_since_epoch());
    }
#else
    nanoseconds from_timespec(timespec const& ts)
    {
        return std::chrono::seconds{ ts.tv_sec } + nanoseconds{ ts.tv_nsec };
    }

    // clock_gettime, not steady_clock: some toolchains map steady_clock to the wall clock.
    nanoseconds monotonic_now()
    {
        timespec ts;
        clock_gettime(CLOCK_MONOTONIC, &ts);
        return from_timespec(ts);
    }

    nanoseconds since_unix_epoch()
    {
        timespec ts;
        clock_gettime(CLOCK_REALTIME, &ts);
        return from_timespec(ts);
    }
#endif
}
