/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     What the firmware is told and asked when the system changes its power state
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "bus.h"
#include <libernt/drivers/acpi/acpipm.h>

#define BUS_SOFT_OFF        5
#define BUS_INDICATOR_OFF   0
#define BUS_SLEEP_TYPES     8

static PBUS_DEVICE LbpSleepBus;

/* The first two values of a \_Sx package go to the two PM1 control registers; one value may hold both */
static BOOLEAN
LbpReadSleepType(AML_NODE *Root, PCSTR Name, PUCHAR TypeA, PUCHAR TypeB)
{
    BUS_HEAP Heap = {0};
    AML_CONTEXT Context;
    AML_VALUE Package;
    ULONGLONG First, Second;
    BOOLEAN Valid = FALSE;

    ASSERT(LbpAmlOwned());
    LbpOpenContext(&Context, &Heap);
    Context.EventDevice = LbpSleepBus;
    if (AmlEvaluate(&Context, AmlChild(Root, Name), NULL, 0, &Package) && Package.Kind == AmlPackage &&
        Package.Size && Package.Items[0].Kind == AmlInteger &&
        (Package.Size == 1 || Package.Items[1].Kind == AmlInteger))
    {
        First = Package.Items[0].Number;
        Second = Package.Size == 1 ? First >> 8 : Package.Items[1].Number;
        First &= MAXUCHAR;
        Second &= MAXUCHAR;
        Valid = First < BUS_SLEEP_TYPES && Second < BUS_SLEEP_TYPES;
        if (Valid)
        {
            *TypeA = (UCHAR)First;
            *TypeB = (UCHAR)Second;
        }
    }
    LbpFreeHeap(&Heap);
    return Valid;
}

static NTSTATUS NTAPI
LbpQuerySleepType(SYSTEM_POWER_STATE State, PUCHAR TypeA, PUCHAR TypeB)
{
    AML_NODE *Root;
    BOOLEAN Valid;

    PAGED_CODE();
    ASSERT(TypeA != NULL);
    ASSERT(TypeB != NULL);
    ASSERT(LbpSleepBus != NULL);
    /* TODO: S1 to S4 are not offered: interrupt links and functions left in D0 get nothing back after a sleep */
    if (State != PowerSystemShutdown)
        return STATUS_NOT_SUPPORTED;
    LbpAcquireAml();
    Root = LbpFirmwareRoot();
    Valid = Root && LbpReadSleepType(Root, "_S5_", TypeA, TypeB);
    LbpReleaseAml();
    if (!Valid)
        DPRINT1("ACPI: \\_S5 names no usable sleep type, the system cannot be switched off\n");
    return Valid ? STATUS_SUCCESS : STATUS_NOT_SUPPORTED;
}

VOID
LbpRegisterSleepStates(PBUS_DEVICE Bus)
{
    static PM_DISPATCH_TABLE Table =
    {
        ACPI_PM_DISPATCH_SIGNATURE, ACPI_PM_DISPATCH_VERSION, {(PVOID)LbpQuerySleepType}
    };
    PPM_DISPATCH_TABLE HalTable;
    NTSTATUS Status;

    PAGED_CODE();
    ASSERT(Bus->Fdo && !Bus->Pci);
    ASSERT(!LbpAmlOwned());
    LbpSleepBus = Bus;
    Status = HalInitPowerManagement(&Table, &HalTable);
    if (!NT_SUCCESS(Status))
        DPRINT1("ACPI: the HAL offers no sleep state, status 0x%08lx\n", Status);
    LbpSleepBus = NULL;
}

static VOID
LbpTellFirmware(PBUS_DEVICE Bus, AML_NODE *Method, ULONG Argument)
{
    AML_VALUE Input = {.Kind = AmlInteger, .Number = Argument}, Result;
    BUS_HEAP Heap = {0};
    AML_CONTEXT Context;

    ASSERT(LbpAmlOwned());
    if (!Method || Bus->AmlStopping)
        return;
    LbpOpenContext(&Context, &Heap);
    Context.EventDevice = Bus;
    if (!AmlEvaluate(&Context, Method, &Input, 1, &Result))
        DPRINT1("ACPI: %.4s(%lu) failed, error %u\n", Method->Name, Argument, Context.Error);
    LbpFreeHeap(&Heap);
}

/* The firmware prepares while its events still arrive: \_PTS may need the embedded controller */
VOID
LbpSetSystemState(PBUS_DEVICE Bus, SYSTEM_POWER_STATE State)
{
    AML_NODE *Root, *Indicators;

    PAGED_CODE();
    ASSERT(Bus->Fdo && !Bus->Pci);
    ASSERT(!LbpAmlOwned());
    if (State == PowerSystemShutdown)
    {
        LbpAcquireAml();
        Root = LbpFirmwareRoot();
        if (Root)
        {
            Indicators = AmlChild(Root, "_SI_");
            LbpTellFirmware(Bus, AmlChild(Root, "_PTS"), BUS_SOFT_OFF);
            LbpTellFirmware(Bus, Indicators ? AmlChild(Indicators, "_SST") : NULL, BUS_INDICATOR_OFF);
        }
        LbpReleaseAml();
    }
    LbpPowerEvents(State);
}
