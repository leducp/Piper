#ifndef PIPER_BENCHMARKS_ALLOC_COUNTER_H
#define PIPER_BENCHMARKS_ALLOC_COUNTER_H

#include <cstddef>

namespace piper_bench
{
    // Number of calls to the global operator new / new[] since start-up.
    std::size_t allocation_count();
}

#endif
