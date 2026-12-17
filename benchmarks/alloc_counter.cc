#include <algorithm>
#include <cstdlib>
#include <new>

#include "alloc_counter.h"

namespace piper_bench
{
    std::size_t allocations = 0;

    std::size_t allocation_count()
    {
        return allocations;
    }
}

void* operator new(std::size_t size)
{
    ++piper_bench::allocations;
    void* p = std::malloc(std::max<std::size_t>(size, 1));
    if (p == nullptr)
    {
        throw std::bad_alloc{};
    }
    return p;
}

void* operator new[](std::size_t size)
{
    return ::operator new(size);
}

void operator delete(void* p) noexcept
{
    std::free(p);
}

void operator delete[](void* p) noexcept
{
    std::free(p);
}

void operator delete(void* p, std::size_t) noexcept
{
    std::free(p);
}

void operator delete[](void* p, std::size_t) noexcept
{
    std::free(p);
}
