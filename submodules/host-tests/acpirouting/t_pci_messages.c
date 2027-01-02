/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     MSI and MSI-X requirements, programming, restore and table access of a PCI function
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntos/bus/bus.h"

static VOID WriteTable(volatile ULONG *Register, ULONG Value);
#define WRITE_REGISTER_ULONG WriteTable
#include "ntos/bus/message.c"
#include "ntos/bus/pcicap.c"
#include <hostrt.h>

NTSTATUS LbpSetPower(PBUS_DEVICE Target, DEVICE_POWER_STATE State, BOOLEAN Cold) { return STATUS_NOT_SUPPORTED; }
NTSTATUS NTAPI KeDelayExecutionThread(KPROCESSOR_MODE Mode, BOOLEAN Alertable, PLARGE_INTEGER Interval) { return STATUS_SUCCESS; }

#define MSI_AT 0x50
#define MSIX_AT 0x70
#define TABLE_BASE 0xF0002000ULL
#define FIRST_VECTOR 0x60
#define REQUESTER 0x03A5

static UCHAR Space[256];
static MSIX_ENTRY Table[8];
static BOOLEAN PolicySet, RouteFails, Debugger;
static ULONG Policy, PolicyLimit, PolicyType = REG_DWORD, PolicySize = sizeof(ULONG), References, Mapped;
static BUS_DEVICE Device;
static ULONG Routed, Released, RoutedIndex[8];

static VOID
WriteTable(volatile ULONG *Register, ULONG Value)
{
    ULONG_PTR Offset = (ULONG_PTR)Register - (ULONG_PTR)Table;

    HOST_CHECK(Mapped && Offset <= sizeof(Table) - sizeof(Value) && !(Offset % sizeof(Value)));
    __atomic_store_n(Register, Value, __ATOMIC_SEQ_CST);
}

BOOLEAN
LbpConfig(PBUS_DEVICE Target, ULONG Offset, PVOID Data, ULONG Size, BOOLEAN Write)
{
    HOST_CHECK(Target == &Device && Offset + Size <= sizeof(Space));
    memcpy(Write ? (PVOID)&Space[Offset] : Data, Write ? Data : (PVOID)&Space[Offset], Size);
    return TRUE;
}

BOOLEAN LbpDebuggerPath(PBUS_DEVICE Target) { return Debugger; }
PDEVICE_NODE FASTCALL IopGetDeviceNode(PDEVICE_OBJECT Object) { return NULL; }

NTSTATUS NTAPI
HalpGetMessageRoutingInfo(PHAL_MESSAGE_ROUTING_INFO Info)
{
    PHAL_REQUESTER_ROUTING_INFO Requester = CONTAINING_RECORD(Info, HAL_REQUESTER_ROUTING_INFO, Routing);

    if (Info->Flags & HAL_MSI_ROUTING_RELEASE_REQUESTER)
    {
        HOST_CHECK(Requester->RequesterId == REQUESTER);
        ++Released;
        return STATUS_SUCCESS;
    }
    if (RouteFails)
        return STATUS_UNSUCCESSFUL;
    HOST_CHECK((Info->Flags & HAL_MSI_ROUTING_REQUESTER) && Requester->RequesterId == REQUESTER);
    HOST_CHECK(Requester->MessageIndex + Info->MessageCount <= Requester->RequesterMessages);
    HOST_CHECK(Requester->RequesterMessages == max(Device.Messages.Entries, Device.Messages.MsiCount));
    RoutedIndex[Routed++ % RTL_NUMBER_OF(RoutedIndex)] = Requester->MessageIndex;
    HOST_CHECK(Info->Version == HAL_MESSAGE_ROUTING_INFO_VERSION && Info->MessageCount != 0);
    Info->MessageAddress.QuadPart = 0xFEE00000 | ((ULONG)Info->TargetProcessors << 12);
    Info->MessageData = (USHORT)Info->Vector;
    return STATUS_SUCCESS;
}

PVOID NTAPI
MmMapIoSpace(PHYSICAL_ADDRESS Address, SIZE_T Size, MEMORY_CACHING_TYPE Caching)
{
    HOST_CHECK(Address.QuadPart == TABLE_BASE && Size <= sizeof(Table));
    ++Mapped;
    return Table;
}

VOID NTAPI MmUnmapIoSpace(PVOID Base, SIZE_T Size) { HOST_CHECK(Base == Table); --Mapped; }

NTSTATUS NTAPI
IoOpenDeviceRegistryKey(PDEVICE_OBJECT Object, ULONG Type, ACCESS_MASK Access, PHANDLE Key)
{
    *Key = (HANDLE)1;
    return PolicySet && Type == PLUGPLAY_REGKEY_DEVICE ? STATUS_SUCCESS : STATUS_OBJECT_NAME_NOT_FOUND;
}

NTSTATUS NTAPI ZwOpenKey(PHANDLE Key, ACCESS_MASK Access, POBJECT_ATTRIBUTES Attributes) { *Key = (HANDLE)2; return STATUS_SUCCESS; }
NTSTATUS NTAPI ZwClose(HANDLE Key) { return STATUS_SUCCESS; }

NTSTATUS NTAPI
ZwQueryValueKey(HANDLE Key, PUNICODE_STRING Name, KEY_VALUE_INFORMATION_CLASS Class, PVOID Buffer, ULONG Length, PULONG Needed)
{
    PKEY_VALUE_PARTIAL_INFORMATION Data = Buffer;
    BOOLEAN Limit = Name->Buffer[1] == L'e';

    if (Limit && !PolicyLimit)
        return STATUS_OBJECT_NAME_NOT_FOUND;
    Data->Type = PolicyType;
    Data->DataLength = PolicySize;
    *Needed = FIELD_OFFSET(KEY_VALUE_PARTIAL_INFORMATION, Data) + PolicySize;
    if (Length < *Needed)
        return STATUS_BUFFER_OVERFLOW;
    memcpy(Data->Data, Limit ? &PolicyLimit : &Policy, sizeof(ULONG));
    return STATUS_SUCCESS;
}

static USHORT Word(ULONG Offset) { USHORT Value; memcpy(&Value, &Space[Offset], sizeof(Value)); return Value; }
static ULONG Long(ULONG Offset) { ULONG Value; memcpy(&Value, &Space[Offset], sizeof(Value)); return Value; }
static VOID PutWord(ULONG Offset, USHORT Value) { memcpy(&Space[Offset], &Value, sizeof(Value)); }
static VOID PutLong(ULONG Offset, ULONG Value) { memcpy(&Space[Offset], &Value, sizeof(Value)); }

static VOID
Setup(BOOLEAN Msi, BOOLEAN Msix)
{
    LbpFreeMessages(&Device);
    memset(Space, 0, sizeof(Space));
    memset(Table, 0, sizeof(Table));
    memset(&Device, 0, sizeof(Device));
    Device.Pci = TRUE;
    Device.BusNumber = 3;
    Device.SlotNumber.u.bits.DeviceNumber = 0x14;
    Device.SlotNumber.u.bits.FunctionNumber = 5;
    Device.Self = (PDEVICE_OBJECT)&Device;
    Device.Lock.OwnerThread = KeGetCurrentThread();
    PolicySet = TRUE;
    Policy = 1;
    PolicyLimit = 0;
    RouteFails = Debugger = FALSE;
    if (Msi || Msix)
        PutWord(FIELD_OFFSET(PCI_COMMON_CONFIG, Status), PCI_STATUS_CAPABILITIES_LIST);
    Space[FIELD_OFFSET(PCI_COMMON_CONFIG, u.type0.CapabilitiesPtr)] = Msi ? MSI_AT : MSIX_AT;
    PutLong(FIELD_OFFSET(PCI_COMMON_CONFIG, u.type0.BaseAddresses[2]), 0xF0000004);
    if (Msi)
    {
        Space[MSI_AT] = PCI_CAPABILITY_ID_MSI;
        Space[MSI_AT + 1] = Msix ? MSIX_AT : 0;
        PutWord(MSI_AT + MSI_CONTROL, MSI_WIDE | (2 << 1));
    }
    if (Msix)
    {
        Space[MSIX_AT] = PCI_CAPABILITY_ID_MSIX;
        PutWord(MSIX_AT + MSIX_CONTROL, RTL_NUMBER_OF(Table) - 1);
        PutLong(MSIX_AT + MSIX_TABLE, 0x2000 | 2);
    }
    LbpFindMessages(&Device);
}

static PIO_RESOURCE_REQUIREMENTS_LIST
Offer(BOOLEAN Line)
{
    SIZE_T Size = sizeof(IO_RESOURCE_REQUIREMENTS_LIST) + sizeof(IO_RESOURCE_DESCRIPTOR);
    PIO_RESOURCE_REQUIREMENTS_LIST List = ExAllocatePoolWithTag(PagedPool, Size, BUS_TAG);

    memset(List, 0, Size);
    List->ListSize = (ULONG)Size;
    List->AlternativeLists = 1;
    List->SlotNumber = 77;
    List->List->Count = 1 + Line;
    List->List->Descriptors[0].Type = CmResourceTypeMemory;
    List->List->Descriptors[1].Type = CmResourceTypeInterrupt;
    List->List->Descriptors[1].u.Interrupt.MinimumVector = 54;
    List->List->Descriptors[1].u.Interrupt.MaximumVector = 54;
    HOST_CHECK(LbpOfferMessages(&Device, &List) == STATUS_SUCCESS);
    HOST_CHECK(List->SlotNumber == 77);
    return List;
}

static BOOLEAN
IsMessage(const IO_RESOURCE_DESCRIPTOR *Request, ULONG Count, UCHAR Option)
{
    return Request->Type == CmResourceTypeInterrupt && Request->Option == Option &&
           Request->Flags == (CM_RESOURCE_INTERRUPT_LATCHED | CM_RESOURCE_INTERRUPT_MESSAGE) &&
           Request->ShareDisposition == CmResourceShareDeviceExclusive &&
           Request->u.Interrupt.MaximumVector == CM_RESOURCE_INTERRUPT_MESSAGE_TOKEN &&
           Request->u.Interrupt.MinimumVector == CM_RESOURCE_INTERRUPT_MESSAGE_TOKEN - (Count - 1);
}

static VOID
TestRequirements(VOID)
{
    PIO_RESOURCE_REQUIREMENTS_LIST List;
    PIO_RESOURCE_LIST Next;

    Setup(TRUE, FALSE);
    List = Offer(TRUE);
    HOST_CHECK(List->AlternativeLists == 1 && List->List->Count == 3);
    HOST_CHECK(IsMessage(&List->List->Descriptors[1], 4, 0));
    HOST_CHECK(List->List->Descriptors[2].Option == IO_RESOURCE_ALTERNATIVE);
    HOST_CHECK(List->List->Descriptors[2].u.Interrupt.MinimumVector == 54);
    ExFreePoolWithTag(List, BUS_TAG);
    PolicyLimit = 3;
    List = Offer(FALSE);
    HOST_CHECK(List->List->Count == 2 && IsMessage(&List->List->Descriptors[1], 2, 0));
    ExFreePoolWithTag(List, BUS_TAG);

    Setup(TRUE, TRUE);
    List = Offer(TRUE);
    HOST_CHECK(List->AlternativeLists == 3 && List->List->Count == 9);
    for (ULONG I = 1; I < 9; I++)
        HOST_CHECK(IsMessage(&List->List->Descriptors[I], 1, 0));
    Next = (PVOID)&List->List->Descriptors[9];
    HOST_CHECK(Next->Count == 2 && Next->Descriptors[0].Type == CmResourceTypeMemory);
    HOST_CHECK(IsMessage(&Next->Descriptors[1], 4, 0));
    Next = (PVOID)&Next->Descriptors[2];
    HOST_CHECK(Next->Count == 2 && Next->Descriptors[1].u.Interrupt.MinimumVector == 54);
    HOST_CHECK((PUCHAR)&Next->Descriptors[2] == (PUCHAR)List + List->ListSize);
    ExFreePoolWithTag(List, BUS_TAG);
    PolicyLimit = 1;
    List = Offer(TRUE);
    HOST_CHECK(List->AlternativeLists == 1 && List->List->Count == 4);
    HOST_CHECK(IsMessage(&List->List->Descriptors[1], 1, 0));
    HOST_CHECK(IsMessage(&List->List->Descriptors[2], 1, IO_RESOURCE_ALTERNATIVE));
    ExFreePoolWithTag(List, BUS_TAG);
}

static VOID
TestInstalledPolicy(VOID)
{
    PIO_RESOURCE_REQUIREMENTS_LIST List, Before;
    PIO_RESOURCE_DESCRIPTOR Request;
    PIO_RESOURCE_LIST Next;
    ULONG_PTR Information = 0;

    Setup(TRUE, TRUE);
    HOST_CHECK(LbpFilterMessages(&Device, &Information) == STATUS_NOT_SUPPORTED && !Information);
    PolicySet = FALSE;
    Before = List = Offer(TRUE);
    HOST_CHECK(!Device.Messages.Offered && List->AlternativeLists == 1);
    Request = &List->List->Descriptors[1];
    Request->Flags = CM_RESOURCE_INTERRUPT_POLICY_INCLUDED;
    Request->u.Interrupt.AffinityPolicy = IrqPolicySpecifiedProcessors;
    Request->u.Interrupt.TargetedProcessors = 4;
    Information = (ULONG_PTR)List;
    HOST_CHECK(LbpFilterMessages(&Device, &Information) == STATUS_NOT_SUPPORTED && (PVOID)Information == Before);
    PolicySet = TRUE;
    PolicyLimit = 3;
    List->List->Count = 1;
    HOST_CHECK(LbpFilterMessages(&Device, &Information) == STATUS_NOT_SUPPORTED);
    List->List->Count = 2;
    Device.Started = TRUE;
    HOST_CHECK(LbpFilterMessages(&Device, &Information) == STATUS_NOT_SUPPORTED);
    Device.Started = FALSE;
    List->ListSize--;
    HOST_CHECK(LbpFilterMessages(&Device, &Information) == STATUS_NOT_SUPPORTED);
    List->ListSize++;
    Request->Flags |= CM_RESOURCE_INTERRUPT_MESSAGE;
    HOST_CHECK(LbpFilterMessages(&Device, &Information) == STATUS_NOT_SUPPORTED);
    Request->Flags &= ~CM_RESOURCE_INTERRUPT_MESSAGE;
    HostPoolFailAfter = 0;
    HOST_CHECK(LbpFilterMessages(&Device, &Information) == STATUS_INSUFFICIENT_RESOURCES);
    HOST_CHECK((PVOID)Information == Before && !Device.Messages.Offered);
    HOST_CHECK(LbpFilterMessages(&Device, &Information) == STATUS_SUCCESS);
    List = (PVOID)Information;
    HOST_CHECK(LbpFilterMessages(&Device, &Information) == STATUS_NOT_SUPPORTED && (PVOID)Information == List);
    HOST_CHECK(Device.Messages.Offered && List->AlternativeLists == 3 && List->List->Count == 4);
    Next = List->List;
    for (ULONG I = 0; I < List->AlternativeLists; ++I)
    {
        HOST_CHECK(Next->Descriptors->Type == CmResourceTypeMemory);
        for (ULONG J = 1; J < Next->Count; ++J)
        {
            Request = &Next->Descriptors[J];
            HOST_CHECK(Request->Type == CmResourceTypeInterrupt);
            HOST_CHECK(!!(Request->Flags & CM_RESOURCE_INTERRUPT_MESSAGE) == (I < 2));
            HOST_CHECK(Request->Flags & CM_RESOURCE_INTERRUPT_POLICY_INCLUDED);
            HOST_CHECK(Request->u.Interrupt.AffinityPolicy == IrqPolicySpecifiedProcessors);
            HOST_CHECK(Request->u.Interrupt.TargetedProcessors == 4);
        }
        Next = (PVOID)&Next->Descriptors[Next->Count];
    }
    HOST_CHECK(Request->u.Interrupt.MinimumVector == 54);
    ExFreePoolWithTag(List, BUS_TAG);
}

static VOID
TestPolicy(VOID)
{
    PIO_RESOURCE_REQUIREMENTS_LIST List;

    Setup(TRUE, TRUE);
    Policy = 0;
    List = Offer(TRUE);
    HOST_CHECK(List->AlternativeLists == 1 && List->List->Count == 2);
    HOST_CHECK(!LbpMessagesChanged(&Device));
    ExFreePoolWithTag(List, BUS_TAG);
    Policy = 1;
    HOST_CHECK(LbpMessagesChanged(&Device));
    ExFreePoolWithTag(Offer(TRUE), BUS_TAG);
    HOST_CHECK(!LbpMessagesChanged(&Device));

    Setup(TRUE, TRUE);
    PolicySet = FALSE;
    HOST_CHECK(!LbpMessagesChanged(&Device));
    Device.PciConfig.BaseClass = PCI_CLASS_SERIAL_BUS_CTLR;
    Device.PciConfig.SubClass = PCI_SUBCLASS_SB_USB;
    Device.PciConfig.ProgIf = 0x30;
    HOST_CHECK(LbpMessagesChanged(&Device));
    Debugger = TRUE;
    HOST_CHECK(!LbpMessagesChanged(&Device));

    /* A value that is no REG_DWORD says nothing, so the class decides */
    for (ULONG I = 0; I < 4; I++)
    {
        static const struct { ULONG Type, Size; } Stored[] =
            {{REG_SZ, sizeof(L"1")}, {REG_BINARY, sizeof(ULONG)}, {REG_DWORD, sizeof(USHORT)}, {REG_QWORD, sizeof(ULONGLONG)}};

        Setup(TRUE, TRUE);
        PolicyType = Stored[I].Type;
        PolicySize = Stored[I].Size;
        HOST_CHECK(!LbpMessagesChanged(&Device));
        Device.PciConfig.BaseClass = PCI_CLASS_DISPLAY_CTLR;
        Policy = 0;
        PolicyLimit = 1;
        HOST_CHECK(LbpMessagesChanged(&Device));
        HOST_CHECK(LbpMessageLimit(&Device) == MAXULONG);
        PolicyType = REG_DWORD;
        PolicySize = sizeof(ULONG);
    }

    Setup(FALSE, FALSE);
    HOST_CHECK(!LbpMessagesChanged(&Device));
}

static PCM_RESOURCE_LIST
Assign(ULONG Descriptors, ULONG Block, BOOLEAN Translated)
{
    PCM_RESOURCE_LIST List = calloc(1, sizeof(*List) + Descriptors * sizeof(CM_PARTIAL_RESOURCE_DESCRIPTOR));
    PCM_PARTIAL_RESOURCE_DESCRIPTOR Entry = &List->List->PartialResourceList.PartialDescriptors[1];

    List->Count = 1;
    List->List->PartialResourceList.Count = Descriptors + 1;
    Entry[-1].Type = CmResourceTypeMemory;
    for (ULONG I = 0; I < Descriptors; I++)
    {
        Entry[I].Type = CmResourceTypeInterrupt;
        Entry[I].Flags = CM_RESOURCE_INTERRUPT_LATCHED | CM_RESOURCE_INTERRUPT_MESSAGE;
        if (Translated)
        {
            Entry[I].u.MessageInterrupt.Translated.Vector = FIRST_VECTOR + I;
            Entry[I].u.MessageInterrupt.Translated.Affinity = 1 + I;
        }
        else
            Entry[I].u.MessageInterrupt.Raw.MessageCount = (USHORT)Block;
    }
    return List;
}

static NTSTATUS
Start(ULONG Descriptors, ULONG Block)
{
    PCM_RESOURCE_LIST Raw = Assign(Descriptors, Block, FALSE), Translated = Assign(Descriptors, Block, TRUE);
    NTSTATUS Status = LbpStartMessages(&Device, Raw, Translated);

    free(Raw);
    free(Translated);
    return Status;
}

static VOID
TestRequester(VOID)
{
    Setup(FALSE, TRUE);
    Routed = Released = 0;
    HOST_CHECK(Start(3, 1) == STATUS_SUCCESS);
    HOST_CHECK(Routed == 3 && RoutedIndex[0] == 0 && RoutedIndex[1] == 1 && RoutedIndex[2] == 2 && Released == 0);
    LbpStopMessages(&Device);
    HOST_CHECK(Released == 1);
    LbpStopMessages(&Device);
    HOST_CHECK(Released == 1);

    Setup(TRUE, FALSE);
    Routed = Released = 0;
    HOST_CHECK(Start(1, 4) == STATUS_SUCCESS);
    HOST_CHECK(Routed == 1 && RoutedIndex[0] == 0);
    LbpStopMessages(&Device);
    HOST_CHECK(Released == 1);
}

static VOID
TestMsi(VOID)
{
    Setup(TRUE, FALSE);
    HOST_CHECK(Start(1, 4) == STATUS_SUCCESS);
    HOST_CHECK(Long(MSI_AT + MSI_ADDRESS) == 0xFEE01000 && Word(MSI_AT + MSI_DATA_WIDE) == FIRST_VECTOR);
    HOST_CHECK(Word(MSI_AT + MSI_CONTROL) == (MSI_WIDE | (2 << 1) | (2 << 4) | MSI_ENABLE));
    memset(&Space[MSI_AT + MSI_ADDRESS], 0, 10);
    PutWord(MSI_AT + MSI_CONTROL, MSI_WIDE | (2 << 1));
    HOST_CHECK(LbpRestoreMessages(&Device) == STATUS_SUCCESS);
    HOST_CHECK(Long(MSI_AT + MSI_ADDRESS) == 0xFEE01000 && (Word(MSI_AT + MSI_CONTROL) & MSI_ENABLE));
    LbpStopMessages(&Device);
    HOST_CHECK(!(Word(MSI_AT + MSI_CONTROL) & MSI_ENABLE) && !Device.Messages.Active);

    HOST_CHECK(Start(1, 3) == STATUS_DEVICE_CONFIGURATION_ERROR);
    HOST_CHECK(!(Word(MSI_AT + MSI_CONTROL) & MSI_ENABLE) && !Device.Messages.Active && !Device.Messages.Routes);
    HOST_CHECK(Start(1, 8) == STATUS_DEVICE_CONFIGURATION_ERROR);
    RouteFails = TRUE;
    HOST_CHECK(Start(1, 1) == STATUS_UNSUCCESSFUL);
    HOST_CHECK(!(Word(MSI_AT + MSI_CONTROL) & MSI_ENABLE) && !Device.Messages.Routes);

    PutWord(MSI_AT + MSI_CONTROL, MSI_WIDE | MSI_ENABLE);
    HOST_CHECK(LbpStartMessages(&Device, NULL, NULL) == STATUS_SUCCESS);
    HOST_CHECK(!(Word(MSI_AT + MSI_CONTROL) & MSI_ENABLE));
}

static VOID
TestAssignedAlternative(VOID)
{
    PIO_RESOURCE_REQUIREMENTS_LIST Offered;
    PIO_RESOURCE_LIST Msi;
    PIO_RESOURCE_DESCRIPTOR Request;
    PCM_RESOURCE_LIST Raw, Translated;
    ULONG Block;

    Setup(TRUE, TRUE);
    Offered = Offer(TRUE);
    HOST_CHECK(Offered->AlternativeLists == 3);
    Msi = (PVOID)&Offered->List->Descriptors[Offered->List->Count];
    Request = &Msi->Descriptors[1];
    HOST_CHECK(IsMessage(Request, 4, 0));
    Block = Request->u.Interrupt.MaximumVector - Request->u.Interrupt.MinimumVector + 1;
    ExFreePoolWithTag(Offered, BUS_TAG);

    HOST_CHECK(Start(2, 1) == STATUS_SUCCESS && Mapped == 1);
    HOST_CHECK(Start(1, Block) == STATUS_SUCCESS);
    HOST_CHECK(Device.Messages.Active == Block && !Device.Messages.Extended);
    HOST_CHECK(!Mapped && !Device.Messages.Table && !(Word(MSIX_AT + MSIX_CONTROL) & MSIX_ENABLE));
    HOST_CHECK((Word(MSI_AT + MSI_CONTROL) & (MSI_GRANTED | MSI_ENABLE)) == ((2 << 4) | MSI_ENABLE));
    HOST_CHECK(Long(MSI_AT + MSI_ADDRESS) == 0xFEE01000 && Word(MSI_AT + MSI_DATA_WIDE) == FIRST_VECTOR);
    PutWord(MSI_AT + MSI_CONTROL, MSI_WIDE | (2 << 1));
    HOST_CHECK(LbpRestoreMessages(&Device) == STATUS_SUCCESS);
    HOST_CHECK(Word(MSI_AT + MSI_CONTROL) & MSI_ENABLE);

    Raw = Assign(1, 1, FALSE);
    Translated = Assign(1, 1, TRUE);
    Raw->List->PartialResourceList.PartialDescriptors[1].Flags = CM_RESOURCE_INTERRUPT_LEVEL_SENSITIVE;
    Translated->List->PartialResourceList.PartialDescriptors[1].Flags = CM_RESOURCE_INTERRUPT_LEVEL_SENSITIVE;
    HOST_CHECK(LbpStartMessages(&Device, Raw, Translated) == STATUS_SUCCESS);
    HOST_CHECK(!(Word(MSI_AT + MSI_CONTROL) & MSI_ENABLE) && !(Word(MSIX_AT + MSIX_CONTROL) & MSIX_ENABLE));
    HOST_CHECK(!Mapped && !Device.Messages.Active && !Device.Messages.Routes);
    free(Raw);
    free(Translated);

    HOST_CHECK(Start(1, 1) == STATUS_SUCCESS && Device.Messages.Extended && Mapped == 1);
    HOST_CHECK(Start(2, Block) == STATUS_DEVICE_CONFIGURATION_ERROR);
    HOST_CHECK(!Mapped && !Device.Messages.Routes && !Device.Messages.Active);
    HOST_CHECK(Start(1, 3) == STATUS_DEVICE_CONFIGURATION_ERROR);
    HOST_CHECK(Start(1, Block * 2) == STATUS_DEVICE_CONFIGURATION_ERROR);
    Setup(FALSE, TRUE);
    HOST_CHECK(Start(1, Block) == STATUS_DEVICE_CONFIGURATION_ERROR);
    HOST_CHECK(!Mapped && !Device.Messages.Routes && !Device.Messages.Active);
}

static VOID TestReference(PVOID Context) { ++References; }

static VOID
TestMsix(VOID)
{
    PCI_MSIX_TABLE_CONFIG_INTERFACE Interface = {0};
    IO_STACK_LOCATION Stack = {0};
    ULONG Number, Count;
    BOOLEAN Masked;

    Setup(TRUE, TRUE);
    HOST_CHECK(Start(3, 1) == STATUS_SUCCESS);
    HOST_CHECK(Word(MSIX_AT + MSIX_CONTROL) == (MSIX_ENABLE | (RTL_NUMBER_OF(Table) - 1)));
    HOST_CHECK(!(Word(MSI_AT + MSI_CONTROL) & MSI_ENABLE));
    for (ULONG I = 0; I < RTL_NUMBER_OF(Table); I++)
        HOST_CHECK(Table[I].Data == FIRST_VECTOR + (I < 3 ? I : 0) && Table[I].AddressLow && !Table[I].Control);

    Stack.Parameters.QueryInterface.Interface = (PINTERFACE)&Interface;
    Stack.Parameters.QueryInterface.Size = sizeof(Interface);
    Stack.Parameters.QueryInterface.Version = PCI_MSIX_TABLE_CONFIG_INTERFACE_VERSION;
    HOST_CHECK(LbpQueryMessageTable(&Device, &Stack, TestReference, TestReference) == STATUS_SUCCESS && References == 1);
    HOST_CHECK(Interface.GetTableSize(Interface.Context, &Count) == STATUS_SUCCESS && Count == RTL_NUMBER_OF(Table));
    HOST_CHECK(Interface.SetTableEntry(Interface.Context, 5, 2) == STATUS_SUCCESS && Table[5].Data == FIRST_VECTOR + 2);
    HOST_CHECK(Interface.MaskTableEntry(Interface.Context, 5) == STATUS_SUCCESS);
    HOST_CHECK(Interface.GetTableEntry(Interface.Context, 5, &Number, &Masked) == STATUS_SUCCESS && Number == 2 && Masked);
    HOST_CHECK(Interface.SetTableEntry(Interface.Context, 5, 3) == STATUS_INVALID_PARAMETER);
    HOST_CHECK(Interface.MaskTableEntry(Interface.Context, 8) == STATUS_INVALID_PARAMETER);

    LbpSaveMessages(&Device);
    memset(Table, 0, sizeof(Table));
    PutWord(MSIX_AT + MSIX_CONTROL, RTL_NUMBER_OF(Table) - 1);
    HOST_CHECK(LbpRestoreMessages(&Device) == STATUS_SUCCESS);
    HOST_CHECK(Word(MSIX_AT + MSIX_CONTROL) & MSIX_ENABLE);
    HOST_CHECK(Table[5].Data == FIRST_VECTOR + 2 && Table[5].Control == 1 && Table[1].Data == FIRST_VECTOR + 1);

    HOST_CHECK(Start(9, 1) == STATUS_DEVICE_CONFIGURATION_ERROR);
    HOST_CHECK(!(Word(MSIX_AT + MSIX_CONTROL) & MSIX_ENABLE) && Mapped == 0);
    HOST_CHECK(LbpQueryMessageTable(&Device, &Stack, TestReference, TestReference) == STATUS_NOT_SUPPORTED);
}

int
main(void)
{
    TestRequirements();
    TestPolicy();
    TestInstalledPolicy();
    TestRequester();
    TestMsi();
    TestMsix();
    TestAssignedAlternative();
    LbpFreeMessages(&Device);
    HOST_CHECK(Mapped == 0);
    return HOST_CHECK_DONE();
}
