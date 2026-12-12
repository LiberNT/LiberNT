/*
 * PROJECT:         ReactOS api tests
 * LICENSE:         GPL - See COPYING in the top level directory
 * PURPOSE:         Test for desktop objects
 * PROGRAMMERS:     Giannis Adamopoulos
 *                  Thomas Faber
 */

#include "precomp.h"

#include <ndk/obfuncs.h>

struct test_info {
    WCHAR* ExpectedWinsta;
    WCHAR* ExpectedDesktp;
};

static struct test_info TestResults[] =
{
    {L"WinSta0",L"Default"},
    {L"WinSta0",L"Default"},
    {NULL, NULL},
    {NULL, NULL},
    {L"WinSta0",L"Default"},
    {NULL, NULL},
    {NULL, NULL},
    {NULL, NULL},
    {NULL, NULL},
    {L"WinSta0",L"Default"},
    {NULL, NULL},
    {NULL, NULL},
    {NULL, NULL},
    {L"TestWinsta", L"TestDesktop"},
    {NULL, NULL},
    {L"WinSta0",L"Default"},
    {NULL, NULL}
};

static BOOL IsLocalSystem(void)
{
    BYTE Buffer[sizeof(TOKEN_USER) + SECURITY_MAX_SID_SIZE];
    HANDLE hToken;
    DWORD Length;
    BOOL Ret;

    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &hToken))
        return FALSE;
    Ret = GetTokenInformation(hToken, TokenUser, Buffer, sizeof(Buffer), &Length) &&
          IsWellKnownSid(((PTOKEN_USER)Buffer)->User.Sid, WinLocalSystemSid);
    CloseHandle(hToken);
    return Ret;
}

void do_InitialDesktop_child(int i)
{
    HDESK hdesktop;
    HWINSTA hwinsta;
    WCHAR buffer[100];
    DWORD size;
    BOOL ret;

    if (i == 1 && IsLocalSystem())
        TestResults[i].ExpectedWinsta = L"Service-0x0-3e7$";

    if (TestResults[i].ExpectedWinsta == NULL)
        ok(FALSE, "%d: Process should have failed to initialize\n", i);

    IsGUIThread(TRUE);

    hdesktop = GetThreadDesktop(GetCurrentThreadId());
    hwinsta = GetProcessWindowStation();

    ret = GetUserObjectInformationW( hwinsta, UOI_NAME, buffer, sizeof(buffer), &size );
    ok(ret == TRUE, "ret = %d\n", ret);
    if (TestResults[i].ExpectedWinsta)
        ok(wcscmp(buffer, TestResults[i].ExpectedWinsta) == 0, "%d: Wrong winsta %S instead of %S\n", i, buffer, TestResults[i].ExpectedWinsta);
    trace("%d: We run on winstation %S\n", i, buffer);

    ret = GetUserObjectInformationW( hdesktop, UOI_NAME, buffer, sizeof(buffer), &size );
    ok(ret == TRUE, "ret = %d\n", ret);
    if (TestResults[i].ExpectedDesktp)
        ok(wcscmp(buffer, TestResults[i].ExpectedDesktp) == 0, "%d: Wrong desktop %S instead of %S\n", i, buffer, TestResults[i].ExpectedDesktp);
    trace("%d: We run on desktop %S\n", i, buffer);
}

void test_CreateProcessWithDesktop(int i, char *argv0, char* Desktop, DWORD expectedExitCode)
{
    STARTUPINFOA startup;
    char path[MAX_PATH];
    BOOL ret;
    DWORD ExitCode;
    PROCESS_INFORMATION pi;

    memset( &startup, 0, sizeof(startup) );
    startup.cb = sizeof(startup);
    startup.dwFlags = STARTF_USESHOWWINDOW;
    startup.wShowWindow = SW_SHOWNORMAL;
    startup.lpDesktop = Desktop;

    sprintf( path, "%s desktop %u", argv0, i );
    ret = CreateProcessA( NULL, path, NULL, NULL, TRUE, 0, NULL, NULL, &startup, &pi );
    ok( ret, "%d: CreateProcess '%s' failed err %d.\n", i, path, (int)GetLastError() );
    WaitForSingleObject (pi.hProcess, INFINITE);
    ret = GetExitCodeProcess(pi.hProcess, &ExitCode);
    ok(ret > 0 , "%d: GetExitCodeProcess failed\n", i);

    /* the exit code varies from version to version */
    /* xp returns error 128 and 7 returns STATUS_DLL_INIT_FAILED */
    if (ExitCode == 128) ExitCode = STATUS_DLL_INIT_FAILED;

    ok(ExitCode == expectedExitCode, "%d: expected error 0x%x in child process got 0x%x\n", i, (int)expectedExitCode, (int)ExitCode);

    CloseHandle(pi.hProcess);
}

HWINSTA CreateInheritableWinsta(WCHAR* name, ACCESS_MASK dwDesiredAccess, BOOL inheritable, DWORD *error)
{
    HWINSTA hwinsta;
    SECURITY_ATTRIBUTES sa;
    sa.nLength = sizeof(sa);
    sa.lpSecurityDescriptor = NULL;
    sa.bInheritHandle = inheritable;
    SetLastError(0xfeedf00d);
    hwinsta = CreateWindowStationW(name, 0, dwDesiredAccess, &sa);
    *error = GetLastError();
    return hwinsta;
}

HDESK CreateInheritableDesktop(WCHAR* name, ACCESS_MASK dwDesiredAccess, BOOL inheritable, DWORD *error)
{
    HDESK hdesk;
    SECURITY_ATTRIBUTES sa;
    sa.nLength = sizeof(sa);
    sa.lpSecurityDescriptor = NULL;
    sa.bInheritHandle = inheritable;
    SetLastError(0xfeedf00d);
    hdesk = CreateDesktopW(name, NULL, NULL, 0, dwDesiredAccess, &sa);
    *error = GetLastError();
    return hdesk;
}

void Test_InitialDesktop(char *argv0)
{
    HWINSTA hwinsta = NULL, hwinstaInitial;
    HDESK hdesktop = NULL;
    BOOL ret;
    DWORD error;

    hwinstaInitial = GetProcessWindowStation();

    /* Use the default (interactive) window station */
    test_CreateProcessWithDesktop(0, argv0, NULL, 0);
    test_CreateProcessWithDesktop(1, argv0, "Default", 0);
    test_CreateProcessWithDesktop(2, argv0, "WinSta0\\", STATUS_DLL_INIT_FAILED);
    test_CreateProcessWithDesktop(3, argv0, "\\Default", STATUS_DLL_INIT_FAILED);
    test_CreateProcessWithDesktop(4, argv0, "WinSta0\\Default", 0);
    test_CreateProcessWithDesktop(5, argv0, "Winlogon", STATUS_DLL_INIT_FAILED);
    test_CreateProcessWithDesktop(6, argv0, "WinSta0/Default", STATUS_DLL_INIT_FAILED);
    test_CreateProcessWithDesktop(7, argv0, "NonExistantDesktop", STATUS_DLL_INIT_FAILED);
    test_CreateProcessWithDesktop(8, argv0, "NonExistantWinsta\\NonExistantDesktop", STATUS_DLL_INIT_FAILED);

    /* Test on an (non-interactive) window station */
    hwinsta = CreateInheritableWinsta(L"TestWinsta", WINSTA_ALL_ACCESS, TRUE, &error);
    ok(hwinsta != NULL && error == NO_ERROR, "CreateWindowStation failed, got 0x%p, 0x%lx\n", hwinsta, error);
    ret = SetProcessWindowStation(hwinsta);
    ok(ret != FALSE, "SetProcessWindowStation failed\n");
    hdesktop = CreateInheritableDesktop(L"TestDesktop", DESKTOP_ALL_ACCESS, TRUE, &error);
    ok(hdesktop != NULL && error == 0xfeedf00d, "CreateDesktop failed, got 0x%p, 0x%lx\n", hdesktop, error);

    test_CreateProcessWithDesktop(9, argv0, NULL, 0);
    test_CreateProcessWithDesktop(10, argv0, "TestDesktop", STATUS_DLL_INIT_FAILED);
    test_CreateProcessWithDesktop(11, argv0, "TestWinsta\\", STATUS_DLL_INIT_FAILED);
    test_CreateProcessWithDesktop(12, argv0, "\\TestDesktop", STATUS_DLL_INIT_FAILED);
    test_CreateProcessWithDesktop(13, argv0, "TestWinsta\\TestDesktop", 0);
    test_CreateProcessWithDesktop(14, argv0, "NonExistantWinsta\\NonExistantDesktop", STATUS_DLL_INIT_FAILED);

    ret = SetProcessWindowStation(hwinstaInitial);
    ok(ret != FALSE, "SetProcessWindowStation failed\n");

    ret = CloseDesktop(hdesktop);
    ok(ret != FALSE, "CloseDesktop failed\n");

    ret = CloseWindowStation(hwinsta);
    ok(ret != FALSE, "CloseWindowStation failed\n");

#if 0
    /* Test on an non-interactive Service-0xXXXX-YYYY$ window station */
    hwinsta = CreateInheritableWinsta(NULL, WINSTA_ALL_ACCESS, TRUE, &error);
    ok(hwinsta != NULL && error == NO_ERROR, "CreateWindowStation failed, got 0x%p, 0x%lx\n", hwinsta, error);
    ret = SetProcessWindowStation(hwinsta);
    ok(ret != FALSE, "SetProcessWindowStation failed\n");
    hdesktop = CreateInheritableDesktop(L"TestDesktop", DESKTOP_ALL_ACCESS, TRUE, &error);
    ok(hdesktop != NULL && error == 0xfeedf00d, "CreateDesktop failed, got 0x%p, 0x%lx\n", hdesktop, error);

    test_CreateProcessWithDesktop(15, argv0, NULL, 0);
    test_CreateProcessWithDesktop(16, "TestDesktop", NULL, 0 /*ERROR_ACCESS_DENIED*/);

    ret = SetProcessWindowStation(hwinstaInitial);
    ok(ret != FALSE, "SetProcessWindowStation failed\n");

    ret = CloseDesktop(hdesktop);
    ok(ret != FALSE, "CloseDesktop failed\n");

    ret = CloseWindowStation(hwinsta);
    ok(ret != FALSE, "CloseWindowStation failed\n");
#endif
}

void Test_OpenInputDesktop()
{
    HDESK hDeskInput ,hDeskInput2;
    HDESK hDeskInitial;
    BOOL ret;
    HWINSTA hwinsta = NULL, hwinstaInitial;
    DWORD err;

    hDeskInput = OpenInputDesktop(0, FALSE, DESKTOP_ALL_ACCESS);
    ok(hDeskInput != NULL, "OpenInputDesktop failed\n");
    hDeskInitial = GetThreadDesktop( GetCurrentThreadId() );
    ok(hDeskInitial != NULL, "GetThreadDesktop failed\n");
    ok(hDeskInput != hDeskInitial, "OpenInputDesktop returned thread desktop\n");

    hDeskInput2 = OpenInputDesktop(0, FALSE, DESKTOP_ALL_ACCESS);
    ok(hDeskInput2 != NULL, "Second call to OpenInputDesktop failed\n");
    ok(hDeskInput2 != hDeskInput, "Second call to OpenInputDesktop returned same handle\n");

    ok(CloseDesktop(hDeskInput2) != 0, "CloseDesktop failed\n");

    ret = SetThreadDesktop(hDeskInput);
    ok(ret == TRUE, "SetThreadDesktop for input desktop failed\n");

    ret = SetThreadDesktop(hDeskInitial);
    ok(ret == TRUE, "SetThreadDesktop for initial desktop failed\n");

    ok(CloseDesktop(hDeskInput) != 0, "CloseDesktop failed\n");

    /* Try calling OpenInputDesktop after switching to a new winsta */
    hwinstaInitial = GetProcessWindowStation();
    ok(hwinstaInitial != 0, "GetProcessWindowStation failed\n");

    hwinsta = CreateWindowStationW(L"TestWinsta", 0, WINSTA_ALL_ACCESS, NULL);
    ok(hwinsta != 0, "CreateWindowStationW failed\n");

    ret = SetProcessWindowStation(hwinsta);
    ok(ret != FALSE, "SetProcessWindowStation failed\n");

    hDeskInput = OpenInputDesktop(0, FALSE, DESKTOP_ALL_ACCESS);
    ok(hDeskInput == 0, "OpenInputDesktop should fail\n");

    err = GetLastError();
    ok(err == ERROR_INVALID_FUNCTION, "Got last error: %lu\n", err);

    ret = SetProcessWindowStation(hwinstaInitial);
    ok(ret != FALSE, "SetProcessWindowStation failed\n");

    ret = CloseWindowStation(hwinsta);
    ok(ret != FALSE, "CloseWindowStation failed\n");

}

static HWINSTA open_winsta(PCWSTR winstaName, DWORD *error)
{
    HWINSTA hwinsta;
    SetLastError(0xfeedf00d);
    hwinsta = OpenWindowStationW(winstaName, FALSE, WINSTA_ALL_ACCESS);
    *error = GetLastError();
    return hwinsta;
}

static HWINSTA create_winsta(PCWSTR winstaName, DWORD *error)
{
    HWINSTA hwinsta;
    SetLastError(0xfeedf00d);
    hwinsta = CreateWindowStationW(winstaName, 0, WINSTA_ALL_ACCESS, NULL);
    *error = GetLastError();
    return hwinsta;
}

static HDESK open_desk(PCWSTR deskName, DWORD *error)
{
    HDESK hdesk;
    SetLastError(0xfeedf00d);
    hdesk = OpenDesktopW(deskName, 0, FALSE, DESKTOP_ALL_ACCESS);
    *error = GetLastError();
    return hdesk;
}

static HDESK create_desk(PCWSTR deskName, DWORD *error)
{
    HDESK hdesk;
    SetLastError(0xfeedf00d);
    hdesk = CreateDesktopW(deskName, NULL, NULL, 0, DESKTOP_ALL_ACCESS, NULL);
    *error = GetLastError();
    return hdesk;
}

static void Test_References(void)
{
    PCWSTR winstaName = L"RefTestWinsta";
    PCWSTR deskName = L"RefTestDesktop";
    HWINSTA hwinsta;
    HWINSTA hwinsta2;
    HWINSTA hwinstaProcess;
    DWORD error;
    NTSTATUS status;
    OBJECT_BASIC_INFORMATION objectInfo = { 0 };
    HDESK hdesk;
    HDESK hdesk1;
    BOOL ret;

#define check_ref(handle, hdlcnt) \
    status = NtQueryObject(handle, ObjectBasicInformation, &objectInfo, sizeof(objectInfo), NULL);  \
    ok(status == STATUS_SUCCESS, "status = 0x%lx\n", status);                                       \
    ok(objectInfo.HandleCount == (hdlcnt), "HandleCount = %lu, expected %lu\n", objectInfo.HandleCount, (ULONG)(hdlcnt));  \
    ok(objectInfo.PointerCount >= objectInfo.HandleCount, "PointerCount = %lu, HandleCount %lu\n", objectInfo.PointerCount, objectInfo.HandleCount);

    /* Winsta shouldn't exist */
    hwinsta = open_winsta(winstaName, &error);
    ok(hwinsta == NULL && error == ERROR_FILE_NOT_FOUND, "Got 0x%p, 0x%lx\n", hwinsta, error);

    /* Create it -- we get 1/4 instead of 1/3 because Winstas are kept in a list */
    hwinsta = create_winsta(winstaName, &error);
    ok(hwinsta != NULL && error == NO_ERROR, "Got 0x%p, 0x%lx\n", hwinsta, error);
    check_ref(hwinsta, 1);

    /* Open a second handle */
    hwinsta2 = open_winsta(winstaName, &error);
    ok(hwinsta2 != NULL && error == 0xfeedf00d, "Got 0x%p, 0x%lx\n", hwinsta, error);
    check_ref(hwinsta, 2);

    /* Close second handle -- back to 1/4 */
    ret = CloseHandle(hwinsta2);
    ok(ret == TRUE, "ret = %d\n", ret);
    check_ref(hwinsta, 1);

    /* Same game but using CloseWindowStation */
    hwinsta2 = open_winsta(winstaName, &error);
    ok(hwinsta2 != NULL && error == 0xfeedf00d, "Got 0x%p, 0x%lx\n", hwinsta, error);
    check_ref(hwinsta, 2);
    ret = CloseWindowStation(hwinsta2);
    ok(ret == TRUE, "ret = %d\n", ret);
    check_ref(hwinsta, 1);

    /* Set it as the process Winsta */
    hwinstaProcess = GetProcessWindowStation();
    SetProcessWindowStation(hwinsta);
    check_ref(hwinsta, 2);

    /* Create a desktop. It takes a reference */
    hdesk = create_desk(deskName, &error);
    ok(hdesk != NULL && error == 0xfeedf00d, "Got 0x%p, 0x%lx\n", hdesk, error);
    check_ref(hwinsta, 2);

    /* CloseHandle fails, must use CloseDesktop */
    ret = CloseHandle(hdesk);
    ok(ret == FALSE, "ret = %d\n", ret);
    check_ref(hwinsta, 2);
    ret = CloseDesktop(hdesk);
    ok(ret == TRUE, "ret = %d\n", ret);
    check_ref(hwinsta, 2); // 2/7 on Win7?

    /* Desktop no longer exists */
    hdesk = open_desk(deskName, &error);
    ok(hdesk == NULL && error == ERROR_FILE_NOT_FOUND, "Got 0x%p, 0x%lx\n", hdesk, error);
    check_ref(hwinsta, 2);

    /* Restore the original process Winsta */
    SetProcessWindowStation(hwinstaProcess);
    check_ref(hwinsta, 1);

    /* Close our last handle */
    ret = CloseHandle(hwinsta);
    ok(ret == TRUE, "ret = %d\n", ret);

    /* Winsta no longer exists */
    hwinsta = open_winsta(winstaName, &error);
    ok(hwinsta == NULL && error == ERROR_FILE_NOT_FOUND, "Got 0x%p, 0x%lx\n", hwinsta, error);

    /* Create the Winsta again, and close it while there's still a desktop */
    hwinsta = create_winsta(winstaName, &error);
    ok(hwinsta != NULL && error == NO_ERROR, "Got 0x%p, 0x%lx\n", hwinsta, error);
    check_ref(hwinsta, 1);
    hwinstaProcess = GetProcessWindowStation();
    SetProcessWindowStation(hwinsta);
    check_ref(hwinsta, 2);

    hdesk = create_desk(deskName, &error);
    ok(hdesk != NULL && error == 0xfeedf00d, "Got 0x%p, 0x%lx\n", hdesk, error);
    check_ref(hwinsta, 2);

    /* The reference from the desktop is still there, hence 1/5 */
    SetProcessWindowStation(hwinstaProcess);
    check_ref(hwinsta, 1);
    ret = CloseHandle(hwinsta);
    ok(ret == TRUE, "ret = %d\n", ret);
    hwinsta = open_winsta(winstaName, &error);
    ok(hwinsta == NULL && error == ERROR_FILE_NOT_FOUND, "Got 0x%p, 0x%lx\n", hwinsta, error);

    /* Test references by SetThreadDesktop */
    hdesk1 = GetThreadDesktop(GetCurrentThreadId());
    ok (hdesk1 != hdesk, "Expected the new desktop not to be the thread desktop\n");

    check_ref(hdesk, 1);

    SetThreadDesktop(hdesk);
    check_ref(hdesk, 1);
    ok (GetThreadDesktop(GetCurrentThreadId()) == hdesk, "Expected GetThreadDesktop to return hdesk\n");

    SetThreadDesktop(hdesk1);
    check_ref(hdesk, 1);
    ok (GetThreadDesktop(GetCurrentThreadId()) == hdesk1, "Expected GetThreadDesktop to return hdesk1\n");
}

static HDESK ShellDesk;

static DWORD WINAPI PrivateShellThread(PVOID Parameter)
{
    HWND Shell;

    ok(SetThreadDesktop(ShellDesk), "SetThreadDesktop failed with %lu\n", GetLastError());
    Shell = CreateWindowExW(0, L"Static", L"Shell", WS_POPUP, 0, 0, 10, 10, NULL, NULL, NULL, NULL);
    ok(Shell != NULL, "CreateWindowExW failed with %lu\n", GetLastError());
    if (!Shell)
        return 0;
    ok(SetShellWindow(Shell), "SetShellWindow failed with %lu\n", GetLastError());
    ok(GetShellWindow() == Shell, "GetShellWindow returned %p instead of %p\n", GetShellWindow(), Shell);
    ok(DestroyWindow(Shell), "DestroyWindow failed with %lu\n", GetLastError());
    return 0;
}

static void Test_ShellWindowOnPrivateStation(void)
{
    HWINSTA Original, Station;
    HANDLE Thread;

    Original = GetProcessWindowStation();
    Station = CreateWindowStationW(L"LiberNTShellStation", 0, WINSTA_ALL_ACCESS, NULL);
    ok(Station != NULL, "CreateWindowStationW failed with %lu\n", GetLastError());
    if (!Station)
        return;
    ok(SetProcessWindowStation(Station), "SetProcessWindowStation failed with %lu\n", GetLastError());
    ShellDesk = CreateDesktopW(L"Default", NULL, NULL, 0, GENERIC_ALL, NULL);
    ok(ShellDesk != NULL, "CreateDesktopW failed with %lu\n", GetLastError());
    if (ShellDesk)
    {
        Thread = CreateThread(NULL, 0, PrivateShellThread, NULL, 0, NULL);
        ok(Thread != NULL, "CreateThread failed with %lu\n", GetLastError());
        ok(WaitForSingleObject(Thread, 5000) == WAIT_OBJECT_0, "The shell thread did not end\n");
        CloseHandle(Thread);
    }
    ok(SetProcessWindowStation(Original), "SetProcessWindowStation failed with %lu\n", GetLastError());
    if (ShellDesk)
        CloseDesktop(ShellDesk);
    CloseWindowStation(Station);
}

static HDESK CloseRaceDesk;
static volatile LONG CloseRaceStop;
static volatile LONG CloseRaceCloses;

static DWORD WINAPI CloseRaceCloser(PVOID Parameter)
{
    if (Parameter && !GetDesktopWindow())
        return 2;
    while (!InterlockedCompareExchange(&CloseRaceStop, 0, 0))
    {
        if (CloseHandle(CloseRaceDesk))
            return 1;
        InterlockedIncrement(&CloseRaceCloses);
    }
    return 0;
}

static DWORD WINAPI CloseRaceGuiThread(PVOID Parameter)
{
    UNREFERENCED_PARAMETER(Parameter);
    return GetDesktopWindow() != NULL;
}

/* Closing the desktop handle a process started on fails, and races new threads that attach to it */
static void Test_CloseThreadDesktop(void)
{
    HANDLE Closer[2], Thread;
    DWORD Flags, Wait, ExitCode, Error;
    UINT Index, Started = 0, Which;
    BOOL Closed;

    CloseRaceDesk = GetThreadDesktop(GetCurrentThreadId());
    ok(CloseRaceDesk != NULL, "GetThreadDesktop failed with %lu\n", GetLastError());
    if (!CloseRaceDesk)
        return;

    ok(GetHandleInformation(CloseRaceDesk, &Flags), "GetHandleInformation failed with %lu\n", GetLastError());
    ok(Flags == 0, "thread desktop handle flags %#lx\n", Flags);

    SetLastError(0xdeadbeef);
    Closed = CloseHandle(CloseRaceDesk);
    Error = GetLastError();
    ok(!Closed, "CloseHandle closed the thread desktop handle\n");
    ok(Error == ERROR_INVALID_HANDLE, "CloseHandle error %lu\n", Error);
    if (Closed)
        return;

    CloseRaceStop = 0;
    CloseRaceCloses = 0;
    for (Which = 0; Which < 2; Which++)
    {
        Closer[Which] = CreateThread(NULL, 0, CloseRaceCloser, UlongToPtr(Which), 0, NULL);
        ok(Closer[Which] != NULL, "CreateThread failed with %lu\n", GetLastError());
        if (!Closer[Which])
            return;
    }

    for (Index = 0; Index < 300; Index++)
    {
        Thread = CreateThread(NULL, 0, CloseRaceGuiThread, NULL, 0, NULL);
        if (!Thread)
            break;
        Started++;
        Wait = WaitForSingleObject(Thread, 5000);
        ok(Wait == WAIT_OBJECT_0, "thread %u attaching to the desktop never returned (wait %lu)\n", Index, Wait);
        if (Wait != WAIT_OBJECT_0)
            return;
        GetExitCodeThread(Thread, &ExitCode);
        ok(ExitCode == 1, "thread %u got no desktop window\n", Index);
        CloseHandle(Thread);
    }
    ok(Started == 300, "only %u threads started\n", Started);

    InterlockedExchange(&CloseRaceStop, 1);
    for (Which = 0; Which < 2; Which++)
    {
        Wait = WaitForSingleObject(Closer[Which], 5000);
        ok(Wait == WAIT_OBJECT_0, "closing thread %u never returned (wait %lu)\n", Which, Wait);
        if (Wait != WAIT_OBJECT_0)
            return;
        GetExitCodeThread(Closer[Which], &ExitCode);
        ok(ExitCode == 0, "closing thread %u: exit code %lu, the thread desktop handle was closed\n", Which, ExitCode);
        CloseHandle(Closer[Which]);
    }
    ok(CloseRaceCloses != 0, "the closing threads never tried\n");
    ok(GetHandleInformation(CloseRaceDesk, &Flags), "the thread desktop handle is gone: %lu\n", GetLastError());
}

static LRESULT CALLBACK DesktopThreadHookProc(int Code, WPARAM wParam, LPARAM lParam)
{
    return CallNextHookEx(NULL, Code, wParam, lParam);
}

static void Test_DesktopWindowThread(void)
{
    DWORD ThreadId, ProcessId = 0, Error;
    HDESK Desk;
    HHOOK Hook;

    ThreadId = GetWindowThreadProcessId(GetDesktopWindow(), &ProcessId);
    ok(ThreadId != 0, "GetWindowThreadProcessId failed with %lu\n", GetLastError());
    ok(ProcessId != GetCurrentProcessId(), "the desktop window belongs to this process\n");

    SetLastError(0xdeadbeef);
    Desk = GetThreadDesktop(ThreadId);
    Error = GetLastError();
    ok(Desk == NULL, "GetThreadDesktop returned %p for the desktop window thread\n", Desk);
    ok(Error == ERROR_ACCESS_DENIED, "GetThreadDesktop error %lu\n", Error);

    SetLastError(0xdeadbeef);
    Hook = SetWindowsHookExW(WH_CALLWNDPROC, DesktopThreadHookProc, GetModuleHandleW(NULL), ThreadId);
    Error = GetLastError();
    ok(Hook == NULL, "SetWindowsHookExW returned %p for the desktop window thread\n", Hook);
    ok(Error == ERROR_ACCESS_DENIED, "SetWindowsHookExW error %lu\n", Error);
    if (Hook)
        UnhookWindowsHookEx(Hook);

    SetLastError(0xdeadbeef);
    Hook = SetWindowsHookExW(WH_CALLWNDPROC, DesktopThreadHookProc, NULL, ThreadId);
    Error = GetLastError();
    ok(Hook == NULL, "SetWindowsHookExW without a module returned %p for the desktop window thread\n", Hook);
    ok(Error == ERROR_ACCESS_DENIED, "SetWindowsHookExW without a module error %lu\n", Error);
    if (Hook)
        UnhookWindowsHookEx(Hook);
}

static void CheckDesktopWindowVisible(PCSTR Label)
{
    HWND Desktop = GetDesktopWindow(), Window;
    LONG Style = GetWindowLongW(Desktop, GWL_STYLE);

    ok(Desktop != NULL, "%s: no desktop window\n", Label);
    ok(Style == (WS_POPUP | WS_VISIBLE | WS_CLIPSIBLINGS | WS_CLIPCHILDREN), "%s: desktop window style 0x%lx\n", Label, Style);
    ok(IsWindowVisible(Desktop), "%s: the desktop window is not visible\n", Label);

    Window = CreateWindowExW(0, L"STATIC", L"Visible", WS_OVERLAPPEDWINDOW, 0, 0, 100, 100, NULL, NULL, NULL, NULL);
    ok(Window != NULL, "%s: CreateWindowExW failed: %lu\n", Label, GetLastError());
    if (Window == NULL)
        return;
    ShowWindow(Window, SW_SHOWNORMAL);
    ok(IsWindowVisible(Window), "%s: a shown window is not visible\n", Label);
    DestroyWindow(Window);
}

static DWORD WINAPI DesktopWindowVisibleThread(PVOID Param)
{
    BOOL Set = SetThreadDesktop((HDESK)Param);

    ok(Set, "SetThreadDesktop failed: %lu\n", GetLastError());
    if (Set)
        CheckDesktopWindowVisible("desktop that is not the input desktop");
    return 0;
}

static void Test_DesktopWindowVisible(void)
{
    HDESK Desk;
    HANDLE Thread;

    CheckDesktopWindowVisible("thread desktop");

    Desk = CreateDesktopW(L"DesktopWindowVisible", NULL, NULL, 0, GENERIC_ALL, NULL);
    ok(Desk != NULL, "CreateDesktopW failed: %lu\n", GetLastError());
    if (Desk == NULL)
        return;
    Thread = CreateThread(NULL, 0, DesktopWindowVisibleThread, Desk, 0, NULL);
    ok(Thread != NULL, "CreateThread failed: %lu\n", GetLastError());
    if (Thread)
    {
        WaitForSingleObject(Thread, INFINITE);
        CloseHandle(Thread);
    }
    CloseDesktop(Desk);
}

typedef struct _DISPLAY_DC_DESKTOP
{
    HDESK Desk;
    HANDLE Created;
    HANDLE Done;
    HDC CreatedDc;
    HDC ScreenDc;
} DISPLAY_DC_DESKTOP;

static BOOL IsInputDesktop(HDESK Desk)
{
    WCHAR Name[MAX_PATH], InputName[MAX_PATH];
    HDESK Input = OpenInputDesktop(0, FALSE, DESKTOP_READOBJECTS);
    BOOL Same;

    if (Input == NULL)
        return FALSE;
    Same = GetUserObjectInformationW(Desk, UOI_NAME, Name, sizeof(Name), NULL) &&
           GetUserObjectInformationW(Input, UOI_NAME, InputName, sizeof(InputName), NULL) &&
           wcscmp(Name, InputName) == 0;
    CloseDesktop(Input);
    return Same;
}

static BOOL IsCompositionEnabled(void)
{
    BOOL Composition = FALSE;
    HMODULE Dwmapi = LoadLibraryW(L"dwmapi.dll");
    HRESULT (WINAPI *pDwmIsCompositionEnabled)(BOOL *);

    pDwmIsCompositionEnabled = Dwmapi ? (void *)GetProcAddress(Dwmapi, "DwmIsCompositionEnabled") : NULL;
    if (pDwmIsCompositionEnabled == NULL || FAILED(pDwmIsCompositionEnabled(&Composition)))
        Composition = FALSE;
    if (Dwmapi)
        FreeLibrary(Dwmapi);
    return Composition;
}

static void CheckDisplayDc(PCSTR Label, HDC Dc, BOOL Visible, COLORREF Color)
{
    RECT Rect = { 0, 0, 8, 8 };
    HBRUSH Brush = CreateSolidBrush(Color);
    COLORREF Pixel;

    FillRect(Dc, &Rect, Brush);
    DeleteObject(Brush);
    Pixel = GetPixel(Dc, 4, 4);
    if (!Visible)
        ok(Pixel == CLR_INVALID, "%s: pixel 0x%lx, expected CLR_INVALID\n", Label, Pixel);
    else if (IsCompositionEnabled())
        /* The compositor may present over screen DC drawing at any frame, so only the readback is certain */
        ok(Pixel != CLR_INVALID, "%s: pixel CLR_INVALID, expected a screen pixel\n", Label);
    else
        ok(Pixel == Color, "%s: pixel 0x%lx, expected 0x%lx\n", Label, Pixel, Color);
}

static DWORD WINAPI DisplayDcDesktopThread(PVOID Param)
{
    DISPLAY_DC_DESKTOP *Context = Param;
    BOOL Set = SetThreadDesktop(Context->Desk);

    ok(Set, "SetThreadDesktop failed: %lu\n", GetLastError());
    if (Set)
    {
        Context->CreatedDc = CreateDCW(L"DISPLAY", NULL, NULL, NULL);
        Context->ScreenDc = GetDC(NULL);
    }
    SetEvent(Context->Created);
    WaitForSingleObject(Context->Done, INFINITE);
    if (Context->ScreenDc)
        ReleaseDC(NULL, Context->ScreenDc);
    if (Context->CreatedDc)
        DeleteDC(Context->CreatedDc);
    return 0;
}

static void CheckDisplayDcs(PCSTR Label, HDC InputCreatedDc, HDC InputScreenDc, DISPLAY_DC_DESKTOP *Context, BOOL InputVisible)
{
    CHAR Buffer[128];

    sprintf(Buffer, "%s: CreateDC on the first desktop", Label);
    CheckDisplayDc(Buffer, InputCreatedDc, InputVisible, RGB(255, 0, 0));
    sprintf(Buffer, "%s: GetDC(NULL) on the first desktop", Label);
    CheckDisplayDc(Buffer, InputScreenDc, InputVisible, RGB(0, 255, 0));
    if (!InputVisible)
    {
        /* A desktop shown for the first time gets its display DCs back asynchronously */
        return;
    }
    sprintf(Buffer, "%s: CreateDC on the second desktop", Label);
    CheckDisplayDc(Buffer, Context->CreatedDc, FALSE, RGB(0, 0, 255));
    sprintf(Buffer, "%s: GetDC(NULL) on the second desktop", Label);
    CheckDisplayDc(Buffer, Context->ScreenDc, FALSE, RGB(255, 0, 255));
}

static void Test_DisplayDcDesktop(void)
{
    DISPLAY_DC_DESKTOP Context = { 0 };
    HDESK Input = GetThreadDesktop(GetCurrentThreadId());
    HDC InputCreatedDc, InputScreenDc;
    HANDLE Thread;

    if (!IsInputDesktop(Input))
    {
        skip("The thread desktop is not the input desktop\n");
        return;
    }
    trace("desktop composition %s\n", IsCompositionEnabled() ? "on" : "off");
    Context.Desk = CreateDesktopW(L"DisplayDcDesktop", NULL, NULL, 0, GENERIC_ALL, NULL);
    ok(Context.Desk != NULL, "CreateDesktopW failed: %lu\n", GetLastError());
    if (Context.Desk == NULL)
        return;
    Context.Created = CreateEventW(NULL, FALSE, FALSE, NULL);
    Context.Done = CreateEventW(NULL, FALSE, FALSE, NULL);
    InputCreatedDc = CreateDCW(L"DISPLAY", NULL, NULL, NULL);
    InputScreenDc = GetDC(NULL);
    ok(InputCreatedDc != NULL, "CreateDCW failed: %lu\n", GetLastError());
    ok(InputScreenDc != NULL, "GetDC failed: %lu\n", GetLastError());
    Thread = CreateThread(NULL, 0, DisplayDcDesktopThread, &Context, 0, NULL);
    ok(Thread != NULL, "CreateThread failed: %lu\n", GetLastError());
    if (Thread != NULL && InputCreatedDc != NULL && InputScreenDc != NULL)
    {
        WaitForSingleObject(Context.Created, INFINITE);
        ok(Context.CreatedDc != NULL, "CreateDCW on the second desktop failed\n");
        ok(Context.ScreenDc != NULL, "GetDC on the second desktop failed\n");
        if (Context.CreatedDc != NULL && Context.ScreenDc != NULL)
        {
            CheckDisplayDcs("first desktop is the input desktop", InputCreatedDc, InputScreenDc, &Context, TRUE);
            ok(SwitchDesktop(Context.Desk), "SwitchDesktop failed: %lu\n", GetLastError());
            CheckDisplayDcs("second desktop is the input desktop", InputCreatedDc, InputScreenDc, &Context, FALSE);
            ok(SwitchDesktop(Input), "SwitchDesktop back failed: %lu\n", GetLastError());
            CheckDisplayDcs("first desktop is the input desktop again", InputCreatedDc, InputScreenDc, &Context, TRUE);
        }
    }
    SetEvent(Context.Done);
    if (Thread != NULL)
    {
        WaitForSingleObject(Thread, INFINITE);
        CloseHandle(Thread);
    }
    if (InputScreenDc != NULL)
        ReleaseDC(NULL, InputScreenDc);
    if (InputCreatedDc != NULL)
        DeleteDC(InputCreatedDc);
    CloseHandle(Context.Created);
    CloseHandle(Context.Done);
    CloseDesktop(Context.Desk);
}

typedef struct _THREAD_DESKTOP_WINDOW
{
    HDESK Desk;
    HWND InputDesktopWindow;
    HWND DesktopWindow;
    HWND Window;
    HWND MessageWindow;
    HANDLE Created;
    HANDLE Done;
} THREAD_DESKTOP_WINDOW;

static const WCHAR ThreadDesktopWindowTitle[] = L"ThreadDesktopWindowProbe";
static const WCHAR ThreadMessageWindowTitle[] = L"ThreadMessageWindowProbe";

static BOOL CALLBACK FindWindowProc(HWND hwnd, LPARAM lParam)
{
    HWND *Search = (HWND *)lParam;

    if (hwnd != Search[0])
        return TRUE;
    Search[1] = hwnd;
    return FALSE;
}

static BOOL EnumFindsWindow(HWND Window)
{
    HWND Search[2] = { Window, NULL };

    EnumWindows(FindWindowProc, (LPARAM)Search);
    return Search[1] == Window;
}

static BOOL ChildrenContain(HWND Parent, HWND Window)
{
    HWND Child;

    for (Child = GetWindow(Parent, GW_CHILD); Child != NULL; Child = GetWindow(Child, GW_HWNDNEXT))
    {
        if (Child == Window)
            return TRUE;
    }
    return FALSE;
}

static void CheckScreenDcWindow(PCSTR Label, HWND Desktop)
{
    HDC Dc = GetDC(NULL);
    HWND Window;

    ok(Dc != NULL, "%s: GetDC(NULL) failed\n", Label);
    if (Dc == NULL)
        return;
    Window = WindowFromDC(Dc);
    ok(Window == Desktop, "%s: WindowFromDC(GetDC(NULL)) returned %p, expected %p\n", Label, Window, Desktop);
    ReleaseDC(NULL, Dc);
}

static void CheckThreadMessageWindows(THREAD_DESKTOP_WINDOW *Context)
{
    HWND MessageParent, Found, Child, Parent;

    Context->MessageWindow = CreateWindowExW(0, L"STATIC", ThreadMessageWindowTitle, 0, 0, 0, 0, 0, HWND_MESSAGE, NULL, NULL, NULL);
    ok(Context->MessageWindow != NULL, "CreateWindowExW(HWND_MESSAGE) failed: %lu\n", GetLastError());
    if (Context->MessageWindow == NULL)
        return;
    MessageParent = GetAncestor(Context->MessageWindow, GA_PARENT);
    ok(MessageParent != NULL, "no parent for the message-only window\n");
    Found = FindWindowExW(HWND_MESSAGE, NULL, L"STATIC", ThreadMessageWindowTitle);
    ok(Found == Context->MessageWindow, "FindWindowExW(HWND_MESSAGE) returned %p, expected %p\n", Found, Context->MessageWindow);
    Child = CreateWindowExW(0, L"STATIC", NULL, WS_CHILD, 0, 0, 5, 5, Context->Window, NULL, NULL, NULL);
    ok(Child != NULL, "CreateWindowExW failed for the child: %lu\n", GetLastError());
    if (Child == NULL)
        return;
    SetParent(Child, HWND_MESSAGE);
    Parent = GetAncestor(Child, GA_PARENT);
    ok(Parent == MessageParent, "SetParent(HWND_MESSAGE) gave parent %p, expected the thread's message window %p\n", Parent, MessageParent);
    DestroyWindow(Child);
}

static DWORD WINAPI ThreadDesktopWindowThread(PVOID Param)
{
    THREAD_DESKTOP_WINDOW *Context = Param;
    POINT Point = { 5, 5 };
    RECT Rect = { 0 };
    HWND Desktop, Child;
    BOOL Set = SetThreadDesktop(Context->Desk);

    ok(Set, "SetThreadDesktop failed: %lu\n", GetLastError());
    if (Set)
    {
        Desktop = GetDesktopWindow();
        Context->DesktopWindow = Desktop;
        ok(Desktop != NULL, "no desktop window\n");
        ok(Desktop != Context->InputDesktopWindow, "GetDesktopWindow returned the input desktop's window %p\n", Desktop);
        CheckScreenDcWindow("thread on the created desktop", Desktop);
        ok(GetWindowRect(Desktop, &Rect), "GetWindowRect failed: %lu\n", GetLastError());
        ok(Rect.left == GetSystemMetrics(SM_XVIRTUALSCREEN) && Rect.top == GetSystemMetrics(SM_YVIRTUALSCREEN) &&
           Rect.right - Rect.left == GetSystemMetrics(SM_CXVIRTUALSCREEN) && Rect.bottom - Rect.top == GetSystemMetrics(SM_CYVIRTUALSCREEN),
           "desktop window rectangle (%ld,%ld)-(%ld,%ld), expected the virtual screen\n", Rect.left, Rect.top, Rect.right, Rect.bottom);
        Context->Window = CreateWindowExW(0, L"STATIC", ThreadDesktopWindowTitle, WS_POPUP | SS_NOTIFY, 0, 0, 10, 10, NULL, NULL, NULL, NULL);
        ok(Context->Window != NULL, "CreateWindowExW failed: %lu\n", GetLastError());
        if (Context->Window != NULL)
        {
            HWND Parent = GetAncestor(Context->Window, GA_PARENT);
            HWND Found = FindWindowW(L"STATIC", ThreadDesktopWindowTitle);

            ok(Parent == Desktop, "parent %p, expected the thread's desktop window %p\n", Parent, Desktop);
            ok(Found == Context->Window, "FindWindowW returned %p, expected %p\n", Found, Context->Window);
            ok(EnumFindsWindow(Context->Window), "EnumWindows did not find the thread's window\n");
            ok(ChildrenContain(Desktop, Context->Window), "the window is not a child of the thread's desktop window\n");
            ShowWindow(Context->Window, SW_SHOWNOACTIVATE);
            Found = WindowFromPoint(Point);
            ok(Found == Context->Window, "WindowFromPoint returned %p, expected the thread's window %p\n", Found, Context->Window);
            Child = CreateWindowExW(0, L"STATIC", NULL, WS_CHILD, 0, 0, 5, 5, Context->Window, NULL, NULL, NULL);
            ok(Child != NULL, "CreateWindowExW failed for the child: %lu\n", GetLastError());
            if (Child != NULL)
            {
                SetParent(Child, NULL);
                Parent = GetAncestor(Child, GA_PARENT);
                ok(Parent == Desktop, "SetParent(NULL) gave parent %p, expected the thread's desktop window %p\n", Parent, Desktop);
                DestroyWindow(Child);
            }
            CheckThreadMessageWindows(Context);
        }
    }
    SetEvent(Context->Created);
    WaitForSingleObject(Context->Done, INFINITE);
    if (Context->MessageWindow != NULL)
        DestroyWindow(Context->MessageWindow);
    if (Context->Window != NULL)
        DestroyWindow(Context->Window);
    return 0;
}

static void Test_ThreadDesktopWindow(void)
{
    THREAD_DESKTOP_WINDOW Context = { 0 };
    HWINSTA ProcessStation = GetProcessWindowStation();
    HWINSTA InteractiveStation;
    HANDLE Thread;

    Context.InputDesktopWindow = GetDesktopWindow();
    InteractiveStation = OpenWindowStationW(L"WinSta0", FALSE, WINSTA_ALL_ACCESS);
    ok(InteractiveStation != NULL, "OpenWindowStationW failed: %lu\n", GetLastError());
    if (InteractiveStation == NULL)
        return;
    ok(SetProcessWindowStation(InteractiveStation), "SetProcessWindowStation failed: %lu\n", GetLastError());
    Context.Desk = CreateDesktopW(L"ThreadDesktopWindow", NULL, NULL, 0, GENERIC_ALL, NULL);
    ok(Context.Desk != NULL, "CreateDesktopW failed: %lu\n", GetLastError());
    if (Context.Desk == NULL)
    {
        SetProcessWindowStation(ProcessStation);
        CloseWindowStation(InteractiveStation);
        return;
    }
    Context.Created = CreateEventW(NULL, FALSE, FALSE, NULL);
    Context.Done = CreateEventW(NULL, FALSE, FALSE, NULL);
    Thread = CreateThread(NULL, 0, ThreadDesktopWindowThread, &Context, 0, NULL);
    ok(Thread != NULL, "CreateThread failed: %lu\n", GetLastError());
    if (Thread != NULL)
    {
        HWND Found;

        WaitForSingleObject(Context.Created, INFINITE);
        ok(GetDesktopWindow() == Context.InputDesktopWindow, "GetDesktopWindow changed to %p\n", GetDesktopWindow());
        ok(Context.DesktopWindow != Context.InputDesktopWindow, "both desktops have the window %p\n", Context.DesktopWindow);
        CheckScreenDcWindow("thread on the first desktop", Context.InputDesktopWindow);
        if (Context.Window != NULL)
        {
            Found = FindWindowW(L"STATIC", ThreadDesktopWindowTitle);
            ok(Found == NULL, "FindWindowW found %p on another desktop\n", Found);
            Found = FindWindowExW(HWND_MESSAGE, NULL, L"STATIC", ThreadMessageWindowTitle);
            ok(Found == NULL, "FindWindowExW(HWND_MESSAGE) found %p on another desktop\n", Found);
            ok(!EnumFindsWindow(Context.Window), "EnumWindows found a window of another desktop\n");
            ok(!ChildrenContain(Context.InputDesktopWindow, Context.Window), "a window of another desktop is a child of this desktop window\n");
        }
        SetEvent(Context.Done);
        WaitForSingleObject(Thread, INFINITE);
        CloseHandle(Thread);
    }
    CloseHandle(Context.Created);
    CloseHandle(Context.Done);
    CloseDesktop(Context.Desk);
    SetProcessWindowStation(ProcessStation);
    CloseWindowStation(InteractiveStation);
}

static ACCESS_MASK GrantedAccess(HANDLE Handle)
{
    OBJECT_BASIC_INFORMATION Info;
    NTSTATUS Status;

    Status = NtQueryObject(Handle, ObjectBasicInformation, &Info, sizeof(Info), NULL);
    ok(Status == STATUS_SUCCESS, "NtQueryObject returned 0x%lx\n", Status);
    return NT_SUCCESS(Status) ? Info.GrantedAccess : 0;
}

static void Test_OpenDesktopAccess(void)
{
    static const struct
    {
        ACCESS_MASK Desired;
        BOOL Inherit;
    } Tests[] =
    {
        { 0, FALSE },
        { 0, TRUE },
        { DESKTOP_READOBJECTS, FALSE },
        { DESKTOP_READOBJECTS, TRUE },
        { DESKTOP_CREATEWINDOW, FALSE },
        { DESKTOP_CREATEWINDOW, TRUE },
        { DESKTOP_CREATEMENU, FALSE },
        { DESKTOP_HOOKCONTROL, FALSE },
        { DESKTOP_ENUMERATE, FALSE },
        { DESKTOP_ENUMERATE, TRUE },
        { DESKTOP_WRITEOBJECTS, FALSE },
        { DESKTOP_SWITCHDESKTOP, FALSE },
        { READ_CONTROL, FALSE },
        { DESKTOP_ENUMERATE | DESKTOP_CREATEWINDOW, FALSE },
    };
    WCHAR Name[MAX_PATH];
    HDESK Opened;
    ACCESS_MASK Granted;
    UINT i;

    if (!GetUserObjectInformationW(GetThreadDesktop(GetCurrentThreadId()), UOI_NAME, Name, sizeof(Name), NULL))
    {
        skip("GetUserObjectInformationW failed: %lu\n", GetLastError());
        return;
    }

    for (i = 0; i < ARRAYSIZE(Tests); i++)
    {
        Opened = OpenDesktopW(Name, 0, Tests[i].Inherit, Tests[i].Desired);
        ok(Opened != NULL, "%u: OpenDesktopW(%S) failed: %lu\n", i, Name, GetLastError());
        if (!Opened)
            continue;
        Granted = GrantedAccess(Opened);
        ok(Granted == (Tests[i].Desired | DESKTOP_READOBJECTS | DESKTOP_WRITEOBJECTS),
           "%u: OpenDesktopW(0x%lx) granted 0x%lx\n", i, Tests[i].Desired, Granted);
        CloseDesktop(Opened);
    }
}

START_TEST(desktop)
{
    char **test_argv;
    int argc = winetest_get_mainargs( &test_argv );

    /* this program tests some cases that a child application fails to initialize */
    /* to test this behaviour properly we have to disable error messages */
    //SetErrorMode( SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX );

    if (argc >= 3)
    {
        unsigned int arg;
        /* Child process. */
        sscanf (test_argv[2], "%d", (unsigned int *) &arg);
        do_InitialDesktop_child( arg );
        return;
    }

    Test_ShellWindowOnPrivateStation();
    Test_InitialDesktop(test_argv[0]);
    Test_OpenInputDesktop();
    Test_References();
    Test_CloseThreadDesktop();
    Test_DesktopWindowThread();
    Test_OpenDesktopAccess();
    Test_DesktopWindowVisible();
    Test_DisplayDcDesktop();
    Test_ThreadDesktopWindow();
}
