#include "allocation_probe.hpp"
#include <cstdlib>
#include <new>

// Keep replacement allocation functions in their own translation unit. Inlining
// delete's free() body into callers triggers GCC's mismatched-new-delete warning
// even though these replacement new/delete functions consistently use malloc/free.
// Count only the caller thread; UI/worker allocations are not audio callbacks.
namespace allocation_probe {
thread_local bool trackAllocations = false;
thread_local std::size_t allocations = 0;
}
void* operator new(std::size_t size) {
    if (allocation_probe::trackAllocations) ++allocation_probe::allocations;
    if (void* result = std::malloc(size ? size : 1)) return result;
    throw std::bad_alloc{};
}
void* operator new[](std::size_t size) { return ::operator new(size); }
void operator delete(void* pointer) noexcept { std::free(pointer); }
void operator delete[](void* pointer) noexcept { std::free(pointer); }
void operator delete(void* pointer, std::size_t) noexcept { std::free(pointer); }
void operator delete[](void* pointer, std::size_t) noexcept { std::free(pointer); }
