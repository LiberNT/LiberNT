/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests that NtCreateUserProcess opens the image with the caller's access
 * COPYRIGHT:   Copyright 2026 mikuta0407 <mikuta0407@mikuta0407.net>
 */

#include "precomp.h"
#include <aclapi.h>
#include <strsafe.h>

static WCHAR ImagePath[MAX_PATH + 4];
static WCHAR SourcePath[MAX_PATH];
static ULONG CaseNumber;

static
BOOL
SetImageAccess(
    _In_ DWORD EveryoneAccess)
{
    EXPLICIT_ACCESSW Entries[2];
    SID_IDENTIFIER_AUTHORITY World = { SECURITY_WORLD_SID_AUTHORITY };
    SID_IDENTIFIER_AUTHORITY Creator = { SECURITY_CREATOR_SID_AUTHORITY };
    PSID Everyone = NULL, OwnerRights = NULL;
    PACL Acl = NULL;
    DWORD Error;

    if (!AllocateAndInitializeSid(&World, 1, SECURITY_WORLD_RID, 0, 0, 0, 0, 0, 0, 0, &Everyone))
        return FALSE;
    if (!AllocateAndInitializeSid(&Creator, 1, SECURITY_CREATOR_OWNER_RIGHTS_RID, 0, 0, 0, 0, 0, 0, 0, &OwnerRights))
    {
        FreeSid(Everyone);
        return FALSE;
    }

    ZeroMemory(Entries, sizeof(Entries));
    Entries[0].grfAccessPermissions = EveryoneAccess | DELETE;
    Entries[0].grfAccessMode = SET_ACCESS;
    Entries[0].Trustee.TrusteeForm = TRUSTEE_IS_SID;
    Entries[0].Trustee.ptstrName = (LPWSTR)Everyone;
    Entries[1].grfAccessPermissions = READ_CONTROL;
    Entries[1].grfAccessMode = SET_ACCESS;
    Entries[1].Trustee.TrusteeForm = TRUSTEE_IS_SID;
    Entries[1].Trustee.ptstrName = (LPWSTR)OwnerRights;

    Error = SetEntriesInAclW(2, Entries, NULL, &Acl);
    if (Error == ERROR_SUCCESS)
    {
        Error = SetNamedSecurityInfoW(ImagePath + 4, SE_FILE_OBJECT,
                                      DACL_SECURITY_INFORMATION | PROTECTED_DACL_SECURITY_INFORMATION,
                                      NULL, NULL, Acl, NULL);
        LocalFree(Acl);
    }
    FreeSid(OwnerRights);
    FreeSid(Everyone);
    SetLastError(Error);
    return (Error == ERROR_SUCCESS);
}

static
NTSTATUS
CreateImageProcess(
    _In_ BOOLEAN WantHandles,
    _In_ ACCESS_MASK AdditionalFileAccess,
    _Out_ PACCESS_MASK FileGranted,
    _Out_ PBOOLEAN Created)
{
    struct
    {
        SIZE_T TotalLength;
        PS_ATTRIBUTE Attributes[1];
    } List;
    PRTL_USER_PROCESS_PARAMETERS Parameters;
    OBJECT_BASIC_INFORMATION Basic;
    UNICODE_STRING Image;
    PS_CREATE_INFO Info;
    HANDLE Process = NULL, Thread = NULL;
    NTSTATUS Status;

    *FileGranted = 0;
    *Created = FALSE;

    RtlInitUnicodeString(&Image, ImagePath);
    Status = RtlCreateProcessParametersEx(&Parameters, &Image, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL,
                                          RTL_USER_PROCESS_PARAMETERS_NORMALIZED);
    if (!NT_SUCCESS(Status)) return Status;

    RtlZeroMemory(&List, sizeof(List));
    List.TotalLength = sizeof(List);
    List.Attributes[0].Attribute = PS_ATTRIBUTE_IMAGE_NAME;
    List.Attributes[0].Size = Image.Length;
    List.Attributes[0].ValuePtr = ImagePath;
    RtlZeroMemory(&Info, sizeof(Info));
    Info.Size = sizeof(Info);
    Info.InitState.AdditionalFileAccess = AdditionalFileAccess;
    Info.InitState.WriteOutputOnExit = WantHandles;
    Info.InitState.DetectManifest = WantHandles;

    Status = NtCreateUserProcess(&Process, &Thread, PROCESS_ALL_ACCESS, THREAD_ALL_ACCESS, NULL, NULL, 0,
                                 THREAD_CREATE_FLAGS_CREATE_SUSPENDED, Parameters, &Info,
                                 (PPS_ATTRIBUTE_LIST)&List);
    RtlDestroyProcessParameters(Parameters);

    if (Process != NULL)
    {
        *Created = TRUE;
        NtTerminateProcess(Process, 0);
        NtWaitForSingleObject(Process, FALSE, NULL);
        NtClose(Process);
    }
    if (Thread != NULL) NtClose(Thread);

    if (NT_SUCCESS(Status) && Info.State == PsCreateSuccess)
    {
        if (Info.SuccessState.FileHandle != NULL)
        {
            if (NT_SUCCESS(NtQueryObject(Info.SuccessState.FileHandle, ObjectBasicInformation,
                                         &Basic, sizeof(Basic), NULL)))
            {
                *FileGranted = Basic.GrantedAccess;
            }
            NtClose(Info.SuccessState.FileHandle);
        }
        if (Info.SuccessState.SectionHandle != NULL) NtClose(Info.SuccessState.SectionHandle);
    }
    else if (Info.State == PsCreateFailOnSectionCreate && Info.FailSection.FileHandle != NULL)
    {
        NtClose(Info.FailSection.FileHandle);
    }

    return Status;
}

static
VOID
TestCreate(
    _In_ DWORD EveryoneAccess,
    _In_ ACCESS_MASK AdditionalFileAccess,
    _In_ NTSTATUS Expected,
    _In_ ACCESS_MASK ExpectedGranted,
    _In_ PCSTR What)
{
    ACCESS_MASK Granted;
    BOOLEAN Created;
    NTSTATUS Status;

    wcscpy(ImagePath, L"\\??\\");
    GetTempPathW(MAX_PATH, ImagePath + 4);
    StringCchPrintfW(ImagePath + wcslen(ImagePath), ARRAYSIZE(ImagePath) - wcslen(ImagePath),
                     L"psimage%lu_%lu.exe", GetCurrentProcessId(), CaseNumber++);
    if (!CopyFileW(SourcePath, ImagePath + 4, FALSE))
    {
        skip("%s: CopyFileW failed: %lu\n", What, GetLastError());
        return;
    }

    if (!SetImageAccess(EveryoneAccess))
    {
        skip("%s: cannot set the image's access, error %lu\n", What, GetLastError());
        DeleteFileW(ImagePath + 4);
        return;
    }

    Status = CreateImageProcess(FALSE, AdditionalFileAccess, &Granted, &Created);
    ok(Status == Expected, "%s: NtCreateUserProcess returned 0x%lx\n", What, Status);
    ok(Created == NT_SUCCESS(Expected), "%s: process created %u\n", What, Created);

    Status = CreateImageProcess(TRUE, AdditionalFileAccess, &Granted, &Created);
    ok(Status == Expected, "%s: NtCreateUserProcess with handles returned 0x%lx\n", What, Status);
    ok(Created == NT_SUCCESS(Expected), "%s: process with handles created %u\n", What, Created);
    ok(Granted == ExpectedGranted, "%s: the file handle grants 0x%lx\n", What, Granted);

    DeleteFileW(ImagePath + 4);
}

START_TEST(UserProcessImageAccess)
{
    GetModuleFileNameW(NULL, SourcePath, MAX_PATH);

    TestCreate(FILE_GENERIC_READ | FILE_GENERIC_EXECUTE, 0, STATUS_SUCCESS,
               SYNCHRONIZE | FILE_EXECUTE, "read and execute");
    TestCreate(FILE_GENERIC_READ | FILE_GENERIC_EXECUTE, FILE_READ_DATA, STATUS_SUCCESS,
               SYNCHRONIZE | FILE_EXECUTE | FILE_READ_DATA, "read data asked");
    TestCreate(FILE_GENERIC_READ | FILE_GENERIC_EXECUTE, WRITE_DAC, STATUS_SUCCESS,
               SYNCHRONIZE | FILE_EXECUTE, "WRITE_DAC asked");
    TestCreate(FILE_GENERIC_READ | FILE_GENERIC_EXECUTE, FILE_WRITE_DATA, STATUS_SUCCESS,
               SYNCHRONIZE | FILE_EXECUTE, "write data asked");
    TestCreate(FILE_GENERIC_READ | FILE_GENERIC_EXECUTE, WRITE_DAC | FILE_READ_DATA, STATUS_SUCCESS,
               SYNCHRONIZE | FILE_EXECUTE, "WRITE_DAC and read data asked");
    TestCreate(FILE_GENERIC_READ, 0, STATUS_ACCESS_DENIED, 0, "no execute");
}
