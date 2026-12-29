/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Security attributes a token carries, such as the identity of a package
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntoskrnl.h>
#define NDEBUG
#include <debug.h>

/* PRIVATE DATA ***************************************************************/

/* Bounds on what one token carries; Windows 11 takes 300 attributes, and 5000 values in one, without complaint */
#define SEP_ATTRIBUTE_MAX_COUNT  1024
#define SEP_ATTRIBUTE_MAX_VALUES 8192
#define SEP_ATTRIBUTE_MAX_ROOM   (1024 * 1024)

/* The flags Windows 11 refuses: the bits the claims leave reserved below the custom ones */
#define SEP_ATTRIBUTE_BAD_FLAGS  0x0000FF00

#define SEP_PACKAGE_KEEP_TREE    0x20ULL

static const UNICODE_STRING SepProcUniqueName = RTL_CONSTANT_STRING(L"TSA://ProcUnique");
static const UNICODE_STRING SepSysAppIdName = RTL_CONSTANT_STRING(L"WIN://SYSAPPID");
static const UNICODE_STRING SepPackageName = RTL_CONSTANT_STRING(L"WIN://PKG");
static const UNICODE_STRING SepPackageHostIdName = RTL_CONSTANT_STRING(L"WIN://PKGHOSTID");

/* PRIVATE FUNCTIONS **********************************************************/

static
BOOLEAN
SepAttributeHasStrings(
    _In_ const SEP_TOKEN_ATTRIBUTE *Attribute)
{
    return Attribute->ValueType == CLAIM_SECURITY_ATTRIBUTE_TYPE_STRING;
}

static
ULONG64
SepRoomForAttribute(
    _In_ ULONG64 Room,
    _In_ const SEP_TOKEN_ATTRIBUTE *Attribute)
{
    ULONG i;

    Room = ALIGN_UP_BY(Room, sizeof(WCHAR)) + Attribute->Name.Length;
    Room = ALIGN_UP_BY(Room, sizeof(ULONG64));

    if (!SepAttributeHasStrings(Attribute))
        return Room + Attribute->ValueCount * (ULONG)sizeof(ULONG64);

    Room += Attribute->ValueCount * (ULONG)sizeof(UNICODE_STRING);
    for (i = 0; i < Attribute->ValueCount; i++)
        Room += Attribute->Strings[i].Length;

    return Room;
}

ULONG64
SepRoomForAttributes(
    _In_ ULONG Header,
    _In_ ULONG Count,
    _In_reads_(Count) const SEP_TOKEN_ATTRIBUTE *const *Attributes)
{
    ULONG64 Room = Header + (ULONG64)Count * sizeof(SEP_TOKEN_ATTRIBUTE);
    ULONG i;

    for (i = 0; i < Count; i++)
        Room = SepRoomForAttribute(Room, Attributes[i]);

    return Room;
}

VOID
SepWriteAttributes(
    _Out_writes_bytes_(Room) PUCHAR Buffer,
    _In_ ULONG Room,
    _In_ ULONG_PTR Placed,
    _In_ ULONG Header,
    _In_ ULONG Count,
    _In_reads_(Count) const SEP_TOKEN_ATTRIBUTE *const *Attributes)
{
    PSEP_TOKEN_ATTRIBUTE Written = (PSEP_TOKEN_ATTRIBUTE)(Buffer + Header);
    ULONG Used = Header + Count * (ULONG)sizeof(SEP_TOKEN_ATTRIBUTE);
    PUNICODE_STRING Strings;
    ULONG i, j;

    PAGED_CODE();

    for (i = 0; i < Count; i++)
    {
        const SEP_TOKEN_ATTRIBUTE *Source = Attributes[i];

        Written[i] = *Source;

        Used = ALIGN_UP_BY(Used, sizeof(WCHAR));
        RtlCopyMemory(Buffer + Used, Source->Name.Buffer, Source->Name.Length);
        Written[i].Name.MaximumLength = Source->Name.Length;
        Written[i].Name.Buffer = (PWCH)(Placed + Used);
        Used = ALIGN_UP_BY(Used + Source->Name.Length, sizeof(ULONG64));

        Written[i].Values = (PULONG64)(Placed + Used);
        if (!SepAttributeHasStrings(Source))
        {
            RtlCopyMemory(Buffer + Used, Source->Values, Source->ValueCount * sizeof(ULONG64));
            Used += Source->ValueCount * (ULONG)sizeof(ULONG64);
            continue;
        }

        Strings = (PUNICODE_STRING)(Buffer + Used);
        Used += Source->ValueCount * (ULONG)sizeof(UNICODE_STRING);
        for (j = 0; j < Source->ValueCount; j++)
        {
            RtlCopyMemory(Buffer + Used, Source->Strings[j].Buffer, Source->Strings[j].Length);
            Strings[j].Length = Source->Strings[j].Length;
            Strings[j].MaximumLength = Source->Strings[j].Length;
            Strings[j].Buffer = (PWCH)(Placed + Used);
            Used += Source->Strings[j].Length;
        }
    }

    ASSERT(Used == Room);
}

static
PSEP_SECURITY_ATTRIBUTES
SepAllocateAttributes(
    _In_ ULONG Room)
{
    PSEP_SECURITY_ATTRIBUTES Block;

    Block = ExAllocatePoolZero(PagedPool, Room, TAG_SE_ATTRIBUTES);
    if (Block != NULL) Block->References = 1;

    return Block;
}

static
NTSTATUS
SepMakeAttributes(
    _In_ ULONG Count,
    _In_reads_(Count) const SEP_TOKEN_ATTRIBUTE *const *Attributes,
    _Outptr_result_maybenull_ PSEP_SECURITY_ATTRIBUTES *NewBlock)
{
    ULONG Header = FIELD_OFFSET(SEP_SECURITY_ATTRIBUTES, Attributes);
    PSEP_SECURITY_ATTRIBUTES Block;
    ULONG64 Room;

    PAGED_CODE();

    *NewBlock = NULL;
    if (Count == 0) return STATUS_SUCCESS;

    Room = SepRoomForAttributes(Header, Count, Attributes);
    if (Count > SEP_ATTRIBUTE_MAX_COUNT || Room > SEP_ATTRIBUTE_MAX_ROOM)
        return STATUS_INSUFFICIENT_RESOURCES;

    Block = SepAllocateAttributes((ULONG)Room);
    if (Block == NULL) return STATUS_INSUFFICIENT_RESOURCES;

    Block->Count = Count;
    SepWriteAttributes((PUCHAR)Block, (ULONG)Room, (ULONG_PTR)Block, Header, Count, Attributes);

    *NewBlock = Block;
    return STATUS_SUCCESS;
}

static
BOOLEAN
SepAttributeHoldsValue(
    _In_ const SEP_TOKEN_ATTRIBUTE *Attribute,
    _In_ ULONG Count,
    _In_ const SEP_TOKEN_ATTRIBUTE *Other,
    _In_ ULONG Index)
{
    BOOLEAN IgnoreCase = !(Attribute->Flags & CLAIM_SECURITY_ATTRIBUTE_VALUE_CASE_SENSITIVE);
    ULONG i;

    ASSERT(Attribute->ValueType == Other->ValueType);
    ASSERT(Index < Other->ValueCount);

    for (i = 0; i < Count; i++)
    {
        if (SepAttributeHasStrings(Attribute) ?
            RtlEqualUnicodeString(&Attribute->Strings[i], &Other->Strings[Index], IgnoreCase) :
            Attribute->Values[i] == Other->Values[Index])
        {
            return TRUE;
        }
    }

    return FALSE;
}

static
const SEP_TOKEN_ATTRIBUTE *
SepFindAttribute(
    _In_opt_ PSEP_SECURITY_ATTRIBUTES Block,
    _In_ PCUNICODE_STRING Name)
{
    ULONG i;

    for (i = 0; Block != NULL && i < Block->Count; i++)
    {
        if (RtlEqualUnicodeString(&Block->Attributes[i].Name, Name, TRUE))
            return &Block->Attributes[i];
    }

    return NULL;
}

static
BOOLEAN
SepAttributesWithin(
    _In_opt_ PSEP_SECURITY_ATTRIBUTES Block,
    _In_opt_ PSEP_SECURITY_ATTRIBUTES Other)
{
    const ULONG Count = (Block != NULL) ? Block->Count : 0;
    ULONG i, j;

    PAGED_CODE();

    for (i = 0; i < Count; i++)
    {
        const SEP_TOKEN_ATTRIBUTE *Attribute = &Block->Attributes[i], *Held;

        if (Attribute->Flags & SEP_ATTRIBUTE_COMPARE_IGNORE) continue;

        Held = SepFindAttribute(Other, &Attribute->Name);
        if (Held == NULL ||
            Held->ValueType != Attribute->ValueType ||
            Held->Flags != Attribute->Flags ||
            Held->ValueCount != Attribute->ValueCount)
        {
            return FALSE;
        }

        for (j = 0; j < Attribute->ValueCount; j++)
        {
            if (!SepAttributeHoldsValue(Held, Held->ValueCount, Attribute, j)) return FALSE;
        }
    }

    return TRUE;
}

/* PUBLIC FUNCTIONS ***********************************************************/

BOOLEAN
SepAttributesMatch(
    _In_opt_ PSEP_SECURITY_ATTRIBUTES Block,
    _In_opt_ PSEP_SECURITY_ATTRIBUTES Other)
{
    PAGED_CODE();

    return Block == Other || (SepAttributesWithin(Block, Other) && SepAttributesWithin(Other, Block));
}

VOID
SepDereferenceAttributes(
    _In_opt_ PSEP_SECURITY_ATTRIBUTES Block)
{
    LONG Left;

    PAGED_CODE();

    if (Block == NULL) return;

    Left = InterlockedDecrement(&Block->References);
    ASSERT(Left >= 0);
    if (Left == 0) ExFreePoolWithTag(Block, TAG_SE_ATTRIBUTES);
}

VOID
SepShareAttributes(
    _In_ PTOKEN Source,
    _Inout_ PTOKEN Copy)
{
    PSEP_SECURITY_ATTRIBUTES Block = Source->pSecurityAttributes;

    PAGED_CODE();
    ASSERT(Copy->pSecurityAttributes == NULL);

    if (Block == NULL) return;

    ASSERT(Block->References > 0);
    InterlockedIncrement(&Block->References);
    Copy->pSecurityAttributes = Block;
}

BOOLEAN
SepTokenHasAttribute(
    _In_ PTOKEN Token,
    _In_ PCUNICODE_STRING Name)
{
    PAGED_CODE();

    if (RtlEqualUnicodeString(Name, &SepProcUniqueName, TRUE))
        return Token->ProcUnique.LowPart != 0 || Token->ProcUnique.HighPart != 0;

    return SepFindAttribute(Token->pSecurityAttributes, Name) != NULL;
}

BOOLEAN
SepIsLessPrivilegedAppContainer(
    _In_ PTOKEN Token)
{
    static const UNICODE_STRING Name = RTL_CONSTANT_STRING(L"WIN://NOALLAPPPKG");
    PSEP_LOWBOX_INFO Box = Token->LowBoxInfo;
    BOOLEAN Found;

    PAGED_CODE();

    if (Box == NULL) return FALSE;
    if (Box->Flags & SEP_LOWBOX_LPAC) return TRUE;

    /* An access check does not hold the lock of the token, and the attributes can be replaced meanwhile */
    SepAcquireTokenLockShared(Token);
    Found = SepFindAttribute(Token->pSecurityAttributes, &Name) != NULL;
    SepReleaseTokenLock(Token);
    return Found;
}

NTSTATUS
SepCaptureAttributes(
    _In_ const SEP_TOKEN_ATTRIBUTES_CHANGE *Change,
    _In_ KPROCESSOR_MODE PreviousMode,
    _Outptr_result_maybenull_ PSEP_SECURITY_ATTRIBUTES *Captured,
    _Outptr_result_maybenull_ PULONG *CapturedOperations)
{
    ULONG Header = FIELD_OFFSET(SEP_SECURITY_ATTRIBUTES, Attributes);
    const SEP_TOKEN_ATTRIBUTE **Listed = NULL;
    PSEP_SECURITY_ATTRIBUTES Block = NULL;
    PSEP_TOKEN_ATTRIBUTE Headers = NULL;
    PUNICODE_STRING Strings = NULL;
    SEP_TOKEN_ATTRIBUTES Given;
    PULONG Operations = NULL;
    NTSTATUS Status = STATUS_SUCCESS;
    ULONG Room, ValueCount = 0, StringCount = 0;
    ULONG64 BlockRoom;
    ULONG i, j;

    PAGED_CODE();

    *Captured = NULL;
    *CapturedOperations = NULL;

    if (Change->Operations == NULL) return STATUS_INVALID_PARAMETER;

    _SEH2_TRY
    {
        RtlZeroMemory(&Given, sizeof(Given));
        if (Change->Attributes != NULL)
        {
            if (PreviousMode != KernelMode)
                ProbeForRead(Change->Attributes, sizeof(Given), sizeof(ULONG));
            Given = *(volatile SEP_TOKEN_ATTRIBUTES *)Change->Attributes;
        }

        if (Change->Attributes != NULL && Given.Version != SEP_TOKEN_ATTRIBUTES_VERSION)
        {
            Status = STATUS_INVALID_PARAMETER;
            _SEH2_LEAVE;
        }

        if (Given.AttributeCount > SEP_ATTRIBUTE_MAX_COUNT)
        {
            Status = STATUS_INSUFFICIENT_RESOURCES;
            _SEH2_LEAVE;
        }

        Room = max(Given.AttributeCount, 1) * (ULONG)sizeof(ULONG);
        Operations = ExAllocatePoolWithTag(PagedPool, Room, TAG_SE_ATTRIBUTES);
        if (Operations == NULL)
        {
            Status = STATUS_INSUFFICIENT_RESOURCES;
            _SEH2_LEAVE;
        }

        if (PreviousMode != KernelMode) ProbeForRead(Change->Operations, Room, sizeof(ULONG));
        RtlCopyMemory(Operations, Change->Operations, Room);

        if (Given.AttributeCount == 0) _SEH2_LEAVE;

        Room = Given.AttributeCount * (ULONG)sizeof(*Headers);
        Headers = ExAllocatePoolWithTag(PagedPool, Room, TAG_SE_ATTRIBUTES);
        Listed = ExAllocatePoolWithTag(PagedPool, Given.AttributeCount * sizeof(*Listed), TAG_SE_ATTRIBUTES);
        if (Headers == NULL || Listed == NULL)
        {
            Status = STATUS_INSUFFICIENT_RESOURCES;
            _SEH2_LEAVE;
        }

        if (PreviousMode != KernelMode) ProbeForRead(Given.Attributes, Room, sizeof(ULONG));
        RtlCopyMemory(Headers, Given.Attributes, Room);

        for (i = 0; i < Given.AttributeCount; i++)
        {
            PSEP_TOKEN_ATTRIBUTE Attribute = &Headers[i];

            Listed[i] = Attribute;

            switch (Attribute->ValueType)
            {
                case CLAIM_SECURITY_ATTRIBUTE_TYPE_INT64:
                case CLAIM_SECURITY_ATTRIBUTE_TYPE_UINT64:
                case CLAIM_SECURITY_ATTRIBUTE_TYPE_BOOLEAN:
                    break;

                case CLAIM_SECURITY_ATTRIBUTE_TYPE_STRING:
                    StringCount += min(Attribute->ValueCount, SEP_ATTRIBUTE_MAX_VALUES);
                    break;

                default:
                    /* TODO: names of signed files, SIDs and octet strings are not kept */
                    Status = STATUS_NOT_SUPPORTED;
                    _SEH2_LEAVE;
            }

            Attribute->Name.Length &= ~(USHORT)(sizeof(WCHAR) - 1);
            if (Attribute->Name.Length == 0 ||
                Attribute->Reserved != 0 ||
                (Attribute->Flags & SEP_ATTRIBUTE_BAD_FLAGS))
            {
                Status = STATUS_INVALID_PARAMETER;
                _SEH2_LEAVE;
            }

            if (Attribute->ValueCount > SEP_ATTRIBUTE_MAX_VALUES - ValueCount)
            {
                Status = STATUS_INSUFFICIENT_RESOURCES;
                _SEH2_LEAVE;
            }
            ValueCount += Attribute->ValueCount;

            if (PreviousMode != KernelMode)
            {
                ProbeForRead(Attribute->Name.Buffer, Attribute->Name.Length, sizeof(WCHAR));
                if (!SepAttributeHasStrings(Attribute))
                    ProbeForRead(Attribute->Values, Attribute->ValueCount * sizeof(ULONG64), sizeof(ULONG));
            }
        }

        if (StringCount != 0)
        {
            Strings = ExAllocatePoolWithTag(PagedPool, StringCount * sizeof(*Strings), TAG_SE_ATTRIBUTES);
            if (Strings == NULL)
            {
                Status = STATUS_INSUFFICIENT_RESOURCES;
                _SEH2_LEAVE;
            }
        }

        StringCount = 0;
        for (i = 0; i < Given.AttributeCount; i++)
        {
            PSEP_TOKEN_ATTRIBUTE Attribute = &Headers[i];

            if (!SepAttributeHasStrings(Attribute) || Attribute->ValueCount == 0) continue;

            if (PreviousMode != KernelMode)
                ProbeForRead(Attribute->Strings, Attribute->ValueCount * sizeof(UNICODE_STRING), sizeof(ULONG));
            RtlCopyMemory(&Strings[StringCount], Attribute->Strings, Attribute->ValueCount * sizeof(UNICODE_STRING));
            Attribute->Strings = &Strings[StringCount];
            StringCount += Attribute->ValueCount;

            for (j = 0; j < Attribute->ValueCount; j++)
            {
                Attribute->Strings[j].Length &= ~(USHORT)(sizeof(WCHAR) - 1);
                if (Attribute->Strings[j].Length == 0)
                {
                    Status = STATUS_INVALID_PARAMETER;
                    _SEH2_LEAVE;
                }

                if (PreviousMode != KernelMode)
                    ProbeForRead(Attribute->Strings[j].Buffer, Attribute->Strings[j].Length, sizeof(WCHAR));
            }
        }

        BlockRoom = SepRoomForAttributes(Header, Given.AttributeCount, Listed);
        if (BlockRoom > SEP_ATTRIBUTE_MAX_ROOM)
        {
            Status = STATUS_INSUFFICIENT_RESOURCES;
            _SEH2_LEAVE;
        }

        Block = SepAllocateAttributes((ULONG)BlockRoom);
        if (Block == NULL)
        {
            Status = STATUS_INSUFFICIENT_RESOURCES;
            _SEH2_LEAVE;
        }

        /* The names and values still come from the caller here, at the lengths captured above */
        Block->Count = Given.AttributeCount;
        SepWriteAttributes((PUCHAR)Block, (ULONG)BlockRoom, (ULONG_PTR)Block, Header, Block->Count, Listed);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;

    if (Strings != NULL) ExFreePoolWithTag(Strings, TAG_SE_ATTRIBUTES);
    if (Listed != NULL) ExFreePoolWithTag((PVOID)Listed, TAG_SE_ATTRIBUTES);
    if (Headers != NULL) ExFreePoolWithTag(Headers, TAG_SE_ATTRIBUTES);

    if (!NT_SUCCESS(Status))
    {
        SepDereferenceAttributes(Block);
        if (Operations != NULL) ExFreePoolWithTag(Operations, TAG_SE_ATTRIBUTES);
        return Status;
    }

    *Captured = Block;
    *CapturedOperations = Operations;
    return STATUS_SUCCESS;
}

static
NTSTATUS
SepMergeValues(
    _In_opt_ const SEP_TOKEN_ATTRIBUTE *Held,
    _In_ const SEP_TOKEN_ATTRIBUTE *Given,
    _In_ ULONG Operation,
    _Inout_ PSEP_TOKEN_ATTRIBUTE Merged)
{
    ULONG i;

    PAGED_CODE();

    for (i = 0; i < Given->ValueCount; i++)
    {
        if (SepAttributeHoldsValue(Given, i, Given, i)) return STATUS_OBJECT_NAME_COLLISION;
        if (Operation == SepAttributeReplace) continue;

        if (Held != NULL && SepAttributeHoldsValue(Held, Held->ValueCount, Given, i))
        {
            if (Operation == SepAttributeAdd) return STATUS_OBJECT_NAME_COLLISION;
        }
        else if (Operation == SepAttributeDelete)
        {
            return STATUS_NOT_FOUND;
        }
    }

    Merged->ValueCount = 0;
    for (i = 0; Operation != SepAttributeReplace && Held != NULL && i < Held->ValueCount; i++)
    {
        if (Operation == SepAttributeDelete &&
            (Given->ValueCount == 0 || SepAttributeHoldsValue(Given, Given->ValueCount, Held, i)))
        {
            continue;
        }

        if (SepAttributeHasStrings(Held))
            Merged->Strings[Merged->ValueCount++] = Held->Strings[i];
        else
            Merged->Values[Merged->ValueCount++] = Held->Values[i];
    }

    for (i = 0; Operation != SepAttributeDelete && i < Given->ValueCount; i++)
    {
        if (SepAttributeHasStrings(Given))
            Merged->Strings[Merged->ValueCount++] = Given->Strings[i];
        else
            Merged->Values[Merged->ValueCount++] = Given->Values[i];
    }

    return STATUS_SUCCESS;
}

static
NTSTATUS
SepChangeAttribute(
    _In_opt_ PSEP_SECURITY_ATTRIBUTES Old,
    _In_ const SEP_TOKEN_ATTRIBUTE *Given,
    _In_ ULONG Operation,
    _Outptr_result_maybenull_ PSEP_SECURITY_ATTRIBUTES *New)
{
    const SEP_TOKEN_ATTRIBUTE **Listed, *Held = SepFindAttribute(Old, &Given->Name);
    ULONG OldCount = (Old != NULL) ? Old->Count : 0;
    ULONG HeldCount = (Held != NULL) ? Held->ValueCount : 0;
    SEP_TOKEN_ATTRIBUTE Merged;
    ULONG Count = 0;
    NTSTATUS Status;
    ULONG i;

    PAGED_CODE();
    ASSERT(Operation == SepAttributeAdd || Operation == SepAttributeDelete || Operation == SepAttributeReplace);

    *New = NULL;
    if (Held == NULL && Operation == SepAttributeDelete) return STATUS_NOT_FOUND;
    if (Held != NULL && Held->ValueType != Given->ValueType) return STATUS_INVALID_PARAMETER;
    if (Given->ValueCount == 0 && Operation == SepAttributeAdd) return STATUS_INVALID_PARAMETER;

    Listed = ExAllocatePoolWithTag(PagedPool,
                                   (OldCount + 1) * sizeof(*Listed) +
                                       (HeldCount + Given->ValueCount) * sizeof(UNICODE_STRING),
                                   TAG_SE_ATTRIBUTES);
    if (Listed == NULL) return STATUS_INSUFFICIENT_RESOURCES;

    Merged = *Given;
    if (Held != NULL && Operation != SepAttributeReplace) Merged = *Held;
    Merged.Strings = (PUNICODE_STRING)(Listed + OldCount + 1);

    Status = SepMergeValues(Held, Given, Operation, &Merged);
    if (NT_SUCCESS(Status))
    {
        for (i = 0; i < OldCount; i++)
        {
            if (&Old->Attributes[i] != Held)
                Listed[Count++] = &Old->Attributes[i];
            else if (Merged.ValueCount != 0)
                Listed[Count++] = &Merged;
        }
        if (Held == NULL && Merged.ValueCount != 0) Listed[Count++] = &Merged;
        ASSERT(Count <= OldCount + 1);

        Status = SepMakeAttributes(Count, Listed, New);
    }

    ExFreePoolWithTag((PVOID)Listed, TAG_SE_ATTRIBUTES);
    return Status;
}

NTSTATUS
SepChangeAttributes(
    _Inout_ PTOKEN Token,
    _In_opt_ PSEP_SECURITY_ATTRIBUTES Change,
    _In_ const ULONG *Operations)
{
    PSEP_SECURITY_ATTRIBUTES Current = Token->pSecurityAttributes, New;
    BOOLEAN All = (Operations[0] == SepAttributeReplaceAll);
    const SEP_TOKEN_ATTRIBUTE *Held;
    NTSTATUS Status;
    ULONG i;

    PAGED_CODE();
    ASSERT(ExIsResourceAcquiredExclusiveLite(Token->TokenLock));

    if (Change == NULL && !All) return STATUS_INVALID_PARAMETER;
    if (Current != NULL) InterlockedIncrement(&Current->References);

    if (All)
    {
        SepDereferenceAttributes(Current);
        Current = NULL;
    }

    for (i = 0; Change != NULL && i < Change->Count; i++)
    {
        const SEP_TOKEN_ATTRIBUTE *Given = &Change->Attributes[i];
        ULONG Operation = Operations[i];

        if (Operation == SepAttributeNone) continue;

        /* TODO: Windows 11 lets a request change the numbers of TSA://ProcUnique */
        if (RtlEqualUnicodeString(&Given->Name, &SepProcUniqueName, TRUE))
        {
            SepDereferenceAttributes(Current);
            return STATUS_NOT_IMPLEMENTED;
        }

        /* Even when all goes away, an attribute may not come back as another type */
        Held = SepFindAttribute(Token->pSecurityAttributes, &Given->Name);
        if (All && Operation == SepAttributeReplaceAll)
            Operation = SepFindAttribute(Current, &Given->Name) ? SepAttributeReplace : SepAttributeAdd;
        if (Operation < SepAttributeAdd || Operation > SepAttributeReplace ||
            (All && Held != NULL && Held->ValueType != Given->ValueType))
        {
            Status = STATUS_INVALID_PARAMETER;
        }
        else
        {
            Status = SepChangeAttribute(Current, Given, Operation, &New);
        }

        SepDereferenceAttributes(Current);
        if (!NT_SUCCESS(Status)) return Status;
        Current = New;
    }

    if (All) RtlZeroMemory(&Token->ProcUnique, sizeof(Token->ProcUnique));

    SepDereferenceAttributes(Token->pSecurityAttributes);
    Token->pSecurityAttributes = Current;
    return STATUS_SUCCESS;
}

NTSTATUS
SepDropUninheritedAttributes(
    _Inout_ PTOKEN Token)
{
    PSEP_SECURITY_ATTRIBUTES Old = Token->pSecurityAttributes, New;
    const SEP_TOKEN_ATTRIBUTE **Kept;
    ULONG Count = 0;
    NTSTATUS Status;
    ULONG i;

    PAGED_CODE();

    if (Old == NULL) return STATUS_SUCCESS;

    Kept = ExAllocatePoolWithTag(PagedPool, Old->Count * sizeof(*Kept), TAG_SE_ATTRIBUTES);
    if (Kept == NULL) return STATUS_INSUFFICIENT_RESOURCES;

    for (i = 0; i < Old->Count; i++)
    {
        if (!(Old->Attributes[i].Flags & CLAIM_SECURITY_ATTRIBUTE_NON_INHERITABLE))
            Kept[Count++] = &Old->Attributes[i];
    }

    Status = STATUS_SUCCESS;
    if (Count != Old->Count)
    {
        Status = SepMakeAttributes(Count, Kept, &New);
        if (NT_SUCCESS(Status))
        {
            Token->pSecurityAttributes = New;
            SepDereferenceAttributes(Old);
        }
    }

    ExFreePoolWithTag((PVOID)Kept, TAG_SE_ATTRIBUTES);
    return Status;
}

NTSTATUS
SepApplyDesktopAppPolicy(
    _Inout_ PTOKEN Token,
    _In_ ULONG Policy)
{
    static const UNICODE_STRING *const Names[] = { &SepSysAppIdName, &SepPackageName, &SepPackageHostIdName };
    const BOOLEAN Keep = (Policy & (SEP_DESKTOP_APP_KEEP_TREE | SEP_DESKTOP_APP_OVERRIDE)) != 0;
    PSEP_SECURITY_ATTRIBUTES New;
    const SEP_TOKEN_ATTRIBUTE *Held;
    SEP_TOKEN_ATTRIBUTE Change;
    NTSTATUS Status = STATUS_SUCCESS;
    ULONG64 Claim;
    ULONG i;

    PAGED_CODE();

    SepAcquireTokenLockExclusive(Token);

    for (i = 0; i < RTL_NUMBER_OF(Names) && NT_SUCCESS(Status); i++)
    {
        Held = SepFindAttribute(Token->pSecurityAttributes, Names[i]);
        if (Held == NULL) continue;

        Change = *Held;
        Change.ValueCount = 0;
        if (Keep)
        {
            if (Names[i] != &SepPackageName || !(Policy & (SEP_DESKTOP_APP_LEAVE_TREE | SEP_DESKTOP_APP_KEEP_TREE)) ||
                Held->ValueType != CLAIM_SECURITY_ATTRIBUTE_TYPE_UINT64 || Held->ValueCount != 1)
            {
                continue;
            }

            Claim = Held->Values[0] & ~SEP_PACKAGE_KEEP_TREE;
            if (Policy & SEP_DESKTOP_APP_KEEP_TREE) Claim |= SEP_PACKAGE_KEEP_TREE;
            Change.Values = &Claim;
            Change.ValueCount = 1;
        }

        Status = SepChangeAttribute(Token->pSecurityAttributes, &Change, SepAttributeReplace, &New);
        if (NT_SUCCESS(Status))
        {
            SepDereferenceAttributes(Token->pSecurityAttributes);
            Token->pSecurityAttributes = New;
        }
    }

    SepReleaseTokenLock(Token);
    return Status;
}
