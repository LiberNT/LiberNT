/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Test miniport that records what NdisMRegisterScatterGatherDma reports and the lists NDIS builds
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arifing193@gmail.com>
 */

#define NDIS_MINIPORT_DRIVER 1
#define NDIS60_MINIPORT 1
#include <ntddk.h>
#include <ndis.h>
#include "NdisSgDma.h"
#include "NdisIfStatistics.h"

NDIS_STATUS IfStatsStart(NDIS_HANDLE Driver, NDIS_HANDLE Adapter, PNDIS_MINIPORT_ADAPTER_GENERAL_ATTRIBUTES General);
VOID IfStatsStop(VOID);
NDIS_STATUS IfStatsRequest(PNDIS_OID_REQUEST Request);
static ULONG StatsContext;

static NDIS_HANDLE NdisSgDriverHandle;
static NDIS_HANDLE NdisSgAdapterHandle;
static ULONG NdisSgAdapterContext;
static UNICODE_STRING NdisSgParameters;
static KEVENT NdisSgListEvent;
static PSCATTER_GATHER_LIST NdisSgList;
static PUCHAR NdisSgListBuffer;
static ULONG NdisSgListLength;
static ULONG NdisSgListReachable;
static ULONG NdisSgListMatches;
static NDIS_HANDLE NdisSgHangWorkItem;
static LONG NdisSgHangRecorded;
static LONG NdisSgHangWritten;
static ULONG NdisSgHangIrql;
static volatile LONG NdisSgDpcMessages;

typedef ULONG (NTAPI *PNDIS_SG_QUEUE_DPC)(NDIS_HANDLE, ULONG, ULONG, PVOID);
static LONG NdisSgHeldAdapters;
static KEVENT NdisSgAsyncEvent;
static ULONG NdisSgAsyncContext;

static
VOID
NdisSgWrite(
    _In_ PCWSTR Name,
    _In_ ULONG Value)
{
    OBJECT_ATTRIBUTES Attributes;
    UNICODE_STRING ValueName;
    HANDLE Key;

    InitializeObjectAttributes(&Attributes, &NdisSgParameters, OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE, NULL, NULL);
    if (!NT_SUCCESS(ZwCreateKey(&Key, KEY_SET_VALUE, &Attributes, 0, NULL, REG_OPTION_NON_VOLATILE, NULL)))
        return;
    RtlInitUnicodeString(&ValueName, Name);
    ZwSetValueKey(Key, &ValueName, 0, REG_DWORD, &Value, sizeof(Value));
    ZwClose(Key);
}

static
ULONG
NdisSgRead(
    _In_ PCWSTR Name)
{
    UCHAR Buffer[sizeof(KEY_VALUE_PARTIAL_INFORMATION) + sizeof(ULONG)];
    PKEY_VALUE_PARTIAL_INFORMATION Info = (PKEY_VALUE_PARTIAL_INFORMATION)Buffer;
    OBJECT_ATTRIBUTES Attributes;
    UNICODE_STRING ValueName;
    ULONG Length, Value = 0;
    HANDLE Key;

    InitializeObjectAttributes(&Attributes, &NdisSgParameters, OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE, NULL, NULL);
    if (!NT_SUCCESS(ZwOpenKey(&Key, KEY_QUERY_VALUE, &Attributes)))
        return 0;
    RtlInitUnicodeString(&ValueName, Name);
    if (NT_SUCCESS(ZwQueryValueKey(Key, &ValueName, KeyValuePartialInformation, Info, sizeof(Buffer), &Length)) &&
        Info->Type == REG_DWORD && Info->DataLength == sizeof(ULONG))
    {
        Value = *(PULONG)Info->Data;
    }
    ZwClose(Key);
    return Value;
}

static
VOID
NTAPI
NdisSgHangWrite(
    _In_opt_ PVOID WorkItemContext,
    _In_ NDIS_HANDLE NdisIoWorkItemHandle)
{
    UNREFERENCED_PARAMETER(WorkItemContext);
    UNREFERENCED_PARAMETER(NdisIoWorkItemHandle);
    NdisSgWrite(L"HangIrql", NdisSgHangIrql);
    InterlockedExchange(&NdisSgHangWritten, 1);
}

static
BOOLEAN
NTAPI
NdisSgCheckForHang(
    _In_ NDIS_HANDLE MiniportAdapterContext)
{
    UNREFERENCED_PARAMETER(MiniportAdapterContext);
    if (InterlockedExchange(&NdisSgHangRecorded, 1) == 0)
    {
        NdisSgHangIrql = KeGetCurrentIrql();
        NdisQueueIoWorkItem(NdisSgHangWorkItem, NdisSgHangWrite, NULL);
    }
    return FALSE;
}

static
NDIS_STATUS
NdisSgSetGeneralAttributes(
    _In_ NDIS_HANDLE MiniportAdapterHandle,
    _In_ BOOLEAN Statistics)
{
    static const UCHAR Address[6] = IF_STATS_MAC;
    NDIS_MINIPORT_ADAPTER_GENERAL_ATTRIBUTES General;

    RtlZeroMemory(&General, sizeof(General));
    General.Header.Type = NDIS_OBJECT_TYPE_MINIPORT_ADAPTER_GENERAL_ATTRIBUTES;
    General.Header.Revision = NDIS_MINIPORT_ADAPTER_GENERAL_ATTRIBUTES_REVISION_1;
    General.Header.Size = NDIS_SIZEOF_MINIPORT_ADAPTER_GENERAL_ATTRIBUTES_REVISION_1;
    General.MediaType = NdisMedium802_3;
    General.PhysicalMediumType = NdisPhysicalMediumUnspecified;
    General.MtuSize = 1500;
    General.MaxXmitLinkSpeed = General.XmitLinkSpeed = 1000000000ULL;
    General.MaxRcvLinkSpeed = General.RcvLinkSpeed = 1000000000ULL;
    General.MediaConnectState = MediaConnectStateDisconnected;
    General.MediaDuplexState = MediaDuplexStateFull;
    General.LookaheadSize = 1500;
    General.SupportedPacketFilters = NDIS_PACKET_TYPE_DIRECTED;
    General.MaxMulticastListSize = 0;
    General.MacAddressLength = sizeof(Address);
    RtlCopyMemory(General.PermanentMacAddress, Address, sizeof(Address));
    RtlCopyMemory(General.CurrentMacAddress, Address, sizeof(Address));
    General.AccessType = NET_IF_ACCESS_BROADCAST;
    General.DirectionType = NET_IF_DIRECTION_SENDRECEIVE;
    General.ConnectionType = NET_IF_CONNECTION_DEDICATED;
    General.IfType = IF_TYPE_ETHERNET_CSMACD;
    General.IfConnectorPresent = TRUE;
    if (Statistics)
        return IfStatsStart(NdisSgDriverHandle, MiniportAdapterHandle, &General);
    return NdisMSetMiniportAttributes(MiniportAdapterHandle, (PNDIS_MINIPORT_ADAPTER_ATTRIBUTES)&General);
}

static
NDIS_STATUS
NdisSgStartForHangCheck(
    _In_ NDIS_HANDLE MiniportAdapterHandle)
{
    NdisSgHangRecorded = 0;
    NdisSgHangWritten = 0;
    NdisSgHangWorkItem = NdisAllocateIoWorkItem(MiniportAdapterHandle);
    if (!NdisSgHangWorkItem)
        return NDIS_STATUS_RESOURCES;
    return NdisSgSetGeneralAttributes(MiniportAdapterHandle, FALSE);
}

static
BOOLEAN
NTAPI
NdisSgMessageIsr(
    _In_ NDIS_HANDLE MiniportInterruptContext,
    _In_ ULONG MessageId,
    _Out_ PBOOLEAN QueueDefaultInterruptDpc,
    _Out_ PULONG TargetProcessors)
{
    UNREFERENCED_PARAMETER(MiniportInterruptContext);
    UNREFERENCED_PARAMETER(MessageId);
    *QueueDefaultInterruptDpc = FALSE;
    *TargetProcessors = 0;
    return FALSE;
}

static
VOID
NTAPI
NdisSgMessageDpc(
    _In_ NDIS_HANDLE MiniportInterruptContext,
    _In_ ULONG MessageId,
    _In_ PVOID MiniportDpcContext,
    _In_ PVOID ReceiveThrottleParameters,
    _In_ PVOID NdisReserved2)
{
    UNREFERENCED_PARAMETER(MiniportInterruptContext);
    UNREFERENCED_PARAMETER(MiniportDpcContext);
    UNREFERENCED_PARAMETER(ReceiveThrottleParameters);
    UNREFERENCED_PARAMETER(NdisReserved2);
    if (MessageId < 32)
        InterlockedOr(&NdisSgDpcMessages, 1L << MessageId);
}

static
BOOLEAN
NTAPI
NdisSgLineIsr(
    _In_ NDIS_HANDLE MiniportInterruptContext,
    _Out_ PBOOLEAN QueueDefaultInterruptDpc,
    _Out_ PULONG TargetProcessors)
{
    UNREFERENCED_PARAMETER(MiniportInterruptContext);
    *QueueDefaultInterruptDpc = FALSE;
    *TargetProcessors = 0;
    return FALSE;
}

static
VOID
NTAPI
NdisSgLineDpc(
    _In_ NDIS_HANDLE MiniportInterruptContext,
    _In_ PVOID MiniportDpcContext,
    _In_ PVOID ReceiveThrottleParameters,
    _In_ PVOID NdisReserved2)
{
    UNREFERENCED_PARAMETER(MiniportInterruptContext);
    UNREFERENCED_PARAMETER(MiniportDpcContext);
    UNREFERENCED_PARAMETER(ReceiveThrottleParameters);
    UNREFERENCED_PARAMETER(NdisReserved2);
}

/* Two messages queue their DPC on one processor before either runs: each message has its own DPC there */
/* Bit 0: every message goes to message 0's processors, bit 1: to its address, bit 2: data counting up from its data */
static
ULONG
NdisSgMessageShared(
    _In_ PIO_INTERRUPT_MESSAGE_INFO Table)
{
    ULONG Shared = 7;
    ULONG Message;

    for (Message = 1; Message < Table->MessageCount; ++Message)
    {
        if (Table->MessageInfo[Message].TargetProcessorSet != Table->MessageInfo[0].TargetProcessorSet)
            Shared &= ~1UL;
        if (Table->MessageInfo[Message].MessageAddress.QuadPart != Table->MessageInfo[0].MessageAddress.QuadPart)
            Shared &= ~2UL;
        if (Table->MessageInfo[Message].MessageData != Table->MessageInfo[0].MessageData + Message)
            Shared &= ~4UL;
    }
    return Shared;
}

static
ULONG
NdisSgReadConfig(
    _In_ NDIS_HANDLE MiniportAdapterHandle,
    _In_ ULONG Offset,
    _In_ ULONG Length)
{
    ULONG Value = 0;

    ASSERT(Length <= sizeof(Value));
    if (NdisMGetBusData(MiniportAdapterHandle, PCI_WHICHSPACE_CONFIG, Offset, &Value, Length) != Length)
        return 0;
    return Value;
}

/* The config space offset of a capability, or 0 */
static
ULONG
NdisSgFindCapability(
    _In_ NDIS_HANDLE MiniportAdapterHandle,
    _In_ UCHAR Id)
{
    ULONG Offset, Steps;

    if (!(NdisSgReadConfig(MiniportAdapterHandle, FIELD_OFFSET(PCI_COMMON_HEADER, Status), 2) & PCI_STATUS_CAPABILITIES_LIST))
        return 0;
    Offset = NdisSgReadConfig(MiniportAdapterHandle, FIELD_OFFSET(PCI_COMMON_HEADER, u.type0.CapabilitiesPtr), 1) & ~3UL;
    for (Steps = 0; Offset >= sizeof(PCI_COMMON_HEADER) && Steps < 48; ++Steps)
    {
        if (NdisSgReadConfig(MiniportAdapterHandle, Offset, 1) == Id)
            return Offset;
        Offset = NdisSgReadConfig(MiniportAdapterHandle, Offset + 1, 1) & ~3UL;
    }
    return 0;
}

/* What the MSI capability holds once the messages are connected: enable, the number of messages enabled (log2), whether
 * its address and data are those of message 0 and which of the connected messages are masked */
static
VOID
NdisSgReadMsi(
    _In_ NDIS_HANDLE MiniportAdapterHandle,
    _In_ PIO_INTERRUPT_MESSAGE_INFO Table,
    _Out_ PULONG Enabled,
    _Out_ PULONG Mme,
    _Out_ PULONG Match,
    _Out_ PULONG Masked)
{
    ULONG Cap = NdisSgFindCapability(MiniportAdapterHandle, PCI_CAPABILITY_ID_MSI);
    ULONG Control, AddressLow, AddressHigh = 0, Data;
    BOOLEAN Is64;

    *Enabled = *Mme = *Match = *Masked = 0;
    if (Cap == 0 || Table == NULL || Table->MessageCount == 0)
        return;
    Control = NdisSgReadConfig(MiniportAdapterHandle, Cap + 2, 2);
    Is64 = (Control & 0x80) != 0;
    *Enabled = Control & 1;
    *Mme = (Control >> 4) & 7;
    AddressLow = NdisSgReadConfig(MiniportAdapterHandle, Cap + 4, 4);
    if (Is64)
        AddressHigh = NdisSgReadConfig(MiniportAdapterHandle, Cap + 8, 4);
    Data = NdisSgReadConfig(MiniportAdapterHandle, Cap + (Is64 ? 0xC : 8), 2);
    *Match = AddressLow == Table->MessageInfo[0].MessageAddress.LowPart &&
             AddressHigh == (ULONG)Table->MessageInfo[0].MessageAddress.HighPart &&
             Data == (Table->MessageInfo[0].MessageData & 0xFFFF);
    if ((Control & 0x100) && Table->MessageCount < 32)
        *Masked = NdisSgReadConfig(MiniportAdapterHandle, Cap + (Is64 ? 0x10 : 0xC), 4) & ((1UL << Table->MessageCount) - 1);
}

/* Maps the MSI-X table of the device through the BAR its BIR names */
static
PULONG
NdisSgMapMsixTable(
    _In_ NDIS_HANDLE MiniportAdapterHandle,
    _In_ ULONG Cap,
    _In_ ULONG Entries)
{
    PCM_RESOURCE_LIST Raw = NULL, Translated = NULL;
    PCM_PARTIAL_RESOURCE_DESCRIPTOR Descriptor;
    ULONG TableInfo, Bir, Bar, Index;
    ULONGLONG BusAddress;
    NDIS_PHYSICAL_ADDRESS Address;
    PVOID Mapping = NULL;

    TableInfo = NdisSgReadConfig(MiniportAdapterHandle, Cap + 4, 4);
    Bir = TableInfo & 7;
    if (Bir > 5)
        return NULL;
    Bar = NdisSgReadConfig(MiniportAdapterHandle, FIELD_OFFSET(PCI_COMMON_HEADER, u.type0.BaseAddresses) + Bir * 4, 4);
    BusAddress = Bar & ~0xFULL;
    if ((Bar & 6) == 4 && Bir < 5)
        BusAddress |= (ULONGLONG)NdisSgReadConfig(MiniportAdapterHandle,
                                                  FIELD_OFFSET(PCI_COMMON_HEADER, u.type0.BaseAddresses) + Bir * 4 + 4, 4) << 32;
    NdisMGetDeviceProperty(MiniportAdapterHandle, NULL, NULL, NULL, &Raw, &Translated);
    if (Raw == NULL || Translated == NULL || Raw->Count == 0 || Translated->Count == 0 ||
        Raw->List[0].PartialResourceList.Count != Translated->List[0].PartialResourceList.Count)
        return NULL;
    for (Index = 0; Index < Raw->List[0].PartialResourceList.Count; ++Index)
    {
        Descriptor = &Raw->List[0].PartialResourceList.PartialDescriptors[Index];
        if (Descriptor->Type != CmResourceTypeMemory || (ULONGLONG)Descriptor->u.Memory.Start.QuadPart != BusAddress)
            continue;
        Address.QuadPart = Translated->List[0].PartialResourceList.PartialDescriptors[Index].u.Memory.Start.QuadPart +
                           (TableInfo & ~7UL);
        if (NdisMMapIoSpace(&Mapping, MiniportAdapterHandle, Address, Entries * 16) != NDIS_STATUS_SUCCESS)
            return NULL;
        return Mapping;
    }
    return NULL;
}

/* Counts the MSI-X entries of the connected messages that are unmasked and hold their message's address and data, and
 * those that are masked */
static
VOID
NdisSgReadMsixEntries(
    _In_ PULONG Mapping,
    _In_ ULONG Count,
    _In_opt_ PIO_INTERRUPT_MESSAGE_INFO Table,
    _Out_ PULONG Matching,
    _Out_ PULONG Masked)
{
    ULONG Message;
    PULONG Entry;

    *Matching = *Masked = 0;
    for (Message = 0; Message < Count; ++Message)
    {
        Entry = Mapping + Message * 4;
        if (READ_REGISTER_ULONG(Entry + 3) & 1)
        {
            ++*Masked;
            continue;
        }
        if (Table != NULL &&
            READ_REGISTER_ULONG(Entry) == Table->MessageInfo[Message].MessageAddress.LowPart &&
            READ_REGISTER_ULONG(Entry + 1) == (ULONG)Table->MessageInfo[Message].MessageAddress.HighPart &&
            READ_REGISTER_ULONG(Entry + 2) == Table->MessageInfo[Message].MessageData)
        {
            ++*Matching;
        }
    }
}

static
NDIS_STATUS
NdisSgConfigMsix(
    _In_ NDIS_HANDLE MiniportAdapterHandle,
    _In_ NDIS_MSIX_TABLE_OPERATION Operation,
    _In_ ULONG TableEntry,
    _In_ ULONG MessageNumber)
{
    NDIS_MSIX_CONFIG_PARAMETERS Parameters;

    RtlZeroMemory(&Parameters, sizeof(Parameters));
    Parameters.Header.Type = NDIS_OBJECT_TYPE_DEFAULT;
    Parameters.Header.Revision = NDIS_MSIX_CONFIG_PARAMETERS_REVISION_1;
    Parameters.Header.Size = NDIS_SIZEOF_MSIX_CONFIG_PARAMETERS_REVISION_1;
    Parameters.ConfigOperation = Operation;
    Parameters.TableEntry = TableEntry;
    Parameters.MessageNumber = MessageNumber;
    return NdisMConfigMSIXTableEntry(MiniportAdapterHandle, &Parameters);
}

/* Masks and unmasks table entry 1, points table entry 0 at message 1 and back, and tries an entry past the table and a
 * message past the connected ones */
static
VOID
NdisSgRecordMsixConfig(
    _In_ NDIS_HANDLE MiniportAdapterHandle,
    _In_ PULONG Mapping,
    _In_ ULONG TableSize,
    _In_ PIO_INTERRUPT_MESSAGE_INFO Table)
{
    PULONG Entry0 = Mapping, Entry1 = Mapping + 4;

    NdisSgWrite(L"CfgMaskStatus", NdisSgConfigMsix(MiniportAdapterHandle, NdisMSIXTableConfigMaskTableEntry, 1, 0));
    NdisSgWrite(L"CfgMasked", READ_REGISTER_ULONG(Entry1 + 3) & 1);
    NdisSgWrite(L"CfgUnmaskStatus", NdisSgConfigMsix(MiniportAdapterHandle, NdisMSIXTableConfigUnmaskTableEntry, 1, 0));
    NdisSgWrite(L"CfgUnmasked", !(READ_REGISTER_ULONG(Entry1 + 3) & 1));
    NdisSgWrite(L"CfgSetStatus", NdisSgConfigMsix(MiniportAdapterHandle, NdisMSIXTableConfigSetTableEntry, 0, 1));
    NdisSgWrite(L"CfgSetMatch", READ_REGISTER_ULONG(Entry0) == Table->MessageInfo[1].MessageAddress.LowPart &&
                                    READ_REGISTER_ULONG(Entry0 + 1) == (ULONG)Table->MessageInfo[1].MessageAddress.HighPart &&
                                    READ_REGISTER_ULONG(Entry0 + 2) == Table->MessageInfo[1].MessageData &&
                                    !(READ_REGISTER_ULONG(Entry0 + 3) & 1));
    NdisSgWrite(L"CfgRestoreStatus", NdisSgConfigMsix(MiniportAdapterHandle, NdisMSIXTableConfigSetTableEntry, 0, 0));
    NdisSgWrite(L"CfgRestoreMatch", READ_REGISTER_ULONG(Entry0) == Table->MessageInfo[0].MessageAddress.LowPart &&
                                        READ_REGISTER_ULONG(Entry0 + 2) == Table->MessageInfo[0].MessageData);
    NdisSgWrite(L"CfgMaskPastTable",
                NdisSgConfigMsix(MiniportAdapterHandle, NdisMSIXTableConfigMaskTableEntry, TableSize, 0));
    NdisSgWrite(L"CfgSetPastMessages",
                NdisSgConfigMsix(MiniportAdapterHandle, NdisMSIXTableConfigSetTableEntry, 0, Table->MessageCount));
    NdisSgWrite(L"CfgBadOperation",
                NdisSgConfigMsix(MiniportAdapterHandle, (NDIS_MSIX_TABLE_OPERATION)NdisMSIXTableConfigMax, 0, 0));
}

/* Records the first raw message interrupt the device was given and how many raw message descriptors it has */
static
VOID
NdisSgRecordRawMessages(
    _In_ NDIS_HANDLE MiniportAdapterHandle)
{
    PCM_PARTIAL_RESOURCE_DESCRIPTOR Descriptor;
    PCM_RESOURCE_LIST Raw = NULL, Translated = NULL;
    ULONG Index, Descriptors = 0;

    NdisMGetDeviceProperty(MiniportAdapterHandle, NULL, NULL, NULL, &Raw, &Translated);
    if (Raw == NULL || Raw->Count == 0)
        return;
    for (Index = 0; Index < Raw->List[0].PartialResourceList.Count; ++Index)
    {
        Descriptor = &Raw->List[0].PartialResourceList.PartialDescriptors[Index];
        if (Descriptor->Type != CmResourceTypeInterrupt || !(Descriptor->Flags & CM_RESOURCE_INTERRUPT_MESSAGE))
            continue;
        if (Descriptors++ == 0)
        {
            NdisSgWrite(L"MessageRawVector", Descriptor->u.MessageInterrupt.Raw.Vector);
            NdisSgWrite(L"MessageRawCount", Descriptor->u.MessageInterrupt.Raw.MessageCount);
        }
    }
    NdisSgWrite(L"MessageRawDescriptors", Descriptors);
}

/* Writes Prefix followed by the two-digit Index */
static
VOID
NdisSgWriteIndexed(
    _In_ PCWSTR Prefix,
    _In_ ULONG Index,
    _In_ ULONG Value)
{
    WCHAR Name[32];
    SIZE_T Length = wcslen(Prefix);

    ASSERT(Length + 3 <= RTL_NUMBER_OF(Name));
    ASSERT(Index < 100);
    RtlCopyMemory(Name, Prefix, Length * sizeof(WCHAR));
    Name[Length] = (WCHAR)(L'0' + Index / 10);
    Name[Length + 1] = (WCHAR)(L'0' + Index % 10);
    Name[Length + 2] = UNICODE_NULL;
    NdisSgWrite(Name, Value);
}

/* Connects the message interrupts, records what this adapter was given and stays started, so the device keeps its
 * messages */
static
NDIS_STATUS
NdisSgHoldMessages(
    _In_ NDIS_HANDLE MiniportAdapterHandle)
{
    NDIS_MINIPORT_INTERRUPT_CHARACTERISTICS Interrupt;
    PCM_PARTIAL_RESOURCE_DESCRIPTOR Descriptor;
    PCM_RESOURCE_LIST Raw = NULL, Translated = NULL;
    NDIS_HANDLE InterruptHandle = NULL;
    NDIS_STATUS Status;
    ULONG Adapter, Index;

    RtlZeroMemory(&Interrupt, sizeof(Interrupt));
    Interrupt.Header.Type = NDIS_OBJECT_TYPE_MINIPORT_INTERRUPT;
    Interrupt.Header.Revision = NDIS_MINIPORT_INTERRUPT_REVISION_1;
    Interrupt.Header.Size = NDIS_SIZEOF_MINIPORT_INTERRUPT_CHARACTERISTICS_REVISION_1;
    Interrupt.InterruptHandler = NdisSgLineIsr;
    Interrupt.InterruptDpcHandler = NdisSgLineDpc;
    Interrupt.MsiSupported = TRUE;
    Interrupt.MessageInterruptHandler = NdisSgMessageIsr;
    Interrupt.MessageInterruptDpcHandler = NdisSgMessageDpc;
    Status = NdisMRegisterInterruptEx(MiniportAdapterHandle, &NdisSgAdapterContext, &Interrupt, &InterruptHandle);
    if (Status != NDIS_STATUS_SUCCESS)
        return Status;
    Adapter = (ULONG)InterlockedIncrement(&NdisSgHeldAdapters) - 1;
    if (Adapter < NDISSG_HOLD_COUNT)
    {
        NdisSgWriteIndexed(L"HoldType", Adapter, Interrupt.InterruptType);
        NdisSgWriteIndexed(L"HoldCount", Adapter, Interrupt.MessageInfoTable ? Interrupt.MessageInfoTable->MessageCount : 0);
        if (Interrupt.InterruptType == NDIS_CONNECT_MESSAGE_BASED && Interrupt.MessageInfoTable)
        {
            ULONG Enabled, Mme, Match, Masked;

            NdisSgReadMsi(MiniportAdapterHandle, Interrupt.MessageInfoTable, &Enabled, &Mme, &Match, &Masked);
            NdisSgWriteIndexed(L"HoldMsi", Adapter, Enabled | (Match << 1) | (Mme << 4));
        }
        NdisMGetDeviceProperty(MiniportAdapterHandle, NULL, NULL, NULL, &Raw, &Translated);
        for (Index = 0; Raw != NULL && Raw->Count != 0 && Index < Raw->List[0].PartialResourceList.Count; ++Index)
        {
            Descriptor = &Raw->List[0].PartialResourceList.PartialDescriptors[Index];
            if (Descriptor->Type == CmResourceTypeInterrupt && (Descriptor->Flags & CM_RESOURCE_INTERRUPT_MESSAGE))
            {
                NdisSgWriteIndexed(L"HoldRawVector", Adapter, Descriptor->u.MessageInterrupt.Raw.Vector);
                break;
            }
        }
    }
    NdisMDeregisterInterruptEx(InterruptHandle);
    return NdisSgSetGeneralAttributes(MiniportAdapterHandle, FALSE);
}

static
NDIS_STATUS
NdisSgQueueMessageDpcs(
    _In_ NDIS_HANDLE MiniportAdapterHandle)
{
    NDIS_MINIPORT_INTERRUPT_CHARACTERISTICS Interrupt;
    NDIS_HANDLE InterruptHandle = NULL;
    NDIS_STATUS Status;
    NDIS_STRING QueueDpcName = RTL_CONSTANT_STRING(L"NdisMQueueDpc");
    PNDIS_SG_QUEUE_DPC QueueDpc = (PNDIS_SG_QUEUE_DPC)NdisGetRoutineAddress(&QueueDpcName);
    KAFFINITY OldAffinity;
    ULONG First;
    ULONG Second;
    KIRQL OldIrql;
    ULONG MsixCap = 0, MsixControl, MsixEntries = 0;
    PULONG MsixTable = NULL;

    RtlZeroMemory(&Interrupt, sizeof(Interrupt));
    Interrupt.Header.Type = NDIS_OBJECT_TYPE_MINIPORT_INTERRUPT;
    Interrupt.Header.Revision = NDIS_MINIPORT_INTERRUPT_REVISION_1;
    Interrupt.Header.Size = NDIS_SIZEOF_MINIPORT_INTERRUPT_CHARACTERISTICS_REVISION_1;
    Interrupt.InterruptHandler = NdisSgLineIsr;
    Interrupt.InterruptDpcHandler = NdisSgLineDpc;
    Interrupt.MsiSupported = TRUE;
    Interrupt.MsiSyncWithAllMessages = FALSE;
    Interrupt.MessageInterruptHandler = NdisSgMessageIsr;
    Interrupt.MessageInterruptDpcHandler = NdisSgMessageDpc;
    Status = NdisMRegisterInterruptEx(MiniportAdapterHandle, &NdisSgAdapterContext, &Interrupt, &InterruptHandle);
    NdisSgWrite(L"MessageRegister", Status);
    if (Status != NDIS_STATUS_SUCCESS)
        return Status;
    NdisSgWrite(L"MessageType", Interrupt.InterruptType);
    NdisSgRecordRawMessages(MiniportAdapterHandle);
    NdisSgWrite(L"MessageCount", Interrupt.MessageInfoTable ? Interrupt.MessageInfoTable->MessageCount : 0);
    if (Interrupt.MessageInfoTable)
        NdisSgWrite(L"MessageShared", NdisSgMessageShared(Interrupt.MessageInfoTable));
    if (Interrupt.InterruptType == NDIS_CONNECT_MESSAGE_BASED && Interrupt.MessageInfoTable)
    {
        ULONG Enabled, Mme, Match, Masked;

        NdisSgReadMsi(MiniportAdapterHandle, Interrupt.MessageInfoTable, &Enabled, &Mme, &Match, &Masked);
        NdisSgWrite(L"HwMsiEnabled", Enabled);
        NdisSgWrite(L"HwMsiMme", Mme);
        NdisSgWrite(L"HwMsiMatch", Match);
        NdisSgWrite(L"HwMsiMasked", Masked);
        MsixCap = NdisSgFindCapability(MiniportAdapterHandle, PCI_CAPABILITY_ID_MSIX);
        if (MsixCap != 0)
        {
            MsixControl = NdisSgReadConfig(MiniportAdapterHandle, MsixCap + 2, 2);
            MsixEntries = min(Interrupt.MessageInfoTable->MessageCount, (MsixControl & 0x7FF) + 1);
            MsixTable = NdisSgMapMsixTable(MiniportAdapterHandle, MsixCap, MsixEntries);
            NdisSgWrite(L"HwMsixEnabled", (MsixControl >> 15) & 1);
            NdisSgWrite(L"HwMsixFunctionMask", (MsixControl >> 14) & 1);
            NdisSgWrite(L"HwMsixMapped", MsixTable != NULL);
            if (MsixTable != NULL)
            {
                NdisSgReadMsixEntries(MsixTable, MsixEntries, Interrupt.MessageInfoTable, &Match, &Masked);
                NdisSgWrite(L"HwMsixMatch", Match);
                NdisSgWrite(L"HwMsixMasked", Masked);
                if (MsixEntries >= 2)
                    NdisSgRecordMsixConfig(MiniportAdapterHandle, MsixTable, (MsixControl & 0x7FF) + 1,
                                           Interrupt.MessageInfoTable);
            }
        }
    }
    NdisSgWrite(L"MessageQueueDpc", QueueDpc != NULL);
    if (Interrupt.InterruptType == NDIS_CONNECT_MESSAGE_BASED && Interrupt.MessageInfoTable &&
        Interrupt.MessageInfoTable->MessageCount >= 2 && QueueDpc != NULL)
    {
        InterlockedExchange(&NdisSgDpcMessages, 0);
        OldAffinity = KeSetSystemAffinityThreadEx(1);
        KeRaiseIrql(DISPATCH_LEVEL, &OldIrql);
        First = QueueDpc(InterruptHandle, 0, 1, NULL);
        Second = QueueDpc(InterruptHandle, 1, 1, NULL);
        KeLowerIrql(OldIrql);
        KeRevertToUserAffinityThreadEx(OldAffinity);
        KeFlushQueuedDpcs();
        NdisSgWrite(L"MessageFirst", First == 1);
        NdisSgWrite(L"MessageSecond", Second == 1);
        NdisSgWrite(L"MessageDpcs", (ULONG)InterlockedCompareExchange(&NdisSgDpcMessages, 0, 0));
    }
    NdisMDeregisterInterruptEx(InterruptHandle);
    if (MsixTable != NULL)
    {
        ULONG Match, Masked;

        NdisSgReadMsixEntries(MsixTable, MsixEntries, NULL, &Match, &Masked);
        NdisSgWrite(L"HwMsixMaskedAfter", Masked);
        NdisSgWrite(L"HwMsixEnabledAfter", (NdisSgReadConfig(MiniportAdapterHandle, MsixCap + 2, 2) >> 15) & 1);
        NdisMUnmapIoSpace(MiniportAdapterHandle, MsixTable, MsixEntries * 16);
    }
    return NDIS_STATUS_SUCCESS;
}

static
VOID
NTAPI
NdisSgProcessList(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PVOID Reserved,
    _In_ PSCATTER_GATHER_LIST List,
    _In_ PVOID Context)
{
    ULONG Offset = 0;
    PUCHAR Bytes;
    ULONG i;

    UNREFERENCED_PARAMETER(DeviceObject);
    UNREFERENCED_PARAMETER(Reserved);
    UNREFERENCED_PARAMETER(Context);

    if (List != NULL && NdisSgListBuffer != NULL)
    {
        NdisSgListReachable = 1;
        NdisSgListMatches = 1;
        for (i = 0; i < List->NumberOfElements; ++i)
        {
            if ((ULONG64)List->Elements[i].Address.QuadPart + List->Elements[i].Length > 0x100000000ULL)
                NdisSgListReachable = 0;
            Bytes = MmGetVirtualForPhysical(List->Elements[i].Address);
            if (Bytes == NULL || Offset + List->Elements[i].Length > NDISSG_HIGH_LENGTH ||
                RtlCompareMemory(Bytes, NdisSgListBuffer + Offset, List->Elements[i].Length) != List->Elements[i].Length)
            {
                NdisSgListMatches = 0;
            }
            Offset += List->Elements[i].Length;
        }
        NdisSgListLength = Offset;
        NdisSgList = List;
    }
    KeSetEvent(&NdisSgListEvent, IO_NO_INCREMENT, FALSE);
}

static
VOID
NdisSgMapHighBuffer(
    _In_ NDIS_HANDLE MiniportAdapterHandle,
    _In_ ULONG Width)
{
    PHYSICAL_ADDRESS Lowest, Highest, Boundary;
    NET_BUFFER_LIST_POOL_PARAMETERS PoolParameters;
    NDIS_SG_DMA_DESCRIPTION Description;
    NDIS_PHYSICAL_ADDRESS SharedAddress;
    LARGE_INTEGER Timeout;
    NDIS_HANDLE DmaHandle = NULL;
    NDIS_HANDLE Pool = NULL;
    PNET_BUFFER_LIST List = NULL;
    PVOID Shared = NULL;
    PUCHAR High;
    PMDL Mdl = NULL;
    NDIS_STATUS Status;
    KIRQL OldIrql;
    ULONG i;

    RtlZeroMemory(&Description, sizeof(Description));
    Description.Header.Type = NDIS_OBJECT_TYPE_SG_DMA_DESCRIPTION;
    Description.Header.Revision = NDIS_SG_DMA_DESCRIPTION_REVISION_1;
    Description.Header.Size = NDIS_SIZEOF_SG_DMA_DESCRIPTION_REVISION_1;
    Description.Flags = NdisSgWidthFlags[Width];
    Description.MaximumPhysicalMapping = 0x10000;
    Description.ProcessSGListHandler = NdisSgProcessList;
    Status = NdisMRegisterScatterGatherDma(MiniportAdapterHandle, &Description, &DmaHandle);
    NdisSgWrite(NdisSgWidthNames[Width][0], Status);
    if (Status != NDIS_STATUS_SUCCESS)
        return;

    SharedAddress.QuadPart = 0;
    NdisMAllocateSharedMemory(MiniportAdapterHandle, PAGE_SIZE, FALSE, &Shared, &SharedAddress);
    NdisSgWrite(NdisSgWidthNames[Width][1], Shared ? (ULONG)((ULONG64)SharedAddress.QuadPart >> 32 != 0) : NDISSG_UNSET);
    if (Shared != NULL)
        NdisMFreeSharedMemory(MiniportAdapterHandle, PAGE_SIZE, FALSE, Shared, SharedAddress);

    Lowest.QuadPart = 0x100000000LL;
    Highest.QuadPart = -1;
    Boundary.QuadPart = 0;
    High = MmAllocateContiguousMemorySpecifyCache(PAGE_SIZE, Lowest, Highest, Boundary, MmCached);
    if (High == NULL)
    {
        NdisSgWrite(L"NoHighMemory", 1);
        NdisMDeregisterScatterGatherDma(DmaHandle);
        return;
    }
    for (i = 0; i < PAGE_SIZE; ++i)
        High[i] = (UCHAR)(i * 7 + 3);

    RtlZeroMemory(&PoolParameters, sizeof(PoolParameters));
    PoolParameters.Header.Type = NDIS_OBJECT_TYPE_DEFAULT;
    PoolParameters.Header.Revision = NET_BUFFER_LIST_POOL_PARAMETERS_REVISION_1;
    PoolParameters.Header.Size = NDIS_SIZEOF_NET_BUFFER_LIST_POOL_PARAMETERS_REVISION_1;
    PoolParameters.ProtocolId = NDIS_PROTOCOL_ID_DEFAULT;
    PoolParameters.fAllocateNetBuffer = TRUE;
    PoolParameters.PoolTag = 'gSdN';
    Mdl = NdisAllocateMdl(MiniportAdapterHandle, High + NDISSG_HIGH_OFFSET, NDISSG_HIGH_LENGTH);
    Pool = NdisAllocateNetBufferListPool(MiniportAdapterHandle, &PoolParameters);
    if (Mdl != NULL && Pool != NULL)
        List = NdisAllocateNetBufferAndNetBufferList(Pool, 0, 0, Mdl, 0, NDISSG_HIGH_LENGTH);

    Status = NDIS_STATUS_RESOURCES;
    if (List != NULL)
    {
        KeClearEvent(&NdisSgListEvent);
        NdisSgList = NULL;
        NdisSgListLength = NdisSgListReachable = NdisSgListMatches = NDISSG_UNSET;
        NdisSgListBuffer = High + NDISSG_HIGH_OFFSET;
        KeRaiseIrql(DISPATCH_LEVEL, &OldIrql);
        Status = NdisMAllocateNetBufferSGList(DmaHandle, NET_BUFFER_LIST_FIRST_NB(List), NULL,
                                              NDIS_SG_LIST_WRITE_TO_DEVICE, NULL, 0);
        KeLowerIrql(OldIrql);
    }
    NdisSgWrite(NdisSgWidthNames[Width][2], Status);
    Timeout.QuadPart = -10LL * 1000 * 1000;
    if (Status == NDIS_STATUS_SUCCESS &&
        KeWaitForSingleObject(&NdisSgListEvent, Executive, KernelMode, FALSE, &Timeout) == STATUS_SUCCESS &&
        NdisSgList != NULL)
    {
        NdisSgWrite(NdisSgWidthNames[Width][3], NdisSgList->NumberOfElements);
        NdisSgWrite(NdisSgWidthNames[Width][4], NdisSgListLength);
        NdisSgWrite(NdisSgWidthNames[Width][5], NdisSgListReachable);
        NdisSgWrite(NdisSgWidthNames[Width][6], NdisSgListMatches);
        NdisSgWrite(NdisSgWidthNames[Width][7],
                    NdisSgList->NumberOfElements != 0 &&
                    NdisSgList->Elements[0].Address.QuadPart == MmGetPhysicalAddress(NdisSgListBuffer).QuadPart);
        KeRaiseIrql(DISPATCH_LEVEL, &OldIrql);
        NdisMFreeNetBufferSGList(DmaHandle, NdisSgList, NET_BUFFER_LIST_FIRST_NB(List));
        KeLowerIrql(OldIrql);
    }
    NdisSgListBuffer = NULL;

    if (List != NULL)
        NdisFreeNetBufferList(List);
    if (Pool != NULL)
        NdisFreeNetBufferListPool(Pool);
    if (Mdl != NULL)
        NdisFreeMdl(Mdl);
    MmFreeContiguousMemorySpecifyCache(High, PAGE_SIZE, MmCached);
    NdisMDeregisterScatterGatherDma(DmaHandle);
}

static
VOID
NTAPI
NdisSgAsyncComplete(
    _In_ NDIS_HANDLE MiniportAdapterContext,
    _In_ PVOID VirtualAddress,
    _In_ PNDIS_PHYSICAL_ADDRESS PhysicalAddress,
    _In_ ULONG Length,
    _In_ PVOID Context)
{
    NdisSgWrite(L"AsyncIrql", KeGetCurrentIrql());
    NdisSgWrite(L"AsyncAdapterContext", MiniportAdapterContext == &NdisSgAdapterContext);
    NdisSgWrite(L"AsyncContext", Context == &NdisSgAsyncContext);
    NdisSgWrite(L"AsyncLength", Length);
    NdisSgWrite(L"AsyncAddress", VirtualAddress != NULL && PhysicalAddress != NULL && PhysicalAddress->QuadPart != 0);
    if (VirtualAddress != NULL && PhysicalAddress != NULL)
        NdisMFreeSharedMemory(NdisSgAdapterHandle, Length, TRUE, VirtualAddress, *PhysicalAddress);
    KeSetEvent(&NdisSgAsyncEvent, IO_NO_INCREMENT, FALSE);
}

/* Broadcom's bcmwl63a.sys passes the DMA handle to the export without the Ex suffix */
static
VOID
NdisSgAllocateAsync(
    _In_ NDIS_HANDLE MiniportAdapterHandle)
{
    NDIS_SG_DMA_DESCRIPTION Description;
    NDIS_HANDLE DmaHandle = NULL;
    LARGE_INTEGER Timeout;
    NDIS_STATUS Status;

    RtlZeroMemory(&Description, sizeof(Description));
    Description.Header.Type = NDIS_OBJECT_TYPE_SG_DMA_DESCRIPTION;
    Description.Header.Revision = NDIS_SG_DMA_DESCRIPTION_REVISION_1;
    Description.Header.Size = NDIS_SIZEOF_SG_DMA_DESCRIPTION_REVISION_1;
    Description.Flags = NDIS_SG_DMA_64_BIT_ADDRESS;
    Description.MaximumPhysicalMapping = 0x10000;
    Description.ProcessSGListHandler = NdisSgProcessList;
    Description.SharedMemAllocateCompleteHandler = NdisSgAsyncComplete;
    if (NdisMRegisterScatterGatherDma(MiniportAdapterHandle, &Description, &DmaHandle) != NDIS_STATUS_SUCCESS)
        return;

    KeInitializeEvent(&NdisSgAsyncEvent, NotificationEvent, FALSE);
    Status = NdisMAllocateSharedMemoryAsync(DmaHandle, NDISSG_ASYNC_LENGTH, TRUE, &NdisSgAsyncContext);
    NdisSgWrite(L"AsyncStatus", Status);
    Timeout.QuadPart = -5LL * 1000 * 1000 * 10;
    if (Status == NDIS_STATUS_PENDING)
    {
        NdisSgWrite(L"AsyncCompleted",
                    KeWaitForSingleObject(&NdisSgAsyncEvent, Executive, KernelMode, FALSE, &Timeout) == STATUS_SUCCESS);
    }
    NdisMDeregisterScatterGatherDma(DmaHandle);
}

static
NDIS_STATUS
NTAPI
NdisSgInitialize(
    _In_ NDIS_HANDLE MiniportAdapterHandle,
    _In_ NDIS_HANDLE MiniportDriverContext,
    _In_ PNDIS_MINIPORT_INIT_PARAMETERS InitParameters)
{
    NDIS_MINIPORT_ADAPTER_REGISTRATION_ATTRIBUTES Registration;
    NDIS_SG_DMA_DESCRIPTION Description;
    NDIS_HANDLE DmaHandle;
    NDIS_STATUS Status;
    BOOLEAN HangCheck;
    ULONG i;

    UNREFERENCED_PARAMETER(MiniportDriverContext);
    UNREFERENCED_PARAMETER(InitParameters);

    NdisSgAdapterHandle = MiniportAdapterHandle;
    HangCheck = NdisSgRead(L"HangCheck") != 0;
    RtlZeroMemory(&Registration, sizeof(Registration));
    Registration.Header.Type = NDIS_OBJECT_TYPE_MINIPORT_ADAPTER_REGISTRATION_ATTRIBUTES;
    Registration.Header.Revision = NDIS_MINIPORT_ADAPTER_REGISTRATION_ATTRIBUTES_REVISION_1;
    Registration.Header.Size = NDIS_SIZEOF_MINIPORT_ADAPTER_REGISTRATION_ATTRIBUTES_REVISION_1;
    Registration.MiniportAdapterContext = NdisSgRead(IF_STATS_MODE) ? &StatsContext : &NdisSgAdapterContext;
    Registration.AttributeFlags = NDIS_MINIPORT_ATTRIBUTES_HARDWARE_DEVICE | NDIS_MINIPORT_ATTRIBUTES_BUS_MASTER;
    Registration.InterfaceType = NdisInterfacePci;
    Registration.CheckForHangTimeInSeconds = HangCheck ? 1 : 0;
    Status = NdisMSetMiniportAttributes(MiniportAdapterHandle, (PNDIS_MINIPORT_ADAPTER_ATTRIBUTES)&Registration);
    NdisSgWrite(L"Registration", Status);
    if (Status != NDIS_STATUS_SUCCESS)
        return Status;
    if (Registration.MiniportAdapterContext == &StatsContext)
        return NdisSgSetGeneralAttributes(MiniportAdapterHandle, TRUE);
    if (HangCheck)
        return NdisSgStartForHangCheck(MiniportAdapterHandle);
    if (NdisSgRead(L"MessageHold"))
        return NdisSgHoldMessages(MiniportAdapterHandle);
    if (NdisSgRead(L"MessageDpc"))
    {
        NdisSgQueueMessageDpcs(MiniportAdapterHandle);
        NdisSgWrite(L"Done", 1);
        return NDIS_STATUS_FAILURE;
    }

    for (i = 0; i < NDISSG_MAPPING_COUNT; ++i)
    {
        RtlZeroMemory(&Description, sizeof(Description));
        Description.Header.Type = NDIS_OBJECT_TYPE_SG_DMA_DESCRIPTION;
        Description.Header.Revision = NDIS_SG_DMA_DESCRIPTION_REVISION_1;
        Description.Header.Size = NDIS_SIZEOF_SG_DMA_DESCRIPTION_REVISION_1;
        Description.Flags = NDIS_SG_DMA_64_BIT_ADDRESS;
        Description.MaximumPhysicalMapping = NdisSgMappings[i];
        Description.ProcessSGListHandler = NdisSgProcessList;
        Description.ScatterGatherListSize = NDISSG_UNSET;
        DmaHandle = NULL;
        Status = NdisMRegisterScatterGatherDma(MiniportAdapterHandle, &Description, &DmaHandle);
        NdisSgWrite(NdisSgStatusNames[i], Status);
        NdisSgWrite(NdisSgSizeNames[i], Description.ScatterGatherListSize);
        NdisSgWrite(NdisSgRequiredNames[i], FIELD_OFFSET(SCATTER_GATHER_LIST, Elements) +
                    (BYTES_TO_PAGES(NdisSgMappings[i]) + 1) * sizeof(SCATTER_GATHER_ELEMENT));
        if (Status == NDIS_STATUS_SUCCESS)
            NdisMDeregisterScatterGatherDma(DmaHandle);
    }
    for (i = 0; i < NDISSG_WIDTH_COUNT; ++i)
        NdisSgMapHighBuffer(MiniportAdapterHandle, i);
    NdisSgAllocateAsync(MiniportAdapterHandle);
    NdisSgWrite(L"Done", 1);
    return NDIS_STATUS_FAILURE;
}

static
VOID
NTAPI
NdisSgHalt(
    _In_ NDIS_HANDLE MiniportAdapterContext,
    _In_ NDIS_HALT_ACTION HaltAction)
{
    UNREFERENCED_PARAMETER(HaltAction);
    if (MiniportAdapterContext == &StatsContext)
        IfStatsStop();
    if (NdisSgHangWorkItem && (!NdisSgHangRecorded || NdisSgHangWritten))
    {
        NdisFreeIoWorkItem(NdisSgHangWorkItem);
        NdisSgHangWorkItem = NULL;
    }
}

static
VOID
NTAPI
NdisSgUnload(
    _In_ PDRIVER_OBJECT DriverObject)
{
    UNREFERENCED_PARAMETER(DriverObject);
    NdisMDeregisterMiniportDriver(NdisSgDriverHandle);
    ExFreePoolWithTag(NdisSgParameters.Buffer, 'gSdN');
}

static
NDIS_STATUS
NTAPI
NdisSgPause(
    _In_ NDIS_HANDLE MiniportAdapterContext,
    _In_ PNDIS_MINIPORT_PAUSE_PARAMETERS PauseParameters)
{
    UNREFERENCED_PARAMETER(MiniportAdapterContext);
    UNREFERENCED_PARAMETER(PauseParameters);
    return NDIS_STATUS_SUCCESS;
}

static
NDIS_STATUS
NTAPI
NdisSgRestart(
    _In_ NDIS_HANDLE MiniportAdapterContext,
    _In_ PNDIS_MINIPORT_RESTART_PARAMETERS RestartParameters)
{
    UNREFERENCED_PARAMETER(MiniportAdapterContext);
    UNREFERENCED_PARAMETER(RestartParameters);
    return NDIS_STATUS_SUCCESS;
}

static
NDIS_STATUS
NTAPI
NdisSgOidRequest(
    _In_ NDIS_HANDLE MiniportAdapterContext,
    _In_ PNDIS_OID_REQUEST OidRequest)
{
    if (MiniportAdapterContext == &StatsContext)
        return IfStatsRequest(OidRequest);
    return NDIS_STATUS_NOT_SUPPORTED;
}

static
VOID
NTAPI
NdisSgCancelOidRequest(
    _In_ NDIS_HANDLE MiniportAdapterContext,
    _In_ PVOID RequestId)
{
    UNREFERENCED_PARAMETER(MiniportAdapterContext);
    UNREFERENCED_PARAMETER(RequestId);
}

static
VOID
NTAPI
NdisSgSend(
    _In_ NDIS_HANDLE MiniportAdapterContext,
    _In_ PNET_BUFFER_LIST NetBufferLists,
    _In_ NDIS_PORT_NUMBER PortNumber,
    _In_ ULONG SendFlags)
{
    PNET_BUFFER_LIST List;

    UNREFERENCED_PARAMETER(MiniportAdapterContext);
    UNREFERENCED_PARAMETER(PortNumber);
    for (List = NetBufferLists; List; List = NET_BUFFER_LIST_NEXT_NBL(List))
        NET_BUFFER_LIST_STATUS(List) = NDIS_STATUS_FAILURE;
    NdisMSendNetBufferListsComplete(NdisSgAdapterHandle, NetBufferLists,
                                    (SendFlags & NDIS_SEND_FLAGS_DISPATCH_LEVEL) ? NDIS_SEND_COMPLETE_FLAGS_DISPATCH_LEVEL : 0);
}

static
VOID
NTAPI
NdisSgReturn(
    _In_ NDIS_HANDLE MiniportAdapterContext,
    _In_ PNET_BUFFER_LIST NetBufferLists,
    _In_ ULONG ReturnFlags)
{
    UNREFERENCED_PARAMETER(MiniportAdapterContext);
    UNREFERENCED_PARAMETER(NetBufferLists);
    UNREFERENCED_PARAMETER(ReturnFlags);
}

static
VOID
NTAPI
NdisSgCancelSend(
    _In_ NDIS_HANDLE MiniportAdapterContext,
    _In_ PVOID CancelId)
{
    UNREFERENCED_PARAMETER(MiniportAdapterContext);
    UNREFERENCED_PARAMETER(CancelId);
}

static
VOID
NTAPI
NdisSgPnpEvent(
    _In_ NDIS_HANDLE MiniportAdapterContext,
    _In_ PNET_DEVICE_PNP_EVENT NetDevicePnPEvent)
{
    UNREFERENCED_PARAMETER(MiniportAdapterContext);
    UNREFERENCED_PARAMETER(NetDevicePnPEvent);
}

static
VOID
NTAPI
NdisSgShutdown(
    _In_ NDIS_HANDLE MiniportAdapterContext,
    _In_ NDIS_SHUTDOWN_ACTION ShutdownAction)
{
    UNREFERENCED_PARAMETER(MiniportAdapterContext);
    UNREFERENCED_PARAMETER(ShutdownAction);
}

static
NDIS_STATUS
NTAPI
NdisSgAddDevice(
    _In_ NDIS_HANDLE MiniportAdapterHandle,
    _In_ NDIS_HANDLE MiniportDriverContext)
{
    NDIS_MINIPORT_ADD_DEVICE_REGISTRATION_ATTRIBUTES Attributes;

    UNREFERENCED_PARAMETER(MiniportDriverContext);

    RtlZeroMemory(&Attributes, sizeof(Attributes));
    Attributes.Header.Type = NDIS_OBJECT_TYPE_MINIPORT_ADD_DEVICE_REGISTRATION_ATTRIBUTES;
    Attributes.Header.Revision = NDIS_MINIPORT_ADD_DEVICE_REGISTRATION_ATTRIBUTES_REVISION_1;
    Attributes.Header.Size = NDIS_SIZEOF_MINIPORT_ADD_DEVICE_REGISTRATION_ATTRIBUTES_REVISION_1;
    Attributes.MiniportAddDeviceContext = MiniportAdapterHandle;
    return NdisMSetMiniportAttributes(MiniportAdapterHandle, (PNDIS_MINIPORT_ADAPTER_ATTRIBUTES)&Attributes);
}

static
VOID
NTAPI
NdisSgRemoveDevice(
    _In_ NDIS_HANDLE MiniportAddDeviceContext)
{
    UNREFERENCED_PARAMETER(MiniportAddDeviceContext);
}

/* Drops every line-based interrupt and every alternative list left without a message interrupt */
static
VOID
NdisSgKeepMessagesOnly(
    _Inout_ PIO_RESOURCE_REQUIREMENTS_LIST List)
{
    PIO_RESOURCE_LIST Source = &List->List[0];
    PIO_RESOURCE_LIST Target = &List->List[0];
    PIO_RESOURCE_LIST Next;
    PIO_RESOURCE_DESCRIPTOR Descriptor;
    ULONG Kept = 0, Dropped = 0, ListIndex, Index, Count, Messages;

    for (ListIndex = 0; ListIndex < List->AlternativeLists; ++ListIndex)
    {
        Next = (PIO_RESOURCE_LIST)(Source->Descriptors + Source->Count);
        Count = 0;
        Messages = 0;
        for (Index = 0; Index < Source->Count; ++Index)
        {
            Descriptor = &Source->Descriptors[Index];
            if (Descriptor->Type == CmResourceTypeInterrupt && !(Descriptor->Flags & CM_RESOURCE_INTERRUPT_MESSAGE))
            {
                ++Dropped;
                continue;
            }
            Source->Descriptors[Count] = *Descriptor;
            if (Descriptor->Type == CmResourceTypeInterrupt && Messages++ == 0)
                Source->Descriptors[Count].Option &= ~IO_RESOURCE_ALTERNATIVE;
            ++Count;
        }
        if (Messages != 0)
        {
            Source->Count = Count;
            RtlMoveMemory(Target, Source, FIELD_OFFSET(IO_RESOURCE_LIST, Descriptors) + Count * sizeof(IO_RESOURCE_DESCRIPTOR));
            Target = (PIO_RESOURCE_LIST)(Target->Descriptors + Count);
            ++Kept;
        }
        Source = Next;
    }
    NdisSgWrite(L"MessageLists", List->AlternativeLists);
    List->AlternativeLists = Kept;
    List->ListSize = (ULONG)((PUCHAR)Target - (PUCHAR)List);
    NdisSgWrite(L"MessageLineDropped", Dropped);
    NdisSgWrite(L"MessageOnlyLists", Kept);
}

/* With MessageBlock set, every message interrupt requirement asks for that many messages */
static
NDIS_STATUS
NTAPI
NdisSgFilterResources(
    _In_ NDIS_HANDLE MiniportAddDeviceContext,
    _In_ PIRP Irp)
{
    PIO_RESOURCE_REQUIREMENTS_LIST List = (PIO_RESOURCE_REQUIREMENTS_LIST)Irp->IoStatus.Information;
    PIO_RESOURCE_DESCRIPTOR Descriptor;
    PIO_RESOURCE_LIST Alternative;
    ULONG Messages = NdisSgRead(L"MessageBlock");
    ULONG Filtered = 0;
    ULONG ListIndex;
    ULONG Index;

    UNREFERENCED_PARAMETER(MiniportAddDeviceContext);

    if (Messages == 0 || List == NULL)
        return NDIS_STATUS_SUCCESS;

    Alternative = &List->List[0];
    for (ListIndex = 0; ListIndex < List->AlternativeLists; ++ListIndex)
    {
        for (Index = 0; Index < Alternative->Count; ++Index)
        {
            Descriptor = &Alternative->Descriptors[Index];
            if (Descriptor->Type == CmResourceTypeInterrupt && (Descriptor->Flags & CM_RESOURCE_INTERRUPT_MESSAGE))
            {
                Descriptor->u.Interrupt.MinimumVector = CM_RESOURCE_INTERRUPT_MESSAGE_TOKEN - Messages + 1;
                Descriptor->u.Interrupt.MaximumVector = CM_RESOURCE_INTERRUPT_MESSAGE_TOKEN;
                ++Filtered;
            }
        }
        Alternative = (PIO_RESOURCE_LIST)(Alternative->Descriptors + Alternative->Count);
    }
    NdisSgWrite(L"MessageFiltered", Filtered);
    if (NdisSgRead(L"MessageOnly"))
        NdisSgKeepMessagesOnly(List);
    return NDIS_STATUS_SUCCESS;
}

static
NDIS_STATUS
NTAPI
NdisSgSetOptions(
    _In_ NDIS_HANDLE NdisDriverHandle,
    _In_ NDIS_HANDLE DriverContext)
{
    NDIS_MINIPORT_PNP_CHARACTERISTICS Pnp;

    UNREFERENCED_PARAMETER(DriverContext);

    RtlZeroMemory(&Pnp, sizeof(Pnp));
    Pnp.Header.Type = NDIS_OBJECT_TYPE_MINIPORT_PNP_CHARACTERISTICS;
    Pnp.Header.Revision = NDIS_MINIPORT_PNP_CHARACTERISTICS_REVISION_1;
    Pnp.Header.Size = NDIS_SIZEOF_MINIPORT_PNP_CHARACTERISTICS_REVISION_1;
    Pnp.MiniportAddDeviceHandler = NdisSgAddDevice;
    Pnp.MiniportRemoveDeviceHandler = NdisSgRemoveDevice;
    Pnp.MiniportFilterResourceRequirementsHandler = NdisSgFilterResources;
    return NdisSetOptionalHandlers(NdisDriverHandle, (PNDIS_DRIVER_OPTIONAL_HANDLERS)&Pnp);
}

NTSTATUS
NTAPI
DriverEntry(
    _In_ PDRIVER_OBJECT DriverObject,
    _In_ PUNICODE_STRING RegistryPath)
{
    NDIS_MINIPORT_DRIVER_CHARACTERISTICS Characteristics;
    static const WCHAR Suffix[] = L"\\Parameters";
    NDIS_STATUS Status;

    KeInitializeEvent(&NdisSgListEvent, NotificationEvent, FALSE);
    NdisSgParameters.MaximumLength = RegistryPath->Length + sizeof(Suffix);
    NdisSgParameters.Buffer = ExAllocatePoolWithTag(NonPagedPool, NdisSgParameters.MaximumLength, 'gSdN');
    if (!NdisSgParameters.Buffer)
        return STATUS_INSUFFICIENT_RESOURCES;
    NdisSgParameters.Length = 0;
    RtlAppendUnicodeStringToString(&NdisSgParameters, RegistryPath);
    RtlAppendUnicodeToString(&NdisSgParameters, Suffix);

    RtlZeroMemory(&Characteristics, sizeof(Characteristics));
    Characteristics.Header.Type = NDIS_OBJECT_TYPE_MINIPORT_DRIVER_CHARACTERISTICS;
    Characteristics.Header.Revision = NDIS_MINIPORT_DRIVER_CHARACTERISTICS_REVISION_1;
    Characteristics.Header.Size = NDIS_SIZEOF_MINIPORT_DRIVER_CHARACTERISTICS_REVISION_1;
    Characteristics.MajorNdisVersion = 6;
    Characteristics.MinorNdisVersion = 0;
    Characteristics.MajorDriverVersion = 1;
    Characteristics.InitializeHandlerEx = NdisSgInitialize;
    Characteristics.HaltHandlerEx = NdisSgHalt;
    Characteristics.UnloadHandler = NdisSgUnload;
    Characteristics.PauseHandler = NdisSgPause;
    Characteristics.RestartHandler = NdisSgRestart;
    Characteristics.OidRequestHandler = NdisSgOidRequest;
    Characteristics.CancelOidRequestHandler = NdisSgCancelOidRequest;
    Characteristics.SendNetBufferListsHandler = NdisSgSend;
    Characteristics.ReturnNetBufferListsHandler = NdisSgReturn;
    Characteristics.CancelSendHandler = NdisSgCancelSend;
    Characteristics.DevicePnPEventNotifyHandler = NdisSgPnpEvent;
    Characteristics.ShutdownHandlerEx = NdisSgShutdown;
    Characteristics.CheckForHangHandlerEx = NdisSgCheckForHang;
    Characteristics.SetOptionsHandler = NdisSgSetOptions;
    Status = NdisMRegisterMiniportDriver(DriverObject, RegistryPath, NULL, &Characteristics, &NdisSgDriverHandle);
    if (Status != NDIS_STATUS_SUCCESS)
        ExFreePoolWithTag(NdisSgParameters.Buffer, 'gSdN');
    return Status;
}
