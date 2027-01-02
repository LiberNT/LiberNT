/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     MSI and MSI-X interrupts of PCI functions
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "bus.h"
#include <libernt/hal/msi.h>

/* PCI Local Bus Specification 3.0, section 6.8 */
#define MSI_CONTROL             2
#define MSI_ADDRESS             4
#define MSI_ADDRESS_HIGH        8
#define MSI_DATA                8
#define MSI_DATA_WIDE           12
#define MSI_ENABLE              0x0001
#define MSI_CAPABLE             0x000e
#define MSI_GRANTED             0x0070
#define MSI_WIDE                0x0080
#define MSIX_CONTROL            2
#define MSIX_TABLE              4
#define MSIX_ENTRIES            0x07ff
#define MSIX_MASK_ALL           0x4000
#define MSIX_ENABLE             0x8000
#define MSIX_ENTRY_MASKED       1
#define MESSAGE_LIMIT           16

typedef struct _MSIX_ENTRY
{
    ULONG AddressLow, AddressHigh, Data, Control;
} MSIX_ENTRY, *PMSIX_ENTRY;

typedef enum _MESSAGE_KIND
{
    MessageNone, MessageMsix, MessageMsi, MessageLine
} MESSAGE_KIND;

VOID
LbpFindMessages(PBUS_DEVICE Device)
{
    BUS_MESSAGES *Messages = &Device->Messages;
    USHORT Control, Offset;
    PCI_EXPRESS_CAPABILITIES_REGISTER Kind;
    ULONG Table;
    BOOLEAN Express;
    BOOLEAN Bridge = PCI_CONFIGURATION_TYPE(&Device->PciConfig) == PCI_BRIDGE_TYPE;

    PAGED_CODE();
    ASSERT(!Messages->Msi && !Messages->Msix);
    Express = LbpFindCapability(Device, PCI_CAPABILITY_ID_PCI_EXPRESS, &Offset) &&
              LbpConfig(Device, Offset + FIELD_OFFSET(PCI_EXPRESS_CAPABILITY, ExpressCapabilities), &Kind, sizeof(Kind), FALSE);
    Device->Wake.ExpressType = Express ? Kind.DeviceType : MAXUCHAR;
    if (Express && Device->NativePme &&
        Offset <= sizeof(PCI_COMMON_CONFIG) - FIELD_OFFSET(PCI_EXPRESS_CAPABILITY, RootStatus) - sizeof(ULONG))
    {
        if (Bridge && Kind.SlotImplemented &&
            (Kind.DeviceType == PciExpressRootPort || Kind.DeviceType == PciExpressDownstreamSwitchPort))
        {
            PCI_EXPRESS_SLOT_CAPABILITIES_REGISTER Caps;

            if (LbpConfig(Device, Offset + FIELD_OFFSET(PCI_EXPRESS_CAPABILITY, SlotCapabilities), &Caps, sizeof(Caps), FALSE) &&
                Caps.AsULONG != MAXULONG && Caps.HotPlugCapable)
                Messages->Slot = Caps;
        }
        if (Messages->Slot.HotPlugCapable || (Bridge && Kind.DeviceType == PciExpressRootPort) ||
            (!Bridge && Kind.DeviceType == PciExpressRootComplexEventCollector))
            Messages->Root = Offset;
    }
    if (!Messages->Root && PCI_CONFIGURATION_TYPE(&Device->PciConfig) != PCI_DEVICE_TYPE)
        return;
    if (LbpFindCapability(Device, PCI_CAPABILITY_ID_MSI, &Messages->Msi))
    {
        if (LbpConfig(Device, Messages->Msi + MSI_CONTROL, &Control, sizeof(Control), FALSE))
            Messages->MsiCount = min(1U << ((Control & MSI_CAPABLE) >> 1), MESSAGE_LIMIT);
        else
            Messages->Msi = 0;
    }
    if (LbpFindCapability(Device, PCI_CAPABILITY_ID_MSIX, &Messages->Msix))
    {
        if (LbpConfig(Device, Messages->Msix + MSIX_CONTROL, &Control, sizeof(Control), FALSE) &&
            LbpConfig(Device, Messages->Msix + MSIX_TABLE, &Table, sizeof(Table), FALSE) &&
            (Table & 7) < (Bridge ? PCI_TYPE1_ADDRESSES : PCI_TYPE0_ADDRESSES))
        {
            Messages->Entries = (Control & MSIX_ENTRIES) + 1;
            Messages->Bar = Table & 7;
            Messages->Offset = Table & ~7U;
        }
        else
            Messages->Msix = 0;
    }
}

static BOOLEAN
LbpReadPolicy(HANDLE Key, PCWSTR Name, PULONG Value)
{
    UCHAR Buffer[sizeof(KEY_VALUE_PARTIAL_INFORMATION) + sizeof(ULONG)];
    PKEY_VALUE_PARTIAL_INFORMATION Data = (PVOID)Buffer;
    UNICODE_STRING String;
    ULONG Length;

    RtlInitUnicodeString(&String, Name);
    if (!NT_SUCCESS(ZwQueryValueKey(Key, &String, KeyValuePartialInformation, Data, sizeof(Buffer), &Length)) ||
        Data->Type != REG_DWORD || Data->DataLength != sizeof(ULONG))
        return FALSE;
    RtlCopyMemory(Value, Data->Data, sizeof(ULONG));
    return TRUE;
}

static BOOLEAN
LbpKeyPolicy(HANDLE Key, PBOOLEAN Allowed, PULONG Limit)
{
    UNICODE_STRING Name = RTL_CONSTANT_STRING(L"Interrupt Management\\MessageSignaledInterruptProperties");
    OBJECT_ATTRIBUTES Attributes;
    HANDLE Properties;
    ULONG Value;
    BOOLEAN Found = FALSE;

    InitializeObjectAttributes(&Attributes, &Name, OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE, Key, NULL);
    if (NT_SUCCESS(ZwOpenKey(&Properties, KEY_READ, &Attributes)))
    {
        Found = LbpReadPolicy(Properties, L"MSISupported", &Value);
        if (Found)
            *Allowed = Value != 0;
        if (LbpReadPolicy(Properties, L"MessageNumberLimit", &Value))
            *Limit = Value;
        ZwClose(Properties);
    }
    ZwClose(Key);
    return Found;
}

static BOOLEAN
LbpServicePolicy(PBUS_DEVICE Device, PBOOLEAN Allowed, PULONG Limit)
{
    PDEVICE_NODE Node = IopGetDeviceNode(Device->Self);
    WCHAR Path[256];
    UNICODE_STRING Name;
    OBJECT_ATTRIBUTES Attributes;
    HANDLE Key;

    if (!Node || !Node->ServiceName.Length)
        return FALSE;
    RtlInitEmptyUnicodeString(&Name, Path, sizeof(Path));
    if (!NT_SUCCESS(RtlAppendUnicodeToString(&Name, L"\\Registry\\Machine\\System\\CurrentControlSet\\Services\\")) ||
        !NT_SUCCESS(RtlAppendUnicodeStringToString(&Name, &Node->ServiceName)))
        return FALSE;
    InitializeObjectAttributes(&Attributes, &Name, OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE, NULL, NULL);
    return NT_SUCCESS(ZwOpenKey(&Key, KEY_READ, &Attributes)) && LbpKeyPolicy(Key, Allowed, Limit);
}

/* These classes start from the boot hive, before an INF has stored their policy. */
static BOOLEAN
LbpDefaultMessages(PPCI_COMMON_CONFIG Config)
{
    if (Config->BaseClass == PCI_CLASS_DISPLAY_CTLR)
        return TRUE;
    if (Config->BaseClass == PCI_CLASS_SERIAL_BUS_CTLR)
        return Config->SubClass == PCI_SUBCLASS_SB_USB && Config->ProgIf == 0x30;
    if (Config->BaseClass != PCI_CLASS_MASS_STORAGE_CTLR)
        return FALSE;
    return (Config->SubClass == PCI_SUBCLASS_MSC_AHCI_CTLR && Config->ProgIf == 1) ||
           (Config->SubClass == PCI_SUBCLASS_MSC_NVM_CTLR && Config->ProgIf == 2);
}

BOOLEAN
LbpOwnsPort(PBUS_DEVICE Device)
{
    PDEVICE_OBJECT Top;
    BOOLEAN Owned;

    PAGED_CODE();
    ASSERT(Device->Messages.Root != 0);
    Top = IoGetAttachedDeviceReference(Device->Self);
    Owned = LbpOurDevice(Top) != NULL;
    ObDereferenceObject(Top);
    return Owned;
}

/* Returns the most messages the function may ask for, zero for none. */
static ULONG
LbpMessageLimit(PBUS_DEVICE Device)
{
    static const ULONG Keys[] = {PLUGPLAY_REGKEY_DEVICE, PLUGPLAY_REGKEY_DRIVER};
    BOOLEAN Allowed = FALSE, Found = FALSE;
    ULONG I, Limit = 0;
    HANDLE Key;

    PAGED_CODE();
    if ((!Device->Messages.Msi && !Device->Messages.Msix) || LbpDebuggerPath(Device))
        return 0;
    for (I = 0; I < RTL_NUMBER_OF(Keys); ++I)
        if (NT_SUCCESS(IoOpenDeviceRegistryKey(Device->Self, Keys[I], KEY_READ, &Key)) &&
            LbpKeyPolicy(Key, &Allowed, &Limit))
            Found = TRUE;
    if (!Found)
        Found = LbpServicePolicy(Device, &Allowed, &Limit);
    if (!Found)
        Allowed = Device->Messages.Root ? LbpOwnsPort(Device) : LbpDefaultMessages(&Device->PciConfig);
    if (!Allowed)
        return 0;
    return Limit ? Limit : MAXULONG;
}

/* A driver package stores its policy after the first query; the resources are then asked for again. */
BOOLEAN
LbpMessagesChanged(PBUS_DEVICE Device)
{
    PAGED_CODE();
    return !Device->Messages.Offered && LbpMessageLimit(Device) != 0;
}

static VOID
LbpDescribeInterrupt(PIO_RESOURCE_DESCRIPTOR Request, MESSAGE_KIND Kind, ULONG Count, const IO_RESOURCE_DESCRIPTOR *Line)
{
    if (Kind == MessageLine)
    {
        ASSERT(Line != NULL);
        *Request = *Line;
        return;
    }
    Request->Type = CmResourceTypeInterrupt;
    Request->ShareDisposition = CmResourceShareDeviceExclusive;
    Request->Flags = CM_RESOURCE_INTERRUPT_LATCHED | CM_RESOURCE_INTERRUPT_MESSAGE;
    if (Line && (Line->Flags & CM_RESOURCE_INTERRUPT_POLICY_INCLUDED))
    {
        Request->Flags |= CM_RESOURCE_INTERRUPT_POLICY_INCLUDED;
        Request->u.Interrupt = Line->u.Interrupt;
    }
    Request->u.Interrupt.MinimumVector = CM_RESOURCE_INTERRUPT_MESSAGE_TOKEN - (Kind == MessageMsi ? Count - 1 : 0);
    Request->u.Interrupt.MaximumVector = CM_RESOURCE_INTERRUPT_MESSAGE_TOKEN;
}

/* Offers MSI-X, then MSI, then the line interrupt already described; frees or returns the list it was given. */
NTSTATUS
LbpOfferMessages(PBUS_DEVICE Device, PIO_RESOURCE_REQUIREMENTS_LIST *Requirements)
{
    PIO_RESOURCE_REQUIREMENTS_LIST Old = *Requirements, New;
    BUS_MESSAGES *Messages = &Device->Messages;
    const IO_RESOURCE_DESCRIPTOR *Line = NULL;
    MESSAGE_KIND Kinds[3];
    ULONG Counts[3], Limit, Kind = 0, Base, Lists, Wanted, I, J;
    PIO_RESOURCE_LIST List;
    SIZE_T Size;

    PAGED_CODE();
    ASSERT(Old->AlternativeLists == 1);
    Limit = LbpMessageLimit(Device);
    if (!Limit)
    {
        Messages->Offered = FALSE;
        return STATUS_SUCCESS;
    }
    Base = Old->List->Count;
    if (Base && Old->List->Descriptors[Base - 1].Type == CmResourceTypeInterrupt)
        Line = &Old->List->Descriptors[--Base];
    if (Messages->Msix)
    {
        Kinds[Kind] = MessageMsix;
        Counts[Kind++] = min(Messages->Entries, Limit);
    }
    if (Messages->Msi)
    {
        for (Wanted = Messages->MsiCount; Wanted > Limit; Wanted >>= 1)
            ;
        Kinds[Kind] = MessageMsi;
        Counts[Kind++] = Wanted;
    }
    if (Line)
    {
        Kinds[Kind] = MessageLine;
        Counts[Kind++] = 1;
    }
    ASSERT(Kind != 0);
    Lists = Kinds[0] == MessageMsix && Counts[0] > 1 ? Kind : 1;
    Size = FIELD_OFFSET(IO_RESOURCE_REQUIREMENTS_LIST, List);
    for (I = 0; I < Lists; ++I)
    {
        Wanted = Lists == 1 ? Kind : (Kinds[I] == MessageMsix ? Counts[I] : 1);
        Size += FIELD_OFFSET(IO_RESOURCE_LIST, Descriptors) + (SIZE_T)(Base + Wanted) * sizeof(IO_RESOURCE_DESCRIPTOR);
    }
    ASSERT(Size <= MAXULONG);
    New = ExAllocatePoolWithTag(PagedPool, max(Size, sizeof(*New)), BUS_TAG);
    if (!New)
        return STATUS_INSUFFICIENT_RESOURCES;
    RtlZeroMemory(New, max(Size, sizeof(*New)));
    RtlCopyMemory(New, Old, FIELD_OFFSET(IO_RESOURCE_REQUIREMENTS_LIST, List));
    New->ListSize = (ULONG)Size;
    New->AlternativeLists = Lists;
    List = New->List;
    for (I = 0; I < Lists; ++I)
    {
        Wanted = Lists == 1 ? Kind : (Kinds[I] == MessageMsix ? Counts[I] : 1);
        List->Version = List->Revision = 1;
        List->Count = Base + Wanted;
        RtlCopyMemory(List->Descriptors, Old->List->Descriptors, Base * sizeof(IO_RESOURCE_DESCRIPTOR));
        for (J = 0; J < Wanted; ++J)
        {
            ULONG Choice = Lists == 1 ? J : I;
            LbpDescribeInterrupt(&List->Descriptors[Base + J], Kinds[Choice], Counts[Choice], Line);
            if (Lists == 1 && J)
                List->Descriptors[Base + J].Option = IO_RESOURCE_ALTERNATIVE;
        }
        List = (PVOID)&List->Descriptors[List->Count];
    }
    ASSERT((PUCHAR)List == (PUCHAR)New + Size);
    ExFreePool(Old);
    *Requirements = New;
    Messages->Offered = TRUE;
    return STATUS_SUCCESS;
}

/* PnP can cache the line before the INF has installed the message policy. */
NTSTATUS
LbpFilterMessages(PBUS_DEVICE Device, PULONG_PTR Information)
{
    PIO_RESOURCE_REQUIREMENTS_LIST Current = (PVOID)*Information;
    ULONG Header = FIELD_OFFSET(IO_RESOURCE_REQUIREMENTS_LIST, List[0].Descriptors);
    ULONG I, Count;
    NTSTATUS Status;

    PAGED_CODE();
    ASSERT(Device->Pci && !Device->Fdo);
    ASSERT(Device->Lock.OwnerThread == KeGetCurrentThread());
    if (Device->Started || (!Device->Messages.Msi && !Device->Messages.Msix) ||
        !Current || Current->ListSize < Header || Current->AlternativeLists != 1)
        return STATUS_NOT_SUPPORTED;
    Count = Current->List->Count;
    if (!Count || Count > (Current->ListSize - Header) / sizeof(IO_RESOURCE_DESCRIPTOR) ||
        Current->List->Descriptors[Count - 1].Type != CmResourceTypeInterrupt)
        return STATUS_NOT_SUPPORTED;
    for (I = 0; I < Count; ++I)
    {
        PIO_RESOURCE_DESCRIPTOR Request = &Current->List->Descriptors[I];

        if (Request->Type == CmResourceTypeInterrupt && (I != Count - 1 || Request->Option ||
            (Request->Flags & CM_RESOURCE_INTERRUPT_MESSAGE)))
            return STATUS_NOT_SUPPORTED;
    }
    Status = LbpOfferMessages(Device, &Current);
    if (!NT_SUCCESS(Status))
        return Status;
    if (!Device->Messages.Offered)
        return STATUS_NOT_SUPPORTED;
    *Information = (ULONG_PTR)Current;
    return STATUS_SUCCESS;
}

/* The table is found through the BAR the function decodes now, not the one it had at enumeration. */
static BOOLEAN
LbpTableAddress(PBUS_DEVICE Device, PPHYSICAL_ADDRESS Address)
{
    ULONG Offset = FIELD_OFFSET(PCI_COMMON_CONFIG, u.type0.BaseAddresses) + Device->Messages.Bar * sizeof(ULONG);
    ULONG Low, High = 0;

    if (!LbpConfig(Device, Offset, &Low, sizeof(Low), FALSE) || (Low & PCI_ADDRESS_IO_SPACE))
        return FALSE;
    if ((Low & PCI_ADDRESS_MEMORY_TYPE_MASK) == PCI_TYPE_64BIT &&
        (Device->Messages.Bar + 1 >= (PCI_CONFIGURATION_TYPE(&Device->PciConfig) == PCI_BRIDGE_TYPE ? PCI_TYPE1_ADDRESSES : PCI_TYPE0_ADDRESSES) ||
         !LbpConfig(Device, Offset + sizeof(ULONG), &High, sizeof(High), FALSE)))
        return FALSE;
    Low &= PCI_ADDRESS_MEMORY_ADDRESS_MASK;
    if (!Low && !High)
        return FALSE;
    Address->QuadPart = (LONGLONG)((((ULONGLONG)High << 32) | Low) + Device->Messages.Offset);
    return TRUE;
}

static NTSTATUS
LbpRouteMessage(PBUS_DEVICE Device, ULONG Index, ULONG Vector, KAFFINITY Affinity, ULONG Count, PMSIX_ENTRY Route)
{
    HAL_REQUESTER_ROUTING_INFO Info;
    NTSTATUS Status;

    RtlZeroMemory(&Info, sizeof(Info));
    Info.Routing.Version = HAL_MESSAGE_ROUTING_INFO_VERSION;
    Info.Routing.Flags = HAL_MSI_ROUTING_REQUESTER;
    Info.Routing.TargetProcessors = Affinity;
    Info.Routing.Vector = Vector;
    Info.Routing.MessageCount = Count;
    Info.RequesterId = LbpRequester(Device);
    Info.MessageIndex = Index;
    Info.RequesterMessages = max(Device->Messages.Entries, Device->Messages.MsiCount);
    Status = HalpGetMessageRoutingInfo(&Info.Routing);
    if (!NT_SUCCESS(Status))
        return Status;
    Route->AddressLow = Info.Routing.MessageAddress.LowPart;
    Route->AddressHigh = (ULONG)Info.Routing.MessageAddress.HighPart;
    Route->Data = Info.Routing.MessageData;
    Route->Control = 0;
    return STATUS_SUCCESS;
}

static BOOLEAN
LbpWriteEntry(PMSIX_ENTRY Entry, const MSIX_ENTRY *Route)
{
    WRITE_REGISTER_ULONG(&Entry->Control, MSIX_ENTRY_MASKED);
    WRITE_REGISTER_ULONG(&Entry->AddressLow, Route->AddressLow);
    WRITE_REGISTER_ULONG(&Entry->AddressHigh, Route->AddressHigh);
    WRITE_REGISTER_ULONG(&Entry->Data, Route->Data);
    WRITE_REGISTER_ULONG(&Entry->Control, Route->Control);
    return READ_REGISTER_ULONG(&Entry->AddressLow) == Route->AddressLow &&
           READ_REGISTER_ULONG(&Entry->AddressHigh) == Route->AddressHigh &&
           READ_REGISTER_ULONG(&Entry->Data) == Route->Data &&
           (READ_REGISTER_ULONG(&Entry->Control) & MSIX_ENTRY_MASKED) == (Route->Control & MSIX_ENTRY_MASKED);
}

static BOOLEAN
LbpSetControl(PBUS_DEVICE Device, USHORT Offset, USHORT Clear, USHORT Set)
{
    USHORT Control, Check;

    if (!LbpConfig(Device, Offset, &Control, sizeof(Control), FALSE))
        return FALSE;
    Control = (Control & ~Clear) | Set;
    return LbpConfig(Device, Offset, &Control, sizeof(Control), TRUE) &&
           LbpConfig(Device, Offset, &Check, sizeof(Check), FALSE) &&
           (Check & (Clear | Set)) == Set;
}

static BOOLEAN
LbpWriteMsi(PBUS_DEVICE Device)
{
    BUS_MESSAGES *Messages = &Device->Messages;
    const MSIX_ENTRY *Route = Messages->Routes;
    USHORT Control, Data = (USHORT)Route->Data, ReadData;
    USHORT DataOffset;
    ULONG Address, Log = 0;

    if (!LbpSetControl(Device, Messages->Msi + MSI_CONTROL, MSI_ENABLE, 0) ||
        !LbpConfig(Device, Messages->Msi + MSI_CONTROL, &Control, sizeof(Control), FALSE) ||
        (!(Control & MSI_WIDE) && Route->AddressHigh))
        return FALSE;
    DataOffset = Messages->Msi + ((Control & MSI_WIDE) ? MSI_DATA_WIDE : MSI_DATA);
    if (!LbpConfig(Device, Messages->Msi + MSI_ADDRESS, (PVOID)&Route->AddressLow, sizeof(ULONG), TRUE) ||
        ((Control & MSI_WIDE) &&
         !LbpConfig(Device, Messages->Msi + MSI_ADDRESS_HIGH, (PVOID)&Route->AddressHigh, sizeof(ULONG), TRUE)) ||
        !LbpConfig(Device, DataOffset, &Data, sizeof(Data), TRUE) ||
        !LbpConfig(Device, Messages->Msi + MSI_ADDRESS, &Address, sizeof(Address), FALSE) ||
        !LbpConfig(Device, DataOffset, &ReadData, sizeof(ReadData), FALSE) ||
        Address != Route->AddressLow || ReadData != Data)
        return FALSE;
    while ((1U << Log) < Messages->Active)
        ++Log;
    return LbpSetControl(Device, Messages->Msi + MSI_CONTROL, MSI_GRANTED, (USHORT)(Log << 4)) &&
           LbpSetControl(Device, Messages->Msi + MSI_CONTROL, 0, MSI_ENABLE);
}

static BOOLEAN
LbpWriteMsix(PBUS_DEVICE Device, const MSIX_ENTRY *Entries)
{
    BUS_MESSAGES *Messages = &Device->Messages;
    PMSIX_ENTRY Table = Messages->Table;
    ULONG I;

    if (!LbpSetControl(Device, Messages->Msix + MSIX_CONTROL, 0, MSIX_ENABLE | MSIX_MASK_ALL))
        return FALSE;
    for (I = 0; I < Messages->Entries; ++I)
    {
        /* A function may report more entries than it holds, so only those with a message must read back. */
        if (!LbpWriteEntry(&Table[I], &Entries[I]) && I < Messages->Active)
        {
            DPRINT1("PCI: MSI-X entry %lu of %02lx:%02x.%u did not keep its message\n", I, Device->BusNumber,
                    Device->SlotNumber.u.bits.DeviceNumber, Device->SlotNumber.u.bits.FunctionNumber);
            return FALSE;
        }
    }
    return LbpSetControl(Device, Messages->Msix + MSIX_CONTROL, MSIX_MASK_ALL, MSIX_ENABLE);
}

VOID
LbpFreeMessages(PBUS_DEVICE Device)
{
    BUS_MESSAGES *Messages = &Device->Messages;
    HAL_REQUESTER_ROUTING_INFO Info;

    PAGED_CODE();
    if (Messages->Table)
        MmUnmapIoSpace(Messages->Table, Messages->Entries * sizeof(MSIX_ENTRY));
    if (Messages->Routes)
    {
        RtlZeroMemory(&Info, sizeof(Info));
        Info.Routing.Version = HAL_MESSAGE_ROUTING_INFO_VERSION;
        Info.Routing.Flags = HAL_MSI_ROUTING_RELEASE_REQUESTER;
        Info.RequesterId = LbpRequester(Device);
        HalpGetMessageRoutingInfo(&Info.Routing);
        ExFreePoolWithTag(Messages->Routes, BUS_TAG);
    }
    Messages->Table = Messages->Routes = Messages->Saved = NULL;
    Messages->Numbers = NULL;
    Messages->Active = 0;
    Messages->Extended = Messages->SavedValid = FALSE;
}

VOID
LbpStopMessages(PBUS_DEVICE Device)
{
    PAGED_CODE();
    ASSERT(Device->Lock.OwnerThread == KeGetCurrentThread());
    if (Device->Messages.Active)
    {
        if (Device->Messages.Extended)
            LbpSetControl(Device, Device->Messages.Msix + MSIX_CONTROL, MSIX_ENABLE, 0);
        else
            LbpSetControl(Device, Device->Messages.Msi + MSI_CONTROL, MSI_ENABLE, 0);
    }
    LbpFreeMessages(Device);
}

static NTSTATUS
LbpProgramMessages(PBUS_DEVICE Device, PCM_PARTIAL_RESOURCE_LIST Raw, PCM_PARTIAL_RESOURCE_LIST Translated, ULONG Count)
{
    BUS_MESSAGES *Messages = &Device->Messages;
    PCM_PARTIAL_RESOURCE_DESCRIPTOR Descriptor;
    PHYSICAL_ADDRESS Address;
    PMSIX_ENTRY Routes, Entries;
    ULONG I, Next = 0, Block;
    SIZE_T Size;
    NTSTATUS Status;

    ASSERT(!Messages->Routes && !Messages->Active);
    ASSERT(Device->Lock.OwnerThread == KeGetCurrentThread());
    ASSERT(Count > 0);
    ASSERT(!Messages->Extended || Messages->Msix != 0);
    if (!Messages->Extended && (!Messages->Msi || Count != 1))
        return STATUS_DEVICE_CONFIGURATION_ERROR;
    if (Messages->Extended && Count > Messages->Entries)
        return STATUS_DEVICE_CONFIGURATION_ERROR;
    Size = Count * sizeof(MSIX_ENTRY);
    if (Messages->Extended)
        Size += (SIZE_T)Messages->Entries * (sizeof(MSIX_ENTRY) + sizeof(ULONG));
    Routes = ExAllocatePoolWithTag(NonPagedPoolNx, Size, BUS_TAG);
    if (!Routes)
        return STATUS_INSUFFICIENT_RESOURCES;
    RtlZeroMemory(Routes, Size);
    Messages->Routes = Routes;
    for (I = 0; I < Raw->Count; ++I)
    {
        if (Raw->PartialDescriptors[I].Type != CmResourceTypeInterrupt ||
            !(Raw->PartialDescriptors[I].Flags & CM_RESOURCE_INTERRUPT_MESSAGE))
            continue;
        ASSERT(Next < Count);
        Block = max(Raw->PartialDescriptors[I].u.MessageInterrupt.Raw.MessageCount, 1);
        if (Block > (Messages->Extended ? 1 : Messages->MsiCount) || (Block & (Block - 1)))
            return STATUS_DEVICE_CONFIGURATION_ERROR;
        Descriptor = &Translated->PartialDescriptors[I];
        Status = LbpRouteMessage(Device, Next, Descriptor->u.MessageInterrupt.Translated.Vector,
                                 Descriptor->u.MessageInterrupt.Translated.Affinity, Block, &Routes[Next]);
        ++Next;
        if (!NT_SUCCESS(Status))
            return Status;
        Messages->Active = Messages->Extended ? Next : Block;
    }
    ASSERT(Next == Count);
    if (!Messages->Extended)
        return LbpWriteMsi(Device) ? STATUS_SUCCESS : STATUS_DEVICE_CONFIGURATION_ERROR;
    if (!LbpTableAddress(Device, &Address))
        return STATUS_DEVICE_CONFIGURATION_ERROR;
    Messages->Table = MmMapIoSpace(Address, Messages->Entries * sizeof(MSIX_ENTRY), MmNonCached);
    if (!Messages->Table)
        return STATUS_INSUFFICIENT_RESOURCES;
    Entries = Messages->Saved = Routes + Count;
    Messages->Numbers = (PULONG)(Entries + Messages->Entries);
    for (I = 0; I < Messages->Entries; ++I)
    {
        Messages->Numbers[I] = I < Count ? I : 0;
        Entries[I] = Routes[Messages->Numbers[I]];
    }
    return LbpWriteMsix(Device, Entries) ? STATUS_SUCCESS : STATUS_DEVICE_CONFIGURATION_ERROR;
}

/* Runs with memory decoding on; a function left signalling messages by an earlier start is silenced first. */
NTSTATUS
LbpStartMessages(PBUS_DEVICE Device, PCM_RESOURCE_LIST Raw, PCM_RESOURCE_LIST Translated)
{
    BUS_MESSAGES *Messages = &Device->Messages;
    PCM_PARTIAL_RESOURCE_LIST List;
    ULONG I, Count = 0;
    BOOLEAN MsiBlock = FALSE;
    NTSTATUS Status;

    PAGED_CODE();
    ASSERT(Device->Lock.OwnerThread == KeGetCurrentThread());
    LbpFreeMessages(Device);
    if ((Messages->Msi && !LbpSetControl(Device, Messages->Msi + MSI_CONTROL, MSI_ENABLE, 0)) ||
        (Messages->Msix && !LbpSetControl(Device, Messages->Msix + MSIX_CONTROL, MSIX_ENABLE, 0)))
        return STATUS_DEVICE_CONFIGURATION_ERROR;
    if (!Raw || !Raw->Count)
        return STATUS_SUCCESS;
    List = &Raw->List->PartialResourceList;
    for (I = 0; I < List->Count; ++I)
        if (List->PartialDescriptors[I].Type == CmResourceTypeInterrupt &&
            (List->PartialDescriptors[I].Flags & CM_RESOURCE_INTERRUPT_MESSAGE))
        {
            if (List->PartialDescriptors[I].u.MessageInterrupt.Raw.MessageCount > 1)
                MsiBlock = TRUE;
            ++Count;
        }
    if (!Count)
        return STATUS_SUCCESS;
    if (!Translated || !Translated->Count || Translated->List->PartialResourceList.Count != List->Count)
        return STATUS_INVALID_PARAMETER;
    /* Several messages at one address select MSI even on a function with an MSI-X table. */
    Messages->Extended = Messages->Msix && !MsiBlock;
    Status = LbpProgramMessages(Device, List, &Translated->List->PartialResourceList, Count);
    if (!NT_SUCCESS(Status))
    {
        DPRINT1("PCI: %02lx:%02x.%u cannot signal its %lu messages (0x%08lx)\n", Device->BusNumber,
                Device->SlotNumber.u.bits.DeviceNumber, Device->SlotNumber.u.bits.FunctionNumber, Count, Status);
        LbpStopMessages(Device);
    }
    return Status;
}

VOID
LbpSaveMessages(PBUS_DEVICE Device)
{
    BUS_MESSAGES *Messages = &Device->Messages;
    USHORT Control;

    ASSERT(KeGetCurrentIrql() <= DISPATCH_LEVEL);
    if (!Messages->Extended || !Messages->Active || Messages->SavedValid)
        return;
    if (!LbpConfig(Device, Messages->Msix + MSIX_CONTROL, &Control, sizeof(Control), FALSE) ||
        Control == MAXUSHORT || !(Control & MSIX_ENABLE))
        return;
    ASSERT(Messages->Table && Messages->Saved);
    READ_REGISTER_BUFFER_ULONG(Messages->Table, Messages->Saved, Messages->Entries * (sizeof(MSIX_ENTRY) / sizeof(ULONG)));
    Messages->SavedValid = TRUE;
}

NTSTATUS
LbpRestoreMessages(PBUS_DEVICE Device)
{
    BUS_MESSAGES *Messages = &Device->Messages;
    BOOLEAN Written;

    ASSERT(KeGetCurrentIrql() <= DISPATCH_LEVEL);
    if (!Messages->Active)
        return STATUS_SUCCESS;
    if (!Messages->Extended)
        Written = LbpWriteMsi(Device);
    else if (!Messages->SavedValid)
        return STATUS_SUCCESS;
    else
        Written = LbpWriteMsix(Device, Messages->Saved);
    Messages->SavedValid = FALSE;
    return Written ? STATUS_SUCCESS : STATUS_DEVICE_CONFIGURATION_ERROR;
}

static PMSIX_ENTRY
LbpTableEntry(PVOID Context, ULONG Entry)
{
    PBUS_DEVICE Device = Context;
    PMSIX_ENTRY Table = Device->Messages.Table;

    return Table && Entry < Device->Messages.Entries ? &Table[Entry] : NULL;
}

static NTSTATUS NTAPI
LbpSetTableEntry(PVOID Context, ULONG TableEntry, ULONG MessageNumber)
{
    PBUS_DEVICE Device = Context;
    PMSIX_ENTRY Entry = LbpTableEntry(Context, TableEntry);
    MSIX_ENTRY Route;

    if (!Entry || MessageNumber >= Device->Messages.Active)
        return STATUS_INVALID_PARAMETER;
    Route = ((PMSIX_ENTRY)Device->Messages.Routes)[MessageNumber];
    Route.Control = READ_REGISTER_ULONG(&Entry->Control);
    LbpWriteEntry(Entry, &Route);
    Device->Messages.Numbers[TableEntry] = MessageNumber;
    return STATUS_SUCCESS;
}

static NTSTATUS NTAPI
LbpMaskTableEntry(PVOID Context, ULONG TableEntry)
{
    PMSIX_ENTRY Entry = LbpTableEntry(Context, TableEntry);

    if (!Entry)
        return STATUS_INVALID_PARAMETER;
    WRITE_REGISTER_ULONG(&Entry->Control, READ_REGISTER_ULONG(&Entry->Control) | MSIX_ENTRY_MASKED);
    return STATUS_SUCCESS;
}

static NTSTATUS NTAPI
LbpUnmaskTableEntry(PVOID Context, ULONG TableEntry)
{
    PMSIX_ENTRY Entry = LbpTableEntry(Context, TableEntry);

    if (!Entry)
        return STATUS_INVALID_PARAMETER;
    WRITE_REGISTER_ULONG(&Entry->Control, READ_REGISTER_ULONG(&Entry->Control) & ~MSIX_ENTRY_MASKED);
    return STATUS_SUCCESS;
}

static NTSTATUS NTAPI
LbpGetTableEntry(PVOID Context, ULONG TableEntry, PULONG MessageNumber, PBOOLEAN Masked)
{
    PBUS_DEVICE Device = Context;
    PMSIX_ENTRY Entry = LbpTableEntry(Context, TableEntry);

    if (!Entry)
        return STATUS_INVALID_PARAMETER;
    *MessageNumber = Device->Messages.Numbers[TableEntry];
    *Masked = (READ_REGISTER_ULONG(&Entry->Control) & MSIX_ENTRY_MASKED) != 0;
    return STATUS_SUCCESS;
}

static NTSTATUS NTAPI
LbpGetTableSize(PVOID Context, PULONG TableSize)
{
    PBUS_DEVICE Device = Context;

    if (!Device->Messages.Table)
        return STATUS_INVALID_PARAMETER;
    *TableSize = Device->Messages.Entries;
    return STATUS_SUCCESS;
}

NTSTATUS
LbpQueryMessageTable(PBUS_DEVICE Device, PIO_STACK_LOCATION Stack, PINTERFACE_REFERENCE Reference, PINTERFACE_DEREFERENCE Dereference)
{
    PPCI_MSIX_TABLE_CONFIG_INTERFACE Interface = (PVOID)Stack->Parameters.QueryInterface.Interface;
    USHORT Size = Stack->Parameters.QueryInterface.Size;

    PAGED_CODE();
    if (!Interface || Size < PCI_MSIX_TABLE_CONFIG_MINIMUM_SIZE ||
        Stack->Parameters.QueryInterface.Version != PCI_MSIX_TABLE_CONFIG_INTERFACE_VERSION || !Device->Messages.Table)
        return STATUS_NOT_SUPPORTED;
    Interface->Size = Size >= sizeof(*Interface) ? sizeof(*Interface) : PCI_MSIX_TABLE_CONFIG_MINIMUM_SIZE;
    Interface->Version = PCI_MSIX_TABLE_CONFIG_INTERFACE_VERSION;
    Interface->Context = Device;
    Interface->InterfaceReference = Reference;
    Interface->InterfaceDereference = Dereference;
    Interface->SetTableEntry = LbpSetTableEntry;
    Interface->MaskTableEntry = LbpMaskTableEntry;
    Interface->UnmaskTableEntry = LbpUnmaskTableEntry;
    if (Size >= sizeof(*Interface))
    {
        Interface->GetTableEntry = LbpGetTableEntry;
        Interface->GetTableSize = LbpGetTableSize;
    }
    Reference(Device);
    return STATUS_SUCCESS;
}
