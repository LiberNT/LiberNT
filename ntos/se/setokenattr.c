/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The security attributes a token carries
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntoskrnl.h>
#define NDEBUG
#include <debug.h>

/* PRIVATE DATA ***************************************************************/

typedef struct _SEP_ATTRIBUTE_VALUE
{
    ULONG64 Number;
    PVOID Data;
    ULONG Length;
} SEP_ATTRIBUTE_VALUE, *PSEP_ATTRIBUTE_VALUE;

/* The layout Windows 11 26100 x64 was seen to use, in dumps taken by a test driver; the names are LiberNT's own */
typedef struct _SEP_SECURITY_ATTRIBUTE
{
    LIST_ENTRY Link;
    LIST_ENTRY WorkingLink;
    UNICODE_STRING Name;
    USHORT ValueType;
    USHORT Reserved;
    ULONG Flags;
    ULONG State;
    ULONG ValueCount;
    ULONG RemovedValueCount;
    LIST_ENTRY Values;
    ULONG WorkingValueCount;
    LIST_ENTRY WorkingValues;
} SEP_SECURITY_ATTRIBUTE, *PSEP_SECURITY_ATTRIBUTE;

typedef struct _SEP_SECURITY_ATTRIBUTE_VALUE
{
    LIST_ENTRY Link;
    LIST_ENTRY WorkingLink;
    ULONG State;
    union
    {
        ULONG64 Number;
        UNICODE_STRING Text;
        struct
        {
            ULONG64 Version;
            UNICODE_STRING Name;
        } Fqbn;
        CLAIM_SECURITY_ATTRIBUTE_OCTET_STRING_VALUE Octets;
    };
} SEP_SECURITY_ATTRIBUTE_VALUE, *PSEP_SECURITY_ATTRIBUTE_VALUE;

#define SEP_ATTRIBUTE_LAYOUT(Type, Field, Offset) \
    C_ASSERT(sizeof(PVOID) != sizeof(ULONG64) || FIELD_OFFSET(Type, Field) == (Offset))

SEP_ATTRIBUTE_LAYOUT(SEP_SECURITY_ATTRIBUTE, Link, 0x00);
SEP_ATTRIBUTE_LAYOUT(SEP_SECURITY_ATTRIBUTE, WorkingLink, 0x10);
SEP_ATTRIBUTE_LAYOUT(SEP_SECURITY_ATTRIBUTE, Name, 0x20);
SEP_ATTRIBUTE_LAYOUT(SEP_SECURITY_ATTRIBUTE, ValueType, 0x30);
SEP_ATTRIBUTE_LAYOUT(SEP_SECURITY_ATTRIBUTE, Reserved, 0x32);
SEP_ATTRIBUTE_LAYOUT(SEP_SECURITY_ATTRIBUTE, Flags, 0x34);
SEP_ATTRIBUTE_LAYOUT(SEP_SECURITY_ATTRIBUTE, State, 0x38);
SEP_ATTRIBUTE_LAYOUT(SEP_SECURITY_ATTRIBUTE, ValueCount, 0x3C);
SEP_ATTRIBUTE_LAYOUT(SEP_SECURITY_ATTRIBUTE, RemovedValueCount, 0x40);
SEP_ATTRIBUTE_LAYOUT(SEP_SECURITY_ATTRIBUTE, Values, 0x48);
SEP_ATTRIBUTE_LAYOUT(SEP_SECURITY_ATTRIBUTE, WorkingValueCount, 0x58);
SEP_ATTRIBUTE_LAYOUT(SEP_SECURITY_ATTRIBUTE, WorkingValues, 0x60);
C_ASSERT(sizeof(PVOID) != sizeof(ULONG64) || sizeof(SEP_SECURITY_ATTRIBUTE) == 0x70);

SEP_ATTRIBUTE_LAYOUT(SEP_SECURITY_ATTRIBUTE_VALUE, Link, 0x00);
SEP_ATTRIBUTE_LAYOUT(SEP_SECURITY_ATTRIBUTE_VALUE, WorkingLink, 0x10);
SEP_ATTRIBUTE_LAYOUT(SEP_SECURITY_ATTRIBUTE_VALUE, State, 0x20);
SEP_ATTRIBUTE_LAYOUT(SEP_SECURITY_ATTRIBUTE_VALUE, Number, 0x28);
SEP_ATTRIBUTE_LAYOUT(SEP_SECURITY_ATTRIBUTE_VALUE, Text, 0x28);
SEP_ATTRIBUTE_LAYOUT(SEP_SECURITY_ATTRIBUTE_VALUE, Fqbn.Version, 0x28);
SEP_ATTRIBUTE_LAYOUT(SEP_SECURITY_ATTRIBUTE_VALUE, Fqbn.Name, 0x30);
SEP_ATTRIBUTE_LAYOUT(SEP_SECURITY_ATTRIBUTE_VALUE, Octets.pValue, 0x28);
SEP_ATTRIBUTE_LAYOUT(SEP_SECURITY_ATTRIBUTE_VALUE, Octets.ValueLength, 0x30);
C_ASSERT(sizeof(PVOID) != sizeof(ULONG64) || sizeof(SEP_SECURITY_ATTRIBUTE_VALUE) == 0x40);

#define SEP_ATTRIBUTE_IN_TOKEN 0x1

typedef struct _SEP_ATTRIBUTE_CHANGE
{
    PSEP_SECURITY_ATTRIBUTE Attribute;
    ULONG Operation;
} SEP_ATTRIBUTE_CHANGE, *PSEP_ATTRIBUTE_CHANGE;

typedef struct _SEP_ATTRIBUTE_CHANGES
{
    ULONG Count;
    ULONG FirstOperation;
    SEP_ATTRIBUTE_CHANGE Changes[ANYSIZE_ARRAY];
} SEP_ATTRIBUTE_CHANGES, *PSEP_ATTRIBUTE_CHANGES;

typedef struct _SEP_TOKEN_ATTRIBUTE
{
    UNICODE_STRING Name;
    USHORT ValueType;
    USHORT Reserved;
    ULONG Flags;
    ULONG ValueCount;
    PVOID Values;
} SEP_TOKEN_ATTRIBUTE, *PSEP_TOKEN_ATTRIBUTE;

typedef struct _SEP_TOKEN_ATTRIBUTES
{
    USHORT Version;
    USHORT Reserved;
    ULONG AttributeCount;
    PSEP_TOKEN_ATTRIBUTE Attributes;
} SEP_TOKEN_ATTRIBUTES, *PSEP_TOKEN_ATTRIBUTES;

typedef struct _SEP_TOKEN_ATTRIBUTE_FQBN
{
    ULONG64 Version;
    UNICODE_STRING Name;
} SEP_TOKEN_ATTRIBUTE_FQBN, *PSEP_TOKEN_ATTRIBUTE_FQBN;

#define SEP_TOKEN_ATTRIBUTES_VERSION  1
#define SEP_ATTRIBUTE_COMPARE_IGNORE  0x0040
#define SEP_ATTRIBUTE_INVALID_FLAGS   0x0000FF00

#define SEP_ATTRIBUTES_NONE        0
#define SEP_ATTRIBUTES_REPLACE_ALL 1
#define SEP_ATTRIBUTES_ADD         2
#define SEP_ATTRIBUTES_DELETE      3
#define SEP_ATTRIBUTES_REPLACE     4

static const UNICODE_STRING SepProcUniqueName = RTL_CONSTANT_STRING(L"TSA://ProcUnique");
static const UNICODE_STRING SepNoAllPackagesName = RTL_CONSTANT_STRING(L"WIN://NOALLAPPPKG");
static const UNICODE_STRING SepSysAppIdName = RTL_CONSTANT_STRING(L"WIN://SYSAPPID");
static const UNICODE_STRING SepPackageName = RTL_CONSTANT_STRING(L"WIN://PKG");
static const UNICODE_STRING SepPackageHostIdName = RTL_CONSTANT_STRING(L"WIN://PKGHOSTID");

#define SEP_DESKTOP_APP_LEAVE_TREE 0x1
#define SEP_DESKTOP_APP_KEEP_TREE  0x2
#define SEP_DESKTOP_APP_OVERRIDE   0x4

#define SEP_PACKAGE_KEEP_TREE      0x20ULL

/* PRIVATE FUNCTIONS **********************************************************/

static
ULONG
SepAttributeValueSize(
    _In_ USHORT ValueType)
{
    switch (ValueType)
    {
        case CLAIM_SECURITY_ATTRIBUTE_TYPE_INT64:
        case CLAIM_SECURITY_ATTRIBUTE_TYPE_UINT64:
        case CLAIM_SECURITY_ATTRIBUTE_TYPE_BOOLEAN:
            return sizeof(ULONG64);

        case CLAIM_SECURITY_ATTRIBUTE_TYPE_STRING:
            return sizeof(UNICODE_STRING);

        case CLAIM_SECURITY_ATTRIBUTE_TYPE_FQBN:
            return sizeof(SEP_TOKEN_ATTRIBUTE_FQBN);

        case CLAIM_SECURITY_ATTRIBUTE_TYPE_SID:
        case CLAIM_SECURITY_ATTRIBUTE_TYPE_OCTET_STRING:
            return sizeof(CLAIM_SECURITY_ATTRIBUTE_OCTET_STRING_VALUE);

        default:
            return 0;
    }
}

static
ULONG
SepAttributeValueAlignment(
    _In_ USHORT ValueType)
{
    switch (ValueType)
    {
        case CLAIM_SECURITY_ATTRIBUTE_TYPE_STRING:
        case CLAIM_SECURITY_ATTRIBUTE_TYPE_SID:
        case CLAIM_SECURITY_ATTRIBUTE_TYPE_OCTET_STRING:
            return sizeof(PVOID);

        default:
            return sizeof(ULONG64);
    }
}

static
BOOLEAN
SepAttributeHoldsText(
    _In_ USHORT ValueType)
{
    return ValueType == CLAIM_SECURITY_ATTRIBUTE_TYPE_STRING ||
           ValueType == CLAIM_SECURITY_ATTRIBUTE_TYPE_FQBN;
}

static
BOOLEAN
SepEqualAttributeValues(
    _In_ USHORT ValueType,
    _In_ const SEP_ATTRIBUTE_VALUE *First,
    _In_ const SEP_ATTRIBUTE_VALUE *Second)
{
    UNICODE_STRING Left, Right;

    if (First->Number != Second->Number || First->Length != Second->Length) return FALSE;
    if (First->Length == 0) return TRUE;
    if (!SepAttributeHoldsText(ValueType)) return RtlEqualMemory(First->Data, Second->Data, First->Length);

    ASSERT(First->Length <= MAXUSHORT);
    Left.Buffer = First->Data;
    Left.Length = Left.MaximumLength = (USHORT)First->Length;
    Right.Buffer = Second->Data;
    Right.Length = Right.MaximumLength = (USHORT)Second->Length;
    return RtlEqualUnicodeString(&Left, &Right, TRUE);
}

static
VOID
SepLoadAttributeValue(
    _In_ USHORT ValueType,
    _In_ const SEP_SECURITY_ATTRIBUTE_VALUE *Entry,
    _Out_ PSEP_ATTRIBUTE_VALUE Value)
{
    RtlZeroMemory(Value, sizeof(*Value));

    switch (ValueType)
    {
        case CLAIM_SECURITY_ATTRIBUTE_TYPE_STRING:
            Value->Data = Entry->Text.Buffer;
            Value->Length = Entry->Text.Length;
            break;

        case CLAIM_SECURITY_ATTRIBUTE_TYPE_FQBN:
            Value->Number = Entry->Fqbn.Version;
            Value->Data = Entry->Fqbn.Name.Buffer;
            Value->Length = Entry->Fqbn.Name.Length;
            break;

        case CLAIM_SECURITY_ATTRIBUTE_TYPE_SID:
        case CLAIM_SECURITY_ATTRIBUTE_TYPE_OCTET_STRING:
            Value->Data = Entry->Octets.pValue;
            Value->Length = Entry->Octets.ValueLength;
            break;

        default:
            Value->Number = Entry->Number;
            break;
    }
}

static
VOID
SepStoreAttributeValue(
    _In_ USHORT ValueType,
    _In_ const SEP_ATTRIBUTE_VALUE *Value,
    _In_opt_ PVOID Data,
    _Out_ PSEP_SECURITY_ATTRIBUTE_VALUE Entry)
{
    ASSERT(!SepAttributeHoldsText(ValueType) || Value->Length <= MAXUSHORT);

    RtlZeroMemory(Entry, sizeof(*Entry));
    InitializeListHead(&Entry->WorkingLink);
    Entry->State = SEP_ATTRIBUTE_IN_TOKEN;

    switch (ValueType)
    {
        case CLAIM_SECURITY_ATTRIBUTE_TYPE_STRING:
            Entry->Text.Buffer = Data;
            Entry->Text.Length = Entry->Text.MaximumLength = (USHORT)Value->Length;
            break;

        case CLAIM_SECURITY_ATTRIBUTE_TYPE_FQBN:
            Entry->Fqbn.Version = Value->Number;
            Entry->Fqbn.Name.Buffer = Data;
            Entry->Fqbn.Name.Length = Entry->Fqbn.Name.MaximumLength = (USHORT)Value->Length;
            break;

        case CLAIM_SECURITY_ATTRIBUTE_TYPE_SID:
        case CLAIM_SECURITY_ATTRIBUTE_TYPE_OCTET_STRING:
            Entry->Octets.pValue = Data;
            Entry->Octets.ValueLength = Value->Length;
            break;

        default:
            Entry->Number = Value->Number;
            break;
    }
}

static
PSEP_SECURITY_ATTRIBUTE_VALUE
SepFindAttributeValue(
    _In_ PSEP_SECURITY_ATTRIBUTE Attribute,
    _In_ const SEP_ATTRIBUTE_VALUE *Wanted,
    _In_ const LIST_ENTRY *End)
{
    PSEP_SECURITY_ATTRIBUTE_VALUE Entry;
    SEP_ATTRIBUTE_VALUE Value;
    PLIST_ENTRY Link;

    for (Link = Attribute->Values.Flink; Link != End; Link = Link->Flink)
    {
        ASSERT(Link != &Attribute->Values);
        Entry = CONTAINING_RECORD(Link, SEP_SECURITY_ATTRIBUTE_VALUE, Link);
        SepLoadAttributeValue(Attribute->ValueType, Entry, &Value);
        if (SepEqualAttributeValues(Attribute->ValueType, &Value, Wanted)) return Entry;
    }

    return NULL;
}

static
PSEP_SECURITY_ATTRIBUTE
SepFindAttribute(
    _In_ PLIST_ENTRY List,
    _In_ PCUNICODE_STRING Name)
{
    PSEP_SECURITY_ATTRIBUTE Attribute;
    PLIST_ENTRY Link;

    for (Link = List->Flink; Link != List; Link = Link->Flink)
    {
        Attribute = CONTAINING_RECORD(Link, SEP_SECURITY_ATTRIBUTE, Link);
        if (RtlEqualUnicodeString(&Attribute->Name, Name, TRUE)) return Attribute;
    }

    return NULL;
}

static
VOID
SepFreeAttribute(
    _In_ PSEP_SECURITY_ATTRIBUTE Attribute)
{
    ExFreePoolWithTag(Attribute, TAG_SE_ATTRIBUTE);
}

static
VOID
SepEmptyAttributeList(
    _Inout_ PLIST_ENTRY List,
    _Inout_ PULONG Count)
{
    while (!IsListEmpty(List))
    {
        ASSERT(*Count != 0);
        SepFreeAttribute(CONTAINING_RECORD(RemoveHeadList(List), SEP_SECURITY_ATTRIBUTE, Link));
        (*Count)--;
    }

    ASSERT(*Count == 0);
}

/* The block is handed over before it is filled: a caller copying from user memory frees it when the copy faults */
static
NTSTATUS
SepMakeAttribute(
    _In_ PCUNICODE_STRING Name,
    _In_ USHORT ValueType,
    _In_ ULONG Flags,
    _In_opt_ PSEP_SECURITY_ATTRIBUTE First,
    _In_ ULONG Count,
    _In_reads_opt_(Count) const SEP_ATTRIBUTE_VALUE *Values,
    _Outptr_ PSEP_SECURITY_ATTRIBUTE *NewAttribute)
{
    PSEP_SECURITY_ATTRIBUTE_VALUE Entries;
    PSEP_SECURITY_ATTRIBUTE Attribute;
    PLIST_ENTRY Link = NULL;
    SEP_ATTRIBUTE_VALUE Value;
    SIZE_T NameSize = ALIGN_UP_BY((SIZE_T)Name->Length, sizeof(ULONG64));
    SIZE_T Size, Added;
    ULONG FirstCount = First != NULL ? First->ValueCount : 0;
    ULONG Total;
    PUCHAR Cursor;
    PVOID Data;
    ULONG i;

    PAGED_CODE();
    ASSERT(Name->Length != 0);
    ASSERT(First == NULL || First->ValueType == ValueType);

    *NewAttribute = NULL;

    if (!NT_SUCCESS(RtlULongAdd(FirstCount, Count, &Total)) ||
        !NT_SUCCESS(RtlSIZETMult(Total, sizeof(*Entries), &Size)) ||
        !NT_SUCCESS(RtlSIZETAdd(Size, sizeof(*Attribute) + NameSize, &Size)))
    {
        return STATUS_NO_MEMORY;
    }

    if (First != NULL) Link = First->Values.Flink;
    for (i = 0; i < Total; i++)
    {
        if (i < FirstCount)
        {
            SepLoadAttributeValue(ValueType, CONTAINING_RECORD(Link, SEP_SECURITY_ATTRIBUTE_VALUE, Link), &Value);
            Link = Link->Flink;
        }
        else
        {
            Value = Values[i - FirstCount];
        }

        if (!NT_SUCCESS(RtlSIZETAdd(Value.Length, sizeof(WCHAR) - 1, &Added)) ||
            !NT_SUCCESS(RtlSIZETAdd(Size, Added & ~(sizeof(WCHAR) - 1), &Size)))
        {
            return STATUS_NO_MEMORY;
        }
    }
    ASSERT(First == NULL || Link == &First->Values);

    Attribute = ExAllocatePoolWithTag(PagedPool, Size, TAG_SE_ATTRIBUTE);
    if (Attribute == NULL) return STATUS_NO_MEMORY;
    *NewAttribute = Attribute;

    RtlZeroMemory(Attribute, sizeof(*Attribute) + NameSize);
    Attribute->ValueType = ValueType;
    Attribute->Flags = Flags;
    Attribute->State = SEP_ATTRIBUTE_IN_TOKEN;
    InitializeListHead(&Attribute->Link);
    InitializeListHead(&Attribute->WorkingLink);
    InitializeListHead(&Attribute->Values);
    InitializeListHead(&Attribute->WorkingValues);

    Attribute->Name.Buffer = (PWCH)(Attribute + 1);
    Attribute->Name.Length = Name->Length;
    Attribute->Name.MaximumLength = Name->Length;
    RtlCopyMemory(Attribute->Name.Buffer, Name->Buffer, Name->Length);

    Entries = (PSEP_SECURITY_ATTRIBUTE_VALUE)((PUCHAR)(Attribute + 1) + NameSize);
    Cursor = (PUCHAR)(Entries + Total);

    if (First != NULL) Link = First->Values.Flink;
    for (i = 0; i < Total; i++)
    {
        if (i < FirstCount)
        {
            SepLoadAttributeValue(ValueType, CONTAINING_RECORD(Link, SEP_SECURITY_ATTRIBUTE_VALUE, Link), &Value);
            Link = Link->Flink;
        }
        else
        {
            Value = Values[i - FirstCount];
        }

        Data = NULL;
        if (Value.Length != 0)
        {
            Data = Cursor;
            RtlCopyMemory(Data, Value.Data, Value.Length);
            Cursor += ALIGN_UP_BY((SIZE_T)Value.Length, sizeof(WCHAR));
        }

        SepStoreAttributeValue(ValueType, &Value, Data, &Entries[i]);
        InsertTailList(&Attribute->Values, &Entries[i].Link);
        Attribute->ValueCount++;
    }

    ASSERT(Attribute->ValueCount == Total);
    ASSERT(Cursor == (PUCHAR)Attribute + Size);
    return STATUS_SUCCESS;
}

static
NTSTATUS
SepCopyAttributeList(
    _In_ PLIST_ENTRY Source,
    _Inout_ PLIST_ENTRY Target,
    _Inout_ PULONG Count)
{
    PSEP_SECURITY_ATTRIBUTE Attribute, Copy;
    PLIST_ENTRY Link;
    NTSTATUS Status;

    PAGED_CODE();
    ASSERT(IsListEmpty(Target));
    ASSERT(*Count == 0);

    for (Link = Source->Flink; Link != Source; Link = Link->Flink)
    {
        Attribute = CONTAINING_RECORD(Link, SEP_SECURITY_ATTRIBUTE, Link);
        Status = SepMakeAttribute(&Attribute->Name,
                                  Attribute->ValueType,
                                  Attribute->Flags,
                                  Attribute,
                                  0,
                                  NULL,
                                  &Copy);
        if (!NT_SUCCESS(Status))
        {
            SepEmptyAttributeList(Target, Count);
            return Status;
        }

        InsertTailList(Target, &Copy->Link);
        (*Count)++;
    }

    return STATUS_SUCCESS;
}

static
PAUTHZBASEP_SECURITY_ATTRIBUTES_INFORMATION
SepAllocateAttributes(VOID)
{
    PAUTHZBASEP_SECURITY_ATTRIBUTES_INFORMATION Information;

    Information = ExAllocatePoolWithTag(PagedPool, sizeof(*Information), TAG_SE_ATTRIBUTE);
    if (Information == NULL) return NULL;

    Information->SecurityAttributeCount = 0;
    Information->WorkingSecurityAttributeCount = 0;
    InitializeListHead(&Information->SecurityAttributesList);
    InitializeListHead(&Information->WorkingSecurityAttributesList);
    return Information;
}

static
NTSTATUS
SepMakeProcUnique(
    _In_ ULONG Flags,
    _Outptr_ PSEP_SECURITY_ATTRIBUTE *Attribute)
{
    SEP_ATTRIBUTE_VALUE Values[2];
    LUID Unique;

    ExAllocateLocallyUniqueId(&Unique);
    RtlZeroMemory(Values, sizeof(Values));
    Values[0].Number = (ULONG)Unique.HighPart;
    Values[1].Number = Unique.LowPart;

    return SepMakeAttribute(&SepProcUniqueName,
                            CLAIM_SECURITY_ATTRIBUTE_TYPE_UINT64,
                            Flags,
                            NULL,
                            RTL_NUMBER_OF(Values),
                            Values,
                            Attribute);
}

/* The caller's memory may change or fault at any time, so every length is read once and only the copy is used */
static
NTSTATUS
SepCaptureAttributeText(
    _In_ const UNICODE_STRING *Source,
    _In_ KPROCESSOR_MODE Mode,
    _Out_ PUNICODE_STRING Text)
{
    *Text = *Source;
    if (Text->Length == 0 || Text->MaximumLength == 0) return STATUS_INVALID_PARAMETER;
    if (Mode != KernelMode) ProbeForRead(Text->Buffer, Text->Length, sizeof(WCHAR));
    return STATUS_SUCCESS;
}

static
NTSTATUS
SepCaptureAttributeValue(
    _In_ USHORT ValueType,
    _In_ const VOID *Source,
    _In_ KPROCESSOR_MODE Mode,
    _Out_ PSEP_ATTRIBUTE_VALUE Value)
{
    CLAIM_SECURITY_ATTRIBUTE_OCTET_STRING_VALUE Octets;
    UNICODE_STRING Text;
    NTSTATUS Status;

    RtlZeroMemory(Value, sizeof(*Value));

    switch (ValueType)
    {
        case CLAIM_SECURITY_ATTRIBUTE_TYPE_STRING:
            Status = SepCaptureAttributeText(Source, Mode, &Text);
            if (!NT_SUCCESS(Status)) return Status;
            Value->Data = Text.Buffer;
            Value->Length = Text.Length;
            return STATUS_SUCCESS;

        case CLAIM_SECURITY_ATTRIBUTE_TYPE_FQBN:
            RtlCopyMemory(&Value->Number, Source, sizeof(Value->Number));
            Status = SepCaptureAttributeText(&((const SEP_TOKEN_ATTRIBUTE_FQBN *)Source)->Name, Mode, &Text);
            if (!NT_SUCCESS(Status)) return Status;
            Value->Data = Text.Buffer;
            Value->Length = Text.Length;
            return STATUS_SUCCESS;

        case CLAIM_SECURITY_ATTRIBUTE_TYPE_SID:
        case CLAIM_SECURITY_ATTRIBUTE_TYPE_OCTET_STRING:
            RtlCopyMemory(&Octets, Source, sizeof(Octets));
            if (Octets.ValueLength == 0) return STATUS_INVALID_PARAMETER;
            if (Mode != KernelMode) ProbeForRead(Octets.pValue, Octets.ValueLength, sizeof(UCHAR));
            Value->Data = Octets.pValue;
            Value->Length = Octets.ValueLength;
            return STATUS_SUCCESS;

        default:
            RtlCopyMemory(&Value->Number, Source, sizeof(Value->Number));
            return STATUS_SUCCESS;
    }
}

/* Called inside an exception handler: the caller frees Values when this returns or faults */
static
NTSTATUS
SepCaptureAttribute(
    _In_ const SEP_TOKEN_ATTRIBUTE *Source,
    _In_ KPROCESSOR_MODE Mode,
    _Inout_ PSEP_ATTRIBUTE_VALUE *Values,
    _Outptr_ PSEP_SECURITY_ATTRIBUTE *NewAttribute)
{
    SEP_TOKEN_ATTRIBUTE Given = *Source;
    ULONG ValueSize = SepAttributeValueSize(Given.ValueType);
    UNICODE_STRING Name;
    NTSTATUS Status;
    SIZE_T Size;
    ULONG i;

    Status = SepCaptureAttributeText(&Given.Name, Mode, &Name);
    if (!NT_SUCCESS(Status)) return Status;

    if (Given.ValueCount != 0)
    {
        if (ValueSize == 0) return STATUS_NOT_SUPPORTED;

        if (!NT_SUCCESS(RtlSIZETMult(Given.ValueCount, ValueSize, &Size))) return STATUS_NO_MEMORY;
        if (Mode != KernelMode) ProbeForRead(Given.Values, Size, sizeof(ULONG));

        if (!NT_SUCCESS(RtlSIZETMult(Given.ValueCount, sizeof(**Values), &Size))) return STATUS_NO_MEMORY;
        *Values = ExAllocatePoolWithTag(PagedPool, Size, TAG_SE_ATTRIBUTE);
        if (*Values == NULL) return STATUS_NO_MEMORY;

        for (i = 0; i < Given.ValueCount; i++)
        {
            Status = SepCaptureAttributeValue(Given.ValueType,
                                              (const UCHAR *)Given.Values + (SIZE_T)i * ValueSize,
                                              Mode,
                                              &(*Values)[i]);
            if (!NT_SUCCESS(Status)) return Status;
        }
    }

    Status = SepMakeAttribute(&Name, Given.ValueType, Given.Flags, NULL, Given.ValueCount, *Values, NewAttribute);
    if (NT_SUCCESS(Status)) (*NewAttribute)->Reserved = Given.Reserved;
    return Status;
}

static
VOID
SepFreeAttributeChanges(
    _In_ PSEP_ATTRIBUTE_CHANGES Changes)
{
    ULONG i;

    for (i = 0; i < Changes->Count; i++)
        if (Changes->Changes[i].Attribute != NULL) SepFreeAttribute(Changes->Changes[i].Attribute);

    ExFreePoolWithTag(Changes, TAG_SE_ATTRIBUTE);
}

static
NTSTATUS
SepCaptureAttributeChanges(
    _In_opt_ const SEP_TOKEN_ATTRIBUTES *Source,
    _In_opt_ const ULONG *Operations,
    _In_ KPROCESSOR_MODE Mode,
    _Outptr_ PSEP_ATTRIBUTE_CHANGES *NewChanges)
{
    PSEP_ATTRIBUTE_CHANGES volatile Changes = NULL;
    PSEP_ATTRIBUTE_VALUE Values = NULL;
    SEP_TOKEN_ATTRIBUTES Given;
    NTSTATUS Status = STATUS_SUCCESS;
    SIZE_T Size;
    ULONG i;

    PAGED_CODE();

    *NewChanges = NULL;

    _SEH2_TRY
    {
        RtlZeroMemory(&Given, sizeof(Given));
        Given.Version = SEP_TOKEN_ATTRIBUTES_VERSION;
        if (Source != NULL)
        {
            if (Mode != KernelMode) ProbeForRead(Source, sizeof(*Source), sizeof(ULONG));
            Given = *Source;
        }

        if (Given.Version != SEP_TOKEN_ATTRIBUTES_VERSION || Given.Reserved != 0)
        {
            Status = STATUS_INVALID_PARAMETER;
            _SEH2_LEAVE;
        }

        if (!NT_SUCCESS(RtlSIZETMult(Given.AttributeCount, sizeof(SEP_TOKEN_ATTRIBUTE), &Size)))
        {
            Status = STATUS_NO_MEMORY;
            _SEH2_LEAVE;
        }

        if (Mode != KernelMode)
        {
            ProbeForRead(Given.Attributes, Size, sizeof(ULONG));
            ProbeForRead(Operations, max(Given.AttributeCount, 1) * (SIZE_T)sizeof(ULONG), sizeof(ULONG));
        }

        if (!NT_SUCCESS(RtlSIZETMult(Given.AttributeCount, sizeof(SEP_ATTRIBUTE_CHANGE), &Size)) ||
            !NT_SUCCESS(RtlSIZETAdd(Size, sizeof(*Changes), &Size)))
        {
            Status = STATUS_NO_MEMORY;
            _SEH2_LEAVE;
        }

        Changes = ExAllocatePoolZero(PagedPool, Size, TAG_SE_ATTRIBUTE);
        if (Changes == NULL)
        {
            Status = STATUS_NO_MEMORY;
            _SEH2_LEAVE;
        }

        Changes->FirstOperation = Operations != NULL ? Operations[0] : SEP_ATTRIBUTES_REPLACE_ALL;
        Changes->Count = Given.AttributeCount;

        for (i = 0; i < Given.AttributeCount && NT_SUCCESS(Status); i++)
        {
            Changes->Changes[i].Operation = i == 0 || Operations == NULL ? Changes->FirstOperation : Operations[i];
            Status = SepCaptureAttribute(&Given.Attributes[i], Mode, &Values, &Changes->Changes[i].Attribute);
            if (Values != NULL) ExFreePoolWithTag(Values, TAG_SE_ATTRIBUTE);
            Values = NULL;
        }
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;

    if (Values != NULL) ExFreePoolWithTag(Values, TAG_SE_ATTRIBUTE);

    if (!NT_SUCCESS(Status))
    {
        if (Changes != NULL) SepFreeAttributeChanges(Changes);
        return Status;
    }

    *NewChanges = Changes;
    return STATUS_SUCCESS;
}

static
NTSTATUS
SepCheckAttributeValues(
    _In_ PSEP_SECURITY_ATTRIBUTE Attribute)
{
    PSEP_SECURITY_ATTRIBUTE_VALUE Entry;
    SEP_ATTRIBUTE_VALUE Value;
    PLIST_ENTRY Link;

    for (Link = Attribute->Values.Flink; Link != &Attribute->Values; Link = Link->Flink)
    {
        Entry = CONTAINING_RECORD(Link, SEP_SECURITY_ATTRIBUTE_VALUE, Link);
        SepLoadAttributeValue(Attribute->ValueType, Entry, &Value);

        if (Attribute->ValueType == CLAIM_SECURITY_ATTRIBUTE_TYPE_BOOLEAN && Value.Number > 1)
            return STATUS_INVALID_PARAMETER;

        if (SepFindAttributeValue(Attribute, &Value, Link) != NULL)
            return STATUS_OBJECT_NAME_COLLISION;
    }

    return STATUS_SUCCESS;
}

static
VOID
SepPlaceAttribute(
    _Inout_ PAUTHZBASEP_SECURITY_ATTRIBUTES_INFORMATION Information,
    _In_opt_ PSEP_SECURITY_ATTRIBUTE Existing,
    _In_ PSEP_SECURITY_ATTRIBUTE Attribute)
{
    if (Existing == NULL)
    {
        InsertTailList(&Information->WorkingSecurityAttributesList, &Attribute->Link);
        Information->WorkingSecurityAttributeCount++;
        return;
    }

    InsertTailList(&Existing->Link, &Attribute->Link);
    RemoveEntryList(&Existing->Link);
    SepFreeAttribute(Existing);
}

static
VOID
SepDropWorkingAttribute(
    _Inout_ PAUTHZBASEP_SECURITY_ATTRIBUTES_INFORMATION Information,
    _In_ PSEP_SECURITY_ATTRIBUTE Attribute)
{
    ASSERT(Information->WorkingSecurityAttributeCount != 0);
    RemoveEntryList(&Attribute->Link);
    Information->WorkingSecurityAttributeCount--;
    SepFreeAttribute(Attribute);
}

/* An attribute keeps the name and the flags it was first given; later changes only touch its values */
static
NTSTATUS
SepPutWorkingAttribute(
    _Inout_ PAUTHZBASEP_SECURITY_ATTRIBUTES_INFORMATION Information,
    _In_ PSEP_SECURITY_ATTRIBUTE Change,
    _In_ BOOLEAN KeepValues)
{
    PSEP_SECURITY_ATTRIBUTE Existing, Attribute;
    PSEP_ATTRIBUTE_VALUE Values = NULL;
    PLIST_ENTRY Link;
    NTSTATUS Status;
    SIZE_T Size;
    ULONG i = 0;

    Existing = SepFindAttribute(&Information->WorkingSecurityAttributesList, &Change->Name);
    if (Existing != NULL && Existing->ValueType != Change->ValueType) return STATUS_INVALID_PARAMETER;

    Status = SepCheckAttributeValues(Change);
    if (!NT_SUCCESS(Status)) return Status;

    ASSERT(Change->ValueCount != 0);
    if (!NT_SUCCESS(RtlSIZETMult(Change->ValueCount, sizeof(*Values), &Size))) return STATUS_NO_MEMORY;
    Values = ExAllocatePoolWithTag(PagedPool, Size, TAG_SE_ATTRIBUTE);
    if (Values == NULL) return STATUS_NO_MEMORY;

    for (Link = Change->Values.Flink; Link != &Change->Values; Link = Link->Flink, i++)
    {
        ASSERT(i < Change->ValueCount);
        SepLoadAttributeValue(Change->ValueType, CONTAINING_RECORD(Link, SEP_SECURITY_ATTRIBUTE_VALUE, Link), &Values[i]);

        if (Existing != NULL && KeepValues &&
            SepFindAttributeValue(Existing, &Values[i], &Existing->Values) != NULL)
        {
            ExFreePoolWithTag(Values, TAG_SE_ATTRIBUTE);
            return STATUS_OBJECT_NAME_COLLISION;
        }
    }
    ASSERT(i == Change->ValueCount);

    Status = SepMakeAttribute(Existing != NULL ? &Existing->Name : &Change->Name,
                              Change->ValueType,
                              Existing != NULL ? Existing->Flags : Change->Flags,
                              KeepValues ? Existing : NULL,
                              Change->ValueCount,
                              Values,
                              &Attribute);
    ExFreePoolWithTag(Values, TAG_SE_ATTRIBUTE);
    if (NT_SUCCESS(Status)) SepPlaceAttribute(Information, Existing, Attribute);
    return Status;
}

static
NTSTATUS
SepDeleteWorkingValues(
    _Inout_ PAUTHZBASEP_SECURITY_ATTRIBUTES_INFORMATION Information,
    _In_ PSEP_SECURITY_ATTRIBUTE Change)
{
    PSEP_SECURITY_ATTRIBUTE_VALUE Found;
    PSEP_SECURITY_ATTRIBUTE Existing;
    SEP_ATTRIBUTE_VALUE Value;
    PLIST_ENTRY Link;

    Existing = SepFindAttribute(&Information->WorkingSecurityAttributesList, &Change->Name);
    if (Existing == NULL) return STATUS_NOT_FOUND;
    if (Existing->ValueType != Change->ValueType) return STATUS_INVALID_PARAMETER;

    for (Link = Change->Values.Flink; Link != &Change->Values; Link = Link->Flink)
    {
        SepLoadAttributeValue(Change->ValueType, CONTAINING_RECORD(Link, SEP_SECURITY_ATTRIBUTE_VALUE, Link), &Value);
        Found = SepFindAttributeValue(Existing, &Value, &Existing->Values);
        if (Found == NULL) return STATUS_NOT_FOUND;

        ASSERT(Existing->ValueCount != 0);
        RemoveEntryList(&Found->Link);
        Existing->ValueCount--;
    }

    if (Change->ValueCount == 0 || Existing->ValueCount == 0) SepDropWorkingAttribute(Information, Existing);
    return STATUS_SUCCESS;
}

static
NTSTATUS
SepApplyAttributeChange(
    _Inout_ PAUTHZBASEP_SECURITY_ATTRIBUTES_INFORMATION Information,
    _In_ const SEP_ATTRIBUTE_CHANGE *Change,
    _In_ BOOLEAN ReplaceAll)
{
    PSEP_SECURITY_ATTRIBUTE Attribute = Change->Attribute;
    PSEP_SECURITY_ATTRIBUTE Existing;

    if (Attribute->Reserved != 0 || (Attribute->Flags & SEP_ATTRIBUTE_INVALID_FLAGS))
        return STATUS_INVALID_PARAMETER;

    if (ReplaceAll)
    {
        if (Attribute->ValueCount == 0) return STATUS_INVALID_PARAMETER;
        Existing = SepFindAttribute(&Information->WorkingSecurityAttributesList, &Attribute->Name);
        if (Existing != NULL && Existing->ValueType != Attribute->ValueType) return STATUS_INVALID_PARAMETER;
        if (Existing != NULL) SepDropWorkingAttribute(Information, Existing);

        /* Even when all goes away, an attribute may not come back as another type */
        Existing = SepFindAttribute(&Information->SecurityAttributesList, &Attribute->Name);
        if (Existing != NULL && Existing->ValueType != Attribute->ValueType) return STATUS_INVALID_PARAMETER;
        return SepPutWorkingAttribute(Information, Attribute, FALSE);
    }

    switch (Change->Operation)
    {
        case SEP_ATTRIBUTES_NONE:
            return STATUS_SUCCESS;

        case SEP_ATTRIBUTES_ADD:
            if (Attribute->ValueCount == 0) return STATUS_INVALID_PARAMETER;
            return SepPutWorkingAttribute(Information, Attribute, TRUE);

        case SEP_ATTRIBUTES_DELETE:
            return SepDeleteWorkingValues(Information, Attribute);

        case SEP_ATTRIBUTES_REPLACE:
            if (Attribute->ValueCount != 0) return SepPutWorkingAttribute(Information, Attribute, FALSE);
            Existing = SepFindAttribute(&Information->WorkingSecurityAttributesList, &Attribute->Name);
            if (Existing != NULL) SepDropWorkingAttribute(Information, Existing);
            return STATUS_SUCCESS;

        default:
            return STATUS_INVALID_PARAMETER;
    }
}

static
NTSTATUS
SepApplyAttributeChanges(
    _Inout_ PAUTHZBASEP_SECURITY_ATTRIBUTES_INFORMATION Information,
    _In_ const SEP_ATTRIBUTE_CHANGES *Changes)
{
    BOOLEAN ReplaceAll = Changes->FirstOperation == SEP_ATTRIBUTES_REPLACE_ALL;
    NTSTATUS Status = STATUS_SUCCESS;
    ULONG i;

    PAGED_CODE();
    ASSERT(Information->WorkingSecurityAttributeCount == 0);
    ASSERT(IsListEmpty(&Information->WorkingSecurityAttributesList));

    if (!ReplaceAll)
    {
        if (Changes->Count == 0) return STATUS_INVALID_PARAMETER;

        Status = SepCopyAttributeList(&Information->SecurityAttributesList,
                                      &Information->WorkingSecurityAttributesList,
                                      &Information->WorkingSecurityAttributeCount);
        ASSERT(!NT_SUCCESS(Status) || Information->WorkingSecurityAttributeCount == Information->SecurityAttributeCount);
    }

    for (i = 0; i < Changes->Count && NT_SUCCESS(Status); i++)
        Status = SepApplyAttributeChange(Information, &Changes->Changes[i], ReplaceAll);

    if (NT_SUCCESS(Status))
    {
        SepEmptyAttributeList(&Information->SecurityAttributesList, &Information->SecurityAttributeCount);
        while (!IsListEmpty(&Information->WorkingSecurityAttributesList))
        {
            InsertTailList(&Information->SecurityAttributesList,
                           RemoveHeadList(&Information->WorkingSecurityAttributesList));
        }
        Information->SecurityAttributeCount = Information->WorkingSecurityAttributeCount;
        Information->WorkingSecurityAttributeCount = 0;
    }

    SepEmptyAttributeList(&Information->WorkingSecurityAttributesList, &Information->WorkingSecurityAttributeCount);
    return Status;
}

static
PVOID
SepReserveAnswer(
    _In_opt_ PVOID Buffer,
    _Inout_ PSIZE_T Offset,
    _In_ SIZE_T Size,
    _In_ SIZE_T Alignment)
{
    SIZE_T Start = ALIGN_UP_BY(*Offset, Alignment);

    *Offset = Start + Size;
    return Buffer != NULL ? (PUCHAR)Buffer + Start : NULL;
}

static
PVOID
SepAnswerAddress(
    _In_ PVOID Buffer,
    _In_ ULONG_PTR Placed,
    _In_ PVOID Spot)
{
    return (PVOID)(Placed + (ULONG_PTR)((PUCHAR)Spot - (PUCHAR)Buffer));
}

static
VOID
SepAnswerAttribute(
    _In_ PSEP_SECURITY_ATTRIBUTE Attribute,
    _In_opt_ PVOID Buffer,
    _In_ ULONG_PTR Placed,
    _Inout_ PSIZE_T Offset,
    _Out_opt_ PSEP_TOKEN_ATTRIBUTE Answer)
{
    PCLAIM_SECURITY_ATTRIBUTE_OCTET_STRING_VALUE Octets;
    SEP_ATTRIBUTE_VALUE Value;
    PLIST_ENTRY Link = Attribute->Values.Flink;
    ULONG ValueSize = SepAttributeValueSize(Attribute->ValueType);
    BOOLEAN Text = SepAttributeHoldsText(Attribute->ValueType);
    PUNICODE_STRING String;
    PUCHAR Values;
    PVOID Data;
    ULONG i;

    ASSERT(ValueSize != 0);
    ASSERT(Attribute->ValueCount != 0);

    Data = SepReserveAnswer(Buffer, Offset, Attribute->Name.Length, sizeof(WCHAR));
    Values = SepReserveAnswer(Buffer,
                              Offset,
                              (SIZE_T)Attribute->ValueCount * ValueSize,
                              SepAttributeValueAlignment(Attribute->ValueType));

    if (Buffer != NULL)
    {
        RtlCopyMemory(Data, Attribute->Name.Buffer, Attribute->Name.Length);
        Answer->Name.Length = Attribute->Name.Length;
        Answer->Name.MaximumLength = Attribute->Name.Length;
        Answer->Name.Buffer = SepAnswerAddress(Buffer, Placed, Data);
        Answer->ValueType = Attribute->ValueType;
        Answer->Flags = Attribute->Flags;
        Answer->ValueCount = Attribute->ValueCount;
        Answer->Values = SepAnswerAddress(Buffer, Placed, Values);
    }

    for (i = 0; i < Attribute->ValueCount; i++)
    {
        ASSERT(Link != &Attribute->Values);
        SepLoadAttributeValue(Attribute->ValueType, CONTAINING_RECORD(Link, SEP_SECURITY_ATTRIBUTE_VALUE, Link), &Value);
        Link = Link->Flink;
        Data = NULL;
        if (Value.Length != 0)
            Data = SepReserveAnswer(Buffer, Offset, Value.Length, Text ? sizeof(WCHAR) : sizeof(UCHAR));
        if (Buffer == NULL) continue;

        if (Data != NULL)
        {
            RtlCopyMemory(Data, Value.Data, Value.Length);
            Data = SepAnswerAddress(Buffer, Placed, Data);
        }

        switch (Attribute->ValueType)
        {
            case CLAIM_SECURITY_ATTRIBUTE_TYPE_STRING:
            case CLAIM_SECURITY_ATTRIBUTE_TYPE_FQBN:
                String = (PUNICODE_STRING)(Values + (SIZE_T)i * ValueSize);
                if (Attribute->ValueType == CLAIM_SECURITY_ATTRIBUTE_TYPE_FQBN)
                {
                    ((PSEP_TOKEN_ATTRIBUTE_FQBN)Values)[i].Version = Value.Number;
                    String = &((PSEP_TOKEN_ATTRIBUTE_FQBN)Values)[i].Name;
                }
                String->Length = (USHORT)Value.Length;
                String->MaximumLength = (USHORT)Value.Length;
                String->Buffer = Data;
                break;

            case CLAIM_SECURITY_ATTRIBUTE_TYPE_SID:
            case CLAIM_SECURITY_ATTRIBUTE_TYPE_OCTET_STRING:
                Octets = (PCLAIM_SECURITY_ATTRIBUTE_OCTET_STRING_VALUE)Values + i;
                Octets->pValue = Data;
                Octets->ValueLength = Value.Length;
                break;

            default:
                ((PULONG64)Values)[i] = Value.Number;
                break;
        }
    }
}

static
BOOLEAN
SepAttributesWithin(
    _In_ PLIST_ENTRY List,
    _In_ PLIST_ENTRY Other)
{
    PSEP_SECURITY_ATTRIBUTE Attribute, Held;
    PLIST_ENTRY Link, ValueLink;
    SEP_ATTRIBUTE_VALUE Value;

    for (Link = List->Flink; Link != List; Link = Link->Flink)
    {
        Attribute = CONTAINING_RECORD(Link, SEP_SECURITY_ATTRIBUTE, Link);
        if (Attribute->Flags & SEP_ATTRIBUTE_COMPARE_IGNORE) continue;

        Held = SepFindAttribute(Other, &Attribute->Name);
        if (Held == NULL ||
            Held->ValueType != Attribute->ValueType ||
            Held->Flags != Attribute->Flags ||
            Held->ValueCount != Attribute->ValueCount)
        {
            return FALSE;
        }

        for (ValueLink = Attribute->Values.Flink; ValueLink != &Attribute->Values; ValueLink = ValueLink->Flink)
        {
            SepLoadAttributeValue(Attribute->ValueType,
                                  CONTAINING_RECORD(ValueLink, SEP_SECURITY_ATTRIBUTE_VALUE, Link),
                                  &Value);
            if (SepFindAttributeValue(Held, &Value, &Held->Values) == NULL) return FALSE;
        }
    }

    return TRUE;
}

/* PUBLIC FUNCTIONS ***********************************************************/

VOID
SepFreeSecurityAttributes(
    _In_ PAUTHZBASEP_SECURITY_ATTRIBUTES_INFORMATION Information)
{
    PAGED_CODE();
    ASSERT(Information->WorkingSecurityAttributeCount == 0);
    ASSERT(IsListEmpty(&Information->WorkingSecurityAttributesList));

    SepEmptyAttributeList(&Information->SecurityAttributesList, &Information->SecurityAttributeCount);
    ExFreePoolWithTag(Information, TAG_SE_ATTRIBUTE);
}

NTSTATUS
SepMakeSecurityAttributes(
    _In_opt_ PAUTHZBASEP_SECURITY_ATTRIBUTES_INFORMATION Source,
    _Outptr_ PAUTHZBASEP_SECURITY_ATTRIBUTES_INFORMATION *NewInformation)
{
    PAUTHZBASEP_SECURITY_ATTRIBUTES_INFORMATION Information;
    PSEP_SECURITY_ATTRIBUTE ProcUnique;
    NTSTATUS Status;

    PAGED_CODE();

    *NewInformation = NULL;

    Information = SepAllocateAttributes();
    if (Information == NULL) return STATUS_INSUFFICIENT_RESOURCES;

    if (Source != NULL)
    {
        Status = SepCopyAttributeList(&Source->SecurityAttributesList,
                                      &Information->SecurityAttributesList,
                                      &Information->SecurityAttributeCount);
        ASSERT(!NT_SUCCESS(Status) || Information->SecurityAttributeCount == Source->SecurityAttributeCount);
    }
    else
    {
        Status = SepMakeProcUnique(CLAIM_SECURITY_ATTRIBUTE_NON_INHERITABLE | SEP_ATTRIBUTE_COMPARE_IGNORE, &ProcUnique);
        if (NT_SUCCESS(Status))
        {
            InsertTailList(&Information->SecurityAttributesList, &ProcUnique->Link);
            Information->SecurityAttributeCount++;
        }
    }

    if (!NT_SUCCESS(Status))
    {
        SepFreeSecurityAttributes(Information);
        return Status;
    }

    *NewInformation = Information;
    return STATUS_SUCCESS;
}

NTSTATUS
SepInheritSecurityAttributes(
    _Inout_ PTOKEN Token)
{
    PAUTHZBASEP_SECURITY_ATTRIBUTES_INFORMATION Information = Token->pSecurityAttributes;
    PSEP_SECURITY_ATTRIBUTE Attribute, ProcUnique;
    PLIST_ENTRY Link, Next;
    NTSTATUS Status;

    PAGED_CODE();
    ASSERT(Information != NULL);
    ASSERT(Token->TokenType == TokenPrimary);

    for (Link = Information->SecurityAttributesList.Flink; Link != &Information->SecurityAttributesList; Link = Next)
    {
        Next = Link->Flink;
        Attribute = CONTAINING_RECORD(Link, SEP_SECURITY_ATTRIBUTE, Link);
        if (!(Attribute->Flags & CLAIM_SECURITY_ATTRIBUTE_NON_INHERITABLE)) continue;

        ASSERT(Information->SecurityAttributeCount != 0);
        RemoveEntryList(Link);
        Information->SecurityAttributeCount--;
        SepFreeAttribute(Attribute);
    }

    Attribute = SepFindAttribute(&Information->SecurityAttributesList, &SepProcUniqueName);
    Status = SepMakeProcUnique(Attribute != NULL ?
                                   Attribute->Flags :
                                   CLAIM_SECURITY_ATTRIBUTE_NON_INHERITABLE | SEP_ATTRIBUTE_COMPARE_IGNORE,
                               &ProcUnique);
    if (!NT_SUCCESS(Status)) return Status;

    if (Attribute != NULL)
    {
        InsertTailList(&Attribute->Link, &ProcUnique->Link);
        RemoveEntryList(&Attribute->Link);
        SepFreeAttribute(Attribute);
        return STATUS_SUCCESS;
    }

    InsertTailList(&Information->SecurityAttributesList, &ProcUnique->Link);
    Information->SecurityAttributeCount++;
    return STATUS_SUCCESS;
}

/* Access checks hold the subject context lock, which does not keep a token from changing */
BOOLEAN
SepQueryProcUnique(
    _In_ PTOKEN Token,
    _Out_writes_(2) PULONG64 Numbers)
{
    PSEP_SECURITY_ATTRIBUTE Attribute;
    PLIST_ENTRY Link;
    BOOLEAN Found;

    PAGED_CODE();

    Numbers[0] = 0;
    Numbers[1] = 0;

    ASSERT(!ExIsResourceAcquiredSharedLite(Token->TokenLock));
    SepAcquireTokenLockShared(Token);
    ASSERT(Token->pSecurityAttributes != NULL);
    Attribute = SepFindAttribute(&Token->pSecurityAttributes->SecurityAttributesList, &SepProcUniqueName);
    Found = Attribute != NULL &&
            Attribute->ValueType == CLAIM_SECURITY_ATTRIBUTE_TYPE_UINT64 &&
            Attribute->ValueCount == 2;
    if (Found)
    {
        Link = Attribute->Values.Flink;
        Numbers[0] = CONTAINING_RECORD(Link, SEP_SECURITY_ATTRIBUTE_VALUE, Link)->Number;
        Numbers[1] = CONTAINING_RECORD(Link->Flink, SEP_SECURITY_ATTRIBUTE_VALUE, Link)->Number;
    }
    SepReleaseTokenLock(Token);

    return Found;
}

/* A low box answers to every package unless this attribute says otherwise; its type, its flags and its other values do not count */
BOOLEAN
SepAnswersToAllPackages(
    _In_ PTOKEN Token)
{
    PSEP_SECURITY_ATTRIBUTE Attribute;
    SEP_ATTRIBUTE_VALUE Value;

    PAGED_CODE();
    ASSERT(ExIsResourceAcquiredSharedLite(Token->TokenLock));
    ASSERT(Token->Package != NULL);
    ASSERT(Token->pSecurityAttributes != NULL);

    Attribute = SepFindAttribute(&Token->pSecurityAttributes->SecurityAttributesList, &SepNoAllPackagesName);
    if (Attribute == NULL) return TRUE;

    ASSERT(Attribute->ValueCount != 0);
    SepLoadAttributeValue(Attribute->ValueType,
                          CONTAINING_RECORD(Attribute->Values.Flink, SEP_SECURITY_ATTRIBUTE_VALUE, Link),
                          &Value);
    return Value.Number == 0 &&
           (Value.Length == 0 || Attribute->ValueType == CLAIM_SECURITY_ATTRIBUTE_TYPE_FQBN);
}

/* A package that opted out of every-package entries answers only to its own name, its capabilities and every restricted package */
NTSTATUS
SepMarkLessPrivilegedAppContainer(
    _Inout_ PTOKEN Token)
{
    SEP_ATTRIBUTE_VALUE Value = {1, NULL, 0};
    SEP_ATTRIBUTE_CHANGES Changes = {1, SEP_ATTRIBUTES_REPLACE, {{NULL, SEP_ATTRIBUTES_REPLACE}}};
    NTSTATUS Status;

    PAGED_CODE();

    if (Token->Package == NULL) return STATUS_SUCCESS;

    Status = SepMakeAttribute(&SepNoAllPackagesName,
                              CLAIM_SECURITY_ATTRIBUTE_TYPE_UINT64,
                              0,
                              NULL,
                              1,
                              &Value,
                              &Changes.Changes[0].Attribute);
    if (!NT_SUCCESS(Status)) return Status;

    SepAcquireTokenLockExclusive(Token);
    ASSERT(ExIsResourceAcquiredExclusiveLite(Token->TokenLock));
    ASSERT(Token->pSecurityAttributes != NULL);
    Status = SepApplyAttributeChanges(Token->pSecurityAttributes, &Changes);
    ASSERT(!NT_SUCCESS(Status) || !SepAnswersToAllPackages(Token));
    ExAllocateLocallyUniqueId(&Token->ModifiedId);
    SepReleaseTokenLock(Token);

    SepFreeAttribute(Changes.Changes[0].Attribute);
    return Status;
}

BOOLEAN
SepSecurityAttributesMatch(
    _In_ PTOKEN First,
    _In_ PTOKEN Second)
{
    PAGED_CODE();
    ASSERT(ExIsResourceAcquiredSharedLite(First->TokenLock));
    ASSERT(ExIsResourceAcquiredSharedLite(Second->TokenLock));

    return SepAttributesWithin(&First->pSecurityAttributes->SecurityAttributesList,
                               &Second->pSecurityAttributes->SecurityAttributesList) &&
           SepAttributesWithin(&Second->pSecurityAttributes->SecurityAttributesList,
                               &First->pSecurityAttributes->SecurityAttributesList);
}

/* A process of NtCreateUserProcess leaves the package of its parent unless the policy says otherwise */
VOID
SepApplyDesktopAppPolicy(
    _Inout_ PTOKEN Token,
    _In_ ULONG Policy)
{
    static const UNICODE_STRING *const Names[] = {&SepSysAppIdName, &SepPackageName, &SepPackageHostIdName};
    const BOOLEAN Keep = (Policy & (SEP_DESKTOP_APP_KEEP_TREE | SEP_DESKTOP_APP_OVERRIDE)) != 0;
    PAUTHZBASEP_SECURITY_ATTRIBUTES_INFORMATION Information;
    PSEP_SECURITY_ATTRIBUTE_VALUE Claim;
    PSEP_SECURITY_ATTRIBUTE Attribute;
    BOOLEAN Changed = FALSE;
    ULONG i;

    PAGED_CODE();

    SepAcquireTokenLockExclusive(Token);
    Information = Token->pSecurityAttributes;
    ASSERT(Information != NULL);

    for (i = 0; i < RTL_NUMBER_OF(Names); i++)
    {
        Attribute = SepFindAttribute(&Information->SecurityAttributesList, Names[i]);
        if (Attribute == NULL) continue;

        if (!Keep)
        {
            ASSERT(Information->SecurityAttributeCount != 0);
            RemoveEntryList(&Attribute->Link);
            Information->SecurityAttributeCount--;
            SepFreeAttribute(Attribute);
            Changed = TRUE;
            continue;
        }

        if (Names[i] != &SepPackageName ||
            !(Policy & (SEP_DESKTOP_APP_LEAVE_TREE | SEP_DESKTOP_APP_KEEP_TREE)) ||
            Attribute->ValueType != CLAIM_SECURITY_ATTRIBUTE_TYPE_UINT64 ||
            Attribute->ValueCount != 1)
        {
            continue;
        }

        Claim = CONTAINING_RECORD(Attribute->Values.Flink, SEP_SECURITY_ATTRIBUTE_VALUE, Link);
        Claim->Number &= ~SEP_PACKAGE_KEEP_TREE;
        if (Policy & SEP_DESKTOP_APP_KEEP_TREE) Claim->Number |= SEP_PACKAGE_KEEP_TREE;
        Changed = TRUE;
    }

    if (Changed) ExAllocateLocallyUniqueId(&Token->ModifiedId);
    SepReleaseTokenLock(Token);
}

/* Windows 11 gives the same answer for every SidSet */
BOOLEAN
NTAPI
SeSecurityAttributePresent(
    _In_ PACCESS_TOKEN Token,
    _In_ PUNICODE_STRING AttributeName,
    _In_ ULONG SidSet)
{
    PTOKEN Real = Token;
    BOOLEAN Present;

    PAGED_CODE();
    UNREFERENCED_PARAMETER(SidSet);

    SepAcquireTokenLockShared(Real);
    ASSERT(Real->pSecurityAttributes != NULL);
    Present = SepFindAttribute(&Real->pSecurityAttributes->SecurityAttributesList, AttributeName) != NULL;
    SepReleaseTokenLock(Real);

    return Present;
}

NTSTATUS
SepAnswerSecurityAttributes(
    _In_ PAUTHZBASEP_SECURITY_ATTRIBUTES_INFORMATION Information,
    _In_reads_opt_(NameCount) PCUNICODE_STRING Names,
    _In_ ULONG NameCount,
    _Out_writes_bytes_opt_(Length) PVOID Buffer,
    _In_ ULONG Length,
    _In_ ULONG_PTR Placed,
    _Out_ PULONG Needed)
{
    PLIST_ENTRY List = &Information->SecurityAttributesList;
    PSEP_TOKEN_ATTRIBUTES Answer = NULL;
    PSEP_TOKEN_ATTRIBUTE Attributes = NULL;
    PSEP_SECURITY_ATTRIBUTE Attribute;
    ULONG Count = NameCount != 0 ? NameCount : Information->SecurityAttributeCount;
    PLIST_ENTRY Link;
    SIZE_T Offset = 0;
    SIZE_T Room = 0;
    ULONG Pass;
    ULONG i;

    PAGED_CODE();
    ASSERT(Names != NULL || NameCount == 0);

    *Needed = 0;

    for (Pass = 0; Pass < 2; Pass++)
    {
        PVOID Target = Pass != 0 ? Buffer : NULL;

        Offset = 0;
        Answer = SepReserveAnswer(Target, &Offset, sizeof(*Answer), sizeof(PVOID));
        Attributes = SepReserveAnswer(Target, &Offset, (SIZE_T)Count * sizeof(*Attributes), sizeof(PVOID));

        for (i = 0, Link = List->Flink; i < Count; i++)
        {
            if (NameCount != 0)
            {
                Attribute = SepFindAttribute(List, &Names[i]);
                if (Attribute == NULL) return STATUS_NOT_FOUND;
            }
            else
            {
                ASSERT(Link != List);
                Attribute = CONTAINING_RECORD(Link, SEP_SECURITY_ATTRIBUTE, Link);
                Link = Link->Flink;
            }

            SepAnswerAttribute(Attribute, Target, Placed, &Offset, Target != NULL ? &Attributes[i] : NULL);
            if (Offset > MAXULONG)
            {
                *Needed = MAXULONG;
                return STATUS_BUFFER_TOO_SMALL;
            }
        }

        if (Pass != 0) break;

        Room = Offset;
        *Needed = (ULONG)Room;
        if (Buffer == NULL || Length < Room) return STATUS_BUFFER_TOO_SMALL;
        RtlZeroMemory(Buffer, Room);
    }

    ASSERT(Offset == Room);
    Answer->Version = SEP_TOKEN_ATTRIBUTES_VERSION;
    Answer->AttributeCount = Count;
    Answer->Attributes = Count != 0 ? SepAnswerAddress(Buffer, Placed, Attributes) : NULL;
    return STATUS_SUCCESS;
}

NTSTATUS
SepReadSecurityAttributesAnswer(
    _In_ PVOID Answer,
    _Outptr_ PAUTHZBASEP_SECURITY_ATTRIBUTES_INFORMATION *NewInformation)
{
    PAUTHZBASEP_SECURITY_ATTRIBUTES_INFORMATION Information;
    PSEP_ATTRIBUTE_CHANGES Changes;
    NTSTATUS Status;

    PAGED_CODE();

    *NewInformation = NULL;

    Status = SepCaptureAttributeChanges(Answer, NULL, KernelMode, &Changes);
    if (!NT_SUCCESS(Status)) return Status;

    Information = SepAllocateAttributes();
    Status = Information != NULL ? SepApplyAttributeChanges(Information, Changes) : STATUS_INSUFFICIENT_RESOURCES;
    SepFreeAttributeChanges(Changes);

    if (!NT_SUCCESS(Status))
    {
        if (Information != NULL) SepFreeSecurityAttributes(Information);
        return Status;
    }

    *NewInformation = Information;
    return STATUS_SUCCESS;
}

NTSTATUS
SepSetSecurityAttributes(
    _Inout_ PTOKEN Token,
    _In_ const SEP_TOKEN_ATTRIBUTES_CHANGE *Given,
    _In_ KPROCESSOR_MODE PreviousMode)
{
    PSEP_ATTRIBUTE_CHANGES Changes;
    NTSTATUS Status;

    PAGED_CODE();

    if (Given->Operations == NULL) return STATUS_INVALID_PARAMETER;

    Status = SepCaptureAttributeChanges(Given->Attributes, Given->Operations, PreviousMode, &Changes);
    if (!NT_SUCCESS(Status)) return Status;

    if (!SeSinglePrivilegeCheck(SeTcbPrivilege, PreviousMode))
    {
        SepFreeAttributeChanges(Changes);
        return STATUS_PRIVILEGE_NOT_HELD;
    }

    SepAcquireTokenLockExclusive(Token);
    ASSERT(ExIsResourceAcquiredExclusiveLite(Token->TokenLock));
    ASSERT(Token->pSecurityAttributes != NULL);
    Status = SepApplyAttributeChanges(Token->pSecurityAttributes, Changes);
    ExAllocateLocallyUniqueId(&Token->ModifiedId);
    SepReleaseTokenLock(Token);

    SepFreeAttributeChanges(Changes);
    return Status;
}

/* EOF */
