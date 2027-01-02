/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The DOS devices directory of a logon session
 * COPYRIGHT:   Copyright 2026 mikuta0407 <mikuta0407@mikuta0407.net>
 */

#include "precomp.h"

static
HANDLE
OpenDirectory(
    _In_ PCWSTR Path)
{
    OBJECT_ATTRIBUTES ObjectAttributes;
    UNICODE_STRING Name;
    HANDLE Handle = NULL;
    NTSTATUS Status;

    RtlInitUnicodeString(&Name, Path);
    InitializeObjectAttributes(&ObjectAttributes, &Name, OBJ_CASE_INSENSITIVE, NULL, NULL);
    Status = NtOpenDirectoryObject(&Handle, DIRECTORY_QUERY | READ_CONTROL, &ObjectAttributes);
    ok_hex(Status, STATUS_SUCCESS);
    return NT_SUCCESS(Status) ? Handle : NULL;
}

static
BOOLEAN
NameIs(
    _In_ HANDLE Handle,
    _In_ PCWSTR Expected)
{
    UCHAR Buffer[512];
    UNICODE_STRING Wanted;
    ULONG Length;

    RtlInitUnicodeString(&Wanted, Expected);
    if (!NT_SUCCESS(NtQueryObject(Handle, ObjectNameInformation, Buffer, sizeof(Buffer), &Length))) return FALSE;
    return RtlEqualUnicodeString(&((POBJECT_NAME_INFORMATION)Buffer)->Name, &Wanted, TRUE);
}

static
VOID
CheckAce(
    _In_ PACL Dacl,
    _In_ ULONG Index,
    _In_ UCHAR Flags,
    _In_ ACCESS_MASK Mask,
    _In_ PSID Sid)
{
    PACCESS_ALLOWED_ACE Ace;

    if (!NT_SUCCESS(RtlGetAce(Dacl, Index, (PVOID *)&Ace)))
    {
        ok(FALSE, "no ACE %lu\n", Index);
        return;
    }

    ok(Ace->Header.AceType == ACCESS_ALLOWED_ACE_TYPE, "ACE %lu type %u\n", Index, Ace->Header.AceType);
    ok(Ace->Header.AceFlags == Flags, "ACE %lu flags 0x%x\n", Index, Ace->Header.AceFlags);
    ok(Ace->Mask == Mask, "ACE %lu mask 0x%lx\n", Index, Ace->Mask);
    ok(RtlEqualSid((PSID)&Ace->SidStart, Sid), "ACE %lu names another SID\n", Index);
}

static
VOID
CheckDescriptor(
    _In_ HANDLE Directory,
    _In_ PSID User)
{
    SID_IDENTIFIER_AUTHORITY NtAuthority = { SECURITY_NT_AUTHORITY };
    SID_IDENTIFIER_AUTHORITY CreatorAuthority = { SECURITY_CREATOR_SID_AUTHORITY };
    PSID System = NULL, Admins = NULL, CreatorOwner = NULL;
    ULONG Buffer[1024 / sizeof(ULONG)];
    PSECURITY_DESCRIPTOR Descriptor = (PSECURITY_DESCRIPTOR)Buffer;
    BOOLEAN Present, Defaulted;
    ULONG Length;
    PSID Owner;
    PACL Dacl;
    NTSTATUS Status;

    Status = NtQuerySecurityObject(Directory, OWNER_SECURITY_INFORMATION | DACL_SECURITY_INFORMATION,
                                   Descriptor, sizeof(Buffer), &Length);
    ok_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status)) return;

    RtlAllocateAndInitializeSid(&NtAuthority, 1, SECURITY_LOCAL_SYSTEM_RID, 0, 0, 0, 0, 0, 0, 0, &System);
    RtlAllocateAndInitializeSid(&NtAuthority, 2, SECURITY_BUILTIN_DOMAIN_RID, DOMAIN_ALIAS_RID_ADMINS, 0, 0, 0, 0, 0, 0, &Admins);
    RtlAllocateAndInitializeSid(&CreatorAuthority, 1, SECURITY_CREATOR_OWNER_RID, 0, 0, 0, 0, 0, 0, 0, &CreatorOwner);

    ok(NT_SUCCESS(RtlGetOwnerSecurityDescriptor(Descriptor, &Owner, &Defaulted)) && Owner && RtlEqualSid(Owner, User),
       "the directory is not owned by the user\n");

    Status = RtlGetDaclSecurityDescriptor(Descriptor, &Present, &Dacl, &Defaulted);
    ok(NT_SUCCESS(Status) && Present && Dacl, "no DACL\n");
    if (NT_SUCCESS(Status) && Present && Dacl)
    {
        ok_dec(Dacl->AceCount, 4);
        CheckAce(Dacl, 0, OBJECT_INHERIT_ACE | CONTAINER_INHERIT_ACE, DIRECTORY_ALL_ACCESS, System);
        CheckAce(Dacl, 1, OBJECT_INHERIT_ACE | CONTAINER_INHERIT_ACE, DIRECTORY_ALL_ACCESS, Admins);
        CheckAce(Dacl, 2, 0, DIRECTORY_ALL_ACCESS, User);
        CheckAce(Dacl, 3, OBJECT_INHERIT_ACE | CONTAINER_INHERIT_ACE | INHERIT_ONLY_ACE, GENERIC_ALL, CreatorOwner);
    }

    RtlFreeSid(System);
    RtlFreeSid(Admins);
    RtlFreeSid(CreatorOwner);
}

static
VOID
CheckLinks(
    _In_ PCWSTR Own)
{
    OBJECT_ATTRIBUTES ObjectAttributes;
    UNICODE_STRING Name, Target;
    WCHAR Buffer[MAX_PATH], Path[MAX_PATH];
    HANDLE Link, Other;
    NTSTATUS Status;

    RtlInitUnicodeString(&Name, L"\\??\\Global");
    InitializeObjectAttributes(&ObjectAttributes, &Name, OBJ_CASE_INSENSITIVE, NULL, NULL);
    Status = NtOpenSymbolicLinkObject(&Link, SYMBOLIC_LINK_QUERY, &ObjectAttributes);
    ok_hex(Status, STATUS_SUCCESS);
    if (NT_SUCCESS(Status))
    {
        UNICODE_STRING Global = RTL_CONSTANT_STRING(L"\\GLOBAL??");

        ok(NameIs(Link, StringCbPrintfW(Path, sizeof(Path), L"%s\\Global", Own) == S_OK ? Path : L""),
           "Global is not in the logon directory\n");
        RtlInitEmptyUnicodeString(&Target, Buffer, sizeof(Buffer));
        Status = NtQuerySymbolicLinkObject(Link, &Target, NULL);
        ok_hex(Status, STATUS_SUCCESS);
        ok(RtlEqualUnicodeString(&Target, &Global, TRUE), "Global points to %s\n",
           wine_dbgstr_wn(Target.Buffer, Target.Length / sizeof(WCHAR)));
        NtClose(Link);
    }

    StringCbPrintfW(Buffer, sizeof(Buffer), L"\\??\\ObDosDevicesLuid%lu", HandleToUlong(NtCurrentTeb()->ClientId.UniqueProcess));
    RtlInitUnicodeString(&Name, Buffer);
    RtlInitUnicodeString(&Target, L"\\Device\\Null");
    InitializeObjectAttributes(&ObjectAttributes, &Name, OBJ_CASE_INSENSITIVE, NULL, NULL);
    Status = NtCreateSymbolicLinkObject(&Link, SYMBOLIC_LINK_ALL_ACCESS, &ObjectAttributes, &Target);
    ok_hex(Status, STATUS_SUCCESS);
    if (NT_SUCCESS(Status))
    {
        StringCbPrintfW(Path, sizeof(Path), L"%s\\%s", Own, Buffer + 4);
        ok(NameIs(Link, Path), "the link is not in the logon directory\n");

        StringCbPrintfW(Path, sizeof(Path), L"\\GLOBAL??\\%s", Buffer + 4);
        RtlInitUnicodeString(&Name, Path);
        Status = NtOpenSymbolicLinkObject(&Other, SYMBOLIC_LINK_QUERY, &ObjectAttributes);
        ok_hex(Status, STATUS_OBJECT_NAME_NOT_FOUND);
        if (NT_SUCCESS(Status)) NtClose(Other);
        NtClose(Link);
    }

    RtlInitUnicodeString(&Name, L"\\??\\C:");
    InitializeObjectAttributes(&ObjectAttributes, &Name, OBJ_CASE_INSENSITIVE, NULL, NULL);
    Status = NtOpenSymbolicLinkObject(&Link, SYMBOLIC_LINK_QUERY, &ObjectAttributes);
    ok_hex(Status, STATUS_SUCCESS);
    if (NT_SUCCESS(Status))
    {
        ok(NameIs(Link, L"\\GLOBAL??\\C:"), "C: is not the global one\n");
        NtClose(Link);
    }
}

START_TEST(ObDosDevicesLuid)
{
    ULONG Buffer[256 / sizeof(ULONG)];
    TOKEN_STATISTICS Statistics;
    WCHAR Own[64];
    HANDLE Token, Directory;
    ULONG Length;
    NTSTATUS Status;

    Status = NtOpenProcessToken(NtCurrentProcess(), TOKEN_QUERY, &Token);
    ok_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status)) return;

    Status = NtQueryInformationToken(Token, TokenStatistics, &Statistics, sizeof(Statistics), &Length);
    ok_hex(Status, STATUS_SUCCESS);
    if (NT_SUCCESS(Status))
        Status = NtQueryInformationToken(Token, TokenUser, Buffer, sizeof(Buffer), &Length);
    ok_hex(Status, STATUS_SUCCESS);
    NtClose(Token);
    if (!NT_SUCCESS(Status)) return;

    StringCbPrintfW(Own, sizeof(Own), L"\\Sessions\\0\\DosDevices\\%08lx-%08lx",
                    Statistics.AuthenticationId.HighPart, Statistics.AuthenticationId.LowPart);

    Directory = OpenDirectory(L"\\??");
    if (Directory != NULL)
    {
        ok(NameIs(Directory, Own), "\\?? is not the directory of the logon session\n");
        CheckDescriptor(Directory, ((PTOKEN_USER)Buffer)->User.Sid);
        NtClose(Directory);
    }

    CheckLinks(Own);
}
