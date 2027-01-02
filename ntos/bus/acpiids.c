/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Names of the devices in the ACPI namespace
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "bus.h"
#include <devpkey.h>

#define BUS_ID_CHARS 128
#define BUS_LINE_CHARS 512

typedef struct _BUS_ID_LIST
{
    PWSTR Text;
    ULONG Length;
    BOOLEAN Failed;
} BUS_ID_LIST, *PBUS_ID_LIST;

/* The parts the identifiers are put together from; an empty one is not there */
typedef struct _BUS_ID_PARTS
{
    WCHAR Id[BUS_ID_CHARS], Instance[BUS_ID_CHARS], Subsystem[BUS_ID_CHARS + 8];
    WCHAR Vendor[16], Device[16], Revision[16], Class[40], Interface[16];
    AML_VALUE Compatible;
    BOOLEAN Processor;
} BUS_ID_PARTS, *PBUS_ID_PARTS;

typedef struct _BUS_PROCESSOR_IDS
{
    WCHAR Vendor[BUS_ID_CHARS], Model[BUS_ID_CHARS], Family[BUS_ID_CHARS], Architecture[BUS_ID_CHARS];
    WCHAR Name[BUS_ID_CHARS], FriendlyName[BUS_ID_CHARS];
} BUS_PROCESSOR_IDS, *PBUS_PROCESSOR_IDS;

static PBUS_PROCESSOR_IDS LbpProcessorIds;

/* These devices run without a driver, whether _HID or _CID names them */
static const PCWSTR LbpRawIds[] =
{
    L"PNP0A05", L"PNP0A06", L"PNP0B00", L"PNP0C09", L"PNP0C0B", L"PNP0C0C", L"PNP0C0D", L"PNP0C0E", L"PNP0C32", L"PNP0D80",
    L"ACPI0004", L"ACPI0010", L"ThermalZone", L"FixedButton"
};

static BOOLEAN
LbpIdCharacter(UCHAR Ch)
{
    return Ch > ' ' && Ch < 0x7f && Ch != ',';
}

static BOOLEAN
LbpIdText(const AML_VALUE *Value, PWSTR Text, SIZE_T Capacity)
{
    ULONG Id;

    if (Value->Kind == AmlInteger)
    {
        Id = RtlUlongByteSwap((ULONG)Value->Number);
        return NT_SUCCESS(RtlStringCchPrintfW(Text, Capacity, L"%c%c%c%04X",
                                             '@' + ((Id >> 26) & 31), '@' + ((Id >> 21) & 31),
                                             '@' + ((Id >> 16) & 31), Id & 0xffff));
    }
    if (Value->Kind != AmlString || Value->Size < 2 || Value->Size > Capacity)
        return FALSE;
    for (ULONG I = 0; I < Value->Size - 1; I++)
    {
        if (!LbpIdCharacter(Value->Bytes[I]))
            return FALSE;
        Text[I] = Value->Bytes[I];
    }
    Text[Value->Size - 1] = UNICODE_NULL;
    return TRUE;
}

BOOLEAN
LbpId(const AML_VALUE *Value, PWSTR Text, SIZE_T Capacity)
{
    return LbpIdText(Value, Text, Capacity) && !wcschr(Text, L'\\');
}

/* A number is written with its low 32 bits, a string keeps its length */
static VOID
LbpInstanceText(const AML_VALUE *Value, PWSTR Text, SIZE_T Capacity)
{
    ASSERT(Text[0] == UNICODE_NULL);
    if (Value->Kind == AmlInteger)
    {
        RtlStringCchPrintfW(Text, Capacity, L"%x", (ULONG)Value->Number);
        return;
    }
    if (Value->Kind != AmlString || Value->Size > Capacity)
        return;
    for (ULONG I = 0; I + 1 < Value->Size; I++)
        Text[I] = LbpIdCharacter(Value->Bytes[I]) && Value->Bytes[I] != '\\' ? Value->Bytes[I] : L'_';
}

static VOID
LbpClassText(const AML_VALUE *Value, PBUS_ID_PARTS Parts)
{
    ULONG Class, Subclass, Interface;

    ASSERT(!Parts->Class[0]);
    ASSERT(!Parts->Interface[0]);
    if (Value->Kind == AmlInteger)
    {
        Class = (ULONG)(Value->Number >> 48);
        Subclass = (USHORT)(Value->Number >> 32);
        Interface = (UCHAR)(Value->Number >> 24);
    }
    else if (Value->Kind == AmlPackage && Value->Size >= 3 && Value->Items[0].Kind == AmlInteger &&
             Value->Items[1].Kind == AmlInteger && Value->Items[2].Kind == AmlInteger)
    {
        Class = (ULONG)Value->Items[0].Number;
        Subclass = (ULONG)Value->Items[1].Number;
        Interface = (ULONG)Value->Items[2].Number;
    }
    else
        return;

    C_ASSERT(RTL_NUMBER_OF(Parts->Class) >= RTL_NUMBER_OF(L"CLS_FFFFFFFF&SUBCLS_FFFFFFFF"));
    C_ASSERT(RTL_NUMBER_OF(Parts->Interface) >= RTL_NUMBER_OF(L"&PI_FFFFFFFF"));
    RtlStringCchPrintfW(Parts->Class, RTL_NUMBER_OF(Parts->Class), L"CLS_%04X&SUBCLS_%04X", Class, Subclass);
    RtlStringCchPrintfW(Parts->Interface, RTL_NUMBER_OF(Parts->Interface), L"&PI_%02X", Interface);
}

static NTSTATUS
LbpProcessorValue(HANDLE Key, PCWSTR Name, PWSTR Text)
{
    ULONG Data[(FIELD_OFFSET(KEY_VALUE_PARTIAL_INFORMATION, Data) + BUS_ID_CHARS * sizeof(WCHAR)) / sizeof(ULONG) + 1];
    PKEY_VALUE_PARTIAL_INFORMATION Value = (PVOID)Data;
    UNICODE_STRING String;
    ULONG Length;
    NTSTATUS Status;

    PAGED_CODE();
    RtlInitUnicodeString(&String, Name);
    Status = ZwQueryValueKey(Key, &String, KeyValuePartialInformation, Value, sizeof(Data), &Length);
    if (!NT_SUCCESS(Status))
        return Status;
    if (Value->Type != REG_SZ || Value->DataLength < sizeof(WCHAR))
        return STATUS_OBJECT_TYPE_MISMATCH;
    return RtlStringCchCopyNW(Text, BUS_ID_CHARS, (PCWSTR)Value->Data, Value->DataLength / sizeof(WCHAR));
}

static VOID
LbpUnderscore(PWSTR Text)
{
    for (; *Text; ++Text)
    {
        /* FIXME: only spaces are measured, the other characters an identifier cannot hold are treated alike */
        if (*Text >= 0x7f || !LbpIdCharacter((UCHAR)*Text))
            *Text = L'_';
    }
}

static VOID
LbpCutText(PWSTR Text, PCWSTR At)
{
    PWSTR Found = wcsstr(Text, At);

    if (Found)
        *Found = UNICODE_NULL;
}

/* All processors are named after the description of the first one */
static NTSTATUS
LbpReadProcessorIds(VOID)
{
    UNICODE_STRING Path = RTL_CONSTANT_STRING(L"\\Registry\\Machine\\HARDWARE\\DESCRIPTION\\System\\CentralProcessor\\0");
    OBJECT_ATTRIBUTES Attributes;
    PBUS_PROCESSOR_IDS Ids;
    HANDLE Key;
    NTSTATUS Status;

    PAGED_CODE();
    ASSERT(LbpAmlOwned());
    if (LbpProcessorIds)
        return STATUS_SUCCESS;
    Ids = ExAllocatePoolWithTag(PagedPool, sizeof(*Ids), BUS_TAG);
    if (!Ids)
        return STATUS_INSUFFICIENT_RESOURCES;
    RtlZeroMemory(Ids, sizeof(*Ids));
    InitializeObjectAttributes(&Attributes, &Path, OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE, NULL, NULL);
    Status = ZwOpenKey(&Key, KEY_QUERY_VALUE, &Attributes);
    if (NT_SUCCESS(Status))
    {
        Status = LbpProcessorValue(Key, L"VendorIdentifier", Ids->Vendor);
        if (NT_SUCCESS(Status))
            Status = LbpProcessorValue(Key, L"Identifier", Ids->Model);
        if (NT_SUCCESS(Status) && !NT_SUCCESS(LbpProcessorValue(Key, L"ProcessorNameString", Ids->FriendlyName)))
            Ids->FriendlyName[0] = UNICODE_NULL;
        ZwClose(Key);
    }
    if (!NT_SUCCESS(Status))
    {
        ExFreePoolWithTag(Ids, BUS_TAG);
        return Status;
    }

    /* TODO: the names of ARM64 processors are not measured; an identifier without a stepping is used whole */
    LbpCutText(Ids->Model, L" Stepping");
    RtlCopyMemory(Ids->Family, Ids->Model, sizeof(Ids->Family));
    LbpCutText(Ids->Family, L" Model");
    RtlCopyMemory(Ids->Architecture, Ids->Family, sizeof(Ids->Architecture));
    LbpCutText(Ids->Architecture, L" ");
    RtlCopyMemory(Ids->Name, Ids->FriendlyName, sizeof(Ids->Name));
    LbpUnderscore(Ids->Vendor);
    LbpUnderscore(Ids->Model);
    LbpUnderscore(Ids->Family);
    LbpUnderscore(Ids->Name);
    LbpProcessorIds = Ids;
    return STATUS_SUCCESS;
}

static VOID __cdecl
LbpAddId(PBUS_ID_LIST List, PCWSTR Format, ...)
{
    WCHAR Line[BUS_LINE_CHARS];
    NTSTATUS Status;
    ULONG Length;
    va_list Arguments;

    va_start(Arguments, Format);
    Status = RtlStringCchVPrintfW(Line, RTL_NUMBER_OF(Line), Format, Arguments);
    va_end(Arguments);
    if (!NT_SUCCESS(Status))
    {
        List->Failed = TRUE;
        return;
    }
    Length = (ULONG)wcslen(Line) + 1;
    if (List->Text)
        RtlCopyMemory(List->Text + List->Length, Line, Length * sizeof(WCHAR));
    List->Length += Length;
}

static ULONG
LbpCloseIds(PBUS_ID_LIST List, PBUS_NAMES Names, BUS_QUERY_ID_TYPE Type, ULONG Start)
{
    if (List->Text)
        List->Text[List->Length] = UNICODE_NULL;
    ++List->Length;
    if (Names)
    {
        Names->Ids[Type] = List->Text + Start;
        Names->Length[Type] = List->Length - Start;
    }
    return List->Length;
}

static VOID
LbpAddProcessorIds(PBUS_ID_LIST List, const BUS_ID_PARTS *Parts)
{
    const PCWSTR Forms[] = { LbpProcessorIds->Model, LbpProcessorIds->Family, LbpProcessorIds->Architecture };

    /* A processor object has no _HID, a processor device does */
    if (Parts->Vendor[0])
        LbpAddId(List, L"ACPI\\%ws%ws", Parts->Vendor, Parts->Device);
    for (ULONG I = 0; I < RTL_NUMBER_OF(Forms); ++I)
    {
        LbpAddId(List, L"ACPI\\%ws_-_%ws", LbpProcessorIds->Vendor, Forms[I]);
        LbpAddId(List, L"*%ws_-_%ws", LbpProcessorIds->Vendor, Forms[I]);
    }
}

static VOID
LbpAddHardwareIds(PBUS_ID_LIST List, const BUS_ID_PARTS *Parts)
{
    if (Parts->Vendor[0])
    {
        if (Parts->Revision[0])
            LbpAddId(List, L"ACPI\\%ws%ws%ws%ws", Parts->Vendor, Parts->Device, Parts->Subsystem, Parts->Revision);
        LbpAddId(List, L"ACPI\\%ws%ws%ws", Parts->Vendor, Parts->Device, Parts->Subsystem);
        if (Parts->Class[0])
        {
            LbpAddId(List, L"ACPI\\%ws%ws&%ws%ws", Parts->Vendor, Parts->Device, Parts->Class, Parts->Interface);
            LbpAddId(List, L"ACPI\\%ws%ws&%ws", Parts->Vendor, Parts->Device, Parts->Class);
        }
    }
    LbpAddId(List, L"ACPI\\%ws", Parts->Id);
    LbpAddId(List, L"*%ws", Parts->Id);
}

/* A numeric _CID is a Plug and Play identifier, a string names its bus or stands for itself */
static VOID
LbpAddCompatibleId(PBUS_ID_LIST List, const AML_VALUE *Value, BOOLEAN Plain)
{
    WCHAR Id[BUS_ID_CHARS];
    PWSTR Name;

    if (!LbpIdText(Value, Id, RTL_NUMBER_OF(Id)))
        return;
    Name = wcsrchr(Id, L'\\');
    if (Plain)
        LbpAddId(List, L"%ws", Name ? Name + 1 : Id);
    else if (Value->Kind == AmlInteger)
        LbpAddId(List, L"*%ws", Id);
    else
    {
        if (!Name)
            LbpAddId(List, L"ACPI\\%ws", Id);
        LbpAddId(List, L"%ws", Id);
    }
}

static VOID
LbpAddCompatibleIds(PBUS_ID_LIST List, const BUS_ID_PARTS *Parts, BOOLEAN Plain)
{
    if (Parts->Compatible.Kind != AmlPackage)
    {
        LbpAddCompatibleId(List, &Parts->Compatible, Plain);
        return;
    }
    for (ULONG I = 0; I < Parts->Compatible.Size; ++I)
        LbpAddCompatibleId(List, &Parts->Compatible.Items[I], Plain);
}

static VOID
LbpAddGenericIds(PBUS_ID_LIST List, const BUS_ID_PARTS *Parts)
{
    if (Parts->Vendor[0] && Parts->Subsystem[0])
    {
        if (Parts->Revision[0])
            LbpAddId(List, L"ACPI\\%ws%ws%ws", Parts->Vendor, Parts->Device, Parts->Revision);
        LbpAddId(List, L"ACPI\\%ws%ws", Parts->Vendor, Parts->Device);
    }
    if (Parts->Class[0])
    {
        if (Parts->Vendor[0])
        {
            LbpAddId(List, L"ACPI\\%ws&%ws%ws", Parts->Vendor, Parts->Class, Parts->Interface);
            LbpAddId(List, L"ACPI\\%ws&%ws", Parts->Vendor, Parts->Class);
            LbpAddId(List, L"ACPI\\%ws", Parts->Vendor);
        }
        LbpAddId(List, L"ACPI\\%ws%ws", Parts->Class, Parts->Interface);
        LbpAddId(List, L"ACPI\\%ws", Parts->Class);
    }
    LbpAddCompatibleIds(List, Parts, FALSE);
}

/* Runs once to measure the text and once to write it */
static VOID
LbpWriteNames(PBUS_ID_LIST List, const BUS_ID_PARTS *Parts, PBUS_NAMES Names)
{
    ULONG Start = 0;

    ASSERT(!List->Length);
    if (Parts->Processor && LbpProcessorIds->Name[0])
        LbpAddId(List, L"ACPI\\%ws_-_%ws_-_%ws", LbpProcessorIds->Vendor, LbpProcessorIds->Model, LbpProcessorIds->Name);
    else if (Parts->Processor)
        /* TODO: the name of a processor that does not name itself is not measured; it ends after the model */
        LbpAddId(List, L"ACPI\\%ws_-_%ws", LbpProcessorIds->Vendor, LbpProcessorIds->Model);
    else if (Parts->Vendor[0] && Parts->Subsystem[0] && Parts->Revision[0])
        LbpAddId(List, L"ACPI\\%ws%ws%ws%ws", Parts->Vendor, Parts->Device, Parts->Subsystem, Parts->Revision);
    else
        LbpAddId(List, L"ACPI\\%ws", Parts->Id);
    Start = LbpCloseIds(List, Names, BusQueryDeviceID, Start);

    if (Parts->Processor)
        LbpAddProcessorIds(List, Parts);
    else
        LbpAddHardwareIds(List, Parts);
    Start = LbpCloseIds(List, Names, BusQueryHardwareIDs, Start);

    if (Parts->Processor)
        LbpAddId(List, L"ACPI\\Processor");
    else
        LbpAddGenericIds(List, Parts);
    Start = LbpCloseIds(List, Names, BusQueryCompatibleIDs, Start);

    if (Parts->Instance[0])
        LbpAddId(List, L"%ws", Parts->Instance);
    Start = LbpCloseIds(List, Names, BusQueryInstanceID, Start);

    LbpAddId(List, L"%ws", Parts->Id);
    LbpAddCompatibleIds(List, Parts, TRUE);
    LbpCloseIds(List, NULL, BusQueryDeviceID, Start);
    if (Names)
        Names->Plain = List->Text + Start;
}

static NTSTATUS
LbpBuildNames(const BUS_ID_PARTS *Parts, PBUS_NAMES *Result)
{
    BUS_ID_LIST List = {0};
    PBUS_NAMES Names;
    ULONG Length;

    PAGED_CODE();
    ASSERT(Parts->Id[0]);
    ASSERT(!Parts->Processor || LbpProcessorIds);
    LbpWriteNames(&List, Parts, NULL);
    if (List.Failed)
        return STATUS_ACPI_INVALID_DATA;
    Length = List.Length;
    Names = ExAllocatePoolWithTag(PagedPool, sizeof(*Names) + Length * sizeof(WCHAR), BUS_TAG);
    if (!Names)
        return STATUS_INSUFFICIENT_RESOURCES;
    RtlZeroMemory(Names, sizeof(*Names));
    List.Length = 0;
    List.Text = (PWSTR)(Names + 1);
    LbpWriteNames(&List, Parts, Names);
    ASSERT(!List.Failed);
    ASSERT(List.Length == Length);
    Names->Unique = Parts->Instance[0] != UNICODE_NULL;
    Names->Processor = LbpHasId(Names, L"ACPI0007");
    for (ULONG I = 0; I < RTL_NUMBER_OF(LbpRawIds) && !Names->Raw; ++I)
        Names->Raw = !Names->Processor && LbpHasId(Names, LbpRawIds[I]);
    *Result = Names;
    return STATUS_SUCCESS;
}

BOOLEAN
LbpHasId(const BUS_NAMES *Names, PCWSTR Id)
{
    PAGED_CODE();
    for (PCWSTR Entry = Names->Plain; *Entry; Entry += wcslen(Entry) + 1)
    {
        if (!_wcsicmp(Entry, Id))
            return TRUE;
    }
    return FALSE;
}

/* Success without names means that the node is no device */
NTSTATUS
LbpReadNames(AML_CONTEXT *Context, AML_NODE *Node, PBUS_NAMES *Names)
{
    WCHAR Text[BUS_ID_CHARS];
    PBUS_ID_PARTS Parts;
    AML_VALUE Value;
    SIZE_T Length;
    NTSTATUS Status;

    PAGED_CODE();
    ASSERT(LbpAmlOwned());
    *Names = NULL;
    if (Node->Value.Kind == AmlDevice && (!LbpValue(Context, Node, "_HID", &Value) || !LbpId(&Value, Text, RTL_NUMBER_OF(Text))))
        return STATUS_SUCCESS;
    Parts = ExAllocatePoolWithTag(PagedPool, sizeof(*Parts), BUS_TAG);
    if (!Parts)
        return STATUS_INSUFFICIENT_RESOURCES;
    RtlZeroMemory(Parts, sizeof(*Parts));
    if (Node->Value.Kind == AmlThermal)
    {
        RtlStringCchCopyW(Parts->Id, RTL_NUMBER_OF(Parts->Id), L"ThermalZone");
        for (ULONG I = 0; I < sizeof(Node->Name); ++I)
            Parts->Instance[I] = (WCHAR)(UCHAR)Node->Name[I];
    }
    else if (Node->Value.Kind == AmlProcessor)
    {
        RtlStringCchCopyW(Parts->Id, RTL_NUMBER_OF(Parts->Id), L"ACPI0007");
        /* The number of the processor object takes two places, the first one of a small number is empty */
        RtlStringCchPrintfW(Parts->Instance, RTL_NUMBER_OF(Parts->Instance), L"%2x", (UCHAR)Node->Address);
        LbpUnderscore(Parts->Instance);
        Parts->Processor = TRUE;
    }
    else
    {
        RtlCopyMemory(Parts->Id, Text, sizeof(Text));
        Length = wcslen(Text);
        if (Length == 7 || Length == 8)
        {
            RtlStringCchPrintfW(Parts->Device, RTL_NUMBER_OF(Parts->Device), L"&DEV_%ws", Text + Length - 4);
            Text[Length - 4] = UNICODE_NULL;
            RtlStringCchPrintfW(Parts->Vendor, RTL_NUMBER_OF(Parts->Vendor), L"VEN_%ws", Text);
        }
        if (LbpValue(Context, Node, "_UID", &Value))
            LbpInstanceText(&Value, Parts->Instance, RTL_NUMBER_OF(Parts->Instance));
        if (LbpValue(Context, Node, "_SUB", &Value) && Value.Kind == AmlString && LbpId(&Value, Text, RTL_NUMBER_OF(Text)))
            RtlStringCchPrintfW(Parts->Subsystem, RTL_NUMBER_OF(Parts->Subsystem), L"&SUBSYS_%ws", Text);
        if (LbpValue(Context, Node, "_HRV", &Value) && Value.Kind == AmlInteger)
            RtlStringCchPrintfW(Parts->Revision, RTL_NUMBER_OF(Parts->Revision), L"&REV_%04X", (ULONG)Value.Number);
        if (LbpValue(Context, Node, "_CLS", &Value))
            LbpClassText(&Value, Parts);
        if (!LbpValue(Context, Node, "_CID", &Parts->Compatible))
            RtlZeroMemory(&Parts->Compatible, sizeof(Parts->Compatible));
        Parts->Processor = !_wcsicmp(Parts->Id, L"ACPI0007");
    }
    if (Parts->Processor)
    {
        Status = LbpReadProcessorIds();
        if (!NT_SUCCESS(Status))
        {
            DPRINT1("ACPI: the processor has no description, 0x%08lx\n", Status);
            Parts->Processor = FALSE;
        }
    }
    Status = LbpBuildNames(Parts, Names);
    ExFreePoolWithTag(Parts, BUS_TAG);
    return Status;
}

BOOLEAN
LbpNodeHasId(AML_CONTEXT *Context, AML_NODE *Node, PCWSTR Id)
{
    PBUS_NAMES Names;
    BOOLEAN Found;

    PAGED_CODE();
    if (!NT_SUCCESS(LbpReadNames(Context, Node, &Names)) || !Names)
        return FALSE;
    Found = LbpHasId(Names, Id);
    ExFreePoolWithTag(Names, BUS_TAG);
    return Found;
}

NTSTATUS
LbpFixedNames(PCWSTR Id, PBUS_NAMES *Names)
{
    PBUS_ID_PARTS Parts;
    NTSTATUS Status;

    PAGED_CODE();
    Parts = ExAllocatePoolWithTag(PagedPool, sizeof(*Parts), BUS_TAG);
    if (!Parts)
        return STATUS_INSUFFICIENT_RESOURCES;
    RtlZeroMemory(Parts, sizeof(*Parts));
    Status = RtlStringCchCopyW(Parts->Id, RTL_NUMBER_OF(Parts->Id), Id);
    if (NT_SUCCESS(Status))
        Status = LbpBuildNames(Parts, Names);
    ExFreePoolWithTag(Parts, BUS_TAG);
    return Status;
}

/* Devices of one name without _UID are told apart by their order */
VOID
LbpAssignNames(PBUS_DEVICE Device, PBUS_NAMES Names)
{
    PBUS_DEVICE Bus = Device->Parent, Other;

    PAGED_CODE();
    ASSERT(Bus->Lock.OwnerThread == KeGetCurrentThread());
    ASSERT(!Device->Pci && !Device->Names);
    if (!Names->Unique)
    {
        for (PLIST_ENTRY Link = Bus->Children.Flink; Link != &Bus->Children; Link = Link->Flink)
        {
            Other = CONTAINING_RECORD(Link, BUS_DEVICE, Link);
            if (Other->Names && !Other->Names->Unique && Other->Names->Number >= Names->Number &&
                Other->PciRoot == Device->PciRoot && ((!Other->PciScope && !Device->PciScope) ||
                (Other->PciScope && Device->PciScope && Other->PciScope->Parent == Device->PciScope->Parent &&
                 Other->ScopeAddress == Device->ScopeAddress)) &&
                !_wcsicmp(Other->Names->Ids[BusQueryDeviceID], Names->Ids[BusQueryDeviceID]))
                Names->Number = Other->Names->Number + 1;
        }
    }
    Device->Names = Names;
}

NTSTATUS
LbpCopyNames(const BUS_NAMES *Names, BUS_QUERY_ID_TYPE Type, PULONG_PTR Information)
{
    WCHAR Number[12];
    PCWSTR Source;
    PWSTR Copy;
    ULONG Length;

    PAGED_CODE();
    if (Type > BusQueryInstanceID)
        return STATUS_NOT_SUPPORTED;
    Source = Names->Ids[Type];
    Length = Names->Length[Type];
    /* The name of its parent tells a device without a number apart, only its twins need one */
    if (Type == BusQueryInstanceID && !Names->Unique && Names->Number)
    {
        RtlStringCchPrintfW(Number, RTL_NUMBER_OF(Number), L"%lu", Names->Number);
        Source = Number;
        Length = (ULONG)wcslen(Number) + 1;
    }
    if (!*Source)
        return STATUS_NOT_SUPPORTED;
    Copy = ExAllocatePoolWithTag(PagedPool, Length * sizeof(WCHAR), BUS_TAG);
    if (!Copy)
        return STATUS_INSUFFICIENT_RESOURCES;
    RtlCopyMemory(Copy, Source, Length * sizeof(WCHAR));
    *Information = (ULONG_PTR)Copy;
    return STATUS_SUCCESS;
}

VOID
LbpNameProcessor(PDEVICE_OBJECT Physical)
{
    NTSTATUS Status;

    PAGED_CODE();
    if (!LbpProcessorIds || !LbpProcessorIds->FriendlyName[0])
        return;
    Status = IoSetDevicePropertyData(Physical, &DEVPKEY_Device_FriendlyName, LOCALE_NEUTRAL, 0, DEVPROP_TYPE_STRING,
                                     (ULONG)((wcslen(LbpProcessorIds->FriendlyName) + 1) * sizeof(WCHAR)), LbpProcessorIds->FriendlyName);
    if (!NT_SUCCESS(Status))
        DPRINT1("ACPI: a processor got no friendly name, 0x%08lx\n", Status);
}
