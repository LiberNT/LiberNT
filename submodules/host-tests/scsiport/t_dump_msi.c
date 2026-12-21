/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Check MSI locking during polled crash dump I/O
 * COPYRIGHT:   Copyright 2026 Zhou Ji Yang <yinglanxing@gmail.com>
 */

#include <stdint.h>
#include <stdarg.h>
#include <stddef.h>

typedef uint32_t ULONG, *PULONG;
typedef uint8_t KIRQL;
enum { ExtFunctionAcquireMSISpinLock, ExtFunctionReleaseMSISpinLock, ExtFunctionGetPfns };
enum { STOR_STATUS_SUCCESS, STOR_STATUS_INVALID_PARAMETER, STOR_STATUS_NOT_IMPLEMENTED };
typedef struct { ULONG MessageCount; struct { int InterruptObject; } MessageInfo[2]; } MESSAGES;
typedef struct { MESSAGES *MessageInfo; int DumpMode; } FDO, *PFDO_DEVICE_EXTENSION;
typedef struct { FDO *DeviceExtension; } PORT;
typedef struct { PORT *Miniport; int HwDeviceExtension; } MINIPORT_DEVICE_EXTENSION, *PMINIPORT_DEVICE_EXTENSION;
#define CONTAINING_RECORD(p, type, field) ((type *)((char *)(p) - offsetof(type, field)))

static unsigned Acquired, Released, Level;
static unsigned KeGetCurrentIrql(void) { return Level; }
static unsigned KeAcquireInterruptSpinLock(int Object) { Acquired = Object; return Level; }
static void KeReleaseInterruptSpinLock(int Object, KIRQL Old) { Released = Object; Level = Old; }

static int
Call(int Operation, void *HwDeviceExtension, ...)
{
    va_list Args;
    int Status = -1;
    va_start(Args, HwDeviceExtension);
    switch (Operation)
    {
#include "storport_msi.h"
            break;
    }
    va_end(Args);
    return Status;
}

int main(void)
{
    MESSAGES Table = {2, {{7}, {8}}};
    FDO Device = {&Table, 0};
    PORT Port = {&Device};
    MINIPORT_DEVICE_EXTENSION Miniport = {&Port, 0};
    int *Hw = &Miniport.HwDeviceExtension;
    int Failures = 0;

    for (int Dump = 0; Dump <= 1; ++Dump)
    {
        ULONG Old = 99;
        Device.DumpMode = Dump;
        Level = Dump ? 15 : 2;
        Acquired = Released = 0;
        Failures += Call(ExtFunctionAcquireMSISpinLock, Hw, 1u, &Old) != STOR_STATUS_SUCCESS || Old != Level;
        Failures += Call(ExtFunctionReleaseMSISpinLock, Hw, 1u, Old) != STOR_STATUS_SUCCESS;
        Failures += Acquired != (Dump ? 0 : 8) || Released != (Dump ? 0 : 8);
        Acquired = Released = 0;
        Failures += Call(ExtFunctionAcquireMSISpinLock, Hw, 0u, (PULONG)NULL) != STOR_STATUS_INVALID_PARAMETER;
        Failures += Call(ExtFunctionAcquireMSISpinLock, Hw, 2u, &Old) != STOR_STATUS_INVALID_PARAMETER;
        Failures += Call(ExtFunctionReleaseMSISpinLock, Hw, 2u, Old) != STOR_STATUS_INVALID_PARAMETER;
        Device.MessageInfo = NULL;
        Failures += Call(ExtFunctionAcquireMSISpinLock, Hw, 0u, &Old) != STOR_STATUS_NOT_IMPLEMENTED;
        Failures += Call(ExtFunctionReleaseMSISpinLock, Hw, 0u, Old) != STOR_STATUS_NOT_IMPLEMENTED;
        Failures += Acquired || Released;
        Device.MessageInfo = &Table;
    }
    return Failures;
}
