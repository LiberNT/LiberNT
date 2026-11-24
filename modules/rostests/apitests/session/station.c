/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Act as the logon process or a sibling of it in a new session for the window station tests
 * COPYRIGHT:   Copyright 2026 Emrul Islam <emrul@emrul.com>
 */

#include <windows.h>
#include <stdio.h>
#include "station_report.h"

BOOL WINAPI RegisterLogonProcess(DWORD dwProcessId, BOOL bRegister);

static WCHAR Nonce[STATION_NONCE_LENGTH + 1];

static VOID
WriteReport(WCHAR Role, STATION_REPORT *Report)
{
    WCHAR Path[MAX_PATH];
    DWORD Written;
    HANDLE File;

    Report->Sequence++;
    if (!StationReportPath(Path, Nonce, Role))
        return;
    File = CreateFileW(Path, GENERIC_WRITE, FILE_SHARE_READ, NULL, CREATE_ALWAYS, 0, NULL);
    if (File == INVALID_HANDLE_VALUE)
        return;
    WriteFile(File, Report, sizeof(*Report), &Written, NULL);
    CloseHandle(File);
}

static HANDLE
OpenStep(PCWSTR Step)
{
    WCHAR Name[96];

    StationEventName(Name, Nonce, Step);
    return OpenEventW(SYNCHRONIZE | EVENT_MODIFY_STATE, FALSE, Name);
}

static BOOL
WaitStep(PCWSTR Step)
{
    HANDLE Event = OpenStep(Step);
    BOOL Signalled;

    if (!Event)
        return FALSE;
    Signalled = WaitForSingleObject(Event, 120000) == WAIT_OBJECT_0;
    CloseHandle(Event);
    return Signalled;
}

static VOID
SignalStep(PCWSTR Step)
{
    HANDLE Event = OpenStep(Step);

    if (!Event)
        return;
    SetEvent(Event);
    CloseHandle(Event);
}

static BOOL
StationVisible(HWINSTA Station)
{
    USEROBJECTFLAGS Flags = { 0 };

    return Station && GetUserObjectInformationW(Station, UOI_FLAGS, &Flags, sizeof(Flags), NULL) &&
           (Flags.dwFlags & WSF_VISIBLE);
}

static BOOL
SwitchEventExists(VOID)
{
    HANDLE Event = OpenEventW(SYNCHRONIZE, FALSE, L"WinSta0_DesktopSwitch");

    if (!Event)
        return FALSE;
    CloseHandle(Event);
    return TRUE;
}

static VOID
RunLogonThenExit(PCWSTR Self)
{
    STATION_REPORT Report = { 0 };
    PROCESS_INFORMATION Sibling = { 0 };
    STARTUPINFOW Startup = { sizeof(Startup) };
    WCHAR Command[MAX_PATH + 64];
    HWINSTA Station;

    Report.ProcessId = GetCurrentProcessId();
    Report.ProcessStation = GetProcessWindowStation() != NULL;
    Report.Registered = RegisterLogonProcess(Report.ProcessId, TRUE);
    _snwprintf(Command, ARRAYSIZE(Command), L"\"%ls\" %ls S", Self, Nonce);
    Command[ARRAYSIZE(Command) - 1] = 0;
    if (CreateProcessW(Self, Command, NULL, NULL, FALSE, 0, NULL, NULL, &Startup, &Sibling))
    {
        Report.SiblingPid = Sibling.dwProcessId;
        CloseHandle(Sibling.hThread);
        CloseHandle(Sibling.hProcess);
        WaitStep(L"SiblingReady");
    }
    Station = CreateWindowStationW(L"WinSta0", 0, WINSTA_ALL_ACCESS, NULL);
    Report.Created = Station != NULL;
    Report.Visible = StationVisible(Station);
    Report.SwitchEvent = SwitchEventExists();
    Report.DesktopCreated = Station && SetProcessWindowStation(Station) &&
                            CreateDesktopW(L"Default", NULL, NULL, 0, GENERIC_ALL, NULL) != NULL;
    Report.Stage = 1;
    WriteReport(L'R', &Report);
    WaitStep(L"Exit");
    ExitProcess(0);
}

static VOID
RunSibling(VOID)
{
    STATION_REPORT Report = { 0 };
    HWINSTA Station, Again, Other;

    Report.ProcessId = GetCurrentProcessId();
    Report.ProcessStation = GetProcessWindowStation() != NULL;
    WriteReport(L'S', &Report);
    SignalStep(L"SiblingReady");

    WaitStep(L"Open");
    Station = OpenWindowStationW(L"WinSta0", FALSE, WINSTA_ENUMDESKTOPS | WINSTA_READATTRIBUTES);
    Report.Opened = Station != NULL;
    Report.OpenedVisible = StationVisible(Station);
    Report.Stage = 1;
    WriteReport(L'S', &Report);

    WaitStep(L"Close");
    Report.Closed = Station && CloseWindowStation(Station);
    Again = OpenWindowStationW(L"WinSta0", FALSE, WINSTA_ENUMDESKTOPS);
    Report.ReopenError = Again ? ERROR_SUCCESS : GetLastError();
    Report.ReopenVisible = StationVisible(Again);
    if (Again)
        CloseWindowStation(Again);
    Other = CreateWindowStationW(L"LntStationOther", 0, WINSTA_ALL_ACCESS, NULL);
    Report.OtherCreated = Other != NULL;
    Report.OtherVisible = StationVisible(Other);
    Report.SwitchEventAfterOther = SwitchEventExists();
    Report.Stage = 2;
    WriteReport(L'S', &Report);
    Sleep(INFINITE);
}

static VOID
RunLogonCloseThenStay(VOID)
{
    STATION_REPORT Report = { 0 };
    HWINSTA Station;

    Report.ProcessId = GetCurrentProcessId();
    Report.ProcessStation = GetProcessWindowStation() != NULL;
    Report.Registered = RegisterLogonProcess(Report.ProcessId, TRUE);
    WaitStep(L"Go");
    Station = CreateWindowStationW(L"WinSta0", 0, WINSTA_ALL_ACCESS, NULL);
    Report.Created = Station != NULL;
    Report.Visible = StationVisible(Station);
    Report.SwitchEvent = SwitchEventExists();
    Report.Closed = Station && CloseWindowStation(Station);
    Report.SwitchEventAfterClose = SwitchEventExists();
    Station = CreateWindowStationW(L"WinSta0", 0, WINSTA_ALL_ACCESS, NULL);
    Report.Recreated = Station != NULL;
    Report.RecreatedVisible = StationVisible(Station);
    Report.SwitchEventAfterRecreate = SwitchEventExists();
    Report.DesktopCreated = Station && SetProcessWindowStation(Station) &&
                            CreateDesktopW(L"Default", NULL, NULL, 0, GENERIC_ALL, NULL) != NULL;
    Report.Stage = 1;
    WriteReport(L'C', &Report);
    Sleep(INFINITE);
}

static BOOL
ReadRoleReport(WCHAR Role, STATION_REPORT *Report)
{
    WCHAR Path[MAX_PATH];
    HANDLE File;
    DWORD Read;
    BOOL Success;

    if (!StationReportPath(Path, Nonce, Role))
        return FALSE;
    File = CreateFileW(Path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    if (File == INVALID_HANDLE_VALUE)
        return FALSE;
    Success = ReadFile(File, Report, sizeof(*Report), &Read, NULL) && Read == sizeof(*Report);
    CloseHandle(File);
    return Success;
}

static BOOL
SpawnRole(PCWSTR Self, WCHAR Mode, BOOL Restricted, PHANDLE Process)
{
    PROCESS_INFORMATION Info = { 0 };
    STARTUPINFOW Startup = { sizeof(Startup) };
    WCHAR Command[MAX_PATH + 64];
    HANDLE Token = NULL, Limited = NULL;
    BOOL Started;

    _snwprintf(Command, ARRAYSIZE(Command), L"\"%ls\" %ls %lc", Self, Nonce, Mode);
    Command[ARRAYSIZE(Command) - 1] = 0;
    if (Restricted)
    {
        if (!OpenProcessToken(GetCurrentProcess(), TOKEN_ALL_ACCESS, &Token) ||
            !CreateRestrictedToken(Token, DISABLE_MAX_PRIVILEGE, 0, NULL, 0, NULL, 0, NULL, &Limited))
        {
            if (Limited)
                CloseHandle(Limited);
            if (Token)
                CloseHandle(Token);
            return FALSE;
        }
        Started = CreateProcessAsUserW(Limited, Self, Command, NULL, NULL, FALSE, 0, NULL, NULL, &Startup, &Info);
        CloseHandle(Limited);
        CloseHandle(Token);
    }
    else
    {
        Started = CreateProcessW(Self, Command, NULL, NULL, FALSE, 0, NULL, NULL, &Startup, &Info);
    }
    if (!Started)
        return FALSE;
    CloseHandle(Info.hThread);
    if (Process)
        *Process = Info.hProcess;
    else
        CloseHandle(Info.hProcess);
    return TRUE;
}

static VOID
RunLean(VOID)
{
    STATION_REPORT Report = { 0 };
    HWINSTA Station;
    HANDLE Token;
    DWORD Length;

    Report.ProcessId = GetCurrentProcessId();
    Report.Value[SV_TOKEN_SESSION] = MAXDWORD;
    Report.Value[SV_PROCESS_SESSION] = MAXDWORD;
    if (OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &Token))
    {
        GetTokenInformation(Token, TokenSessionId, &Report.Value[SV_TOKEN_SESSION], sizeof(DWORD), &Length);
        CloseHandle(Token);
    }
    ProcessIdToSessionId(Report.ProcessId, &Report.Value[SV_PROCESS_SESSION]);
    Report.Registered = RegisterLogonProcess(Report.ProcessId, TRUE);
    WaitStep(L"Go");
    Station = CreateWindowStationW(L"WinSta0", 0, WINSTA_ALL_ACCESS, NULL);
    Report.Created = Station != NULL;
    Report.Visible = StationVisible(Station);
    Report.SwitchEvent = SwitchEventExists();
    Report.Closed = Station && CloseWindowStation(Station);
    Report.Stage = 1;
    WriteReport(L'L', &Report);
    Sleep(INFINITE);
}

static VOID
RunDeregister(VOID)
{
    STATION_REPORT Report = { 0 };
    HWINSTA Station, Again;

    Report.ProcessId = GetCurrentProcessId();
    Report.Registered = RegisterLogonProcess(Report.ProcessId, TRUE);
    Station = CreateWindowStationW(L"WinSta0", 0, WINSTA_ALL_ACCESS, NULL);
    Report.Created = Station != NULL;
    Report.Visible = StationVisible(Station);
    Report.SwitchEvent = SwitchEventExists();
    Report.Stage = 1;
    WriteReport(L'D', &Report);

    WaitStep(L"Dereg");
    Report.Value[SV_DEREGISTERED] = RegisterLogonProcess(Report.ProcessId, FALSE);
    Report.Value[SV_VISIBLE_AFTER] = StationVisible(Station);
    Report.Value[SV_SWITCH_EVENT_AFTER] = SwitchEventExists();
    Report.Value[SV_REREGISTERED] = RegisterLogonProcess(Report.ProcessId, TRUE);
    Again = CreateWindowStationW(L"WinSta0", 0, WINSTA_ALL_ACCESS, NULL);
    Report.Value[SV_AGAIN_CREATED] = Again != NULL;
    Report.Value[SV_AGAIN_VISIBLE] = StationVisible(Again);
    Report.Stage = 2;
    WriteReport(L'D', &Report);
    Sleep(INFINITE);
}

static VOID
RunOccupiedOwner(PCWSTR Self)
{
    STATION_REPORT Report = { 0 };
    HWINSTA Station;

    Report.ProcessId = GetCurrentProcessId();
    Report.Registered = RegisterLogonProcess(Report.ProcessId, TRUE);
    Station = CreateWindowStationW(L"WinSta0", 0, WINSTA_ALL_ACCESS, NULL);
    Report.Created = Station != NULL;
    Report.Visible = StationVisible(Station);
    Report.SwitchEvent = SwitchEventExists();
    WriteReport(L'O', &Report);
    if (SpawnRole(Self, L'U', FALSE, NULL))
        WaitStep(L"SiblingDone");
    Report.Value[SV_VISIBLE_AFTER] = StationVisible(Station);
    Report.Value[SV_SWITCH_EVENT_AFTER] = SwitchEventExists();
    Report.Stage = 1;
    WriteReport(L'O', &Report);
    Sleep(INFINITE);
}

static VOID
RunOccupiedSibling(VOID)
{
    STATION_REPORT Report = { 0 }, Owner = { 0 };

    Report.ProcessId = GetCurrentProcessId();
    ReadRoleReport(L'O', &Owner);
    SetLastError(0);
    Report.Value[SV_FOREIGN_DEREGISTER] = RegisterLogonProcess(Owner.ProcessId, FALSE);
    Report.Value[SV_FOREIGN_DEREGISTER_ERROR] = GetLastError();
    SetLastError(0);
    Report.Value[SV_FOREIGN_REGISTER] = RegisterLogonProcess(Report.ProcessId, TRUE);
    Report.Value[SV_FOREIGN_REGISTER_ERROR] = GetLastError();
    Report.Stage = 1;
    WriteReport(L'U', &Report);
    SignalStep(L"SiblingDone");
    Sleep(INFINITE);
}

static VOID
RunEmptySlotOwner(PCWSTR Self)
{
    STATION_REPORT Report = { 0 };
    HWINSTA Station;

    Report.ProcessId = GetCurrentProcessId();
    SetLastError(0);
    Report.Value[SV_SPAWNED] = SpawnRole(Self, L'X', TRUE, NULL);
    Report.Value[SV_SPAWN_ERROR] = GetLastError();
    WaitStep(L"SiblingDone");
    Report.Registered = RegisterLogonProcess(Report.ProcessId, TRUE);
    Station = CreateWindowStationW(L"WinSta0", 0, WINSTA_ALL_ACCESS, NULL);
    Report.Created = Station != NULL;
    Report.Visible = StationVisible(Station);
    Report.SwitchEvent = SwitchEventExists();
    Report.Stage = 1;
    WriteReport(L'E', &Report);
    Sleep(INFINITE);
}

static VOID
RunUntrustedSibling(VOID)
{
    STATION_REPORT Report = { 0 };
    HWINSTA Station;

    Report.ProcessId = GetCurrentProcessId();
    SetLastError(0);
    Report.Value[SV_UNTRUSTED_REGISTER] = RegisterLogonProcess(Report.ProcessId, TRUE);
    Report.Value[SV_UNTRUSTED_REGISTER_ERROR] = GetLastError();
    SetLastError(0);
    Station = CreateWindowStationW(L"WinSta0", 0, WINSTA_ALL_ACCESS, NULL);
    Report.Value[SV_UNTRUSTED_CREATE] = Station != NULL;
    Report.Value[SV_UNTRUSTED_CREATE_ERROR] = GetLastError();
    if (Station)
        CloseWindowStation(Station);
    Report.SwitchEvent = SwitchEventExists();
    Report.Stage = 1;
    WriteReport(L'X', &Report);
    SignalStep(L"SiblingDone");
    Sleep(INFINITE);
}

static BOOL
DesktopIsDefault(HDESK Desktop)
{
    WCHAR Name[64] = { 0 };

    return Desktop && GetUserObjectInformationW(Desktop, UOI_NAME, Name, sizeof(Name) - sizeof(WCHAR), NULL) &&
           !lstrcmpiW(Name, L"Default");
}

static VOID
RunActiveOwner(PCWSTR Self)
{
    STATION_REPORT Report = { 0 };
    HWINSTA Station;
    HDESK Desktop = NULL, Input;
    HWND Window = NULL;

    Report.ProcessId = GetCurrentProcessId();
    Report.Registered = RegisterLogonProcess(Report.ProcessId, TRUE);
    Station = CreateWindowStationW(L"WinSta0", 0, WINSTA_ALL_ACCESS, NULL);
    Report.Created = Station != NULL;
    Report.Visible = StationVisible(Station);
    Report.SwitchEvent = SwitchEventExists();
    if (Station && SetProcessWindowStation(Station))
        Desktop = CreateDesktopW(L"Default", NULL, NULL, 0, GENERIC_ALL, NULL);
    Report.DesktopCreated = Desktop != NULL;
    if (Desktop && SetThreadDesktop(Desktop))
        Report.Value[SV_SWITCHED] = SwitchDesktop(Desktop);
    Input = OpenInputDesktop(0, FALSE, GENERIC_READ);
    Report.Value[SV_INPUT_OPENED] = Input != NULL;
    Report.Value[SV_INPUT_IS_DEFAULT] = DesktopIsDefault(Input);
    if (Input)
        CloseDesktop(Input);
    if (Report.Value[SV_SWITCHED])
        Window = CreateWindowExW(0, L"STATIC", L"LntStation", WS_POPUP | WS_VISIBLE, 0, 0, 32, 32, NULL, NULL, NULL, NULL);
    if (Window)
    {
        SetForegroundWindow(Window);
        Report.Value[SV_FOREGROUND] = GetForegroundWindow() == Window;
    }
    if (SpawnRole(Self, L'V', FALSE, NULL))
        WaitStep(L"SiblingReady");
    Report.Stage = 1;
    WriteReport(L'A', &Report);
    WaitStep(L"Exit");
    ExitProcess(0);
}

static VOID
RunActiveSibling(PCWSTR Self)
{
    STATION_REPORT Report = { 0 }, Fresh = { 0 };
    HWINSTA Station, Again;
    HDESK Desktop = NULL, Input;
    HANDLE Process;

    Report.ProcessId = GetCurrentProcessId();
    Station = OpenWindowStationW(L"WinSta0", FALSE, GENERIC_ALL);
    Report.Opened = Station != NULL;
    Report.OpenedVisible = StationVisible(Station);
    if (Station && SetProcessWindowStation(Station))
        Desktop = OpenDesktopW(L"Default", 0, FALSE, GENERIC_ALL);
    Report.DesktopCreated = Desktop != NULL;
    Input = OpenInputDesktop(0, FALSE, GENERIC_READ);
    Report.Value[SV_INPUT_OPENED] = Input != NULL;
    Report.Value[SV_INPUT_IS_DEFAULT] = DesktopIsDefault(Input);
    if (Input)
        CloseDesktop(Input);
    Report.Value[SV_FOREGROUND] = GetForegroundWindow() != NULL;
    Report.Stage = 1;
    WriteReport(L'V', &Report);
    SignalStep(L"SiblingReady");

    WaitStep(L"After");
    Input = OpenInputDesktop(0, FALSE, GENERIC_READ);
    Report.Value[SV_INPUT_OPENED_AFTER] = Input != NULL;
    if (Input)
        CloseDesktop(Input);
    Report.Value[SV_SWITCHED_AFTER] = Desktop && SwitchDesktop(Desktop);
    Report.Value[SV_VISIBLE_AFTER] = StationVisible(Station);
    Report.Value[SV_FOREGROUND_AFTER] = GetForegroundWindow() != NULL;
    Report.Value[SV_REREGISTERED] = RegisterLogonProcess(Report.ProcessId, TRUE);
    Again = CreateWindowStationW(L"WinSta0", 0, WINSTA_ALL_ACCESS, NULL);
    Report.Value[SV_AGAIN_CREATED] = Again != NULL;
    Report.Value[SV_AGAIN_VISIBLE] = StationVisible(Again);
    Report.Value[SV_SWITCH_EVENT_AFTER] = SwitchEventExists();
    if (SpawnRole(Self, L'F', FALSE, &Process))
    {
        WaitForSingleObject(Process, 20000);
        CloseHandle(Process);
        if (ReadRoleReport(L'F', &Fresh) && Fresh.Stage == 1)
        {
            Report.Value[SV_FRESH_RAN] = TRUE;
            Report.Value[SV_FRESH_STATION] = Fresh.Value[SV_FRESH_STATION];
            Report.Value[SV_FRESH_DESKTOP] = Fresh.Value[SV_FRESH_DESKTOP];
        }
    }
    Report.Stage = 2;
    WriteReport(L'V', &Report);
    Sleep(INFINITE);
}

static VOID
RunFresh(VOID)
{
    STATION_REPORT Report = { 0 };

    Report.ProcessId = GetCurrentProcessId();
    Report.Value[SV_FRESH_STATION] = GetProcessWindowStation() != NULL;
    Report.Value[SV_FRESH_DESKTOP] = GetThreadDesktop(GetCurrentThreadId()) != NULL;
    Report.Stage = 1;
    WriteReport(L'F', &Report);
}

static VOID
RunRetry(VOID)
{
    STATION_REPORT Report = { 0 };
    HWINSTA Station, Reopened;

    Report.ProcessId = GetCurrentProcessId();
    Report.Registered = RegisterLogonProcess(Report.ProcessId, TRUE);
    WaitStep(L"Go");
    SetLastError(0);
    Station = CreateWindowStationW(L"WinSta0", 0, WINSTA_ALL_ACCESS, NULL);
    Report.Value[SV_FIRST_CREATED] = Station != NULL;
    Report.Value[SV_FIRST_ERROR] = GetLastError();
    Report.Value[SV_FIRST_SWITCH_EVENT] = SwitchEventExists();
    SetLastError(0);
    Reopened = OpenWindowStationW(L"WinSta0", FALSE, WINSTA_ENUMDESKTOPS);
    Report.Value[SV_FIRST_REOPEN_ERROR] = Reopened ? ERROR_SUCCESS : GetLastError();
    if (Reopened)
        CloseWindowStation(Reopened);
    Report.Stage = 1;
    WriteReport(L'Y', &Report);

    WaitStep(L"Retry");
    Station = CreateWindowStationW(L"WinSta0", 0, WINSTA_ALL_ACCESS, NULL);
    Report.Value[SV_RETRY_CREATED] = Station != NULL;
    Report.Value[SV_RETRY_VISIBLE] = StationVisible(Station);
    Report.Value[SV_RETRY_SWITCH_EVENT] = SwitchEventExists();
    Report.Stage = 2;
    WriteReport(L'Y', &Report);
    Sleep(INFINITE);
}

static VOID
RunRace(WCHAR Role, PCWSTR Self)
{
    STATION_REPORT Report = { 0 };
    HWINSTA Station, Seam;

    Report.ProcessId = GetCurrentProcessId();
    if (Role == L'Z')
    {
        Report.Registered = RegisterLogonProcess(Report.ProcessId, TRUE);
        if (SpawnRole(Self, L'W', FALSE, NULL))
            WaitStep(L"SiblingReady");
    }
    else
    {
        SignalStep(L"SiblingReady");
    }
    WriteReport(Role, &Report);
    WaitStep(L"Go");
    SetLastError(0);
    Station = CreateWindowStationW(L"WinSta0", 0, WINSTA_ALL_ACCESS, NULL);
    Report.Value[SV_RACE_CREATED] = Station != NULL;
    Report.Value[SV_RACE_ERROR] = GetLastError();
    Report.Value[SV_RACE_VISIBLE] = StationVisible(Station);
    Report.SwitchEvent = SwitchEventExists();
    Report.Stage = 1;
    WriteReport(Role, &Report);
    if (Role == L'W')
    {
        WaitStep(L"Seam");
        Seam = CreateWindowStationW(L"WinSta0", 0, WINSTA_ALL_ACCESS, NULL);
        Report.Value[SV_SEAM_CREATED] = Seam != NULL;
        Report.Value[SV_SEAM_VISIBLE] = StationVisible(Seam);
        if (Seam)
            CloseWindowStation(Seam);
        Report.Stage = 2;
        WriteReport(Role, &Report);
    }
    Sleep(INFINITE);
}

static VOID
RunTwoPhaseCreator(WCHAR Role, PCWSTR Self)
{
    STATION_REPORT Report = { 0 };
    HWINSTA Station, Reopened;

    Report.ProcessId = GetCurrentProcessId();
    if (Role == L'J')
        Report.Registered = RegisterLogonProcess(Report.ProcessId, TRUE);
    if (SpawnRole(Self, L'Q', FALSE, NULL))
        WaitStep(L"SiblingReady");
    WriteReport(Role, &Report);

    WaitStep(L"Go");
    SetLastError(0);
    Station = CreateWindowStationW(L"WinSta0", 0, WINSTA_ALL_ACCESS, NULL);
    Report.Value[SV_FIRST_CREATED] = Station != NULL;
    Report.Value[SV_FIRST_ERROR] = GetLastError();
    Report.Value[SV_FIRST_VISIBLE] = StationVisible(Station);
    Report.Value[SV_FIRST_SWITCH_EVENT] = SwitchEventExists();
    if (Station)
        CloseWindowStation(Station);
    SetLastError(0);
    Reopened = OpenWindowStationW(L"WinSta0", FALSE, WINSTA_ENUMDESKTOPS);
    Report.Value[SV_FIRST_REOPEN_ERROR] = Reopened ? ERROR_SUCCESS : GetLastError();
    if (Reopened)
        CloseWindowStation(Reopened);
    Report.Stage = 1;
    WriteReport(Role, &Report);

    WaitStep(L"Retry");
    if (Role == L'K')
        Report.Registered = RegisterLogonProcess(Report.ProcessId, TRUE);
    Station = CreateWindowStationW(L"WinSta0", 0, WINSTA_ALL_ACCESS, NULL);
    Report.Value[SV_RETRY_CREATED] = Station != NULL;
    Report.Value[SV_RETRY_VISIBLE] = StationVisible(Station);
    Report.Value[SV_RETRY_SWITCH_EVENT] = SwitchEventExists();
    Report.Stage = 2;
    WriteReport(Role, &Report);
    Sleep(INFINITE);
}

static VOID
RunOpener(VOID)
{
    STATION_REPORT Report = { 0 };
    HWINSTA Station;

    Report.ProcessId = GetCurrentProcessId();
    Report.ProcessStation = GetProcessWindowStation() != NULL;
    SignalStep(L"SiblingReady");

    WaitStep(L"Open");
    SetLastError(0);
    Station = OpenWindowStationW(L"WinSta0", FALSE, WINSTA_ENUMDESKTOPS);
    Report.Value[SV_OPEN_DURING] = Station != NULL;
    Report.Value[SV_OPEN_DURING_ERROR] = GetLastError();
    if (Station)
        CloseWindowStation(Station);
    Report.Stage = 1;
    WriteReport(L'Q', &Report);

    WaitStep(L"After");
    SetLastError(0);
    Station = OpenWindowStationW(L"WinSta0", FALSE, WINSTA_ENUMDESKTOPS);
    Report.Value[SV_OPEN_AFTER_ERROR] = Station ? ERROR_SUCCESS : GetLastError();
    if (Station)
        CloseWindowStation(Station);
    Report.Stage = 2;
    WriteReport(L'Q', &Report);
    Sleep(INFINITE);
}

static DWORD WINAPI
DeregisterWhenAsked(PVOID Context)
{
    STATION_REPORT *Report = Context;

    /* A thread that first enters win32k while its WinSta0 is still provisional may be refused a desktop */
    GetProcessWindowStation();
    SignalStep(L"SiblingReady");
    WaitStep(L"Dereg");
    SetLastError(0);
    Report->Value[SV_DEREGISTERED] = RegisterLogonProcess(Report->ProcessId, FALSE);
    Report->Value[SV_DEREGISTER_ERROR] = GetLastError();
    SignalStep(L"SiblingDone");
    return 0;
}

static VOID
RunInFlightDetach(VOID)
{
    STATION_REPORT Report = { 0 };
    HWINSTA Station;
    HANDLE Thread;

    Report.ProcessId = GetCurrentProcessId();
    Report.Registered = RegisterLogonProcess(Report.ProcessId, TRUE);
    Thread = CreateThread(NULL, 0, DeregisterWhenAsked, &Report, 0, NULL);
    if (Thread)
        WaitStep(L"SiblingReady");
    WriteReport(L'H', &Report);

    WaitStep(L"Go");
    SetLastError(0);
    Station = CreateWindowStationW(L"WinSta0", 0, WINSTA_ALL_ACCESS, NULL);
    Report.Value[SV_FIRST_CREATED] = Station != NULL;
    Report.Value[SV_FIRST_ERROR] = GetLastError();
    Report.Value[SV_FIRST_VISIBLE] = StationVisible(Station);
    Report.Value[SV_FIRST_SWITCH_EVENT] = SwitchEventExists();
    if (Thread)
    {
        WaitForSingleObject(Thread, 60000);
        CloseHandle(Thread);
    }
    Report.Stage = 1;
    WriteReport(L'H', &Report);
    Sleep(INFINITE);
}

typedef struct _STATION_HANDLE_ENTRY
{
    PVOID Object;
    ULONG_PTR UniqueProcessId;
    ULONG_PTR HandleValue;
    ULONG GrantedAccess;
    USHORT CreatorBackTraceIndex;
    USHORT ObjectTypeIndex;
    ULONG HandleAttributes;
    ULONG Reserved;
} STATION_HANDLE_ENTRY;

typedef struct _STATION_HANDLE_INFORMATION
{
    ULONG_PTR NumberOfHandles;
    ULONG_PTR Reserved;
    STATION_HANDLE_ENTRY Handles[1];
} STATION_HANDLE_INFORMATION;

typedef struct _STATION_DUP_CONTEXT
{
    STATION_REPORT *Report;
    HANDLE Target;
} STATION_DUP_CONTEXT;

static BOOL
IsWindowStationHandle(HANDLE Handle)
{
    typedef LONG (NTAPI *PQUERY_OBJECT)(HANDLE, ULONG, PVOID, ULONG, PULONG);
    PQUERY_OBJECT Query = (PQUERY_OBJECT)GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "NtQueryObject");
    union
    {
        struct
        {
            USHORT Length;
            USHORT MaximumLength;
            PWSTR Buffer;
        } Name;
        UCHAR Buffer[512];
    } Type;

    if (!Query || Query(Handle, 2, &Type, sizeof(Type), NULL) < 0 || !Type.Name.Buffer)
        return FALSE;
    return Type.Name.Length == sizeof(L"WindowStation") - sizeof(WCHAR) &&
           !memcmp(Type.Name.Buffer, L"WindowStation", Type.Name.Length);
}

static DWORD WINAPI
DuplicateWhenAsked(PVOID Parameter)
{
    typedef LONG (NTAPI *PQUERY_SYSTEM)(ULONG, PVOID, ULONG, PULONG);
    STATION_DUP_CONTEXT *Context = Parameter;
    PQUERY_SYSTEM Query = (PQUERY_SYSTEM)GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "NtQuerySystemInformation");
    STATION_HANDLE_INFORMATION *Info;
    ULONG Size = 4 << 20, Index;
    HANDLE Copy;

    WaitStep(L"Dup");
    Info = HeapAlloc(GetProcessHeap(), 0, Size);
    if (Info && Query && Query(64, Info, Size, NULL) >= 0)
    {
        for (Index = 0; Index < Info->NumberOfHandles; Index++)
        {
            HANDLE Handle = (HANDLE)Info->Handles[Index].HandleValue;

            if (Info->Handles[Index].UniqueProcessId != GetCurrentProcessId() || !IsWindowStationHandle(Handle))
                continue;
            Context->Report->Value[SV_DUP_CANDIDATES]++;
            SetLastError(0);
            if (DuplicateHandle(GetCurrentProcess(), Handle, Context->Target, &Copy, 0, FALSE, DUPLICATE_SAME_ACCESS))
                Context->Report->Value[SV_DUP_DURING]++;
            else
                Context->Report->Value[SV_DUP_DURING_ERROR] = GetLastError();
        }
    }
    if (Info)
        HeapFree(GetProcessHeap(), 0, Info);
    SignalStep(L"SiblingDone");
    return 0;
}

static VOID
RunDuplicateWhilePending(PCWSTR Self)
{
    STATION_REPORT Report = { 0 };
    STATION_DUP_CONTEXT Context = { &Report, NULL };
    HWINSTA Station;
    HANDLE Thread = NULL, Copy;

    Report.ProcessId = GetCurrentProcessId();
    Report.Registered = RegisterLogonProcess(Report.ProcessId, TRUE);
    if (SpawnRole(Self, L'Q', FALSE, &Context.Target))
    {
        WaitStep(L"SiblingReady");
        Thread = CreateThread(NULL, 0, DuplicateWhenAsked, &Context, 0, NULL);
    }
    WriteReport(L'G', &Report);

    WaitStep(L"Go");
    SetLastError(0);
    Station = CreateWindowStationW(L"WinSta0", 0, WINSTA_ALL_ACCESS, NULL);
    Report.Value[SV_FIRST_CREATED] = Station != NULL;
    Report.Value[SV_FIRST_ERROR] = GetLastError();
    Report.Value[SV_FIRST_VISIBLE] = StationVisible(Station);
    if (Thread)
    {
        WaitForSingleObject(Thread, 60000);
        CloseHandle(Thread);
    }
    Report.Value[SV_DUP_AFTER] = Station && Context.Target &&
                                 DuplicateHandle(GetCurrentProcess(), Station, Context.Target, &Copy, 0, FALSE,
                                                 DUPLICATE_SAME_ACCESS);
    Report.Stage = 1;
    WriteReport(L'G', &Report);
    Sleep(INFINITE);
}

static BOOL
IsNamedWinSta0(HANDLE Handle)
{
    typedef LONG (NTAPI *PQUERY_OBJECT)(HANDLE, ULONG, PVOID, ULONG, PULONG);
    PQUERY_OBJECT Query = (PQUERY_OBJECT)GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "NtQueryObject");
    static const WCHAR Suffix[] = L"\\WinSta0";
    union
    {
        struct
        {
            USHORT Length;
            USHORT MaximumLength;
            PWSTR Buffer;
        } Name;
        UCHAR Buffer[1024];
    } Name;
    USHORT SuffixLength = sizeof(Suffix) - sizeof(WCHAR);

    if (!Query || Query(Handle, 1, &Name, sizeof(Name), NULL) < 0 || !Name.Name.Buffer ||
        Name.Name.Length < SuffixLength)
    {
        return FALSE;
    }
    return !_wcsnicmp(Name.Name.Buffer + (Name.Name.Length - SuffixLength) / sizeof(WCHAR), Suffix,
                      SuffixLength / sizeof(WCHAR));
}

static ULONG
FindWinSta0Handles(HANDLE *Candidate)
{
    typedef LONG (NTAPI *PQUERY_SYSTEM)(ULONG, PVOID, ULONG, PULONG);
    PQUERY_SYSTEM Query = (PQUERY_SYSTEM)GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "NtQuerySystemInformation");
    STATION_HANDLE_INFORMATION *Info;
    ULONG Size = 4 << 20, Index, Count = 0;

    *Candidate = NULL;
    Info = HeapAlloc(GetProcessHeap(), 0, Size);
    if (Info && Query && Query(64, Info, Size, NULL) >= 0)
    {
        for (Index = 0; Index < Info->NumberOfHandles; Index++)
        {
            HANDLE Handle = (HANDLE)Info->Handles[Index].HandleValue;

            if (Info->Handles[Index].UniqueProcessId != GetCurrentProcessId() || !IsWindowStationHandle(Handle) ||
                !IsNamedWinSta0(Handle))
            {
                continue;
            }
            Count++;
            *Candidate = Handle;
        }
    }
    if (Info)
        HeapFree(GetProcessHeap(), 0, Info);
    return Count;
}

typedef struct _STATION_TEST_CHILD
{
    HANDLE Process;
    DWORD ProcessId;
    DWORD Token;
    WCHAR Role;
    HANDLE Candidate;
} STATION_TEST_CHILD;

static DWORD
StartTestChild(PCWSTR Self, PCWSTR Image, WCHAR Role, HANDLE Candidate, DWORD Flags, STATION_TEST_CHILD *Child)
{
    static LONG Spawns;
    PROCESS_INFORMATION Info = { 0 };
    STARTUPINFOW Startup = { sizeof(Startup) };
    WCHAR Command[MAX_PATH + 96], Path[MAX_PATH], Report[MAX_PATH], *Name;

    ZeroMemory(Child, sizeof(*Child));
    Child->Token = (GetTickCount() << 8) ^ (GetCurrentProcessId() << 16) ^ (DWORD)InterlockedIncrement(&Spawns);
    Child->Role = Role;
    Child->Candidate = Candidate;
    lstrcpynW(Path, Self, ARRAYSIZE(Path));
    Name = wcsrchr(Path, L'\\');
    if (!Name || (SIZE_T)(ARRAYSIZE(Path) - (Name + 1 - Path)) <= wcslen(Image))
        return INHERIT_SPAWN_FAILED;
    lstrcpyW(Name + 1, Image);
    if (!StationReportPath(Report, Nonce, Role))
        return INHERIT_NO_REPORT;
    if (!DeleteFileW(Report) && GetLastError() != ERROR_FILE_NOT_FOUND)
        return INHERIT_NO_REPORT;
    _snwprintf(Command, ARRAYSIZE(Command), L"\"%ls\" %ls %Ix %lx %lc", Path, Nonce, (ULONG_PTR)Candidate,
               Child->Token, Role);
    Command[ARRAYSIZE(Command) - 1] = 0;
    if (!CreateProcessW(Path, Command, NULL, NULL, Candidate != NULL, Flags, NULL, NULL, &Startup, &Info))
        return INHERIT_SPAWN_FAILED;
    CloseHandle(Info.hThread);
    Child->Process = Info.hProcess;
    Child->ProcessId = Info.dwProcessId;
    return ERROR_SUCCESS;
}

static DWORD
FinishTestChild(STATION_TEST_CHILD *Child, STATION_REPORT *Report, PDWORD ExitCode, DWORD Timeout)
{
    DWORD Wait;

    *ExitCode = MAXDWORD;
    ZeroMemory(Report, sizeof(*Report));
    if (!Child->Process)
        return INHERIT_SPAWN_FAILED;
    Wait = WaitForSingleObject(Child->Process, Timeout);
    if (Wait == WAIT_OBJECT_0)
        GetExitCodeProcess(Child->Process, ExitCode);
    else
        TerminateProcess(Child->Process, 1);
    CloseHandle(Child->Process);
    Child->Process = NULL;
    if (Wait != WAIT_OBJECT_0)
        return INHERIT_WAIT_FAILED;
    if (*ExitCode != 0)
        return INHERIT_EXIT_FAILED;
    if (!ReadRoleReport(Child->Role, Report) || Report->Stage != 1)
        return INHERIT_NO_REPORT;
    if (Report->ProcessId != Child->ProcessId || Report->Value[SV_INHERIT_TOKEN] != Child->Token ||
        Report->Value[SV_INHERIT_HANDLE] != (DWORD)(ULONG_PTR)Child->Candidate)
    {
        return INHERIT_WRONG_REPORT;
    }
    return ERROR_SUCCESS;
}

static DWORD
SpawnTestChild(PCWSTR Self, PCWSTR Image, WCHAR Role, HANDLE Candidate, DWORD Flags, STATION_REPORT *Report,
               PDWORD ExitCode)
{
    STATION_TEST_CHILD Child;
    DWORD Result;

    *ExitCode = MAXDWORD;
    Result = StartTestChild(Self, Image, Role, Candidate, Flags, &Child);
    if (Result != ERROR_SUCCESS)
        return Result;
    return FinishTestChild(&Child, Report, ExitCode, 30000);
}

static DWORD
GuiChildResult(DWORD Result, const STATION_REPORT *Report)
{
    if (Result != ERROR_SUCCESS)
        return Result;
    return (Report->Value[SV_CHILD_STATION] && Report->Value[SV_CHILD_DESKTOP] && Report->Value[SV_CHILD_WINDOW]) ?
           CHILD_READY : CHILD_NOT_READY;
}

static DWORD
SpawnInheritor(PCWSTR Self, HANDLE Candidate)
{
    STATION_REPORT Child;
    DWORD Result, ExitCode;

    Result = SpawnTestChild(Self, L"session_inheritor.exe", L'I', Candidate, DETACHED_PROCESS, &Child, &ExitCode);
    if (Result != ERROR_SUCCESS)
        return Result;
    return Child.Value[SV_INHERIT_PRESENT] ? INHERIT_PRESENT : INHERIT_ABSENT;
}

static DWORD
SpawnGuiChild(PCWSTR Self, PDWORD ExitCode)
{
    STATION_REPORT Child;
    DWORD Result;

    Result = SpawnTestChild(Self, L"session_guichild.exe", L'B', NULL, DETACHED_PROCESS, &Child, ExitCode);
    return GuiChildResult(Result, &Child);
}

static DWORD
SpawnConsoleChild(PCWSTR Self, PDWORD ExitCode)
{
    STATION_REPORT Child;
    DWORD Result;

    Result = SpawnTestChild(Self, L"session_inheritor.exe", L'I', NULL, CREATE_NEW_CONSOLE, &Child, ExitCode);
    return Result == ERROR_SUCCESS ? CHILD_READY : Result;
}

typedef struct _STATION_INHERIT_CONTEXT
{
    STATION_REPORT *Report;
    PCWSTR Self;
    STATION_TEST_CHILD Gui;
    STATION_TEST_CHILD Console;
    DWORD GuiStart;
    DWORD ConsoleStart;
} STATION_INHERIT_CONTEXT;

static DWORD WINAPI
InheritWhenAsked(PVOID Parameter)
{
    STATION_INHERIT_CONTEXT *Context = Parameter;
    HANDLE Candidate;

    GetProcessWindowStation();
    SignalStep(L"SiblingReady");
    WaitStep(L"Dup");
    Context->Report->Value[SV_DUP_CANDIDATES] = FindWinSta0Handles(&Candidate);
    if (Context->Report->Value[SV_DUP_CANDIDATES] != 1)
        Context->Report->Value[SV_INHERIT_DURING] = INHERIT_NO_CANDIDATE;
    else if (!SetHandleInformation(Candidate, HANDLE_FLAG_INHERIT, HANDLE_FLAG_INHERIT))
        Context->Report->Value[SV_INHERIT_DURING] = INHERIT_FLAG_FAILED;
    else
    {
        Context->Report->Value[SV_INHERIT_DURING] = SpawnInheritor(Context->Self, Candidate);
        if (!SetHandleInformation(Candidate, HANDLE_FLAG_INHERIT, 0))
            Context->Report->Value[SV_INHERIT_DURING] = INHERIT_FLAG_FAILED;
    }
    WaitStep(L"Guard");
    {
        STATION_REPORT Guard;
        DWORD ExitCode;

        Context->Report->Value[SV_GUARD_DURING] =
            GuiChildResult(SpawnTestChild(Context->Self, L"session_guichild.exe", L'P', NULL, DETACHED_PROCESS,
                                          &Guard, &ExitCode), &Guard);
        Context->Report->Value[SV_GUARD_DURING_EXIT] = ExitCode;
    }
    SignalStep(L"GuardDone");
    WaitStep(L"Held");
    Context->GuiStart = StartTestChild(Context->Self, L"session_guichild.exe", L'B', NULL, DETACHED_PROCESS,
                                       &Context->Gui);
    SignalStep(L"GuiStarted");
    WaitStep(L"Console");
    Context->ConsoleStart = StartTestChild(Context->Self, L"session_inheritor.exe", L'I', NULL, CREATE_NEW_CONSOLE,
                                           &Context->Console);
    SignalStep(L"SiblingDone");
    return 0;
}

static VOID
RunInheritWhilePending(PCWSTR Self)
{
    STATION_REPORT Report = { 0 };
    STATION_INHERIT_CONTEXT Context = { &Report, Self };
    DWORD Released;

    Context.GuiStart = Context.ConsoleStart = INHERIT_SPAWN_FAILED;
    HWINSTA Station;
    HANDLE Thread;

    Report.ProcessId = GetCurrentProcessId();
    Report.Registered = RegisterLogonProcess(Report.ProcessId, TRUE);
    Thread = CreateThread(NULL, 0, InheritWhenAsked, &Context, 0, NULL);
    if (Thread)
        WaitStep(L"SiblingReady");
    WriteReport(L'N', &Report);

    WaitStep(L"Go");
    SetLastError(0);
    Station = CreateWindowStationW(L"WinSta0", 0, WINSTA_ALL_ACCESS, NULL);
    Report.Value[SV_FIRST_CREATED] = Station != NULL;
    Report.Value[SV_FIRST_ERROR] = GetLastError();
    Report.Value[SV_FIRST_VISIBLE] = StationVisible(Station);
    Released = GetTickCount();
    if (Thread)
    {
        WaitForSingleObject(Thread, 60000);
        CloseHandle(Thread);
    }
    {
        STATION_REPORT Child;

        Report.Value[SV_GUI_DURING] = Context.GuiStart != ERROR_SUCCESS ? Context.GuiStart :
            GuiChildResult(FinishTestChild(&Context.Gui, &Child, &Report.Value[SV_GUI_DURING_EXIT], 10000), &Child);
        Report.Value[SV_GUI_DURING_MS] = GetTickCount() - Released;
        Report.Value[SV_CONSOLE_DURING] = Context.ConsoleStart != ERROR_SUCCESS ? Context.ConsoleStart :
            FinishTestChild(&Context.Console, &Child, &Report.Value[SV_CONSOLE_DURING_EXIT], 10000);
        if (Report.Value[SV_CONSOLE_DURING] == ERROR_SUCCESS)
            Report.Value[SV_CONSOLE_DURING] = CHILD_READY;
    }
    if (!Station)
        Report.Value[SV_INHERIT_AFTER] = INHERIT_NO_CANDIDATE;
    else if (!SetHandleInformation(Station, HANDLE_FLAG_INHERIT, HANDLE_FLAG_INHERIT))
        Report.Value[SV_INHERIT_AFTER] = INHERIT_FLAG_FAILED;
    else
        Report.Value[SV_INHERIT_AFTER] = SpawnInheritor(Self, Station);
    {
        DWORD ExitCode;

        Report.Value[SV_GUI_AFTER] = SpawnGuiChild(Self, &ExitCode);
        Report.Value[SV_CONSOLE_AFTER] = SpawnConsoleChild(Self, &ExitCode);
    }
    Report.Stage = 1;
    WriteReport(L'N', &Report);
    Sleep(INFINITE);
}

static VOID
RunEntryOrdering(PCWSTR Self)
{
    STATION_REPORT Report = { 0 }, Child;
    STATION_TEST_CHILD Gui;
    HWINSTA Station;
    DWORD Start, Released;

    Report.ProcessId = GetCurrentProcessId();
    Report.Registered = RegisterLogonProcess(Report.ProcessId, TRUE);
    WriteReport(L'M', &Report);

    WaitStep(L"Spawn");
    Start = StartTestChild(Self, L"session_guichild.exe", L'B', NULL, DETACHED_PROCESS, &Gui);
    SignalStep(L"GuiStarted");
    WaitStep(L"Unrelated");
    Station = CreateWindowStationW(L"LntUnrelatedStation", 0, WINSTA_ALL_ACCESS, NULL);
    Report.Value[SV_UNRELATED_CREATED] = Station != NULL;
    if (Station)
        CloseWindowStation(Station);
    Report.Value[SV_UNRELATED_GUI] = Start != ERROR_SUCCESS ? Start :
        GuiChildResult(FinishTestChild(&Gui, &Child, &Report.Value[SV_UNRELATED_EXIT], 10000), &Child);
    SignalStep(L"SiblingDone");

    WaitStep(L"Held");
    Start = StartTestChild(Self, L"session_guichild.exe", L'B', NULL, DETACHED_PROCESS, &Gui);
    SignalStep(L"GuiStarted");
    WaitStep(L"Go");
    SetLastError(0);
    Station = CreateWindowStationW(L"WinSta0", 0, WINSTA_ALL_ACCESS, NULL);
    Report.Value[SV_FIRST_CREATED] = Station != NULL;
    Report.Value[SV_FIRST_ERROR] = GetLastError();
    Report.Value[SV_FIRST_VISIBLE] = StationVisible(Station);
    Released = GetTickCount();
    Report.Value[SV_GUI_DURING] = Start != ERROR_SUCCESS ? Start :
        GuiChildResult(FinishTestChild(&Gui, &Child, &Report.Value[SV_GUI_DURING_EXIT], 10000), &Child);
    Report.Value[SV_GUI_DURING_MS] = GetTickCount() - Released;
    Report.Stage = 1;
    WriteReport(L'M', &Report);
    Sleep(INFINITE);
}
typedef struct _STATION_EXPIRY_CONTEXT
{
    STATION_REPORT *Report;
    PCWSTR Self;
} STATION_EXPIRY_CONTEXT;

static DWORD WINAPI
ExpireWhenAsked(PVOID Parameter)
{
    STATION_EXPIRY_CONTEXT *Context = Parameter;
    STATION_TEST_CHILD Gui;
    STATION_REPORT Child;
    DWORD Start;

    GetProcessWindowStation();
    SignalStep(L"SiblingReady");
    WaitStep(L"Held");
    Start = StartTestChild(Context->Self, L"session_guichild.exe", L'B', NULL, DETACHED_PROCESS, &Gui);
    SignalStep(L"GuiStarted");
    WaitStep(L"Console");
    Context->Report->Value[SV_GUI_DURING] = Start != ERROR_SUCCESS ? Start :
        GuiChildResult(FinishTestChild(&Gui, &Child, &Context->Report->Value[SV_GUI_DURING_EXIT], 3000), &Child);
    SignalStep(L"SiblingDone");
    return 0;
}

static VOID
RunReadinessExpiry(PCWSTR Self)
{
    STATION_REPORT Report = { 0 };
    STATION_EXPIRY_CONTEXT Context = { &Report, Self };
    HWINSTA Station;
    HANDLE Thread;
    DWORD ExitCode;

    Report.ProcessId = GetCurrentProcessId();
    Report.Registered = RegisterLogonProcess(Report.ProcessId, TRUE);
    Thread = CreateThread(NULL, 0, ExpireWhenAsked, &Context, 0, NULL);
    if (Thread)
        WaitStep(L"SiblingReady");
    WriteReport(L'T', &Report);

    WaitStep(L"Go");
    SetLastError(0);
    Station = CreateWindowStationW(L"WinSta0", 0, WINSTA_ALL_ACCESS, NULL);
    Report.Value[SV_FIRST_CREATED] = Station != NULL;
    Report.Value[SV_FIRST_ERROR] = GetLastError();
    Report.Value[SV_FIRST_VISIBLE] = StationVisible(Station);
    if (Thread)
    {
        WaitForSingleObject(Thread, 60000);
        CloseHandle(Thread);
    }
    Report.Value[SV_GUI_AFTER] = SpawnGuiChild(Self, &ExitCode);
    Report.Stage = 1;
    WriteReport(L'T', &Report);
    Sleep(INFINITE);
}

int WINAPI wWinMain(HINSTANCE Instance, HINSTANCE Previous, LPWSTR CommandLine, int Show)
{
    WCHAR Self[MAX_PATH];

    if (!CommandLine || wcslen(CommandLine) != STATION_NONCE_LENGTH + 2 || CommandLine[STATION_NONCE_LENGTH] != L' ' ||
        !StationNonceValid(CommandLine) || !GetModuleFileNameW(NULL, Self, ARRAYSIZE(Self)))
    {
        return 1;
    }
    lstrcpynW(Nonce, CommandLine, ARRAYSIZE(Nonce));

    switch (CommandLine[STATION_NONCE_LENGTH + 1])
    {
        case L'R':
            RunLogonThenExit(Self);
            break;
        case L'S':
            RunSibling();
            break;
        case L'C':
            RunLogonCloseThenStay();
            break;
        case L'L':
            RunLean();
            break;
        case L'D':
            RunDeregister();
            break;
        case L'O':
            RunOccupiedOwner(Self);
            break;
        case L'U':
            RunOccupiedSibling();
            break;
        case L'E':
            RunEmptySlotOwner(Self);
            break;
        case L'X':
            RunUntrustedSibling();
            break;
        case L'A':
            RunActiveOwner(Self);
            break;
        case L'V':
            RunActiveSibling(Self);
            break;
        case L'F':
            RunFresh();
            return 0;
        case L'Y':
            RunRetry();
            break;
        case L'K':
        case L'J':
            RunTwoPhaseCreator(CommandLine[STATION_NONCE_LENGTH + 1], Self);
            break;
        case L'Q':
            RunOpener();
            break;
        case L'H':
            RunInFlightDetach();
            break;
        case L'G':
            RunDuplicateWhilePending(Self);
            break;
        case L'T':
            RunReadinessExpiry(Self);
            break;
        case L'M':
            RunEntryOrdering(Self);
            break;
        case L'N':
            RunInheritWhilePending(Self);
            break;
        case L'Z':
        case L'W':
            RunRace(CommandLine[STATION_NONCE_LENGTH + 1], Self);
            break;
    }
    return 1;
}
