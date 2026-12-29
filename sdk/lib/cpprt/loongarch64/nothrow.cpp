/*
 * PROJECT:     LiberNT C++ runtime library
 * LICENSE:     GPL-3.0 (https://spdx.org/licenses/GPL-3.0)
 * PURPOSE:     LoongArch64 nothrow allocation forms without C++ exception handling
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <new>

const std::nothrow_t std::nothrow;

void *operator new(std::size_t Size, const std::nothrow_t &) throw()
{
    return operator new(Size);
}

void *operator new[](std::size_t Size, const std::nothrow_t &) throw()
{
    return operator new[](Size);
}

void operator delete(void *Pointer, const std::nothrow_t &) throw()
{
    operator delete(Pointer);
}

void operator delete[](void *Pointer, const std::nothrow_t &) throw()
{
    operator delete[](Pointer);
}
