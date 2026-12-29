#include <stddef.h>

extern "C" {
void * __cdecl malloc(size_t size);
void __cdecl free(void *ptr);
}

namespace std {
struct nothrow_t {};
extern const nothrow_t nothrow = {};
}

void *operator new(size_t size, const std::nothrow_t &) noexcept
{
    return malloc(size ? size : 1);
}

void *operator new[](size_t size, const std::nothrow_t &) noexcept
{
    return malloc(size ? size : 1);
}

void operator delete(void *ptr, const std::nothrow_t &) noexcept
{
    if (ptr) free(ptr);
}

void operator delete[](void *ptr, const std::nothrow_t &) noexcept
{
    if (ptr) free(ptr);
}
