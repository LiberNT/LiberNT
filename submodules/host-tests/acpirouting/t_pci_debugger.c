/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     PCI discovery keeps the debugger's device and the host bridge decoding
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntos/bus/pci.c"
#include "ntos/bus/pciwindow.c"
#include "ntos/bus/pcirange.c"
#include <hostrt.h>
#include <hostregistry.h>
#include "memio.h"
#include <pthread.h>

#define PROCESSORS 4
#define DECODES (PCI_ENABLE_MEMORY_SPACE | PCI_ENABLE_IO_SPACE)

typedef struct
{
    ULONG Bus, Device, Base;
    BOOLEAN Protected;
    PCI_COMMON_CONFIG Config;
} FUNCTION;

static FUNCTION Functions[] = {
    { 0, 0, 0xE0000000, FALSE }, { 0, 2, 0xD0000000, TRUE }, { 0, 3, 0xF0000000, FALSE },
    { 2, 0, 0xF1000000, TRUE }, { 3, 0, 0xF2000000, TRUE }, { 0, 4, 0xD1000000, TRUE } };
static BUS_DEVICE Children[RTL_NUMBER_OF(Functions)];
static ULONG ChildCount, HostStops, OpenStops, ClosedStops;
static volatile LONG Stopped;
static ULONG Broadcasts;

BOOLEAN NTAPI
InbvGetGopPciLocation(PULONG Segment, PULONG Bus, PULONG Address)
{
    *Segment = 0;
    *Bus = 3;
    *Address = 0;
    return TRUE;
}

BOOLEAN NTAPI
InbvGetGopFrameBufferInfo(PLOADER_PARAMETER_FRAMEBUFFER Info)
{
    return FALSE;
}

static FUNCTION *
Find(ULONG Bus, ULONG Slot)
{
    PCI_SLOT_NUMBER Number = {.u.AsULONG = Slot};

    for (ULONG I = 0; I < RTL_NUMBER_OF(Functions); I++)
        if (Functions[I].Bus == Bus && Functions[I].Device == Number.u.bits.DeviceNumber && !Number.u.bits.FunctionNumber)
            return &Functions[I];
    return NULL;
}

ULONG NTAPI
HalGetBusDataByOffset(BUS_DATA_TYPE Type, ULONG Bus, ULONG Slot, PVOID Buffer, ULONG Offset, ULONG Length)
{
    FUNCTION *Function = Find(Bus, Slot);

    if (Function)
        memcpy(Buffer, (PUCHAR)&Function->Config + Offset, Length);
    else
        memset(Buffer, 0xFF, Length);
    return Length;
}

ULONG NTAPI
HalSetBusDataByOffset(BUS_DATA_TYPE Type, ULONG Bus, ULONG Slot, PVOID Buffer, ULONG Offset, ULONG Length)
{
    FUNCTION *Function = Find(Bus, Slot);
    USHORT Before;

    HOST_CHECK(Function != NULL);
    if (Function->Protected)
    {
        HOST_CHECK(ReadAcquire(&Stopped) == PROCESSORS);
        if (Offset != FIELD_OFFSET(PCI_COMMON_CONFIG, Command))
            HOST_CHECK(!(Function->Config.Command & DECODES));
    }
    Before = Function->Config.Command;
    memcpy((PUCHAR)&Function->Config + Offset, Buffer, Length);
    if (Offset == FIELD_OFFSET(PCI_COMMON_CONFIG, u.type0.BaseAddresses) && *(PULONG)Buffer == MAXULONG)
        Function->Config.u.type0.BaseAddresses[0] = Function->Base ? 0xFFFFF000 : 0;
    else if (Function->Bus && Offset == FIELD_OFFSET(PCI_COMMON_CONFIG, u.type0.BaseAddresses[1]) && *(PULONG)Buffer == MAXULONG)
        Function->Config.u.type0.BaseAddresses[1] = 0xFFFF0000;
    else if (Offset > FIELD_OFFSET(PCI_COMMON_CONFIG, u.type0.BaseAddresses) && *(PULONG)Buffer == MAXULONG)
        memset((PUCHAR)&Function->Config + Offset, 0, Length);
    if ((Before & DECODES) && !(Function->Config.Command & DECODES))
    {
        HostStops += Function == &Functions[0];
        if (Function->Protected)
            *(Stopped ? &ClosedStops : &OpenStops) += 1;
    }
    return Length;
}

static PKIPI_BROADCAST_WORKER Worker;
static ULONG_PTR WorkerArgument;
static void *
Processor(void *Unused)
{
    InterlockedIncrement(&Stopped);
    Worker(WorkerArgument);
    InterlockedDecrement(&Stopped);
    return NULL;
}

ULONG_PTR NTAPI
KeIpiGenericCall(PKIPI_BROADCAST_WORKER Function, ULONG_PTR Argument)
{
    pthread_t Threads[PROCESSORS];

    Worker = Function;
    WorkerArgument = Argument;
    ++Broadcasts;
    for (ULONG I = 0; I < PROCESSORS; I++)
        pthread_create(&Threads[I], NULL, Processor, NULL);
    for (ULONG I = 0; I < PROCESSORS; I++)
        pthread_join(Threads[I], NULL);
    HOST_CHECK(!Stopped);
    for (ULONG I = 0; I < RTL_NUMBER_OF(Functions); I++)
        HOST_CHECK(Functions[I].Config.Command & DECODES);
    return 0;
}

ULONG NTAPI KeQueryActiveProcessorCountEx(USHORT Group) { return PROCESSORS; }

PCM_RESOURCE_LIST
LbpResources(ULONG Count, INTERFACE_TYPE Type, ULONG BusNumber)
{
    PCM_RESOURCE_LIST List = calloc(1, sizeof(*List) + Count * sizeof(CM_PARTIAL_RESOURCE_DESCRIPTOR));

    List->Count = 1;
    return List;
}

NTSTATUS
LbpCreateChild(PBUS_DEVICE Bus, PBUS_DEVICE *Child)
{
    *Child = &Children[ChildCount++];
    RtlZeroMemory(*Child, sizeof(**Child));
    (*Child)->Pci = TRUE;
    (*Child)->Bridge = Bus;
    (*Child)->BusNumber = Bus->BusNumber;
    return STATUS_SUCCESS;
}

VOID LbpFindMessages(PBUS_DEVICE Device) { }
VOID LbpReadSlot(PBUS_DEVICE Device) { }
VOID LbpReadPowerAbility(PBUS_DEVICE Device) { }
NTSTATUS LbpWakeFunction(PBUS_DEVICE Device) { return STATUS_SUCCESS; }
NTSTATUS LbpStartMessages(PBUS_DEVICE Device, PCM_RESOURCE_LIST Raw, PCM_RESOURCE_LIST Translated) { return STATUS_SUCCESS; }
NTSTATUS LbpFindFunction(AML_NODE *Root, ULONG Address, AML_NODE **Found) { *Found = NULL; return STATUS_SUCCESS; }
BOOLEAN NTAPI LbpRoute(ULONG Segment, UCHAR Bus, UCHAR Device, UCHAR Function, UCHAR Pin, PULONG Gsi, PUCHAR Polarity, PUCHAR Trigger) { return FALSE; }

static VOID
Discover(ULONG Number, ULONG Expected)
{
    BUS_DEVICE Bus = {0};

    Bus.Pci = Bus.Fdo = TRUE;
    Bus.BusNumber = Number;
    Bus.LastBus = MAXUCHAR;
    Bus.Lock.OwnerThread = KeGetCurrentThread();
    InitializeListHead(&Bus.Children);
    ChildCount = 0;
    HOST_CHECK(LbpDiscoverPci(&Bus) == STATUS_SUCCESS);
    HOST_CHECK(ChildCount == Expected);
    for (ULONG I = 0; I < ChildCount; I++)
    {
        FUNCTION *Function = Find(Number, Children[I].SlotNumber.u.AsULONG);
        PCM_PARTIAL_RESOURCE_LIST List = &Children[I].Resources->List->PartialResourceList;

        HOST_CHECK(Function->Config.Command == 7 && Function->Config.u.type0.BaseAddresses[0] == Function->Base);
        HOST_CHECK(List->Count == (Function->Bus ? 2 : 1));
        HOST_CHECK(Children[I].RangeCount == List->Count);
        HOST_CHECK(List->PartialDescriptors[0].u.Memory.Start.QuadPart == Function->Base);
        HOST_CHECK(List->PartialDescriptors[0].u.Memory.Length == 0x1000);
        if (Function->Bus)
        {
            HOST_CHECK(Function->Config.u.type0.BaseAddresses[1] == Function->Base + 0x10000);
            HOST_CHECK(List->PartialDescriptors[1].u.Memory.Start.QuadPart == Function->Base + 0x10000);
            HOST_CHECK(List->PartialDescriptors[1].u.Memory.Length == 0x10000);
        }
        if (Function->Protected)
        {
            IO_RESOURCE_DESCRIPTOR Requests[PCI_TYPE0_ADDRESSES * LBP_RANGE_REQUESTS] = {0};
            /* The display and the bridge above it may be offered another place, the debugger's function may not */
            ULONG Count = 0, Step = Function - Functions >= 4 ? 3 : 2;

            HOST_CHECK(LbpOfferRanges(&Children[I], Requests, &Count) == STATUS_SUCCESS && Count == Step * List->Count);
            for (ULONG J = 0; J < List->Count; ++J)
            {
                PCM_PARTIAL_RESOURCE_DESCRIPTOR Item = &List->PartialDescriptors[J];
                PIO_RESOURCE_DESCRIPTOR Request = &Requests[Step * J];

                HOST_CHECK(Request->Option == IO_RESOURCE_PREFERRED);
                HOST_CHECK(Request->u.Memory.MinimumAddress.QuadPart == Item->u.Memory.Start.QuadPart);
                HOST_CHECK(Request->u.Memory.MaximumAddress.QuadPart == Item->u.Memory.Start.QuadPart + Item->u.Memory.Length - 1);
                Request += Step - 1;
                HOST_CHECK(Request->Type == CmResourceTypeDevicePrivate && Request->u.DevicePrivate.Data[1] == J);
            }
        }
        free(Children[I].Resources);
    }
}

/* Only two REG_DWORD values name the debugger's device; anything else is neither used nor written over a variable */
static VOID
TestStoredTypes(VOID)
{
    static const WCHAR Text[] = L"1";
    static const ULONGLONG Wide = 2;
    static const ULONG Slot = 3;

    HostRegistryClear();
    LbpLocateDebugger();
    HOST_CHECK(LbpDebuggerCount == 0);
    HostRegistryAdd(L"Bus", REG_SZ, Text, sizeof(Text), sizeof(ULONG));
    HostRegistryAdd(L"Slot", REG_DWORD, &Slot, sizeof(Slot), sizeof(ULONG));
    LbpLocateDebugger();
    HOST_CHECK(LbpDebuggerCount == 0 && !HostRegistryOverruns);
    HostRegistrySet(L"Bus", REG_QWORD, &Wide, sizeof(Wide), sizeof(ULONG));
    HostRegistryAdd(L"Slot", REG_DWORD, &Slot, sizeof(Slot), sizeof(ULONG));
    LbpLocateDebugger();
    HOST_CHECK(LbpDebuggerCount == 0 && !HostRegistryOverruns);
    HostRegistrySet(L"Slot", REG_DWORD, &Slot, sizeof(Slot), sizeof(ULONG));
    LbpLocateDebugger();
    HOST_CHECK(LbpDebuggerCount == 0 && !HostRegistryOverruns);
}

/* The firmware left one range of the display without an address */
static VOID
TestDisplayRange(BOOLEAN Screen)
{
    BUS_DEVICE Bus = {.Pci = TRUE, .Fdo = TRUE, .BusNumber = 3, .LastBus = MAXUCHAR};
    PCM_RESOURCE_LIST Given = calloc(1, sizeof(*Given) + 3 * sizeof(CM_PARTIAL_RESOURCE_DESCRIPTOR));
    PCM_PARTIAL_RESOURCE_LIST List = &Given->List->PartialResourceList;
    FUNCTION *F = Find(3, 0);
    PULONG Bars = F->Config.u.type0.BaseAddresses;
    ULONG Saved[2] = {Bars[0], Bars[1]};
    USHORT Command = 7;

    Bars[1] = 0;
    F->Protected = FALSE;
    LbpScreen.Present = Screen;
    Bus.Lock.OwnerThread = KeGetCurrentThread();
    InitializeListHead(&Bus.Children);
    ChildCount = 0;
    HOST_CHECK(LbpDiscoverPci(&Bus) == STATUS_SUCCESS && ChildCount == 1);
    HOST_CHECK(Children[0].RangeCount == 2 && !Children[0].Ranges[1].Start);
    Given->Count = 1;
    List->Count = 4;
    for (ULONG I = 0; I < 2; ++I)
    {
        PCM_PARTIAL_RESOURCE_DESCRIPTOR Item = &List->PartialDescriptors[2 * I];

        Item->Type = CmResourceTypeMemory;
        Item->Flags = CM_RESOURCE_MEMORY_BAR;
        Item->u.Memory.Start.QuadPart = I ? 0xF3000000 : F->Base;
        Item->u.Memory.Length = I ? 0x10000 : 0x1000;
        Item[1].Type = CmResourceTypeDevicePrivate;
        Item[1].u.DevicePrivate.Data[0] = LBP_PRIVATE_RANGE;
        Item[1].u.DevicePrivate.Data[1] = I;
    }
    HOST_CHECK(LbpPlaceRanges(&Children[0], Given, &Command) == STATUS_SUCCESS);
    HOST_CHECK(Bars[0] == Saved[0] && Bars[1] == 0xF3000000 && Children[0].Ranges[1].Start == 0xF3000000);
    HOST_CHECK(Command == (Screen ? 7 : 4) && F->Config.Command == Command);
    /* A range that is in use stays */
    Command = F->Config.Command = 7;
    List->PartialDescriptors[0].u.Memory.Start.QuadPart = 0xF4000000;
    HOST_CHECK(NT_SUCCESS(LbpPlaceRanges(&Children[0], Given, &Command)) == !Screen);
    HOST_CHECK(Bars[0] == (Screen ? Saved[0] : 0xF4000000));
    Bars[0] = Saved[0];
    Bars[1] = Saved[1];
    F->Config.Command = 7;
    F->Protected = TRUE;
    LbpScreen.Present = TRUE;
    free(Given);
}

int
main(void)
{
    static const ULONG DebuggerBus = 2, DebuggerSlot = 0;

    for (ULONG I = 0; I < RTL_NUMBER_OF(Functions); I++)
    {
        PCI_COMMON_CONFIG *Config = &Functions[I].Config;

        Config->VendorID = 0x10EC;
        Config->DeviceID = (USHORT)I;
        Config->Command = 7;
        Config->BaseClass = PCI_CLASS_NETWORK_CTLR;
        Config->u.type0.BaseAddresses[0] = Functions[I].Base;
        if (Functions[I].Bus)
            Config->u.type0.BaseAddresses[1] = Functions[I].Base + 0x10000;
    }
    Functions[0].Config.BaseClass = PCI_CLASS_BRIDGE_DEV;
    Functions[0].Config.SubClass = PCI_SUBCLASS_BR_HOST;
    Functions[1].Config.BaseClass = PCI_CLASS_BRIDGE_DEV;
    Functions[1].Config.SubClass = PCI_SUBCLASS_BR_PCI_TO_PCI;
    Functions[1].Config.HeaderType = PCI_BRIDGE_TYPE;
    Functions[1].Config.u.type1.SecondaryBus = Functions[1].Config.u.type1.SubordinateBus = 2;

    Functions[4].Config.BaseClass = PCI_CLASS_DISPLAY_CTLR;
    Functions[5].Config.BaseClass = PCI_CLASS_BRIDGE_DEV;
    Functions[5].Config.SubClass = PCI_SUBCLASS_BR_PCI_TO_PCI;
    Functions[5].Config.HeaderType = PCI_BRIDGE_TYPE;
    Functions[5].Config.u.type1.SecondaryBus = Functions[5].Config.u.type1.SubordinateBus = 3;

    TestStoredTypes();
    HostRegistryClear();
    HostRegistryAdd(L"Bus", REG_DWORD, &DebuggerBus, sizeof(DebuggerBus), sizeof(ULONG));
    HostRegistryAdd(L"Slot", REG_DWORD, &DebuggerSlot, sizeof(DebuggerSlot), sizeof(ULONG));
    LbpLocateDebugger();
    Discover(0, 4);
    Discover(2, 1);
    Discover(3, 1);
    HOST_CHECK(HostStops == 0);
    HOST_CHECK(OpenStops == 0);
    HOST_CHECK(ClosedStops == 4);
    HOST_CHECK(Broadcasts == 4);
    TestDisplayRange(FALSE);
    TestDisplayRange(TRUE);
    return HOST_CHECK_DONE();
}
