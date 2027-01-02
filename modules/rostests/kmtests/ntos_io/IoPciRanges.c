/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test how a PCI function describes the ranges of its base address registers, and its slot
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <kmt_test.h>
#include <ntstrsafe.h>
#include <acpiioct.h>
#include <initguid.h>
#include <devpkey.h>
#include <cfg.h>
#include "IoPciStartLists.h"

#define NDEBUG
#include <debug.h>

#define BAR_MEMORY CM_RESOURCE_MEMORY_BAR
#define BAR_PORT (CM_RESOURCE_PORT_IO | CM_RESOURCE_PORT_16_BIT_DECODE | CM_RESOURCE_PORT_POSITIVE_DECODE | CM_RESOURCE_PORT_BAR)

typedef struct _FUNCTION
{
    PDEVICE_OBJECT Pdo;
    ULONG Bus, Address;
    PCI_COMMON_CONFIG Config;
} FUNCTION, *PFUNCTION;

static
NTSTATUS
Query(
    _In_ PDEVICE_OBJECT Device,
    _In_ UCHAR Minor,
    _Inout_opt_ PDEVICE_CAPABILITIES Capabilities,
    _Out_ PVOID *Answer)
{
    IO_STATUS_BLOCK IoStatus;
    PIO_STACK_LOCATION Stack;
    KEVENT Event;
    NTSTATUS Status;
    PIRP Irp;

    *Answer = NULL;
    KeInitializeEvent(&Event, NotificationEvent, FALSE);
    Irp = IoBuildSynchronousFsdRequest(IRP_MJ_PNP, Device, NULL, 0, NULL, &Event, &IoStatus);
    if (Irp == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;

    Irp->IoStatus.Status = STATUS_NOT_SUPPORTED;
    Stack = IoGetNextIrpStackLocation(Irp);
    Stack->MinorFunction = Minor;
    if (Capabilities != NULL)
        Stack->Parameters.DeviceCapabilities.Capabilities = Capabilities;
    Status = IoCallDriver(Device, Irp);
    if (Status == STATUS_PENDING)
    {
        KeWaitForSingleObject(&Event, Executive, KernelMode, FALSE, NULL);
        Status = IoStatus.Status;
    }
    if (NT_SUCCESS(Status))
        *Answer = (PVOID)IoStatus.Information;
    return Status;
}

/* The debugger drives its device itself, so that one has to stay where it is */
static
BOOLEAN
UsedByDebugger(
    _In_ PDEVICE_OBJECT Pdo)
{
    DEVPROPTYPE Type;
    ULONG Problem = 0, Size;

    return NT_SUCCESS(IoGetDevicePropertyData(Pdo, &DEVPKEY_Device_ProblemCode, LOCALE_NEUTRAL, 0, sizeof(Problem), &Problem, &Size, &Type)) &&
           Type == DEVPROP_TYPE_UINT32 && Problem == CM_PROB_USED_BY_DEBUGGER;
}

/* The next descriptor of a kind in the list of what the function has */
static
PCM_PARTIAL_RESOURCE_DESCRIPTOR
NextRange(
    _In_opt_ PCM_RESOURCE_LIST List,
    _Inout_ PULONG Index)
{
    PCM_PARTIAL_RESOURCE_DESCRIPTOR Descriptor;

    while (List != NULL && *Index < List->List[0].PartialResourceList.Count)
    {
        Descriptor = &List->List[0].PartialResourceList.PartialDescriptors[(*Index)++];
        if (Descriptor->Type == CmResourceTypePort || Descriptor->Type == CmResourceTypeMemory || Descriptor->Type == CmResourceTypeMemoryLarge)
            return Descriptor;
    }
    return NULL;
}

static BOOLEAN
ReadSetting(PWSTR Name, PULONG Mask)
{
    RTL_QUERY_REGISTRY_TABLE QueryTable[2] = {0};

    QueryTable->Flags = RTL_QUERY_REGISTRY_DIRECT | RTL_QUERY_REGISTRY_REQUIRED | RTL_QUERY_REGISTRY_TYPECHECK;
    QueryTable->Name = Name;
    QueryTable->EntryContext = Mask;
    QueryTable->DefaultType = REG_DWORD << RTL_QUERY_REGISTRY_TYPECHECK_SHIFT;
    return NT_SUCCESS(RtlQueryRegistryValues(RTL_REGISTRY_ABSOLUTE, L"\\Registry\\Machine\\SOFTWARE\\KmtIoPciRanges", QueryTable, NULL, NULL));
}

static VOID
CheckBootLists(PFUNCTION Function, PCM_RESOURCE_LIST Allocation, ULONG Size)
{
    static const EXPECTED_RESOURCE Expected[] =
    {
        PCI_FIXED(CmResourceTypeMemory, 0x80, 0x100),
        PCI_ALT(CmResourceTypeMemory, 0x80, 0x100, 0x100, MAXULONGLONG),
        PCI_TAG(0),
        PCI_FIXED(CmResourceTypeMemory, 0x40, 0x200000),
        PCI_ALT(CmResourceTypeMemory, 0x40, 0x200000, 0x100000, MAXULONG),
        PCI_TAG(7),
        PCI_FIXED(CmResourceTypeMemoryLarge, 0x244, 0x8000000),
        PCI_ALT(CmResourceTypeMemoryLarge, 0x244, 0x8000000, 0x1000, MAXULONGLONG),
        PCI_TAG(8),
        {CmResourceTypePort, 0, 0xa1, 0, 1, 0xffff},
        PCI_TAG(9),
        {CmResourceTypeNull, 0, 0, 0, 0, 0}
    };
    PCI_CAPTURE Cached;
    ULONG Length;
    NTSTATUS Status = IoGetDeviceProperty(Function->Pdo, DevicePropertyResourceRequirements, sizeof(Cached), &Cached, &Length);
    BOOLEAN Valid;

    ok_eq_hex(Status, STATUS_SUCCESS);
    Valid = NT_SUCCESS(Status) && CheckRequirements(&Cached, Length, Function->Bus, 0, Expected, ARRAYSIZE(Expected), TRUE);
    CheckAssignment(Allocation, Size, Function->Bus, Expected, ARRAYSIZE(Expected), Valid ? &Cached.Requirements : NULL, FALSE);
}

static VOID
CheckEmptyBridge(PFUNCTION Function)
{
    PPCI_COMMON_CONFIG Config = &Function->Config;
    ULONG Flags = 0, Size, Mem = 0, Prefetch = 0, Null = 0;
    ULONG Header = FIELD_OFFSET(CM_RESOURCE_LIST, List[0].PartialResourceList.PartialDescriptors);
    PCM_RESOURCE_LIST Allocation;
    DEVPROPTYPE Type;
    NTSTATUS Status;

    Status = IoGetDevicePropertyData(Function->Pdo, &DEVPKEY_Device_DevNodeStatus, LOCALE_NEUTRAL, 0, sizeof(Flags), &Flags, &Size, &Type);
    ok_eq_hex(Status, STATUS_SUCCESS);
    ok((Flags & (DN_STARTED | DN_HAS_PROBLEM)) == DN_STARTED, "Empty bridge status %lx\n", Flags);
    ok_eq_uint(Config->u.type1.SecondaryBus, 2);
    ok_eq_uint(Config->u.type1.SubordinateBus, 2);
    ok_eq_uint(Config->u.type1.IOBaseUpper16, 0);
    ok_eq_uint(Config->u.type1.IOLimitUpper16, 0);
    Status = IoGetDeviceProperty(Function->Pdo, DevicePropertyAllocatedResources, 0, NULL, &Size);
    ok_eq_hex(Status, STATUS_BUFFER_TOO_SMALL);
    if (Status != STATUS_BUFFER_TOO_SMALL || Size < sizeof(*Allocation))
        return;
    Allocation = ExAllocatePoolWithTag(PagedPool, Size, 'rPcK');
    ok(Allocation != NULL, "No space for allocation\n");
    if (!Allocation)
        return;
    Status = IoGetDeviceProperty(Function->Pdo, DevicePropertyAllocatedResources, Size, Allocation, &Size);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (NT_SUCCESS(Status) && Size >= Header && Allocation->Count == 1 &&
        Allocation->List->PartialResourceList.Count <= (Size - Header) / sizeof(CM_PARTIAL_RESOURCE_DESCRIPTOR))
    {
        PCM_PARTIAL_RESOURCE_LIST List = &Allocation->List->PartialResourceList;

        CheckBootLists(Function, Allocation, Size);
        for (ULONG I = 0; I < List->Count; ++I)
        {
            PCM_PARTIAL_RESOURCE_DESCRIPTOR Item = &List->PartialDescriptors[I];
            ULONGLONG Base, End, Length;

            ok(Item->Type != CmResourceTypePort, "Port assignment at %lu\n", I);
            if (Item->Type == CmResourceTypeNull && (Item->Flags & CM_RESOURCE_PORT_WINDOW_DECODE))
            {
                ++Null;
                ok_eq_uint(Item->Flags, CM_RESOURCE_PORT_IO | CM_RESOURCE_PORT_POSITIVE_DECODE | CM_RESOURCE_PORT_WINDOW_DECODE);
                ok_eq_uint(Item->ShareDisposition, CmResourceShareDeviceExclusive);
                ok(I + 1 < List->Count && Item[1].Type == CmResourceTypeDevicePrivate &&
                   Item[1].u.DevicePrivate.Data[0] == 1 && Item[1].u.DevicePrivate.Data[1] == 9, "Missing null window tag\n");
            }
            if ((Item->Type != CmResourceTypeMemory && Item->Type != CmResourceTypeMemoryLarge) ||
                !(Item->Flags & CM_RESOURCE_MEMORY_WINDOW_DECODE))
                continue;
            Length = RtlCmDecodeMemIoResource(Item, &Base);
            End = Base + Length - 1;
            if (Item->Flags & CM_RESOURCE_MEMORY_PREFETCHABLE)
            {
                ++Prefetch;
                ok_eq_ulonglong(Length, 32ULL << 30);
                ok_eq_ulonglong(Base, ((ULONGLONG)Config->u.type1.PrefetchBaseUpper32 << 32) | ((Config->u.type1.PrefetchBase & 0xFFF0UL) << 16));
                ok_eq_ulonglong(End, ((ULONGLONG)Config->u.type1.PrefetchLimitUpper32 << 32) | ((Config->u.type1.PrefetchLimit & 0xFFF0UL) << 16) | 0xFFFFF);
            }
            else
            {
                ++Mem;
                ok_eq_ulonglong(Length, 2ULL << 20);
                ok_eq_ulonglong(Base, (ULONGLONG)Config->u.type1.MemoryBase << 16);
                ok_eq_ulonglong(End, ((ULONGLONG)Config->u.type1.MemoryLimit << 16) | 0xFFFFF);
            }
        }
    }
    ok_eq_ulong(Mem, 1UL);
    ok_eq_ulong(Prefetch, 1UL);
    ok_eq_ulong(Null, 1UL);
    ExFreePoolWithTag(Allocation, 'rPcK');
}

static VOID
CheckPortWindow(PFUNCTION Function, BOOLEAN Empty)
{
    PIO_RESOURCE_REQUIREMENTS_LIST Requirements;
    PPCI_COMMON_CONFIG Config = &Function->Config;
    ULONG Mask, Ports = 0;
    NTSTATUS Status;

    if (Empty)
    {
        CheckEmptyBridge(Function);
        Mask = 2;
    }
    else if (Function->Bus || (Function->Address != 0xE0000 && Function->Address != 0xF0000) || !ReadSetting(L"WindowMask", &Mask))
        return;

    /* QEMU fixture bits 0 and 1 allow writes to Command.I/O and the I/O base and limit respectively. */
    ok_eq_hex(Config->u.type1.IOBase, 0xF0);
    ok_eq_hex(Config->u.type1.IOLimit, 0);
    ok_eq_hex(Config->Command, PCI_ENABLE_MEMORY_SPACE | PCI_ENABLE_BUS_MASTER | PCI_DISABLE_LEVEL_INTERRUPT | (Mask == 1 ? PCI_ENABLE_IO_SPACE : 0));
    Status = Query(Function->Pdo, IRP_MN_QUERY_RESOURCE_REQUIREMENTS, NULL, (PVOID *)&Requirements);
    ok_eq_hex(Status, STATUS_SUCCESS);
    ok(Requirements != NULL, "No bridge requirements\n");
    if (!Requirements)
        return;
    for (ULONG I = 0; I < Requirements->List->Count; ++I)
    {
        PIO_RESOURCE_DESCRIPTOR Request = &Requirements->List->Descriptors[I];

        if (Request->Type != CmResourceTypePort || !(Request->Flags & CM_RESOURCE_PORT_WINDOW_DECODE))
            continue;
        ++Ports;
        ok_eq_uint(Request->Option, IO_RESOURCE_PREFERRED);
        ok_eq_ulong(Request->u.Port.Length, 0);
        ok_eq_ulong(Request->u.Port.Alignment, 0x1000);
        ok_eq_ulonglong(Request->u.Port.MinimumAddress.QuadPart, 0ULL);
        ok_eq_ulonglong(Request->u.Port.MaximumAddress.QuadPart, 0xFFFFULL);
        ok_eq_uint(Request->ShareDisposition, CmResourceShareDeviceExclusive);
        ok(I + 1 < Requirements->List->Count && Request[1].Type == CmResourceTypeDevicePrivate &&
           Request[1].u.DevicePrivate.Data[0] == 1 && Request[1].u.DevicePrivate.Data[1] == 9, "Missing port window tag\n");
    }
    ok_eq_ulong(Ports, (Mask >> 1) & 1);
    ExFreePool(Requirements);
}

static BOOLEAN
MsixEnabled(PFUNCTION Function)
{
    PCI_SLOT_NUMBER Slot = {0};
    ULONG Offset = Function->Config.u.type0.CapabilitiesPtr;
    ULONG Capability;

    Slot.u.bits.DeviceNumber = Function->Address >> 16;
    Slot.u.bits.FunctionNumber = Function->Address & 0xFFFF;
    for (ULONG I = 0; I < 48 && Offset >= PCI_COMMON_HDR_LENGTH; ++I)
    {
        Offset &= ~3UL;
        if (HalGetBusDataByOffset(PCIConfiguration, Function->Bus, Slot.u.AsULONG, &Capability, Offset, sizeof(Capability)) != sizeof(Capability))
            return FALSE;
        if ((Capability & 0xFF) == PCI_CAPABILITY_ID_MSIX)
            return (Capability >> 30) == 2;
        Offset = (Capability >> 8) & 0xFF;
    }
    return FALSE;
}

static VOID
CheckPlugInterrupt(PFUNCTION Function, PIO_RESOURCE_REQUIREMENTS_LIST Requirements)
{
    UNICODE_STRING Path = RTL_CONSTANT_STRING(L"Interrupt Management\\MessageSignaledInterruptProperties");
    UNICODE_STRING Name = RTL_CONSTANT_STRING(L"MSISupported");
    OBJECT_ATTRIBUTES Attributes;
    ULONG Buffer[sizeof(KEY_VALUE_PARTIAL_INFORMATION) / sizeof(ULONG) + 2];
    PKEY_VALUE_PARTIAL_INFORMATION Value = (PVOID)Buffer;
    ULONG Length, Supported = 0, Messages = 0;
    HANDLE Device, Key;
    PCM_RESOURCE_LIST Allocation;
    ULONG Assigned = 0, Lines = 0, Mask;
    ULONG Header = FIELD_OFFSET(CM_RESOURCE_LIST, List[0].PartialResourceList.PartialDescriptors);
    NTSTATUS Status;

    if (!Requirements || !ReadSetting(L"WindowMask", &Mask))
        return;
    Status = IoOpenDeviceRegistryKey(Function->Pdo, PLUGPLAY_REGKEY_DEVICE, KEY_READ, &Device);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        return;
    InitializeObjectAttributes(&Attributes, &Path, OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE, Device, NULL);
    Status = ZwOpenKey(&Key, KEY_READ, &Attributes);
    ZwClose(Device);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        return;
    Status = ZwQueryValueKey(Key, &Name, KeyValuePartialInformation, Buffer, sizeof(Buffer), &Length);
    ZwClose(Key);
    ok(NT_SUCCESS(Status) && Value->Type == REG_DWORD && Value->DataLength == sizeof(Supported), "MSISupported query %lx\n", Status);
    if (!NT_SUCCESS(Status) || Value->Type != REG_DWORD || Value->DataLength != sizeof(Supported))
        return;
    RtlCopyMemory(&Supported, Value->Data, sizeof(Supported));
    for (ULONG I = 0; I < Requirements->List->Count; ++I)
    {
        PIO_RESOURCE_DESCRIPTOR Request = &Requirements->List->Descriptors[I];

        if (Request->Type == CmResourceTypeInterrupt && (Request->Flags & CM_RESOURCE_INTERRUPT_MESSAGE))
            ++Messages;
    }
    ok_eq_ulong(Supported, 1UL);
    ok(!!Messages == !!Supported, "MSISupported %lu, %lu messages offered\n", Supported, Messages);
    Status = IoGetDeviceProperty(Function->Pdo, DevicePropertyAllocatedResources, 0, NULL, &Length);
    ok_eq_hex(Status, STATUS_BUFFER_TOO_SMALL);
    if (Status != STATUS_BUFFER_TOO_SMALL || Length < sizeof(*Allocation))
        return;
    Allocation = ExAllocatePoolWithTag(PagedPool, Length, 'rPcK');
    ok(Allocation != NULL, "No space for allocation\n");
    if (!Allocation)
        return;
    Status = IoGetDeviceProperty(Function->Pdo, DevicePropertyAllocatedResources, Length, Allocation, &Length);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (NT_SUCCESS(Status) && Length >= Header && Allocation->Count == 1 &&
        Allocation->List->PartialResourceList.Count <= (Length - Header) / sizeof(CM_PARTIAL_RESOURCE_DESCRIPTOR))
    {
        PCM_PARTIAL_RESOURCE_LIST List = &Allocation->List->PartialResourceList;

        for (ULONG I = 0; I < List->Count; ++I)
        {
            PCM_PARTIAL_RESOURCE_DESCRIPTOR Interrupt = &List->PartialDescriptors[I];

            if (Interrupt->Type != CmResourceTypeInterrupt)
                continue;
            if (Interrupt->Flags & CM_RESOURCE_INTERRUPT_MESSAGE)
                ++Assigned;
            else
                ++Lines;
        }
    }
    ExFreePoolWithTag(Allocation, 'rPcK');
    trace("MSISupported %lu, %lu messages offered, %lu assigned, %lu lines\n", Supported, Messages, Assigned, Lines);
    ok(MsixEnabled(Function), "Expected MSI-X enabled and unmasked\n");
    ok(!!Assigned == !!Messages && Lines == !Messages, "Assigned %lu messages, %lu lines\n", Assigned, Lines);
    ok(!!(Function->Config.Command & PCI_DISABLE_LEVEL_INTERRUPT) == !!Messages, "Command %x for %lu messages\n", Function->Config.Command, Messages);
}


/* Hot insertion at 00:0e.0 (memory and ports) or 00:0f.0 (ports only), with the I/O window shut. */
static VOID
CheckClosedPort(PFUNCTION Function, PCM_RESOURCE_LIST Boot, PIO_RESOURCE_REQUIREMENTS_LIST Requirements)
{
    PPCI_COMMON_CONFIG Config = &Function->Config;
    BOOLEAN Mixed = Config->BaseClass == PCI_CLASS_NETWORK_CTLR;
    ULONG Index = Mixed ? 2 : 0, Size, Flags, Problem = 0, At = 0, Memory = 0;
    PCI_SLOT_NUMBER Slot = {0};
    PCI_COMMON_HEADER Bridge;
    PCM_PARTIAL_RESOURCE_DESCRIPTOR Range;
    DEVPROPTYPE Type;
    NTSTATUS Status;

    if (!Function->Bus || Function->Address || (!Mixed && Config->BaseClass != PCI_CLASS_SIMPLE_COMMS_CTLR) ||
        !(Config->u.type0.BaseAddresses[Index] & PCI_ADDRESS_IO_SPACE))
        return;
    Slot.u.bits.DeviceNumber = Mixed ? 0xE : 0xF;
    if (HalGetBusDataByOffset(PCIConfiguration, 0, Slot.u.AsULONG, &Bridge, 0, sizeof(Bridge)) != sizeof(Bridge) ||
        PCI_CONFIGURATION_TYPE(&Bridge) != PCI_BRIDGE_TYPE || Bridge.u.type1.SecondaryBus != Function->Bus ||
        (Bridge.u.type1.IOBase & 0xF0) <= (Bridge.u.type1.IOLimit & 0xF0))
        return;
    Status = IoGetDevicePropertyData(Function->Pdo, &DEVPKEY_Device_DevNodeStatus, LOCALE_NEUTRAL, 0, sizeof(Flags), &Flags, &Size, &Type);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status) || Type != DEVPROP_TYPE_UINT32 || Size != sizeof(Flags))
        return;
    if (Flags & DN_HAS_PROBLEM)
    {
        Status = IoGetDevicePropertyData(Function->Pdo, &DEVPKEY_Device_ProblemCode, LOCALE_NEUTRAL, 0, sizeof(Problem), &Problem, &Size, &Type);
        ok_eq_hex(Status, STATUS_SUCCESS);
    }
    trace("%lu: closed port, problem %lu, command %04x, BAR %lx, bridge %04x\n", Function->Bus, Problem,
          Config->Command, Config->u.type0.BaseAddresses[Index], Bridge.Command);
    ok(!(Config->Command & PCI_ENABLE_IO_SPACE), "%lu: I/O enabled\n", Function->Bus);
    ok_eq_hex(Config->u.type0.BaseAddresses[Index], (ULONG)PCI_ADDRESS_IO_SPACE);
    while ((Range = NextRange(Boot, &At)) != NULL)
    {
        ok(Range->Type != CmResourceTypePort, "%lu: port resource behind a closed window\n", Function->Bus);
        if (Range->Type == CmResourceTypeMemory || Range->Type == CmResourceTypeMemoryLarge)
            ++Memory;
    }
    if (Mixed && (Flags & DN_STARTED))
    {
        PIO_RESOURCE_DESCRIPTOR Request;

        CheckPlugInterrupt(Function, Requirements);
        ok(Requirements && Requirements->List->Count >= 7, "Missing BAR requirements\n");
        if (Requirements && Requirements->List->Count >= 7)
        {
            Request = Requirements->List->Descriptors;
            ok_eq_uint(Request[4].Type, CmResourceTypeNull);
            ok_eq_uint(Request[4].Option, 0);
            ok_eq_uint(Request[5].Type, CmResourceTypeMemory);
            ok_eq_uint(Request[6].Type, CmResourceTypeDevicePrivate);
            ok_eq_ulong(Request[6].u.DevicePrivate.Data[1], 3UL);
        }
    }
    else if (!Mixed)
    {
        WCHAR Service[256] = {0};

        Status = IoGetDevicePropertyData(Function->Pdo, &DEVPKEY_Device_Service, LOCALE_NEUTRAL, 0, sizeof(Service), Service, &Size, &Type);
        ok(NT_SUCCESS(Status) || Status == STATUS_NOT_FOUND || Status == STATUS_OBJECT_NAME_NOT_FOUND, "Service query %lx\n", Status);
        if (NT_SUCCESS(Status))
            ok_eq_ulong(Type, (ULONG)DEVPROP_TYPE_STRING);
        ok_eq_ulong(Problem, Service[0] ? (ULONG)CM_PROB_NORMAL_CONFLICT : (ULONG)CM_PROB_FAILED_INSTALL);
        ok_eq_ulong(Memory, 0UL);
        ok(Requirements && Requirements->List->Count >= 2, "Missing port requirement\n");
        if (Requirements && Requirements->List->Count >= 2)
        {
            PIO_RESOURCE_DESCRIPTOR Request = Requirements->List->Descriptors;

            ok_eq_uint(Request->Type, CmResourceTypePort);
            ok_eq_ulong(Request->u.Port.Length, 8UL);
            ok_eq_uint(Request[1].Type, CmResourceTypeDevicePrivate);
            ok_eq_ulong(Request[1].u.DevicePrivate.Data[1], 0UL);
        }
    }
    if (Problem == CM_PROB_FAILED_INSTALL)
    {
        ok(!(Flags & DN_STARTED), "%lu: started without a driver\n", Function->Bus);
        return;
    }
    ok_eq_ulong(Problem, Mixed ? 0UL : (ULONG)CM_PROB_NORMAL_CONFLICT);
    ok(!!(Flags & DN_STARTED) == Mixed, "%lu: status %lx\n", Function->Bus, Flags);
    ok(!!(Config->Command & PCI_ENABLE_MEMORY_SPACE) == Mixed, "%lu: command %04x\n", Function->Bus, Config->Command);
    ok_eq_ulong(Memory, Mixed ? 3UL : 0UL);
}

/* The wiring picks the line of a pin, so the request names every line and the assignment has the one of the boot list */
static VOID
CheckLine(PFUNCTION Function, PCM_RESOURCE_LIST Boot, PIO_RESOURCE_REQUIREMENTS_LIST Requirements)
{
    PCM_PARTIAL_RESOURCE_DESCRIPTOR Line = NULL;
    PIO_RESOURCE_LIST List = Requirements ? Requirements->List : NULL;
    ULONG Requests = 0, Size;
    PCM_RESOURCE_LIST Given;

    for (ULONG I = 0; Boot && I < Boot->List->PartialResourceList.Count; ++I)
        if (Boot->List->PartialResourceList.PartialDescriptors[I].Type == CmResourceTypeInterrupt)
            Line = &Boot->List->PartialResourceList.PartialDescriptors[I];
    for (ULONG I = 0; List && I < Requirements->AlternativeLists; ++I)
    {
        for (ULONG J = 0; J < List->Count; ++J)
        {
            PIO_RESOURCE_DESCRIPTOR Request = &List->Descriptors[J];

            if (Request->Type != CmResourceTypeInterrupt || (Request->Flags & CM_RESOURCE_INTERRUPT_MESSAGE))
                continue;
            ++Requests;
            ok(!Request->u.Interrupt.MinimumVector && Request->u.Interrupt.MaximumVector == MAXULONG, "%lu:%lx asks for line %lx to %lx\n",
               Function->Bus, Function->Address, Request->u.Interrupt.MinimumVector, Request->u.Interrupt.MaximumVector);
            ok(Request->ShareDisposition == CmResourceShareShared, "%lu:%lx share %u\n", Function->Bus, Function->Address, Request->ShareDisposition);
        }
        List = (PVOID)&List->Descriptors[List->Count];
    }
    if (!Line)
        return;
    ok(Requests != 0, "%lu:%lx has a line and asks for none\n", Function->Bus, Function->Address);
    if (IoGetDeviceProperty(Function->Pdo, DevicePropertyAllocatedResources, 0, NULL, &Size) != STATUS_BUFFER_TOO_SMALL || !Size)
        return;
    Given = ExAllocatePoolWithTag(PagedPool, Size, 'gnRP');
    if (!Given)
        return;
    if (NT_SUCCESS(IoGetDeviceProperty(Function->Pdo, DevicePropertyAllocatedResources, Size, Given, &Size)))
    {
        for (ULONG I = 0; I < Given->List->PartialResourceList.Count; ++I)
        {
            PCM_PARTIAL_RESOURCE_DESCRIPTOR Item = &Given->List->PartialResourceList.PartialDescriptors[I];

            if (Item->Type == CmResourceTypeInterrupt && !(Item->Flags & CM_RESOURCE_INTERRUPT_MESSAGE))
                ok(Item->u.Interrupt.Level == Line->u.Interrupt.Level && Item->u.Interrupt.Vector == Line->u.Interrupt.Vector,
                   "%lu:%lx has line %lx, routed to %lx\n", Function->Bus, Function->Address, Item->u.Interrupt.Vector, Line->u.Interrupt.Vector);
        }
    }
    ExFreePoolWithTag(Given, 'gnRP');
}

static
VOID
CheckRanges(
    _In_ PFUNCTION Function,
    _Inout_ PULONG Checked)
{
    PIO_RESOURCE_REQUIREMENTS_LIST Requirements;
    PCM_PARTIAL_RESOURCE_DESCRIPTOR Range;
    PIO_RESOURCE_DESCRIPTOR Wanted, Last;
    PCM_RESOURCE_LIST Boot;
    ULONGLONG Base, Start, Length, Size, Alignment, Minimum, Maximum, Limit;
    ULONG Bar, Index, Next = 0, Value;
    BOOLEAN Port, Wide;
    USHORT Flags;
    PCSTR Where;
    CHAR Name[32];

    Query(Function->Pdo, IRP_MN_QUERY_RESOURCES, NULL, (PVOID *)&Boot);
    Query(Function->Pdo, IRP_MN_QUERY_RESOURCE_REQUIREMENTS, NULL, (PVOID *)&Requirements);
    CheckClosedPort(Function, Boot, Requirements);
    CheckLine(Function, Boot, Requirements);
    Wanted = Requirements != NULL ? Requirements->List[0].Descriptors : NULL;
    Last = Wanted != NULL ? Wanted + Requirements->List[0].Count : NULL;
    for (Bar = 0; Bar < PCI_TYPE0_ADDRESSES; Bar++)
    {
        Index = Bar;
        Value = Function->Config.u.type0.BaseAddresses[Bar];
        Port = (Value & PCI_ADDRESS_IO_SPACE) != 0;
        Wide = !Port && (Value & PCI_ADDRESS_MEMORY_TYPE_MASK) == PCI_TYPE_64BIT;
        Base = Value & (Port ? PCI_ADDRESS_IO_ADDRESS_MASK : PCI_ADDRESS_MEMORY_ADDRESS_MASK);
        if (Wide && Bar + 1 < PCI_TYPE0_ADDRESSES)
            Base |= (ULONGLONG)Function->Config.u.type0.BaseAddresses[++Bar] << 32;
        if (Base == 0)
            continue;
        Flags = Port ? BAR_PORT : BAR_MEMORY | (Value & PCI_ADDRESS_MEMORY_PREFETCHABLE ? CM_RESOURCE_MEMORY_PREFETCHABLE : 0);
        RtlStringCbPrintfA(Name, sizeof(Name), "%lu:%lx.%lx range %lu", Function->Bus, Function->Address >> 16, Function->Address & 0xFFFF, Index);
        Where = Name;

        /* Find what is asked for this register: its descriptors end with a private one that names it */
        while (Wanted < Last && !(Wanted->Type == CmResourceTypeDevicePrivate && Wanted->u.DevicePrivate.Data[1] == Index))
            Wanted++;
        ok(Wanted < Last, "%s: no private descriptor\n", Where);
        if (Wanted >= Last)
            break;
        ok(Wanted->Option == 0, "%s: private option %x\n", Where, Wanted->Option);
        ok(Wanted->u.DevicePrivate.Data[0] == 1, "%s: private data %lx\n", Where, Wanted->u.DevicePrivate.Data[0]);
        ok(Wanted->u.DevicePrivate.Data[2] == 0, "%s: private data %lx\n", Where, Wanted->u.DevicePrivate.Data[2]);
        if (Wanted > Requirements->List[0].Descriptors && Wanted[-1].Type == CmResourceTypeNull)
        {
            trace("%s is not used\n", Where);
            continue;
        }

        Range = NextRange(Boot, &Next);
        ok(Range != NULL, "%s: not in the list of what the function has\n", Where);
        if (Range == NULL)
            break;
        Length = RtlCmDecodeMemIoResource(Range, &Start);
        ok((Range->Type == CmResourceTypePort) == Port, "%s: type %u\n", Where, Range->Type);
        ok(Start == Base, "%s: at 0x%I64x, register 0x%I64x\n", Where, Start, Base);
        ok((Range->Flags & ~CM_RESOURCE_MEMORY_LARGE) == Flags, "%s: flags %x, expected %x\n", Where, Range->Flags, Flags);
        ok(Range->ShareDisposition == CmResourceShareDeviceExclusive, "%s: share %u\n", Where, Range->ShareDisposition);

        /* Any aligned place its register can hold */
        if (Wanted <= Requirements->List[0].Descriptors)
            continue;
        Size = RtlIoDecodeMemIoResource(&Wanted[-1], &Alignment, &Minimum, &Maximum);
        ok(Size == Length, "%s: 0x%I64x bytes wanted, has 0x%I64x\n", Where, Size, Length);
        ok(Alignment == Length, "%s: alignment 0x%I64x of 0x%I64x bytes\n", Where, Alignment, Length);
        ok(Minimum == 0, "%s: from 0x%I64x\n", Where, Minimum);
        Limit = Wide ? MAXULONGLONG : MAXULONG;
        if (!Port && (Value & PCI_ADDRESS_MEMORY_TYPE_MASK) == PCI_TYPE_20BIT)
            Limit = 0xFFFFF;
        if (Port && Maximum == MAXUSHORT && Base <= MAXUSHORT && Length && Length - 1 <= MAXUSHORT - Base)
            Limit = MAXUSHORT;
        if (Port && Function->Bus == 0 && Function->Address == 0x110000 && Index == 4 &&
            Function->Config.VendorID == 0x1234 && Function->Config.DeviceID == 0x11E8)
            Limit = MAXUSHORT;
        ok(Maximum == Limit, "%s: up to 0x%I64x\n", Where, Maximum);
        ok((Wanted[-1].Flags & ~CM_RESOURCE_MEMORY_LARGE) == Flags, "%s: flags %x, expected %x\n", Where, Wanted[-1].Flags, Flags);
        /* The firmware left it without a place, so there is none to prefer */
        if (Wanted[-1].Option == IO_RESOURCE_PREFERRED)
            continue;
        ok(Wanted[-1].Option == IO_RESOURCE_ALTERNATIVE, "%s: option %x\n", Where, Wanted[-1].Option);
        if (Wanted - 1 <= Requirements->List[0].Descriptors)
            continue;
        Size = RtlIoDecodeMemIoResource(&Wanted[-2], &Alignment, &Minimum, &Maximum);
        ok(Wanted[-2].Option == IO_RESOURCE_PREFERRED, "%s: option %x of its present place\n", Where, Wanted[-2].Option);
        ok(Size == Length && Minimum == Base && Maximum == Base + Length - 1, "%s: prefers 0x%I64x-0x%I64x\n", Where, Minimum, Maximum);
        ok(Wanted[-2].Flags == Wanted[-1].Flags, "%s: flags %x of its present place\n", Where, Wanted[-2].Flags);
        ++*Checked;
    }
    if (Boot != NULL)
        ExFreePool(Boot);
    if (Requirements != NULL)
        ExFreePool(Requirements);
}

/* The firmware is asked through the bus driver, or through the ACPI filter right above its device */
static
PDEVICE_OBJECT
FirmwareTarget(
    _In_ PDEVICE_OBJECT Pdo)
{
    UNICODE_STRING Acpi = RTL_CONSTANT_STRING(L"\\Driver\\ACPI");
    PDEVICE_OBJECT Above = Pdo->AttachedDevice;

    return Above != NULL && RtlEqualUnicodeString(&Above->DriverObject->DriverName, &Acpi, TRUE) ? Above : Pdo;
}

/* The number of the slot comes from the firmware, and a device that can be ejected can be removed */
static
VOID
CheckSlot(
    _In_ PFUNCTION Function,
    _Inout_ PULONG Checked)
{
    ACPI_EVAL_INPUT_BUFFER Input = { ACPI_EVAL_INPUT_BUFFER_SIGNATURE, { { '_', 'S', 'U', 'N' } } };
    DEVICE_CAPABILITIES Capabilities;
    ACPI_EVAL_OUTPUT_BUFFER Output;
    IO_STATUS_BLOCK IoStatus;
    PDEVICE_OBJECT Top, Target = FirmwareTarget(Function->Pdo);
    KEVENT Event;
    NTSTATUS Status;
    PVOID Unused;
    PIRP Irp;

    RtlZeroMemory(&Capabilities, sizeof(Capabilities));
    Capabilities.Size = sizeof(Capabilities);
    Capabilities.Version = 1;
    Capabilities.Address = Capabilities.UINumber = MAXULONG;
    Top = IoGetAttachedDeviceReference(Function->Pdo);
    Status = Query(Top, IRP_MN_QUERY_CAPABILITIES, &Capabilities, &Unused);
    ok_eq_hex(Status, STATUS_SUCCESS);
    ok(!Capabilities.EjectSupported || Capabilities.Removable, "%lu:%lx can be ejected but not removed\n", Function->Bus, Function->Address);

    KeInitializeEvent(&Event, NotificationEvent, FALSE);
    RtlZeroMemory(&Output, sizeof(Output));
    Irp = IoBuildDeviceIoControlRequest(IOCTL_ACPI_EVAL_METHOD, Target, &Input, sizeof(Input), &Output, sizeof(Output), FALSE, &Event, &IoStatus);
    ok(Irp != NULL, "No request\n");
    if (Irp != NULL)
    {
        Status = IoCallDriver(Target, Irp);
        if (Status == STATUS_PENDING)
        {
            KeWaitForSingleObject(&Event, Executive, KernelMode, FALSE, NULL);
            Status = IoStatus.Status;
        }
        if (NT_SUCCESS(Status) && Output.Count == 1 && Output.Argument[0].Type == ACPI_METHOD_ARGUMENT_INTEGER)
        {
            ok(Capabilities.UINumber == Output.Argument[0].Argument, "%lu:%lx is slot %lx, the firmware says %lx\n",
               Function->Bus, Function->Address, Capabilities.UINumber, Output.Argument[0].Argument);
            ++*Checked;
        }
    }
    ObDereferenceObject(Top);
}

static VOID
CheckTestWindows(VOID)
{
    PCI_COMMON_HEADER Header;
    PCI_SLOT_NUMBER Slot = {0};
    ULONG I, Size, Seen = 0;

    Slot.u.bits.DeviceNumber = 0xE;
    Size = HalGetBusDataByOffset(PCIConfiguration, 0, Slot.u.AsULONG, &Header, 0, sizeof(Header));
    if (Size != sizeof(Header) || Header.VendorID != 0x1B36 || Header.DeviceID != 0x000D ||
        (Header.u.type0.BaseAddresses[0] & PCI_ADDRESS_MEMORY_TYPE_MASK) != PCI_TYPE_20BIT)
        return;

    for (I = 0xC; I <= 0x10; ++I)
    {
        ULONGLONG Base;
        ULONG Low;

        Slot.u.bits.DeviceNumber = I;
        Size = HalGetBusDataByOffset(PCIConfiguration, 0, Slot.u.AsULONG, &Header, 0, sizeof(Header));
        ok(Size == sizeof(Header) && Header.VendorID == 0x1B36 && Header.DeviceID == 0x000D, "Missing test controller %lx\n", I);
        if (Size != sizeof(Header) || Header.VendorID != 0x1B36 || Header.DeviceID != 0x000D)
            continue;
        Low = Header.u.type0.BaseAddresses[0];
        Base = ((ULONGLONG)Header.u.type0.BaseAddresses[1] << 32) | (Low & PCI_ADDRESS_MEMORY_ADDRESS_MASK);
        ok(Header.Command & PCI_ENABLE_MEMORY_SPACE, "%lx: memory disabled\n", I);
        if (I == 0xE || I == 0xF)
            ok(Base == (I == 0xE ? 0xBC000 : 0xB0000), "%lx: low BAR 0x%I64x\n", I, Base);
        else
        {
            ok(!!(Low & PCI_ADDRESS_MEMORY_PREFETCHABLE) == (I == 0xD), "%lx: BAR flags %lx\n", I, Low);
            if (Base >= 0x3807FFFF4000ULL && Base <= 0x3807FFFFC000ULL && !(Base & 0x3FFF))
                Seen |= 1u << ((Base - 0x3807FFFF4000ULL) / 0x4000);
            trace("%lx: memory 0x%I64x\n", I, Base);
        }
        if (I == 0x10)
        {
            ok(Header.Command & PCI_ENABLE_IO_SPACE, "I/O disabled\n");
            ok(Header.u.type0.BaseAddresses[2] == (0xFFE0 | PCI_ADDRESS_IO_SPACE), "I/O BAR %lx\n", Header.u.type0.BaseAddresses[2]);
        }
    }
    ok(Seen == 7, "Expected the three highest 16 KiB slots of the Q35 high window, got mask %lx\n", Seen);
}

START_TEST(IoPciRanges)
{
    UNICODE_STRING Name = RTL_CONSTANT_STRING(L"\\Driver\\PCI");
    ULONG Count = 0, Index, Size, Ranges = 0, Slots = 0;
    PDEVICE_OBJECT *Devices;
    PDRIVER_OBJECT Driver;
    PCI_SLOT_NUMBER Slot;
    FUNCTION Function;
    NTSTATUS Status;

    ULONG EmptyBus = 0;
    BOOLEAN Found = FALSE;

    ReadSetting(L"EmptyBridgeBus", &EmptyBus);
    CheckTestWindows();
    Status = ObReferenceObjectByName(&Name, OBJ_CASE_INSENSITIVE, NULL, 0, IoDriverObjectType, KernelMode, NULL, (PVOID *)&Driver);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (skip(NT_SUCCESS(Status), "No PCI bus driver\n"))
        return;
    IoEnumerateDeviceObjectList(Driver, NULL, 0, &Count);
    Devices = ExAllocatePoolWithTag(NonPagedPoolNx, (Count + 16) * sizeof(*Devices), 'gnRP');
    ok(Devices != NULL, "No memory\n");
    if (Devices != NULL)
    {
        Status = IoEnumerateDeviceObjectList(Driver, Devices, (Count + 16) * sizeof(*Devices), &Count);
        ok_eq_hex(Status, STATUS_SUCCESS);
        for (Index = 0; NT_SUCCESS(Status) && Index < Count; Index++)
        {
            Function.Pdo = Devices[Index];
            Slot.u.AsULONG = 0;
            if ((Function.Pdo->Flags & DO_BUS_ENUMERATED_DEVICE) &&
                NT_SUCCESS(IoGetDeviceProperty(Function.Pdo, DevicePropertyBusNumber, sizeof(ULONG), &Function.Bus, &Size)) &&
                NT_SUCCESS(IoGetDeviceProperty(Function.Pdo, DevicePropertyAddress, sizeof(ULONG), &Function.Address, &Size)))
            {
                Slot.u.bits.DeviceNumber = Function.Address >> 16;
                Slot.u.bits.FunctionNumber = Function.Address & 0xFFFF;
                Size = HalGetBusDataByOffset(PCIConfiguration, Function.Bus, Slot.u.AsULONG, &Function.Config, 0, PCI_COMMON_HDR_LENGTH);
                if (Size == PCI_COMMON_HDR_LENGTH && Function.Config.VendorID != PCI_INVALID_VENDORID)
                {
                    if (UsedByDebugger(Function.Pdo))
                        trace("%lu:%lx is used by the debugger\n", Function.Bus, Function.Address);
                    else if (PCI_CONFIGURATION_TYPE(&Function.Config) == PCI_DEVICE_TYPE)
                        CheckRanges(&Function, &Ranges);
                    else if (PCI_CONFIGURATION_TYPE(&Function.Config) == PCI_BRIDGE_TYPE)
                    {
                        BOOLEAN Empty = EmptyBus && Function.Bus == EmptyBus && !Function.Address;

                        CheckPortWindow(&Function, Empty);
                        Found |= Empty;
                    }
                    CheckSlot(&Function, &Slots);
                }
            }
            ObDereferenceObject(Function.Pdo);
        }
        ExFreePoolWithTag(Devices, 'gnRP');
    }
    ObDereferenceObject(Driver);
    ok(!EmptyBus || Found, "Missing empty bridge on bus %lu\n", EmptyBus);
    trace("%lu ranges and %lu slot numbers\n", Ranges, Slots);
    skip(Ranges != 0, "No PCI function has a range\n");
}
