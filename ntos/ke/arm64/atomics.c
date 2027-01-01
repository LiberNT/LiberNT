/*
 * PROJECT:         LiberNT Kernel (ARM64)
 * LICENSE:         GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:         Minimal interlocked helper shims to satisfy MinGW CRT
 *                  atomics while a real A64 barrier-aware implementation is
 *                  brought up. These are intentionally simple wrappers around
 *                  the compiler builtins.
 * COPYRIGHT:       Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <ntoskrnl.h>
#include <ndk/rtlfuncs.h>

#if defined(__GNUC__)
PVOID Arm64InterlockedCompareExchangePointer(
    _Inout_ PVOID volatile *Destination,
    _In_ PVOID Exchange,
    _In_ PVOID Comparand)
{
    PVOID Expected = Comparand;
    __atomic_compare_exchange_n(Destination,
                                &Expected,
                                Exchange,
                                FALSE,
                                __ATOMIC_SEQ_CST,
                                __ATOMIC_SEQ_CST);
    return Expected;
}

LONG Arm64InterlockedOr(
    _Inout_ volatile LONG *Destination,
    _In_ LONG Value)
{
    return __atomic_fetch_or(Destination, Value, __ATOMIC_SEQ_CST);
}

LONG Arm64InterlockedAnd(
    _Inout_ volatile LONG *Destination,
    _In_ LONG Value)
{
    return __atomic_fetch_and(Destination, Value, __ATOMIC_SEQ_CST);
}

LONG Arm64InterlockedXor(
    _Inout_ volatile LONG *Destination,
    _In_ LONG Value)
{
    return __atomic_fetch_xor(Destination, Value, __ATOMIC_SEQ_CST);
}

LONGLONG Arm64InterlockedXor64(
    _Inout_ volatile LONGLONG *Destination,
    _In_ LONGLONG Value)
{
    return __atomic_fetch_xor(Destination, Value, __ATOMIC_SEQ_CST);
}

CHAR Arm64InterlockedCompareExchange8(
    _Inout_ volatile CHAR *Destination,
    _In_ CHAR Exchange,
    _In_ CHAR Comparand)
{
    CHAR Expected = Comparand;
    __atomic_compare_exchange_n(Destination,
                                &Expected,
                                Exchange,
                                FALSE,
                                __ATOMIC_SEQ_CST,
                                __ATOMIC_SEQ_CST);
    return Expected;
}

SHORT Arm64InterlockedCompareExchange16(
    _Inout_ volatile SHORT *Destination,
    _In_ SHORT Exchange,
    _In_ SHORT Comparand)
{
    SHORT Expected = Comparand;
    __atomic_compare_exchange_n(Destination,
                                &Expected,
                                Exchange,
                                FALSE,
                                __ATOMIC_SEQ_CST,
                                __ATOMIC_SEQ_CST);
    return Expected;
}

SHORT Arm64InterlockedDecrement16(
    _Inout_ volatile SHORT *Destination)
{
    return __atomic_sub_fetch(Destination, 1, __ATOMIC_SEQ_CST);
}

SHORT Arm64InterlockedIncrement16(
    _Inout_ volatile SHORT *Destination)
{
    return __atomic_add_fetch(Destination, 1, __ATOMIC_SEQ_CST);
}

__asm__(".globl _InterlockedCompareExchangePointer\n"
        "_InterlockedCompareExchangePointer = Arm64InterlockedCompareExchangePointer\n"
        ".globl _InterlockedOr\n"
        "_InterlockedOr = Arm64InterlockedOr\n"
        ".globl _InterlockedAnd\n"
        "_InterlockedAnd = Arm64InterlockedAnd\n"
        ".globl _InterlockedXor\n"
        "_InterlockedXor = Arm64InterlockedXor\n"
        ".globl _InterlockedXor64\n"
        "_InterlockedXor64 = Arm64InterlockedXor64\n"
        ".globl _InterlockedCompareExchange8\n"
        "_InterlockedCompareExchange8 = Arm64InterlockedCompareExchange8\n"
        ".globl _InterlockedCompareExchange16\n"
        "_InterlockedCompareExchange16 = Arm64InterlockedCompareExchange16\n"
        ".globl _InterlockedDecrement16\n"
        "_InterlockedDecrement16 = Arm64InterlockedDecrement16\n"
        ".globl _InterlockedIncrement16\n"
        "_InterlockedIncrement16 = Arm64InterlockedIncrement16\n");
#endif
