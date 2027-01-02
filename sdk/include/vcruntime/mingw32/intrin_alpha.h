/* SPDX-License-Identifier: GPL-3.0-only */
#pragma once

#if !defined(__GNUC__) || !defined(_M_ALPHA64) || __SIZEOF_LONG__ != 4 || __SIZEOF_POINTER__ != 8
#error Alpha64 intrinsics require the LLP64 GNU compiler profile
#endif

#ifdef __cplusplus
extern "C" {
#endif

#define _ReadBarrier() __asm__ __volatile__("" ::: "memory")
#define _WriteBarrier() __asm__ __volatile__("" ::: "memory")
#define _ReadWriteBarrier() __asm__ __volatile__("" ::: "memory")
#define _ReturnAddress() __builtin_return_address(0)

__INTRIN_INLINE void __alpha_raise_assertion_failure(void)
{
    register long Code __asm__("$16") = (long)0xc0000420UL;
    __asm__ __volatile__("call_pal 0xaa" : "+r"(Code) : : "$0", "$1", "$22", "$23", "$24", "$25", "memory");
}

__INTRIN_INLINE __int64 __alpha_iso_volatile_load64(const volatile __int64 *Source)
{
    return *Source;
}
#define __iso_volatile_load64 __alpha_iso_volatile_load64

__INTRIN_INLINE void __alpha_iso_volatile_store64(volatile __int64 *Destination, __int64 Value)
{
    *Destination = Value;
}
#define __iso_volatile_store64 __alpha_iso_volatile_store64

__INTRIN_INLINE unsigned __int64 _umul128(unsigned __int64 Multiplier,
    unsigned __int64 Multiplicand, unsigned __int64 *HighProduct)
{
    unsigned __int128 Product = (unsigned __int128)Multiplier * Multiplicand;
    *HighProduct = (unsigned __int64)(Product >> 64);
    return (unsigned __int64)Product;
}

__INTRIN_INLINE long __alpha_interlockedexchange(volatile long *Target, long Value)
{
    return __atomic_exchange_n(Target, Value, __ATOMIC_SEQ_CST);
}
#define _InterlockedExchange __alpha_interlockedexchange

__INTRIN_INLINE char __alpha_interlockedexchange8(volatile char *Target, char Value)
{
    return __atomic_exchange_n(Target, Value, __ATOMIC_SEQ_CST);
}
#define _InterlockedExchange8 __alpha_interlockedexchange8

__INTRIN_INLINE unsigned int __alpha_popcnt(unsigned int Value)
{
    return (unsigned int)__builtin_popcount(Value);
}
#define __popcnt __alpha_popcnt

__INTRIN_INLINE long __alpha_interlockedexchangeadd(volatile long *Target, long Value)
{
    return __atomic_fetch_add(Target, Value, __ATOMIC_SEQ_CST);
}
#define _InterlockedExchangeAdd __alpha_interlockedexchangeadd

__INTRIN_INLINE long __alpha_interlockedadd(volatile long *Target, long Value)
{
    return __atomic_add_fetch(Target, Value, __ATOMIC_SEQ_CST);
}
#define _InterlockedAdd __alpha_interlockedadd

__INTRIN_INLINE long __alpha_interlockedand(volatile long *Target, long Value)
{
    return __atomic_fetch_and(Target, Value, __ATOMIC_SEQ_CST);
}
#define _InterlockedAnd __alpha_interlockedand

__INTRIN_INLINE long __alpha_interlockedor(volatile long *Target, long Value)
{
    return __atomic_fetch_or(Target, Value, __ATOMIC_SEQ_CST);
}
#define _InterlockedOr __alpha_interlockedor

__INTRIN_INLINE long __alpha_interlockedxor(volatile long *Target, long Value)
{
    return __atomic_fetch_xor(Target, Value, __ATOMIC_SEQ_CST);
}
#define _InterlockedXor __alpha_interlockedxor

__INTRIN_INLINE long __alpha_interlockedincrement(volatile long *Target)
{
    return __atomic_add_fetch(Target, 1, __ATOMIC_SEQ_CST);
}
#define _InterlockedIncrement __alpha_interlockedincrement

__INTRIN_INLINE long __alpha_interlockeddecrement(volatile long *Target)
{
    return __atomic_sub_fetch(Target, 1, __ATOMIC_SEQ_CST);
}
#define _InterlockedDecrement __alpha_interlockeddecrement

__INTRIN_INLINE short __alpha_interlockedincrement16(volatile short *Target)
{
    return __atomic_add_fetch(Target, 1, __ATOMIC_SEQ_CST);
}
#define _InterlockedIncrement16 __alpha_interlockedincrement16

__INTRIN_INLINE short __alpha_interlockeddecrement16(volatile short *Target)
{
    return __atomic_sub_fetch(Target, 1, __ATOMIC_SEQ_CST);
}
#define _InterlockedDecrement16 __alpha_interlockeddecrement16

__INTRIN_INLINE short __alpha_interlockedcompareexchange16(volatile short *Target, short Value, short Expected)
{
    __atomic_compare_exchange_n(Target, &Expected, Value, 0, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST);
    return Expected;
}
#define _InterlockedCompareExchange16 __alpha_interlockedcompareexchange16

__INTRIN_INLINE void __alpha_debugbreak(void)
{
    __asm__ __volatile__("call_pal 0x80" ::: "memory");
}
#define __debugbreak __alpha_debugbreak

__INTRIN_INLINE long __alpha_interlockedcompareexchange(volatile long *Target, long Value, long Expected)
{
    __atomic_compare_exchange_n(Target, &Expected, Value, 0, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST);
    return Expected;
}
#define _InterlockedCompareExchange __alpha_interlockedcompareexchange

__INTRIN_INLINE __int64 __alpha_interlockedexchange64(volatile __int64 *Target, __int64 Value)
{
    return __atomic_exchange_n(Target, Value, __ATOMIC_SEQ_CST);
}
#define _InterlockedExchange64 __alpha_interlockedexchange64

__INTRIN_INLINE __int64 __alpha_interlockedexchangeadd64(volatile __int64 *Target, __int64 Value)
{
    return __atomic_fetch_add(Target, Value, __ATOMIC_SEQ_CST);
}
#define _InterlockedExchangeAdd64 __alpha_interlockedexchangeadd64

__INTRIN_INLINE __int64 __alpha_interlockedadd64(volatile __int64 *Target, __int64 Value)
{
    return __atomic_add_fetch(Target, Value, __ATOMIC_SEQ_CST);
}
#define _InterlockedAdd64 __alpha_interlockedadd64

__INTRIN_INLINE __int64 __alpha_interlockedand64(volatile __int64 *Target, __int64 Value)
{
    return __atomic_fetch_and(Target, Value, __ATOMIC_SEQ_CST);
}
#define _InterlockedAnd64 __alpha_interlockedand64

__INTRIN_INLINE __int64 __alpha_interlockedor64(volatile __int64 *Target, __int64 Value)
{
    return __atomic_fetch_or(Target, Value, __ATOMIC_SEQ_CST);
}
#define _InterlockedOr64 __alpha_interlockedor64

__INTRIN_INLINE __int64 __alpha_interlockedxor64(volatile __int64 *Target, __int64 Value)
{
    return __atomic_fetch_xor(Target, Value, __ATOMIC_SEQ_CST);
}
#define _InterlockedXor64 __alpha_interlockedxor64

__INTRIN_INLINE __int64 __alpha_interlockedincrement64(volatile __int64 *Target)
{
    return __atomic_add_fetch(Target, 1, __ATOMIC_SEQ_CST);
}
#define _InterlockedIncrement64 __alpha_interlockedincrement64

__INTRIN_INLINE __int64 __alpha_interlockeddecrement64(volatile __int64 *Target)
{
    return __atomic_sub_fetch(Target, 1, __ATOMIC_SEQ_CST);
}
#define _InterlockedDecrement64 __alpha_interlockeddecrement64

__INTRIN_INLINE __int64 __alpha_interlockedcompareexchange64(volatile __int64 *Target, __int64 Value, __int64 Expected)
{
    __atomic_compare_exchange_n(Target, &Expected, Value, 0, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST);
    return Expected;
}
#define _InterlockedCompareExchange64 __alpha_interlockedcompareexchange64

__INTRIN_INLINE void *__alpha_interlockedexchangepointer(void *volatile *Target, void *Value)
{
    return __atomic_exchange_n(Target, Value, __ATOMIC_SEQ_CST);
}
#define _InterlockedExchangePointer __alpha_interlockedexchangepointer

__INTRIN_INLINE void *__alpha_interlockedcompareexchangepointer(void *volatile *Target, void *Value, void *Expected)
{
    __atomic_compare_exchange_n(Target, &Expected, Value, 0, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST);
    return Expected;
}
#define _InterlockedCompareExchangePointer __alpha_interlockedcompareexchangepointer

__INTRIN_INLINE unsigned char __alpha_bitscanforward(unsigned long *Index, unsigned long Mask)
{
    if (!Mask) return 0;
    *Index = __builtin_ctzl(Mask);
    return 1;
}
#define _BitScanForward __alpha_bitscanforward

__INTRIN_INLINE unsigned char __alpha_bitscanreverse(unsigned long *Index, unsigned long Mask)
{
    if (!Mask) return 0;
    *Index = 31 - __builtin_clzl(Mask);
    return 1;
}
#define _BitScanReverse __alpha_bitscanreverse

__INTRIN_INLINE unsigned char __alpha_bitscanforward64(unsigned long *Index, unsigned __int64 Mask)
{
    if (!Mask) return 0;
    *Index = __builtin_ctzll(Mask);
    return 1;
}
#define _BitScanForward64 __alpha_bitscanforward64

__INTRIN_INLINE unsigned char __alpha_bitscanreverse64(unsigned long *Index, unsigned __int64 Mask)
{
    if (!Mask) return 0;
    *Index = 63 - __builtin_clzll(Mask);
    return 1;
}
#define _BitScanReverse64 __alpha_bitscanreverse64

__INTRIN_INLINE unsigned char __alpha_interlockedbittestandset64(volatile __int64 *Target, __int64 Bit)
{
    unsigned int Shift = (unsigned int)Bit & 63;
    __int64 Word = Bit / 64 - (Bit < 0 && Shift != 0);
    unsigned __int64 Mask = 1ULL << Shift;
    unsigned __int64 Old = __atomic_fetch_or((volatile unsigned __int64 *)Target + Word, Mask, __ATOMIC_SEQ_CST);
    return (unsigned char)((Old & Mask) != 0);
}
#define _interlockedbittestandset64 __alpha_interlockedbittestandset64

__INTRIN_INLINE unsigned char __alpha_interlockedbittestandreset64(volatile __int64 *Target, __int64 Bit)
{
    unsigned int Shift = (unsigned int)Bit & 63;
    __int64 Word = Bit / 64 - (Bit < 0 && Shift != 0);
    unsigned __int64 Mask = 1ULL << Shift;
    unsigned __int64 Old = __atomic_fetch_and((volatile unsigned __int64 *)Target + Word, ~Mask, __ATOMIC_SEQ_CST);
    return (unsigned char)((Old & Mask) != 0);
}
#define _interlockedbittestandreset64 __alpha_interlockedbittestandreset64

__INTRIN_INLINE unsigned __int64 __alpha_readtimestampcounter(void)
{
    unsigned __int64 Value;
    __asm__ __volatile__("rpcc %0" : "=r"(Value));
    return Value;
}
#define ReadTimeStampCounter __alpha_readtimestampcounter

__INTRIN_INLINE char __alpha_interlockedand8(volatile char *Target, char Value)
{
    return __atomic_fetch_and(Target, Value, __ATOMIC_SEQ_CST);
}
#define _InterlockedAnd8 __alpha_interlockedand8

__INTRIN_INLINE char __alpha_interlockedor8(volatile char *Target, char Value)
{
    return __atomic_fetch_or(Target, Value, __ATOMIC_SEQ_CST);
}
#define _InterlockedOr8 __alpha_interlockedor8

__INTRIN_INLINE char __alpha_interlockedcompareexchange8(volatile char *Target, char Value, char Expected)
{
    __atomic_compare_exchange_n(Target, &Expected, Value, 0, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST);
    return Expected;
}
#define _InterlockedCompareExchange8 __alpha_interlockedcompareexchange8

__INTRIN_INLINE unsigned char __alpha_interlockedbittestandset(volatile long *Target, long Bit)
{
    unsigned int Shift = (unsigned int)Bit & 31;
    long Word = Bit / 32 - (Bit < 0 && Shift != 0);
    unsigned long Mask = 1UL << Shift;
    unsigned long Old = __atomic_fetch_or((volatile unsigned long *)Target + Word, Mask, __ATOMIC_SEQ_CST);
    return (unsigned char)((Old & Mask) != 0);
}
#define _interlockedbittestandset __alpha_interlockedbittestandset

__INTRIN_INLINE unsigned char __alpha_interlockedbittestandreset(volatile long *Target, long Bit)
{
    unsigned int Shift = (unsigned int)Bit & 31;
    long Word = Bit / 32 - (Bit < 0 && Shift != 0);
    unsigned long Mask = 1UL << Shift;
    unsigned long Old = __atomic_fetch_and((volatile unsigned long *)Target + Word, ~Mask, __ATOMIC_SEQ_CST);
    return (unsigned char)((Old & Mask) != 0);
}
#define _interlockedbittestandreset __alpha_interlockedbittestandreset

__INTRIN_INLINE char __alpha_iso_volatile_load8(const volatile char *Source)
{
    return *Source;
}
#define __iso_volatile_load8 __alpha_iso_volatile_load8

__INTRIN_INLINE short __alpha_iso_volatile_load16(const volatile short *Source)
{
    return *Source;
}
#define __iso_volatile_load16 __alpha_iso_volatile_load16

__INTRIN_INLINE int __alpha_iso_volatile_load32(const volatile int *Source)
{
    return *Source;
}
#define __iso_volatile_load32 __alpha_iso_volatile_load32

__INTRIN_INLINE void __alpha_iso_volatile_store8(volatile char *Destination, char Value)
{
    *Destination = Value;
}
#define __iso_volatile_store8 __alpha_iso_volatile_store8

__INTRIN_INLINE void __alpha_iso_volatile_store16(volatile short *Destination, short Value)
{
    *Destination = Value;
}
#define __iso_volatile_store16 __alpha_iso_volatile_store16

__INTRIN_INLINE void __alpha_iso_volatile_store32(volatile int *Destination, int Value)
{
    *Destination = Value;
}
#define __iso_volatile_store32 __alpha_iso_volatile_store32

__INTRIN_INLINE unsigned short __alpha_byteswap_ushort(unsigned short Value)
{
    return __builtin_bswap16(Value);
}
#define _byteswap_ushort __alpha_byteswap_ushort

__INTRIN_INLINE unsigned long __alpha_byteswap_ulong(unsigned long Value)
{
    return __builtin_bswap32(Value);
}
#define _byteswap_ulong __alpha_byteswap_ulong

__INTRIN_INLINE unsigned int __alpha_rotl(unsigned int Value, int Shift)
{
    unsigned int Count = (unsigned int)Shift & 31U;
    return Count ? ((Value << Count) | (Value >> (32U - Count))) : Value;
}
#define _rotl __alpha_rotl

__INTRIN_INLINE unsigned __int64 __alpha_rotl64(unsigned __int64 Value, int Shift)
{
    unsigned int Count = (unsigned int)Shift & 63U;
    return Count ? ((Value << Count) | (Value >> (64U - Count))) : Value;
}
#define _rotl64 __alpha_rotl64

__INTRIN_INLINE unsigned __int64 __alpha_rotr64(unsigned __int64 Value, int Shift)
{
    unsigned int Count = (unsigned int)Shift & 63U;
    return Count ? ((Value >> Count) | (Value << (64U - Count))) : Value;
}
#define _rotr64 __alpha_rotr64

__INTRIN_INLINE unsigned __int64 __alpha_ull_rshift(unsigned __int64 Mask, int Bits)
{
    return Mask >> ((unsigned int)Bits & 63U);
}
#define __ull_rshift __alpha_ull_rshift

__INTRIN_INLINE void __alpha_disable(void)
{
    register unsigned __int64 Ipl __asm__("$16") = 7;
    __asm__ __volatile__("mb\n\tcall_pal 0x35\n\tmb" : "+r"(Ipl) : : "$0", "memory");
}
#define _disable __alpha_disable

__INTRIN_INLINE void __alpha_enable(void)
{
    register unsigned __int64 Ipl __asm__("$16") = 0;
    __asm__ __volatile__("mb\n\tcall_pal 0x35\n\tmb" : "+r"(Ipl) : : "$0", "memory");
}
#define _enable __alpha_enable

__INTRIN_INLINE __attribute__((noreturn)) void __alpha_fastfail(unsigned int Code)
{
    register unsigned __int64 Arg __asm__("$16") = Code;
    __asm__ __volatile__("call_pal 0x80" : : "r"(Arg) : "memory");
    for (;;) {}
}
#define __fastfail __alpha_fastfail

static __inline__ unsigned char __alpha_interlockedcompareexchange128(
    volatile __int64 *Destination,
    __int64 ExchangeHigh,
    __int64 ExchangeLow,
    __int64 *ComparandResult)
{
    static volatile long Lock = 0;
    unsigned char Matched = 0;
    while (__atomic_exchange_n(&Lock, 1, __ATOMIC_ACQUIRE)) {}
    if (Destination[0] == ComparandResult[0] && Destination[1] == ComparandResult[1])
    {
        Destination[0] = ExchangeLow;
        Destination[1] = ExchangeHigh;
        Matched = 1;
    }
    else
    {
        ComparandResult[0] = Destination[0];
        ComparandResult[1] = Destination[1];
    }
    __atomic_store_n(&Lock, 0, __ATOMIC_RELEASE);
    return Matched;
}
#define _InterlockedCompareExchange128 __alpha_interlockedcompareexchange128

__INTRIN_INLINE short __alpha_interlockedor16(volatile short *Target, short Value)
{
    return __atomic_fetch_or(Target, Value, __ATOMIC_SEQ_CST);
}
#define _InterlockedOr16 __alpha_interlockedor16

__INTRIN_INLINE short __alpha_interlockedand16(volatile short *Target, short Value)
{
    return __atomic_fetch_and(Target, Value, __ATOMIC_SEQ_CST);
}
#define _InterlockedAnd16 __alpha_interlockedand16

__INTRIN_INLINE short __alpha_interlockedxor16(volatile short *Target, short Value)
{
    return __atomic_fetch_xor(Target, Value, __ATOMIC_SEQ_CST);
}
#define _InterlockedXor16 __alpha_interlockedxor16

__INTRIN_INLINE unsigned char __alpha_rotl8(unsigned char Value, unsigned char Shift)
{
    Shift &= 7;
    return (unsigned char)((Value << Shift) | (Value >> ((8 - Shift) & 7)));
}
#define _rotl8 __alpha_rotl8

__INTRIN_INLINE unsigned char __alpha_rotr8(unsigned char Value, unsigned char Shift)
{
    Shift &= 7;
    return (unsigned char)((Value >> Shift) | (Value << ((8 - Shift) & 7)));
}
#define _rotr8 __alpha_rotr8

#ifdef __cplusplus
}
#endif
