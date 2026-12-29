/*
 * PROJECT:         LiberNT HAL
 * LICENSE:         GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:         PCI root bridges, configuration bases and address translation
 * COPYRIGHT:       Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <hal.h>
#include <debug.h>
#include "roots.h"
#include <libernt/hal/pciwindows.h>

#define HALP_MAX_PCI_ROOTS 16
#define HALP_PCI_ANY_SEGMENT MAXULONG
#define HALP_NO_CONFIG_BASE MAXULONGLONG

typedef struct _HALP_PCI_ROOT
{
    USHORT Segment;
    UCHAR FirstBus;
    UCHAR LastBus;
    volatile LONG64 ConfigBase;
} HALP_PCI_ROOT;

C_ASSERT(FIELD_OFFSET(HALP_PCI_ROOT, ConfigBase) % sizeof(LONG64) == 0);

#define HALP_MAX_PCI_WINDOWS 8

typedef struct _HALP_PCI_WINDOW
{
    ULONG Segment;
    ULONG FirstBus;
    ULONG LastBus;
    ULONG64 BusBase;
    ULONG64 CpuBase;
    ULONG64 Size;
    BOOLEAN Io;
} HALP_PCI_WINDOW, *PHALP_PCI_WINDOW;

static HALP_PCI_ROOT HalpPciRoots[HALP_MAX_PCI_ROOTS];
static volatile LONG HalpPciRootCount;
static HALP_PCI_WINDOW HalpPciWindows[HALP_MAX_PCI_WINDOWS];
static volatile LONG HalpPciWindowCount;
static KSPIN_LOCK HalpPciRootLock;

BOOLEAN
HalpPciFindRoot(
    _In_ ULONG Segment,
    _In_ UCHAR Bus,
    _Out_opt_ PUSHORT Resolved,
    _Out_opt_ PULONGLONG ConfigBase)
{
    LONG Count = ReadAcquire(&HalpPciRootCount);
    LONG Index;

    ASSERT(Count >= 0);
    ASSERT(Count <= HALP_MAX_PCI_ROOTS);
    for (Index = 0; Index < Count; ++Index)
    {
        HALP_PCI_ROOT *Root = &HalpPciRoots[Index];

        if (Bus < Root->FirstBus || Bus > Root->LastBus || (Segment != HALP_PCI_ANY_SEGMENT && Segment != Root->Segment))
            continue;
        if (ConfigBase)
        {
            ULONGLONG Base = ReadAcquire64(&Root->ConfigBase);

            if (Base == HALP_NO_CONFIG_BASE)
                continue;
            *ConfigBase = Base;
        }
        if (Resolved)
            *Resolved = Root->Segment;
        return TRUE;
    }
    return FALSE;
}

USHORT
HalpPciResolveSegment(
    _In_ UCHAR Bus,
    _In_ BOOLEAN RequireConfig)
{
    ULONGLONG Base;
    USHORT Segment = 0;

    if (!RequireConfig && HalpPciFindRoot(0, Bus, NULL, &Base))
        return 0;
    HalpPciFindRoot(HALP_PCI_ANY_SEGMENT, Bus, &Segment, RequireConfig ? &Base : NULL);
    return Segment;
}

BOOLEAN
HalpPciQueryRootBusRange(
    _Out_opt_ PULONG MinBus,
    _Out_opt_ PULONG MaxBus)
{
    LONG Index, Count = ReadAcquire(&HalpPciRootCount);
    ULONG First = 256, Last = 0;

    ASSERT(Count >= 0);
    ASSERT(Count <= HALP_MAX_PCI_ROOTS);
    for (Index = 0; Index < Count; ++Index)
    {
        HALP_PCI_ROOT *Root = &HalpPciRoots[Index];

        if ((ULONGLONG)ReadAcquire64(&Root->ConfigBase) == HALP_NO_CONFIG_BASE)
            continue;
        if (Root->FirstBus < First)
            First = Root->FirstBus;
        if (Root->LastBus > Last)
            Last = Root->LastBus;
    }
    if (MinBus)
        *MinBus = First <= Last ? First : 0;
    if (MaxBus)
        *MaxBus = Last;
    return First <= Last;
}

static
BOOLEAN
HalpInstallPciWindow(
    _In_ ULONG Segment,
    _In_ ULONG FirstBus,
    _In_ ULONG LastBus,
    _In_ ULONGLONG BusBase,
    _In_ ULONGLONG CpuBase,
    _In_ ULONGLONG Size,
    _In_ BOOLEAN Io)
{
    LONG Index, Count = HalpPciWindowCount;
    PHALP_PCI_WINDOW Window;

    ASSERT(Segment <= MAXUSHORT);
    ASSERT(FirstBus <= LastBus);
    ASSERT(LastBus <= 255);
    ASSERT(Count >= 0);
    ASSERT(Count <= HALP_MAX_PCI_WINDOWS);
    if (!Size || Size - 1 > MAXULONGLONG - BusBase || Size - 1 > MAXULONGLONG - CpuBase)
        return FALSE;
    for (Index = 0; Index < Count; ++Index)
    {
        Window = &HalpPciWindows[Index];
        if (Window->Segment == Segment && Window->Io == Io && Window->FirstBus == FirstBus && Window->LastBus == LastBus && Window->BusBase == BusBase)
            return Window->CpuBase == CpuBase && Window->Size == Size;
    }
    if (Count >= HALP_MAX_PCI_WINDOWS)
        return FALSE;
    Window = &HalpPciWindows[Count];
    Window->Segment = Segment;
    Window->FirstBus = FirstBus;
    Window->LastBus = LastBus;
    Window->BusBase = BusBase;
    Window->CpuBase = CpuBase;
    Window->Size = Size;
    Window->Io = Io;
    WriteRelease(&HalpPciWindowCount, Count + 1);
    return TRUE;
}

VOID
HalpPciAddBootWindow(
    _In_ ULONG Segment,
    _In_ ULONG FirstBus,
    _In_ ULONG LastBus,
    _In_ ULONGLONG BusBase,
    _In_ ULONGLONG CpuBase,
    _In_ ULONGLONG Size,
    _In_ BOOLEAN Io)
{
    ASSERT(ReadAcquire(&HalpPciRootCount) == 0);
    if (!HalpInstallPciWindow(Segment, FirstBus, LastBus, BusBase, CpuBase, Size, Io))
        DPRINT1("HAL: Cannot register PCI window at 0x%I64x for buses %lu-%lu\n", BusBase, FirstBus, LastBus);
}

VOID
NTAPI
HalpConfigurePciRootBridge(
    _In_ const HAL_ACPI_PCI_ROOT_INFO *Info)
{
    KIRQL OldIrql;
    LONG Index, Count;
    HALP_PCI_ROOT *Root;
    HALP_PCI_MAP *Map;
    ULONGLONG Base;

    ASSERT(KeGetCurrentIrql() <= DISPATCH_LEVEL);
    if (!Info || Info->Segment > MAXUSHORT || Info->BusStart > Info->BusEnd || Info->BusEnd > 255)
        return;
    Base = Info->ConfigSpaceBasePresent ? Info->ConfigSpaceBase : HALP_NO_CONFIG_BASE;
    if (Info->ConfigSpaceBasePresent && (Base & (PCI_EXTENDED_CONFIG_LENGTH - 1)))
        Base = HALP_NO_CONFIG_BASE;
    Map = HalpCopyPciWindows(Info);
    if (Info->WindowCount && !Map)
    {
        DPRINT1("HAL: Incomplete PCI translation windows for buses %lu-%lu\n", Info->BusStart, Info->BusEnd);
        return;
    }
    KeAcquireSpinLock(&HalpPciRootLock, &OldIrql);
    Count = HalpPciRootCount;
    ASSERT(Count >= 0);
    ASSERT(Count <= HALP_MAX_PCI_ROOTS);
    for (Index = 0; Index < Count; ++Index)
    {
        Root = &HalpPciRoots[Index];
        if (Root->Segment == Info->Segment && Root->FirstBus == Info->BusStart && Root->LastBus == Info->BusEnd)
            break;
    }
    if (Index == HALP_MAX_PCI_ROOTS)
    {
        KeReleaseSpinLock(&HalpPciRootLock, OldIrql);
        if (Map)
            ExFreePoolWithTag(Map, 'wPcH');
        DPRINT1("HAL: PCI root limit reached for segment %lu buses %lu-%lu\n", Info->Segment, Info->BusStart, Info->BusEnd);
        return;
    }
    Root = &HalpPciRoots[Index];
    if (Index == Count)
    {
        Root->Segment = (USHORT)Info->Segment;
        Root->FirstBus = (UCHAR)Info->BusStart;
        Root->LastBus = (UCHAR)Info->BusEnd;
    }
    if (Map && HalpPublishPciWindows(Map))
        Map = NULL;
    WriteRelease64(&Root->ConfigBase, (LONG64)Base);
    if (Index == Count)
        WriteRelease(&HalpPciRootCount, Count + 1);
    KeReleaseSpinLock(&HalpPciRootLock, OldIrql);
    if (Map)
        ExFreePoolWithTag(Map, 'wPcH');

    DPRINT1("[PCI] ACPI PCI Root Bridge: Segment=%lu Bus=%lu BusRange=[%lu-%lu]\n",
            Info->Segment,
            Info->Bus,
            Info->BusStart,
            Info->BusEnd);

    if (Info->ConfigSpaceBasePresent)
    {
        DPRINT1("[PCI]   Config Space Base: 0x%I64x (_CBA)\n",
                Info->ConfigSpaceBase);
    }
    else if (!HalpAcpiMcfgAllocations || !HalpAcpiMcfgAllocationCount)
    {
        DPRINT1("[PCI]   No MCFG or _CBA config-space base published for this root bridge.\n");
    }

    for (ULONG Slot = 0; Info->Windows && Slot < Info->WindowCount; ++Slot)
    {
        const HAL_ACPI_PCI_WINDOW *Window = &Info->Windows[Slot];

        DPRINT1("[PCI]   %s Window: [0x%I64x - 0x%I64x]\n", Window->Io ? "IO" : Window->Prefetchable ? "Prefetch" : "Memory",
                Window->Base, Window->Limit);
    }

    if (Info->Osc.Evaluated)
    {
        DPRINT1("[PCI]   _OSC: Status=0x%lx Control=0x%lx Grant=0x%lx %s\n",
                Info->Osc.StatusFlags,
                Info->Osc.ControlRequest,
                Info->Osc.ControlGranted,
                Info->Osc.Failed ? "(FAILED)" : "(OK)");
    }
}

BOOLEAN
NTAPI
HalpTranslateBusAddress(
    _In_ INTERFACE_TYPE InterfaceType,
    _In_ ULONG BusNumber,
    _In_ PHYSICAL_ADDRESS BusAddress,
    _Inout_ PULONG AddressSpace,
    _Out_ PPHYSICAL_ADDRESS TranslatedAddress)
{
    ULONG Index;
    ULONG WindowCount, Segment = BusNumber >> 8;
    BOOLEAN Io, Exact = Segment != 0;

    if (TranslatedAddress)
    {
        TranslatedAddress->QuadPart = BusAddress.QuadPart;
    }
    if (InterfaceType != PCIBus || !TranslatedAddress)
        return TRUE;
    Io = (AddressSpace && *AddressSpace == 1);
    if (AddressSpace && *AddressSpace != 0 && !Io)
        return TRUE;

    /* Some ARM64 firmware omits _TTP on I/O windows translated to memory. */
    if (HalpMapPciAddress(BusNumber, BusAddress, AddressSpace, TranslatedAddress, TRUE))
        return TRUE;
    BusNumber = (UCHAR)BusNumber;
    WindowCount = ReadAcquire(&HalpPciWindowCount);
    ASSERT(WindowCount <= HALP_MAX_PCI_WINDOWS);
    for (Index = 0; Index < WindowCount && !Exact; ++Index)
    {
        const HALP_PCI_WINDOW *Window = &HalpPciWindows[Index];

        Exact = !Window->Segment && BusNumber >= Window->FirstBus && BusNumber <= Window->LastBus;
    }
    for (Index = 0; Index < WindowCount; ++Index)
    {
        const HALP_PCI_WINDOW *Window = &HalpPciWindows[Index];

        if ((!Exact || Window->Segment == Segment) && Window->Io == Io &&
            BusNumber >= Window->FirstBus && BusNumber <= Window->LastBus &&
            (ULONG64)BusAddress.QuadPart >= Window->BusBase &&
            (ULONG64)BusAddress.QuadPart - Window->BusBase < Window->Size)
        {
            TranslatedAddress->QuadPart = (LONGLONG)(Window->CpuBase + ((ULONG64)BusAddress.QuadPart - Window->BusBase));
            if (Io)
                *AddressSpace = 0;
            return TRUE;
        }
    }
    return !Io;
}

BOOLEAN
NTAPI
HalTranslateBusAddress(
    _In_ INTERFACE_TYPE InterfaceType,
    _In_ ULONG BusNumber,
    _In_ PHYSICAL_ADDRESS BusAddress,
    _Inout_ PULONG AddressSpace,
    _Out_ PPHYSICAL_ADDRESS TranslatedAddress)
{
    return HalpTranslateBusAddress(InterfaceType,
                                   BusNumber,
                                   BusAddress,
                                   AddressSpace,
                                   TranslatedAddress);
}
