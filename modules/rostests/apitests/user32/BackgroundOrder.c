/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Where the windows of a program in the background go, and which of them become active
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#include "precomp.h"

static HWND Front, Mid, Third, A, B, C, D;
static HANDLE Ready, Settled;

static HWND CreateEx(const WCHAR *Title, DWORD Style, DWORD ExStyle, HWND Owner)
{
    return CreateWindowExW(ExStyle, L"BackgroundOrder", Title, WS_OVERLAPPEDWINDOW | Style, 100, 100, 300, 200, Owner, NULL, GetModuleHandleW(NULL), NULL);
}

static void Act(HWND Window, char Action)
{
    static const struct { char Action; int Command; } Commands[] =
    {
        { '-', SW_MINIMIZE }, { '_', SW_SHOWMINNOACTIVE }, { '=', SW_FORCEMINIMIZE }, { '.', SW_SHOWMINIMIZED },
        { '+', SW_RESTORE }, { '^', SW_MAXIMIZE }, { 'n', SW_SHOWNORMAL }, { 'h', SW_HIDE }, { 's', SW_SHOW },
        { 'v', SW_SHOWNA }, { 'V', SW_SHOWNOACTIVATE },
    };
    static const struct { char Action; HWND After; UINT Flags; } Moves[] =
    {
        { 't', HWND_TOP, SWP_NOACTIVATE }, { 'T', HWND_TOPMOST, SWP_NOACTIVATE }, { 'm', HWND_TOP, 0 },
        { 'w', HWND_TOP, SWP_SHOWWINDOW }, { 'z', HWND_TOP, SWP_SHOWWINDOW | SWP_NOZORDER },
    };
    HDWP List;
    ULONG i;

    for (i = 0; i < ARRAYSIZE(Commands); i++)
    {
        if (Commands[i].Action == Action)
            ShowWindow(Window, Commands[i].Command);
    }
    for (i = 0; i < ARRAYSIZE(Moves); i++)
    {
        if (Moves[i].Action == Action)
            SetWindowPos(Window, Moves[i].After, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | Moves[i].Flags);
    }
    switch (Action)
    {
        case 'a':
            SetActiveWindow(Window);
            break;
        case 'b':
            BringWindowToTop(Window);
            break;
        case 'e':
            EnableWindow(Window, FALSE);
            break;
        case 'f':
            SetForegroundWindow(Window);
            break;
        case 'l':
            SetWindowPos(Window, D, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
            break;
        case 'p':
            SetWindowLongW(Window, GWL_EXSTYLE, 0);
            break;
        case 'd':
            DestroyWindow(Window);
            break;
        case 'B':
            List = DeferWindowPos(BeginDeferWindowPos(1), Window, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_SHOWWINDOW);
            EndDeferWindowPos(List);
            break;
        case 'L':
            LockSetForegroundWindow(LSFW_LOCK);
            break;
    }
}

static LRESULT CALLBACK Proc(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam)
{
    if (Message == WM_APP + 1)
    {
        HANDLE Event = OpenEventW(EVENT_MODIFY_STATE, FALSE, L"BackgroundOrderSettled");
        SetEvent(Event);
        CloseHandle(Event);
        return 0;
    }
    if (Message == WM_APP + 2)
        return SetWindowPos((HWND)wParam, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    if (Message == WM_APP + 3)
        return SetForegroundWindow(Window);
    if (Message == WM_APP + 4)
        return AllowSetForegroundWindow(wParam);
    if (Message == WM_APP + 5)
        return LockSetForegroundWindow(wParam);
    if (Message == WM_APP + 6)
    {
        Act((HWND)wParam, (char)lParam);
        return 0;
    }
    return DefWindowProcW(Window, Message, wParam, lParam);
}

static HWND Create(const WCHAR *Title, DWORD Style)
{
    return CreateEx(Title, Style, 0, NULL);
}

/* Visible, and never the foreground window of its own accord */
static HWND Quiet(void)
{
    return CreateEx(L"own", WS_VISIBLE, WS_EX_NOACTIVATE, NULL);
}

static void Pump(void)
{
    HANDLE Event = OpenEventW(EVENT_MODIFY_STATE, FALSE, L"BackgroundOrderReady");
    MSG Message;

    while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
        DispatchMessageW(&Message);
    SetEvent(Event);
    while (GetMessageW(&Message, NULL, 0, 0) && Message.message != WM_APP)
        DispatchMessageW(&Message);
}

static DWORD WINAPI OtherThread(PVOID Parameter)
{
    Create(L"mid", WS_VISIBLE);
    Create(L"front", WS_VISIBLE);
    Pump();
    return 0;
}

static DWORD WINAPI ThirdThread(PVOID Parameter)
{
    Create(L"third", WS_VISIBLE);
    Pump();
    return 0;
}

static char Name(HWND Window)
{
    return Window == Front ? 'F' : Window == Mid ? 'M' : Window == Third ? 't' : Window == A ? 'A' : Window == B ? 'B' :
           Window == C ? 'C' : Window == D ? 'D' : 0;
}

/* The windows of the test from the top down */
static const char *Order(void)
{
    static char Text[16];
    ULONG Count = 0;
    HWND Window;

    for (Window = GetTopWindow(NULL); Window != NULL && Count < ARRAYSIZE(Text) - 1; Window = GetWindow(Window, GW_HWNDNEXT))
    {
        if (Name(Window) != 0)
            Text[Count++] = Name(Window);
    }
    Text[Count] = 0;
    return Text;
}

/* The thread of the window has handled everything that happened to it before */
static void Settle(HWND Window)
{
    MSG Message;

    PostMessageW(Window, WM_APP + 1, 0, 0);
    WaitForSingleObject(Settled, INFINITE);
    /* A thread that does not read its messages for five seconds counts as hung */
    while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
        DispatchMessageW(&Message);
}

static void Expect(const char *Where, const char *Step, const char *Expected)
{
    Settle(Front);
    Settle(Third);
    ok(!strcmp(Order(), Expected), "%s: %s: the order is %s, expected %s\n", Where, Step, Order(), Expected);
}

static void DestroyOwn(void)
{
    HWND *All[] = { &D, &C, &B, &A };
    ULONG i;

    for (i = 0; i < ARRAYSIZE(All); i++)
    {
        if (*All[i] != NULL)
            DestroyWindow(*All[i]);
        *All[i] = NULL;
    }
}

static HWND *Variable(char Letter)
{
    return Letter == 'F' ? &Front : Letter == 'M' ? &Mid : Letter == 't' ? &Third : Letter == 'A' ? &A : Letter == 'B' ? &B :
           Letter == 'C' ? &C : &D;
}

/* Brings the named windows to the front one after the other; the last one is the foreground window, D is a tool window */
static void Setup(const char *Where, const char *Names)
{
    HWND *Window = NULL;

    DestroyOwn();
    SendMessageW(Front, WM_APP + 5, LSFW_UNLOCK, 0);
    for (; *Names; Names++)
    {
        Window = Variable(*Names);
        if (*Names >= 'A' && *Names <= 'D')
            *Window = CreateEx(L"own", WS_VISIBLE, *Names == 'D' ? WS_EX_TOOLWINDOW : 0, NULL);
        Settle(Front);
        Settle(Third);
        AllowSetForegroundWindow(ASFW_ANY);
        SendMessageW(Front, WM_APP + 4, ASFW_ANY, 0);
        SendMessageW(*Window, WM_APP + 3, 0, 0);
    }
    Settle(Front);
    Settle(Third);
    SendMessageW(Front, WM_APP + 5, LSFW_UNLOCK, 0);
    ok(GetForegroundWindow() == *Window, "%s: the foreground window is %p, not %p\n", Where, GetForegroundWindow(), *Window);
}

static void ToTop(HWND Window)
{
    SetWindowPos(Window, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
}

static void FrontBelow(HWND Window)
{
    SetWindowPos(Front, Window, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
}

static void TestNoOwnWindow(const char *Where)
{
    Setup(Where, "tMF");
    Expect(Where, "no own window", "FMt");
    C = Create(L"C", WS_VISIBLE);
    Expect(Where, "a new window goes below the foreground thread", "FMCt");

    Setup(Where, "MtF");
    Expect(Where, "a foreign window between", "FtM");
    C = Create(L"C", WS_VISIBLE);
    Expect(Where, "a new window goes below the last one of the foreground thread", "FtMC");

    Setup(Where, "MtF");
    FrontBelow(Third);
    Expect(Where, "a foreign window above", "tFM");
    C = Create(L"C", 0);
    Expect(Where, "a new hidden window", "tFMC");
    ShowWindow(C, SW_SHOWNOACTIVATE);
    Expect(Where, "it is shown", "tFMC");
}

static void TestOwnWindows(const char *Where)
{
    Setup(Where, "BAtMF");
    Expect(Where, "two own windows", "FMtAB");
    C = Create(L"C", WS_VISIBLE);
    Expect(Where, "a new window goes above the own ones", "FMtCAB");
    ok(GetForegroundWindow() == Front, "%s: a new window took the foreground\n", Where);

    Setup(Where, "BtAMF");
    Expect(Where, "a foreign window between the own ones", "FMAtB");
    ToTop(B);
    Expect(Where, "B to the top", "FMBAt");

    Setup(Where, "BAtMF");
    SendMessageW(Front, WM_APP + 2, (WPARAM)B, 0);
    Expect(Where, "the foreground thread moves B to the top", "FMtBA");
    BringWindowToTop(A);
    Expect(Where, "BringWindowToTop", "FMtAB");
    SetActiveWindow(B);
    Expect(Where, "SetActiveWindow", "FMtBA");

    Setup(Where, "BAMtF");
    ToTop(Third);
    Expect(Where, "the only window of a thread stays", "FtMAB");
    ToTop(Mid);
    Expect(Where, "a window of the foreground thread goes above all", "MFtAB");
}

static void TestOwnAbove(const char *Where)
{
    Setup(Where, "BtMAF");
    FrontBelow(A);
    Expect(Where, "A above the foreground window", "AFMtB");
    ToTop(A);
    Expect(Where, "A to the top", "AFMtB");
    ToTop(B);
    Expect(Where, "B to the top", "BAFMt");

    Setup(Where, "BtMAF");
    FrontBelow(A);
    ShowWindow(A, SW_HIDE);
    ToTop(B);
    Expect(Where, "a hidden window does not count", "AFMtB");
    C = Create(L"C", WS_VISIBLE);
    Expect(Where, "a new window next to a hidden one", "AFMtCB");
}

static void TestOtherBands(const char *Where)
{
    Setup(Where, "BAtMF");
    D = CreateEx(L"D", WS_VISIBLE, WS_EX_TOPMOST, NULL);
    C = Create(L"C", WS_VISIBLE);
    Expect(Where, "a topmost window does not count", "DFMtCAB");

    Setup(Where, "BAtMF");
    SetWindowPos(B, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    Expect(Where, "B topmost", "BFMtA");
    SetWindowPos(B, HWND_NOTOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    Expect(Where, "B no longer topmost", "BFMtA");

    Setup(Where, "BAtMF");
    D = CreateEx(L"D", WS_VISIBLE | WS_POPUP, 0, A);
    Expect(Where, "a window owned by A", "FMtDAB");
    ToTop(B);
    Expect(Where, "B above the owner and its window", "FMtBDA");
    ToTop(A);
    Expect(Where, "the owner with its window", "FMtDAB");
}

static void TestDesktopInFront(const char *Where)
{
    Setup(Where, "BAtMF");
    SetForegroundWindow(GetDesktopWindow());
    Expect(Where, "the desktop in front", "FMtAB");
    ToTop(B);
    Expect(Where, "B to the top without a foreground window", "FMtBA");
    C = Create(L"C", WS_VISIBLE);
    Expect(Where, "a new window without a foreground window", "FMtCBA");
}

static DWORD WINAPI QuietThread(PVOID Parameter)
{
    HANDLE Created = Parameter;
    MSG Message;

    C = Quiet();
    SetEvent(Created);
    while (GetMessageW(&Message, NULL, 0, 0) && Message.message != WM_APP)
        DispatchMessageW(&Message);
    return 0;
}

static void FrontToTop(void)
{
    SendMessageW(Front, WM_APP + 2, (WPARAM)Front, 0);
}

/* Takes the foreground once with a new window and gives it back */
static HWND UseRight(void)
{
    HWND Window = Create(L"own", WS_VISIBLE);

    ok(GetForegroundWindow() == Window, "right: the started process could not take the foreground\n");
    AllowSetForegroundWindow(ASFW_ANY);
    SendMessageW(Front, WM_APP + 3, 0, 0);
    Settle(Front);
    return Window;
}

static const struct
{
    const char *Name;
    const char *Order;
    BOOL Left;
}
RightCases[] =
{
    { "nothing", "FMt", TRUE },
    { "hidden", "AFMt", TRUE },
    { "quiet", "AFMt", FALSE },
    { "hidden twice", "BFAMt", TRUE },
    { "hidden, shown later", "FAMt", TRUE },
    { "hidden, to the top later", "AFMt", TRUE },
    { "quiet, destroyed, quiet", "FMBt", FALSE },
    { "quiet, to the top later", "FAMt", FALSE },
    { "quiet twice", "FBAMt", FALSE },
    { "quiet of two threads", "CFMAt", FALSE },
    { "quiet topmost", "AFMt", FALSE },
    { "window of another process to the top", "FMt", TRUE },
    { "used, allowed, quiet", "FMAt", FALSE },
    { "used, allowed, hidden", "FMAt", FALSE },
    { "used, hidden in the background, quiet", "FMAt", FALSE },
    { "foreground window hidden, quiet", "AFMt", FALSE },
    { "locked, quiet", "AFMt", FALSE },
    { "locked, hidden", "AFMt", TRUE },
    { "hidden, shown by SetWindowPos, hidden", "BFAMt", TRUE },
    { "hidden and quiet, moved", "AFMt", FALSE },
    { "hidden and quiet, SW_SHOW", "AFMt", FALSE },
    { "hidden and quiet, SW_SHOWNOACTIVATE", "AFMt", TRUE },
    { "hidden and quiet, SW_SHOWNA, moved", "AFMt", FALSE },
};

/* Runs in a process that the foreground process has started: it may take the foreground once. Its windows go above all until it
 * does, or creates a visible window that is not activated. */
static void RightChild(int Case)
{
    HANDLE Thread = NULL;
    HWND Window;

    Front = FindWindowW(L"BackgroundOrder", L"front");
    Mid = FindWindowW(L"BackgroundOrder", L"mid");
    Third = FindWindowW(L"BackgroundOrder", L"third");
    A = B = C = D = INVALID_HANDLE_VALUE;
    switch (Case)
    {
        case 1:
            A = Create(L"own", 0);
            break;
        case 2:
            A = Quiet();
            break;
        case 3:
            A = Create(L"own", 0);
            FrontToTop();
            B = Create(L"own", 0);
            break;
        case 4:
            A = Create(L"own", 0);
            FrontToTop();
            ShowWindow(A, SW_SHOWNOACTIVATE);
            break;
        case 5:
            A = Create(L"own", 0);
            FrontToTop();
            ToTop(A);
            break;
        case 6:
            DestroyWindow(Quiet());
            B = Quiet();
            break;
        case 7:
            A = Quiet();
            FrontToTop();
            ToTop(A);
            break;
        case 8:
            A = Quiet();
            FrontToTop();
            B = Quiet();
            break;
        case 9:
            Thread = CreateThread(NULL, 0, QuietThread, Ready, 0, NULL);
            WaitForSingleObject(Ready, INFINITE);
            A = Quiet();
            break;
        case 10:
            A = CreateEx(L"own", WS_VISIBLE, WS_EX_NOACTIVATE | WS_EX_TOPMOST, NULL);
            break;
        case 11:
            ToTop(Third);
            break;
        case 12:
        case 13:
            DestroyWindow(UseRight());
            Settle(Front);
            ok(SendMessageW(Front, WM_APP + 4, GetCurrentProcessId(), 0), "right: AllowSetForegroundWindow failed\n");
            A = (Case == 12) ? Quiet() : Create(L"own", 0);
            break;
        case 14:
            Window = UseRight();
            ShowWindow(Window, SW_HIDE);
            A = Quiet();
            break;
        case 15:
            ShowWindow(Create(L"own", WS_VISIBLE), SW_HIDE);
            Settle(Front);
            ok(GetForegroundWindow() == Front, "right: the foreground did not return\n");
            A = Quiet();
            break;
        case 16:
        case 17:
            ok(SendMessageW(Front, WM_APP + 5, LSFW_LOCK, 0), "right: LockSetForegroundWindow failed\n");
            A = (Case == 16) ? Quiet() : Create(L"own", 0);
            SendMessageW(Front, WM_APP + 5, LSFW_UNLOCK, 0);
            break;
        case 18:
            A = Create(L"own", 0);
            SetWindowPos(A, HWND_TOP, 0, 0, 0, 0, SWP_SHOWWINDOW | SWP_NOACTIVATE | SWP_NOMOVE | SWP_NOSIZE);
            FrontToTop();
            B = Create(L"own", 0);
            break;
        case 19:
        case 20:
        case 21:
        case 22:
            A = CreateEx(L"own", 0, WS_EX_NOACTIVATE, NULL);
            if (Case == 22)
                Act(A, 'v');
            Act(A, Case == 20 ? 's' : Case == 21 ? 'V' : 'm');
            ok(GetForegroundWindow() == Front, "right: %s: the foreground window is %p\n", RightCases[Case].Name, GetForegroundWindow());
            ok(GetActiveWindow() == (Case == 21 ? NULL : A), "right: %s: the active window is %p\n", RightCases[Case].Name, GetActiveWindow());
            break;
    }
    ok(!strcmp(Order(), RightCases[Case].Order), "right: %s: the order is %s, expected %s\n", RightCases[Case].Name, Order(),
       RightCases[Case].Order);
    Window = Create(L"own", WS_VISIBLE);
    ok((GetForegroundWindow() == Window) == RightCases[Case].Left, "right: %s: the next window %s the foreground\n",
       RightCases[Case].Name, RightCases[Case].Left ? "did not take" : "took");
    if (Thread != NULL)
    {
        PostMessageW(C, WM_APP, 0, 0);
        WaitForSingleObject(Thread, INFINITE);
    }
}

static void TestRight(void)
{
    STARTUPINFOA Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Info;
    char **Arguments, Command[MAX_PATH + 40];
    ULONG i;

    winetest_get_mainargs(&Arguments);
    for (i = 0; i < ARRAYSIZE(RightCases); i++)
    {
        Setup("right", "tMF");
        sprintf(Command, "\"%s\" BackgroundOrder right %lu", Arguments[0], i);
        ok(CreateProcessA(NULL, Command, NULL, NULL, FALSE, 0, NULL, NULL, &Startup, &Info), "no process\n");
        winetest_wait_child_process(Info.hProcess);
        CloseHandle(Info.hThread);
        CloseHandle(Info.hProcess);
    }
}

/*
 * What a step does to a window is an action of Act, or: c creates a window, q one with WS_EX_NOACTIVATE, i and j the same
 * hidden, o a popup owned by A. F!, M! and t! have the thread of that window do the step.
 */
static const struct
{
    const char *Names;
    const char *Steps;
    const char *Order;
    char Foreground;
    char Active;
    /* The order in Windows PE, where it is another one */
    const char *Bare;
}
ActivationCases[] =
{
    { "BAtMF", "-A", "FMtBA", 'F', '-' },
    { "BAtMF", "-B", "AFMtB", 'A', 'A' },
    { "BAtMF", "_A", "FMtBA", 'F', '-' },
    { "BAtMF", "_B", "FMtAB", 'F', '-' },
    { "BAtMF", "=A", "FMtBA", 'F', '-' },
    { "BAtMF", "=B", "AFMtB", 'A', 'A' },
    { "BAtMF", "aA-A", "FMtBA", 'F', 'A' },
    { "BAtMF", "aA-B", "FMtAB", 'F', 'A' },
    { "BAtMF", "aB-A", "FMtBA", 'F', 'B' },
    { "BAtMF", "aB-B", "FMtAB", 'F', 'B' },
    { "BAtMF", "tB-B", "AFMtB", 'A', 'A' },
    { "BAtMF", "eA-B", "FMtAB", 'F', '-' },
    { "BAtMF", "hA-B", "FMtAB", 'F', '-' },
    { "BAtMF", "TA-B", "AFMtB", 'A', 'A' },
    { "BAtMF", "dA-B", "FMtB", 'F', '-' },
    { "BAtMF", "_B-B", "FMtAB", 'F', '-' },
    { "BAtMF", "F!-B", "MFtAB", 'M', '-' },
    { "BACtMF", "-B", "CFMtAB", 'C', 'C' },
    { "BACtMF", "-A", "CFMtBA", 'C', 'C' },
    { "BACtMF", "aB-A", "FMtBCA", 'F', 'B' },
    { "BACtMF", "aAaB-C", "AFMtBC", 'A', 'A' },
    { "BACtMF", "lC-B", "CFMtAB", 'C', 'C' },
    { "BACtMF", "dC-B", "FMtAB", 'F', '-' },
    { "BACtMF", "fB-A", "BFMtCA", 'B', 'B' },
    { "BACtMF", "fC-B", "CFMtAB", 'C', 'C' },
    { "BACtMF", "aBfB-A", "BFMtCA", 'B', 'B' },
    { "BACtMF", "aBdB-A", "FMtCA", 'F', '-' },
    { "BACtMF", "aAaBdB-C", "AFMtC", 'A', 'A' },
    { "BACtMF", "aAaBhB-C", "AFMtBC", 'A', 'A' },
    { "BDtMF", "-B", "FMtDB", 'F', '-' },
    { "BADtMF", "-B", "FMtDAB", 'F', '-' },
    { "tMFDCBA", "pDlB-D", "BACFMtD", 'B', 'B' },
    { "tMFDCBA", "pD-B", "ACDFMtB", 'A', 'A' },
    { "tMFDCBA", "pD-C", "BADFMtC", 'B', 'B' },
    { "tMFDCBA", "pDaDaA-B", "DACFMtB", 'D', 'D' },
    { "tMFDCBA", "pDeB-D", "ABCFMtD", 'A', 'A' },
    { "tMFDCBA", "pDdB-D", "ACFMtD", 'A', 'A' },
    { "tMFDCBA", "pDhA-D", "BACFMtD", 'B', 'B' },
    { "tMFDCBA", "pDdA-D", "BCFMtD", 'B', 'B' },
    { "tMFDCBA", "pD-A-D", "BCFMtAD", 'B', 'B' },
    { "tMFDCBA", "-B", "ACDFMtB", 'A', 'A' },
    { "BAtMF", "_A+A", "FMtAB", 'F', 'A' },
    { "BAtMF", "_AnA", "FMtAB", 'F', 'A' },
    { "BAtMF", "_A^A", "FMtAB", 'F', 'A' },
    { "BAtMF", "-A+A", "FMtAB", 'F', 'A' },
    { "BAtMF", "aB_A+A", "FMtAB", 'F', 'A' },
    { "BAtMF", "aA-A+A", "FMtAB", 'F', 'A' },
    { "BAtMF", "aA.A+A", "FMtAB", 'F', 'A' },
    { "BAtMF", "_A+A_B+B", "FMtBA", 'F', 'B' },
    { "BAtMF", "_A+AcC", "FMtCAB", 'F', 'C' },
    { "BAtMF", "hB_A+A", "AFMtB", 'A', 'A' },
    { "BAtMF", "_B_A+A", "AFMtB", 'A', 'A' },
    { "BAtMF", "t!+A", "FMtAB", 'F', '-' },
    { "BAtMF", "_At!+A", "FMtAB", 'F', 'A' },
    { "BAtMF", "_AF!+A", "AFMtB", 'A', 'A' },
    { "BAtMF", "_AM!^A", "AFMtB", 'A', 'A' },
    { "BAtMF", "_At!^A", "FMtAB", 'F', 'A' },
    { "AtMF", "_A+A", "AFMt", 'A', 'A' },
    { "AtMF", "_A^A", "AFMt", 'A', 'A' },
    { "AtMF", "_AVA", "FMtA", 'F', '-' },
    { "AtMF", "_ALF+A", "FMtA", 'F', 'A' },
    { "AtMF", "_AaA+A", "AFMt", 'A', 'A' },
    { "AtMF", "TA_A+A", "AFMt", 'A', 'A' },
    { "AtMF", "_At!+A", "AFMt", 'A', 'A' },
    { "AtMF", "_AF!+A", "AFMt", 'A', 'A' },
    { "AtMF", "qB_A+A", "FMtAB", 'F', 'A' },
    { "AtMF", "oB_A+A", "BAFMt", 'A', 'A' },
    { "DAtMF", "_A+A", "FMtAD", 'F', 'A' },
    { "tMF", "qA_A+A", "AFMt", 'A', 'A' },
    { "tMFA", "-A", "FMtA", 'F', '-' },
    { "tMFA", "-A+A", "AFMt", 'A', 'A' },
    { "tMFA", "-A+A-A+A", "AFMt", 'A', 'A' },
    { "tMFA", "-AcC", "FMtCA", 'F', 'C' },
    { "tMFA", "-AcC+A", "FMtAC", 'F', 'A' },
    { "tMFA", "-AcCdC+A", "AFMt", 'A', 'A' },
    { "tMFA", "-AfF+A", "AFMt", 'A', 'A' },
    { "tMFA", "-AfM+A", "AMFt", 'A', 'A' },
    { "tMFA", "-Aft+A", "AtFM", 'A', 'A' },
    { "tMFA", "=A+A", "AFMt", 'A', 'A' },
    { "tMFA", "fF_A+A", "AFMt", 'A', 'A' },
    { "tMFA", "fF-A+A", "AFMt", 'A', 'A' },
    { "tMFA", ".AfF+A", "AFMt", 'A', 'A' },
    { "tMFA", "_AfF+A", "AFMt", 'A', 'A' },
    { "tMFA", "-AaA+A", "AFMt", 'A', 'A' },
    { "tMFA", "-AfA", "AFMt", 'A', 'A' },
    { "tMFA", "iC-AsC", "FCMtA", 'F', 'C', "CFMtA" },
    { "tMFA", "iC-AvCfC", "CFMtA", 'C', 'C' },
    { "tMFA", "iC_C-A+C+A", "ACFMt", 'A', 'A' },
    { "tMFBA", "-A", "BFMtA", 'B', 'B' },
    { "tMFBA", "-A+A", "ABFMt", 'A', 'A' },
    { "tMFBA", "-AcC", "CBFMtA", 'C', 'C' },
    { "tMFBA", "-AfF+A", "FABMt", 'F', 'A' },
    { "tMFBA", "_AfF+A", "FABMt", 'F', 'A' },
    { "tMFBA", "=A+A", "ABFMt", 'A', 'A' },
    { "tMFA", "hA", "FAMt", 'F', '-', "AFMt" },
    { "tMFA", "hAsA", "AFMt", 'A', 'A' },
    { "tMFA", "hAcC", "CFAMt", 'C', 'C', "CAFMt" },
    { "tMFA", "hAfFsA", "AFMt", 'A', 'A' },
    { "tMFA", "dAcC", "CFMt", 'C', 'C' },
    { "tMFBA", "hA", "BAFMt", 'B', 'B' },
    { "tMFBA", "hAsA", "ABFMt", 'A', 'A' },
    { "tMFBA", "hAcC", "CBAFMt", 'C', 'C' },
    { "tMFBA", "hAfFsA", "FABMt", 'F', 'A' },
    { "tMFDA", "hA", "DAFMt", 'D', 'D' },
    { "tMFDA", "hAsA", "ADFMt", 'A', 'A' },
    { "tMFDA", "hAcC", "CDAFMt", 'C', 'C' },
    { "tMFDA", "dA", "DFMt", 'D', 'D' },
    { "tMFDA", "dAcC", "CDFMt", 'C', 'C' },
    { "tMFDA", "-A", "FDMtA", 'F', '-' },
    { "tMFDA", "-A+A", "FADMt", 'F', 'A' },
    { "tMFDA", "hAfFsA", "FADMt", 'F', 'A' },
    { "tMFDA", "fDhDsD", "DAFMt", 'D', 'D' },
    { "tMF", "qAfA", "AFMt", 'A', 'A' },
    { "tMF", "qAfAfFfA", "AFMt", 'A', 'A' },
    { "tMF", "qAfAfFmA", "FAMt", 'F', 'A' },
    { "tMF", "qAfAfFsA", "FAMt", 'F', '-' },
    { "tMFB", "jAmA", "ABFMt", 'A', 'A' },
    { "tMFB", "jAvAmA", "ABFMt", 'A', 'A' },
    { "tMFB", "jAwA", "ABFMt", 'A', 'A' },
    { "tMFB", "jAzA", "ABFMt", 'A', 'A' },
    { "tMFB", "jA_A+A", "ABFMt", 'A', 'A' },
    { "tMFB", "jAvA^A", "ABFMt", 'A', 'A' },
    { "tMFB", "jAsA", "ABFMt", 'A', 'A' },
    { "tMFB", "jAnA", "ABFMt", 'A', 'A' },
    { "tMFB", "jAvAbA", "ABFMt", 'A', 'A' },
    { "tMFB", "jABA", "ABFMt", 'A', 'A' },
    { "tMFB", "iAmA", "ABFMt", 'A', 'A' },
    { "tMFB", "iAvAmA", "ABFMt", 'A', 'A' },
    { "tMFB", "iAwA", "ABFMt", 'A', 'A' },
    { "tMFB", "iAzA", "ABFMt", 'A', 'A' },
    { "tMFB", "iA_A+A", "ABFMt", 'A', 'A' },
    { "tMFB", "iAvA^A", "ABFMt", 'A', 'A' },
    { "tMFB", "iAsA", "ABFMt", 'A', 'A' },
    { "tMFB", "iAnA", "ABFMt", 'A', 'A' },
    { "tMFB", "iAvAbA", "ABFMt", 'A', 'A' },
    { "tMFB", "iABA", "ABFMt", 'A', 'A' },
    { "BtMF", "jAmA", "FMtAB", 'F', 'A' },
    { "BtMF", "jAvAmA", "FMtAB", 'F', 'A' },
    { "BtMF", "jAwA", "FMtAB", 'F', 'A' },
    { "BtMF", "jAzA", "FMtAB", 'F', 'A' },
    { "BtMF", "jA_A+A", "FMtAB", 'F', 'A' },
    { "BtMF", "jAvA^A", "FMtAB", 'F', 'A' },
    { "BtMF", "jAsA", "FMtAB", 'F', 'A' },
    { "BtMF", "jAnA", "FMtAB", 'F', 'A' },
    { "BtMF", "jAvAbA", "FMtAB", 'F', 'A' },
    { "BtMF", "jABA", "FMtAB", 'F', 'A' },
    { "BtMF", "iAmA", "FMtAB", 'F', 'A' },
    { "BtMF", "iAvAmA", "FMtAB", 'F', 'A' },
    { "BtMF", "iAwA", "FMtAB", 'F', 'A' },
    { "BtMF", "iAzA", "FMtAB", 'F', 'A' },
    { "BtMF", "iA_A+A", "FMtAB", 'F', 'A' },
    { "BtMF", "iAvA^A", "FMtAB", 'F', 'A' },
    { "BtMF", "iAsA", "FMtAB", 'F', 'A' },
    { "BtMF", "iAnA", "FMtAB", 'F', 'A' },
    { "BtMF", "iAvAbA", "FMtAB", 'F', 'A' },
    { "BtMF", "iABA", "FMtAB", 'F', 'A' },
    { "BtMF", "aBqA", "FMtAB", 'F', 'A' },
    { "tMFB", "qA", "ABFMt", 'A', 'A' },
    { "tMF", "jABA", "AFMt", 'F', 'A' },
    { "AtMF", "hAF!sA", "AFMt", 'A', 'A' },
    { "AtMF", "F!mA", "AFMt", 'A', 'A' },
    { "AtMF", "F!bA", "AFMt", 'A', 'A' },
    { "AtMF", "hAF!wA", "AFMt", 'A', 'A' },
    { "AtMF", "aA_AF!+A", "AFMt", 'A', 'A' },
    { "AtMF", "hAt!sA", "FMtA", 'F', '-' },
    { "AtMF", "t!mA", "FMtA", 'F', '-' },
    { "AtMF", "t!bA", "FMtA", 'F', '-' },
    { "AtMF", "hAt!wA", "FMtA", 'F', '-' },
    { "AtMF", "aA_At!+A", "AFMt", 'A', 'A' },
    { "AtMF", "hAM!sA", "AFMt", 'A', 'A' },
    { "AtMF", "M!mA", "AFMt", 'A', 'A' },
    { "AtMF", "M!bA", "AFMt", 'A', 'A' },
    { "AtMF", "hAM!wA", "AFMt", 'A', 'A' },
    { "AtMF", "aA_AM!+A", "AFMt", 'A', 'A' },
    { "BAtMF", "hAF!sA", "AFMtB", 'A', 'A' },
    { "BAtMF", "F!mA", "AFMtB", 'A', 'A' },
    { "BAtMF", "F!bA", "AFMtB", 'A', 'A' },
    { "BAtMF", "hAF!wA", "AFMtB", 'A', 'A' },
    { "BAtMF", "aA_AF!+A", "AFMtB", 'A', 'A' },
    { "BAtMF", "hAt!sA", "FMtAB", 'F', '-' },
    { "BAtMF", "t!mA", "FMtAB", 'F', '-' },
    { "BAtMF", "t!bA", "FMtAB", 'F', '-' },
    { "BAtMF", "hAt!wA", "FMtAB", 'F', '-' },
    { "BAtMF", "aA_At!+A", "FMtAB", 'F', 'A' },
    { "BAtMF", "hAM!sA", "AFMtB", 'A', 'A' },
    { "BAtMF", "M!mA", "AFMtB", 'A', 'A' },
    { "BAtMF", "M!bA", "AFMtB", 'A', 'A' },
    { "BAtMF", "hAM!wA", "AFMtB", 'A', 'A' },
    { "BAtMF", "aA_AM!+A", "AFMtB", 'A', 'A' },
    { "BAtMF", "hAtAvA", "FMtAB", 'F', '-' },
    { "tMFA", "iCfFtCvC", "FCAMt", 'F', '-' },
};

static char Letter(HWND Window)
{
    return Window == NULL ? '-' : Name(Window) != 0 ? Name(Window) : '?';
}

static void TestActivation(const char *Where)
{
    const char *Step;
    HWND By, *Window;
    ULONG i;

    /* Another process gives the same results, so a part of them is enough there */
    for (i = 0; i < ARRAYSIZE(ActivationCases); i += !strcmp(Where, "thread") ? 1 : 4)
    {
        Setup(Where, ActivationCases[i].Names);
        for (Step = ActivationCases[i].Steps; *Step; Step += 2)
        {
            By = NULL;
            if (Step[1] == '!')
            {
                By = *Variable(Step[0]);
                Step += 2;
            }
            Window = Variable(Step[1]);
            if (Step[0] == 'c' || Step[0] == 'q' || Step[0] == 'i' || Step[0] == 'j')
            {
                *Window = CreateEx(L"own", (Step[0] == 'c' || Step[0] == 'q') ? WS_VISIBLE : 0,
                                   (Step[0] == 'q' || Step[0] == 'j') ? WS_EX_NOACTIVATE : 0, NULL);
            }
            else if (Step[0] == 'o')
                *Window = CreateEx(L"own", WS_VISIBLE | WS_POPUP, 0, A);
            else if (By != NULL || Window == &Front || Window == &Mid || Window == &Third)
            {
                AllowSetForegroundWindow(ASFW_ANY);
                SendMessageW(By != NULL ? By : *Window, WM_APP + 6, (WPARAM)*Window, Step[0]);
            }
            else
                Act(*Window, Step[0]);
            if (Step[0] == 'd')
                *Window = NULL;
            Settle(Front);
            Settle(Third);
        }
        ok(!strcmp(Order(), ActivationCases[i].Order) ||
           broken(ActivationCases[i].Bare != NULL && !strcmp(Order(), ActivationCases[i].Bare)), "%s: %s %s: the order is %s, expected %s\n", Where,
           ActivationCases[i].Names, ActivationCases[i].Steps, Order(), ActivationCases[i].Order);
        ok(Letter(GetForegroundWindow()) == ActivationCases[i].Foreground, "%s: %s %s: the foreground window is %c, expected %c\n",
           Where, ActivationCases[i].Names, ActivationCases[i].Steps, Letter(GetForegroundWindow()), ActivationCases[i].Foreground);
        ok(Letter(GetActiveWindow()) == ActivationCases[i].Active, "%s: %s %s: the active window is %c, expected %c\n", Where,
           ActivationCases[i].Names, ActivationCases[i].Steps, Letter(GetActiveWindow()), ActivationCases[i].Active);
    }
}

static void Run(const char *Where, BOOL Activation)
{
    Front = FindWindowW(L"BackgroundOrder", L"front");
    Mid = FindWindowW(L"BackgroundOrder", L"mid");
    Third = FindWindowW(L"BackgroundOrder", L"third");
    ok(Front != NULL && Mid != NULL && Third != NULL, "%s: windows %p %p %p\n", Where, Front, Mid, Third);
    if (Front != NULL && Mid != NULL && Third != NULL)
    {
        if (Activation)
            TestActivation(Where);
        else
        {
            TestNoOwnWindow(Where);
            TestOwnWindows(Where);
            TestOwnAbove(Where);
            TestOtherBands(Where);
            TestDesktopInFront(Where);
        }
    }
    DestroyOwn();
}

static void Test(BOOL Activation)
{
    WNDCLASSW Class = { 0 };
    STARTUPINFOA Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Info;
    char **Arguments, Command[MAX_PATH + 40];
    HANDLE Thread, ThirdHandle;
    ANIMATIONINFO Animation = { sizeof(Animation) }, NoAnimation = { sizeof(NoAnimation) };
    int Count = winetest_get_mainargs(&Arguments);

    Class.lpfnWndProc = Proc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = L"BackgroundOrder";
    RegisterClassW(&Class);
    if (Count > 3)
    {
        Ready = OpenEventW(EVENT_ALL_ACCESS, FALSE, L"BackgroundOrderReady");
        Settled = OpenEventW(EVENT_ALL_ACCESS, FALSE, L"BackgroundOrderSettled");
        RightChild(atoi(Arguments[3]));
        return;
    }
    if (Count > 2)
    {
        OtherThread(NULL);
        return;
    }
    Ready = CreateEventW(NULL, FALSE, FALSE, L"BackgroundOrderReady");
    Settled = CreateEventW(NULL, FALSE, FALSE, L"BackgroundOrderSettled");
    ThirdHandle = CreateThread(NULL, 0, ThirdThread, NULL, 0, NULL);
    WaitForSingleObject(Ready, INFINITE);
    SystemParametersInfoW(SPI_GETANIMATION, sizeof(Animation), &Animation, 0);
    SystemParametersInfoW(SPI_SETANIMATION, sizeof(NoAnimation), &NoAnimation, 0);
    Thread = CreateThread(NULL, 0, OtherThread, NULL, 0, NULL);
    WaitForSingleObject(Ready, INFINITE);
    Run("thread", Activation);
    if (!Activation)
        TestRight();
    PostMessageW(Front, WM_APP, 0, 0);
    WaitForSingleObject(Thread, INFINITE);
    sprintf(Command, "\"%s\" BackgroundOrder other", Arguments[0]);
    ok(CreateProcessA(NULL, Command, NULL, NULL, FALSE, 0, NULL, NULL, &Startup, &Info), "no process\n");
    WaitForSingleObject(Ready, INFINITE);
    Run("process", Activation);
    PostMessageW(Front, WM_APP, 0, 0);
    winetest_wait_child_process(Info.hProcess);
    CloseHandle(Info.hThread);
    CloseHandle(Info.hProcess);
    PostMessageW(Third, WM_APP, 0, 0);
    WaitForSingleObject(ThirdHandle, INFINITE);
    SystemParametersInfoW(SPI_SETANIMATION, sizeof(Animation), &Animation, 0);
}

START_TEST(BackgroundOrder)
{
    Test(FALSE);
}

START_TEST(BackgroundRestore)
{
    Test(TRUE);
}
