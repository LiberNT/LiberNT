/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     What the firmware is told and asked when the system changes its power state
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "bus.h"
#include <libernt/drivers/acpi/acpipm.h>

#define BUS_SLEEP_TYPES     8

typedef enum _BUS_INDICATOR
{
    BusIndicatorOff,
    BusIndicatorWorking,
    BusIndicatorWaking,
    BusIndicatorSleeping,
    BusIndicatorHibernating
} BUS_INDICATOR;

/* What an interrupt link was set to when its routes were read */
typedef struct _BUS_LINK
{
    struct _BUS_LINK *Next;
    AML_NODE *Node;
    ULONG Size;
    UCHAR Settings[ANYSIZE_ARRAY];
} BUS_LINK, *PBUS_LINK;

static PBUS_DEVICE LbpSleepBus;
static SYSTEM_POWER_STATE LbpSleepState = PowerSystemWorking;
static PBUS_LINK LbpLinks;
static ULONG LbpOffered = 1 << PowerSystemWorking | 1 << PowerSystemHibernate | 1 << PowerSystemShutdown;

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
    CHAR Name[] = "_S0_";
    AML_NODE *Root;
    BOOLEAN Valid;

    PAGED_CODE();
    ASSERT(TypeA != NULL);
    ASSERT(TypeB != NULL);
    ASSERT(LbpSleepBus != NULL);
    if (State <= PowerSystemWorking || State > PowerSystemShutdown)
        return STATUS_INVALID_PARAMETER;
    Name[2] = (CHAR)('0' + State - PowerSystemWorking);
    LbpAcquireAml();
    Root = LbpFirmwareRoot();
    Valid = Root && LbpReadSleepType(Root, Name, TypeA, TypeB);
    LbpReleaseAml();
    if (!Valid && State == PowerSystemShutdown)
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

    CHAR Name[] = "_S1_";
    ULONG State, Offered = 1 << PowerSystemWorking;
    UCHAR Types[2];

    PAGED_CODE();
    ASSERT(Bus->Fdo && !Bus->Pci);
    ASSERT(!LbpAmlOwned());
    LbpSleepBus = Bus;
    LbpAcquireAml();
    for (State = PowerSystemSleeping1; LbpFirmwareRoot() && State < PowerSystemMaximum; ++State)
    {
        Name[2] = (CHAR)('0' + State - PowerSystemWorking);
        if (LbpReadSleepType(LbpFirmwareRoot(), Name, &Types[0], &Types[1]))
            Offered |= 1 << State;
    }
    if (LbpFirmwareRoot())
        LbpOffered = Offered;
    LbpReleaseAml();
    Status = HalInitPowerManagement(&Table, &HalTable);
    if (!NT_SUCCESS(Status))
        DPRINT1("ACPI: the HAL offers no sleep state, status 0x%08lx\n", Status);
    LbpSleepBus = NULL;
}

BOOLEAN
LbpSleepOffered(SYSTEM_POWER_STATE State)
{
    ASSERT(State >= PowerSystemWorking && State < PowerSystemMaximum);
    return (LbpOffered >> State) & 1;
}

static BOOLEAN
LbpTellFirmware(PBUS_DEVICE Bus, AML_NODE *Method, AML_VALUE *Input)
{
    BUS_HEAP Heap = {0};
    AML_CONTEXT Context;
    AML_VALUE Result;
    BOOLEAN Done;

    ASSERT(LbpAmlOwned());
    if (!Method || Bus->AmlStopping)
        return TRUE;
    LbpOpenContext(&Context, &Heap);
    Context.EventDevice = Bus;
    Done = !!AmlEvaluate(&Context, Method, Input, 1, &Result);
    if (!Done)
        DPRINT1("ACPI: %.4s failed, error %u\n", Method->Name, Context.Error);
    LbpFreeHeap(&Heap);
    return Done;
}

static VOID
LbpIndicate(PBUS_DEVICE Bus, BUS_INDICATOR Indicator)
{
    AML_VALUE Input = {.Kind = AmlInteger, .Number = Indicator};
    AML_NODE *Root = LbpFirmwareRoot(), *Scope = Root ? AmlChild(Root, "_SI_") : NULL;

    if (Scope)
        (void)LbpTellFirmware(Bus, AmlChild(Scope, "_SST"), &Input);
}

/* The routes were read from these settings and the interrupts are connected to them */
VOID
LbpRememberLink(AML_NODE *Node, const AML_VALUE *Settings)
{
    PBUS_LINK Link;

    ASSERT(LbpAmlOwned());
    ASSERT(Settings->Kind == AmlBuffer);
    for (Link = LbpLinks; Link; Link = Link->Next)
        if (Link->Node == Node)
            return;
    if (!AmlChild(Node, "_SRS"))
        return;
    Link = ExAllocatePoolWithTag(PagedPool, FIELD_OFFSET(BUS_LINK, Settings) + Settings->Size, BUS_TAG);
    if (!Link)
    {
        DPRINT1("ACPI: no memory for the settings of interrupt link %.4s\n", Node->Name);
        return;
    }
    Link->Node = Node;
    Link->Size = Settings->Size;
    RtlCopyMemory(Link->Settings, Settings->Bytes, Settings->Size);
    if (Node->Table)
        ++Node->Pins;
    Link->Next = LbpLinks;
    LbpLinks = Link;
}

static VOID
LbpRestoreLinks(PBUS_DEVICE Bus)
{
    AML_VALUE Input = {.Kind = AmlBuffer};
    PBUS_LINK Link;

    ASSERT(LbpAmlOwned());
    for (Link = LbpLinks; Link; Link = Link->Next)
    {
        Input.Size = Link->Size;
        Input.Bytes = Link->Settings;
        (void)LbpTellFirmware(Bus, AmlChild(Link->Node, "_SRS"), &Input);
    }
}

static VOID
LbpWakeSystem(PBUS_DEVICE Bus)
{
    AML_VALUE Input = {.Kind = AmlInteger, .Number = LbpSleepState - PowerSystemWorking};
    BUS_HEAP Heap = {0};
    AML_CONTEXT Context;
    AML_NODE *Root;

    LbpSleepState = PowerSystemWorking;
    LbpRestoreAcpiMode();
    LbpAcquireAml();
    LbpIndicate(Bus, BusIndicatorWaking);
    LbpReleaseAml();
    /* _WAK may raise events itself, so they are on before it runs */
    LbpPowerEvents(PowerSystemWorking);
    LbpAcquireAml();
    Root = LbpFirmwareRoot();
    if (Root)
    {
        (void)LbpTellFirmware(Bus, AmlChild(Root, "_WAK"), &Input);
        LbpRestoreLinks(Bus);
        LbpOpenContext(&Context, &Heap);
        Context.EventDevice = Bus;
        LbpRestorePower(&Context);
        LbpFreeHeap(&Heap);
    }
    LbpIndicate(Bus, BusIndicatorWorking);
    LbpReleaseAml();
    LbpDisarmSleep();
    LbpWakeThermal(Bus);
}

/* The firmware prepares while its events still arrive: \_PTS may need the embedded controller */
NTSTATUS
LbpSetSystemState(PBUS_DEVICE Bus, SYSTEM_POWER_STATE State)
{
    AML_VALUE Input = {.Kind = AmlInteger, .Number = State - PowerSystemWorking};
    AML_NODE *Root;
    BOOLEAN Ready;

    PAGED_CODE();
    ASSERT(Bus->Fdo && !Bus->Pci);
    ASSERT(!LbpAmlOwned());
    if (State < PowerSystemWorking || State > PowerSystemShutdown)
        return STATUS_INVALID_PARAMETER;
    if (State == PowerSystemWorking)
    {
        if (LbpSleepState != PowerSystemWorking)
            LbpWakeSystem(Bus);
        ASSERT(LbpSleepState == PowerSystemWorking);
        return STATUS_SUCCESS;
    }
    ASSERT(LbpSleepState == PowerSystemWorking);
    LbpArmSleep(State);
    LbpAcquireAml();
    Root = LbpFirmwareRoot();
    Ready = !Root || LbpTellFirmware(Bus, AmlChild(Root, "_PTS"), &Input);
    if (Ready || State == PowerSystemShutdown)
        LbpIndicate(Bus, State == PowerSystemShutdown ? BusIndicatorOff :
                         State == PowerSystemHibernate ? BusIndicatorHibernating : BusIndicatorSleeping);
    LbpReleaseAml();
    if (!Ready && State != PowerSystemShutdown)
    {
        LbpDisarmSleep();
        return STATUS_ACPI_INVALID_DATA;
    }
    if (State != PowerSystemShutdown)
        LbpSleepState = State;
    LbpPowerEvents(State);
    return STATUS_SUCCESS;
}
