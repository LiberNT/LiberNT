/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     An exception raised by a window procedure the kernel called back
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include <pseh/pseh2.h>

#define CLASS_NAME L"CallbackException"
#define TEST_EXCEPTION 0xE0424242UL

#define EXIT_FILTER 0x101
#define EXIT_CALLER_HANDLER 0x102
#define EXIT_RETURNED 0x103
#define EXIT_RESUMED 0x104
#define EXIT_NO_RAISE 0x105
#define EXIT_BAD_CASE 0x106
#define EXIT_THREAD 0x30000
#define EXIT_CALLBACK_TERMINATED 0xC000041DUL

typedef enum _RAISE_SITE
{
    SiteCreate,
    SitePos,
    SitePaint,
    SiteThread,
    SiteSend,
    SitePlain,
    SiteCount
} RAISE_SITE;

typedef enum _FILTER_MODE
{
    FilterExit,
    FilterSearch,
    FilterExecute,
    FilterContinue,
    FilterCount
} FILTER_MODE;

static const char *SiteNames[SiteCount] = { "create", "pos", "paint", "thread", "send", "plain" };
static const char *FilterNames[FilterCount] = { "exit", "search", "execute", "continue" };

static UINT RaiseOn;
static LONG Raised;
static LONG Resumed;
static FILTER_MODE Mode;
static HANDLE ShutdownEvent;
static DWORD ShutdownSlot;

static VOID WINAPI
ShutdownCallback(PVOID Data)
{
    SetEvent(ShutdownEvent);
}

static LONG CALLBACK
TopLevelFilter(PEXCEPTION_POINTERS Info)
{
    if (Info->ExceptionRecord->ExceptionCode != TEST_EXCEPTION)
        return EXCEPTION_CONTINUE_SEARCH;
    switch (Mode)
    {
        case FilterExit:
            ExitProcess(EXIT_FILTER);
        case FilterExecute:
            return EXCEPTION_EXECUTE_HANDLER;
        case FilterContinue:
            return EXCEPTION_CONTINUE_EXECUTION;
        default:
            return EXCEPTION_CONTINUE_SEARCH;
    }
}

static LRESULT CALLBACK
CallbackExceptionProc(HWND Window, UINT Message, WPARAM WParam, LPARAM LParam)
{
    if (RaiseOn != 0 && Message == RaiseOn)
    {
        RaiseOn = 0;
        Raised++;
        RaiseException(TEST_EXCEPTION, 0, 0, NULL);
        Resumed++;
    }
    return DefWindowProcW(Window, Message, WParam, LParam);
}

static HWND
CreateTestWindow(DWORD Style)
{
    return CreateWindowExW(0, CLASS_NAME, L"", Style, 10, 10, 200, 150, NULL, NULL, GetModuleHandleW(NULL), NULL);
}

static VOID
RaiseInSite(RAISE_SITE Site)
{
    HWND Window = NULL;
    MSG Message;

    if (Site != SiteCreate)
    {
        Window = CreateTestWindow(WS_OVERLAPPEDWINDOW | WS_VISIBLE);
        if (Window == NULL)
            ExitProcess(EXIT_BAD_CASE);
        UpdateWindow(Window);
        while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
            DispatchMessageW(&Message);
    }

    switch (Site)
    {
        case SiteCreate:
            RaiseOn = WM_CREATE;
            CreateTestWindow(WS_OVERLAPPEDWINDOW);
            break;
        case SitePos:
        case SiteThread:
            RaiseOn = WM_WINDOWPOSCHANGING;
            SetWindowPos(Window, NULL, 20, 20, 210, 160, SWP_NOZORDER | SWP_NOACTIVATE);
            break;
        case SitePaint:
            InvalidateRect(Window, NULL, FALSE);
            if (!PeekMessageW(&Message, Window, WM_PAINT, WM_PAINT, PM_REMOVE))
                ExitProcess(EXIT_BAD_CASE);
            RaiseOn = WM_PAINT;
            DispatchMessageW(&Message);
            break;
        case SiteSend:
            RaiseOn = WM_USER;
            SendMessageW(Window, WM_USER, 0, 0);
            break;
        default:
            ExitProcess(EXIT_BAD_CASE);
    }
}

static DWORD
RaiseWithCallerHandler(RAISE_SITE Site)
{
    _SEH2_TRY
    {
        RaiseInSite(Site);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        return EXIT_CALLER_HANDLER;
    }
    _SEH2_END;

    if (Raised == 0)
        return EXIT_NO_RAISE;
    return Resumed != 0 ? EXIT_RESUMED : EXIT_RETURNED;
}

static DWORD WINAPI
RaiseThread(PVOID Parameter)
{
    FlsSetValue(ShutdownSlot, (PVOID)1);
    return RaiseWithCallerHandler(SiteThread);
}

static VOID
RunChild(RAISE_SITE Site, FILTER_MODE FilterMode)
{
    WNDCLASSW Class = { 0 };
    HANDLE Thread;
    DWORD ThreadExit = 0;

    Mode = FilterMode;
    ShutdownSlot = FlsAlloc(ShutdownCallback);
    if (ShutdownSlot == FLS_OUT_OF_INDEXES)
        ExitProcess(EXIT_BAD_CASE);
    Class.lpfnWndProc = CallbackExceptionProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
    Class.lpszClassName = CLASS_NAME;
    if (RegisterClassW(&Class) == 0)
        ExitProcess(EXIT_BAD_CASE);
    SetUnhandledExceptionFilter(TopLevelFilter);

    if (Site == SiteThread)
    {
        Thread = CreateThread(NULL, 0, RaiseThread, NULL, 0, NULL);
        if (Thread == NULL)
            ExitProcess(EXIT_BAD_CASE);
        WaitForSingleObject(Thread, INFINITE);
        GetExitCodeThread(Thread, &ThreadExit);
        ExitProcess(EXIT_THREAD | (ThreadExit & 0xffff));
    }

    FlsSetValue(ShutdownSlot, (PVOID)1);
    if (Site == SitePlain)
    {
        Raised++;
        RaiseException(TEST_EXCEPTION, 0, 0, NULL);
        Resumed++;
        ExitProcess(EXIT_RESUMED);
    }
    ExitProcess(RaiseWithCallerHandler(Site));
}

static HANDLE
ParseHandle(PCSTR Text)
{
    ULONG_PTR Value = 0;

    for (; *Text >= '0' && *Text <= '9'; Text++)
        Value = Value * 10 + (ULONG_PTR)(*Text - '0');
    return (HANDLE)Value;
}

static DWORD
RunCase(PCSTR TestPath, RAISE_SITE Site, FILTER_MODE FilterMode, PBOOL ShutdownRan)
{
    SECURITY_ATTRIBUTES Inherit = { sizeof(Inherit), NULL, TRUE };
    STARTUPINFOA Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Info;
    CHAR Command[MAX_PATH + 64];
    DWORD ExitCode = 0xffffffff;
    HANDLE Event;

    *ShutdownRan = FALSE;
    Event = CreateEventW(&Inherit, TRUE, FALSE, NULL);
    ok(Event != NULL, "CreateEvent failed: %lu\n", GetLastError());
    if (Event == NULL)
        return ExitCode;
    wsprintfA(Command, "\"%s\" CallbackException %s %s %lu", TestPath, SiteNames[Site], FilterNames[FilterMode],
              (ULONG)(ULONG_PTR)Event);
    if (!CreateProcessA(NULL, Command, NULL, NULL, TRUE, 0, NULL, NULL, &Startup, &Info))
    {
        ok(0, "CreateProcess failed: %lu\n", GetLastError());
        CloseHandle(Event);
        return ExitCode;
    }
    ok(WaitForSingleObject(Info.hProcess, 20000) == WAIT_OBJECT_0, "%s/%s: the child did not exit\n",
       SiteNames[Site], FilterNames[FilterMode]);
    GetExitCodeProcess(Info.hProcess, &ExitCode);
    *ShutdownRan = WaitForSingleObject(Event, 0) == WAIT_OBJECT_0;
    trace("%s/%s: exit code %lx, shutdown callbacks %s\n", SiteNames[Site], FilterNames[FilterMode], ExitCode,
          *ShutdownRan ? "ran" : "did not run");
    CloseHandle(Info.hThread);
    CloseHandle(Info.hProcess);
    CloseHandle(Event);
    return ExitCode;
}

static DWORD
ExpectedExitCode(RAISE_SITE Site, FILTER_MODE FilterMode)
{
    if (Site == SiteSend)
        return EXIT_CALLER_HANDLER;
    switch (FilterMode)
    {
        case FilterExit:
            return EXIT_FILTER;
        case FilterExecute:
            return Site == SitePlain ? TEST_EXCEPTION : EXIT_CALLBACK_TERMINATED;
        case FilterContinue:
            return Site == SiteThread ? (EXIT_THREAD | EXIT_RESUMED) : EXIT_RESUMED;
        default:
            return 0;
    }
}

START_TEST(CallbackException)
{
    CHAR TestPath[MAX_PATH];
    DWORD ExitCodes[SiteCount][FilterCount];
    BOOL Shutdown[SiteCount][FilterCount];
    char **Arguments;
    int Site, FilterMode;
    BOOL ExpectShutdown;

    if (winetest_get_mainargs(&Arguments) >= 5)
    {
        ShutdownEvent = ParseHandle(Arguments[4]);
        for (Site = 0; Site < SiteCount; Site++)
        {
            for (FilterMode = 0; FilterMode < FilterCount; FilterMode++)
            {
                if (lstrcmpA(Arguments[2], SiteNames[Site]) == 0 && lstrcmpA(Arguments[3], FilterNames[FilterMode]) == 0)
                    RunChild((RAISE_SITE)Site, (FILTER_MODE)FilterMode);
            }
        }
        ExitProcess(EXIT_BAD_CASE);
    }

    GetModuleFileNameA(NULL, TestPath, sizeof(TestPath));
    for (Site = 0; Site < SiteCount; Site++)
    {
        for (FilterMode = 0; FilterMode < FilterCount; FilterMode++)
            ExitCodes[Site][FilterMode] = RunCase(TestPath, (RAISE_SITE)Site, (FILTER_MODE)FilterMode, &Shutdown[Site][FilterMode]);
    }

    for (Site = 0; Site < SiteCount; Site++)
    {
        for (FilterMode = 0; FilterMode < FilterCount; FilterMode++)
        {
            if (FilterMode == FilterSearch)
            {
                ok(ExitCodes[Site][FilterMode] != EXIT_RETURNED && ExitCodes[Site][FilterMode] != EXIT_RESUMED &&
                   ExitCodes[Site][FilterMode] != EXIT_NO_RAISE &&
                   (ExitCodes[Site][FilterMode] != EXIT_CALLER_HANDLER) == (Site != SiteSend),
                   "%s/search: exit code %lx\n", SiteNames[Site], ExitCodes[Site][FilterMode]);
                continue;
            }
            ok(ExitCodes[Site][FilterMode] == ExpectedExitCode((RAISE_SITE)Site, (FILTER_MODE)FilterMode),
               "%s/%s: exit code %lx, expected %lx\n", SiteNames[Site], FilterNames[FilterMode],
               ExitCodes[Site][FilterMode], ExpectedExitCode((RAISE_SITE)Site, (FILTER_MODE)FilterMode));
            ExpectShutdown = Site == SiteSend || FilterMode != FilterExecute;
            ok(Shutdown[Site][FilterMode] == ExpectShutdown, "%s/%s: shutdown callbacks %s\n", SiteNames[Site],
               FilterNames[FilterMode], Shutdown[Site][FilterMode] ? "ran" : "did not run");
        }
    }
}
