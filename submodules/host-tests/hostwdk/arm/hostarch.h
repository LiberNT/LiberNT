/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The ARMv7 processor for a host test: weak defaults in hostarch.c a test can replace
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <hostasm.h>
/* The layouts the source asserts are those of 32-bit pointers; the target build checks them */
#undef C_ASSERT
#define C_ASSERT(Expression) extern int HostLayoutOfTheTarget

#define _ARM_BARRIER_ISH 0xB
#define _ARM_BARRIER_SY 0xF
VOID __dmb(unsigned int Type);
VOID __dsb(unsigned int Type);
VOID __isb(unsigned int Type);
VOID __yield(VOID);
VOID __wfi(VOID);
VOID __emit(unsigned int Instruction);
/* Pointer-sized, as TPIDRPRW and TPIDRURO hold the processor block and the current thread */
ULONG64 _MoveFromCoprocessor(unsigned int Coprocessor, unsigned int Op1, unsigned int Crn, unsigned int Crm, unsigned int Op2);
VOID _MoveToCoprocessor(unsigned int Value, unsigned int Coprocessor, unsigned int Op1, unsigned int Crn, unsigned int Crm, unsigned int Op2);
ULONG HostReadCp15(ULONG Crn, ULONG Op1, ULONG Crm, ULONG Op2);
VOID HostWriteCp15(ULONG Crn, ULONG Op1, ULONG Crm, ULONG Op2, ULONG64 Value);
