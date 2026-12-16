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

/* The IRQL is CR8 of the calling host thread: KeGetCurrentIrql reads it, a test sets it */
#define HostIrql HostCr8
VOID HostSetInterruptTime(ULONG64 Time);
ULONG64 HostGetInterruptTime(VOID);
VOID HostSetSystemTime(ULONG64 Time);
extern LONG HostPoolFailAfter;
extern ULONG HostPoolAllocations, HostPoolFrees, HostCompletedIrps, HostWaitCalls, HostDelayCalls;
extern LONG HostObjectReferences;

__attribute__((noreturn)) VOID HostFail(PCSTR Format, ...);
VOID HostRunDpc(PRKDPC Dpc);
VOID HostExpireTimer(PKTIMER Timer);
BOOLEAN HostTimerSet(PKTIMER Timer);
ULONG HostRunWorkItems(VOID);
ULONG HostQueuedWorkItems(VOID);
VOID HostInitializeIrp(PIRP Irp, USHORT Size, CCHAR StackSize);
VOID HostUseProcessorBlock(PVOID Pcr);

/* A fault the test expects: the hook runs first and returns TRUE once it made the access valid; otherwise the fault is
   raised as STATUS_ACCESS_VIOLATION to the innermost guarded block */
extern BOOLEAN (*HostFaultHook)(PVOID Address);
PIRP HostAllocateIrp(CCHAR StackSize);

/* A check that counts, prints its expression and keeps going; HOST_CHECK_DONE() turns the count into the exit code */
extern ULONG HostChecks, HostCheckFailures;
#define HOST_CHECK(e) do { HostChecks++; if (!(e)) { HostCheckFailures++; fprintf(stderr, "%s:%d: check failed: %s\n", __FILE__, __LINE__, #e); } } while (0)
#define HOST_CHECK_MSG(e, ...) do { HostChecks++; if (!(e)) { HostCheckFailures++; fprintf(stderr, "%s:%d: check failed: %s: ", __FILE__, __LINE__, #e); fprintf(stderr, __VA_ARGS__); fputc('\n', stderr); } } while (0)
#define HOST_CHECK_DONE() (printf("%u checks, %u failures\n", HostChecks, HostCheckFailures), HostCheckFailures ? 1 : 0)

#ifdef __cplusplus
}
#endif

#endif
