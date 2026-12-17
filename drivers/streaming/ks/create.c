/*
 * PROJECT:     LiberNT Kernel Streaming
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Creation of pins, clocks, allocators and topology nodes
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ksp.h"
#include <ntintsafe.h>

#define KSP_CREATE_TAG 'rCsK'

static const KSPIN_INTERFACE KspDefaultInterface =
DEFINE_KSPIN_INTERFACE_ITEM(KSINTERFACESETID_Standard, KSINTERFACE_STANDARD_STREAMING);
static const KSPIN_MEDIUM KspDefaultMedium =
DEFINE_KSPIN_MEDIUM_ITEM(KSMEDIUMSETID_Standard, KSMEDIUM_TYPE_ANYINSTANCE);

/* The name of the new object is its class, a separator, and the parameters as they are in memory */
static
NTSTATUS
KspCreateObject(
    _In_ HANDLE ParentHandle,
    _In_ PCWSTR ClassName,
    _In_reads_bytes_(Length) const VOID *Parameters,
    _In_ ULONG Length,
    _In_ ACCESS_MASK DesiredAccess,
    _Out_ PHANDLE Handle)
{
    OBJECT_ATTRIBUTES ObjectAttributes;
    IO_STATUS_BLOCK IoStatusBlock;
    UNICODE_STRING Name;
    ULONG ClassLength;
    NTSTATUS Status;

    PAGED_CODE();

    *Handle = NULL;
    ClassLength = (ULONG)wcslen(ClassName) * sizeof(WCHAR);
    if (Length > UNICODE_STRING_MAX_BYTES - ClassLength - sizeof(OBJ_NAME_PATH_SEPARATOR))
        return STATUS_INVALID_PARAMETER;

    Name.MaximumLength = (USHORT)(ClassLength + sizeof(OBJ_NAME_PATH_SEPARATOR) + ALIGN_UP_BY(Length, sizeof(WCHAR)));
    Name.Length = Name.MaximumLength;
    Name.Buffer = ExAllocatePoolWithTag(PagedPool, Name.MaximumLength, KSP_CREATE_TAG);
    if (Name.Buffer == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    Name.Buffer[Name.Length / sizeof(WCHAR) - 1] = UNICODE_NULL;
    RtlCopyMemory(Name.Buffer, ClassName, ClassLength);
    Name.Buffer[ClassLength / sizeof(WCHAR)] = OBJ_NAME_PATH_SEPARATOR;
    RtlCopyMemory(Name.Buffer + ClassLength / sizeof(WCHAR) + 1, Parameters, Length);

    InitializeObjectAttributes(&ObjectAttributes, &Name, OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE, ParentHandle, NULL);
    Status = IoCreateFile(Handle, DesiredAccess, &ObjectAttributes, &IoStatusBlock, NULL, FILE_ATTRIBUTE_NORMAL, 0, FILE_OPEN,
                          0, NULL, 0, CreateFileTypeNone, NULL, IO_FORCE_ACCESS_CHECK | IO_NO_PARAMETER_CHECKING);
    ExFreePoolWithTag(Name.Buffer, KSP_CREATE_TAG);
    return Status;
}

/* The parameters of a child object follow its class name, usually not aligned: the end of the class name, which has been
   used by now, gives its place to the parameters so that they can be read as structures */
NTSTATUS
KspCreateParameters(
    _In_ PIRP Irp,
    _In_ ULONG MinimumLength,
    _Outptr_result_bytebuffer_(*Length) PVOID *Parameters,
    _Out_ PULONG Length)
{
    PUNICODE_STRING Name = &IoGetCurrentIrpStackLocation(Irp)->FileObject->FileName;
    ULONG Offset, Shift;
    PUCHAR Data;

    PAGED_CODE();
    ASSERT(IoGetCurrentIrpStackLocation(Irp)->MajorFunction == IRP_MJ_CREATE);
    ASSERT(Name->Length <= Name->MaximumLength);

    *Parameters = NULL;
    *Length = 0;
    for (Offset = 1; Offset < Name->Length / sizeof(WCHAR); Offset++)
    {
        if (Name->Buffer[Offset] == OBJ_NAME_PATH_SEPARATOR)
            break;
    }
    Offset = (Offset + 1) * sizeof(WCHAR);
    if (Offset > Name->Length || Name->Length - Offset < MinimumLength)
        return STATUS_INVALID_BUFFER_SIZE;

    Data = (PUCHAR)Name->Buffer + Offset;
    Shift = (ULONG)((ULONG_PTR)Data & FILE_QUAD_ALIGNMENT);
    ASSERT((Shift & (sizeof(WCHAR) - 1)) == 0);
    if (Shift != 0)
    {
        if (Offset < Shift + 2 * sizeof(WCHAR))
            return STATUS_INVALID_PARAMETER;
        RtlMoveMemory(Data - Shift, Data, Name->Length - Offset);
        Data -= Shift;
        Name->Length -= (USHORT)Shift;
        Offset -= Shift;
        Name->Buffer[Offset / sizeof(WCHAR) - 1] = OBJ_NAME_PATH_SEPARATOR;
    }

    ASSERT(((ULONG_PTR)Data & FILE_QUAD_ALIGNMENT) == 0);
    *Parameters = Data;
    *Length = Name->Length - Offset;
    return STATUS_SUCCESS;
}

NTSTATUS
KspMeasureRange(
    _In_reads_bytes_(Available) const KSDATARANGE *Range,
    _In_ ULONG Available,
    _Out_ PULONG Length)
{
    const KSMULTIPLE_ITEM *List;
    const KSATTRIBUTE *Attribute;
    ULONG Offset, Left, Size, i;

    *Length = 0;
    if (Available < sizeof(*Range) || Range->FormatSize < sizeof(*Range) || Range->FormatSize > Available)
        return STATUS_INVALID_PARAMETER;
    *Length = Range->FormatSize;
    if ((Range->Flags & KSDATARANGE_ATTRIBUTES) == 0)
        return STATUS_SUCCESS;

    if (!NT_SUCCESS(RtlULongAdd(Range->FormatSize, FILE_QUAD_ALIGNMENT, &Offset)))
        return STATUS_INVALID_PARAMETER;
    Offset &= ~FILE_QUAD_ALIGNMENT;
    if (Offset > Available || Available - Offset < sizeof(*List))
        return STATUS_INVALID_PARAMETER;
    List = (const KSMULTIPLE_ITEM *)((const UCHAR *)Range + Offset);
    if (List->Size < sizeof(*List) || List->Size > Available - Offset)
        return STATUS_INVALID_PARAMETER;
    *Length = Offset + List->Size;

    Left = List->Size - sizeof(*List);
    Attribute = (const KSATTRIBUTE *)(List + 1);
    for (i = 0; i < List->Count; i++)
    {
        if (Left < sizeof(*Attribute) || Attribute->Size < sizeof(*Attribute) || Attribute->Size > Left)
            return STATUS_INVALID_PARAMETER;
        Size = min(ALIGN_UP_BY(Attribute->Size, FILE_QUAD_ALIGNMENT + 1), Left);
        Attribute = (const KSATTRIBUTE *)((const UCHAR *)Attribute + Size);
        Left -= Size;
    }
    return STATUS_SUCCESS;
}

static
const KSMULTIPLE_ITEM *
KspRangeAttributes(
    _In_ const KSDATARANGE *Range)
{
    if ((Range->Flags & KSDATARANGE_ATTRIBUTES) == 0)
        return NULL;
    return (const KSMULTIPLE_ITEM *)((const UCHAR *)Range + ALIGN_UP_BY(Range->FormatSize, FILE_QUAD_ALIGNMENT + 1));
}

/* Attributes can be missing on one side unless the other side requires them */
static
BOOLEAN
KspMatchAttributes(
    _In_opt_ const KSMULTIPLE_ITEM *Given,
    _In_opt_ const KSATTRIBUTE_LIST *Known,
    _In_ BOOLEAN KnownRequired)
{
    const KSATTRIBUTE *Attribute = Given != NULL ? (const KSATTRIBUTE *)(Given + 1) : NULL;
    ULONG GivenCount = Given != NULL ? Given->Count : 0, KnownCount = Known != NULL ? Known->Count : 0, i, j;

    for (i = 0; i < GivenCount; i++)
    {
        for (j = 0; j < KnownCount; j++)
        {
            if (IsEqualGUID(&Attribute->Attribute, &Known->Attributes[j]->Attribute))
                break;
        }
        if (j == KnownCount && (Attribute->Flags & KSATTRIBUTE_REQUIRED) != 0)
            return FALSE;
        Attribute = (const KSATTRIBUTE *)((const UCHAR *)Attribute + ALIGN_UP_BY(Attribute->Size, FILE_QUAD_ALIGNMENT + 1));
    }

    for (j = 0; j < KnownCount; j++)
    {
        if (!KnownRequired && (Known->Attributes[j]->Flags & KSATTRIBUTE_REQUIRED) == 0)
            continue;
        Attribute = Given != NULL ? (const KSATTRIBUTE *)(Given + 1) : NULL;
        for (i = 0; i < GivenCount; i++)
        {
            if (IsEqualGUID(&Attribute->Attribute, &Known->Attributes[j]->Attribute))
                break;
            Attribute = (const KSATTRIBUTE *)((const UCHAR *)Attribute + ALIGN_UP_BY(Attribute->Size, FILE_QUAD_ALIGNMENT + 1));
        }
        if (i == GivenCount)
            return FALSE;
    }
    return TRUE;
}

static
BOOLEAN
KspMatchGuid(
    _In_ const GUID *Given,
    _In_ const GUID *Known,
    _In_ BOOLEAN IsFormat)
{
    return IsEqualGUID(Given, Known) || IsEqualGUID(Known, &GUID_NULL) || (!IsFormat && IsEqualGUID(Given, &GUID_NULL));
}

const KSDATARANGE *
KspNextMatch(
    _In_ const KSDATARANGE *Range,
    _In_ BOOLEAN IsFormat,
    _In_ ULONG RangesCount,
    _In_reads_(RangesCount) const PKSDATARANGE *Ranges,
    _Inout_ PULONG Index)
{
    const KSATTRIBUTE_LIST *Attributes;
    const KSDATARANGE *Known;
    ULONG i;

    for (i = *Index; i < RangesCount; i++)
    {
        Known = Ranges[i];
        Attributes = NULL;
        if ((Known->Flags & KSDATARANGE_ATTRIBUTES) != 0 && i + 1 < RangesCount)
            Attributes = (const KSATTRIBUTE_LIST *)Ranges[++i];
        if (KspMatchGuid(&Range->MajorFormat, &Known->MajorFormat, IsFormat) &&
            KspMatchGuid(&Range->SubFormat, &Known->SubFormat, IsFormat) &&
            KspMatchGuid(&Range->Specifier, &Known->Specifier, IsFormat) &&
            KspMatchAttributes(KspRangeAttributes(Range), Attributes, (Known->Flags & KSDATARANGE_REQUIRED_ATTRIBUTES) != 0))
        {
            *Index = i + 1;
            return Known;
        }
    }
    *Index = RangesCount;
    return NULL;
}

static
BOOLEAN
KspFindIdentifier(
    _In_ const KSIDENTIFIER *Wanted,
    _In_ ULONG Count,
    _In_reads_opt_(Count) const KSIDENTIFIER *Identifiers,
    _In_ const KSIDENTIFIER *Default)
{
    ULONG i;

    if (Count == 0)
        return Wanted->Id == Default->Id && IsEqualGUID(&Wanted->Set, &Default->Set);
    for (i = 0; i < Count; i++)
    {
        if (Wanted->Id == Identifiers[i].Id && IsEqualGUID(&Wanted->Set, &Identifiers[i].Set))
            return TRUE;
    }
    return FALSE;
}

static
BOOLEAN
KspCheckCommunication(
    _In_ KSPIN_COMMUNICATION Communication,
    _In_ BOOLEAN HasPeer)
{
    switch (Communication)
    {
        case KSPIN_COMMUNICATION_SOURCE:
            return HasPeer;
        case KSPIN_COMMUNICATION_SINK:
        case KSPIN_COMMUNICATION_BRIDGE:
            return !HasPeer;
        case KSPIN_COMMUNICATION_BOTH:
            return TRUE;
        default:
            return FALSE;
    }
}

NTSTATUS
NTAPI
KsCreatePin(
    _In_ HANDLE FilterHandle,
    _In_ PKSPIN_CONNECT Connect,
    _In_ ACCESS_MASK DesiredAccess,
    _Out_ PHANDLE ConnectionHandle)
{
    ULONG Length;
    NTSTATUS Status;

    *ConnectionHandle = NULL;
    Status = KspMeasureRange((const KSDATARANGE *)(Connect + 1), MAXULONG, &Length);
    if (!NT_SUCCESS(Status))
        return Status;
    if (Length > MAXULONG - sizeof(*Connect))
        return STATUS_INVALID_PARAMETER;
    return KspCreateObject(FilterHandle, KSSTRING_Pin, Connect, sizeof(*Connect) + Length, DesiredAccess, ConnectionHandle);
}

NTSTATUS
NTAPI
KsCreateClock(
    _In_ HANDLE ConnectionHandle,
    _In_ PKSCLOCK_CREATE ClockCreate,
    _Out_ PHANDLE ClockHandle)
{
    return KspCreateObject(ConnectionHandle, KSSTRING_Clock, ClockCreate, sizeof(*ClockCreate), GENERIC_READ, ClockHandle);
}

NTSTATUS
NTAPI
KsCreateAllocator(
    _In_ HANDLE ConnectionHandle,
    _In_ PKSALLOCATOR_FRAMING AllocatorFraming,
    _Out_ PHANDLE AllocatorHandle)
{
    return KspCreateObject(ConnectionHandle, KSSTRING_Allocator, AllocatorFraming, sizeof(*AllocatorFraming), GENERIC_READ,
                           AllocatorHandle);
}

NTSTATUS
NTAPI
KsCreateTopologyNode(
    _In_ HANDLE ParentHandle,
    _In_ PKSNODE_CREATE NodeCreate,
    _In_ ACCESS_MASK DesiredAccess,
    _Out_ PHANDLE NodeHandle)
{
    return KspCreateObject(ParentHandle, KSSTRING_TopologyNode, NodeCreate, sizeof(*NodeCreate), DesiredAccess, NodeHandle);
}

NTSTATUS
KspValidateConnect(
    _In_ PIRP Irp,
    _In_ const KSP_PINS *Pins,
    _Out_ PKSPIN_CONNECT *Connect,
    _Out_ PULONG Length)
{
    const KSPIN_DESCRIPTOR *Descriptor;
    const KSDATARANGE *Format;
    PKSPIN_CONNECT Request;
    ULONG FormatLength, First = 0;
    NTSTATUS Status;

    PAGED_CODE();

    *Connect = NULL;
    Status = KspCreateParameters(Irp, sizeof(KSPIN_CONNECT) + sizeof(KSDATAFORMAT), (PVOID *)&Request, Length);
    if (!NT_SUCCESS(Status))
        return Status;
    if (Request->PinId >= Pins->Count)
        return STATUS_INVALID_PARAMETER_3;

    Descriptor = KspPinOfId(Pins, Request->PinId);
    if (!KspFindIdentifier(&Request->Interface, Descriptor->InterfacesCount, Descriptor->Interfaces, &KspDefaultInterface) ||
        !KspFindIdentifier(&Request->Medium, Descriptor->MediumsCount, Descriptor->Mediums, &KspDefaultMedium))
    {
        return STATUS_NO_MATCH;
    }
    if (!KspCheckCommunication(Descriptor->Communication, Request->PinToHandle != NULL))
        return STATUS_INVALID_PARAMETER_4;

    Format = (const KSDATARANGE *)(Request + 1);
    Status = KspMeasureRange(Format, *Length - sizeof(*Request), &FormatLength);
    if (!NT_SUCCESS(Status))
        return STATUS_INVALID_BUFFER_SIZE;
    if (IsEqualGUID(&Format->MajorFormat, &GUID_NULL) || IsEqualGUID(&Format->SubFormat, &GUID_NULL) || IsEqualGUID(&Format->Specifier, &GUID_NULL))
        return STATUS_INVALID_PARAMETER_6;
    if (KspNextMatch(Format, TRUE, Descriptor->DataRangesCount, Descriptor->DataRanges, &First) == NULL)
        return STATUS_NO_MATCH;

    *Connect = Request;
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
KsValidateConnectRequest(
    _In_ PIRP Irp,
    _In_ ULONG DescriptorsCount,
    _In_reads_(DescriptorsCount) const KSPIN_DESCRIPTOR *Descriptor,
    _Out_ PKSPIN_CONNECT *Connect)
{
    const KSP_PINS Pins = { DescriptorsCount, sizeof(*Descriptor), Descriptor };
    ULONG Length;

    return KspValidateConnect(Irp, &Pins, Connect, &Length);
}

NTSTATUS
NTAPI
KsValidateClockCreateRequest(
    _In_ PIRP Irp,
    _Outptr_ PKSCLOCK_CREATE *ClockCreate)
{
    PKSCLOCK_CREATE Request;
    ULONG Length;
    NTSTATUS Status;

    PAGED_CODE();

    *ClockCreate = NULL;
    Status = KspCreateParameters(Irp, sizeof(*Request), (PVOID *)&Request, &Length);
    if (!NT_SUCCESS(Status))
        return Status;
    if (Length != sizeof(*Request) || Request->CreateFlags != 0)
        return STATUS_INVALID_PARAMETER;
    *ClockCreate = Request;
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
KsValidateAllocatorCreateRequest(
    _In_ PIRP Irp,
    _Out_ PKSALLOCATOR_FRAMING *AllocatorFraming)
{
    PKSALLOCATOR_FRAMING Request;
    ULONG Length;
    NTSTATUS Status;

    PAGED_CODE();

    *AllocatorFraming = NULL;
    Status = KspCreateParameters(Irp, sizeof(*Request), (PVOID *)&Request, &Length);
    if (!NT_SUCCESS(Status))
        return Status;
    if (Length != sizeof(*Request) || (Request->OptionsFlags & ~KSALLOCATOR_OPTIONF_VALID) != 0)
        return STATUS_INVALID_PARAMETER;
    *AllocatorFraming = Request;
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
KsValidateTopologyNodeCreateRequest(
    _In_ PIRP Irp,
    _In_ PKSTOPOLOGY Topology,
    _Out_ PKSNODE_CREATE *NodeCreate)
{
    PKSNODE_CREATE Request;
    ULONG Length;
    NTSTATUS Status;

    PAGED_CODE();

    *NodeCreate = NULL;
    Status = KspCreateParameters(Irp, sizeof(*Request), (PVOID *)&Request, &Length);
    if (!NT_SUCCESS(Status))
        return Status;
    if (Length != sizeof(*Request) || Request->CreateFlags != 0)
        return STATUS_INVALID_PARAMETER;
    if (Request->Node != KSFILTER_NODE && Request->Node >= Topology->TopologyNodesCount)
        return STATUS_INVALID_PARAMETER;
    *NodeCreate = Request;
    return STATUS_SUCCESS;
}
