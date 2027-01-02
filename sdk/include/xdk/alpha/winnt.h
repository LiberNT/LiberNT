/*
 * PROJECT:     LiberNT SDK
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Native OSF PAL Alpha64 thread and fiber accessors
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */
#pragma once

FORCEINLINE struct _TEB *NtCurrentTeb(VOID)
{
    register struct _TEB *Teb __asm__("$0");
    __asm__ __volatile__("call_pal 0x9e" : "=r"(Teb) : : "memory");
    return Teb;
}

FORCEINLINE PVOID GetCurrentFiber(VOID)
{
#ifdef NONAMELESSUNION
    return ((PNT_TIB)NtCurrentTeb())->DUMMYUNIONNAME.FiberData;
#else
    return ((PNT_TIB)NtCurrentTeb())->FiberData;
#endif
}

FORCEINLINE VOID __alpha_yield_processor(VOID)
{
    __asm__ __volatile__("nop" : : : "memory");
}
