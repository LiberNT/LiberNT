/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The hives Setup creates carry the security of system hives, not the one of the user who runs Setup
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include <winreg.h>
#include <sddl.h>
#include <strsafe.h>
#include <ndk/cmfuncs.h>
#include <ndk/obfuncs.h>
#include <ndk/sefuncs.h>
#include <registry.h>

#define REGISTRY_READ_CAPABILITY \
    L"S-1-15-3-1024-1065365936-1281604716-3511738428-1654721687-432734479-3232135806-4053264122-3456934681"

typedef struct _TEST_ACE
{
    PCWSTR Sid;
    ACCESS_MASK Mask;
    BOOLEAN DefaultHiveInherits;
} TEST_ACE;

static const TEST_ACE ExpectedAces[] =
{
    { L"S-1-5-32-545", KEY_READ, TRUE },
    { L"S-1-5-32-544", KEY_ALL_ACCESS, TRUE },
    { L"S-1-5-18", KEY_ALL_ACCESS, TRUE },
    { L"S-1-3-0", KEY_ALL_ACCESS, TRUE },
    { L"S-1-15-2-1", KEY_READ, FALSE },
    { REGISTRY_READ_CAPABILITY, KEY_READ, FALSE },
};

static VOID
CheckSid(_In_ PCWSTR Hive, _In_ PCSTR What, _In_opt_ PSID Sid, _In_ PCWSTR Expected)
{
    PWSTR Text = NULL;

    ok(Sid != NULL && ConvertSidToStringSidW(Sid, &Text), "%S: no %s\n", Hive, What);
    if (Text == NULL)
        return;
    ok(!wcscmp(Text, Expected), "%S: %s is %S, expected %S\n", Hive, What, Text, Expected);
    LocalFree(Text);
}

static VOID
CheckHiveRoot(_In_ PCWSTR Path, _In_ BOOLEAN DefaultHive)
{
    union
    {
        SECURITY_DESCRIPTOR_RELATIVE Descriptor;
        UCHAR Bytes[1024];
    } Security;
    SECURITY_DESCRIPTOR_CONTROL Control = 0;
    OBJECT_ATTRIBUTES ObjectAttributes;
    BOOLEAN Present = FALSE, Defaulted;
    PSID Owner = NULL, Group = NULL;
    PACCESS_ALLOWED_ACE Ace;
    UNICODE_STRING Name;
    PACL Dacl = NULL;
    ULONG Length, Revision, i;
    UCHAR Flags;
    HANDLE Key;
    NTSTATUS Status;

    RtlInitUnicodeString(&Name, Path);
    InitializeObjectAttributes(&ObjectAttributes, &Name, OBJ_CASE_INSENSITIVE, NULL, NULL);
    Status = NtOpenKey(&Key, READ_CONTROL, &ObjectAttributes);
    ok(Status == STATUS_SUCCESS, "%S: opening it returned 0x%lx\n", Path, Status);
    if (!NT_SUCCESS(Status))
        return;
    Status = NtQuerySecurityObject(Key,
                                   OWNER_SECURITY_INFORMATION | GROUP_SECURITY_INFORMATION | DACL_SECURITY_INFORMATION,
                                   &Security, sizeof(Security), &Length);
    NtClose(Key);
    ok(Status == STATUS_SUCCESS, "%S: its security returned 0x%lx\n", Path, Status);
    if (!NT_SUCCESS(Status))
        return;

    RtlGetOwnerSecurityDescriptor(&Security, &Owner, &Defaulted);
    CheckSid(Path, "owner", Owner, L"S-1-5-32-544");
    RtlGetGroupSecurityDescriptor(&Security, &Group, &Defaulted);
    CheckSid(Path, "group", Group, L"S-1-5-18");
    RtlGetControlSecurityDescriptor(&Security, &Control, &Revision);
    ok(Control & SE_DACL_PROTECTED, "%S: the DACL is open to inheritance (control 0x%x)\n", Path, Control);

    RtlGetDaclSecurityDescriptor(&Security, &Present, &Dacl, &Defaulted);
    ok(Present && Dacl != NULL, "%S: no DACL\n", Path);
    if (!Present || Dacl == NULL)
        return;
    ok(Dacl->AceCount == ARRAYSIZE(ExpectedAces), "%S: %u ACEs\n", Path, Dacl->AceCount);
    for (i = 0; i < min(Dacl->AceCount, ARRAYSIZE(ExpectedAces)); i++)
    {
        if (!NT_SUCCESS(RtlGetAce(Dacl, i, (PVOID *)&Ace)))
            break;
        Flags = !DefaultHive || ExpectedAces[i].DefaultHiveInherits ? CONTAINER_INHERIT_ACE : 0;
        ok(Ace->Header.AceType == ACCESS_ALLOWED_ACE_TYPE, "%S: ACE %lu has type %u\n", Path, i, Ace->Header.AceType);
        ok(Ace->Header.AceFlags == Flags, "%S: ACE %lu has flags 0x%x, expected 0x%x\n", Path, i, Ace->Header.AceFlags, Flags);
        ok(Ace->Mask == ExpectedAces[i].Mask, "%S: ACE %lu allows 0x%lx\n", Path, i, Ace->Mask);
        CheckSid(Path, "ACE", (PSID)&Ace->SidStart, ExpectedAces[i].Sid);
    }
}

START_TEST(HiveRootSecurity)
{
    static const PCWSTR Files[] = { L"SYSTEM", L"SOFTWARE", L"DEFAULT" };
    static const PCWSTR Suffixes[] = { L"", L".LOG1", L".LOG2", L".LOG", L".old" };
    WCHAR Base[MAX_PATH], Path[MAX_PATH], Root[MAX_PATH];
    UNICODE_STRING SystemRoot;
    NTSTATUS Status;
    ULONG i, j;

    GetTempPathW(ARRAYSIZE(Base), Base);
    StringCchCatW(Base, ARRAYSIZE(Base), L"LiberNTHiveRootSecurity");
    CreateDirectoryW(Base, NULL);
    StringCchPrintfW(Path, ARRAYSIZE(Path), L"%s\\System32", Base);
    CreateDirectoryW(Path, NULL);
    StringCchCatW(Path, ARRAYSIZE(Path), L"\\config");
    CreateDirectoryW(Path, NULL);
    StringCchPrintfW(Root, ARRAYSIZE(Root), L"\\??\\%s", Base);
    RtlInitUnicodeString(&SystemRoot, Root);

    Status = RegInitializeRegistry(&SystemRoot);
    if (Status == STATUS_PRIVILEGE_NOT_HELD)
    {
        skip("The backup and restore privileges are needed\n");
    }
    else
    {
        ok(Status == STATUS_SUCCESS, "RegInitializeRegistry returned 0x%lx\n", Status);
        CheckHiveRoot(L"\\Registry\\Machine\\USetup_SYSTEM", FALSE);
        CheckHiveRoot(L"\\Registry\\Machine\\USetup_SOFTWARE", FALSE);
        CheckHiveRoot(L"\\Registry\\User\\USetup_DEFAULT", TRUE);
        RegCleanupRegistry(&SystemRoot);
    }

    for (i = 0; i < ARRAYSIZE(Files); i++)
    {
        for (j = 0; j < ARRAYSIZE(Suffixes); j++)
        {
            StringCchPrintfW(Path, ARRAYSIZE(Path), L"%s\\System32\\config\\%s%s", Base, Files[i], Suffixes[j]);
            SetFileAttributesW(Path, FILE_ATTRIBUTE_NORMAL);
            DeleteFileW(Path);
        }
    }
    StringCchPrintfW(Path, ARRAYSIZE(Path), L"%s\\System32\\config", Base);
    RemoveDirectoryW(Path);
    StringCchPrintfW(Path, ARRAYSIZE(Path), L"%s\\System32", Base);
    RemoveDirectoryW(Path);
    RemoveDirectoryW(Base);
}
