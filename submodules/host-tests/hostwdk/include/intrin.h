/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The compiler intrinsics the WDK headers use, as host functions: weak defaults in hostrt.c a test can replace
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#ifndef _HOST_INTRIN_H
#define _HOST_INTRIN_H

#define _INTRIN_H_
#include <hostarchtypes.h>

/* winnt.h includes this file before it defines the base types the declarations below use */
typedef char CHAR;
typedef unsigned char UCHAR;
typedef short SHORT;
typedef unsigned short USHORT;
typedef int LONG;
typedef unsigned int ULONG;
typedef long long LONG64;
typedef unsigned long long ULONG64;
typedef void *PVOID;
#ifndef VOID
#define VOID void
#define _HOST_INTRIN_VOID
#endif

/* Host names, so neither the headers nor a test reach a compiler builtin of the same name, and a test can replace any of them */
#define _InterlockedIncrement HostIntrinsic_InterlockedIncrement
#define _InterlockedDecrement HostIntrinsic_InterlockedDecrement
#define _InterlockedExchange HostIntrinsic_InterlockedExchange
#define _InterlockedExchangeAdd HostIntrinsic_InterlockedExchangeAdd
#define _InterlockedCompareExchange HostIntrinsic_InterlockedCompareExchange
#define _InterlockedOr HostIntrinsic_InterlockedOr
#define _InterlockedAnd HostIntrinsic_InterlockedAnd
#define _InterlockedXor HostIntrinsic_InterlockedXor
#define _InterlockedIncrement16 HostIntrinsic_InterlockedIncrement16
#define _InterlockedDecrement16 HostIntrinsic_InterlockedDecrement16
#define _InterlockedExchange16 HostIntrinsic_InterlockedExchange16
#define _InterlockedCompareExchange16 HostIntrinsic_InterlockedCompareExchange16
#define _InterlockedOr16 HostIntrinsic_InterlockedOr16
#define _InterlockedAnd16 HostIntrinsic_InterlockedAnd16
#define _InterlockedXor16 HostIntrinsic_InterlockedXor16
#define _InterlockedExchange8 HostIntrinsic_InterlockedExchange8
#define _InterlockedExchangeAdd8 HostIntrinsic_InterlockedExchangeAdd8
#define _InterlockedCompareExchange8 HostIntrinsic_InterlockedCompareExchange8
#define _InterlockedOr8 HostIntrinsic_InterlockedOr8
#define _InterlockedAnd8 HostIntrinsic_InterlockedAnd8
#define _InterlockedXor8 HostIntrinsic_InterlockedXor8
#define _InterlockedIncrement64 HostIntrinsic_InterlockedIncrement64
#define _InterlockedDecrement64 HostIntrinsic_InterlockedDecrement64
#define _InterlockedExchange64 HostIntrinsic_InterlockedExchange64
#define _InterlockedExchangeAdd64 HostIntrinsic_InterlockedExchangeAdd64
#define _InterlockedCompareExchange64 HostIntrinsic_InterlockedCompareExchange64
#define _InterlockedOr64 HostIntrinsic_InterlockedOr64
#define _InterlockedAnd64 HostIntrinsic_InterlockedAnd64
#define _InterlockedXor64 HostIntrinsic_InterlockedXor64
#define _InterlockedCompareExchange128 HostIntrinsic_InterlockedCompareExchange128
#define _InterlockedExchangePointer HostIntrinsic_InterlockedExchangePointer
#define _InterlockedCompareExchangePointer HostIntrinsic_InterlockedCompareExchangePointer
#define _interlockedbittestandset HostIntrinsic_interlockedbittestandset
#define _interlockedbittestandreset HostIntrinsic_interlockedbittestandreset
#define _interlockedbittestandset64 HostIntrinsic_interlockedbittestandset64
#define _interlockedbittestandreset64 HostIntrinsic_interlockedbittestandreset64
#define _interlockedbittestandcomplement HostIntrinsic_interlockedbittestandcomplement
#define _interlockedbittestandcomplement64 HostIntrinsic_interlockedbittestandcomplement64
#define _InterlockedAddLargeStatistic HostIntrinsic_InterlockedAddLargeStatistic
#define _BitScanForward HostIntrinsic_BitScanForward
#define _BitScanReverse HostIntrinsic_BitScanReverse
#define _BitScanForward64 HostIntrinsic_BitScanForward64
#define _BitScanReverse64 HostIntrinsic_BitScanReverse64
#define _bittest HostIntrinsic_bittest
#define _bittestandset HostIntrinsic_bittestandset
#define _bittestandreset HostIntrinsic_bittestandreset
#define _bittestandcomplement HostIntrinsic_bittestandcomplement
#define _bittest64 HostIntrinsic_bittest64
#define _bittestandset64 HostIntrinsic_bittestandset64
#define _bittestandreset64 HostIntrinsic_bittestandreset64
#define _bittestandcomplement64 HostIntrinsic_bittestandcomplement64
#define _byteswap_uint64 HostIntrinsic_byteswap_uint64
#define _disable HostIntrinsic_disable
#define _enable HostIntrinsic_enable
#define __debugbreak HostIntrinsic__debugbreak
#define __fastfail HostIntrinsic__fastfail
#define __nop HostIntrinsic__nop

#ifndef _M_AMD64
#define __iso_volatile_load8(p) (*(const volatile char *)(p))
#define __iso_volatile_load16(p) (*(const volatile short *)(p))
#define __iso_volatile_load32(p) (*(const volatile int *)(p))
#define __iso_volatile_load64(p) (*(const volatile long long *)(p))
#define __iso_volatile_store8(p, v) (*(volatile char *)(p) = (v))
#define __iso_volatile_store16(p, v) (*(volatile short *)(p) = (v))
#define __iso_volatile_store32(p, v) (*(volatile int *)(p) = (v))
#define __iso_volatile_store64(p, v) (*(volatile long long *)(p) = (v))
#endif

#include <hostarchnames.h>

#ifdef __cplusplus
extern "C" {
#endif
LONG _InterlockedIncrement(LONG volatile *Addend);
LONG _InterlockedDecrement(LONG volatile *Addend);
LONG _InterlockedExchange(LONG volatile *Target, LONG Value);
LONG _InterlockedExchangeAdd(LONG volatile *Addend, LONG Value);
LONG _InterlockedCompareExchange(LONG volatile *Destination, LONG Exchange, LONG Comperand);
LONG _InterlockedOr(LONG volatile *Destination, LONG Value);
LONG _InterlockedAnd(LONG volatile *Destination, LONG Value);
LONG _InterlockedXor(LONG volatile *Destination, LONG Value);
SHORT _InterlockedIncrement16(SHORT volatile *Addend);
SHORT _InterlockedDecrement16(SHORT volatile *Addend);
SHORT _InterlockedExchange16(SHORT volatile *Target, SHORT Value);
SHORT _InterlockedCompareExchange16(SHORT volatile *Destination, SHORT Exchange, SHORT Comperand);
SHORT _InterlockedOr16(SHORT volatile *Destination, SHORT Value);
SHORT _InterlockedAnd16(SHORT volatile *Destination, SHORT Value);
SHORT _InterlockedXor16(SHORT volatile *Destination, SHORT Value);
CHAR _InterlockedExchange8(CHAR volatile *Target, CHAR Value);
CHAR _InterlockedExchangeAdd8(CHAR volatile *Addend, CHAR Value);
CHAR _InterlockedCompareExchange8(CHAR volatile *Destination, CHAR Exchange, CHAR Comperand);
CHAR _InterlockedOr8(CHAR volatile *Destination, CHAR Value);
CHAR _InterlockedAnd8(CHAR volatile *Destination, CHAR Value);
CHAR _InterlockedXor8(CHAR volatile *Destination, CHAR Value);
LONG64 _InterlockedIncrement64(LONG64 volatile *Addend);
LONG64 _InterlockedDecrement64(LONG64 volatile *Addend);
LONG64 _InterlockedExchange64(LONG64 volatile *Target, LONG64 Value);
LONG64 _InterlockedExchangeAdd64(LONG64 volatile *Addend, LONG64 Value);
LONG64 _InterlockedCompareExchange64(LONG64 volatile *Destination, LONG64 Exchange, LONG64 Comperand);
LONG64 _InterlockedOr64(LONG64 volatile *Destination, LONG64 Value);
LONG64 _InterlockedAnd64(LONG64 volatile *Destination, LONG64 Value);
LONG64 _InterlockedXor64(LONG64 volatile *Destination, LONG64 Value);
UCHAR _InterlockedCompareExchange128(LONG64 volatile *Destination, LONG64 ExchangeHigh, LONG64 ExchangeLow, LONG64 *ComparandResult);
PVOID _InterlockedExchangePointer(PVOID volatile *Target, PVOID Value);
PVOID _InterlockedCompareExchangePointer(PVOID volatile *Destination, PVOID Exchange, PVOID Comperand);
UCHAR _interlockedbittestandset(LONG volatile *Base, LONG Bit);
UCHAR _interlockedbittestandreset(LONG volatile *Base, LONG Bit);
UCHAR _interlockedbittestandset64(LONG64 volatile *Base, LONG64 Bit);
UCHAR _interlockedbittestandreset64(LONG64 volatile *Base, LONG64 Bit);
UCHAR _interlockedbittestandcomplement(LONG volatile *Base, LONG Bit);
UCHAR _interlockedbittestandcomplement64(LONG64 volatile *Base, LONG64 Bit);
#define _InterlockedBitTestAndSet _interlockedbittestandset
#define _InterlockedBitTestAndReset _interlockedbittestandreset
#define _InterlockedBitTestAndSet64 _interlockedbittestandset64
#define _InterlockedBitTestAndReset64 _interlockedbittestandreset64
#define _InterlockedBitTestAndComplement _interlockedbittestandcomplement
#define _InterlockedBitTestAndComplement64 _interlockedbittestandcomplement64
VOID _InterlockedAddLargeStatistic(LONG64 volatile *Addend, LONG Value);

UCHAR _BitScanForward(ULONG *Index, ULONG Mask);
UCHAR _BitScanReverse(ULONG *Index, ULONG Mask);
UCHAR _BitScanForward64(ULONG *Index, ULONG64 Mask);
UCHAR _BitScanReverse64(ULONG *Index, ULONG64 Mask);
UCHAR _bittest(LONG const *Base, LONG Bit);
UCHAR _bittestandset(LONG *Base, LONG Bit);
UCHAR _bittestandreset(LONG *Base, LONG Bit);
UCHAR _bittestandcomplement(LONG *Base, LONG Bit);
UCHAR _bittest64(LONG64 const *Base, LONG64 Bit);
UCHAR _bittestandset64(LONG64 *Base, LONG64 Bit);
UCHAR _bittestandreset64(LONG64 *Base, LONG64 Bit);
UCHAR _bittestandcomplement64(LONG64 *Base, LONG64 Bit);
ULONG64 _byteswap_uint64(ULONG64 Value);

/* Barriers and plain volatile accesses */
#define _ReadWriteBarrier() __atomic_signal_fence(__ATOMIC_SEQ_CST)
#define _ReadBarrier() __atomic_signal_fence(__ATOMIC_SEQ_CST)
#define _WriteBarrier() __atomic_signal_fence(__ATOMIC_SEQ_CST)

VOID _disable(VOID);
VOID _enable(VOID);
VOID __debugbreak(VOID);
VOID __fastfail(ULONG Code);
VOID __nop(VOID);
#ifdef __cplusplus
}
#endif
#include <hostarch.h>

#define __stosb(d, v, n) memset((d), (v), (n))
#define __stosq(d, v, n) do { ULONG64 *_d = (ULONG64 *)(d); size_t _n = (n); while (_n--) *_d++ = (v); } while (0)
#define __stosd(d, v, n) do { ULONG *_d = (ULONG *)(d); size_t _n = (n); while (_n--) *_d++ = (v); } while (0)
#define __stosw(d, v, n) do { USHORT *_d = (USHORT *)(d); size_t _n = (n); while (_n--) *_d++ = (v); } while (0)
#define __movsb(d, s, n) memmove((d), (s), (n))
#define __movsq(d, s, n) memmove((d), (s), (n) * 8)
#define __movsd(d, s, n) memmove((d), (s), (n) * 4)
#define __movsw(d, s, n) memmove((d), (s), (n) * 2)

#define __popcnt(x) ((UINT)__builtin_popcount(x))
#define __popcnt16(x) ((USHORT)__builtin_popcount((USHORT)(x)))
#define __popcnt64(x) ((ULONG64)__builtin_popcountll(x))
#define __lzcnt(x) ((x) ? (UINT)__builtin_clz(x) : 32U)
#define __lzcnt64(x) ((x) ? (ULONG64)__builtin_clzll(x) : 64ULL)
#define _byteswap_ushort(x) __builtin_bswap16(x)
#define _byteswap_ulong(x) __builtin_bswap32(x)
#define __umulh(a, b) ((ULONG64)(((unsigned __int128)(a) * (b)) >> 64))
#define __mulh(a, b) ((LONG64)(((__int128)(a) * (b)) >> 64))
#define _umul128(a, b, h) ({ unsigned __int128 _r = (unsigned __int128)(a) * (b); *(h) = (ULONG64)(_r >> 64); (ULONG64)_r; })
#define _mul128(a, b, h) ({ __int128 _r = (__int128)(a) * (b); *(h) = (LONG64)(_r >> 64); (LONG64)_r; })
#define __shiftleft128(lo, hi, s) ((ULONG64)((((((unsigned __int128)(hi)) << 64) | (lo)) << ((s) & 63)) >> 64))
#define __shiftright128(lo, hi, s) ((ULONG64)(((((unsigned __int128)(hi)) << 64) | (lo)) >> ((s) & 63)))
#define __ll_lshift(Mask, Bit) ((ULONG64)(Mask) << ((Bit) & 63))
#define __ll_rshift(Mask, Bit) ((LONG64)(Mask) >> ((Bit) & 63))
#define __ull_rshift(Mask, Bit) ((ULONG64)(Mask) >> ((Bit) & 63))
#define _AddressOfReturnAddress() __builtin_frame_address(0)
#define _ReturnAddress() __builtin_return_address(0)
#if !__has_builtin(__assume)
#define __assume(x) ((void)0)
#endif

#ifdef _HOST_INTRIN_VOID
#undef VOID
#undef _HOST_INTRIN_VOID
#endif

#endif
