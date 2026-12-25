/*
 * PROJECT:     LiberNT Winlogon
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Starts the desktop compositor of a session and watches for its exit
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "winlogon.h"

#include <ndk/setypes.h>
#include <userenv.h>

typedef struct _COMPOSITOR_START
{
    LONG References;
    LONG Finished;
    HANDLE Process;
    HANDLE Token;
    PVOID Environment;
    HWND Window;
    WCHAR Path[MAX_PATH];
} COMPOSITOR_START, *PCOMPOSITOR_START;

static BOOL
IsConsoleBoot(VOID)
{
    PWSTR Options = NULL;
    PWSTR Option;
    PWSTR Next;
    DWORD Size = 0;
    DWORD Type;
    HKEY hKey;
    BOOL Console = FALSE;

    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, L"SYSTEM\\CurrentControlSet\\Control", 0, KEY_QUERY_VALUE, &hKey) != ERROR_SUCCESS)
        return FALSE;
    if (RegQueryValueExW(hKey, L"SystemStartOptions", NULL, &Type, NULL, &Size) == ERROR_SUCCESS && Type == REG_SZ)
        Options = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, Size + sizeof(WCHAR));
    if (Options != NULL && RegQueryValueExW(hKey, L"SystemStartOptions", NULL, &Type, (LPBYTE)Options, &Size) != ERROR_SUCCESS)
        Options[0] = UNICODE_NULL;
    RegCloseKey(hKey);
    for (Option = Options; Option != NULL && !Console; Option = Next)
    {
        Next = wcschr(Option, L' ');
        if (Next != NULL)
            *Next++ = UNICODE_NULL;
        Console = _wcsicmp(Option, L"CONSOLE") == 0;
    }
    HeapFree(GetProcessHeap(), 0, Options);
    return Console;
}

static VOID
ReleaseCompositorStart(
    _In_ PCOMPOSITOR_START Start)
{
    LONG References = InterlockedDecrement(&Start->References);

    ASSERT(References >= 0);
    if (References != 0)
        return;
    if (Start->Process != NULL)
    {
        /* The session it was meant for ended while the process was being created */
        TerminateProcess(Start->Process, ERROR_CANCELLED);
        CloseHandle(Start->Process);
    }
    if (Start->Token != NULL)
        CloseHandle(Start->Token);
    if (Start->Environment != NULL)
        DestroyEnvironmentBlock(Start->Environment);
    HeapFree(GetProcessHeap(), 0, Start);
}

static PCOMPOSITOR_START
PrepareCompositorStart(
    _In_ PWLSESSION Session)
{
    PCOMPOSITOR_START Start;
    UINT Length;

    Start = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*Start));
    if (Start == NULL)
        return NULL;
    Start->References = 1;
    Length = GetSystemDirectoryW(Start->Path, ARRAYSIZE(Start->Path));
    if (Length == 0 || Length >= ARRAYSIZE(Start->Path) ||
        FAILED(StringCchCatW(Start->Path, ARRAYSIZE(Start->Path), L"\\dwm.exe")))
    {
        ERR("WL: Failed to build the desktop compositor path\n");
        ReleaseCompositorStart(Start);
        return NULL;
    }
    if (!CreateEnvironmentBlock(&Start->Environment, Session->UserToken, TRUE))
    {
        ERR("WL: CreateEnvironmentBlock() failed with error %lu\n", GetLastError());
        Start->Environment = NULL;
        ReleaseCompositorStart(Start);
        return NULL;
    }
    /* TODO: run the compositor under its own Window Manager account instead of the user's token */
    if (Session->UserToken != NULL &&
        !DuplicateTokenEx(Session->UserToken, MAXIMUM_ALLOWED, NULL, SecurityImpersonation, TokenPrimary, &Start->Token))
    {
        ERR("WL: DuplicateTokenEx() failed with error %lu\n", GetLastError());
        Start->Token = NULL;
        ReleaseCompositorStart(Start);
        return NULL;
    }
    Start->Window = Session->SASWindow;
    return Start;
}

static DWORD WINAPI
CreateCompositorProcess(
    _In_ PVOID Context)
{
    PCOMPOSITOR_START Start = Context;
    STARTUPINFOW StartupInfo;
    PROCESS_INFORMATION ProcessInformation;
    BOOLEAN Old;
    BOOL Created;

    ZeroMemory(&ProcessInformation, sizeof(ProcessInformation));
    ZeroMemory(&StartupInfo, sizeof(StartupInfo));
    StartupInfo.cb = sizeof(StartupInfo);
    StartupInfo.lpDesktop = L"WinSta0\\Default";
    if (Start->Token == NULL)
    {
        /* The live system's shell runs without a signed-in user, so its compositor runs as the system too */
        Created = CreateProcessW(Start->Path,
                                 NULL,
                                 NULL,
                                 NULL,
                                 FALSE,
                                 CREATE_UNICODE_ENVIRONMENT,
                                 Start->Environment,
                                 NULL,
                                 &StartupInfo,
                                 &ProcessInformation);
    }
    else
    {
        RtlAdjustPrivilege(SE_ASSIGNPRIMARYTOKEN_PRIVILEGE, TRUE, FALSE, &Old);
        Created = CreateProcessAsUserW(Start->Token,
                                       Start->Path,
                                       NULL,
                                       NULL,
                                       NULL,
                                       FALSE,
                                       CREATE_UNICODE_ENVIRONMENT,
                                       Start->Environment,
                                       NULL,
                                       &StartupInfo,
                                       &ProcessInformation);
    }
    if (Created)
    {
        CloseHandle(ProcessInformation.hThread);
    }
    else
    {
        ERR("WL: Failed to start the desktop compositor %s (error %lu)\n", debugstr_w(Start->Path), GetLastError());
        ProcessInformation.hProcess = NULL;
    }
    Start->Process = ProcessInformation.hProcess;
    WriteRelease(&Start->Finished, TRUE);
    /* The session's timer finds the process if the message is lost */
    if (!PostMessageW(Start->Window, WL_WM_DWM_STARTED, 0, 0))
        ERR("WL: Failed to report the desktop compositor (error %lu)\n", GetLastError());
    ReleaseCompositorStart(Start);
    return 0;
}

static VOID CALLBACK
DesktopCompositorExited(
    _In_ PVOID Context,
    _In_ BOOLEAN TimedOut)
{
    UNREFERENCED_PARAMETER(TimedOut);
    ASSERT(WLSession != NULL);
    PostMessageW(WLSession->SASWindow, WL_WM_DWM_EXITED, (WPARAM)Context, 0);
}

VOID
DesktopCompositorStarted(
    _Inout_ PWLSESSION Session)
{
    PCOMPOSITOR_START Start = Session->DwmStart;

    if (Start == NULL || !ReadAcquire(&Start->Finished))
        return;
    ASSERT(Session->DwmProcess == NULL);
    ASSERT(Session->DwmWait == NULL);
    KillTimer(Session->SASWindow, WL_TIMER_COMPOSITOR);
    Session->DwmStart = NULL;
    Session->DwmProcess = Start->Process;
    Start->Process = NULL;
    ReleaseCompositorStart(Start);
    if (Session->DwmProcess == NULL)
        return;
    if (!RegisterWaitForSingleObject(&Session->DwmWait,
                                     Session->DwmProcess,
                                     DesktopCompositorExited,
                                     (PVOID)(ULONG_PTR)Session->DwmGeneration,
                                     INFINITE,
                                     WT_EXECUTEONLYONCE))
    {
        ERR("WL: Failed to watch the desktop compositor (error %lu)\n", GetLastError());
        Session->DwmWait = NULL;
    }
}

VOID
StopDesktopCompositorWatch(
    _Inout_ PWLSESSION Session)
{
    ASSERT(Session->DwmStart == NULL || Session->DwmProcess == NULL);
    if (Session->DwmStart != NULL)
    {
        KillTimer(Session->SASWindow, WL_TIMER_COMPOSITOR);
        ReleaseCompositorStart(Session->DwmStart);
        Session->DwmStart = NULL;
    }
    if (Session->DwmWait != NULL)
    {
        UnregisterWaitEx(Session->DwmWait, INVALID_HANDLE_VALUE);
        Session->DwmWait = NULL;
    }
    if (Session->DwmProcess != NULL)
    {
        CloseHandle(Session->DwmProcess);
        Session->DwmProcess = NULL;
    }
    Session->DwmGeneration++;
}

VOID
DesktopCompositorEnded(
    _Inout_ PWLSESSION Session,
    _In_ ULONG Generation)
{
    DWORD ExitCode = 0;

    if (Generation != Session->DwmGeneration || Session->DwmProcess == NULL)
        return;
    if (!GetExitCodeProcess(Session->DwmProcess, &ExitCode))
        ERR("WL: Failed to read the desktop compositor's exit code (error %lu)\n", GetLastError());
    StopDesktopCompositorWatch(Session);
    WARN("WL: The desktop compositor has exited with code 0x%lx\n", ExitCode);
    /* TODO: start it again when the display can be composed later */
    if (ExitCode == (DWORD)DWM_E_COMPOSITIONDISABLED)
        return;
    /* TODO: INFO_NEEDED: the Windows limit on repeated compositor restarts */
    if (Session->LogonState != STATE_LOGGED_OFF && Session->LogonState != STATE_LOGGED_OFF_SAS)
        SetTimer(Session->SASWindow, WL_TIMER_COMPOSITOR, 1000, NULL);
}

static VOID
WatchCompositorStart(
    _In_ PWLSESSION Session)
{
    ASSERT(Session->DwmStart != NULL);
    if (!SetTimer(Session->SASWindow, WL_TIMER_COMPOSITOR, 1000, NULL))
        ERR("WL: Failed to watch the desktop compositor's start (error %lu)\n", GetLastError());
}

VOID
RestartDesktopCompositor(
    _Inout_ PWLSESSION Session)
{
    PCOMPOSITOR_START Start;

    if (Session->UserToken == NULL && !Session->LiveSystem)
        return;
    DesktopCompositorStarted(Session);
    if (Session->DwmStart != NULL)
    {
        WatchCompositorStart(Session);
        return;
    }
    if (Session->DwmProcess != NULL)
        return;
    ASSERT(Session->DwmWait == NULL);
    if (IsConsoleBoot())
        return;
    Start = PrepareCompositorStart(Session);
    if (Start == NULL)
        return;
    Start->References = 2;
    /* Creating a process waits for every driver that watches process creation */
    if (!QueueUserWorkItem(CreateCompositorProcess, Start, WT_EXECUTELONGFUNCTION))
    {
        ERR("WL: Failed to queue the desktop compositor's start (error %lu)\n", GetLastError());
        Start->References = 1;
        ReleaseCompositorStart(Start);
        return;
    }
    Session->DwmStart = Start;
    WatchCompositorStart(Session);
}
