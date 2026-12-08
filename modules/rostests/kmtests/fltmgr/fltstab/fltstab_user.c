/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Filter manager stability test, user-mode part: drives the
 *              name-provider recursion and query-only open scenarios
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */

#include <kmt_test.h>

#include "fltstab.h"

/* Native ABI types for the direct attribute-query syscalls. Defined locally
 * so the test does not depend on internal headers in user mode. */
typedef struct _FLTSTAB_UNICODE_STRING
{
    USHORT Length;
    USHORT MaximumLength;
    PWCH Buffer;
} FLTSTAB_UNICODE_STRING, *PFLTSTAB_UNICODE_STRING;

typedef struct _FLTSTAB_OBJECT_ATTRIBUTES
{
    ULONG Length;
    HANDLE RootDirectory;
    PFLTSTAB_UNICODE_STRING ObjectName;
    ULONG Attributes;
    PVOID SecurityDescriptor;
    PVOID SecurityQualityOfService;
} FLTSTAB_OBJECT_ATTRIBUTES, *PFLTSTAB_OBJECT_ATTRIBUTES;

typedef struct _FLTSTAB_FILE_BASIC_INFORMATION
{
    LARGE_INTEGER CreationTime;
    LARGE_INTEGER LastAccessTime;
    LARGE_INTEGER LastWriteTime;
    LARGE_INTEGER ChangeTime;
    ULONG FileAttributes;
} FLTSTAB_FILE_BASIC_INFORMATION, *PFLTSTAB_FILE_BASIC_INFORMATION;

typedef struct _FLTSTAB_FILE_NETWORK_OPEN_INFORMATION
{
    LARGE_INTEGER CreationTime;
    LARGE_INTEGER LastAccessTime;
    LARGE_INTEGER LastWriteTime;
    LARGE_INTEGER ChangeTime;
    LARGE_INTEGER AllocationSize;
    LARGE_INTEGER EndOfFile;
    ULONG FileAttributes;
} FLTSTAB_FILE_NETWORK_OPEN_INFORMATION, *PFLTSTAB_FILE_NETWORK_OPEN_INFORMATION;

typedef NTSTATUS (NTAPI *PFN_NT_QUERY_ATTRIBUTES_FILE)(
    PFLTSTAB_OBJECT_ATTRIBUTES, PFLTSTAB_FILE_BASIC_INFORMATION);
typedef NTSTATUS (NTAPI *PFN_NT_QUERY_FULL_ATTRIBUTES_FILE)(
    PFLTSTAB_OBJECT_ATTRIBUTES, PFLTSTAB_FILE_NETWORK_OPEN_INFORMATION);
typedef NTSTATUS (NTAPI *PFN_NT_DELETE_FILE)(PFLTSTAB_OBJECT_ATTRIBUTES);

#define FLTSTAB_OBJ_CASE_INSENSITIVE 0x00000040

static PFN_NT_QUERY_ATTRIBUTES_FILE pNtQueryAttributesFile;
static PFN_NT_QUERY_FULL_ATTRIBUTES_FILE pNtQueryFullAttributesFile;
static PFN_NT_DELETE_FILE pNtDeleteFile;

static SC_HANDLE ScmHandle;
static SC_HANDLE ShimService;
static BOOLEAN ShimRunning;

static
DWORD
LoadShimDriver(VOID)
{
    WCHAR DriverPath[MAX_PATH];
    DWORD Error = ERROR_SUCCESS;

    ScmHandle = OpenSCManagerW(NULL, NULL, SC_MANAGER_CONNECT | SC_MANAGER_CREATE_SERVICE);
    if (ScmHandle == NULL)
    {
        return GetLastError();
    }

    if (!GetModuleFileNameW(NULL, DriverPath, RTL_NUMBER_OF(DriverPath)))
    {
        return GetLastError();
    }
    if (wcsrchr(DriverPath, L'\\') == NULL)
    {
        return ERROR_INVALID_NAME;
    }
    wcsrchr(DriverPath, L'\\')[1] = L'\0';
    StringCbCatW(DriverPath, sizeof(DriverPath), L"fltstabshim_drv.sys");
    if (GetFileAttributesW(DriverPath) == INVALID_FILE_ATTRIBUTES)
    {
        return ERROR_FILE_NOT_FOUND;
    }

    ShimService = CreateServiceW(ScmHandle,
                                 L"Kmtest-FltStabShim",
                                 L"Kmtest-FltStabShim",
                                 SERVICE_START | SERVICE_STOP | SERVICE_QUERY_STATUS | DELETE,
                                 SERVICE_FILE_SYSTEM_DRIVER,
                                 SERVICE_DEMAND_START,
                                 SERVICE_ERROR_NORMAL,
                                 DriverPath,
                                 NULL, NULL, NULL, NULL, NULL);
    if (ShimService == NULL)
    {
        Error = GetLastError();
        if (Error == ERROR_SERVICE_EXISTS)
        {
            ShimService = OpenServiceW(ScmHandle, L"Kmtest-FltStabShim",
                                       SERVICE_START | SERVICE_STOP | SERVICE_QUERY_STATUS | DELETE);
            if (ShimService == NULL)
            {
                return GetLastError();
            }
        }
        else
        {
            return Error;
        }
    }

    if (!StartServiceW(ShimService, 0, NULL))
    {
        Error = GetLastError();
        if (Error != ERROR_SERVICE_ALREADY_RUNNING)
        {
            return Error;
        }
    }
    ShimRunning = TRUE;
    return ERROR_SUCCESS;
}

static
VOID
UnloadShimDriver(VOID)
{
    SERVICE_STATUS Status;

    if (ShimService != NULL)
    {
        if (ShimRunning)
        {
            ControlService(ShimService, SERVICE_CONTROL_STOP, &Status);
        }
        DeleteService(ShimService);
        CloseServiceHandle(ShimService);
        ShimService = NULL;
    }
    if (ScmHandle != NULL)
    {
        CloseServiceHandle(ScmHandle);
        ScmHandle = NULL;
    }
}

static
VOID
InitObjectAttributes(
    _Out_ PFLTSTAB_OBJECT_ATTRIBUTES Attributes,
    _In_ PFLTSTAB_UNICODE_STRING Name)
{
    RtlZeroMemory(Attributes, sizeof(*Attributes));
    Attributes->Length = sizeof(*Attributes);
    Attributes->ObjectName = Name;
    Attributes->Attributes = FLTSTAB_OBJ_CASE_INSENSITIVE;
}

static
VOID
InitNtPath(
    _Out_ PFLTSTAB_UNICODE_STRING NtName,
    _In_ PCWSTR Win32Path)
{
    static WCHAR Prefix[] = L"\\??\\";
    static WCHAR NtPath[2 * MAX_PATH];

    StringCbPrintfW(NtPath, sizeof(NtPath), L"%ls%ls", Prefix, Win32Path);
    NtName->Buffer = NtPath;
    NtName->Length = (USHORT)(wcslen(NtPath) * sizeof(WCHAR));
    NtName->MaximumLength = NtName->Length + sizeof(WCHAR);
}

START_TEST(FltStab)
{
    WCHAR Directory[MAX_PATH], Path[MAX_PATH];
    NTSTATUS NativeStatus;
    FLTSTAB_UNICODE_STRING NtName;
    FLTSTAB_OBJECT_ATTRIBUTES Attributes;
    FLTSTAB_FILE_BASIC_INFORMATION BasicInfo;
    FLTSTAB_FILE_NETWORK_OPEN_INFORMATION NetworkInfo;
    FLTSTAB_STATS Stats;
    HMODULE Ntdll;
    HANDLE File;
    DWORD Error, OutLength, Bytes;
    ULONG QueriesIssued = 0;

    Error = KmtLoadAndOpenDriver(L"FltStab", TRUE);
    ok_eq_int(Error, ERROR_SUCCESS);
    if (Error)
    {
        return;
    }

    Error = LoadShimDriver();
    ok_eq_int(Error, ERROR_SUCCESS);
    if (Error)
    {
        KmtCloseDriver();
        KmtUnloadDriver();
        return;
    }

    Error = KmtSendToDriver(IOCTL_FLTSTAB_REGISTER);
    ok_eq_int(Error, ERROR_SUCCESS);

    Error = KmtSendToDriver(IOCTL_FLTSTAB_ARM);
    ok_eq_int(Error, ERROR_SUCCESS);

    Ntdll = GetModuleHandleW(L"ntdll.dll");
    ok(Ntdll != NULL, "ntdll.dll not loaded\n");
    pNtQueryAttributesFile = (PFN_NT_QUERY_ATTRIBUTES_FILE)(ULONG_PTR)GetProcAddress(Ntdll, "NtQueryAttributesFile");
    pNtQueryFullAttributesFile = (PFN_NT_QUERY_FULL_ATTRIBUTES_FILE)(ULONG_PTR)GetProcAddress(Ntdll, "NtQueryFullAttributesFile");
    pNtDeleteFile = (PFN_NT_DELETE_FILE)(ULONG_PTR)GetProcAddress(Ntdll, "NtDeleteFile");
    ok(pNtQueryAttributesFile != NULL && pNtQueryFullAttributesFile != NULL && pNtDeleteFile != NULL,
       "Native file entry points missing\n");

    ok(GetTempPathW(RTL_NUMBER_OF(Directory), Directory) != 0, "GetTempPathW failed: %lu\n", GetLastError());
    StringCbPrintfW(Path, sizeof(Path), L"%ls%ls", Directory, FLTSTAB_FILE_NAME);
    InitNtPath(&NtName, Path);
    InitObjectAttributes(&Attributes, &NtName);

    File = CreateFileW(Path, GENERIC_READ | GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    ok(File != INVALID_HANDLE_VALUE, "CreateFileW failed: %lu\n", GetLastError());
    if (File != INVALID_HANDLE_VALUE)
    {
        Bytes = 0;
        ok(WriteFile(File, "x", 1, &Bytes, NULL), "WriteFile failed: %lu\n", GetLastError());
        CloseHandle(File);
    }

    if (pNtQueryAttributesFile != NULL)
    {
        NativeStatus = pNtQueryAttributesFile(&Attributes, &BasicInfo);
        ok_eq_hex((ULONG)NativeStatus, 0ul);
        QueriesIssued++;
    }
    if (pNtQueryFullAttributesFile != NULL)
    {
        NativeStatus = pNtQueryFullAttributesFile(&Attributes, &NetworkInfo);
        ok_eq_hex((ULONG)NativeStatus, 0ul);
        QueriesIssued++;
    }
    if (pNtDeleteFile != NULL)
    {
        NativeStatus = pNtDeleteFile(&Attributes);
        ok_eq_hex((ULONG)NativeStatus, 0ul);
    }

    RtlZeroMemory(&Stats, sizeof(Stats));
    OutLength = sizeof(Stats);
    Error = KmtSendBufferToDriver(IOCTL_FLTSTAB_CHECK, &Stats, 0, &OutLength);
    ok_eq_int(Error, ERROR_SUCCESS);
    ok_eq_ulong(OutLength, (DWORD)sizeof(Stats));

    trace("FltStab stats: postcreate=%lu pairs=%lu imbalance=%lu gencalls=%lu genhits=%lu completed=%lu\n",
          Stats.PostCreateHits, Stats.RefDerefPairs, Stats.RefDerefImbalance,
          Stats.GenerateCalls, Stats.GenerateTestHits, Stats.GenerateCompleted);
    trace("FltStab stats: nested=%lu maxdepth=%lu atlimit=%lu\n",
          Stats.NestedQueries, Stats.MaxDepth, Stats.DepthAtLimit);

    ok(Stats.PostCreateHits >= 3, "PostCreateHits = %lu\n", Stats.PostCreateHits);
    ok_eq_ulong(Stats.RefDerefPairs, Stats.PostCreateHits);
    ok(Stats.RefDerefPairs >= QueriesIssued, "RefDerefPairs = %lu, queries issued = %lu\n",
       Stats.RefDerefPairs, QueriesIssued);
    ok_eq_ulong(Stats.RefDerefImbalance, 0ul);
    ok(Stats.GenerateTestHits >= 1, "GenerateTestHits = %lu\n", Stats.GenerateTestHits);
    ok_eq_ulong(Stats.GenerateCompleted, Stats.GenerateTestHits);
    ok(Stats.NestedQueries >= 1, "NestedQueries = %lu\n", Stats.NestedQueries);
    ok_eq_ulong(Stats.MaxDepth, 1ul);
    ok_eq_ulong(Stats.DepthAtLimit, 0ul);

    Error = KmtSendToDriver(IOCTL_FLTSTAB_UNREGISTER);
    ok_eq_int(Error, ERROR_SUCCESS);

    DeleteFileW(Path);

    UnloadShimDriver();
    KmtCloseDriver();
    KmtUnloadDriver();
}
