/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Test that only the registered logon process owns a session's interactive window station
 * COPYRIGHT:   Copyright 2026 Emrul Islam <emrul@emrul.com>
 */

#include <apitest.h>
#define WIN32_NO_STATUS
#include <windef.h>
#include <winbase.h>
#include <winreg.h>
#include <winuser.h>
#include <cfgmgr32.h>
#include <swdevice.h>
#include <ntsecapi.h>
#include <stdio.h>
#include <ndk/ntndk.h>
#include <sm/smmsg.h>
#include "station_report.h"

static const PCWSTR Steps[] = { L"SiblingReady", L"Open", L"Exit", L"Close", L"Dereg", L"SiblingDone", L"After",
                                 L"Retry", L"Go", L"Seam", L"Dup", L"GuiStarted", L"Guard", L"GuardDone",
                                 L"Console", L"Held", L"Spawn", L"Unrelated", L"Again" };

typedef struct _STATION_SESSION
{
    ULONG Id;
    DWORD ChildPid;
    WCHAR Nonce[STATION_NONCE_LENGTH + 1];
    HANDLE Events[ARRAYSIZE(Steps)];
} STATION_SESSION;

static BOOL CreatePause(PCWSTR Prefix, ULONG SessionId, PHANDLE Arrived, PHANDLE Release);
static VOID ClosePause(HANDLE Arrived, HANDLE Release);

static ULONG
VideoDeviceCount(VOID)
{
    HKEY Key;
    DWORD Values = 0;

    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, L"HARDWARE\\DEVICEMAP\\VIDEO", 0, KEY_QUERY_VALUE, &Key) != ERROR_SUCCESS)
        return 0;
    RegQueryInfoKeyW(Key, NULL, NULL, NULL, NULL, NULL, NULL, &Values, NULL, NULL, NULL, NULL);
    RegCloseKey(Key);
    return Values;
}

static VOID WINAPI
AdapterCreated(HSWDEVICE Device, HRESULT Result, PVOID Context, PCWSTR Instance)
{
    HANDLE Ready = Context;

    if (SUCCEEDED(Result))
        SetEvent(Ready);
    CloseHandle(Ready);
}

static HSWDEVICE
CreateRemoteAdapter(VOID)
{
    static const WCHAR HardwareIds[] = L"RdpVdd_RemoteDisplay\0";
    SW_DEVICE_CREATE_INFO Info = { sizeof(Info) };
    HSWDEVICE Adapter = NULL;
    HANDLE Ready, CallbackReady;
    ULONG VideoBefore = VideoDeviceCount(), Wait;
    HRESULT Result;

    Ready = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (!Ready)
        return NULL;
    if (!DuplicateHandle(GetCurrentProcess(), Ready, GetCurrentProcess(), &CallbackReady, 0, FALSE,
                         DUPLICATE_SAME_ACCESS))
    {
        CloseHandle(Ready);
        return NULL;
    }
    Info.pszInstanceId = L"RdpVdd_RemoteDisplay&NewSession";
    Info.pszzHardwareIds = HardwareIds;
    Info.pszzCompatibleIds = HardwareIds;
    Info.CapabilityFlags = SWDeviceCapabilitiesRemovable | SWDeviceCapabilitiesSilentInstall |
                           SWDeviceCapabilitiesDriverRequired;
    Info.pszDeviceDescription = L"LiberNT Remote Display Adapter";
    Result = SwDeviceCreate(L"RemoteDisplayEnum", L"HTREE\\ROOT\\0", &Info, 0, NULL, AdapterCreated, CallbackReady,
                            &Adapter);
    if (FAILED(Result))
    {
        CloseHandle(CallbackReady);
        CloseHandle(Ready);
        return NULL;
    }
    if (WaitForSingleObject(Ready, 15000) == WAIT_OBJECT_0)
    {
        for (Wait = 0; Wait < 150 && VideoDeviceCount() <= VideoBefore; Wait++)
            Sleep(100);
        if (VideoDeviceCount() > VideoBefore)
        {
            CloseHandle(Ready);
            return Adapter;
        }
    }
    CloseHandle(Ready);
    SwDeviceClose(Adapter);
    return NULL;
}

static ULONG
ProcessesInSession(ULONG SessionId)
{
    PSYSTEM_PROCESS_INFORMATION Processes, Process;
    ULONG Size = 0x100000, Count = 0;
    NTSTATUS Status;

    for (;;)
    {
        Processes = HeapAlloc(GetProcessHeap(), 0, Size);
        if (!Processes)
            return MAXULONG;
        Status = NtQuerySystemInformation(SystemProcessInformation, Processes, Size, NULL);
        if (Status != STATUS_INFO_LENGTH_MISMATCH)
            break;
        HeapFree(GetProcessHeap(), 0, Processes);
        Size *= 2;
    }
    if (!NT_SUCCESS(Status))
    {
        HeapFree(GetProcessHeap(), 0, Processes);
        return MAXULONG;
    }
    for (Process = Processes;; Process = (PSYSTEM_PROCESS_INFORMATION)((PUCHAR)Process + Process->NextEntryOffset))
    {
        if (Process->UniqueProcessId && Process->SessionId == SessionId)
            Count++;
        if (!Process->NextEntryOffset)
            break;
    }
    HeapFree(GetProcessHeap(), 0, Processes);
    return Count;
}

static LONG
AtomTableBlocks(VOID)
{
    PSYSTEM_POOLTAG_INFORMATION Info;
    ULONG Length = 1 << 20, Index;
    LONG Blocks = -1;

    Info = HeapAlloc(GetProcessHeap(), 0, Length);
    if (Info && NT_SUCCESS(NtQuerySystemInformation(SystemPoolTagInformation, Info, Length, NULL)))
    {
        Blocks = 0;
        for (Index = 0; Index < Info->Count; Index++)
        {
            if (!memcmp(Info->TagInfo[Index].Tag, "AtoT", 4))
            {
                Blocks = (LONG)(Info->TagInfo[Index].PagedAllocs - Info->TagInfo[Index].PagedFrees +
                                Info->TagInfo[Index].NonPagedAllocs - Info->TagInfo[Index].NonPagedFrees);
            }
        }
    }
    if (Info)
        HeapFree(GetProcessHeap(), 0, Info);
    return Blocks;
}

static VOID
CheckStationsDeleted(LONG Before, ULONG SessionId)
{
    ULONG Wait;

    for (Wait = 0; Wait < 50 && AtomTableBlocks() != Before; Wait++)
        Sleep(100);
    ok(Before >= 0 && AtomTableBlocks() == Before,
       "session %lu left atom tables behind: %ld blocks before, %ld after\n", SessionId, Before, AtomTableBlocks());
}

static BOOL
ProcessListed(DWORD ProcessId)
{
    PSYSTEM_PROCESS_INFORMATION Processes, Process;
    ULONG Size = 0x100000;
    BOOL Listed = FALSE;
    NTSTATUS Status;

    for (;;)
    {
        Processes = HeapAlloc(GetProcessHeap(), 0, Size);
        if (!Processes)
            return TRUE;
        Status = NtQuerySystemInformation(SystemProcessInformation, Processes, Size, NULL);
        if (Status != STATUS_INFO_LENGTH_MISMATCH)
            break;
        HeapFree(GetProcessHeap(), 0, Processes);
        Size *= 2;
    }
    if (!NT_SUCCESS(Status))
    {
        HeapFree(GetProcessHeap(), 0, Processes);
        return TRUE;
    }
    for (Process = Processes;; Process = (PSYSTEM_PROCESS_INFORMATION)((PUCHAR)Process + Process->NextEntryOffset))
    {
        if (HandleToUlong(Process->UniqueProcessId) == ProcessId)
            Listed = TRUE;
        if (!Process->NextEntryOffset)
            break;
    }
    HeapFree(GetProcessHeap(), 0, Processes);
    return Listed;
}

static BOOL
ReadReport(const STATION_SESSION *Session, WCHAR Role, STATION_REPORT *Report)
{
    WCHAR Path[MAX_PATH];
    HANDLE File;
    DWORD Read;
    BOOL Success;

    if (!StationReportPath(Path, Session->Nonce, Role))
        return FALSE;
    File = CreateFileW(Path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    if (File == INVALID_HANDLE_VALUE)
        return FALSE;
    Success = ReadFile(File, Report, sizeof(*Report), &Read, NULL) && Read == sizeof(*Report);
    CloseHandle(File);
    return Success;
}

static BOOL
WaitReport(const STATION_SESSION *Session, WCHAR Role, DWORD Stage, STATION_REPORT *Report)
{
    ULONG Wait;

    for (Wait = 0; Wait < 300; Wait++)
    {
        if (ReadReport(Session, Role, Report) && Report->Stage >= Stage)
            return TRUE;
        Sleep(100);
    }
    return FALSE;
}

static VOID
DeleteReports(const STATION_SESSION *Session)
{
    static const WCHAR Roles[] = { L'R', L'S', L'C', L'L', L'D', L'O', L'U', L'E', L'X', L'A', L'V', L'F', L'Y', L'Z', L'W', L'K', L'J', L'Q', L'H', L'G', L'N', L'I' };
    WCHAR Path[MAX_PATH];
    ULONG Index;

    for (Index = 0; Index < ARRAYSIZE(Roles); Index++)
    {
        if (StationReportPath(Path, Session->Nonce, Roles[Index]))
            DeleteFileW(Path);
    }
}

static VOID
SignalStep(const STATION_SESSION *Session, PCWSTR Step)
{
    ULONG Index;

    for (Index = 0; Index < ARRAYSIZE(Steps); Index++)
    {
        if (!lstrcmpW(Steps[Index], Step))
            SetEvent(Session->Events[Index]);
    }
}

static NTSTATUS
OpenSwitchEvent(ULONG SessionId, PHANDLE Event)
{
    WCHAR Buffer[96];
    UNICODE_STRING Name;
    OBJECT_ATTRIBUTES Attributes;

    _snwprintf(Buffer, ARRAYSIZE(Buffer), L"\\Sessions\\%lu\\BaseNamedObjects\\WinSta0_DesktopSwitch", SessionId);
    Buffer[ARRAYSIZE(Buffer) - 1] = 0;
    RtlInitUnicodeString(&Name, Buffer);
    InitializeObjectAttributes(&Attributes, &Name, OBJ_CASE_INSENSITIVE, NULL, NULL);
    *Event = NULL;
    return NtOpenEvent(Event, SYNCHRONIZE, &Attributes);
}

static BOOL
StartStationSession(HANDLE Port, ULONG OwnSession, WCHAR Mode, STATION_SESSION *Session)
{
    WCHAR Path[MAX_PATH], *Name, EventName[96];
    WCHAR CommandLine[ARRAYSIZE(((PSM_START_CSR_MSG)0)->Buffer) + 1];
    UNICODE_STRING Command;
    HANDLE Csrss = NULL, Initial = NULL;
    ULONG Random[4], Index, Id = MAXULONG;
    DWORD Length;
    int CommandLength;
    NTSTATUS Status;

    Length = GetModuleFileNameW(NULL, Path, ARRAYSIZE(Path));
    if (!Length || Length >= ARRAYSIZE(Path) || !(Name = wcsrchr(Path, L'\\')) ||
        ARRAYSIZE(Path) - (Name + 1 - Path) < ARRAYSIZE(L"session_station.exe"))
    {
        return FALSE;
    }
    lstrcpyW(Name + 1, L"session_station.exe");
    if (GetFileAttributesW(Path) == INVALID_FILE_ATTRIBUTES || !RtlGenRandom(Random, sizeof(Random)))
        return FALSE;
    _snwprintf(Session->Nonce, ARRAYSIZE(Session->Nonce), L"%08lx%08lx%08lx%08lx", Random[0], Random[1], Random[2],
               Random[3]);
    for (Index = 0; Index < ARRAYSIZE(Steps); Index++)
    {
        StationEventName(EventName, Session->Nonce, Steps[Index]);
        Session->Events[Index] = CreateEventW(NULL, TRUE, FALSE, EventName);
        ok(Session->Events[Index] != NULL, "creating %ls failed: %lu\n", EventName, GetLastError());
        if (!Session->Events[Index])
            return FALSE;
    }

    CommandLength = _snwprintf(CommandLine, ARRAYSIZE(CommandLine), L"%ls %ls %lc", Path, Session->Nonce, Mode);
    if (CommandLength < 0 || (UINT)CommandLength >= ARRAYSIZE(CommandLine))
        return FALSE;
    RtlInitUnicodeString(&Command, CommandLine);
    Status = SmStartCsr(Port, &Id, &Command, &Csrss, &Initial);
    ok(Status == STATUS_SUCCESS, "SmStartCsr returned 0x%lx\n", Status);
    if (Status != STATUS_SUCCESS)
        return FALSE;
    ok(Id != 0 && Id != OwnSession && Id != MAXULONG, "the new session is %lu\n", Id);
    if (Id == 0 || Id == OwnSession || Id == MAXULONG)
        return FALSE;
    Session->Id = Id;
    Session->ChildPid = HandleToUlong(Initial);
    return Session->ChildPid != 0;
}

static VOID
StopStationSession(HANDLE Port, STATION_SESSION *Session)
{
    ULONG Index, Wait;
    NTSTATUS Status;

    if (Session->Id != MAXULONG)
    {
        Status = SmStopCsr(Port, Session->Id);
        ok(Status == STATUS_SUCCESS, "SmStopCsr(%lu) returned 0x%lx\n", Session->Id, Status);
        for (Wait = 0; Wait < 100 && ProcessesInSession(Session->Id) != 0; Wait++)
            Sleep(100);
        ok(ProcessesInSession(Session->Id) == 0, "%lu processes outlived session %lu\n",
           ProcessesInSession(Session->Id), Session->Id);
        Session->Id = MAXULONG;
    }
    for (Index = 0; Index < ARRAYSIZE(Steps); Index++)
    {
        if (Session->Events[Index])
            CloseHandle(Session->Events[Index]);
        Session->Events[Index] = NULL;
    }
    DeleteReports(Session);
}

static VOID
LogonExitsWhileSiblingLives(HANDLE Port, ULONG OwnSession)
{
    STATION_SESSION Session = { MAXULONG };
    STATION_REPORT Root, Sibling;
    HANDLE Event = NULL;
    ULONG Wait;
    NTSTATUS Status;
    LONG AtomTables = AtomTableBlocks();
    ULONG SessionId;

    if (!StartStationSession(Port, OwnSession, L'R', &Session))
    {
        skip("could not start a session running session_station.exe\n");
        StopStationSession(Port, &Session);
        return;
    }

    ok(WaitReport(&Session, L'R', 1, &Root), "the logon process of session %lu wrote no report\n", Session.Id);
    ok(Root.Registered, "the logon process could not register\n");
    ok(!Root.ProcessStation, "the logon process was given a window station before creating one\n");
    ok(Root.SiblingPid != 0, "the logon process could not start its sibling\n");
    ok(Root.Created && Root.Visible, "the registered logon process created WinSta0 created %d visible %d\n",
       Root.Created, Root.Visible);
    ok(Root.SwitchEvent, "the interactive window station has no desktop switch event\n");
    ok(Root.DesktopCreated, "the logon process could not create its default desktop\n");

    Status = OpenSwitchEvent(Session.Id, &Event);
    ok(NT_SUCCESS(Status), "opening the switch event of session %lu returned 0x%lx\n", Session.Id, Status);
    if (Event)
        ok(WaitForSingleObject(Event, 0) == WAIT_TIMEOUT, "the switch event was signalled before the logon exited\n");

    SignalStep(&Session, L"Open");
    ok(WaitReport(&Session, L'S', 1, &Sibling), "the sibling wrote no report\n");
    ok(!Sibling.ProcessStation, "the sibling was given a window station\n");
    ok(Sibling.Opened && Sibling.OpenedVisible, "the sibling opened WinSta0 opened %d visible %d\n",
       Sibling.Opened, Sibling.OpenedVisible);

    SignalStep(&Session, L"Exit");
    for (Wait = 0; Wait < 300 && ProcessListed(Session.ChildPid); Wait++)
        Sleep(100);
    ok(!ProcessListed(Session.ChildPid), "the logon process did not exit\n");
    if (Event)
    {
        ok(WaitForSingleObject(Event, 5000) == WAIT_OBJECT_0,
           "the switch event was not signalled when the logon process exited\n");
        NtClose(Event);
        Event = NULL;
    }
    Status = OpenSwitchEvent(Session.Id, &Event);
    ok(Status == STATUS_OBJECT_NAME_NOT_FOUND,
       "the switch event outlived the logon process while WinSta0 lived on: 0x%lx\n", Status);
    if (Event)
        NtClose(Event);

    SignalStep(&Session, L"Close");
    ok(WaitReport(&Session, L'S', 2, &Sibling), "the sibling wrote no second report\n");
    ok(Sibling.Closed, "the sibling could not close WinSta0\n");
    ok(Sibling.ReopenError == ERROR_SUCCESS, "reopening WinSta0 failed: %lu\n", Sibling.ReopenError);
    ok(!Sibling.ReopenVisible, "WinSta0 stayed interactive after its logon process exited\n");
    ok(Sibling.OtherCreated, "the sibling could not create a window station\n");
    ok(!Sibling.OtherVisible, "a window station created by a process that is not the logon process is interactive\n");
    ok(!Sibling.SwitchEventAfterOther, "a desktop switch event came back without the logon process\n");

    SessionId = Session.Id;
    StopStationSession(Port, &Session);
    CheckStationsDeleted(AtomTables, SessionId);
}

static VOID
LogonClosesThenSessionEnds(HANDLE Port, ULONG OwnSession)
{
    STATION_SESSION Session = { MAXULONG };
    STATION_REPORT Report;
    HANDLE Event = NULL, Arrived = NULL, Release = NULL;
    NTSTATUS Status;
    LONG AtomTables = AtomTableBlocks();
    ULONG SessionId;

    if (!StartStationSession(Port, OwnSession, L'C', &Session))
    {
        skip("could not start a session running session_station.exe\n");
        StopStationSession(Port, &Session);
        return;
    }

    ok(CreatePause(L"LiberNTStationPauseRit", Session.Id, &Arrived, &Release),
       "creating the raw input pause events failed: %lu\n", GetLastError());
    SignalStep(&Session, L"Go");
    ok(WaitReport(&Session, L'C', 1, &Report), "the logon process of session %lu wrote no report\n", Session.Id);
    ok(Arrived && WaitForSingleObject(Arrived, 0) == WAIT_OBJECT_0,
       "the raw input thread had not reached its pause, so it may have held WinSta0 for the logon process\n");
    ClosePause(Arrived, Release);
    ok(Report.Registered, "the logon process could not register\n");
    ok(Report.Created && Report.Visible && Report.SwitchEvent,
       "the first WinSta0 created %d visible %d switch event %d\n", Report.Created, Report.Visible, Report.SwitchEvent);
    ok(Report.Closed, "the logon process could not close its WinSta0\n");
    ok(Report.SwitchEventAfterClose, "closing a handle of the logon process detached the interactive window station\n");
    ok(Report.Recreated && Report.RecreatedVisible && Report.SwitchEventAfterRecreate,
       "reopening WinSta0 created %d visible %d switch event %d\n", Report.Recreated, Report.RecreatedVisible,
       Report.SwitchEventAfterRecreate);

    ok(Report.DesktopCreated, "the logon process could not create its default desktop\n");
    Status = OpenSwitchEvent(Session.Id, &Event);
    ok(NT_SUCCESS(Status), "opening the switch event of session %lu returned 0x%lx\n", Session.Id, Status);
    if (Event)
        NtClose(Event);

    SessionId = Session.Id;
    StopStationSession(Port, &Session);
    CheckStationsDeleted(AtomTables, SessionId);
}

static HANDLE
CreateHook(PCWSTR Prefix, ULONG SessionId)
{
    WCHAR Name[96];

    _snwprintf(Name, ARRAYSIZE(Name), L"Global\\%ls-%lu", Prefix, SessionId);
    Name[ARRAYSIZE(Name) - 1] = 0;
    return CreateEventW(NULL, TRUE, FALSE, Name);
}

static HANDLE
CreateFreshProbe(PCWSTR Prefix, ULONG SessionId)
{
    HANDLE Probe = CreateHook(Prefix, SessionId);

    ok(Probe != NULL && GetLastError() != ERROR_ALREADY_EXISTS, "the %ls probe of session %lu is not new: %lu\n",
       Prefix, SessionId, GetLastError());
    if (Probe)
        ok(WaitForSingleObject(Probe, 0) == WAIT_TIMEOUT, "the %ls probe of session %lu starts signalled\n", Prefix,
           SessionId);
    return Probe;
}

static VOID
LeanLogonStop(HANDLE Port, ULONG OwnSession, PCWSTR HookPrefix)
{
    STATION_SESSION Session = { MAXULONG };
    STATION_REPORT Report;
    HANDLE Event = NULL, Hook = NULL, Fallback, Present;
    LONG AtomTables = AtomTableBlocks();
    BOOL ExpectFallback = HookPrefix && !lstrcmpW(HookPrefix, L"LiberNTStationKeepRoot");
    DWORD Wait;
    ULONG SessionId;
    NTSTATUS Status;

    if (!StartStationSession(Port, OwnSession, L'L', &Session))
    {
        skip("could not start a session running session_station.exe\n");
        StopStationSession(Port, &Session);
        return;
    }
    Present = CreateFreshProbe(L"LiberNTStationHooksPresent", Session.Id);
    Fallback = CreateFreshProbe(L"LiberNTStationFallback", Session.Id);
    SignalStep(&Session, L"Go");
    ok(WaitReport(&Session, L'L', 1, &Report), "the logon process of session %lu wrote no report\n", Session.Id);
    ok(Report.Registered && Report.Created && Report.Visible && Report.SwitchEvent,
       "the lean logon registered %d created %d visible %d switch event %d\n", Report.Registered, Report.Created,
       Report.Visible, Report.SwitchEvent);
    ok(Report.Closed, "the lean logon could not close its WinSta0\n");
    ok(Report.Value[SV_PROCESS_SESSION] == Session.Id && Report.Value[SV_TOKEN_SESSION] == Session.Id,
       "the session's initial process runs in session %lu with a token of session %lu, expected %lu\n",
       Report.Value[SV_PROCESS_SESSION], Report.Value[SV_TOKEN_SESSION], Session.Id);

    if (!Present || WaitForSingleObject(Present, 0) != WAIT_OBJECT_0)
    {
        skip("this build has no window station test hooks; the %ls variant is not run\n",
             HookPrefix ? HookPrefix : L"plain");
        if (Present)
            CloseHandle(Present);
        if (Fallback)
            CloseHandle(Fallback);
        StopStationSession(Port, &Session);
        return;
    }

    Status = OpenSwitchEvent(Session.Id, &Event);
    ok(NT_SUCCESS(Status), "opening the switch event of session %lu returned 0x%lx\n", Session.Id, Status);
    if (Event)
        ok(WaitForSingleObject(Event, 0) == WAIT_TIMEOUT, "the switch event was signalled before the stop\n");
    if (HookPrefix)
    {
        Hook = CreateHook(HookPrefix, Session.Id);
        ok(Hook != NULL, "creating the %ls hook failed: %lu\n", HookPrefix, GetLastError());
    }

    SessionId = Session.Id;
    StopStationSession(Port, &Session);
    if (Event)
    {
        ok(WaitForSingleObject(Event, 0) == WAIT_OBJECT_0,
           "the switch event of session %lu was not signalled when it stopped (hook %ls)\n", SessionId,
           HookPrefix ? HookPrefix : L"none");
        NtClose(Event);
    }
    if (Fallback)
    {
        Wait = WaitForSingleObject(Fallback, 0);
        ok(Wait == (ExpectFallback ? WAIT_OBJECT_0 : WAIT_TIMEOUT),
           "session %lu: the unload fallback probe returned %lu, expected %lu (hook %ls)\n", SessionId, Wait,
           (DWORD)(ExpectFallback ? WAIT_OBJECT_0 : WAIT_TIMEOUT), HookPrefix ? HookPrefix : L"none");
        CloseHandle(Fallback);
    }
    CloseHandle(Present);
    if (Hook)
        CloseHandle(Hook);
    CheckStationsDeleted(AtomTables, SessionId);
}

static VOID
OwnerDeregisters(HANDLE Port, ULONG OwnSession)
{
    STATION_SESSION Session = { MAXULONG };
    STATION_REPORT Report;
    HANDLE Event = NULL;
    LONG AtomTables = AtomTableBlocks();
    ULONG SessionId;
    NTSTATUS Status;

    if (!StartStationSession(Port, OwnSession, L'D', &Session))
    {
        skip("could not start a session running session_station.exe\n");
        StopStationSession(Port, &Session);
        return;
    }
    ok(WaitReport(&Session, L'D', 1, &Report), "the logon process of session %lu wrote no report\n", Session.Id);
    ok(Report.Registered && Report.Created && Report.Visible && Report.SwitchEvent,
       "the owner registered %d created %d visible %d switch event %d\n", Report.Registered, Report.Created,
       Report.Visible, Report.SwitchEvent);
    Status = OpenSwitchEvent(Session.Id, &Event);
    ok(NT_SUCCESS(Status), "opening the switch event returned 0x%lx\n", Status);

    SignalStep(&Session, L"Dereg");
    ok(WaitReport(&Session, L'D', 2, &Report), "the owner wrote no report after deregistering\n");
    ok(Report.Value[SV_DEREGISTERED], "the owner could not deregister itself\n");
    ok(!Report.Value[SV_VISIBLE_AFTER], "WinSta0 stayed interactive after its owner deregistered\n");
    ok(!Report.Value[SV_REREGISTERED], "the owner could register again after the interactive station ended\n");
    ok(Report.Value[SV_AGAIN_CREATED] && !Report.Value[SV_AGAIN_VISIBLE],
       "WinSta0 after the end: created %lu visible %lu\n", Report.Value[SV_AGAIN_CREATED], Report.Value[SV_AGAIN_VISIBLE]);
    if (Event)
    {
        ok(WaitForSingleObject(Event, 0) == WAIT_OBJECT_0, "the switch event was not signalled by the deregistration\n");
        NtClose(Event);
    }
    Status = OpenSwitchEvent(Session.Id, &Event);
    ok(Status == STATUS_OBJECT_NAME_NOT_FOUND, "the switch event outlived the deregistration: 0x%lx\n", Status);
    if (NT_SUCCESS(Status))
        NtClose(Event);

    SessionId = Session.Id;
    StopStationSession(Port, &Session);
    CheckStationsDeleted(AtomTables, SessionId);
}

static VOID
OccupiedSlot(HANDLE Port, ULONG OwnSession)
{
    STATION_SESSION Session = { MAXULONG };
    STATION_REPORT Owner, Sibling;
    HANDLE Event = NULL;
    NTSTATUS Status;

    if (!StartStationSession(Port, OwnSession, L'O', &Session))
    {
        skip("could not start a session running session_station.exe\n");
        StopStationSession(Port, &Session);
        return;
    }
    ok(WaitReport(&Session, L'O', 1, &Owner), "the owner of session %lu wrote no report\n", Session.Id);
    ok(WaitReport(&Session, L'U', 1, &Sibling), "the sibling wrote no report\n");
    ok(Owner.Registered && Owner.Created && Owner.Visible && Owner.SwitchEvent,
       "the owner registered %d created %d visible %d switch event %d\n", Owner.Registered, Owner.Created,
       Owner.Visible, Owner.SwitchEvent);
    ok(!Sibling.Value[SV_FOREIGN_DEREGISTER] && Sibling.Value[SV_FOREIGN_DEREGISTER_ERROR] == ERROR_ACCESS_DENIED,
       "a sibling deregistering the owner returned %lu error %lu\n", Sibling.Value[SV_FOREIGN_DEREGISTER],
       Sibling.Value[SV_FOREIGN_DEREGISTER_ERROR]);
    ok(!Sibling.Value[SV_FOREIGN_REGISTER], "a sibling registered itself over a live owner\n");
    ok(Owner.Value[SV_VISIBLE_AFTER] && Owner.Value[SV_SWITCH_EVENT_AFTER],
       "the root changed under the sibling: visible %lu switch event %lu\n", Owner.Value[SV_VISIBLE_AFTER],
       Owner.Value[SV_SWITCH_EVENT_AFTER]);
    Status = OpenSwitchEvent(Session.Id, &Event);
    ok(NT_SUCCESS(Status), "opening the switch event returned 0x%lx\n", Status);
    if (Event)
    {
        ok(WaitForSingleObject(Event, 0) == WAIT_TIMEOUT, "the switch event was signalled by the sibling\n");
        NtClose(Event);
    }
    StopStationSession(Port, &Session);
}

static VOID
EmptySlotUntrusted(HANDLE Port, ULONG OwnSession)
{
    STATION_SESSION Session = { MAXULONG };
    STATION_REPORT Owner, Untrusted;

    if (!StartStationSession(Port, OwnSession, L'E', &Session))
    {
        skip("could not start a session running session_station.exe\n");
        StopStationSession(Port, &Session);
        return;
    }
    ok(WaitReport(&Session, L'X', 1, &Untrusted), "the untrusted sibling of session %lu wrote no report\n", Session.Id);
    ok(WaitReport(&Session, L'E', 1, &Owner), "the owner wrote no report\n");
    ok(Owner.Value[SV_SPAWNED], "starting the untrusted sibling with a restricted token failed: %lu\n",
       Owner.Value[SV_SPAWN_ERROR]);
    ok(!Untrusted.Value[SV_UNTRUSTED_REGISTER] && Untrusted.Value[SV_UNTRUSTED_REGISTER_ERROR] == ERROR_PRIVILEGE_NOT_HELD,
       "a caller without the TCB privilege registering itself returned %lu error %lu\n",
       Untrusted.Value[SV_UNTRUSTED_REGISTER], Untrusted.Value[SV_UNTRUSTED_REGISTER_ERROR]);
    ok(!Untrusted.Value[SV_UNTRUSTED_CREATE] && Untrusted.Value[SV_UNTRUSTED_CREATE_ERROR] == ERROR_ACCESS_DENIED,
       "a process that is not the owner creating WinSta0 first returned %lu error %lu\n",
       Untrusted.Value[SV_UNTRUSTED_CREATE], Untrusted.Value[SV_UNTRUSTED_CREATE_ERROR]);
    ok(!Untrusted.SwitchEvent, "a switch event appeared before the owner published\n");
    ok(Owner.Registered && Owner.Created && Owner.Visible && Owner.SwitchEvent,
       "the owner after a refused sibling registered %d created %d visible %d switch event %d\n", Owner.Registered,
       Owner.Created, Owner.Visible, Owner.SwitchEvent);
    StopStationSession(Port, &Session);
}

static VOID
ActiveDesktopWithdrawn(HANDLE Port, ULONG OwnSession)
{
    STATION_SESSION Session = { MAXULONG };
    STATION_REPORT Owner, Sibling;
    LONG AtomTables = AtomTableBlocks();
    ULONG SessionId, Wait;

    if (!StartStationSession(Port, OwnSession, L'A', &Session))
    {
        skip("could not start a session running session_station.exe\n");
        StopStationSession(Port, &Session);
        return;
    }
    ok(WaitReport(&Session, L'A', 1, &Owner), "the owner of session %lu wrote no report\n", Session.Id);
    ok(WaitReport(&Session, L'V', 1, &Sibling), "the sibling wrote no report\n");
    ok(Owner.Registered && Owner.Created && Owner.Visible && Owner.SwitchEvent && Owner.DesktopCreated,
       "the owner registered %d created %d visible %d switch event %d desktop %d\n", Owner.Registered, Owner.Created,
       Owner.Visible, Owner.SwitchEvent, Owner.DesktopCreated);
    ok(Owner.Value[SV_SWITCHED], "SwitchDesktop to Default failed before the detach\n");
    ok(Owner.Value[SV_INPUT_OPENED] && Owner.Value[SV_INPUT_IS_DEFAULT],
       "the owner's input desktop before the detach: opened %lu default %lu\n", Owner.Value[SV_INPUT_OPENED],
       Owner.Value[SV_INPUT_IS_DEFAULT]);
    ok(Owner.Value[SV_FOREGROUND], "the owner's window did not become the foreground window\n");
    ok(Sibling.Opened && Sibling.OpenedVisible && Sibling.DesktopCreated,
       "the sibling opened WinSta0 %d visible %d and Default %d\n", Sibling.Opened, Sibling.OpenedVisible,
       Sibling.DesktopCreated);
    ok(Sibling.Value[SV_INPUT_OPENED] && Sibling.Value[SV_INPUT_IS_DEFAULT],
       "the sibling's input desktop before the detach: opened %lu default %lu\n", Sibling.Value[SV_INPUT_OPENED],
       Sibling.Value[SV_INPUT_IS_DEFAULT]);

    SignalStep(&Session, L"Exit");
    for (Wait = 0; Wait < 300 && ProcessListed(Session.ChildPid); Wait++)
        Sleep(100);
    ok(!ProcessListed(Session.ChildPid), "the owner did not exit\n");
    SignalStep(&Session, L"After");
    ok(WaitReport(&Session, L'V', 2, &Sibling), "the sibling wrote no report after the detach\n");
    ok(!Sibling.Value[SV_INPUT_OPENED_AFTER], "the input desktop could still be opened after the detach\n");
    ok(!Sibling.Value[SV_SWITCHED_AFTER], "SwitchDesktop to the retained Default succeeded after the detach\n");
    ok(!Sibling.Value[SV_VISIBLE_AFTER], "the retained WinSta0 stayed interactive\n");
    ok(!Sibling.Value[SV_REREGISTERED], "a replacement owner could register after the end\n");
    ok(Sibling.Value[SV_AGAIN_CREATED] && !Sibling.Value[SV_AGAIN_VISIBLE],
       "WinSta0 for a replacement: created %lu visible %lu\n", Sibling.Value[SV_AGAIN_CREATED],
       Sibling.Value[SV_AGAIN_VISIBLE]);
    ok(!Sibling.Value[SV_SWITCH_EVENT_AFTER], "a switch event came back for a replacement\n");
    ok(Sibling.Value[SV_FRESH_RAN], "a GUI process started after the detach did not run\n");
    ok(!Sibling.Value[SV_FRESH_STATION] && !Sibling.Value[SV_FRESH_DESKTOP],
       "a GUI process started after the detach connected to station %lu desktop %lu\n",
       Sibling.Value[SV_FRESH_STATION], Sibling.Value[SV_FRESH_DESKTOP]);

    SessionId = Session.Id;
    StopStationSession(Port, &Session);
    CheckStationsDeleted(AtomTables, SessionId);
}

static VOID
RetryAfterSetupFailure(HANDLE Port, ULONG OwnSession)
{
    STATION_SESSION Session = { MAXULONG };
    STATION_REPORT Report;
    HANDLE Hook;

    if (!StartStationSession(Port, OwnSession, L'Y', &Session))
    {
        skip("could not start a session running session_station.exe\n");
        StopStationSession(Port, &Session);
        return;
    }
    Hook = CreateHook(L"LiberNTStationFailSystemThread", Session.Id);
    ok(Hook != NULL, "creating the system thread failure hook failed: %lu\n", GetLastError());
    SignalStep(&Session, L"Go");
    ok(WaitReport(&Session, L'Y', 1, &Report), "the owner of session %lu wrote no report\n", Session.Id);
    ok(Report.Registered, "the owner could not register\n");
    ok(!Report.Value[SV_FIRST_CREATED] && Report.Value[SV_FIRST_ERROR] == ERROR_RETRY,
       "WinSta0 with its desktop thread request failing returned %lu error %lu\n", Report.Value[SV_FIRST_CREATED],
       Report.Value[SV_FIRST_ERROR]);
    ok(!Report.Value[SV_FIRST_SWITCH_EVENT], "the switch event outlived the failed setup\n");
    ok(Report.Value[SV_FIRST_REOPEN_ERROR] == ERROR_FILE_NOT_FOUND,
       "the failed WinSta0 stayed in the namespace: reopen error %lu\n", Report.Value[SV_FIRST_REOPEN_ERROR]);
    if (Hook)
        CloseHandle(Hook);
    SignalStep(&Session, L"Retry");
    ok(WaitReport(&Session, L'Y', 2, &Report), "the owner wrote no report after retrying\n");
    ok(Report.Value[SV_RETRY_CREATED] && Report.Value[SV_RETRY_VISIBLE] && Report.Value[SV_RETRY_SWITCH_EVENT],
       "the retry created %lu visible %lu switch event %lu\n", Report.Value[SV_RETRY_CREATED],
       Report.Value[SV_RETRY_VISIBLE], Report.Value[SV_RETRY_SWITCH_EVENT]);
    StopStationSession(Port, &Session);
}

static VOID
PublicationRace(HANDLE Port, ULONG OwnSession)
{
    STATION_SESSION Session = { MAXULONG };
    STATION_REPORT Owner, Other;
    LONG AtomTables = AtomTableBlocks();
    HANDLE Hook;
    ULONG SessionId;

    if (!StartStationSession(Port, OwnSession, L'Z', &Session))
    {
        skip("could not start a session running session_station.exe\n");
        StopStationSession(Port, &Session);
        return;
    }
    ok(WaitReport(&Session, L'Z', 0, &Owner), "the owner of session %lu wrote no report\n", Session.Id);
    ok(WaitReport(&Session, L'W', 0, &Other), "the other creator wrote no report\n");
    SignalStep(&Session, L"Go");
    ok(WaitReport(&Session, L'Z', 1, &Owner), "the owner wrote no report after the race\n");
    ok(WaitReport(&Session, L'W', 1, &Other), "the other creator wrote no report after the race\n");
    ok(Owner.Registered && Owner.Value[SV_RACE_CREATED] && Owner.Value[SV_RACE_VISIBLE] && Owner.SwitchEvent,
       "the owner in the race registered %d created %lu visible %lu switch event %d\n", Owner.Registered,
       Owner.Value[SV_RACE_CREATED], Owner.Value[SV_RACE_VISIBLE], Owner.SwitchEvent);
    ok((Other.Value[SV_RACE_CREATED] && Other.Value[SV_RACE_VISIBLE]) ||
       (!Other.Value[SV_RACE_CREATED] && Other.Value[SV_RACE_ERROR] == ERROR_ACCESS_DENIED),
       "the other creator got created %lu visible %lu error %lu\n", Other.Value[SV_RACE_CREATED],
       Other.Value[SV_RACE_VISIBLE], Other.Value[SV_RACE_ERROR]);

    Hook = CreateHook(L"LiberNTStationSkipPreOpen", Session.Id);
    ok(Hook != NULL, "creating the pre-open hook failed: %lu\n", GetLastError());
    SignalStep(&Session, L"Seam");
    ok(WaitReport(&Session, L'W', 2, &Other), "the other creator wrote no report after the forced name collision\n");
    ok(Other.Value[SV_SEAM_CREATED] && Other.Value[SV_SEAM_VISIBLE],
       "a create that collides with the published WinSta0 returned created %lu visible %lu\n",
       Other.Value[SV_SEAM_CREATED], Other.Value[SV_SEAM_VISIBLE]);
    if (Hook)
        CloseHandle(Hook);

    SessionId = Session.Id;
    StopStationSession(Port, &Session);
    CheckStationsDeleted(AtomTables, SessionId);
}

static BOOL
CreatePause(PCWSTR Prefix, ULONG SessionId, PHANDLE Arrived, PHANDLE Release)
{
    WCHAR Name[128];

    _snwprintf(Name, ARRAYSIZE(Name), L"Global\\%lsArrived-%lu", Prefix, SessionId);
    Name[ARRAYSIZE(Name) - 1] = 0;
    *Arrived = CreateEventW(NULL, TRUE, FALSE, Name);
    _snwprintf(Name, ARRAYSIZE(Name), L"Global\\%lsRelease-%lu", Prefix, SessionId);
    Name[ARRAYSIZE(Name) - 1] = 0;
    *Release = CreateEventW(NULL, TRUE, FALSE, Name);
    return *Arrived != NULL && *Release != NULL;
}

static VOID
ClosePause(HANDLE Arrived, HANDLE Release)
{
    if (Release)
    {
        SetEvent(Release);
        CloseHandle(Release);
    }
    if (Arrived)
        CloseHandle(Arrived);
}

static BOOL
WaitOwnStep(const STATION_SESSION *Session, PCWSTR Step, DWORD Milliseconds)
{
    ULONG Index;

    for (Index = 0; Index < ARRAYSIZE(Steps); Index++)
    {
        if (!lstrcmpW(Steps[Index], Step))
            return WaitForSingleObject(Session->Events[Index], Milliseconds) == WAIT_OBJECT_0;
    }
    return FALSE;
}

static ULONG
CsrssThreads(ULONG SessionId)
{
    PSYSTEM_PROCESS_INFORMATION Processes, Process;
    ULONG Size = 0x100000, Threads = MAXULONG;
    NTSTATUS Status;

    for (;;)
    {
        Processes = HeapAlloc(GetProcessHeap(), 0, Size);
        if (!Processes)
            return MAXULONG;
        Status = NtQuerySystemInformation(SystemProcessInformation, Processes, Size, NULL);
        if (Status != STATUS_INFO_LENGTH_MISMATCH)
            break;
        HeapFree(GetProcessHeap(), 0, Processes);
        Size *= 2;
    }
    for (Process = Processes; NT_SUCCESS(Status);
         Process = (PSYSTEM_PROCESS_INFORMATION)((PUCHAR)Process + Process->NextEntryOffset))
    {
        if (Process->SessionId == SessionId && Process->ImageName.Buffer &&
            Process->ImageName.Length == sizeof(L"csrss.exe") - sizeof(WCHAR) &&
            !_wcsnicmp(Process->ImageName.Buffer, L"csrss.exe", 9))
        {
            PSYSTEM_THREAD_INFORMATION Thread = (PSYSTEM_THREAD_INFORMATION)(Process + 1);
            ULONG Index;

            Threads = 0;
            for (Index = 0; Index < Process->NumberOfThreads; Index++)
            {
                if (Thread[Index].ThreadState != Terminated)
                    Threads++;
            }
            break;
        }
        if (!Process->NextEntryOffset)
            break;
    }
    HeapFree(GetProcessHeap(), 0, Processes);
    return Threads;
}

static VOID
CheckFirstFailure(const STATION_REPORT *Report, DWORD Error, PCSTR What)
{
    ok(!Report->Value[SV_FIRST_CREATED] && Report->Value[SV_FIRST_ERROR] == Error,
       "%s: WinSta0 returned created %lu error %lu, expected error %lu\n", What, Report->Value[SV_FIRST_CREATED],
       Report->Value[SV_FIRST_ERROR], Error);
    ok(!Report->Value[SV_FIRST_SWITCH_EVENT], "%s: a switch event outlived the failure\n", What);
    ok(Report->Value[SV_FIRST_REOPEN_ERROR] == ERROR_FILE_NOT_FOUND,
       "%s: the failed WinSta0 stayed in the namespace, reopen error %lu\n", What, Report->Value[SV_FIRST_REOPEN_ERROR]);
}

static VOID
CheckRetry(const STATION_REPORT *Report, PCSTR What)
{
    ok(Report->Registered, "%s: the creator could not register\n", What);
    ok(Report->Value[SV_RETRY_CREATED] && Report->Value[SV_RETRY_VISIBLE] && Report->Value[SV_RETRY_SWITCH_EVENT],
       "%s: the retry created %lu visible %lu switch event %lu\n", What, Report->Value[SV_RETRY_CREATED],
       Report->Value[SV_RETRY_VISIBLE], Report->Value[SV_RETRY_SWITCH_EVENT]);
}

static VOID
HeldOpener(HANDLE Port, ULONG OwnSession, WCHAR Role, PCWSTR Pause, PCWSTR Failure, DWORD Error, PCSTR What)
{
    STATION_SESSION Session = { MAXULONG };
    STATION_REPORT Creator, Opener;
    HANDLE Arrived = NULL, Release = NULL, Hook = NULL;

    if (!StartStationSession(Port, OwnSession, Role, &Session))
    {
        skip("could not start a session running session_station.exe\n");
        StopStationSession(Port, &Session);
        return;
    }
    ok(WaitReport(&Session, Role, 0, &Creator), "%s: the creator of session %lu wrote no report\n", What, Session.Id);
    ok(CreatePause(Pause, Session.Id, &Arrived, &Release), "%s: creating the pause events failed: %lu\n", What,
       GetLastError());
    if (Failure)
    {
        Hook = CreateHook(Failure, Session.Id);
        ok(Hook != NULL, "%s: creating the %ls hook failed: %lu\n", What, Failure, GetLastError());
    }
    SignalStep(&Session, L"Go");
    ok(Arrived && WaitForSingleObject(Arrived, 20000) == WAIT_OBJECT_0, "%s: creation never reached the pause\n", What);
    SignalStep(&Session, L"Open");
    ok(WaitReport(&Session, L'Q', 1, &Opener), "%s: the opener wrote no report\n", What);
    ok(!Opener.Value[SV_OPEN_DURING] && Opener.Value[SV_OPEN_DURING_ERROR] == ERROR_ACCESS_DENIED,
       "%s: opening WinSta0 while it was pending returned %lu error %lu\n", What, Opener.Value[SV_OPEN_DURING],
       Opener.Value[SV_OPEN_DURING_ERROR]);
    ClosePause(Arrived, Release);
    ok(WaitReport(&Session, Role, 1, &Creator), "%s: the creator wrote no report after the pause\n", What);
    CheckFirstFailure(&Creator, Error, What);
    SignalStep(&Session, L"After");
    ok(WaitReport(&Session, L'Q', 2, &Opener), "%s: the opener wrote no second report\n", What);
    ok(Opener.Value[SV_OPEN_AFTER_ERROR] == ERROR_FILE_NOT_FOUND,
       "%s: WinSta0 could be opened after the failed creation: %lu\n", What, Opener.Value[SV_OPEN_AFTER_ERROR]);
    if (Hook)
        CloseHandle(Hook);
    SignalStep(&Session, L"Retry");
    ok(WaitReport(&Session, Role, 2, &Creator), "%s: the creator wrote no report after retrying\n", What);
    CheckRetry(&Creator, What);
    StopStationSession(Port, &Session);
}

static VOID
OpenerChargedThroughRollback(HANDLE Port, ULONG OwnSession, PCWSTR OpenerPause)
{
    STATION_SESSION Session = { MAXULONG };
    STATION_REPORT Creator, Opener;
    HANDLE ClassifyArrived = NULL, ClassifyRelease = NULL, DenyArrived = NULL, DenyRelease = NULL;

    if (!StartStationSession(Port, OwnSession, L'K', &Session))
    {
        skip("could not start a session running session_station.exe\n");
        StopStationSession(Port, &Session);
        return;
    }
    ok(WaitReport(&Session, L'K', 0, &Creator), "the creator of session %lu wrote no report\n", Session.Id);
    ok(CreatePause(L"LiberNTStationPauseClassify", Session.Id, &ClassifyArrived, &ClassifyRelease) &&
       CreatePause(OpenerPause, Session.Id, &DenyArrived, &DenyRelease),
       "creating the pause events failed: %lu\n", GetLastError());
    SignalStep(&Session, L"Go");
    ok(ClassifyArrived && WaitForSingleObject(ClassifyArrived, 20000) == WAIT_OBJECT_0,
       "creation never reached the classification pause\n");
    SignalStep(&Session, L"Open");
    ok(DenyArrived && WaitForSingleObject(DenyArrived, 20000) == WAIT_OBJECT_0,
       "the opener never reached the denial with its handle count charged\n");
    if (DenyArrived)
    {
        CloseHandle(DenyArrived);
        DenyArrived = NULL;
    }
    ClosePause(ClassifyArrived, ClassifyRelease);
    ok(WaitReport(&Session, L'K', 1, &Creator), "the creator wrote no report after its rejection\n");
    ok(!Creator.Value[SV_FIRST_CREATED] && Creator.Value[SV_FIRST_ERROR] == ERROR_ACCESS_DENIED,
       "the rejected creator returned created %lu error %lu\n", Creator.Value[SV_FIRST_CREATED],
       Creator.Value[SV_FIRST_ERROR]);
    ok(Creator.Value[SV_FIRST_REOPEN_ERROR] == ERROR_ACCESS_DENIED || Creator.Value[SV_FIRST_REOPEN_ERROR] == ERROR_FILE_NOT_FOUND,
       "the failed station opened for its creator while the opener was charged: %lu\n",
       Creator.Value[SV_FIRST_REOPEN_ERROR]);
    ClosePause(NULL, DenyRelease);
    ok(WaitReport(&Session, L'Q', 1, &Opener), "the opener wrote no report\n");
    ok(!Opener.Value[SV_OPEN_DURING] && Opener.Value[SV_OPEN_DURING_ERROR] == ERROR_ACCESS_DENIED,
       "the charged open returned %lu error %lu\n", Opener.Value[SV_OPEN_DURING], Opener.Value[SV_OPEN_DURING_ERROR]);
    SignalStep(&Session, L"After");
    ok(WaitReport(&Session, L'Q', 2, &Opener), "the opener wrote no second report\n");
    ok(Opener.Value[SV_OPEN_AFTER_ERROR] == ERROR_FILE_NOT_FOUND,
       "the failed WinSta0 kept its name after the charged open rolled back: %lu\n", Opener.Value[SV_OPEN_AFTER_ERROR]);
    SignalStep(&Session, L"Retry");
    ok(WaitReport(&Session, L'K', 2, &Creator), "the creator wrote no report after retrying\n");
    CheckRetry(&Creator, "charged opener");
    StopStationSession(Port, &Session);
}

static VOID
DuplicateWhilePending(HANDLE Port, ULONG OwnSession)
{
    STATION_SESSION Session = { MAXULONG };
    STATION_REPORT Report;
    HANDLE Arrived = NULL, Release = NULL;

    if (!StartStationSession(Port, OwnSession, L'G', &Session))
    {
        skip("could not start a session running session_station.exe\n");
        StopStationSession(Port, &Session);
        return;
    }
    ok(WaitReport(&Session, L'G', 0, &Report), "the owner of session %lu wrote no report\n", Session.Id);
    ok(CreatePause(L"LiberNTStationPauseStartup", Session.Id, &Arrived, &Release),
       "creating the startup pause events failed: %lu\n", GetLastError());
    SignalStep(&Session, L"Go");
    ok(Arrived && WaitForSingleObject(Arrived, 20000) == WAIT_OBJECT_0, "the startup never reached the pause\n");
    SignalStep(&Session, L"Dup");
    ok(WaitOwnStep(&Session, L"SiblingDone", 20000), "the duplicating thread did not finish\n");
    ClosePause(Arrived, Release);
    ok(WaitReport(&Session, L'G', 1, &Report), "the owner wrote no report after the startup\n");
    ok(Report.Value[SV_DUP_CANDIDATES] >= 1, "the pending WinSta0 handle was not found in the owner\n");
    ok(Report.Value[SV_DUP_DURING] == 0 && Report.Value[SV_DUP_DURING_ERROR] == ERROR_ACCESS_DENIED,
       "duplicating the pending WinSta0 into another process gave %lu handles, error %lu\n",
       Report.Value[SV_DUP_DURING], Report.Value[SV_DUP_DURING_ERROR]);
    ok(Report.Value[SV_FIRST_CREATED] && Report.Value[SV_FIRST_VISIBLE],
       "the startup created %lu visible %lu\n", Report.Value[SV_FIRST_CREATED], Report.Value[SV_FIRST_VISIBLE]);
    ok(Report.Value[SV_DUP_AFTER], "duplicating the published WinSta0 failed\n");
    StopStationSession(Port, &Session);
}

static VOID
DecisionOverlapsRejection(HANDLE Port, ULONG OwnSession)
{
    STATION_SESSION Session = { MAXULONG };
    STATION_REPORT Creator, Opener;
    HANDLE ClassifyArrived = NULL, ClassifyRelease = NULL, DecisionArrived = NULL, DecisionRelease = NULL;
    BOOL RejectedDuringDecision;
    ULONG Wait;

    if (!StartStationSession(Port, OwnSession, L'K', &Session))
    {
        skip("could not start a session running session_station.exe\n");
        StopStationSession(Port, &Session);
        return;
    }
    ok(WaitReport(&Session, L'K', 0, &Creator), "the creator of session %lu wrote no report\n", Session.Id);
    ok(CreatePause(L"LiberNTStationPauseClassify", Session.Id, &ClassifyArrived, &ClassifyRelease) &&
       CreatePause(L"LiberNTStationPauseDecision", Session.Id, &DecisionArrived, &DecisionRelease),
       "creating the pause events failed: %lu\n", GetLastError());
    SignalStep(&Session, L"Go");
    ok(ClassifyArrived && WaitForSingleObject(ClassifyArrived, 20000) == WAIT_OBJECT_0,
       "creation never reached the classification pause\n");
    SignalStep(&Session, L"Open");
    ok(DecisionArrived && WaitForSingleObject(DecisionArrived, 20000) == WAIT_OBJECT_0,
       "the opener never reached the middle of its admission decision\n");
    if (DecisionArrived)
    {
        CloseHandle(DecisionArrived);
        DecisionArrived = NULL;
    }
    ClosePause(ClassifyArrived, ClassifyRelease);
    RejectedDuringDecision = FALSE;
    for (Wait = 0; Wait < 30 && !RejectedDuringDecision; Wait++)
    {
        RejectedDuringDecision = ReadReport(&Session, L'K', &Creator) && Creator.Stage >= 1;
        if (!RejectedDuringDecision)
            Sleep(100);
    }
    ok(RejectedDuringDecision, "the rejection waited for an admission decision paused after its snapshot\n");
    ClosePause(NULL, DecisionRelease);
    ok(WaitReport(&Session, L'Q', 1, &Opener), "the opener wrote no report\n");
    ok(!Opener.Value[SV_OPEN_DURING] && Opener.Value[SV_OPEN_DURING_ERROR] == ERROR_ACCESS_DENIED,
       "an admission decision that overlapped the rejection returned %lu error %lu\n", Opener.Value[SV_OPEN_DURING],
       Opener.Value[SV_OPEN_DURING_ERROR]);
    ok(WaitReport(&Session, L'K', 1, &Creator), "the creator wrote no report after its rejection\n");
    ok(!Creator.Value[SV_FIRST_CREATED] && Creator.Value[SV_FIRST_ERROR] == ERROR_ACCESS_DENIED,
       "the rejected creator returned created %lu error %lu\n", Creator.Value[SV_FIRST_CREATED],
       Creator.Value[SV_FIRST_ERROR]);
    SignalStep(&Session, L"After");
    ok(WaitReport(&Session, L'Q', 2, &Opener), "the opener wrote no second report\n");
    ok(Opener.Value[SV_OPEN_AFTER_ERROR] == ERROR_FILE_NOT_FOUND,
       "the rejected WinSta0 kept its name: %lu\n", Opener.Value[SV_OPEN_AFTER_ERROR]);
    SignalStep(&Session, L"Retry");
    ok(WaitReport(&Session, L'K', 2, &Creator), "the creator wrote no report after retrying\n");
    CheckRetry(&Creator, "decision overlap");
    StopStationSession(Port, &Session);
}

static VOID
InheritWhilePending(HANDLE Port, ULONG OwnSession, BOOL Withdraw)
{
    STATION_SESSION Session = { MAXULONG };
    STATION_REPORT Report;
    HANDLE Arrived = NULL, Release = NULL, HandoffWait = NULL, SkipHandoff = NULL, Hook = NULL;
    WCHAR Name[96];

    if (!StartStationSession(Port, OwnSession, L'N', &Session))
    {
        skip("could not start a session running session_station.exe\n");
        StopStationSession(Port, &Session);
        return;
    }
    ok(WaitReport(&Session, L'N', 0, &Report), "the owner of session %lu wrote no report\n", Session.Id);
    ok(CreatePause(L"LiberNTStationPauseStartup", Session.Id, &Arrived, &Release),
       "creating the startup pause events failed: %lu\n", GetLastError());
    SignalStep(&Session, L"Go");
    ok(Arrived && WaitForSingleObject(Arrived, 20000) == WAIT_OBJECT_0, "the startup never reached the pause\n");
    _snwprintf(Name, ARRAYSIZE(Name), L"Global\\LiberNTStationHandoffWait-%lu", Session.Id);
    Name[ARRAYSIZE(Name) - 1] = 0;
    HandoffWait = CreateEventW(NULL, TRUE, FALSE, Name);
    ok(HandoffWait != NULL, "creating the handoff probe failed: %lu\n", GetLastError());
    _snwprintf(Name, ARRAYSIZE(Name), L"Global\\LiberNTStationSkipHandoff-%lu", Session.Id);
    Name[ARRAYSIZE(Name) - 1] = 0;
    SkipHandoff = CreateEventW(NULL, TRUE, FALSE, Name);
    ok(SkipHandoff != NULL, "creating the handoff bypass failed: %lu\n", GetLastError());
    SignalStep(&Session, L"Dup");
    SignalStep(&Session, L"Guard");
    ok(WaitOwnStep(&Session, L"GuardDone", 60000), "the guard child did not finish\n");
    if (SkipHandoff)
        CloseHandle(SkipHandoff);
    ok(HandoffWait && WaitForSingleObject(HandoffWait, 0) == WAIT_TIMEOUT,
       "the guard child that bypassed the handoff still signalled it\n");
    SignalStep(&Session, L"Held");
    ok(WaitOwnStep(&Session, L"GuiStarted", 60000), "the owner did not start the GUI child\n");
    ok(HandoffWait && WaitForSingleObject(HandoffWait, 20000) == WAIT_OBJECT_0,
       "the GUI child started during the startup never reached the readiness handoff\n");
    SignalStep(&Session, L"Console");
    ok(WaitOwnStep(&Session, L"SiblingDone", 60000), "the inheriting thread did not finish\n");
    if (Withdraw)
    {
        Hook = CreateHook(L"LiberNTStationFailSystemThread", Session.Id);
        ok(Hook != NULL, "creating the startup failure hook failed: %lu\n", GetLastError());
    }
    ClosePause(Arrived, Release);
    if (HandoffWait)
        CloseHandle(HandoffWait);
    ok(WaitReport(&Session, L'N', 1, &Report), "the owner wrote no report after the startup\n");
    if (Hook)
        CloseHandle(Hook);
    if (Withdraw)
    {
        ok(!Report.Value[SV_FIRST_CREATED], "the withdrawn startup still created WinSta0\n");
        ok(Report.Value[SV_GUI_DURING] == CHILD_READY || Report.Value[SV_GUI_DURING] == CHILD_NOT_READY ||
           Report.Value[SV_GUI_DURING] == INHERIT_EXIT_FAILED,
           "a GUI child waiting at the handoff did not finish after the startup was withdrawn: 0x%lx exit 0x%lx\n",
           Report.Value[SV_GUI_DURING], Report.Value[SV_GUI_DURING_EXIT]);
        trace("withdrawn startup: the waiting GUI child returned 0x%lx exit 0x%lx\n",
              Report.Value[SV_GUI_DURING], Report.Value[SV_GUI_DURING_EXIT]);
        StopStationSession(Port, &Session);
        return;
    }
    ok(Report.Value[SV_DUP_CANDIDATES] == 1, "the owner held %lu handles to the pending WinSta0, expected 1\n",
       Report.Value[SV_DUP_CANDIDATES]);
    ok(Report.Value[SV_INHERIT_DURING] == INHERIT_ABSENT,
       "a child started while WinSta0 was pending reported its inheritable handle as 0x%lx, expected absent\n",
       Report.Value[SV_INHERIT_DURING]);
    ok(Report.Value[SV_FIRST_CREATED] && Report.Value[SV_FIRST_VISIBLE],
       "the startup created %lu visible %lu\n", Report.Value[SV_FIRST_CREATED], Report.Value[SV_FIRST_VISIBLE]);
    ok(Report.Value[SV_INHERIT_AFTER] == INHERIT_PRESENT,
       "a child started after publication reported the published WinSta0 handle as 0x%lx, expected present\n",
       Report.Value[SV_INHERIT_AFTER]);
    ok(Report.Value[SV_GUI_DURING] == CHILD_READY,
       "a GUI child started during the startup did not create its window after readiness: 0x%lx exit 0x%lx\n",
       Report.Value[SV_GUI_DURING], Report.Value[SV_GUI_DURING_EXIT]);
    ok(Report.Value[SV_GUI_DURING_MS] < 2500,
       "the held GUI child took %lu ms after the startup finished, the handoff did not wake it\n",
       Report.Value[SV_GUI_DURING_MS]);
    ok(Report.Value[SV_GUARD_DURING] == INHERIT_EXIT_FAILED && Report.Value[SV_GUARD_DURING_EXIT] == 0xC0000142,
       "a GUI child that bypassed the handoff returned 0x%lx exit 0x%lx, expected DLL initialization failure\n",
       Report.Value[SV_GUARD_DURING], Report.Value[SV_GUARD_DURING_EXIT]);
    ok(Report.Value[SV_CONSOLE_DURING] == CHILD_READY,
       "a console child started during the startup did not complete: 0x%lx exit 0x%lx\n",
       Report.Value[SV_CONSOLE_DURING], Report.Value[SV_CONSOLE_DURING_EXIT]);
    ok(Report.Value[SV_GUI_AFTER] == CHILD_READY,
       "a GUI child started after publication got no station, desktop or window: 0x%lx\n", Report.Value[SV_GUI_AFTER]);
    ok(Report.Value[SV_CONSOLE_AFTER] == CHILD_READY,
       "a console child started after publication did not complete: 0x%lx\n", Report.Value[SV_CONSOLE_AFTER]);
    StopStationSession(Port, &Session);
}

static HANDLE
CreateProbe(PCWSTR Prefix, ULONG SessionId)
{
    WCHAR Name[96];

    _snwprintf(Name, ARRAYSIZE(Name), L"Global\\%ls-%lu", Prefix, SessionId);
    Name[ARRAYSIZE(Name) - 1] = 0;
    return CreateEventW(NULL, TRUE, FALSE, Name);
}

static VOID
EntryOrdering(HANDLE Port, ULONG OwnSession)
{
    STATION_SESSION Session = { MAXULONG };
    STATION_REPORT Report;
    HANDLE EntryArrived = NULL, EntryRelease = NULL, ClassifyArrived = NULL, ClassifyRelease = NULL;
    HANDLE StartArrived = NULL, StartRelease = NULL, Probe;
    DWORD Released;

    if (!StartStationSession(Port, OwnSession, L'M', &Session))
    {
        skip("could not start a session running session_station.exe\n");
        StopStationSession(Port, &Session);
        return;
    }
    ok(WaitReport(&Session, L'M', 0, &Report), "the owner of session %lu wrote no report\n", Session.Id);
    Probe = CreateProbe(L"LiberNTStationHandoffWait", Session.Id);
    ok(Probe != NULL, "creating the handoff probe failed: %lu\n", GetLastError());

    ok(CreatePause(L"LiberNTStationPauseEntry", Session.Id, &EntryArrived, &EntryRelease) &&
       CreatePause(L"LiberNTStationPauseClassify", Session.Id, &ClassifyArrived, &ClassifyRelease),
       "creating the entry and classification pauses failed: %lu\n", GetLastError());
    SignalStep(&Session, L"Spawn");
    ok(WaitOwnStep(&Session, L"GuiStarted", 20000), "the owner did not start the first GUI child\n");
    ok(EntryArrived && WaitForSingleObject(EntryArrived, 20000) == WAIT_OBJECT_0,
       "the first GUI child never reached the win32k entry\n");
    SignalStep(&Session, L"Unrelated");
    ok(ClassifyArrived && WaitForSingleObject(ClassifyArrived, 20000) == WAIT_OBJECT_0,
       "the unrelated station never reached classification\n");
    ClosePause(EntryArrived, EntryRelease);
    Sleep(500);
    ClosePause(ClassifyArrived, ClassifyRelease);
    ok(WaitOwnStep(&Session, L"SiblingDone", 30000), "the owner did not finish the unrelated station\n");
    ok(Probe && WaitForSingleObject(Probe, 0) == WAIT_TIMEOUT,
       "a GUI entry concurrent with an unrelated station creation took the readiness wait\n");

    ok(CreatePause(L"LiberNTStationPauseEntry", Session.Id, &EntryArrived, &EntryRelease) &&
       CreatePause(L"LiberNTStationPauseStartup", Session.Id, &StartArrived, &StartRelease),
       "creating the entry and startup pauses failed: %lu\n", GetLastError());
    SignalStep(&Session, L"Held");
    ok(WaitOwnStep(&Session, L"GuiStarted", 20000), "the owner did not start the second GUI child\n");
    ok(EntryArrived && WaitForSingleObject(EntryArrived, 20000) == WAIT_OBJECT_0,
       "the second GUI child never reached the win32k entry\n");
    SignalStep(&Session, L"Go");
    ok(StartArrived && WaitForSingleObject(StartArrived, 20000) == WAIT_OBJECT_0, "the startup never reached the pause\n");
    ok(Probe && WaitForSingleObject(Probe, 0) == WAIT_TIMEOUT, "the readiness handoff was taken before the GUI entry resumed\n");
    ClosePause(EntryArrived, EntryRelease);
    ok(Probe && WaitForSingleObject(Probe, 20000) == WAIT_OBJECT_0,
       "a GUI entry that began before the startup did not take the readiness handoff once the startup was pending\n");
    Released = GetTickCount();
    ClosePause(StartArrived, StartRelease);
    if (Probe)
        CloseHandle(Probe);

    ok(WaitReport(&Session, L'M', 1, &Report), "the owner wrote no report after the startup\n");
    ok(GetTickCount() - Released < 4000, "the startup and the held GUI child took %lu ms after the release\n",
       GetTickCount() - Released);
    ok(Report.Value[SV_UNRELATED_CREATED] &&
       (Report.Value[SV_UNRELATED_GUI] == CHILD_READY || Report.Value[SV_UNRELATED_GUI] == CHILD_NOT_READY),
       "unrelated station created %lu, its concurrent GUI child 0x%lx exit 0x%lx\n", Report.Value[SV_UNRELATED_CREATED],
       Report.Value[SV_UNRELATED_GUI], Report.Value[SV_UNRELATED_EXIT]);
    ok(Report.Value[SV_FIRST_CREATED] && Report.Value[SV_FIRST_VISIBLE],
       "the startup created %lu visible %lu\n", Report.Value[SV_FIRST_CREATED], Report.Value[SV_FIRST_VISIBLE]);
    ok(Report.Value[SV_GUI_DURING] == CHILD_READY,
       "the GUI child that entered before the startup did not create its window: 0x%lx exit 0x%lx\n",
       Report.Value[SV_GUI_DURING], Report.Value[SV_GUI_DURING_EXIT]);
    ok(Report.Value[SV_GUI_DURING_MS] < 2500,
       "the GUI child that entered before the startup took %lu ms after it finished, the handoff did not wake it\n",
       Report.Value[SV_GUI_DURING_MS]);
    StopStationSession(Port, &Session);
}

static VOID
ReadinessExpiry(HANDLE Port, ULONG OwnSession)
{
    STATION_SESSION Session = { MAXULONG };
    STATION_REPORT Report;
    HANDLE Arrived = NULL, Release = NULL, Probe;

    if (!StartStationSession(Port, OwnSession, L'T', &Session))
    {
        skip("could not start a session running session_station.exe\n");
        StopStationSession(Port, &Session);
        return;
    }
    ok(WaitReport(&Session, L'T', 0, &Report), "the owner of session %lu wrote no report\n", Session.Id);
    Probe = CreateProbe(L"LiberNTStationHandoffWait", Session.Id);
    ok(Probe != NULL && CreatePause(L"LiberNTStationPauseStartup", Session.Id, &Arrived, &Release),
       "creating the probe and the startup pause failed: %lu\n", GetLastError());
    SignalStep(&Session, L"Go");
    ok(Arrived && WaitForSingleObject(Arrived, 20000) == WAIT_OBJECT_0, "the startup never reached the pause\n");
    SignalStep(&Session, L"Held");
    ok(WaitOwnStep(&Session, L"GuiStarted", 20000), "the owner did not start the GUI child\n");
    ok(Probe && WaitForSingleObject(Probe, 20000) == WAIT_OBJECT_0, "the GUI child never reached the readiness handoff\n");
    Sleep(7000);
    SignalStep(&Session, L"Console");
    ok(WaitOwnStep(&Session, L"SiblingDone", 20000), "the owner did not collect the GUI child\n");
    ClosePause(Arrived, Release);
    if (Probe)
        CloseHandle(Probe);
    ok(WaitReport(&Session, L'T', 1, &Report), "the owner wrote no report after the startup\n");
    trace("readiness expired: the held GUI child returned 0x%lx exit 0x%lx\n",
          Report.Value[SV_GUI_DURING], Report.Value[SV_GUI_DURING_EXIT]);
    ok(Report.Value[SV_GUI_DURING] == INHERIT_EXIT_FAILED && Report.Value[SV_GUI_DURING_EXIT] == 0xC0000142,
       "a GUI child whose readiness budget expired returned 0x%lx exit 0x%lx, expected DLL initialization failure\n",
       Report.Value[SV_GUI_DURING], Report.Value[SV_GUI_DURING_EXIT]);
    ok(Report.Value[SV_FIRST_CREATED] && Report.Value[SV_FIRST_VISIBLE],
       "after the expiry the startup created %lu visible %lu\n", Report.Value[SV_FIRST_CREATED],
       Report.Value[SV_FIRST_VISIBLE]);
    ok(Report.Value[SV_GUI_AFTER] == CHILD_READY, "a fresh GUI child after the expiry returned 0x%lx\n",
       Report.Value[SV_GUI_AFTER]);
    StopStationSession(Port, &Session);
}

static VOID
SetupFailureRetry(HANDLE Port, ULONG OwnSession, PCWSTR Failure, DWORD Error, PCSTR What, PLONG ThreadDelta)
{
    STATION_SESSION Session = { MAXULONG };
    STATION_REPORT Creator;
    HANDLE Hook;
    ULONG Before, After;

    if (!StartStationSession(Port, OwnSession, L'J', &Session))
    {
        skip("could not start a session running session_station.exe\n");
        StopStationSession(Port, &Session);
        return;
    }
    ok(WaitReport(&Session, L'J', 0, &Creator), "%s: the owner of session %lu wrote no report\n", What, Session.Id);
    Hook = CreateHook(Failure, Session.Id);
    ok(Hook != NULL, "%s: creating the %ls hook failed: %lu\n", What, Failure, GetLastError());
    Before = CsrssThreads(Session.Id);
    SignalStep(&Session, L"Go");
    ok(WaitReport(&Session, L'J', 1, &Creator), "%s: the owner wrote no report\n", What);
    CheckFirstFailure(&Creator, Error, What);
    if (Hook)
        CloseHandle(Hook);
    SignalStep(&Session, L"Retry");
    ok(WaitReport(&Session, L'J', 2, &Creator), "%s: the owner wrote no report after retrying\n", What);
    CheckRetry(&Creator, What);
    After = CsrssThreads(Session.Id);
    ok(Before != MAXULONG && After != MAXULONG, "%s: csrss threads %lu -> %lu\n", What, Before, After);
    if (*ThreadDelta < 0)
        *ThreadDelta = (LONG)(After - Before);
    else
        ok((LONG)(After - Before) == *ThreadDelta, "%s: csrss gained %ld threads, a clean start gains %ld\n", What,
           (LONG)(After - Before), *ThreadDelta);
    StopStationSession(Port, &Session);
}

static VOID
InFlightDetach(HANDLE Port, ULONG OwnSession)
{
    STATION_SESSION Session = { MAXULONG };
    STATION_REPORT Report;
    HANDLE Arrived = NULL, Release = NULL;

    if (!StartStationSession(Port, OwnSession, L'H', &Session))
    {
        skip("could not start a session running session_station.exe\n");
        StopStationSession(Port, &Session);
        return;
    }
    ok(WaitReport(&Session, L'H', 0, &Report), "the owner of session %lu wrote no report\n", Session.Id);
    ok(CreatePause(L"LiberNTStationPauseDesktopThread", Session.Id, &Arrived, &Release),
       "creating the desktop thread pause events failed: %lu\n", GetLastError());
    SignalStep(&Session, L"Go");
    ok(Arrived && WaitForSingleObject(Arrived, 20000) == WAIT_OBJECT_0, "the desktop thread never reached the pause\n");
    SignalStep(&Session, L"Dereg");
    ok(WaitOwnStep(&Session, L"SiblingDone", 20000), "the owner did not deregister during the startup\n");
    ClosePause(Arrived, Release);
    ok(WaitReport(&Session, L'H', 1, &Report), "the owner wrote no report after the detach\n");
    ok(Report.Registered && Report.Value[SV_DEREGISTERED], "registered %d deregistered %lu error %lu\n",
       Report.Registered, Report.Value[SV_DEREGISTERED], Report.Value[SV_DEREGISTER_ERROR]);
    ok(!Report.Value[SV_FIRST_CREATED] && Report.Value[SV_FIRST_ERROR] == ERROR_ACCESS_DENIED,
       "a startup the owner detached returned created %lu error %lu\n", Report.Value[SV_FIRST_CREATED],
       Report.Value[SV_FIRST_ERROR]);
    ok(!Report.Value[SV_FIRST_VISIBLE] && !Report.Value[SV_FIRST_SWITCH_EVENT],
       "after the in-flight detach visible %lu switch event %lu\n", Report.Value[SV_FIRST_VISIBLE],
       Report.Value[SV_FIRST_SWITCH_EVENT]);
    StopStationSession(Port, &Session);
}

static HANDLE
CreateSessionEvent(PCWSTR Prefix, ULONG SessionId)
{
    WCHAR Name[96];

    _snwprintf(Name, ARRAYSIZE(Name), L"Global\\%ls-%lu", Prefix, SessionId);
    Name[ARRAYSIZE(Name) - 1] = 0;
    return CreateEventW(NULL, TRUE, FALSE, Name);
}

/* A typed reference by name that makes no handle meets the gate in the caller's own session context */
static VOID
NameReferenceAcrossGate(HANDLE Port, ULONG OwnSession)
{
    STATION_SESSION Session = { MAXULONG };
    STATION_REPORT Creator, Opener;
    HANDLE ClassifyArrived = NULL, ClassifyRelease = NULL, Hook = NULL, Granted = NULL, Denied = NULL, Other = NULL;

    if (!StartStationSession(Port, OwnSession, L'K', &Session))
    {
        skip("could not start a session running session_station.exe\n");
        StopStationSession(Port, &Session);
        return;
    }
    ok(WaitReport(&Session, L'K', 0, &Creator), "the creator of session %lu wrote no report\n", Session.Id);
    Hook = CreateSessionEvent(L"LiberNTStationNameRef", Session.Id);
    Granted = CreateSessionEvent(L"LiberNTStationNameRefGranted", Session.Id);
    Denied = CreateSessionEvent(L"LiberNTStationNameRefDenied", Session.Id);
    Other = CreateSessionEvent(L"LiberNTStationNameRefOther", Session.Id);
    ok(Hook && Granted && Denied && Other &&
       CreatePause(L"LiberNTStationPauseClassify", Session.Id, &ClassifyArrived, &ClassifyRelease),
       "creating the name reference events failed: %lu\n", GetLastError());
    SignalStep(&Session, L"Go");
    ok(ClassifyArrived && WaitForSingleObject(ClassifyArrived, 20000) == WAIT_OBJECT_0,
       "creation never reached the classification pause\n");
    SignalStep(&Session, L"Open");
    ok(WaitReport(&Session, L'Q', 1, &Opener), "the opener wrote no report\n");
    ok(Denied && WaitForSingleObject(Denied, 0) == WAIT_OBJECT_0 && WaitForSingleObject(Granted, 0) == WAIT_TIMEOUT &&
       WaitForSingleObject(Other, 0) == WAIT_TIMEOUT,
       "a name-only reference to the classifying WinSta0 of session %lu was not denied\n", Session.Id);
    if (Denied) ResetEvent(Denied);
    ClosePause(ClassifyArrived, ClassifyRelease);
    ok(WaitReport(&Session, L'K', 1, &Creator), "the creator wrote no report after its rejection\n");
    SignalStep(&Session, L"After");
    ok(WaitReport(&Session, L'Q', 2, &Opener), "the opener wrote no second report\n");
    SignalStep(&Session, L"Retry");
    ok(WaitReport(&Session, L'K', 2, &Creator), "the creator wrote no report after retrying\n");
    CheckRetry(&Creator, "name reference");
    if (Granted) ResetEvent(Granted);
    if (Denied) ResetEvent(Denied);
    if (Other) ResetEvent(Other);
    SignalStep(&Session, L"Again");
    ok(WaitReport(&Session, L'Q', 3, &Opener), "the opener wrote no third report\n");
    ok(Opener.Value[SV_OPEN_AGAIN_ERROR] == ERROR_SUCCESS, "opening the ready WinSta0 failed: %lu\n",
       Opener.Value[SV_OPEN_AGAIN_ERROR]);
    ok(Granted && WaitForSingleObject(Granted, 0) == WAIT_OBJECT_0 && WaitForSingleObject(Denied, 0) == WAIT_TIMEOUT,
       "a name-only reference to the ready WinSta0 of session %lu was not granted\n", Session.Id);
    if (Hook) CloseHandle(Hook);
    if (Granted) CloseHandle(Granted);
    if (Denied) CloseHandle(Denied);
    if (Other) CloseHandle(Other);
    StopStationSession(Port, &Session);
}

static VOID
InheritCommit(HANDLE Port, ULONG OwnSession)
{
    STATION_SESSION Session = { MAXULONG };
    STATION_REPORT Report;

    if (!StartStationSession(Port, OwnSession, L'I', &Session))
    {
        skip("could not start a session running session_station.exe\n");
        StopStationSession(Port, &Session);
        return;
    }
    SignalStep(&Session, L"Go");
    ok(WaitReport(&Session, L'I', 1, &Report), "the owner of session %lu wrote no report\n", Session.Id);
    ok(Report.Value[SV_COMMIT_SETUP] == ERROR_SUCCESS, "setting up the inheriting children failed: %lu\n",
       Report.Value[SV_COMMIT_SETUP]);
    ok(Report.Value[SV_COMMIT_MOVED_SESSION] == 0, "the moved child is in session %lu\n",
       Report.Value[SV_COMMIT_MOVED_SESSION]);
    ok(Report.Value[SV_COMMIT_MOVED_STATION] == ERROR_INVALID_HANDLE,
       "the child moved out of session %lu kept its inherited station: %lu\n", Session.Id,
       Report.Value[SV_COMMIT_MOVED_STATION]);
    ok(Report.Value[SV_COMMIT_MOVED_DESKTOP] == ERROR_INVALID_HANDLE,
       "the child moved out of session %lu kept its inherited desktop: %lu\n", Session.Id,
       Report.Value[SV_COMMIT_MOVED_DESKTOP]);
    ok(Report.Value[SV_COMMIT_STAY_STATION] == ERROR_SUCCESS && Report.Value[SV_COMMIT_STAY_DESKTOP] == ERROR_SUCCESS,
       "the child kept in session %lu lost its inherited pair: station %lu desktop %lu\n", Session.Id,
       Report.Value[SV_COMMIT_STAY_STATION], Report.Value[SV_COMMIT_STAY_DESKTOP]);
    ok(Report.Value[SV_COMMIT_RUN_MOVED_STATION] == 0 && Report.Value[SV_COMMIT_RUN_MOVED_DESKTOP] == 0,
       "the first thread of a child moved out of session %lu saw its inherited pair: station %lu desktop %lu\n",
       Session.Id, Report.Value[SV_COMMIT_RUN_MOVED_STATION], Report.Value[SV_COMMIT_RUN_MOVED_DESKTOP]);
    ok(Report.Value[SV_COMMIT_RUN_STAY_STATION] == 1 && Report.Value[SV_COMMIT_RUN_STAY_DESKTOP] == 1,
       "the first thread of a child kept in session %lu did not see its inherited pair: station %lu desktop %lu\n",
       Session.Id, Report.Value[SV_COMMIT_RUN_STAY_STATION], Report.Value[SV_COMMIT_RUN_STAY_DESKTOP]);
    ok(Report.Value[SV_COMMIT_STAGED_FOUND] == 1, "the staged child of session %lu was not discoverable\n", Session.Id);
    ok(Report.Value[SV_COMMIT_STAGED_DUP] == ERROR_ACCESS_DENIED,
       "the table of a staged child in session %lu was reachable from another thread before its commit: %lu\n", Session.Id,
       Report.Value[SV_COMMIT_STAGED_DUP]);
    ok(Report.Value[SV_COMMIT_STAGED_THREAD] == ERROR_ACCESS_DENIED,
       "a thread was created into the staged child of session %lu before its commit: %lu\n", Session.Id,
       Report.Value[SV_COMMIT_STAGED_THREAD]);
    ok(Report.Value[SV_COMMIT_FAILED_CREATE] != ERROR_SUCCESS && Report.Value[SV_COMMIT_FAILED_CREATE] != MAXDWORD,
       "the staged creation failed at its commit in session %lu returned %lu\n", Session.Id,
       Report.Value[SV_COMMIT_FAILED_CREATE]);
    ok(Report.Value[SV_COMMIT_FAILED_CREATOR_COUNT] == 0 && Report.Value[SV_COMMIT_FAILED_CREATOR_DUP] == ERROR_ACCESS_DENIED,
       "the creator reached the table of its failed staged child in session %lu: %lu handles, duplicate %lu\n",
       Session.Id, Report.Value[SV_COMMIT_FAILED_CREATOR_COUNT], Report.Value[SV_COMMIT_FAILED_CREATOR_DUP]);
    ok(Report.Value[SV_COMMIT_FAILED_OTHER_COUNT] == 0 && Report.Value[SV_COMMIT_FAILED_OTHER_DUP] == ERROR_ACCESS_DENIED,
       "another thread reached the table of a failed staged child in session %lu: %lu handles, duplicate %lu\n",
       Session.Id, Report.Value[SV_COMMIT_FAILED_OTHER_COUNT], Report.Value[SV_COMMIT_FAILED_OTHER_DUP]);
    ok(Report.Value[SV_COMMIT_FAILED_GONE] == 1, "the failed staged child of session %lu outlived its last reference: %lu\n",
       Session.Id, Report.Value[SV_COMMIT_FAILED_GONE]);
    ok(Report.Value[SV_COMMIT_STAGED_AFTER] == ERROR_SUCCESS,
       "the committed child of session %lu lost its inherited station: %lu\n", Session.Id,
       Report.Value[SV_COMMIT_STAGED_AFTER]);
    ok(Report.Value[SV_COMMIT_RAW_MOVED] == 0,
       "the first thread of a child started unsuspended out of session %lu saw its inherited station: %lu\n",
       Session.Id, Report.Value[SV_COMMIT_RAW_MOVED]);
    ok(Report.Value[SV_COMMIT_RAW_STAY] == 1,
       "the first thread of a child started unsuspended in session %lu did not see its inherited station: %lu\n",
       Session.Id, Report.Value[SV_COMMIT_RAW_STAY]);
    StopStationSession(Port, &Session);
}

static BOOL
EventSignalled(HANDLE Event)
{
    return Event && WaitForSingleObject(Event, 0) == WAIT_OBJECT_0;
}

static VOID
AttachedParse(HANDLE Port, ULONG OwnSession)
{
    static const PCWSTR Rounds[] = { L"Open", L"Again" };
    STATION_SESSION Session = { MAXULONG };
    STATION_REPORT Report;
    HANDLE Probe, Denied, Leaked, Admitted, Refused;
    WCHAR Name[96];
    ULONG Round;

    if (!StartStationSession(Port, OwnSession, L'p', &Session))
    {
        skip("could not start a session running session_station.exe\n");
        StopStationSession(Port, &Session);
        return;
    }
    SignalStep(&Session, L"Go");
    ok(WaitReport(&Session, L'p', 1, &Report), "the owner of session %lu wrote no report\n", Session.Id);
    ok(Report.Value[SV_PARSE_SETUP] == ERROR_SUCCESS, "the owner of session %lu could not create its desktop: %lu\n",
       Session.Id, Report.Value[SV_PARSE_SETUP]);
    Denied = CreateSessionEvent(L"LiberNTParseAttachDenied", Session.Id);
    Leaked = CreateSessionEvent(L"LiberNTParseAttachLeaked", Session.Id);
    Admitted = CreateSessionEvent(L"LiberNTParseOwnerAdmitted", Session.Id);
    Refused = CreateSessionEvent(L"LiberNTParseOwnerRefused", Session.Id);
    _snwprintf(Name, ARRAYSIZE(Name), L"Global\\LiberNTParseAttachProbe-%lu", Session.Id);
    Name[ARRAYSIZE(Name) - 1] = 0;
    Probe = CreateEventW(NULL, FALSE, FALSE, Name);
    ok(Probe && Denied && Leaked && Admitted && Refused, "could not create the probe events of session %lu: %lu\n",
       Session.Id, GetLastError());
    for (Round = 0; Round < ARRAYSIZE(Rounds); Round++)
    {
        if (Denied) ResetEvent(Denied);
        if (Leaked) ResetEvent(Leaked);
        if (Admitted) ResetEvent(Admitted);
        if (Refused) ResetEvent(Refused);
        if (Probe) SetEvent(Probe);
        SignalStep(&Session, Rounds[Round]);
        ok(WaitReport(&Session, L'p', 2 + Round, &Report), "the owner of session %lu wrote no lookup report in round %lu\n",
           Session.Id, Round);
        ok(Probe && WaitForSingleObject(Probe, 0) == WAIT_TIMEOUT,
           "the probe of session %lu did not run in round %lu\n", Session.Id, Round);
        ok(EventSignalled(Denied),
           "a thread of session %lu attached to another process was not refused at the station Parse with no result and no "
           "window manager parse in round %lu\n", Session.Id, Round);
        ok(!EventSignalled(Leaked), "an attached lookup through the station of session %lu reached the window manager or "
           "returned an object in round %lu\n", Session.Id, Round);
        ok(EventSignalled(Admitted) && !EventSignalled(Refused),
           "the unattached owner lookup through the same station of session %lu was not admitted in round %lu\n", Session.Id,
           Round);
        ok(Report.Value[SV_PARSE_OWNER_OPEN] == ERROR_SUCCESS, "the owner of session %lu could not open its desktop in round "
           "%lu: %lu\n", Session.Id, Round, Report.Value[SV_PARSE_OWNER_OPEN]);
    }
    if (Probe) CloseHandle(Probe);
    if (Denied) CloseHandle(Denied);
    if (Leaked) CloseHandle(Leaked);
    if (Admitted) CloseHandle(Admitted);
    if (Refused) CloseHandle(Refused);
    StopStationSession(Port, &Session);
}

START_TEST(StationAttachedParse)
{
    HSWDEVICE Adapter;
    HANDLE Port = NULL, Enable;
    DWORD OwnSession = 0;
    NTSTATUS Status;

    ProcessIdToSessionId(GetCurrentProcessId(), &OwnSession);
    Enable = CreateEventW(NULL, TRUE, FALSE, L"Global\\LiberNTWin32RetireEnable");
    ok(Enable != NULL, "could not create the retirement enable event: %lu\n", GetLastError());
    Adapter = CreateRemoteAdapter();
    if (!Adapter)
    {
        skip("no remote display adapter for a new session\n");
        if (Enable) CloseHandle(Enable);
        return;
    }
    Status = SmConnectToSm(NULL, NULL, 0, &Port);
    ok(Status == STATUS_SUCCESS, "SmConnectToSm returned 0x%lx\n", Status);
    if (NT_SUCCESS(Status))
    {
        AttachedParse(Port, OwnSession);
        NtClose(Port);
    }
    SwDeviceClose(Adapter);
    if (Enable) CloseHandle(Enable);
}

START_TEST(StationInheritCommit)
{
    HSWDEVICE Adapter;
    HANDLE Port = NULL, Enable;
    DWORD OwnSession = 0;
    NTSTATUS Status;

    ProcessIdToSessionId(GetCurrentProcessId(), &OwnSession);
    Enable = CreateEventW(NULL, TRUE, FALSE, L"Global\\LiberNTWin32RetireEnable");
    ok(Enable != NULL, "could not create the retirement enable event: %lu\n", GetLastError());
    Adapter = CreateRemoteAdapter();
    if (!Adapter)
    {
        skip("no remote display adapter for a new session\n");
        if (Enable) CloseHandle(Enable);
        return;
    }
    Status = SmConnectToSm(NULL, NULL, 0, &Port);
    ok(Status == STATUS_SUCCESS, "SmConnectToSm returned 0x%lx\n", Status);
    if (NT_SUCCESS(Status))
    {
        InheritCommit(Port, OwnSession);
        NtClose(Port);
    }
    SwDeviceClose(Adapter);
    if (Enable) CloseHandle(Enable);
}

START_TEST(StationRoot)
{
    HSWDEVICE Adapter;
    HANDLE Port = NULL;
    DWORD OwnSession = 0;
    NTSTATUS Status;

    ProcessIdToSessionId(GetCurrentProcessId(), &OwnSession);
    Adapter = CreateRemoteAdapter();
    if (!Adapter)
    {
        skip("no remote display adapter for a new session\n");
        return;
    }
    Status = SmConnectToSm(NULL, NULL, 0, &Port);
    ok(Status == STATUS_SUCCESS, "SmConnectToSm returned 0x%lx\n", Status);
    if (NT_SUCCESS(Status))
    {
        LogonExitsWhileSiblingLives(Port, OwnSession);
        LogonClosesThenSessionEnds(Port, OwnSession);
        LeanLogonStop(Port, OwnSession, NULL);
        LeanLogonStop(Port, OwnSession, L"LiberNTStationSkipOwnerDetach");
        LeanLogonStop(Port, OwnSession, L"LiberNTStationKeepRoot");
        OwnerDeregisters(Port, OwnSession);
        OccupiedSlot(Port, OwnSession);
        EmptySlotUntrusted(Port, OwnSession);
        ActiveDesktopWithdrawn(Port, OwnSession);
        RetryAfterSetupFailure(Port, OwnSession);
        PublicationRace(Port, OwnSession);
        HeldOpener(Port, OwnSession, L'K', L"LiberNTStationPauseClassify", NULL, ERROR_ACCESS_DENIED,
                   "rejected non-owner");
        HeldOpener(Port, OwnSession, L'J', L"LiberNTStationPauseStartup", L"LiberNTStationFailSystemThread",
                   ERROR_RETRY, "startup failure");
        OpenerChargedThroughRollback(Port, OwnSession, L"LiberNTStationPauseDeny");
        OpenerChargedThroughRollback(Port, OwnSession, L"LiberNTStationPauseGate");
        DuplicateWhilePending(Port, OwnSession);
        InheritWhilePending(Port, OwnSession, FALSE);
        InheritWhilePending(Port, OwnSession, TRUE);
        EntryOrdering(Port, OwnSession);
        ReadinessExpiry(Port, OwnSession);
        DecisionOverlapsRejection(Port, OwnSession);
        NameReferenceAcrossGate(Port, OwnSession);
        {
            LONG ThreadDelta = -1;

            SetupFailureRetry(Port, OwnSession, L"LiberNTStationFailClassify", ERROR_NO_SYSTEM_RESOURCES,
                              "classification failure", &ThreadDelta);
            SetupFailureRetry(Port, OwnSession, L"LiberNTStationFailRit", ERROR_RETRY, "raw input thread failure",
                              &ThreadDelta);
        }
        InFlightDetach(Port, OwnSession);
        NtClose(Port);
    }
    SwDeviceClose(Adapter);
}
