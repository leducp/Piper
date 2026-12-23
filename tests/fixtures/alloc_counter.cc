#include <algorithm>
#include <cstdlib>
#include <new>

#include "alloc_counter.h"

namespace piper::fixtures
{
    std::size_t allocations = 0;

    std::size_t allocation_count()
    {
        return allocations;
    }
}

void* operator new(std::size_t size)
{
    ++piper::fixtures::allocations;
    void* p = std::malloc(std::max<std::size_t>(size, 1));
    if (p == nullptr)
    {
        throw std::bad_alloc{};
    }
    return p;
}

void* operator new(std::size_t size, std::nothrow_t const&) noexcept
{
    try
    {
        return ::operator new(size);
    }
    catch (...)
    {
        return nullptr;
    }
}

void operator delete(void* p) noexcept
{
    std::free(p);
}

void operator delete(void* p, std::size_t) noexcept
{
    std::free(p);
}

void operator delete(void* p, std::nothrow_t const&) noexcept
{
    std::free(p);
}
