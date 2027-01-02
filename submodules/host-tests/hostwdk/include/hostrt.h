/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test-side controls of the host kernel runtime (hostrt.c)
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#ifndef _HOSTRT_H
#define _HOSTRT_H

#include <stdio.h>
#include <stdlib.h>

#ifdef __cplusplus
extern "C" {
#endif

/* HostIrql is the IRQL KeGetCurrentIrql reads, which a test sets */
#include <hostarchrt.h>
VOID HostSetInterruptTime(ULONG64 Time);
ULONG64 HostGetInterruptTime(VOID);
VOID HostSetSystemTime(ULONG64 Time);
extern LONG HostPoolFailAfter;
extern ULONG HostPoolAllocations, HostPoolFrees, HostCompletedIrps, HostWaitCalls, HostDelayCalls;
extern LONG HostObjectReferences;
extern ULONG HostPoolLastType;

__attribute__((noreturn)) VOID HostFail(PCSTR Format, ...);
VOID HostRunDpc(PRKDPC Dpc);
VOID HostExpireTimer(PKTIMER Timer);
BOOLEAN HostTimerSet(PKTIMER Timer);
ULONG HostRunWorkItems(VOID);
ULONG HostQueuedWorkItems(VOID);
VOID HostInitializeIrp(PIRP Irp, USHORT Size, CCHAR StackSize);
VOID HostUseProcessorBlock(PVOID Pcr);
PUCHAR HostProcessorBlock(ULONG Offset);
VOID HostArchInitializeProcessorBlock(PUCHAR Pcr, PVOID Thread);

/* A fault the test expects: the hook runs first and returns TRUE once it made the access valid; otherwise the fault is
   raised as STATUS_ACCESS_VIOLATION to the innermost guarded block */
extern BOOLEAN (*HostFaultHook)(PVOID Address);
PIRP HostAllocateIrp(CCHAR StackSize);

#ifdef __cplusplus
}
#endif

#include <hostcheck.h>

#endif
