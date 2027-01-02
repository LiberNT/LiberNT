#include <stddef.h>

extern "C" {
void * __cdecl malloc(size_t size);
void __cdecl free(void *ptr);
}

void *operator new[](size_t size)
{
    return malloc(size ? size : 1);
}

void operator delete[](void *ptr) noexcept
{
    if (ptr) free(ptr);
}

void operator delete[](void *ptr, size_t) noexcept
{
    if (ptr) free(ptr);
}
