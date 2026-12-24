/*
 * PROJECT:     LiberNT Audio Services
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Starts a listener for every capture endpoint with "Listen to this device"
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "audioservice.h"
#include "listen.h"

#include <stdio.h>

#define NDEBUG
#include <debug.h>

#define MAX_LISTENERS 16
#define CAPTURE_KEY L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\MMDevices\\Audio\\Capture"
#define LISTEN_PROPERTY L"{24dbb0fc-9311-4b3d-9cf0-18ff155639d4}"
#define NO_SESSION 0xFFFFFFFF

typedef struct _LISTENER
{
    WCHAR Endpoint[39];
    WCHAR Target[128];
    DWORD SessionId;
    BOOL Wanted;
    HANDLE Stop;
    HANDLE Process;
} LISTENER;

static LISTENER Listeners[MAX_LISTENERS];
static HANDLE ListenThread;
static HANDLE ListenStopEvent;
static HANDLE ListenChangedEvent;
static LONG ListenSerial;
static SRWLOCK ListenLock = SRWLOCK_INIT;

static VOID
StopListener(LISTENER *Listener)
{
    if (!Listener->Process)
        return;
    SetEvent(Listener->Stop);
    CloseHandle(Listener->Stop);
    CloseHandle(Listener->Process);
    ZeroMemory(Listener, sizeof(*Listener));
}

static HANDLE
OpenSessionToken(DWORD SessionId)
{
    HANDLE Own, Token = NULL;
    DWORD Error;

    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_DUPLICATE, &Own))
        return NULL;
    if (!DuplicateTokenEx(Own, TOKEN_ALL_ACCESS, NULL, SecurityImpersonation, TokenPrimary, &Token))
        Token = NULL;
    Error = GetLastError();
    CloseHandle(Own);
    if (Token && !SetTokenInformation(Token, TokenSessionId, &SessionId, sizeof(SessionId)))
    {
        Error = GetLastError();
        CloseHandle(Token);
        Token = NULL;
    }
    SetLastError(Error);
    return Token;
}

static VOID
StartListener(LISTENER *Listener, DWORD SessionId, PCWSTR Endpoint, PCWSTR Target)
{
    WCHAR CommandLine[MAX_PATH + 160], EventName[64], SystemDirectory[MAX_PATH];
    PROCESS_INFORMATION ProcessInfo;
    STARTUPINFOW StartupInfo;
    HANDLE Token;

    if (!GetSystemDirectoryW(SystemDirectory, ARRAYSIZE(SystemDirectory)))
        return;
    swprintf(EventName, ARRAYSIZE(EventName), L"Global\\LiberNT.AudioListen.%lu.%ld", GetCurrentProcessId(), InterlockedIncrement(&ListenSerial));
    Listener->Stop = CreateEventW(NULL, TRUE, FALSE, EventName);
    if (!Listener->Stop)
        return;
    swprintf(CommandLine, ARRAYSIZE(CommandLine), L"\"%s\\audiodg.exe\" listen %s %s %lu", SystemDirectory, EventName, Endpoint,
             GetCurrentProcessId());
    ZeroMemory(&StartupInfo, sizeof(StartupInfo));
    StartupInfo.cb = sizeof(StartupInfo);
    Token = OpenSessionToken(SessionId);
    if (!Token || !CreateProcessAsUserW(Token, NULL, CommandLine, NULL, NULL, FALSE, CREATE_NO_WINDOW, NULL, SystemDirectory, &StartupInfo,
                                        &ProcessInfo))
    {
        DPRINT1("Cannot start %S in session %lu: %lu\n", CommandLine, SessionId, GetLastError());
        if (Token)
            CloseHandle(Token);
        CloseHandle(Listener->Stop);
        Listener->Stop = NULL;
        return;
    }
    CloseHandle(Token);
    CloseHandle(ProcessInfo.hThread);
    Listener->Process = ProcessInfo.hProcess;
    Listener->SessionId = SessionId;
    lstrcpynW(Listener->Endpoint, Endpoint, ARRAYSIZE(Listener->Endpoint));
    lstrcpynW(Listener->Target, Target, ARRAYSIZE(Listener->Target));
    Listener->Wanted = TRUE;
}

/* The registry form of a VT_BOOL: the type, a one, and the value */
static BOOL
ReadBoolean(HKEY Properties, PCWSTR Name)
{
    DWORD Data[3], Size = sizeof(Data);

    return RegGetValueW(Properties, NULL, Name, RRF_RT_REG_BINARY, NULL, Data, &Size) == ERROR_SUCCESS && Size == sizeof(Data) &&
           LOWORD(Data[0]) == VT_BOOL && LOWORD(Data[2]) != 0;
}

static BOOL
WantsListener(HKEY Capture, PCWSTR Endpoint, PWSTR Target, DWORD TargetSize)
{
    WCHAR Path[64];
    SYSTEM_POWER_STATUS Power;
    DWORD State = 0, Size = sizeof(State);
    HKEY Properties;
    BOOL Wanted;

    Target[0] = UNICODE_NULL;
    if (RegGetValueW(Capture, Endpoint, L"DeviceState", RRF_RT_REG_DWORD, NULL, &State, &Size) || State != 1)
        return FALSE;
    swprintf(Path, ARRAYSIZE(Path), L"%s\\Properties", Endpoint);
    if (RegOpenKeyExW(Capture, Path, 0, KEY_QUERY_VALUE, &Properties))
        return FALSE;
    Wanted = ReadBoolean(Properties, LISTEN_PROPERTY L",1");
    if (Wanted && ReadBoolean(Properties, LISTEN_PROPERTY L",2") && GetSystemPowerStatus(&Power) && Power.ACLineStatus == 0)
        Wanted = FALSE;
    if (Wanted && RegGetValueW(Properties, NULL, LISTEN_PROPERTY L",0", RRF_RT_REG_SZ, NULL, Target, &TargetSize))
        Target[0] = UNICODE_NULL;
    RegCloseKey(Properties);
    return Wanted;
}

static VOID
UpdateListeners(HKEY Capture)
{
    WCHAR Endpoint[64], Target[128];
    DWORD Index, Slot, Length, SessionId = WTSGetActiveConsoleSessionId();
    LISTENER *Free, *Found;

    for (Slot = 0; Slot < MAX_LISTENERS; Slot++)
        Listeners[Slot].Wanted = FALSE;
    for (Index = 0; SessionId != NO_SESSION; Index++)
    {
        Length = ARRAYSIZE(Endpoint);
        if (RegEnumKeyExW(Capture, Index, Endpoint, &Length, NULL, NULL, NULL, NULL))
            break;
        if (Length != 38 || !WantsListener(Capture, Endpoint, Target, sizeof(Target)))
            continue;
        Free = Found = NULL;
        for (Slot = 0; Slot < MAX_LISTENERS; Slot++)
        {
            if (!Listeners[Slot].Process)
                Free = Free ? Free : &Listeners[Slot];
            else if (!lstrcmpiW(Listeners[Slot].Endpoint, Endpoint))
                Found = &Listeners[Slot];
        }
        if (Found && Found->SessionId == SessionId && !lstrcmpW(Found->Target, Target) &&
            WaitForSingleObject(Found->Process, 0) == WAIT_TIMEOUT)
        {
            Found->Wanted = TRUE;
            continue;
        }
        if (Found)
        {
            StopListener(Found);
            Free = Found;
        }
        if (Free)
            StartListener(Free, SessionId, Endpoint, Target);
    }
    for (Slot = 0; Slot < MAX_LISTENERS; Slot++)
    {
        if (!Listeners[Slot].Wanted)
            StopListener(&Listeners[Slot]);
    }
}

static DWORD WINAPI
ListenServer(PVOID Context)
{
    HANDLE Waits[2] = { ListenStopEvent, ListenChangedEvent };
    DWORD Slot;
    HKEY Capture;

    if (RegCreateKeyExW(HKEY_LOCAL_MACHINE, CAPTURE_KEY, 0, NULL, 0, KEY_READ | KEY_WOW64_64KEY, NULL, &Capture, NULL) &&
        RegOpenKeyExW(HKEY_LOCAL_MACHINE, CAPTURE_KEY, 0, KEY_READ | KEY_WOW64_64KEY, &Capture))
        return 0;
    do
    {
        /* First the notification, so that a change during the update is not lost */
        RegNotifyChangeKeyValue(Capture, TRUE, REG_NOTIFY_CHANGE_NAME | REG_NOTIFY_CHANGE_LAST_SET, ListenChangedEvent, TRUE);
        UpdateListeners(Capture);
    }
    while (WaitForMultipleObjects(ARRAYSIZE(Waits), Waits, FALSE, INFINITE) == WAIT_OBJECT_0 + 1);
    for (Slot = 0; Slot < MAX_LISTENERS; Slot++)
        StopListener(&Listeners[Slot]);
    RegCloseKey(Capture);
    return 0;
}

VOID
ListenUpdate(VOID)
{
    AcquireSRWLockShared(&ListenLock);
    if (ListenChangedEvent)
        SetEvent(ListenChangedEvent);
    ReleaseSRWLockShared(&ListenLock);
}

VOID
ListenStart(VOID)
{
    ListenStopEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
    ListenChangedEvent = CreateEventW(NULL, FALSE, FALSE, NULL);
    if (ListenStopEvent && ListenChangedEvent)
        ListenThread = CreateThread(NULL, 0, ListenServer, NULL, 0, NULL);
    if (!ListenThread)
        DPRINT1("Cannot follow the listen settings: %lu\n", GetLastError());
}

VOID
ListenStop(VOID)
{
    if (ListenThread)
    {
        SetEvent(ListenStopEvent);
        WaitForSingleObject(ListenThread, INFINITE);
        CloseHandle(ListenThread);
        ListenThread = NULL;
    }
    AcquireSRWLockExclusive(&ListenLock);
    if (ListenStopEvent)
        CloseHandle(ListenStopEvent);
    if (ListenChangedEvent)
        CloseHandle(ListenChangedEvent);
    ListenStopEvent = ListenChangedEvent = NULL;
    ReleaseSRWLockExclusive(&ListenLock);
}
