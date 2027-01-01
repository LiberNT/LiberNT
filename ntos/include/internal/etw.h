/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Kernel logger event sources
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

typedef struct _ETWP_KERNEL_TIMING
{
    LONGLONG InitialTime;
    LONG Generation;
} ETWP_KERNEL_TIMING, *PETWP_KERNEL_TIMING;

extern volatile LONG EtwpKernelLoggerId;

BOOLEAN EtwpBeginKernelEvent(_Out_ PETWP_KERNEL_TIMING Timing);
VOID EtwpEndDpc(_In_ PETWP_KERNEL_TIMING Timing, _In_ UCHAR Type, _In_ PKDEFERRED_ROUTINE Routine);
BOOLEAN NTAPI KiCallInterruptServiceRoutine(_In_ PKINTERRUPT Interrupt);
VOID EtwpEndInterrupt(_In_ PETWP_KERNEL_TIMING Timing, _In_ PKINTERRUPT Interrupt, _In_ BOOLEAN Handled);
VOID EtwpEndFault(_In_ PETWP_KERNEL_TIMING Timing, _In_ NTSTATUS Kind, _In_ PVOID Address, _In_opt_ PVOID Pc);
VOID EtwpHardFault(_In_ PETWP_KERNEL_TIMING Timing, _In_ PVOID Address, _In_opt_ PVOID File,
                   _In_ ULONG64 Offset, _In_ ULONG Bytes);
