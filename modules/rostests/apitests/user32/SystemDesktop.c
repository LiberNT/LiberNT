/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Window station and desktop of a SYSTEM process started into the interactive session
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include <strsafe.h>
#include <winsvc.h>

#define CHILD_REPORTED  0x100
#define CHILD_WINSTA0   0x001
#define CHILD_DEFAULT   0x002
#define CHILD_INPUT     0x004

static
VOID
RunChild(VOID)
{
    WCHAR Name[256];
    DWORD Needed, Result = CHILD_REPORTED;
    HDESK Input;

    if (GetUserObjectInformationW(GetProcessWindowStation(), UOI_NAME, Name, sizeof(Name), &Needed) &&
        !_wcsicmp(Name, L"WinSta0"))
    {
        Result |= CHILD_WINSTA0;
    }
    if (GetUserObjectInformationW(GetThreadDesktop(GetCurrentThreadId()), UOI_NAME, Name, sizeof(Name), &Needed) &&
        !_wcsicmp(Name, L"Default"))
    {
        Result |= CHILD_DEFAULT;
    }
    Input = OpenInputDesktop(0, FALSE, DESKTOP_READOBJECTS);
    if (Input != NULL)
    {
        Result |= CHILD_INPUT;
        CloseDesktop(Input);
    }
    ExitProcess(Result);
}

static
BOOL
EnablePrivilege(
    _In_ HANDLE Token,
    _In_ PCWSTR Name)
{
    TOKEN_PRIVILEGES Privileges;

    Privileges.PrivilegeCount = 1;
    Privileges.Privileges[0].Attributes = SE_PRIVILEGE_ENABLED;
    if (!LookupPrivilegeValueW(NULL, Name, &Privileges.Privileges[0].Luid))
        return FALSE;
    return AdjustTokenPrivileges(Token, FALSE, &Privileges, 0, NULL, NULL) && GetLastError() == ERROR_SUCCESS;
}

#define SERVICE_NAME    L"LntSystemDesktop"
#define SECTION_NAME    L"Global\\LntSystemDesktopResults"
#define GO_EVENT_NAME   L"Global\\LntSystemDesktopGo"
#define CASE_COUNT      3

typedef struct _RESULTS
{
    DWORD Error[CASE_COUNT];
    DWORD ExitCode[CASE_COUNT];
} RESULTS;

static const PCSTR CaseNames[CASE_COUNT] = { "named desktop", "empty desktop", "no desktop" };
static SERVICE_STATUS_HANDLE StatusHandle;
static DWORD TargetSession;

static
VOID
RunCase(
    _In_ HANDLE Primary,
    _In_opt_ PWSTR Desktop,
    _Out_ PDWORD Error,
    _Out_ PDWORD ExitCode)
{
    STARTUPINFOW Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Info;
    WCHAR Image[MAX_PATH], CommandLine[MAX_PATH + 64];

    *Error = ERROR_SUCCESS;
    *ExitCode = 0;
    GetModuleFileNameW(NULL, Image, _countof(Image));
    StringCchPrintfW(CommandLine, _countof(CommandLine), L"\"%ls\" SystemDesktop child", Image);
    Startup.lpDesktop = Desktop;

    if (!CreateProcessAsUserW(Primary, Image, CommandLine, NULL, NULL, FALSE, CREATE_NO_WINDOW,
                              NULL, NULL, &Startup, &Info))
    {
        *Error = GetLastError();
        return;
    }

    WaitForSingleObject(Info.hProcess, INFINITE);
    if (!GetExitCodeProcess(Info.hProcess, ExitCode))
        *Error = GetLastError();
    CloseHandle(Info.hThread);
    CloseHandle(Info.hProcess);
}

static
VOID
RunCases(
    _Out_ RESULTS *Results)
{
    WCHAR Empty[] = L"";
    WCHAR Named[] = L"WinSta0\\Default";
    PWSTR Desktops[CASE_COUNT] = { Named, Empty, NULL };
    HANDLE Own, Primary = NULL;
    DWORD i, Error = ERROR_SUCCESS;

    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_DUPLICATE | TOKEN_ADJUST_PRIVILEGES, &Own))
    {
        Error = GetLastError();
    }
    else
    {
        EnablePrivilege(Own, L"SeTcbPrivilege");
        EnablePrivilege(Own, L"SeAssignPrimaryTokenPrivilege");
        EnablePrivilege(Own, L"SeIncreaseQuotaPrivilege");
        if (!DuplicateTokenEx(Own, MAXIMUM_ALLOWED, NULL, SecurityImpersonation, TokenPrimary, &Primary) ||
            !SetTokenInformation(Primary, TokenSessionId, &TargetSession, sizeof(TargetSession)))
        {
            Error = GetLastError();
        }
        CloseHandle(Own);
    }

    for (i = 0; i < CASE_COUNT; i++)
    {
        if (Error != ERROR_SUCCESS)
            Results->Error[i] = Error;
        else
            RunCase(Primary, Desktops[i], &Results->Error[i], &Results->ExitCode[i]);
    }

    if (Primary != NULL)
        CloseHandle(Primary);
}

static
VOID
WINAPI
ServiceHandler(
    _In_ DWORD Control)
{
}

static
VOID
WINAPI
ServiceMain(
    _In_ DWORD Argc,
    _In_ PWSTR *Argv)
{
    SERVICE_STATUS Status = { SERVICE_WIN32_OWN_PROCESS, SERVICE_RUNNING };
    HANDLE Section, Go;
    RESULTS *Results;

    StatusHandle = RegisterServiceCtrlHandlerW(SERVICE_NAME, ServiceHandler);
    if (StatusHandle == NULL)
        return;
    SetServiceStatus(StatusHandle, &Status);

    Go = OpenEventW(SYNCHRONIZE, FALSE, GO_EVENT_NAME);
    Section = OpenFileMappingW(FILE_MAP_WRITE, FALSE, SECTION_NAME);
    if (Go != NULL && Section != NULL)
    {
        WaitForSingleObject(Go, INFINITE);
        Results = MapViewOfFile(Section, FILE_MAP_WRITE, 0, 0, sizeof(*Results));
        if (Results != NULL)
        {
            RunCases(Results);
            UnmapViewOfFile(Results);
        }
    }
    if (Section != NULL)
        CloseHandle(Section);
    if (Go != NULL)
        CloseHandle(Go);

    Status.dwCurrentState = SERVICE_STOPPED;
    SetServiceStatus(StatusHandle, &Status);
}

static
BOOL
RunService(
    _In_ DWORD Session,
    _In_ HANDLE Go)
{
    SC_HANDLE Manager, Service;
    SERVICE_STATUS_PROCESS Status;
    WCHAR Image[MAX_PATH], CommandLine[MAX_PATH + 64];
    HANDLE Process = NULL;
    DWORD Needed;
    BOOL Ran = FALSE;

    Manager = OpenSCManagerW(NULL, NULL, SC_MANAGER_CREATE_SERVICE);
    if (Manager == NULL)
        return FALSE;

    GetModuleFileNameW(NULL, Image, _countof(Image));
    StringCchPrintfW(CommandLine, _countof(CommandLine), L"\"%ls\" SystemDesktop service %lu", Image, Session);
    Service = CreateServiceW(Manager, SERVICE_NAME, SERVICE_NAME, SERVICE_ALL_ACCESS, SERVICE_WIN32_OWN_PROCESS,
                             SERVICE_DEMAND_START, SERVICE_ERROR_IGNORE, CommandLine,
                             NULL, NULL, NULL, NULL, NULL);
    ok(Service != NULL, "CreateServiceW failed %lu\n", GetLastError());
    if (Service != NULL)
    {
        Ran = StartServiceW(Service, 0, NULL);
        ok(Ran, "StartServiceW failed %lu\n", GetLastError());
        if (Ran)
        {
            Ran = QueryServiceStatusEx(Service, SC_STATUS_PROCESS_INFO, (PBYTE)&Status, sizeof(Status), &Needed);
            if (Ran)
                Process = OpenProcess(SYNCHRONIZE, FALSE, Status.dwProcessId);
            ok(Process != NULL, "Cannot open the service process %lu\n", GetLastError());
            SetEvent(Go);
            if (Process != NULL)
            {
                WaitForSingleObject(Process, INFINITE);
                CloseHandle(Process);
            }
            Ran = Process != NULL;
        }
        ok(DeleteService(Service), "DeleteService failed %lu\n", GetLastError());
        CloseServiceHandle(Service);
    }
    CloseServiceHandle(Manager);
    return Ran;
}

START_TEST(SystemDesktop)
{
    SERVICE_TABLE_ENTRYW Table[] = { { (PWSTR)SERVICE_NAME, ServiceMain }, { NULL, NULL } };
    SC_HANDLE Manager;
    HANDLE Section, Go;
    RESULTS *Results;
    DWORD Session, i;
    char **Arguments;
    int Count;

    Count = winetest_get_mainargs(&Arguments);
    if (Count >= 3 && !strcmp(Arguments[2], "child"))
    {
        RunChild();
        return;
    }
    if (Count >= 4 && !strcmp(Arguments[2], "service"))
    {
        TargetSession = strtoul(Arguments[3], NULL, 10);
        StartServiceCtrlDispatcherW(Table);
        return;
    }

    Manager = OpenSCManagerW(NULL, NULL, SC_MANAGER_CREATE_SERVICE);
    if (Manager == NULL)
    {
        skip("Cannot create a service, run elevated\n");
        return;
    }
    CloseServiceHandle(Manager);

    ok(ProcessIdToSessionId(GetCurrentProcessId(), &Session), "No session %lu\n", GetLastError());
    Go = CreateEventW(NULL, TRUE, FALSE, GO_EVENT_NAME);
    Section = CreateFileMappingW(INVALID_HANDLE_VALUE, NULL, PAGE_READWRITE, 0, sizeof(*Results), SECTION_NAME);
    Results = Section != NULL ? MapViewOfFile(Section, FILE_MAP_WRITE, 0, 0, sizeof(*Results)) : NULL;
    ok(Go != NULL && Results != NULL, "Cannot create the shared objects %lu\n", GetLastError());

    if (Go != NULL && Results != NULL && RunService(Session, Go))
    {
        for (i = 0; i < CASE_COUNT; i++)
        {
            DWORD ExitCode = Results->ExitCode[i];

            ok(Results->Error[i] == ERROR_SUCCESS, "%s: error %lu\n", CaseNames[i], Results->Error[i]);
            ok(ExitCode & CHILD_REPORTED, "%s: child exited with 0x%lx\n", CaseNames[i], ExitCode);
            ok(ExitCode & CHILD_WINSTA0, "%s: not on WinSta0 (0x%lx)\n", CaseNames[i], ExitCode);
            ok(ExitCode & CHILD_DEFAULT, "%s: not on the Default desktop (0x%lx)\n", CaseNames[i], ExitCode);
            ok(ExitCode & CHILD_INPUT, "%s: cannot open the input desktop (0x%lx)\n", CaseNames[i], ExitCode);
        }
    }

    if (Results != NULL)
        UnmapViewOfFile(Results);
    if (Section != NULL)
        CloseHandle(Section);
    if (Go != NULL)
        CloseHandle(Go);
}
