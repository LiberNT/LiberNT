/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test how ctfmon.exe runs in the user's session; needs an elevated administrator
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include <tlhelp32.h>
#include <winsvc.h>
#include <shellapi.h>

typedef BOOL (WINAPI *FN_TF_IsCtfmonRunning)(VOID);
typedef HANDLE (WINAPI *FN_TF_CreateCicLoadMutex)(LPBOOL);

static const WCHAR RunKey[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";

static ULONG
FindCtfmon(PDWORD ProcessId, PDWORD ParentId)
{
    PROCESSENTRY32W Entry = { sizeof(Entry) };
    DWORD OwnSession, Session;
    ULONG Count = 0;

    *ProcessId = *ParentId = 0;
    ProcessIdToSessionId(GetCurrentProcessId(), &OwnSession);
    HANDLE Snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (Snapshot == INVALID_HANDLE_VALUE)
        return 0;

    for (BOOL More = Process32FirstW(Snapshot, &Entry); More; More = Process32NextW(Snapshot, &Entry))
    {
        if (_wcsicmp(Entry.szExeFile, L"ctfmon.exe") || !ProcessIdToSessionId(Entry.th32ProcessID, &Session) ||
            Session != OwnSession)
        {
            continue;
        }
        *ProcessId = Entry.th32ProcessID;
        *ParentId = Entry.th32ParentProcessID;
        Count++;
    }

    CloseHandle(Snapshot);
    return Count;
}

static DWORD
TestService(VOID)
{
    BYTE Buffer[8192];
    QUERY_SERVICE_CONFIGW *Config = (QUERY_SERVICE_CONFIGW *)Buffer;
    SERVICE_STATUS_PROCESS Status = { 0 };
    DWORD Size;

    SC_HANDLE Manager = OpenSCManagerW(NULL, NULL, SC_MANAGER_CONNECT);
    ok(Manager != NULL, "OpenSCManagerW failed: %lu\n", GetLastError());
    SC_HANDLE Service = OpenServiceW(Manager, L"TextInputManagementService",
                                     SERVICE_QUERY_STATUS | SERVICE_QUERY_CONFIG);
    ok(Service != NULL, "OpenServiceW failed: %lu\n", GetLastError());
    if (Service)
    {
        BOOL Success = QueryServiceConfigW(Service, Config, sizeof(Buffer), &Size);
        ok(Success, "QueryServiceConfigW failed: %lu\n", GetLastError());
        if (Success)
        {
            ok(Config->dwStartType == SERVICE_AUTO_START, "Start type %lu\n", Config->dwStartType);
            ok(Config->dwServiceType == SERVICE_WIN32_SHARE_PROCESS, "Type 0x%lx\n", Config->dwServiceType);
            ok(!_wcsicmp(Config->lpServiceStartName, L"LocalSystem"), "Account %ls\n", Config->lpServiceStartName);
            ok(wcsstr(Config->lpBinaryPathName, L"svchost.exe -k LocalSystemNetworkRestricted -p") != NULL,
               "Path %ls\n", Config->lpBinaryPathName);
        }

        ok(QueryServiceStatusEx(Service, SC_STATUS_PROCESS_INFO, (PBYTE)&Status, sizeof(Status), &Size),
           "QueryServiceStatusEx failed: %lu\n", GetLastError());
        ok(Status.dwCurrentState == SERVICE_RUNNING, "State %lu\n", Status.dwCurrentState);
        CloseServiceHandle(Service);
    }

    if (Manager)
        CloseServiceHandle(Manager);
    return Status.dwProcessId;
}

static VOID
TestToken(HANDLE Process)
{
    BYTE Buffer[256], UserBuffer[256], OwnBuffer[256];
    PTOKEN_MANDATORY_LABEL Label = (PTOKEN_MANDATORY_LABEL)Buffer;
    HANDLE Token, OwnToken;
    DWORD UIAccess = 0, Size;

    BOOL Success = OpenProcessToken(Process, TOKEN_QUERY, &Token);
    ok(Success, "OpenProcessToken failed: %lu\n", GetLastError());
    if (!Success)
        return;

    Success = GetTokenInformation(Token, TokenIntegrityLevel, Buffer, sizeof(Buffer), &Size);
    ok(Success, "TokenIntegrityLevel failed: %lu\n", GetLastError());
    if (Success)
    {
        ok(*GetSidSubAuthority(Label->Label.Sid, 0) == SECURITY_MANDATORY_HIGH_RID, "Integrity level 0x%lx\n",
           *GetSidSubAuthority(Label->Label.Sid, 0));
    }

    ok(GetTokenInformation(Token, TokenUIAccess, &UIAccess, sizeof(UIAccess), &Size), "TokenUIAccess failed: %lu\n",
       GetLastError());
    ok(UIAccess == 1, "UIAccess %lu\n", UIAccess);

    Success = OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &OwnToken);
    ok(Success, "OpenProcessToken failed: %lu\n", GetLastError());
    if (Success)
    {
        Success = GetTokenInformation(Token, TokenUser, UserBuffer, sizeof(UserBuffer), &Size) &&
                  GetTokenInformation(OwnToken, TokenUser, OwnBuffer, sizeof(OwnBuffer), &Size);
        ok(Success, "TokenUser failed: %lu\n", GetLastError());
        ok(Success && EqualSid(((PTOKEN_USER)UserBuffer)->User.Sid, ((PTOKEN_USER)OwnBuffer)->User.Sid),
           "ctfmon.exe runs as another user\n");
        CloseHandle(OwnToken);
    }
    CloseHandle(Token);
}

static VOID
TestSecondInstance(VOID)
{
    static const PCWSTR Options[] = { NULL, L"/n", L"/r" };
    SHELLEXECUTEINFOW Execute = { sizeof(Execute), SEE_MASK_NOCLOSEPROCESS | SEE_MASK_FLAG_NO_UI };
    DWORD ExitCode;

    Execute.lpFile = L"ctfmon.exe";
    for (UINT i = 0; i < _countof(Options); i++)
    {
        PCWSTR Option = Options[i] ? Options[i] : L"";

        Execute.lpParameters = Options[i];
        Execute.hProcess = NULL;
        BOOL Success = ShellExecuteExW(&Execute) && Execute.hProcess;
        ok(Success, "ShellExecuteExW('%ls') failed: %lu\n", Option, GetLastError());
        if (!Success)
            continue;

        DWORD Wait = WaitForSingleObject(Execute.hProcess, 10000);
        ok(Wait == WAIT_OBJECT_0, "'%ls' still runs\n", Option);
        if (Wait != WAIT_OBJECT_0)
            TerminateProcess(Execute.hProcess, 0);
        ExitCode = 0xdead;
        GetExitCodeProcess(Execute.hProcess, &ExitCode);
        ok(ExitCode == 0, "'%ls' returned %lu\n", Option, ExitCode);
        CloseHandle(Execute.hProcess);

        LONG Error = RegGetValueW(HKEY_CURRENT_USER, RunKey, L"ctfmon.exe", RRF_RT_ANY, NULL, NULL, NULL);
        ok(Error == ERROR_FILE_NOT_FOUND, "The Run value after '%ls': %ld\n", Option, Error);
    }
}

static VOID
TestRestart(HANDLE Process, DWORD OldId, DWORD ServiceId)
{
    DWORD ProcessId = 0, ParentId = 0;
    ULONGLONG End;

    BOOL Success = TerminateProcess(Process, 1);
    ok(Success, "TerminateProcess failed: %lu\n", GetLastError());
    if (!Success)
        return;
    WaitForSingleObject(Process, 5000);

    for (End = GetTickCount64() + 20000; GetTickCount64() < End; Sleep(50))
    {
        if (FindCtfmon(&ProcessId, &ParentId) && ProcessId != OldId)
            break;
    }
    ok(ProcessId && ProcessId != OldId, "ctfmon.exe did not start again\n");
    ok(ParentId == ServiceId, "The parent is %lu, the service runs in %lu\n", ParentId, ServiceId);
}

START_TEST(ctfmon)
{
    DWORD ProcessId, ParentId, WindowOwner = 0;
    BOOL WinLogon = 0xdead;

    HMODULE Msctf = LoadLibraryW(L"msctf.dll");
    FN_TF_IsCtfmonRunning pIsRunning = (FN_TF_IsCtfmonRunning)GetProcAddress(Msctf, "TF_IsCtfmonRunning");
    FN_TF_CreateCicLoadMutex pCreateMutex =
        (FN_TF_CreateCicLoadMutex)GetProcAddress(Msctf, "TF_CreateCicLoadMutex");

    DWORD ServiceId = TestService();
    ULONG Count = FindCtfmon(&ProcessId, &ParentId);
    ok(Count == 1, "%lu ctfmon.exe processes\n", Count);
    ok(Count && ParentId == ServiceId, "The parent is %lu, the service runs in %lu\n", ParentId, ServiceId);

    ok(pIsRunning && pIsRunning(), "TF_IsCtfmonRunning returned FALSE\n");
    HANDLE Mutex = pCreateMutex ? pCreateMutex(&WinLogon) : INVALID_HANDLE_VALUE;
    ok(Mutex == NULL, "TF_CreateCicLoadMutex returned %p\n", Mutex);
    ok(WinLogon == 0xdead, "WinLogon is %d\n", WinLogon);

    HWND Window = FindWindowW(L"CicLoaderWndClass", NULL);
    ok(Window != NULL, "There is no loader window\n");
    GetWindowThreadProcessId(Window, &WindowOwner);
    ok(WindowOwner && WindowOwner == ProcessId, "The loader window belongs to %lu, not %lu\n", WindowOwner, ProcessId);
    ok(FindWindowW(L"CiceroUIWndFrame", NULL) == NULL, "The language bar is on the desktop\n");

    HANDLE Process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION | PROCESS_TERMINATE | SYNCHRONIZE, FALSE,
                                 ProcessId);
    ok(Process != NULL, "OpenProcess failed: %lu\n", GetLastError());
    if (!Process)
        return;

    TestToken(Process);
    TestSecondInstance();
    TestRestart(Process, ProcessId, ServiceId);
    CloseHandle(Process);
}
