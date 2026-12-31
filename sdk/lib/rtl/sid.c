/*
 * COPYRIGHT:         See COPYING in the top level directory
 * PROJECT:           ReactOS system libraries
 * PURPOSE:           Security manager
 * FILE:              lib/rtl/sid.c
 * PROGRAMER:         David Welch <welch@cwcom.net>
 * COPYRIGHT:         Copyright 2026 LiberNT
 */

#include <rtl.h>
#define NDEBUG
#include <debug.h>

#define TAG_SID 'diSp'
#define RTLP_SID_REVISION_MASK 0xF
#define RTLP_SID_LARGE_AUTHORITY_CHARS 14
#define RTLP_MAX_DIGITS 20
#define RTLP_SID_CHARS (sizeof("S-1-0x") - 1 + 12 + SID_MAX_SUB_AUTHORITIES * (sizeof("-4294967295") - 1))

C_ASSERT(FIELD_OFFSET(SID, SubAuthority) == 8);
C_ASSERT(SID_MAX_SUB_AUTHORITIES == 15);

static
ULONG
RtlpSidSize(
    _In_ ULONG SubAuthorityCount)
{
    return FIELD_OFFSET(SID, SubAuthority) + SubAuthorityCount * sizeof(ULONG);
}

BOOLEAN
NTAPI
RtlValidSid(
    _In_ PSID Sid)
{
    BOOLEAN Valid;

    if (Sid == NULL)
        return FALSE;

    _SEH2_TRY
    {
        Valid = (((PISID)Sid)->Revision & RTLP_SID_REVISION_MASK) == SID_REVISION &&
                ((PISID)Sid)->SubAuthorityCount <= SID_MAX_SUB_AUTHORITIES;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Valid = FALSE;
    }
    _SEH2_END;

    return Valid;
}

ULONG
NTAPI
RtlLengthRequiredSid(
    _In_ ULONG SubAuthorityCount)
{
    if (SubAuthorityCount > (MAXULONG - FIELD_OFFSET(SID, SubAuthority)) / sizeof(ULONG))
        return MAXULONG;
    return RtlpSidSize(SubAuthorityCount);
}

ULONG
NTAPI
RtlLengthSid(
    _In_ PSID Sid)
{
    return RtlpSidSize(((PISID)Sid)->SubAuthorityCount);
}

NTSTATUS
NTAPI
RtlInitializeSid(
    _Out_ PSID Sid,
    _In_ PSID_IDENTIFIER_AUTHORITY IdentifierAuthority,
    _In_ UCHAR SubAuthorityCount)
{
    PISID Header = Sid;

    if (SubAuthorityCount > SID_MAX_SUB_AUTHORITIES)
        return STATUS_INVALID_PARAMETER;

    Header->Revision = SID_REVISION;
    Header->SubAuthorityCount = SubAuthorityCount;
    Header->IdentifierAuthority = *IdentifierAuthority;
    return STATUS_SUCCESS;
}

NTSTATUS
__cdecl
RtlInitializeSidEx(
    _Out_writes_bytes_(SECURITY_SID_SIZE(SubAuthorityCount)) PSID Sid,
    _In_ PSID_IDENTIFIER_AUTHORITY IdentifierAuthority,
    _In_ UCHAR SubAuthorityCount,
    ...)
{
    NTSTATUS Status;
    va_list Arguments;
    ULONG Index;

    Status = RtlInitializeSid(Sid, IdentifierAuthority, SubAuthorityCount);
    if (!NT_SUCCESS(Status))
        return Status;

#ifdef __clang__
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wvarargs"
#endif
    va_start(Arguments, SubAuthorityCount);
#ifdef __clang__
#pragma clang diagnostic pop
#endif
    for (Index = 0; Index < SubAuthorityCount; Index++)
        ((PISID)Sid)->SubAuthority[Index] = va_arg(Arguments, ULONG);
    va_end(Arguments);
    return STATUS_SUCCESS;
}

PULONG
NTAPI
RtlSubAuthoritySid(
    _In_ PSID Sid,
    _In_ ULONG SubAuthority)
{
    return &((PISID)Sid)->SubAuthority[SubAuthority];
}

PUCHAR
NTAPI
RtlSubAuthorityCountSid(
    _In_ PSID Sid)
{
    return &((PISID)Sid)->SubAuthorityCount;
}

PSID_IDENTIFIER_AUTHORITY
NTAPI
RtlIdentifierAuthoritySid(
    _In_ PSID Sid)
{
    return &((PISID)Sid)->IdentifierAuthority;
}

static
BOOLEAN
RtlpSameSidShape(
    _In_ PISID First,
    _In_ PISID Second)
{
    return First->Revision == Second->Revision &&
           First->SubAuthorityCount == Second->SubAuthorityCount;
}

BOOLEAN
NTAPI
RtlEqualSid(
    _In_ PSID Sid1,
    _In_ PSID Sid2)
{
    return RtlpSameSidShape(Sid1, Sid2) && RtlEqualMemory(Sid1, Sid2, RtlLengthSid(Sid1));
}

BOOLEAN
NTAPI
RtlEqualPrefixSid(
    _In_ PSID Sid1,
    _In_ PSID Sid2)
{
    ULONG Count = ((PISID)Sid1)->SubAuthorityCount;

    return RtlpSameSidShape(Sid1, Sid2) && RtlEqualMemory(Sid1, Sid2, RtlpSidSize(Count ? Count - 1 : 0));
}

NTSTATUS
NTAPI
RtlCopySid(
    _In_ ULONG BufferLength,
    _Out_writes_bytes_(BufferLength) PSID Dest,
    _In_ PSID Src)
{
    ULONG Length = RtlLengthSid(Src);

    if (Length > BufferLength)
        return STATUS_BUFFER_TOO_SMALL;

    RtlMoveMemory(Dest, Src, Length);
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
RtlCopySidAndAttributesArray(
    _In_ ULONG Count,
    _In_ PSID_AND_ATTRIBUTES Src,
    _In_ ULONG SidAreaSize,
    _Out_ PSID_AND_ATTRIBUTES Dest,
    _Out_ PSID SidArea,
    _Out_ PSID *RemainingSidArea,
    _Out_ PULONG RemainingSidAreaSize)
{
    ULONG Index, Length;

    for (Index = 0; Index < Count; Index++)
    {
        Length = RtlLengthSid(Src[Index].Sid);
        if (Length > SidAreaSize)
            return STATUS_BUFFER_TOO_SMALL;

        RtlMoveMemory(SidArea, Src[Index].Sid, Length);
        Dest[Index].Sid = SidArea;
        Dest[Index].Attributes = Src[Index].Attributes;
        SidArea = (PUCHAR)SidArea + Length;
        SidAreaSize -= Length;
    }

    *RemainingSidArea = SidArea;
    *RemainingSidAreaSize = SidAreaSize;
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
RtlAllocateAndInitializeSidEx(
    _In_ PSID_IDENTIFIER_AUTHORITY IdentifierAuthority,
    _In_ UCHAR SubAuthorityCount,
    _In_reads_(SubAuthorityCount) PULONG SubAuthorities,
    _Outptr_ PSID *Sid)
{
    PSID Result;

    PAGED_CODE_RTL();
    if (SubAuthorityCount > SID_MAX_SUB_AUTHORITIES)
        return STATUS_INVALID_PARAMETER;

    Result = RtlpAllocateMemory(RtlpSidSize(SubAuthorityCount), TAG_SID);
    if (Result == NULL)
        return STATUS_NO_MEMORY;

    RtlInitializeSid(Result, IdentifierAuthority, SubAuthorityCount);
    RtlCopyMemory(((PISID)Result)->SubAuthority, SubAuthorities, SubAuthorityCount * sizeof(ULONG));
    ASSERT(RtlValidSid(Result));
    *Sid = Result;
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
RtlAllocateAndInitializeSid(
    _In_ PSID_IDENTIFIER_AUTHORITY IdentifierAuthority,
    _In_ UCHAR SubAuthorityCount,
    _In_ ULONG SubAuthority0,
    _In_ ULONG SubAuthority1,
    _In_ ULONG SubAuthority2,
    _In_ ULONG SubAuthority3,
    _In_ ULONG SubAuthority4,
    _In_ ULONG SubAuthority5,
    _In_ ULONG SubAuthority6,
    _In_ ULONG SubAuthority7,
    _Outptr_ PSID *Sid)
{
    ULONG SubAuthorities[] =
    {
        SubAuthority0, SubAuthority1, SubAuthority2, SubAuthority3,
        SubAuthority4, SubAuthority5, SubAuthority6, SubAuthority7
    };

    if (SubAuthorityCount > RTL_NUMBER_OF(SubAuthorities))
        return STATUS_INVALID_SID;
    return RtlAllocateAndInitializeSidEx(IdentifierAuthority, SubAuthorityCount, SubAuthorities, Sid);
}

PVOID
NTAPI
RtlFreeSid(
    _In_ _Post_invalid_ PSID Sid)
{
    PAGED_CODE_RTL();
    RtlpFreeMemory(Sid, TAG_SID);
    return NULL;
}

static
BOOLEAN
RtlpHasLargeAuthority(
    _In_ PISID Sid)
{
    return Sid->IdentifierAuthority.Value[0] != 0 || Sid->IdentifierAuthority.Value[1] != 0;
}

static
PWSTR
RtlpAppendSidNumber(
    _Out_ PWSTR Target,
    _In_ ULONGLONG Value,
    _In_ ULONG Base)
{
    WCHAR Digits[RTLP_MAX_DIGITS];
    ULONG Count = 0;

    do
    {
        Digits[Count++] = L"0123456789ABCDEF"[Value % Base];
        Value /= Base;
    } while (Value != 0);

    ASSERT(Count <= RTL_NUMBER_OF(Digits));
    while (Count != 0)
        *Target++ = Digits[--Count];
    return Target;
}

NTSTATUS
NTAPI
RtlLengthSidAsUnicodeString(
    _In_ PSID Sid,
    _Out_ PULONG StringLength)
{
    ULONG Chars;

    if (!RtlValidSid(Sid))
        return STATUS_INVALID_SID;

    Chars = RTLP_SID_LARGE_AUTHORITY_CHARS + ((PISID)Sid)->SubAuthorityCount * (sizeof("-4294967295") - 1);
    if (RtlpHasLargeAuthority(Sid))
        Chars += 4;
    *StringLength = Chars * sizeof(WCHAR);
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
RtlConvertSidToUnicodeString(
    _Inout_ PUNICODE_STRING String,
    _In_ PSID Sid,
    _In_ BOOLEAN AllocateBuffer)
{
    PISID Source = Sid;
    WCHAR Buffer[RTLP_SID_CHARS];
    ULONGLONG Authority = 0;
    PWSTR End = Buffer;
    ULONG Index, Length;

    PAGED_CODE_RTL();
    if (!RtlValidSid(Sid) || Source->Revision != SID_REVISION)
        return STATUS_INVALID_SID;

    for (Index = 0; Index < RTL_NUMBER_OF(Source->IdentifierAuthority.Value); Index++)
        Authority = (Authority << 8) | Source->IdentifierAuthority.Value[Index];

    *End++ = L'S';
    *End++ = L'-';
    End = RtlpAppendSidNumber(End, Source->Revision, 10);
    *End++ = L'-';
    if (RtlpHasLargeAuthority(Source))
    {
        *End++ = L'0';
        *End++ = L'x';
        End = RtlpAppendSidNumber(End, Authority, 16);
    }
    else
    {
        End = RtlpAppendSidNumber(End, Authority, 10);
    }
    for (Index = 0; Index < Source->SubAuthorityCount; Index++)
    {
        *End++ = L'-';
        End = RtlpAppendSidNumber(End, Source->SubAuthority[Index], 10);
    }

    ASSERT(End <= Buffer + RTL_NUMBER_OF(Buffer));
    Length = (ULONG)(End - Buffer) * sizeof(WCHAR);
    if (AllocateBuffer)
    {
        String->Buffer = RtlpAllocateStringMemory(Length + sizeof(UNICODE_NULL), TAG_USTR);
        if (String->Buffer == NULL)
            return STATUS_NO_MEMORY;
        String->MaximumLength = (USHORT)(Length + sizeof(UNICODE_NULL));
    }
    else if (Length >= String->MaximumLength)
    {
        return STATUS_BUFFER_OVERFLOW;
    }

    RtlCopyMemory(String->Buffer, Buffer, Length);
    String->Length = (USHORT)Length;
    if (String->MaximumLength - Length >= sizeof(UNICODE_NULL))
        String->Buffer[Length / sizeof(WCHAR)] = UNICODE_NULL;
    return STATUS_SUCCESS;
}

static
BOOLEAN
RtlpIsAppPackageSid(
    _In_ PSID Sid,
    _In_ ULONG BaseRid)
{
    static const SID_IDENTIFIER_AUTHORITY PackageAuthority = { SECURITY_APP_PACKAGE_AUTHORITY };

    return RtlValidSid(Sid) &&
           ((PISID)Sid)->SubAuthorityCount >= 2 &&
           ((PISID)Sid)->SubAuthority[0] == BaseRid &&
           RtlEqualMemory(&((PISID)Sid)->IdentifierAuthority, &PackageAuthority, sizeof(PackageAuthority));
}

BOOLEAN
NTAPI
RtlIsPackageSid(
    _In_ PSID Sid)
{
    return RtlpIsAppPackageSid(Sid, SECURITY_APP_PACKAGE_BASE_RID);
}

BOOLEAN
NTAPI
RtlIsCapabilitySid(
    _In_ PSID Sid)
{
    return RtlpIsAppPackageSid(Sid, SECURITY_CAPABILITY_BASE_RID);
}

NTSTATUS
NTAPI
RtlGetAppContainerSidType(
    _In_ PSID AppContainerSid,
    _Out_ PULONG AppContainerSidType)
{
    *AppContainerSidType = NotAppContainerSidType;
    if (!RtlIsPackageSid(AppContainerSid))
        return STATUS_NOT_APPCONTAINER;

    switch (((PISID)AppContainerSid)->SubAuthorityCount)
    {
        case SECURITY_APP_PACKAGE_RID_COUNT:
            *AppContainerSidType = ParentAppContainerSidType;
            return STATUS_SUCCESS;
        case SECURITY_CHILD_PACKAGE_RID_COUNT:
            *AppContainerSidType = ChildAppContainerSidType;
            return STATUS_SUCCESS;
        default:
            *AppContainerSidType = InvalidAppContainerSidType;
            return STATUS_NOT_APPCONTAINER;
    }
}

NTSTATUS
NTAPI
RtlGetAppContainerParent(
    _In_ PSID AppContainerSid,
    _Outptr_ PSID *AppContainerSidParent)
{
    ULONG Type;

    *AppContainerSidParent = NULL;
    if (!NT_SUCCESS(RtlGetAppContainerSidType(AppContainerSid, &Type)) || Type != ChildAppContainerSidType)
        return STATUS_INVALID_PARAMETER;

    return RtlAllocateAndInitializeSidEx(RtlIdentifierAuthoritySid(AppContainerSid), SECURITY_APP_PACKAGE_RID_COUNT,
                                         ((PISID)AppContainerSid)->SubAuthority, AppContainerSidParent);
}

BOOLEAN
NTAPI
RtlIsParentOfChildAppContainer(
    _In_ PSID ParentAppContainerSid,
    _In_ PSID ChildAppContainerSid)
{
    ULONG ParentType, ChildType;

    return NT_SUCCESS(RtlGetAppContainerSidType(ParentAppContainerSid, &ParentType)) &&
           NT_SUCCESS(RtlGetAppContainerSidType(ChildAppContainerSid, &ChildType)) &&
           ParentType == ParentAppContainerSidType &&
           ChildType == ChildAppContainerSidType &&
           RtlEqualMemory(((PISID)ParentAppContainerSid)->SubAuthority, ((PISID)ChildAppContainerSid)->SubAuthority,
                          SECURITY_APP_PACKAGE_RID_COUNT * sizeof(ULONG));
}
