#ifndef PIPER_TESTS_FIXTURES_ALLOC_COUNTER_H
#define PIPER_TESTS_FIXTURES_ALLOC_COUNTER_H

#include <cstddef>

namespace piper::fixtures
{
    // Calls to the global operator new since start-up. Compile
    // alloc_counter.cc into the binary: it replaces the global allocator.
    std::size_t allocation_count();
}

#endif
