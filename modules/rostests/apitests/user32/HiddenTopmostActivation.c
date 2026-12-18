/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that positioning a hidden no-activate window of another thread keeps the foreground window active
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#define MAIN_CLASS L"HiddenTopmostActivationMain"
#define VEIL_CLASS L"HiddenTopmostActivationVeil"

enum
{
    STEP_CREATE,
    STEP_STYLES,
    STEP_POSITION,
    STEP_ANIMATE_SHOW,
    STEP_ANIMATE_HIDE,
    STEP_DESTROY,
    STEP_COUNT
};

typedef struct _VEIL_THREAD
{
    HANDLE Done;
    HANDLE Go;
    DWORD ExStyle;
    BOOL ShowFirst;
    BOOL Animate;
    HWND hWnd;
    BOOL Result[STEP_COUNT];
    BOOL Visible[STEP_COUNT];
    volatile LONG Abort;
} VEIL_THREAD, *PVEIL_THREAD;

static LONG Deactivations;
static LONG AppDeactivations;

static LRESULT CALLBACK
MainProc(HWND hWnd, UINT Message, WPARAM wParam, LPARAM lParam)
{
    if (Message == WM_ACTIVATE && LOWORD(wParam) == WA_INACTIVE)
        Deactivations++;
    if (Message == WM_ACTIVATEAPP && !wParam)
        AppDeactivations++;
    return DefWindowProcW(hWnd, Message, wParam, lParam);
}

static VOID
DrainMessages(VOID)
{
    MSG Msg;

    while (PeekMessageW(&Msg, NULL, 0, 0, PM_REMOVE))
    {
        TranslateMessage(&Msg);
        DispatchMessageW(&Msg);
    }
}

static BOOL
WaitPumping(HANDLE Event)
{
    for (;;)
    {
        DWORD Wait = MsgWaitForMultipleObjects(1, &Event, FALSE, 10000, QS_ALLINPUT);

        if (Wait == WAIT_OBJECT_0)
        {
            DrainMessages();
            return TRUE;
        }
        if (Wait != WAIT_OBJECT_0 + 1)
            return FALSE;
        DrainMessages();
    }
}

/* Reports a step and waits for the main thread; FALSE when the main thread stopped the test */
static BOOL
StepDone(PVEIL_THREAD Veil, UINT Step, BOOL Result)
{
    Veil->Result[Step] = Result;
    Veil->Visible[Step] = Veil->hWnd ? IsWindowVisible(Veil->hWnd) : FALSE;
    SignalObjectAndWait(Veil->Done, Veil->Go, INFINITE, FALSE);
    return !Veil->Abort;
}

static DWORD WINAPI
VeilThread(LPVOID Parameter)
{
    PVEIL_THREAD Veil = Parameter;
    HWND hWnd;

    hWnd = CreateWindowW(VEIL_CLASS, L"", 0, 0, 0, 0, 0, NULL, NULL, GetModuleHandleW(NULL), NULL);
    Veil->hWnd = hWnd;
    if (!StepDone(Veil, STEP_CREATE, hWnd != NULL) || !hWnd)
        goto Stop;

    SetWindowLongW(hWnd, GWL_STYLE, 0);
    SetWindowLongW(hWnd, GWL_EXSTYLE, Veil->ExStyle);
    if (Veil->ShowFirst)
        ShowWindow(hWnd, SW_SHOWNA);
    if (!StepDone(Veil, STEP_STYLES, (DWORD)GetWindowLongW(hWnd, GWL_EXSTYLE) == Veil->ExStyle))
        goto Stop;

    if (!StepDone(Veil, STEP_POSITION,
                  SetWindowPos(hWnd, HWND_TOPMOST, 0, 0,
                               GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN), 0)))
        goto Stop;

    if (Veil->Animate)
    {
        if (!StepDone(Veil, STEP_ANIMATE_SHOW, AnimateWindow(hWnd, 10, AW_BLEND)) ||
            !StepDone(Veil, STEP_ANIMATE_HIDE, AnimateWindow(hWnd, 10, AW_BLEND | AW_HIDE)))
            goto Stop;
    }

    Veil->hWnd = NULL;
    StepDone(Veil, STEP_DESTROY, DestroyWindow(hWnd));
    return 0;

Stop:
    Veil->hWnd = NULL;
    if (hWnd)
        DestroyWindow(hWnd);
    return 0;
}

static VOID
RunVeil(PCSTR Name, DWORD ExStyle, BOOL ShowFirst, BOOL Animate)
{
    static const PCSTR StepNames[STEP_COUNT] =
    {
        "CreateWindow", "SetWindowLong", "SetWindowPos HWND_TOPMOST", "AnimateWindow AW_BLEND",
        "AnimateWindow AW_BLEND | AW_HIDE", "DestroyWindow"
    };
    static const BOOL VisibleAfter[STEP_COUNT] = { FALSE, FALSE, FALSE, TRUE, FALSE, FALSE };
    BOOL Activates = !(ExStyle & WS_EX_NOACTIVATE);
    BOOL Visible, VeilActive;
    LONG Expected;
    HWND hwndVeil = NULL;
    PVEIL_THREAD Veil;
    HANDLE hThread = NULL;
    HWND hWnd;
    UINT Step;

    hWnd = CreateWindowExW(0, MAIN_CLASS, L"HiddenTopmostActivation", WS_OVERLAPPEDWINDOW,
                           100, 100, 300, 200, NULL, NULL, GetModuleHandleW(NULL), NULL);
    ok(hWnd != NULL, "%s: CreateWindowExW failed, error %lu\n", Name, GetLastError());
    if (!hWnd)
        return;
    ShowWindow(hWnd, SW_SHOWNORMAL);
    SetForegroundWindow(hWnd);
    DrainMessages();
    if (GetForegroundWindow() != hWnd)
    {
        skip("%s: the test window could not take the foreground\n", Name);
        DestroyWindow(hWnd);
        return;
    }
    ok(GetActiveWindow() == hWnd, "%s: the test window is not active\n", Name);

    /* On the heap: if the worker never exits, the fixture stays valid for it */
    Veil = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*Veil));
    ok(Veil != NULL, "%s: no memory for the veil thread\n", Name);
    if (!Veil)
    {
        DestroyWindow(hWnd);
        return;
    }
    Veil->Done = CreateEventW(NULL, FALSE, FALSE, NULL);
    Veil->Go = CreateEventW(NULL, FALSE, FALSE, NULL);
    ok(Veil->Done && Veil->Go, "%s: CreateEventW failed, error %lu\n", Name, GetLastError());
    Veil->ExStyle = ExStyle;
    Veil->ShowFirst = ShowFirst;
    Veil->Animate = Animate;
    Deactivations = 0;
    AppDeactivations = 0;
    if (Veil->Done && Veil->Go)
    {
        hThread = CreateThread(NULL, 0, VeilThread, Veil, 0, NULL);
        ok(hThread != NULL, "%s: CreateThread failed, error %lu\n", Name, GetLastError());
    }

    for (Step = 0; hThread && Step < STEP_COUNT; Step++)
    {
        if (!Animate && (Step == STEP_ANIMATE_SHOW || Step == STEP_ANIMATE_HIDE))
            continue;
        if (!WaitPumping(Veil->Done))
        {
            ok(FALSE, "%s: the veil thread did not finish %s\n", Name, StepNames[Step]);
            break;
        }
        ok(Veil->Result[Step], "%s: %s failed\n", Name, StepNames[Step]);
        Visible = VisibleAfter[Step] || (ShowFirst && Step >= STEP_STYLES && Step != STEP_DESTROY);
        ok(Veil->Visible[Step] == Visible, "%s: after %s the veil is %svisible\n",
           Name, StepNames[Step], Veil->Visible[Step] ? "" : "not ");
        if (Step == STEP_CREATE)
            hwndVeil = Veil->hWnd;
        VeilActive = Activates && Step >= STEP_POSITION && Step != STEP_DESTROY;
        Expected = Activates && Step >= STEP_POSITION;
        ok(GetForegroundWindow() == (VeilActive ? hwndVeil : hWnd),
           "%s: after %s the foreground window is %p, not %p\n",
           Name, StepNames[Step], GetForegroundWindow(), VeilActive ? hwndVeil : hWnd);
        ok(GetActiveWindow() == (VeilActive ? NULL : hWnd), "%s: after %s the active window is %p, not %p\n",
           Name, StepNames[Step], GetActiveWindow(), VeilActive ? NULL : hWnd);
        ok(Deactivations == Expected, "%s: after %s the test window got %ld WM_ACTIVATE WA_INACTIVE, not %ld\n",
           Name, StepNames[Step], Deactivations, Expected);
        ok(AppDeactivations == Expected, "%s: after %s the test window got %ld WM_ACTIVATEAPP FALSE, not %ld\n",
           Name, StepNames[Step], AppDeactivations, Expected);
        if (!Veil->Result[STEP_CREATE])
            break;
        SetEvent(Veil->Go);
    }

    if (hThread)
    {
        /* Release a worker that still waits after an early stop; it then ends without running more steps */
        InterlockedExchange(&Veil->Abort, TRUE);
        SetEvent(Veil->Go);
        while (MsgWaitForMultipleObjects(1, &hThread, FALSE, 10000, QS_ALLINPUT) == WAIT_OBJECT_0 + 1)
            DrainMessages();
        if (WaitForSingleObject(hThread, 0) != WAIT_OBJECT_0)
        {
            ok(FALSE, "%s: the veil thread did not exit\n", Name);
            CloseHandle(hThread);
            DestroyWindow(hWnd);
            return;
        }
        CloseHandle(hThread);
    }
    if (Veil->Done)
        CloseHandle(Veil->Done);
    if (Veil->Go)
        CloseHandle(Veil->Go);
    HeapFree(GetProcessHeap(), 0, Veil);
    DestroyWindow(hWnd);
    DrainMessages();
}

START_TEST(HiddenTopmostActivation)
{
    WNDCLASSW Class = { 0 };

    Class.lpfnWndProc = MainProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.hCursor = LoadCursorW(NULL, (LPCWSTR)IDC_ARROW);
    Class.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
    Class.lpszClassName = MAIN_CLASS;
    ok(RegisterClassW(&Class) != 0, "RegisterClassW main failed, error %lu\n", GetLastError());

    Class.lpfnWndProc = DefWindowProcW;
    Class.hbrBackground = GetStockObject(BLACK_BRUSH);
    Class.lpszClassName = VEIL_CLASS;
    ok(RegisterClassW(&Class) != 0, "RegisterClassW veil failed, error %lu\n", GetLastError());

    RunVeil("no-activate layered veil",
            WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, FALSE, TRUE);
    RunVeil("no-activate veil", WS_EX_NOACTIVATE, FALSE, FALSE);
    RunVeil("shown no-activate veil", WS_EX_NOACTIVATE, TRUE, FALSE);
    RunVeil("layered veil", WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_TOOLWINDOW, FALSE, FALSE);
    RunVeil("plain veil", 0, FALSE, FALSE);

    UnregisterClassW(VEIL_CLASS, GetModuleHandleW(NULL));
    UnregisterClassW(MAIN_CLASS, GetModuleHandleW(NULL));
}
