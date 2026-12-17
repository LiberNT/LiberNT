/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Kernel shims for the ARM64 IPI ordering regression test
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdio.h>
#include <stdarg.h>

typedef long LONG;
typedef unsigned long ULONG;
typedef unsigned long ULONG_PTR;
typedef unsigned long KAFFINITY;
typedef int BOOLEAN;
typedef ULONG_PTR (*PKIPI_BROADCAST_WORKER)(ULONG_PTR);
typedef void VOID;
#define DPFLTR_DEFAULT_ID 0
#define DPFLTR_ERROR_LEVEL 0
#define UNREFERENCED_PARAMETER(x) ((void)(x))

static struct
{
    PKIPI_BROADCAST_WORKER volatile Function;
    volatile ULONG_PTR Argument;
    volatile LONG TargetCount;
    volatile LONG Arrived;
    volatile LONG Release;
    volatile LONG Busy;
} KiArm64IpiPacket;

static int SmpDbgEnabled;
static int AcquireReads;
static int SpinWaits;
static int Mode;
static ULONG_PTR WorkerCalls;

static long __attribute__((unused))
ReadAcquire(volatile long const *Source)
{
    AcquireReads++;
    return *Source;
}

static ULONG KeGetCurrentProcessorNumber(VOID)
{
    return 0;
}

static int DbgPrintEx(unsigned long ComponentId, unsigned long Level, const char *Format, ...)
{
    UNREFERENCED_PARAMETER(ComponentId);
    UNREFERENCED_PARAMETER(Level);
    UNREFERENCED_PARAMETER(Format);
    return 0;
}

static VOID KiArm64IpiSpinWait(ULONG *SpinCount)
{
    SpinWaits++;
    (*SpinCount)++;
    if (Mode == 1)
        KiArm64IpiPacket.Release = 1;
    else if (Mode == 2)
        KiArm64IpiPacket.Arrived = 1;
    else if (Mode == 3)
        KiArm64IpiPacket.TargetCount = 0;
}

static VOID WorkerDependentOperation(VOID)
{
    WorkerCalls++;
}
