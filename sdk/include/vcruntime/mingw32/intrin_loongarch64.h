/*
 * PROJECT:     LiberNT CRT
 * LICENSE:     GPL-3.0 (https://spdx.org/licenses/GPL-3.0)
 * PURPOSE:     LoongArch64 freestanding compiler intrinsics
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#if !HAS_BUILTIN(__fastfail)
__declspec(noreturn)
__INTRIN_INLINE void __fastfail(unsigned int Code)
{
    register unsigned __int64 Reason __asm__("$a0") = Code;

    __asm__ __volatile__("1: break 3\n\tb 1b" :: "r"(Reason) : "memory");
    __builtin_unreachable();
}
#endif

/* These privileged instructions have no external implementation. A weak
 * COFF alias in every kernel object would define the same entry twice. */
#if !HAS_BUILTIN(_disable)
extern __inline__ __attribute__((__always_inline__, __gnu_inline__)) void _disable(void)
{
    unsigned __int64 Value = 0;

    __asm__ __volatile__("csrxchg %0, %1, 0x0" : "+r"(Value) : "r"(4ULL) : "memory");
}
#endif

#if !HAS_BUILTIN(_enable)
extern __inline__ __attribute__((__always_inline__, __gnu_inline__)) void _enable(void)
{
    unsigned __int64 Value = 4;

    __asm__ __volatile__("csrxchg %0, %1, 0x0" : "+r"(Value) : "r"(4ULL) : "memory");
}
#endif

__INTRIN_INLINE unsigned __int64 __cdecl __ull_rshift(unsigned __int64 Mask, int Bit)
{
    return Mask >> ((unsigned int)Bit & 63U);
}

__INTRIN_INLINE unsigned short __cdecl _byteswap_ushort(unsigned short Value)
{
    return __builtin_bswap16(Value);
}

__INTRIN_INLINE unsigned long __cdecl _byteswap_ulong(unsigned long Value)
{
    return __builtin_bswap32(Value);
}

__INTRIN_INLINE unsigned __int64 __cdecl _byteswap_uint64(unsigned __int64 Value)
{
    return __builtin_bswap64(Value);
}
