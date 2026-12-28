/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     WL_WM_SETUP_DONE clears LiveSystem, tears down a live SYSTEM compositor and
 *              re-registers full user hotkeys so WLX_SAS_TYPE_CTRL_ALT_DEL transitions
 *              STATE_INIT -> STATE_LOGGED_OFF -> WlxDisplaySASNotice instead of WlxLoggedOnSAS
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define timeval winlogon_timeval
#include "base/system/winlogon/sas.c"
#undef timeval

static PWLSESSION FakeWindowSession;
static int KillTimerCalls;
static int UnregisterWaitCalls;
static int TerminateCalls;
static int WaitCalls;
static int CloseHandleCalls;
static int UnregCad, UnregTaskMan, UnregWinL;
static int RegCad, RegTaskMan, RegWinL;
static BOOL CadRegistered, TaskManRegistered, WinLRegistered;
static int StartRemoteCalls;
static int SwitchWinlogonCalls;
static int PostedSasCount;
static DWORD PostedSasType;
static int LoggedOnSasCalls;
static int DisplaySasNoticeCalls;
static int RemoveStatusCalls;

int ros_dbg_log(enum __wine_debug_class cls, struct __wine_debug_channel *ch, const char *file, const char *func,
                const int line, const char *format, ...)
{
    return 0;
}

LONG_PTR WINAPI GetWindowLongPtrA(HWND hWnd, int nIndex)
{
    return (LONG_PTR)FakeWindowSession;
}

LONG_PTR WINAPI GetWindowLongPtrW(HWND hWnd, int nIndex)
{
    return (LONG_PTR)FakeWindowSession;
}

BOOL WINAPI KillTimer(HWND hWnd, UINT_PTR uIDEvent)
{
    if (uIDEvent == WL_TIMER_COMPOSITOR)
        KillTimerCalls++;
    return TRUE;
}

VOID StopDesktopCompositorWatch(PWLSESSION Session)
{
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

BOOL WINAPI UnregisterWaitEx(HANDLE WaitHandle, HANDLE CompletionEvent)
{
    UnregisterWaitCalls++;
    return TRUE;
}

BOOL WINAPI TerminateProcess(HANDLE hProcess, UINT uExitCode)
{
    TerminateCalls++;
    return TRUE;
}

DWORD WINAPI WaitForSingleObject(HANDLE hHandle, DWORD dwMilliseconds)
{
    WaitCalls++;
    return WAIT_OBJECT_0;
}

BOOL WINAPI CloseHandle(HANDLE hObject)
{
    CloseHandleCalls++;
    return TRUE;
}

BOOL WINAPI RegisterHotKey(HWND hWnd, int id, UINT fsModifiers, UINT vk)
{
    if (id == IDHK_CTRL_ALT_DEL)
    {
        if (CadRegistered)
            return FALSE;
        CadRegistered = TRUE;
        RegCad++;
        return TRUE;
    }
    if (id == IDHK_CTRL_SHIFT_ESC)
    {
        if (TaskManRegistered)
            return FALSE;
        TaskManRegistered = TRUE;
        RegTaskMan++;
        return TRUE;
    }
    if (id == IDHK_WIN_L)
    {
        if (WinLRegistered)
            return FALSE;
        WinLRegistered = TRUE;
        RegWinL++;
        return TRUE;
    }
    return FALSE;
}

BOOL WINAPI UnregisterHotKey(HWND hWnd, int id)
{
    if (id == IDHK_CTRL_ALT_DEL)
    {
        CadRegistered = FALSE;
        UnregCad++;
        return TRUE;
    }
    if (id == IDHK_CTRL_SHIFT_ESC)
    {
        TaskManRegistered = FALSE;
        UnregTaskMan++;
        return TRUE;
    }
    if (id == IDHK_WIN_L)
    {
        WinLRegistered = FALSE;
        UnregWinL++;
        return TRUE;
    }
    return FALSE;
}

BOOL StartRemoteConsole(PWLSESSION Session)
{
    StartRemoteCalls++;
    return TRUE;
}

BOOL WINAPI SwitchDesktop(HDESK hDesktop)
{
    if (FakeWindowSession && hDesktop == FakeWindowSession->WinlogonDesktop)
        SwitchWinlogonCalls++;
    return TRUE;
}

BOOL WINAPI PostMessageW(HWND hWnd, UINT Msg, WPARAM wParam, LPARAM lParam)
{
    if (Msg == WLX_WM_SAS)
    {
        PostedSasCount++;
        PostedSasType = (DWORD)wParam;
    }
    return TRUE;
}

BOOL RemoveStatusMessage(PWLSESSION Session)
{
    RemoveStatusCalls++;
    return TRUE;
}

static INT WINAPI FakeWlxLoggedOnSAS(PVOID Context, DWORD SasType, PVOID Reserved)
{
    LoggedOnSasCalls++;
    return WLX_SAS_ACTION_NONE;
}

static VOID WINAPI FakeWlxDisplaySASNotice(PVOID Context)
{
    DisplaySasNoticeCalls++;
}

static unsigned Checks, Failures;

#define CHECK(e, What) do { Checks++; if (!(e)) { Failures++; printf("FAIL: %s\n", What); } } while (0)

static void ResetCounters(void)
{
    KillTimerCalls = UnregisterWaitCalls = TerminateCalls = WaitCalls = CloseHandleCalls = 0;
    UnregCad = UnregTaskMan = UnregWinL = 0;
    RegCad = RegTaskMan = RegWinL = 0;
    CadRegistered = TaskManRegistered = WinLRegistered = FALSE;
    StartRemoteCalls = SwitchWinlogonCalls = PostedSasCount = 0;
    PostedSasType = 0;
    LoggedOnSasCalls = DisplaySasNoticeCalls = RemoveStatusCalls = 0;
}

int main(void)
{
    WLSESSION Session;

    /* Case 1: LiveSystem was TRUE (e.g. MININT boot with preinstall setup finishing) */
    ResetCounters();
    memset(&Session, 0, sizeof(Session));
    Session.LogonState = STATE_INIT;
    Session.LiveSystem = TRUE;
    Session.DwmProcess = (HANDLE)(ULONG_PTR)0x1234;
    Session.DwmWait = (HANDLE)(ULONG_PTR)0x5678;
    Session.DwmGeneration = 3;
    Session.WinlogonDesktop = (HDESK)(ULONG_PTR)0x2001;
    Session.ApplicationDesktop = (HDESK)(ULONG_PTR)0x2002;
    Session.Gina.Functions.WlxLoggedOnSAS = FakeWlxLoggedOnSAS;
    Session.Gina.Functions.WlxDisplaySASNotice = FakeWlxDisplaySASNotice;
    FakeWindowSession = &Session;

    /* Simulate live-mode hotkeys registered during WM_CREATE (no Win+L) */
    RegisterHotKeys(&Session, (HWND)(ULONG_PTR)0x100);
    CHECK(CadRegistered && TaskManRegistered && !WinLRegistered, "live mode registers CAD + TaskMan without Win+L");

    SASWindowProc((HWND)(ULONG_PTR)0x100, WL_WM_SETUP_DONE, 0, 0);
    CHECK(!Session.LiveSystem, "WL_WM_SETUP_DONE clears LiveSystem");
    CHECK(KillTimerCalls == 1, "WL_WM_SETUP_DONE cancels DWM restart timer");
    CHECK(UnregisterWaitCalls == 1 && Session.DwmWait == NULL, "WL_WM_SETUP_DONE unregisters DWM wait");
    CHECK(TerminateCalls == 1 && WaitCalls == 1 && CloseHandleCalls == 1 && Session.DwmProcess == NULL,
          "WL_WM_SETUP_DONE terminates and closes SYSTEM DWM process");
    CHECK(Session.DwmGeneration == 4, "WL_WM_SETUP_DONE advances DWM generation");
    CHECK(UnregCad == 1 && UnregTaskMan == 1, "WL_WM_SETUP_DONE unregisters live hotkeys");
    CHECK(CadRegistered && TaskManRegistered && WinLRegistered, "WL_WM_SETUP_DONE re-registers CAD, TaskMan, and Win+L");
    CHECK(StartRemoteCalls == 1 && SwitchWinlogonCalls == 1, "WL_WM_SETUP_DONE starts remote console and switches desktop");
    CHECK(PostedSasCount == 1 && PostedSasType == WLX_SAS_TYPE_CTRL_ALT_DEL, "WL_WM_SETUP_DONE posts CTRL_ALT_DEL SAS");

    /* Dispatch the posted SAS and verify STATE_INIT -> STATE_LOGGED_OFF -> WlxDisplaySASNotice */
    SASWindowProc((HWND)(ULONG_PTR)0x100, WLX_WM_SAS, PostedSasType, 0);
    CHECK(Session.LogonState == STATE_LOGGED_OFF, "SAS transitions STATE_INIT to STATE_LOGGED_OFF");
    CHECK(LoggedOnSasCalls == 0, "WlxLoggedOnSAS must NOT be called after WL_WM_SETUP_DONE");
    CHECK(DisplaySasNoticeCalls == 1, "WlxDisplaySASNotice must be called to start AutoAdminLogon / sign-in");

    /* Case 2: Normal preinstall boot (LiveSystem already FALSE) */
    ResetCounters();
    memset(&Session, 0, sizeof(Session));
    Session.LogonState = STATE_INIT;
    Session.LiveSystem = FALSE;
    Session.WinlogonDesktop = (HDESK)(ULONG_PTR)0x2001;
    Session.ApplicationDesktop = (HDESK)(ULONG_PTR)0x2002;
    Session.Gina.Functions.WlxLoggedOnSAS = FakeWlxLoggedOnSAS;
    Session.Gina.Functions.WlxDisplaySASNotice = FakeWlxDisplaySASNotice;
    FakeWindowSession = &Session;

    SASWindowProc((HWND)(ULONG_PTR)0x100, WL_WM_SETUP_DONE, 0, 0);
    CHECK(KillTimerCalls == 0 && TerminateCalls == 0 && UnregCad == 0, "non-live path skips live teardown");
    CHECK(CadRegistered && TaskManRegistered && WinLRegistered, "non-live path registers all hotkeys");
    SASWindowProc((HWND)(ULONG_PTR)0x100, WLX_WM_SAS, PostedSasType, 0);
    CHECK(Session.LogonState == STATE_LOGGED_OFF && DisplaySasNoticeCalls == 1 && LoggedOnSasCalls == 0,
          "non-live path transitions cleanly to WlxDisplaySASNotice");

    printf("%u checks, %u failures\n", Checks, Failures);
    return Failures != 0;
}
