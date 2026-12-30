/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the problem a device gets when the driver of its service does not load
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>

#define WIN32_NO_STATUS
#include <windows.h>
#include <initguid.h>
#include <devguid.h>
#include <setupapi.h>
#include <cfgmgr32.h>
#include <devpkey.h>
#include <ndk/exfuncs.h>
#include <ndk/rtlfuncs.h>

#define SERVICE_NAME L"LntDriverProblem"
#define SERVICE_KEY  L"SYSTEM\\CurrentControlSet\\Services\\" SERVICE_NAME

/* CI\DebugFlags: check drivers although a debugger is attached */
#define DEBUG_FLAGS_IGNORE_DEBUGGER 0x10

typedef enum _DRIVER_FILE
{
    DriverFileMissing,
    DriverFileText,
    DriverFileUnchanged,
    DriverFileChanged
} DRIVER_FILE;

static
BOOL
SignaturesEnforced(VOID)
{
    SYSTEM_KERNEL_DEBUGGER_INFORMATION Debugger = { 0 };
    SYSTEM_CODEINTEGRITY_INFORMATION Integrity = { sizeof(Integrity), 0 };
    DWORD Flags = 0, Size = sizeof(Flags);

    NtQuerySystemInformation(SystemCodeIntegrityInformation, &Integrity, sizeof(Integrity), NULL);
    NtQuerySystemInformation(SystemKernelDebuggerInformation, &Debugger, sizeof(Debugger), NULL);
    if (!(Integrity.CodeIntegrityOptions & 1))
        return FALSE;
    if (!Debugger.KernelDebuggerEnabled || Debugger.KernelDebuggerNotPresent)
        return TRUE;
    if (RegGetValueW(HKEY_LOCAL_MACHINE, L"SYSTEM\\CurrentControlSet\\Control\\CI", L"DebugFlags", RRF_RT_REG_DWORD, NULL, &Flags, &Size))
        return FALSE;
    return (Flags & DEBUG_FLAGS_IGNORE_DEBUGGER) != 0;
}

static
BOOL
ChangeImage(
    _In_ PCWSTR Path)
{
    LARGE_INTEGER Offset = { { sizeof(IMAGE_DOS_HEADER) } };
    HANDLE File;
    DWORD Bytes;
    UCHAR Value = 0;
    BOOL Done;

    File = CreateFileW(Path, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL);
    if (File == INVALID_HANDLE_VALUE)
        return FALSE;

    /* A byte of the DOS stub: nothing runs it, but the signature covers it */
    Done = SetFilePointerEx(File, Offset, NULL, FILE_BEGIN) && ReadFile(File, &Value, sizeof(Value), &Bytes, NULL) && Bytes == sizeof(Value);
    Value ^= 0xFF;
    Done = Done && SetFilePointerEx(File, Offset, NULL, FILE_BEGIN) && WriteFile(File, &Value, sizeof(Value), &Bytes, NULL);
    CloseHandle(File);
    return Done;
}

static
BOOL
PrepareFile(
    _In_ DRIVER_FILE Kind,
    _In_ PCWSTR Path)
{
    WCHAR Source[MAX_PATH];
    HANDLE File;
    DWORD Bytes;
    BOOL Done;

    DeleteFileW(Path);
    if (Kind == DriverFileMissing)
        return TRUE;
    if (Kind == DriverFileText)
    {
        File = CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
        if (File == INVALID_HANDLE_VALUE)
            return FALSE;
        Done = WriteFile(File, "This is no driver", 17, &Bytes, NULL);
        CloseHandle(File);
        return Done;
    }

    GetSystemDirectoryW(Source, ARRAYSIZE(Source) - 32);
    wcscat(Source, L"\\drivers\\null.sys");
    if (!CopyFileW(Source, Path, FALSE))
        return FALSE;
    SetFileAttributesW(Path, FILE_ATTRIBUTE_NORMAL);
    return Kind == DriverFileUnchanged || ChangeImage(Path);
}

static
BOOL
CreateServiceKey(
    _In_ PCWSTR Path)
{
    DWORD Type = SERVICE_KERNEL_DRIVER, Start = SERVICE_DEMAND_START, Control = SERVICE_ERROR_IGNORE;
    WCHAR NtPath[MAX_PATH + 8];
    BOOL Done;
    HKEY Key;

    wcscpy(NtPath, L"\\??\\");
    wcscat(NtPath, Path);
    if (RegCreateKeyExW(HKEY_LOCAL_MACHINE, SERVICE_KEY, 0, NULL, REG_OPTION_VOLATILE, KEY_ALL_ACCESS, NULL, &Key, NULL))
        return FALSE;
    Done = !RegSetValueExW(Key, L"Type", 0, REG_DWORD, (PBYTE)&Type, sizeof(Type)) &&
           !RegSetValueExW(Key, L"Start", 0, REG_DWORD, (PBYTE)&Start, sizeof(Start)) &&
           !RegSetValueExW(Key, L"ErrorControl", 0, REG_DWORD, (PBYTE)&Control, sizeof(Control)) &&
           !RegSetValueExW(Key, L"ImagePath", 0, REG_EXPAND_SZ, (PBYTE)NtPath, (DWORD)(wcslen(NtPath) + 1) * sizeof(WCHAR));
    RegCloseKey(Key);
    return Done;
}

static
VOID
CheckDevice(
    _In_ PCSTR Name,
    _In_ ULONG ExpectedProblem,
    _In_ NTSTATUS ExpectedStatus)
{
    static const WCHAR Service[] = SERVICE_NAME;
    SP_DEVINFO_DATA Data = { sizeof(Data) };
    ULONG Status = 0, Problem = 0, Size;
    NTSTATUS ProblemStatus = STATUS_SUCCESS;
    DWORD ConfigFlags = 0;
    DEVPROPTYPE Type;
    CONFIGRET Cr;
    HDEVINFO Set;
    BOOL Ret;

    Set = SetupDiCreateDeviceInfoList(&GUID_DEVCLASS_SYSTEM, NULL);
    ok(Set != INVALID_HANDLE_VALUE, "%s: no device set, error %lu\n", Name, GetLastError());
    if (Set == INVALID_HANDLE_VALUE)
        return;

    Ret = SetupDiCreateDeviceInfoW(Set, L"LNTDRIVERPROBLEM", &GUID_DEVCLASS_SYSTEM, NULL, NULL, DICD_GENERATE_ID, &Data) &&
          SetupDiCallClassInstaller(DIF_REGISTERDEVICE, Set, &Data);
    ok(Ret, "%s: no device, error %lu\n", Name, GetLastError());
    if (Ret)
    {
        ok(SetupDiSetDeviceRegistryPropertyW(Set, &Data, SPDRP_SERVICE, (const BYTE *)Service, sizeof(Service)),
           "%s: service not set, error %lu\n", Name, GetLastError());
        ok(SetupDiSetDeviceRegistryPropertyW(Set, &Data, SPDRP_CONFIGFLAGS, (const BYTE *)&ConfigFlags, sizeof(ConfigFlags)),
           "%s: flags not set, error %lu\n", Name, GetLastError());

        Cr = CM_Setup_DevNode(Data.DevInst, CM_SETUP_DEVNODE_READY);
        ok(Cr == CR_SUCCESS, "%s: start returned %lu\n", Name, Cr);
        Cr = CM_Get_DevNode_Status(&Status, &Problem, Data.DevInst, 0);
        ok(Cr == CR_SUCCESS, "%s: status returned %lu\n", Name, Cr);
        ok((Status & (DN_HAS_PROBLEM | DN_STARTED)) == DN_HAS_PROBLEM, "%s: status 0x%08lx\n", Name, Status);
        ok(Problem == ExpectedProblem, "%s: problem %lu, expected %lu\n", Name, Problem, ExpectedProblem);

        Size = sizeof(ProblemStatus);
        Cr = CM_Get_DevNode_PropertyW(Data.DevInst, &DEVPKEY_Device_ProblemStatus, &Type, (PBYTE)&ProblemStatus, &Size, 0);
        ok(Cr == CR_SUCCESS, "%s: problem status returned %lu\n", Name, Cr);
        ok(ProblemStatus == ExpectedStatus, "%s: problem status 0x%08lx, expected 0x%08lx\n", Name, ProblemStatus, ExpectedStatus);

        ok(SetupDiCallClassInstaller(DIF_REMOVE, Set, &Data), "%s: device not removed, error %lu\n", Name, GetLastError());
    }
    SetupDiDestroyDeviceInfoList(Set);
}

START_TEST(DriverLoadProblem)
{
    static const struct
    {
        PCSTR Name;
        DRIVER_FILE File;
        ULONG Problem;
        NTSTATUS Status;
    } Tests[] =
    {
        { "missing file", DriverFileMissing, CM_PROB_DRIVER_FAILED_LOAD, STATUS_OBJECT_NAME_NOT_FOUND },
        { "text file", DriverFileText, CM_PROB_DRIVER_FAILED_LOAD, STATUS_INVALID_IMAGE_NOT_MZ },
        { "unchanged driver", DriverFileUnchanged, CM_PROB_FAILED_DRIVER_ENTRY, STATUS_OBJECT_NAME_COLLISION },
        { "changed driver", DriverFileChanged, CM_PROB_UNSIGNED_DRIVER, STATUS_INVALID_IMAGE_HASH }
    };
    BOOL Enforced = SignaturesEnforced();
    WCHAR Path[MAX_PATH];
    ULONG Index, Expected;

    trace("driver signatures enforced: %d\n", Enforced);
    if (!GetTempPathW(ARRAYSIZE(Path) - 32, Path))
        return;
    wcscat(Path, L"lntprob.sys");

    for (Index = 0; Index < ARRAYSIZE(Tests); Index++)
    {
        /* Without enforcement the changed driver gets as far as the unchanged one */
        Expected = Tests[Index].File == DriverFileChanged && !Enforced ? Index - 1 : Index;
        ok(PrepareFile(Tests[Index].File, Path), "%s: no file, error %lu\n", Tests[Index].Name, GetLastError());
        ok(CreateServiceKey(Path), "%s: no service\n", Tests[Index].Name);
        CheckDevice(Tests[Index].Name, Tests[Expected].Problem, Tests[Expected].Status);
        RegDeleteTreeW(HKEY_LOCAL_MACHINE, SERVICE_KEY);
        DeleteFileW(Path);
    }
}
