/*
 * PROJECT:     LiberNT Win32k subsystem
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Per-session USER state
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#pragma once

#define USER_DESKTOP_CLEANUP_NONE        0
#define USER_DESKTOP_CLEANUP_IN_PROGRESS 1
#define USER_DESKTOP_CLEANUP_COMPLETE    2

typedef struct _USER_SESSION
{
    struct _USER_SESSION *Next;
    ULONG SessionId;
    PEPROCESS CsrProcess;
    PVOID CsrApiPort;
    DWORD PendingSystemThreads;
    HANDLE LogonPid;
    HWND SasWindow;
    UNICODE_STRING WinStaDirName;
    HANDLE WinStaDir;
    struct _WINSTATION_OBJECT *InputWindowStation;
    HANDLE InputWindowStationHandle;
    PKEVENT DesktopSwitchEvent;
    HANDLE DesktopSwitchEventHandle;
    KSPIN_LOCK DesktopThreadLock;
    struct _THREADINFO *DesktopThread;
    KEVENT DesktopThreadStarted;
    LIST_ENTRY DesktopsToDestroy;
    struct _THREADINFO *ExitingDesktopThread;
    UCHAR DesktopCleanup;
    BOOLEAN Ending;
    BOOLEAN InteractiveEnded;
    KGUARDED_MUTEX StationAdmissionLock;
    KEVENT InteractiveStartupIdle;
    ULONGLONG StartingSince;
    struct _WINSTATION_OBJECT *StartingStation;
    PEPROCESS StartingCreator;
    struct _EX_WIN32_REGISTRY *Win32Registry;
} USER_SESSION, *PUSER_SESSION;

typedef struct _USER_INTERACTIVE_RELEASE
{
    struct _DESKTOP *InputDesktop;
    struct _WINSTATION_OBJECT *Station;
} USER_INTERACTIVE_RELEASE, *PUSER_INTERACTIVE_RELEASE;

extern PUSER_SESSION gpDisplaySession;
extern BOOLEAN gbConsoleSession;

PUSER_SESSION FASTCALL UserFindSession(ULONG SessionId);
PUSER_SESSION FASTCALL UserGetProcessSession(PEPROCESS Process);
PUSER_SESSION FASTCALL UserGetCurrentSession(VOID);
HWND FASTCALL UserGetSasWindow(VOID);
BOOL FASTCALL UserPostMessageToSas(UINT Msg, WPARAM wParam, LPARAM lParam);
NTSTATUS FASTCALL UserCreateSession(ULONG SessionId, PUSER_SESSION *Session);
VOID FASTCALL UserBeginSessionsEnd(VOID);
VOID FASTCALL UserReleaseSessions(VOID);
VOID FASTCALL FreeSessionImpl(VOID);
PUNICODE_STRING FASTCALL UserGetWinStaDirName(PEPROCESS Process);
struct _WINSTATION_OBJECT *FASTCALL UserGetInputWindowStation(PEPROCESS Process);
struct _WINSTATION_OBJECT *FASTCALL UserGetDisplayInputWindowStation(VOID);
BOOLEAN FASTCALL UserIsCsrProcess(PEPROCESS Process);
BOOLEAN FASTCALL UserIsLogonProcess(HANDLE ProcessId);
BOOLEAN FASTCALL UserIsDesktopThread(struct _THREADINFO *pti);
PUSER_SESSION FASTCALL UserGetDesktopThreadSession(struct _THREADINFO *pti);
struct _THREADINFO *FASTCALL UserGetDesktopThread(VOID);
VOID FASTCALL UserSetDesktopThread(PUSER_SESSION Session, struct _THREADINFO *pti);
VOID FASTCALL UserWakeDesktopThread(PUSER_SESSION Session);
VOID FASTCALL IntDetachInteractiveState(PUSER_SESSION Session, BOOLEAN End, PUSER_INTERACTIVE_RELEASE Release);
VOID FASTCALL UserReleaseInteractive(PUSER_INTERACTIVE_RELEASE Release);
#define USER_INTERACTIVE_STARTUP_BUDGET (5 * 10000000ULL)
NTSTATUS FASTCALL UserWaitForInteractiveStartup(PEPROCESS Process);
BOOLEAN FASTCALL UserDetachNextInteractive(PUSER_INTERACTIVE_RELEASE Release);
#if DBG
typedef struct _USER_TEST_PAUSE
{
    PKEVENT Arrived;
    PKEVENT Release;
} USER_TEST_PAUSE, *PUSER_TEST_PAUSE;
BOOLEAN FASTCALL UserTestStationHook(PCWSTR Prefix, ULONG SessionId);
BOOLEAN FASTCALL UserTestStationSignal(PCWSTR Prefix, ULONG SessionId, BOOLEAN Signal);
VOID FASTCALL UserTestSignalGlobal(PCWSTR Name);
BOOLEAN FASTCALL UserTestGlobalHook(PCWSTR Name);
extern PVOID gDbgRetireSurvivor;
BOOLEAN FASTCALL UserTestStationPausePrepare(PCWSTR Prefix, ULONG SessionId, PUSER_TEST_PAUSE Pause);
VOID FASTCALL UserTestStationPauseWait(PUSER_TEST_PAUSE Pause);
VOID FASTCALL UserTestStationPauseClose(PUSER_TEST_PAUSE Pause);
VOID FASTCALL UserTestStationPause(PCWSTR Prefix, ULONG SessionId);
VOID FASTCALL UserTestStationEntryPause(PEPROCESS Process);
#else
#define UserTestStationHook(Prefix, SessionId) FALSE
#define UserTestStationSignal(Prefix, SessionId, Signal) FALSE
#define UserTestStationPause(Prefix, SessionId) ((VOID)0)
#endif
VOID FASTCALL UserForEachSessionDesktop(PUSER_SESSION Session, VOID (FASTCALL *Callback)(struct _DESKTOP *Desktop));
