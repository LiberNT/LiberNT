/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test which tokens share the handles a low box token keeps, and for how long
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#include <ndk/obfuncs.h>
#include <ndk/sefuncs.h>

static UCHAR Package[SECURITY_MAX_SID_SIZE];
static UCHAR OtherPackage[SECURITY_MAX_SID_SIZE];
static HANDLE Directory;
static HANDLE Own;

static ULONG
CountHandles(VOID)
{
    OBJECT_BASIC_INFORMATION Basic = {0};
    NTSTATUS Status = NtQueryObject(Directory, ObjectBasicInformation, &Basic, sizeof(Basic), NULL);

    ok_ntstatus(Status, STATUS_SUCCESS);
    return Basic.HandleCount;
}

static HANDLE
CreateLowBox(ULONG Line, HANDLE Base, PSID Sid, ULONG Count, NTSTATUS Expected)
{
    HANDLE Handles[2] = {Directory, Directory};
    HANDLE Token = NULL;
    NTSTATUS Status;

    Status = NtCreateLowBoxToken(&Token, Base, TOKEN_ALL_ACCESS, NULL, Sid, 0, NULL, Count, Count ? Handles : NULL);
    ok_(__FILE__, Line)(Status == Expected, "status 0x%lx, expected 0x%lx\n", Status, Expected);
    return NT_SUCCESS(Status) ? Token : NULL;
}

#define LOWBOX(Count) CreateLowBox(__LINE__, Own, Package, Count, STATUS_SUCCESS)
#define HANDLES(Expected) do { ULONG Count_ = CountHandles(); ok(Count_ == (Expected), "%lu handles, expected %u\n", Count_, Expected); } while (0)

START_TEST(LowBoxHandles)
{
    SID_IDENTIFIER_AUTHORITY Authority = {SECURITY_APP_PACKAGE_AUTHORITY};
    HANDLE First, Second, Third, Copy, Bad = (HANDLE)(ULONG_PTR)0x7770;
    UNICODE_STRING String, Name;
    OBJECT_ATTRIBUTES Attributes;
    WCHAR Path[256];
    NTSTATUS Status;
    ULONG i;

    RtlInitializeSid(Package, &Authority, SECURITY_APP_PACKAGE_RID_COUNT);
    for (i = 0; i < SECURITY_APP_PACKAGE_RID_COUNT; i++)
        *RtlSubAuthoritySid(Package, i) = i == 0 ? SECURITY_APP_PACKAGE_BASE_RID : 7300 + i;
    *RtlSubAuthoritySid(Package, 2) = GetCurrentProcessId();

    RtlCopySid(sizeof(OtherPackage), OtherPackage, Package);
    ++*RtlSubAuthoritySid(OtherPackage, 1);

    Status = NtOpenProcessToken(NtCurrentProcess(), TOKEN_ALL_ACCESS, &Own);
    ok_ntstatus(Status, STATUS_SUCCESS);
    Status = RtlConvertSidToUnicodeString(&String, Package, TRUE);
    ok_ntstatus(Status, STATUS_SUCCESS);
    StringCchPrintfW(Path, RTL_NUMBER_OF(Path), L"\\Sessions\\%lu\\AppContainerNamedObjects\\%wZ", NtCurrentPeb()->SessionId, &String);
    RtlFreeUnicodeString(&String);
    RtlInitUnicodeString(&Name, Path);
    InitializeObjectAttributes(&Attributes, &Name, OBJ_CASE_INSENSITIVE, NULL, NULL);
    Status = NtCreateDirectoryObject(&Directory, DIRECTORY_ALL_ACCESS, &Attributes);
    if (Status == STATUS_ACCESS_DENIED)
    {
        skip("Only an administrator can make the directory\n");
        NtClose(Own);
        return;
    }
    ok_ntstatus(Status, STATUS_SUCCESS);
    HANDLES(1);

    First = LOWBOX(1);
    HANDLES(2);
    Second = LOWBOX(1);
    HANDLES(2);
    Status = NtDuplicateToken(First, TOKEN_ALL_ACCESS, NULL, FALSE, TokenPrimary, &Copy);
    ok_ntstatus(Status, STATUS_SUCCESS);
    HANDLES(2);
    NtClose(First);
    HANDLES(2);
    NtClose(Second);
    HANDLES(2);
    NtClose(Copy);
    HANDLES(1);

    First = LOWBOX(0);
    HANDLES(1);
    Second = LOWBOX(1);
    HANDLES(2);
    Third = LOWBOX(2);
    HANDLES(2);
    NtClose(Second);
    NtClose(Third);
    HANDLES(2);
    NtClose(First);
    HANDLES(1);

    First = LOWBOX(2);
    HANDLES(3);
    Second = LOWBOX(1);
    Third = LOWBOX(0);
    HANDLES(3);
    NtClose(First);
    NtClose(Second);
    HANDLES(3);
    NtClose(Third);
    HANDLES(1);

    First = LOWBOX(1);
    Status = NtCreateLowBoxToken(&Second, Own, TOKEN_ALL_ACCESS, NULL, Package, 0, NULL, 1, &Bad);
    ok_ntstatus(Status, STATUS_INVALID_HANDLE);
    HANDLES(2);
    NtClose(First);
    HANDLES(1);

    /* On Windows 11 a refused call keeps the entry of its base token open, so that token has another package */
    First = CreateLowBox(__LINE__, Own, OtherPackage, 0, STATUS_SUCCESS);
    CreateLowBox(__LINE__, First, OtherPackage, 0, STATUS_ACCESS_DENIED);
    CreateLowBox(__LINE__, First, Package, 0, STATUS_ACCESS_DENIED);
    CreateLowBox(__LINE__, First, Package, 1, STATUS_ACCESS_DENIED);
    HANDLES(1);
    NtClose(First);

    NtClose(Directory);
    NtClose(Own);
}
