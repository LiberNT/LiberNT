/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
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
    BOOLEAN Debugger;
    PCI_COMMON_CONFIG Config;
} FUNCTION;

static FUNCTION Functions[] = {
    { 0, 0, 0xE0000000, FALSE }, { 0, 2, 0, TRUE }, { 0, 3, 0xF0000000, FALSE },
    { 2, 0, 0xF1000000, TRUE }, { 3, 0, 0xF2000000, FALSE } };
static BUS_DEVICE Children[RTL_NUMBER_OF(Functions)];
static ULONG ChildCount, HostStops, OpenStops, ClosedStops;
static volatile LONG Stopped;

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
    Before = Function->Config.Command;
    memcpy((PUCHAR)&Function->Config + Offset, Buffer, Length);
    if (Offset == FIELD_OFFSET(PCI_COMMON_CONFIG, u.type0.BaseAddresses) && *(PULONG)Buffer == MAXULONG)
        Function->Config.u.type0.BaseAddresses[0] = Function->Base ? 0xFFFFF000 : 0;
    else if (Offset > FIELD_OFFSET(PCI_COMMON_CONFIG, u.type0.BaseAddresses) && *(PULONG)Buffer == MAXULONG)
        memset((PUCHAR)&Function->Config + Offset, 0, Length);
    if ((Before & DECODES) && !(Function->Config.Command & DECODES))
    {
        HostStops += Function == &Functions[0];
        if (Function->Debugger)
            *(Stopped ? &ClosedStops : &OpenStops) += 1;
    }
    return Length;
}

static PKIPI_BROADCAST_WORKER Worker;
static ULONG_PTR WorkerArgument;
static void *Processor(void *Unused) { Worker(WorkerArgument); return NULL; }

ULONG_PTR NTAPI
KeIpiGenericCall(PKIPI_BROADCAST_WORKER Function, ULONG_PTR Argument)
{
    pthread_t Threads[PROCESSORS];

    Worker = Function;
    WorkerArgument = Argument;
    Stopped = 1;
    for (ULONG I = 0; I < PROCESSORS; I++)
        pthread_create(&Threads[I], NULL, Processor, NULL);
    for (ULONG I = 0; I < PROCESSORS; I++)
        pthread_join(Threads[I], NULL);
    Stopped = 0;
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
AML_NODE *LbpFindFunction(AML_NODE *Root, ULONG Address) { return NULL; }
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
        HOST_CHECK(List->Count == (Function->Base != 0));
        HOST_CHECK(!List->Count || List->PartialDescriptors[0].u.Memory.Length == 0x1000);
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
    }
    Functions[0].Config.BaseClass = PCI_CLASS_BRIDGE_DEV;
    Functions[0].Config.SubClass = PCI_SUBCLASS_BR_HOST;
    Functions[1].Config.BaseClass = PCI_CLASS_BRIDGE_DEV;
    Functions[1].Config.SubClass = PCI_SUBCLASS_BR_PCI_TO_PCI;
    Functions[1].Config.HeaderType = PCI_BRIDGE_TYPE;
    Functions[1].Config.u.type1.SecondaryBus = Functions[1].Config.u.type1.SubordinateBus = 2;

    TestStoredTypes();
    HostRegistryClear();
    HostRegistryAdd(L"Bus", REG_DWORD, &DebuggerBus, sizeof(DebuggerBus), sizeof(ULONG));
    HostRegistryAdd(L"Slot", REG_DWORD, &DebuggerSlot, sizeof(DebuggerSlot), sizeof(ULONG));
    LbpLocateDebugger();
    Discover(0, 3);
    Discover(2, 1);
    Discover(3, 1);
    HOST_CHECK(HostStops == 0);
    HOST_CHECK(OpenStops == 0);
    HOST_CHECK(ClosedStops == 2);
    return HOST_CHECK_DONE();
}
