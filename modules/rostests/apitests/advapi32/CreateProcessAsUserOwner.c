/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test service account logons and processes LocalSystem starts for another account
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "precomp.h"
#include <tlhelp32.h>
#include <aclapi.h>

enum
{
    STEP_PASSED,
    STEP_PRIVILEGE,
    STEP_LOGON,
    STEP_CREATE_DEFAULT,
    STEP_PROCESS_OWNER,
    STEP_THREAD_OWNER,
    STEP_CREATE_DESCRIPTOR,
    STEP_PRIVILEGE_KEPT,
    STEP_CREATE_UNPRIVILEGED
};

static const PCSTR StepNames[] =
{
    "everything", "changing a privilege", "logging LocalService on", "CreateProcessAsUser with the default descriptor",
    "the owner of the process", "the owner of the thread", "CreateProcessAsUser with a descriptor without an owner",
    "leaving the restore privilege as it was", "CreateProcessAsUser without the restore privilege"
};

#define RESULT(Step, Error) (((Step) << 16) | ((Error) & 0xFFFF))

static
BOOL
SetPrivilege(
    _In_ PCWSTR Name,
    _In_ DWORD Attributes,
    _Out_opt_ PBOOL WasEnabled)
{
    TOKEN_PRIVILEGES Privileges = { 1 }, Previous = { 1 };
    DWORD Length = sizeof(Previous);
    HANDLE Token;
    BOOL Set;

    if (!LookupPrivilegeValueW(NULL, Name, &Privileges.Privileges[0].Luid) ||
        !OpenProcessToken(GetCurrentProcess(), TOKEN_ADJUST_PRIVILEGES | TOKEN_QUERY, &Token))
    {
        return FALSE;
    }
    Privileges.Privileges[0].Attributes = Attributes;
    Set = AdjustTokenPrivileges(Token, FALSE, &Privileges, sizeof(Previous), &Previous, &Length) &&
          GetLastError() == ERROR_SUCCESS;
    if (WasEnabled)
        *WasEnabled = Previous.PrivilegeCount ? (Previous.Privileges[0].Attributes & SE_PRIVILEGE_ENABLED) != 0
                                              : Attributes != 0;
    CloseHandle(Token);
    return Set;
}

static
BOOL
HoldsPrivilege(
    _In_ PCWSTR Name)
{
    DECLSPEC_ALIGN(8) BYTE Buffer[2048];
    TOKEN_PRIVILEGES *Privileges = (TOKEN_PRIVILEGES *)Buffer;
    DWORD Length, Index;
    HANDLE Token;
    LUID Luid;
    BOOL Held = FALSE;

    if (!LookupPrivilegeValueW(NULL, Name, &Luid) ||
        !OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &Token))
    {
        return FALSE;
    }
    if (GetTokenInformation(Token, TokenPrivileges, Buffer, sizeof(Buffer), &Length))
    {
        for (Index = 0; Index < Privileges->PrivilegeCount; Index++)
        {
            if (Privileges->Privileges[Index].Luid.LowPart == Luid.LowPart &&
                Privileges->Privileges[Index].Luid.HighPart == Luid.HighPart)
            {
                Held = TRUE;
            }
        }
    }
    CloseHandle(Token);
    return Held;
}

static
VOID
TestServiceLogonWithoutTcb(
    _In_ PCWSTR Name,
    _In_opt_ PCWSTR Password)
{
    HANDLE Token = NULL;
    DWORD Error;
    BOOL Result;

    SetLastError(0xdeadbeef);
    Result = LogonUserW(Name, L"NT AUTHORITY", Password, LOGON32_LOGON_SERVICE, LOGON32_PROVIDER_DEFAULT, &Token);
    Error = GetLastError();
    trace("%ls with %s password: result %d error %lu\n", Name, Password ? "a" : "no", Result, Error);
    ok(!Result, "Without SeTcbPrivilege, the %ls service logon succeeded\n", Name);
    ok(Error == ERROR_ACCESS_DENIED, "Without SeTcbPrivilege, the %ls service logon failed with %lu\n", Name, Error);
    if (Result)
        CloseHandle(Token);
}

static
BOOL
OwnedByLocalService(
    _In_ HANDLE Object)
{
    PSECURITY_DESCRIPTOR Descriptor;
    PSID Owner;
    BOOL Owned;

    if (GetSecurityInfo(Object, SE_KERNEL_OBJECT, OWNER_SECURITY_INFORMATION, &Owner, NULL, NULL, NULL, &Descriptor))
        return FALSE;
    Owned = IsWellKnownSid(Owner, WinLocalServiceSid);
    LocalFree(Descriptor);
    return Owned;
}

static
DWORD
RunAsLocalSystem(VOID)
{
    STARTUPINFOW Startup = { sizeof(Startup) };
    SECURITY_ATTRIBUTES Attributes = { sizeof(Attributes) };
    SECURITY_DESCRIPTOR Descriptor;
    PROCESS_INFORMATION Info;
    WCHAR Path[MAX_PATH], CommandLine[] = L"cmd /c exit 7";
    BOOL WasEnabled;
    HANDLE Token;
    DWORD Result = STEP_PASSED;

    if (!SetPrivilege(L"SeRestorePrivilege", 0, NULL))
        return RESULT(STEP_PRIVILEGE, GetLastError());
    if (!LogonUserW(L"LocalService", L"NT AUTHORITY", NULL, LOGON32_LOGON_SERVICE, LOGON32_PROVIDER_DEFAULT, &Token))
        return RESULT(STEP_LOGON, GetLastError());
    GetSystemDirectoryW(Path, ARRAYSIZE(Path));
    StringCchCatW(Path, ARRAYSIZE(Path), L"\\cmd.exe");

    if (!CreateProcessAsUserW(Token, Path, CommandLine, NULL, NULL, FALSE, CREATE_SUSPENDED | CREATE_NO_WINDOW, NULL,
                              NULL, &Startup, &Info))
    {
        return RESULT(STEP_CREATE_DEFAULT, GetLastError());
    }
    if (!OwnedByLocalService(Info.hProcess))
        Result = RESULT(STEP_PROCESS_OWNER, 0);
    else if (!OwnedByLocalService(Info.hThread))
        Result = RESULT(STEP_THREAD_OWNER, 0);
    TerminateProcess(Info.hProcess, 0);
    CloseHandle(Info.hThread);
    CloseHandle(Info.hProcess);
    if (Result != STEP_PASSED)
        return Result;

    InitializeSecurityDescriptor(&Descriptor, SECURITY_DESCRIPTOR_REVISION);
    SetSecurityDescriptorDacl(&Descriptor, TRUE, NULL, FALSE);
    Attributes.lpSecurityDescriptor = &Descriptor;
    if (!CreateProcessAsUserW(Token, Path, CommandLine, &Attributes, &Attributes, FALSE,
                              CREATE_SUSPENDED | CREATE_NO_WINDOW, NULL, NULL, &Startup, &Info))
    {
        return RESULT(STEP_CREATE_DESCRIPTOR, GetLastError());
    }
    TerminateProcess(Info.hProcess, 0);
    CloseHandle(Info.hThread);
    CloseHandle(Info.hProcess);

    if (!SetPrivilege(L"SeRestorePrivilege", 0, &WasEnabled) || WasEnabled)
        return RESULT(STEP_PRIVILEGE_KEPT, GetLastError());

    if (!SetPrivilege(L"SeRestorePrivilege", SE_PRIVILEGE_REMOVED, NULL))
        return RESULT(STEP_PRIVILEGE, GetLastError());
    if (!CreateProcessAsUserW(Token, Path, CommandLine, NULL, NULL, FALSE, CREATE_SUSPENDED | CREATE_NO_WINDOW, NULL,
                              NULL, &Startup, &Info))
    {
        return RESULT(STEP_CREATE_UNPRIVILEGED, GetLastError());
    }
    TerminateProcess(Info.hProcess, 0);
    CloseHandle(Info.hThread);
    CloseHandle(Info.hProcess);
    CloseHandle(Token);
    return STEP_PASSED;
}

static
HANDLE
OpenWinlogon(VOID)
{
    PROCESSENTRY32W Entry = { sizeof(Entry) };
    HANDLE Snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    HANDLE Process = NULL;
    BOOL More;

    if (Snapshot == INVALID_HANDLE_VALUE)
        return NULL;
    for (More = Process32FirstW(Snapshot, &Entry); More && Process == NULL; More = Process32NextW(Snapshot, &Entry))
    {
        if (lstrcmpiW(Entry.szExeFile, L"winlogon.exe") == 0)
            Process = OpenProcess(PROCESS_CREATE_PROCESS, FALSE, Entry.th32ProcessID);
    }
    CloseHandle(Snapshot);
    return Process;
}

START_TEST(CreateProcessAsUserOwner)
{
    STARTUPINFOEXW Startup = { { sizeof(Startup) } };
    PROCESS_INFORMATION Info;
    WCHAR Path[MAX_PATH], CommandLine[MAX_PATH + 64];
    HANDLE Winlogon;
    SIZE_T Size = 0;
    DWORD Result = MAXDWORD;
    BOOL Created;
    char **Arguments;

    if (winetest_get_mainargs(&Arguments) >= 3)
        ExitProcess(RunAsLocalSystem());

    if (!SetPrivilege(L"SeDebugPrivilege", SE_PRIVILEGE_ENABLED, NULL))
    {
        skip("The test needs an administrator\n");
        return;
    }
    if (HoldsPrivilege(L"SeTcbPrivilege"))
    {
        skip("The service logon checks need a caller without SeTcbPrivilege\n");
    }
    else
    {
        TestServiceLogonWithoutTcb(L"LocalService", NULL);
        TestServiceLogonWithoutTcb(L"LocalService", L"_SC_LntTest");
        TestServiceLogonWithoutTcb(L"NetworkService", NULL);
        TestServiceLogonWithoutTcb(L"NetworkService", L"_SC_LntTest");
    }
    Winlogon = OpenWinlogon();
    ok(Winlogon != NULL, "winlogon could not be opened, error %lu\n", GetLastError());
    if (Winlogon == NULL)
        return;

    InitializeProcThreadAttributeList(NULL, 1, 0, &Size);
    Startup.lpAttributeList = HeapAlloc(GetProcessHeap(), 0, Size);
    ok(Startup.lpAttributeList != NULL && InitializeProcThreadAttributeList(Startup.lpAttributeList, 1, 0, &Size) &&
       UpdateProcThreadAttribute(Startup.lpAttributeList, 0, PROC_THREAD_ATTRIBUTE_PARENT_PROCESS, &Winlogon,
                                 sizeof(Winlogon), NULL, NULL),
       "The parent process could not be set, error %lu\n", GetLastError());
    GetModuleFileNameW(NULL, Path, ARRAYSIZE(Path));
    StringCchPrintfW(CommandLine, ARRAYSIZE(CommandLine), L"\"%ls\" CreateProcessAsUserOwner LocalSystem", Path);
    Created = CreateProcessW(Path, CommandLine, NULL, NULL, FALSE, EXTENDED_STARTUPINFO_PRESENT | CREATE_NO_WINDOW, NULL,
                             NULL, &Startup.StartupInfo, &Info);
    ok(Created, "The test could not be started as LocalSystem, error %lu\n", GetLastError());
    if (Created)
    {
        WaitForSingleObject(Info.hProcess, INFINITE);
        GetExitCodeProcess(Info.hProcess, &Result);
        ok(Result == STEP_PASSED, "As LocalSystem, %s failed with %lu\n",
           HIWORD(Result) < ARRAYSIZE(StepNames) ? StepNames[HIWORD(Result)] : "the test itself", (DWORD)LOWORD(Result));
        CloseHandle(Info.hThread);
        CloseHandle(Info.hProcess);
    }
    DeleteProcThreadAttributeList(Startup.lpAttributeList);
    HeapFree(GetProcessHeap(), 0, Startup.lpAttributeList);
    CloseHandle(Winlogon);
}
