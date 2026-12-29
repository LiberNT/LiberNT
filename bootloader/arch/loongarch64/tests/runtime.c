/*
 * PROJECT:     LiberNT Native API tests
 * LICENSE:     GPL-3.0 (https://spdx.org/licenses/GPL-3.0)
 * PURPOSE:     Exercise the formatting and security descriptor APIs used by Session Manager
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define WIN32_NO_STATUS
#define NTOS_MODE_USER
#include <windef.h>
#include <ndk/kefuncs.h>
#include <ndk/rtlfuncs.h>
#include <stdio.h>
#include <string.h>

NTSTATUS CheckSessionSecurity(VOID);
NTSTATUS CheckBootRegistry(VOID);
NTSTATUS CheckBootFiles(VOID);
NTSTATUS CheckSessionConfiguration(VOID);
BOOLEAN CheckChildParameters(VOID);
extern const UCHAR NativeStartupReturn[];

static BOOLEAN
CheckCountedPrint(PCSTR Format, PCWSTR WideFormat, ...)
{
    CHAR Narrow[sizeof("6264")];
    WCHAR Wide[RTL_NUMBER_OF(L"6264")];
    va_list Args;
    int Count;

    va_start(Args, WideFormat);
    Count = _vsnprintf(Narrow, sizeof(Narrow), Format, Args);
    va_end(Args);
    if (Count != 4 || Narrow[4] || _stricmp(Narrow, "6264") != 0)
        return FALSE;
    va_start(Args, WideFormat);
    Count = _vsnwprintf(Wide, RTL_NUMBER_OF(Wide), WideFormat, Args);
    va_end(Args);
    return Count == 4 && !Wide[4] && _wcsicmp(Wide, L"6264") == 0;
}

static BOOLEAN
CheckFormatting(VOID)
{
    CHAR Subsystem[sizeof("Type 0x00000001")];
    WCHAR Revision[RTL_NUMBER_OF(L"6264")];

    return sprintf(Subsystem, "Type 0x%08lx", (ULONG)IMAGE_SUBSYSTEM_NATIVE) == sizeof(Subsystem) - 1 &&
           !Subsystem[sizeof(Subsystem) - 1] && _stricmp(Subsystem, "Type 0x00000001") == 0 &&
           _swprintf(Revision, L"%04x", IMAGE_FILE_MACHINE_LOONGARCH64) == 4 &&
           !Revision[4] && _wcsicmp(Revision, L"6264") == 0 &&
           CheckCountedPrint("%04x", L"%04x", IMAGE_FILE_MACHINE_LOONGARCH64);
}

static BOOLEAN
CheckDescriptors(VOID)
{
    SID_IDENTIFIER_AUTHORITY Authority = SECURITY_NT_AUTHORITY;
    SECURITY_DESCRIPTOR Descriptor;
    ACL Sacl;
    struct
    {
        ACL Header;
        ACCESS_ALLOWED_ACE Ace;
        UCHAR SidTail[sizeof(SID) - sizeof(ULONG)];
    } Dacl;
    SID Sid;
    PVOID Entry = NULL;

    C_ASSERT(sizeof(Sid) == FIELD_OFFSET(SID, SubAuthority) + sizeof(ULONG));
    C_ASSERT(sizeof(Dacl) == sizeof(ACL) + FIELD_OFFSET(ACCESS_ALLOWED_ACE, SidStart) + sizeof(Sid));
    if (!NT_SUCCESS(RtlInitializeSid(&Sid, &Authority, 1)) || RtlLengthSid(&Sid) != sizeof(Sid) ||
        Sid.Revision != SID_REVISION || Sid.SubAuthorityCount != 1)
    {
        return FALSE;
    }

    Sid.SubAuthority[0] = SECURITY_LOCAL_SYSTEM_RID;
    if (!NT_SUCCESS(RtlCreateAcl(&Dacl.Header, sizeof(Dacl), ACL_REVISION)) ||
        !NT_SUCCESS(RtlCreateAcl(&Sacl, sizeof(Sacl), ACL_REVISION)) ||
        Dacl.Header.AceCount || Dacl.Header.AclSize != sizeof(Dacl) || Sacl.AceCount ||
        NT_SUCCESS(RtlGetAce(&Sacl, 0, &Entry)))
    {
        return FALSE;
    }
    if (!NT_SUCCESS(RtlAddAccessAllowedAce(&Dacl.Header, ACL_REVISION, GENERIC_READ, &Sid)) ||
        !RtlValidAcl(&Dacl.Header) || Dacl.Header.AceCount != 1 ||
        !NT_SUCCESS(RtlGetAce(&Dacl.Header, 0, &Entry)) || Entry != &Dacl.Ace ||
        Dacl.Ace.Header.AceType != ACCESS_ALLOWED_ACE_TYPE || Dacl.Ace.Header.AceFlags ||
        Dacl.Ace.Header.AceSize != sizeof(Dacl) - sizeof(ACL) || Dacl.Ace.Mask != GENERIC_READ ||
        memcmp(&Dacl.Ace.SidStart, &Sid, sizeof(Sid)) != 0 ||
        !NT_SUCCESS(RtlCreateSecurityDescriptor(&Descriptor, SECURITY_DESCRIPTOR_REVISION)) ||
        Descriptor.Control || Descriptor.Owner || Descriptor.Group || Descriptor.Dacl || Descriptor.Sacl)
    {
        return FALSE;
    }
    return NT_SUCCESS(RtlSetDaclSecurityDescriptor(&Descriptor, TRUE, &Dacl.Header, FALSE)) &&
           NT_SUCCESS(RtlSetSaclSecurityDescriptor(&Descriptor, TRUE, &Sacl, FALSE)) &&
           Descriptor.Dacl == &Dacl.Header && Descriptor.Sacl == &Sacl &&
           Descriptor.Control == (SE_DACL_PRESENT | SE_SACL_PRESENT);
}

BOOLEAN
CheckNativeRuntime(VOID)
{
    return CheckFormatting() && CheckDescriptors();
}

static BOOLEAN
CheckProcessLabel(VOID)
{
    SID_IDENTIFIER_AUTHORITY Authority = {SECURITY_MANDATORY_LABEL_AUTHORITY};
    PSID Label = NULL;
    struct
    {
        ACL Header;
        SYSTEM_MANDATORY_LABEL_ACE Ace;
        UCHAR Tail[sizeof(SID) - sizeof(ULONG)];
    } Sacl = {0};
    PVOID Entry = NULL;
    BOOLEAN Passed;
    NTSTATUS Status;

    Status = RtlAllocateAndInitializeSid(&Authority,
                                        1,
                                        SECURITY_MANDATORY_UNTRUSTED_RID,
                                        0,
                                        0,
                                        0,
                                        0,
                                        0,
                                        0,
                                        0,
                                        &Label);
    if (!NT_SUCCESS(Status))
        return FALSE;
    Passed = RtlValidSid(Label) && RtlLengthSid(Label) == sizeof(SID) &&
             NT_SUCCESS(RtlCreateAcl(&Sacl.Header, sizeof(Sacl), ACL_REVISION)) &&
             NT_SUCCESS(RtlAddMandatoryAce(&Sacl.Header,
                                           ACL_REVISION,
                                           0,
                                           Label,
                                           SYSTEM_MANDATORY_LABEL_ACE_TYPE,
                                           SYSTEM_MANDATORY_LABEL_NO_WRITE_UP)) &&
             RtlValidAcl(&Sacl.Header) && Sacl.Header.AceCount == 1 &&
             NT_SUCCESS(RtlGetAce(&Sacl.Header, 0, &Entry)) && Entry == &Sacl.Ace &&
             Sacl.Ace.Header.AceType == SYSTEM_MANDATORY_LABEL_ACE_TYPE &&
             Sacl.Ace.Header.AceSize == sizeof(Sacl) - sizeof(ACL) &&
             Sacl.Ace.Mask == SYSTEM_MANDATORY_LABEL_NO_WRITE_UP &&
             memcmp(&Sacl.Ace.SidStart, Label, sizeof(SID)) == 0;
    RtlFreeSid(Label);
    return Passed;
}

static BOOLEAN
CheckReservedRegister(VOID)
{
    ULONG64 Value = 0x5a5aa5a55a5aa5a5ULL, Kept;
    ULONG Number;

    __asm__ volatile ("move $r21, %0" : : "r"(Value) : "memory");
    Number = NtGetCurrentProcessorNumber();
    __asm__ volatile ("move %0, $r21" : "=r"(Kept) : : "memory");
    return Number == 0 && Kept == Value;
}

NTSTATUS
__cdecl
_main(int Count, PCHAR *Arguments, PCHAR *Environment, ULONG DebugFlags)
{
    UNICODE_STRING Image;
    PVOID Callers[3];
    BOOLEAN Passed;
    NTSTATUS Status;

    /* Walk from RtlWalkFrameChain through _main and the shared NtProcessStartup. */
    if (RtlWalkFrameChain(Callers, RTL_NUMBER_OF(Callers), 0) != RTL_NUMBER_OF(Callers) ||
        Callers[1] != __builtin_return_address(0) || Callers[2] != NativeStartupReturn)
    {
        return STATUS_BAD_STACK;
    }
    if (DebugFlags || Count != 2 || !Arguments || !Arguments[0] || !Arguments[1] ||
        Arguments[2] || !Environment || !Environment[0] || Environment[1] ||
        strcmp(Arguments[0], "\\SystemRoot\\System32\\native.exe") != 0 ||
        strcmp(Arguments[1], "/test") != 0 || strcmp(Environment[0], "LIBERNT_TEST=LA64") != 0)
    {
        return STATUS_INVALID_PARAMETER;
    }
    if (!RtlCreateUnicodeString(&Image, L"\\SystemRoot\\System32\\native.exe"))
        return STATUS_NO_MEMORY;
    Passed = RtlEqualUnicodeString(&Image, &RtlGetCurrentPeb()->ProcessParameters->ImagePathName, FALSE);
    RtlFreeUnicodeString(&Image);
    if (!Passed || !CheckProcessLabel())
        return STATUS_UNSUCCESSFUL;
    if (!CheckReservedRegister())
        return STATUS_CONTEXT_MISMATCH;
    if (!CheckChildParameters())
        return STATUS_UNSUCCESSFUL;
    Status = CheckSessionSecurity();
    if (!NT_SUCCESS(Status))
        return Status;
    Status = CheckBootRegistry();
    if (!NT_SUCCESS(Status))
        return Status;
    Status = CheckBootFiles();
    if (!NT_SUCCESS(Status))
        return Status;
    return CheckSessionConfiguration();
}
