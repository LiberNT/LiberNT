/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Tests for the AppPolicy getters a desktop process sees
 * COPYRIGHT:   Copyright 2026 Ostap Brehin <osbre@protonmail.com>
 */

#include "precomp.h"
#include <appmodel.h>
#include <pseh/pseh2.h>
#include <tlhelp32.h>

typedef LONG (WINAPI *PFN_APPPOLICY)(HANDLE, PULONG);
typedef LONG (WINAPI *PFN_PACKAGENAME)(HANDLE, UINT32 *, PWSTR);
typedef HRESULT (WINAPI *PFN_CREATEPROFILE)(PCWSTR, PCWSTR, PCWSTR, PSID_AND_ATTRIBUTES, DWORD, PSID *);
typedef HRESULT (WINAPI *PFN_DERIVESID)(PCWSTR, PSID *);
typedef HRESULT (WINAPI *PFN_DELETEPROFILE)(PCWSTR);

static const PCSTR PolicyNames[] =
{
    "AppPolicyGetProcessTerminationMethod",
    "AppPolicyGetThreadInitializationType",
    "AppPolicyGetShowDeveloperDiagnostic",
    "AppPolicyGetWindowingModel",
    "AppPolicyGetMediaFoundationCodecLoading",
};

static const ULONG DesktopValues[] =
{
    AppPolicyProcessTerminationMethod_ExitProcess,
    AppPolicyThreadInitializationType_None,
    AppPolicyShowDeveloperDiagnostic_ShowUI,
    AppPolicyWindowingModel_ClassicDesktop,
    AppPolicyMediaFoundationCodecLoading_All,
};

static const ULONG UniversalValues[] =
{
    AppPolicyProcessTerminationMethod_TerminateProcess,
    AppPolicyThreadInitializationType_InitializeWinRT,
    AppPolicyShowDeveloperDiagnostic_None,
    AppPolicyWindowingModel_Universal,
    AppPolicyMediaFoundationCodecLoading_InboxOnly,
};

static
VOID
CheckPolicies(
    _In_ HMODULE KernelBase,
    _In_ HANDLE Token,
    _In_ const ULONG *Expected,
    _In_ PCWSTR What)
{
    PFN_APPPOLICY Get;
    ULONG Index;
    ULONG Value;
    LONG Error;

    for (Index = 0; Index < ARRAYSIZE(PolicyNames); Index++)
    {
        Get = (PFN_APPPOLICY)GetProcAddress(KernelBase, PolicyNames[Index]);
        if (!Get)
            continue;
        Value = 0xdeadbeef;
        Error = Get(Token, &Value);
        ok(Error == ERROR_SUCCESS, "%s %ls returned %ld\n", PolicyNames[Index], What, Error);
        ok(Value == Expected[Index], "%s %ls value %lu\n", PolicyNames[Index], What, Value);
    }
}

static
VOID
TestAppContainerWithoutPackage(
    _In_ HMODULE KernelBase)
{
    static const WCHAR Name[] = L"LiberNT.AppPolicyTest";
    HMODULE UserEnv = LoadLibraryW(L"userenv.dll");
    PFN_CREATEPROFILE CreateProfile;
    PFN_DERIVESID DeriveSid;
    PFN_DELETEPROFILE DeleteProfile;
    SECURITY_CAPABILITIES Capabilities = { 0 };
    STARTUPINFOEXW StartupInfo = { 0 };
    PROCESS_INFORMATION ProcessInfo;
    WCHAR Path[MAX_PATH];
    SIZE_T Size = 0;
    HANDLE Token;
    ULONG Container = 0;
    DWORD Length;
    HRESULT hr;

    ok(UserEnv != NULL, "userenv.dll failed to load: %lu\n", GetLastError());
    if (!UserEnv)
        return;
    CreateProfile = (PFN_CREATEPROFILE)GetProcAddress(UserEnv, "CreateAppContainerProfile");
    DeriveSid = (PFN_DERIVESID)GetProcAddress(UserEnv, "DeriveAppContainerSidFromAppContainerName");
    DeleteProfile = (PFN_DELETEPROFILE)GetProcAddress(UserEnv, "DeleteAppContainerProfile");
    ok(CreateProfile && DeriveSid && DeleteProfile, "AppContainer profile functions missing\n");
    if (!CreateProfile || !DeriveSid || !DeleteProfile)
        goto Exit;

    hr = CreateProfile(Name, Name, Name, NULL, 0, &Capabilities.AppContainerSid);
    if (hr == HRESULT_FROM_WIN32(ERROR_ALREADY_EXISTS))
        hr = DeriveSid(Name, &Capabilities.AppContainerSid);
    ok_hr(hr, S_OK);
    if (FAILED(hr))
        goto Exit;

    InitializeProcThreadAttributeList(NULL, 1, 0, &Size);
    StartupInfo.lpAttributeList = HeapAlloc(GetProcessHeap(), 0, Size);
    ok(StartupInfo.lpAttributeList != NULL, "HeapAlloc failed\n");
    if (!StartupInfo.lpAttributeList)
        goto Profile;
    ok(InitializeProcThreadAttributeList(StartupInfo.lpAttributeList, 1, 0, &Size), "InitializeProcThreadAttributeList failed\n");
    ok(UpdateProcThreadAttribute(StartupInfo.lpAttributeList, 0, PROC_THREAD_ATTRIBUTE_SECURITY_CAPABILITIES,
                                 &Capabilities, sizeof(Capabilities), NULL, NULL),
       "UpdateProcThreadAttribute failed: %lu\n", GetLastError());
    StartupInfo.StartupInfo.cb = sizeof(StartupInfo);
    GetModuleFileNameW(NULL, Path, ARRAYSIZE(Path));

    if (!CreateProcessW(Path, NULL, NULL, NULL, FALSE, CREATE_SUSPENDED | EXTENDED_STARTUPINFO_PRESENT,
                        NULL, NULL, &StartupInfo.StartupInfo, &ProcessInfo))
    {
        ok(0, "AppContainer CreateProcessW failed: %lu\n", GetLastError());
        goto Attributes;
    }

    if (OpenProcessToken(ProcessInfo.hProcess, TOKEN_QUERY, &Token))
    {
        ok(GetTokenInformation(Token, TokenIsAppContainer, &Container, sizeof(Container), &Length),
           "TokenIsAppContainer failed: %lu\n", GetLastError());
        ok(Container == TRUE, "child is not in an AppContainer\n");
        CheckPolicies(KernelBase, Token, DesktopValues, L"AppContainer without package");
        CloseHandle(Token);
    }
    else
    {
        ok(0, "OpenProcessToken failed: %lu\n", GetLastError());
    }

    TerminateProcess(ProcessInfo.hProcess, 0);
    CloseHandle(ProcessInfo.hThread);
    CloseHandle(ProcessInfo.hProcess);

Attributes:
    DeleteProcThreadAttributeList(StartupInfo.lpAttributeList);
    HeapFree(GetProcessHeap(), 0, StartupInfo.lpAttributeList);
Profile:
    FreeSid(Capabilities.AppContainerSid);
    DeleteProfile(Name);
Exit:
    FreeLibrary(UserEnv);
}

static
VOID
TestPackagedProcesses(
    _In_ HMODULE KernelBase)
{
    PFN_PACKAGENAME GetPackageName;
    PROCESSENTRY32W Entry;
    HANDLE Snapshot;
    HANDLE Process;
    HANDLE Token;
    ULONG Container;
    DWORD Length;
    UINT32 NameLength;
    BOOL Found[2] = { FALSE, FALSE };
    BOOL More;

    GetPackageName = (PFN_PACKAGENAME)GetProcAddress(KernelBase, "GetPackageFullNameFromToken");
    ok(GetPackageName != NULL, "GetPackageFullNameFromToken is not exported\n");
    if (!GetPackageName)
        return;

    Snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    ok(Snapshot != INVALID_HANDLE_VALUE, "CreateToolhelp32Snapshot failed: %lu\n", GetLastError());
    if (Snapshot == INVALID_HANDLE_VALUE)
        return;

    Entry.dwSize = sizeof(Entry);
    for (More = Process32FirstW(Snapshot, &Entry); More; More = Process32NextW(Snapshot, &Entry))
    {
        Process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, Entry.th32ProcessID);
        if (!Process)
            continue;
        if (OpenProcessToken(Process, TOKEN_QUERY, &Token))
        {
            NameLength = 0;
            Container = 0;
            if (GetPackageName(Token, &NameLength, NULL) == ERROR_INSUFFICIENT_BUFFER &&
                GetTokenInformation(Token, TokenIsAppContainer, &Container, sizeof(Container), &Length) &&
                !Found[Container != 0])
            {
                Found[Container != 0] = TRUE;
                ok(NameLength > 1, "%ls package name length %u\n", Entry.szExeFile, NameLength);
                CheckPolicies(KernelBase, Token, Container ? UniversalValues : DesktopValues, Entry.szExeFile);
            }
            CloseHandle(Token);
        }
        CloseHandle(Process);
    }
    CloseHandle(Snapshot);

    if (!Found[TRUE])
        skip("No packaged AppContainer process is running\n");
    if (!Found[FALSE])
        skip("No packaged process outside an AppContainer is running\n");
}

START_TEST(AppPolicy)
{
    HMODULE KernelBase;
    PFN_APPPOLICY Get;
    HANDLE Token;
    HANDLE NoQueryToken;
    HANDLE Event;
    HANDLE Handles[7];
    ULONG Index;
    ULONG Handle;
    ULONG Value;
    LONG Error;
    DWORD Code;

    KernelBase = GetModuleHandleW(L"kernelbase.dll");
    ok(KernelBase != NULL, "kernelbase.dll is not loaded\n");
    if (!KernelBase)
        return;

    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &Token))
    {
        ok(0, "OpenProcessToken failed: %lu\n", GetLastError());
        return;
    }
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_DUPLICATE, &NoQueryToken))
    {
        ok(0, "OpenProcessToken failed: %lu\n", GetLastError());
        CloseHandle(Token);
        return;
    }
    Event = CreateEventW(NULL, FALSE, FALSE, NULL);
    ok(Event != NULL, "CreateEventW failed: %lu\n", GetLastError());

    Handles[0] = GetCurrentProcessToken();
    Handles[1] = Token;
    Handles[2] = GetCurrentThreadEffectiveToken();
    Handles[3] = NULL;
    Handles[4] = (HANDLE)(ULONG_PTR)0xdead0;
    Handles[5] = Event;
    Handles[6] = NoQueryToken;

    for (Index = 0; Index < ARRAYSIZE(PolicyNames); Index++)
    {
        Get = (PFN_APPPOLICY)GetProcAddress(KernelBase, PolicyNames[Index]);
        ok(Get != NULL, "%s is not exported\n", PolicyNames[Index]);
        if (!Get)
            continue;

        for (Handle = 0; Handle < ARRAYSIZE(Handles); Handle++)
        {
            Value = 0xdeadbeef;
            Error = Get(Handles[Handle], &Value);
            trace("%s token %lu: %ld value %lu\n", PolicyNames[Index], Handle, Error, Value);
            if (Handles[Handle] == NULL)
            {
                ok(Error == ERROR_INVALID_PARAMETER, "%s NULL token returned %ld\n", PolicyNames[Index], Error);
                ok(Value == 0xdeadbeef, "%s NULL token value %lu\n", PolicyNames[Index], Value);
            }
            else if (Handle >= 4)
            {
                ok(Error == (LONG)HRESULT_FROM_NT(Handle == 4 ? STATUS_INVALID_HANDLE :
                                                  Handle == 5 ? STATUS_OBJECT_TYPE_MISMATCH : STATUS_ACCESS_DENIED),
                   "%s token %lu returned 0x%lx\n", PolicyNames[Index], Handle, Error);
                ok(Value == 0, "%s token %lu value %lu\n", PolicyNames[Index], Handle, Value);
            }
            else
            {
                ok(Error == ERROR_SUCCESS, "%s token %lu returned %ld\n", PolicyNames[Index], Handle, Error);
                ok(Value == DesktopValues[Index], "%s token %lu value %lu\n", PolicyNames[Index], Handle, Value);
            }
        }

        Code = 0;
        Error = ERROR_SUCCESS;
        _SEH2_TRY
        {
            Error = Get(Token, NULL);
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            Code = _SEH2_GetExceptionCode();
        }
        _SEH2_END;
        ok(Code == 0, "%s NULL policy raised 0x%lx\n", PolicyNames[Index], Code);
        ok(Error == ERROR_INVALID_PARAMETER, "%s NULL policy returned %ld\n", PolicyNames[Index], Error);
    }

    CloseHandle(Event);
    CloseHandle(NoQueryToken);
    CloseHandle(Token);

    TestAppContainerWithoutPackage(KernelBase);
    TestPackagedProcesses(KernelBase);
}
