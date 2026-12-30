/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The ARM64 intrinsics: weak defaults in hostarch.c a test can replace
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#ifdef __cplusplus
extern "C" {
#endif
/* Processor state: x18 points to a host processor block, which holds the IRQL; the interrupt masks are per host thread */
UCHAR __readx18byte(ULONG Offset);
USHORT __readx18word(ULONG Offset);
ULONG __readx18dword(ULONG Offset);
ULONG64 __readx18qword(ULONG Offset);
VOID __writex18byte(ULONG Offset, UCHAR Data);
VOID __writex18word(ULONG Offset, USHORT Data);
VOID __writex18dword(ULONG Offset, ULONG Data);
VOID __writex18qword(ULONG Offset, ULONG64 Data);
ULONG64 __getReg(int Register);
LONG64 _ReadStatusReg(int Register);
VOID _WriteStatusReg(int Register, LONG64 Value);
#include "sdk/include/vcruntime/arm64intr.h"
VOID __yield(VOID);
VOID __wfi(VOID);
VOID __wfe(VOID);
VOID __sev(VOID);
VOID __break(int Code);
VOID __emit(unsigned int Instruction);
unsigned int __sys(int Operation, LONG64 Value);
VOID __prefetch(const void *Address);
VOID __prefetch2(const void *Address, UCHAR Operation);
CHAR _InterlockedAnd8_nf(CHAR volatile *Destination, CHAR Value);
CHAR _InterlockedAnd8_acq(CHAR volatile *Destination, CHAR Value);
CHAR _InterlockedAnd8_rel(CHAR volatile *Destination, CHAR Value);
SHORT _InterlockedAnd16_nf(SHORT volatile *Destination, SHORT Value);
SHORT _InterlockedAnd16_acq(SHORT volatile *Destination, SHORT Value);
SHORT _InterlockedAnd16_rel(SHORT volatile *Destination, SHORT Value);
LONG _InterlockedAnd_nf(LONG volatile *Destination, LONG Value);
LONG _InterlockedAnd_acq(LONG volatile *Destination, LONG Value);
LONG _InterlockedAnd_rel(LONG volatile *Destination, LONG Value);
LONG64 _InterlockedAnd64_nf(LONG64 volatile *Destination, LONG64 Value);
LONG64 _InterlockedAnd64_acq(LONG64 volatile *Destination, LONG64 Value);
LONG64 _InterlockedAnd64_rel(LONG64 volatile *Destination, LONG64 Value);
CHAR _InterlockedOr8_nf(CHAR volatile *Destination, CHAR Value);
CHAR _InterlockedOr8_acq(CHAR volatile *Destination, CHAR Value);
CHAR _InterlockedOr8_rel(CHAR volatile *Destination, CHAR Value);
SHORT _InterlockedOr16_nf(SHORT volatile *Destination, SHORT Value);
SHORT _InterlockedOr16_acq(SHORT volatile *Destination, SHORT Value);
SHORT _InterlockedOr16_rel(SHORT volatile *Destination, SHORT Value);
LONG _InterlockedOr_nf(LONG volatile *Destination, LONG Value);
LONG _InterlockedOr_acq(LONG volatile *Destination, LONG Value);
LONG _InterlockedOr_rel(LONG volatile *Destination, LONG Value);
LONG64 _InterlockedOr64_nf(LONG64 volatile *Destination, LONG64 Value);
LONG64 _InterlockedOr64_acq(LONG64 volatile *Destination, LONG64 Value);
LONG64 _InterlockedOr64_rel(LONG64 volatile *Destination, LONG64 Value);
CHAR _InterlockedXor8_nf(CHAR volatile *Destination, CHAR Value);
CHAR _InterlockedXor8_acq(CHAR volatile *Destination, CHAR Value);
CHAR _InterlockedXor8_rel(CHAR volatile *Destination, CHAR Value);
SHORT _InterlockedXor16_nf(SHORT volatile *Destination, SHORT Value);
SHORT _InterlockedXor16_acq(SHORT volatile *Destination, SHORT Value);
SHORT _InterlockedXor16_rel(SHORT volatile *Destination, SHORT Value);
LONG _InterlockedXor_nf(LONG volatile *Destination, LONG Value);
LONG _InterlockedXor_acq(LONG volatile *Destination, LONG Value);
LONG _InterlockedXor_rel(LONG volatile *Destination, LONG Value);
LONG64 _InterlockedXor64_nf(LONG64 volatile *Destination, LONG64 Value);
LONG64 _InterlockedXor64_acq(LONG64 volatile *Destination, LONG64 Value);
LONG64 _InterlockedXor64_rel(LONG64 volatile *Destination, LONG64 Value);
CHAR _InterlockedExchangeAdd8_nf(CHAR volatile *Destination, CHAR Value);
CHAR _InterlockedExchangeAdd8_acq(CHAR volatile *Destination, CHAR Value);
CHAR _InterlockedExchangeAdd8_rel(CHAR volatile *Destination, CHAR Value);
SHORT _InterlockedExchangeAdd16_nf(SHORT volatile *Destination, SHORT Value);
SHORT _InterlockedExchangeAdd16_acq(SHORT volatile *Destination, SHORT Value);
SHORT _InterlockedExchangeAdd16_rel(SHORT volatile *Destination, SHORT Value);
LONG _InterlockedExchangeAdd_nf(LONG volatile *Destination, LONG Value);
LONG _InterlockedExchangeAdd_acq(LONG volatile *Destination, LONG Value);
LONG _InterlockedExchangeAdd_rel(LONG volatile *Destination, LONG Value);
LONG64 _InterlockedExchangeAdd64_nf(LONG64 volatile *Destination, LONG64 Value);
LONG64 _InterlockedExchangeAdd64_acq(LONG64 volatile *Destination, LONG64 Value);
LONG64 _InterlockedExchangeAdd64_rel(LONG64 volatile *Destination, LONG64 Value);
CHAR _InterlockedExchange8_nf(CHAR volatile *Target, CHAR Value);
CHAR _InterlockedCompareExchange8_nf(CHAR volatile *Destination, CHAR Exchange, CHAR Comperand);
CHAR _InterlockedExchange8_acq(CHAR volatile *Target, CHAR Value);
CHAR _InterlockedCompareExchange8_acq(CHAR volatile *Destination, CHAR Exchange, CHAR Comperand);
CHAR _InterlockedExchange8_rel(CHAR volatile *Target, CHAR Value);
CHAR _InterlockedCompareExchange8_rel(CHAR volatile *Destination, CHAR Exchange, CHAR Comperand);
SHORT _InterlockedExchange16_nf(SHORT volatile *Target, SHORT Value);
SHORT _InterlockedCompareExchange16_nf(SHORT volatile *Destination, SHORT Exchange, SHORT Comperand);
SHORT _InterlockedIncrement16_nf(SHORT volatile *Addend);
SHORT _InterlockedDecrement16_nf(SHORT volatile *Addend);
SHORT _InterlockedExchange16_acq(SHORT volatile *Target, SHORT Value);
SHORT _InterlockedCompareExchange16_acq(SHORT volatile *Destination, SHORT Exchange, SHORT Comperand);
SHORT _InterlockedIncrement16_acq(SHORT volatile *Addend);
SHORT _InterlockedDecrement16_acq(SHORT volatile *Addend);
SHORT _InterlockedExchange16_rel(SHORT volatile *Target, SHORT Value);
SHORT _InterlockedCompareExchange16_rel(SHORT volatile *Destination, SHORT Exchange, SHORT Comperand);
SHORT _InterlockedIncrement16_rel(SHORT volatile *Addend);
SHORT _InterlockedDecrement16_rel(SHORT volatile *Addend);
LONG _InterlockedExchange_nf(LONG volatile *Target, LONG Value);
LONG _InterlockedCompareExchange_nf(LONG volatile *Destination, LONG Exchange, LONG Comperand);
LONG _InterlockedIncrement_nf(LONG volatile *Addend);
LONG _InterlockedDecrement_nf(LONG volatile *Addend);
LONG _InterlockedExchange_acq(LONG volatile *Target, LONG Value);
LONG _InterlockedCompareExchange_acq(LONG volatile *Destination, LONG Exchange, LONG Comperand);
LONG _InterlockedIncrement_acq(LONG volatile *Addend);
LONG _InterlockedDecrement_acq(LONG volatile *Addend);
LONG _InterlockedExchange_rel(LONG volatile *Target, LONG Value);
LONG _InterlockedCompareExchange_rel(LONG volatile *Destination, LONG Exchange, LONG Comperand);
LONG _InterlockedIncrement_rel(LONG volatile *Addend);
LONG _InterlockedDecrement_rel(LONG volatile *Addend);
LONG64 _InterlockedExchange64_nf(LONG64 volatile *Target, LONG64 Value);
LONG64 _InterlockedCompareExchange64_nf(LONG64 volatile *Destination, LONG64 Exchange, LONG64 Comperand);
LONG64 _InterlockedIncrement64_nf(LONG64 volatile *Addend);
LONG64 _InterlockedDecrement64_nf(LONG64 volatile *Addend);
LONG64 _InterlockedExchange64_acq(LONG64 volatile *Target, LONG64 Value);
LONG64 _InterlockedCompareExchange64_acq(LONG64 volatile *Destination, LONG64 Exchange, LONG64 Comperand);
LONG64 _InterlockedIncrement64_acq(LONG64 volatile *Addend);
LONG64 _InterlockedDecrement64_acq(LONG64 volatile *Addend);
LONG64 _InterlockedExchange64_rel(LONG64 volatile *Target, LONG64 Value);
LONG64 _InterlockedCompareExchange64_rel(LONG64 volatile *Destination, LONG64 Exchange, LONG64 Comperand);
LONG64 _InterlockedIncrement64_rel(LONG64 volatile *Addend);
LONG64 _InterlockedDecrement64_rel(LONG64 volatile *Addend);
LONG _InterlockedAdd(LONG volatile *Addend, LONG Value);
LONG _InterlockedAdd_nf(LONG volatile *Addend, LONG Value);
LONG _InterlockedAdd_acq(LONG volatile *Addend, LONG Value);
LONG _InterlockedAdd_rel(LONG volatile *Addend, LONG Value);
LONG64 _InterlockedAdd64(LONG64 volatile *Addend, LONG64 Value);
LONG64 _InterlockedAdd64_nf(LONG64 volatile *Addend, LONG64 Value);
LONG64 _InterlockedAdd64_acq(LONG64 volatile *Addend, LONG64 Value);
LONG64 _InterlockedAdd64_rel(LONG64 volatile *Addend, LONG64 Value);
PVOID _InterlockedExchangePointer_nf(PVOID volatile *Target, PVOID Value);
PVOID _InterlockedCompareExchangePointer_nf(PVOID volatile *Destination, PVOID Exchange, PVOID Comperand);
UCHAR _InterlockedCompareExchange128_nf(LONG64 volatile *Destination, LONG64 ExchangeHigh, LONG64 ExchangeLow, LONG64 *ComparandResult);
PVOID _InterlockedExchangePointer_acq(PVOID volatile *Target, PVOID Value);
PVOID _InterlockedCompareExchangePointer_acq(PVOID volatile *Destination, PVOID Exchange, PVOID Comperand);
UCHAR _InterlockedCompareExchange128_acq(LONG64 volatile *Destination, LONG64 ExchangeHigh, LONG64 ExchangeLow, LONG64 *ComparandResult);
PVOID _InterlockedExchangePointer_rel(PVOID volatile *Target, PVOID Value);
PVOID _InterlockedCompareExchangePointer_rel(PVOID volatile *Destination, PVOID Exchange, PVOID Comperand);
UCHAR _InterlockedCompareExchange128_rel(LONG64 volatile *Destination, LONG64 ExchangeHigh, LONG64 ExchangeLow, LONG64 *ComparandResult);
UCHAR _interlockedbittestandset_nf(LONG volatile *Base, LONG Bit);
UCHAR _interlockedbittestandset_acq(LONG volatile *Base, LONG Bit);
UCHAR _interlockedbittestandset_rel(LONG volatile *Base, LONG Bit);
UCHAR _interlockedbittestandreset_nf(LONG volatile *Base, LONG Bit);
UCHAR _interlockedbittestandreset_acq(LONG volatile *Base, LONG Bit);
UCHAR _interlockedbittestandreset_rel(LONG volatile *Base, LONG Bit);
UCHAR _interlockedbittestandset64_nf(LONG64 volatile *Base, LONG64 Bit);
UCHAR _interlockedbittestandset64_acq(LONG64 volatile *Base, LONG64 Bit);
UCHAR _interlockedbittestandset64_rel(LONG64 volatile *Base, LONG64 Bit);
UCHAR _interlockedbittestandreset64_nf(LONG64 volatile *Base, LONG64 Bit);
UCHAR _interlockedbittestandreset64_acq(LONG64 volatile *Base, LONG64 Bit);
UCHAR _interlockedbittestandreset64_rel(LONG64 volatile *Base, LONG64 Bit);
#define __iso_volatile_load8(p) (*(const volatile char *)(p))
#define __iso_volatile_load16(p) (*(const volatile short *)(p))
#define __iso_volatile_load32(p) (*(const volatile int *)(p))
#define __iso_volatile_load64(p) (*(const volatile long long *)(p))
#define __iso_volatile_store8(p, v) (*(volatile char *)(p) = (v))
#define __iso_volatile_store16(p, v) (*(volatile short *)(p) = (v))
#define __iso_volatile_store32(p, v) (*(volatile int *)(p) = (v))
#define __iso_volatile_store64(p, v) (*(volatile long long *)(p) = (v))
#ifdef __cplusplus
}
#endif
