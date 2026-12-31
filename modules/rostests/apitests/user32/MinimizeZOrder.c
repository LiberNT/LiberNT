/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Z order and activation of top-level windows after ShowWindow minimize commands
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"

#define ZORDER_WINDOWS 4

static HWND ZWindows[ZORDER_WINDOWS];
static UINT ZMinimizeFlags;
static HWND ZTrackedWindow;
static HWND ZOtherWindow;
static HANDLE ZOtherDone, ZOtherActivated;

static LRESULT CALLBACK ZOrderProc(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam)
{
    if (Message == WM_WINDOWPOSCHANGED && Window == ZTrackedWindow)
        ZMinimizeFlags = ((WINDOWPOS *)lParam)->flags;
    if (Message == WM_ACTIVATE && LOWORD(wParam) != WA_INACTIVE && Window == ZOtherWindow)
        SetEvent(ZOtherActivated);
    return DefWindowProcW(Window, Message, wParam, lParam);
}

static void ZPump(void)
{
    MSG Msg;

    while (PeekMessageW(&Msg, NULL, 0, 0, PM_REMOVE))
        DispatchMessageW(&Msg);
}

static char ZName(HWND Window)
{
    for (int i = 0; i < ZORDER_WINDOWS; i++)
    {
        if (ZWindows[i] == Window)
            return (char)('A' + i);
    }
    return (Window != NULL && Window == ZOtherWindow) ? 'O' : '?';
}

static void ZCheck(const char *Step, const char *ExpectedOrder, char ExpectedForeground)
{
    char Order[ZORDER_WINDOWS + 2] = {0};
    int Count = 0;
    char Name;

    for (HWND Window = GetTopWindow(NULL); Window != NULL; Window = GetWindow(Window, GW_HWNDNEXT))
    {
        Name = ZName(Window);
        if (Name != '?' && Count <= ZORDER_WINDOWS)
            Order[Count++] = IsIconic(Window) ? (char)(Name - 'A' + 'a') : Name;
    }
    ok(!strcmp(Order, ExpectedOrder), "%s: order %s, expected %s\n", Step, Order, ExpectedOrder);
    ok(ZName(GetForegroundWindow()) == ExpectedForeground, "%s: foreground %c, expected %c\n", Step,
       ZName(GetForegroundWindow()), ExpectedForeground);
}

static void ZReset(void)
{
    for (int i = 0; i < ZORDER_WINDOWS; i++)
    {
        ShowWindow(ZWindows[i], SW_RESTORE);
        ZPump();
    }
    for (int i = 0; i < ZORDER_WINDOWS; i++)
    {
        SetForegroundWindow(ZWindows[i]);
        ZPump();
    }
    ZCheck("reset", "DCBA", 'D');
}

static void ZShow(const char *Step, int Index, int Command, const char *ExpectedOrder, char ExpectedForeground)
{
    if (ExpectedForeground == 'O')
        ResetEvent(ZOtherActivated);
    ShowWindow(ZWindows[Index], Command);
    ZPump();
    if (ExpectedForeground == 'O')
    {
        /* The other thread activates its window itself, and answers once it is done */
        while (MsgWaitForMultipleObjects(1, &ZOtherActivated, FALSE, INFINITE, QS_ALLINPUT) != WAIT_OBJECT_0)
            ZPump();
        SendMessageW(ZOtherWindow, WM_NULL, 0, 0);
        ZPump();
    }
    ZCheck(Step, ExpectedOrder, ExpectedForeground);
}

static DWORD WINAPI ZOtherThread(LPVOID Parameter)
{
    MSG Msg;

    ZOtherWindow = CreateWindowExW(0, L"MinimizeZOrder", L"other thread", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 250, 230, 300,
                                   200, NULL, NULL, GetModuleHandleW(NULL), NULL);
    ok(ZOtherWindow != NULL, "CreateWindowExW failed: %lu\n", GetLastError());
    SetEvent(ZOtherDone);
    while (GetMessageW(&Msg, NULL, 0, 0) > 0)
    {
        if (Msg.message == WM_APP)
        {
            SetForegroundWindow(ZOtherWindow);
            SetEvent(ZOtherDone);
        }
        else
        {
            DispatchMessageW(&Msg);
        }
    }
    DestroyWindow(ZOtherWindow);
    return 0;
}

static HWND ZFromName(char Name)
{
    return Name == 'O' ? ZOtherWindow : ZWindows[Name - 'A'];
}

static void ZActivate(char Name)
{
    if (Name == 'O')
    {
        PostThreadMessageW(GetWindowThreadProcessId(ZOtherWindow, NULL), WM_APP, 0, 0);
        ok(WaitForSingleObject(ZOtherDone, INFINITE) == WAIT_OBJECT_0, "no answer from the other thread\n");
    }
    else
    {
        SetForegroundWindow(ZFromName(Name));
    }
    ZPump();
    ok(ZName(GetForegroundWindow()) == Name, "foreground %c, expected %c\n", ZName(GetForegroundWindow()), Name);
}

/* The window that had the foreground before, the order from the top, and what the end of window D gives */
static void ZTestSuccessor(int Command, char Previous, const char *Order, const char *ExpectedOrder, char ExpectedForeground)
{
    char Step[64];

    ShowWindow(ZOtherWindow, SW_RESTORE);
    for (int i = 0; i < ZORDER_WINDOWS; i++)
    {
        ShowWindow(ZWindows[i], SW_RESTORE);
        ZPump();
    }
    ZActivate(Previous);
    ZActivate('D');
    for (int i = 0; Order[i] != 0; i++)
    {
        ok(SetWindowPos(ZFromName(Order[i]), i == 0 ? HWND_TOP : ZFromName(Order[i - 1]), 0, 0, 0, 0,
                        SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE), "SetWindowPos failed: %lu\n", GetLastError());
    }
    ZPump();
    sprintf(Step, "command %d after %c in %s", Command, Previous, Order);
    ZCheck(Step, Order, 'D');
    ZShow(Step, 3, Command, ExpectedOrder, ExpectedForeground);
}

static void ZTestSuccessors(void)
{
    static const int Commands[] = { SW_MINIMIZE, SW_FORCEMINIMIZE };
    HANDLE Thread;

    ZOtherDone = CreateEventW(NULL, FALSE, FALSE, NULL);
    ZOtherActivated = CreateEventW(NULL, FALSE, FALSE, NULL);
    Thread = CreateThread(NULL, 0, ZOtherThread, NULL, 0, NULL);
    ok(ZOtherDone != NULL && ZOtherActivated != NULL && Thread != NULL, "no other thread: %lu\n", GetLastError());
    if (ZOtherDone == NULL || ZOtherActivated == NULL || Thread == NULL)
        return;
    WaitForSingleObject(ZOtherDone, INFINITE);
    for (int i = 0; i < ARRAYSIZE(Commands); i++)
    {
        ZTestSuccessor(Commands[i], 'C', "DACBO", "CABOd", 'C');
        ZTestSuccessor(Commands[i], 'C', "DOCBA", "COBAd", 'C');
        ZTestSuccessor(Commands[i], 'O', "DBOCA", "BOCAd", 'B');
        ZTestSuccessor(Commands[i], 'O', "DACBO", "ACBOd", 'A');
        ZTestSuccessor(Commands[i], 'O', "DOCBA", "OCBAd", 'O');
    }
    ZTestSuccessor(SW_HIDE, 'C', "DACBO", "CDABO", 'C');
    ZTestSuccessor(SW_HIDE, 'C', "DOCBA", "CDOBA", 'C');
    ZTestSuccessor(SW_HIDE, 'O', "DBOCA", "ODBCA", 'O');
    ZTestSuccessor(SW_HIDE, 'O', "DACBO", "ODACB", 'O');
    ShowWindow(ZWindows[3], SW_SHOWNOACTIVATE);
    PostThreadMessageW(GetThreadId(Thread), WM_QUIT, 0, 0);
    WaitForSingleObject(Thread, INFINITE);
    CloseHandle(Thread);
    ZOtherWindow = NULL;
    CloseHandle(ZOtherActivated);
    CloseHandle(ZOtherDone);
}

START_TEST(MinimizeZOrder)
{
    WNDCLASSW Class = {0};

    Class.lpfnWndProc = ZOrderProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.hCursor = LoadCursorW(NULL, (LPCWSTR)IDC_ARROW);
    Class.lpszClassName = L"MinimizeZOrder";
    RegisterClassW(&Class);
    for (int i = 0; i < ZORDER_WINDOWS; i++)
    {
        ZWindows[i] = CreateWindowExW(0, Class.lpszClassName, L"z order", WS_OVERLAPPEDWINDOW | WS_VISIBLE,
                                      100 + 30 * i, 80 + 30 * i, 300, 200, NULL, NULL, Class.hInstance, NULL);
        ok(ZWindows[i] != NULL, "CreateWindowExW failed: %lu\n", GetLastError());
        ZPump();
    }
    ZReset();

    ZTrackedWindow = ZWindows[3];
    ZShow("minimize active top", 3, SW_MINIMIZE, "CBAd", 'C');
    ok(!(ZMinimizeFlags & SWP_NOZORDER), "minimize WM_WINDOWPOSCHANGED flags %#x carry SWP_NOZORDER\n", ZMinimizeFlags);
    ok(ZMinimizeFlags & SWP_NOACTIVATE, "minimize WM_WINDOWPOSCHANGED flags %#x lack SWP_NOACTIVATE\n", ZMinimizeFlags);
    ZTrackedWindow = NULL;
    ZShow("minimize next active top", 2, SW_MINIMIZE, "BAdc", 'B');
    ZReset();
    ZShow("minimize inactive middle", 1, SW_MINIMIZE, "CDAb", 'C');
    ZReset();
    ZShow("minimize inactive bottom", 0, SW_MINIMIZE, "CDBa", 'C');
    ZReset();
    ZShow("minimize inactive second", 2, SW_MINIMIZE, "DBAc", 'D');
    ZReset();
    ZShow("showminnoactive second", 2, SW_SHOWMINNOACTIVE, "DBAc", 'D');
    ZReset();
    ZShow("showminnoactive active top", 3, SW_SHOWMINNOACTIVE, "CBAd", 'D');
    ZReset();
    ZShow("showminimized middle", 1, SW_SHOWMINIMIZED, "bDCA", 'B');
    ZReset();
    ZShow("forceminimize active top", 3, SW_FORCEMINIMIZE, "CBAd", 'C');
    ZReset();
    ZShow("minimize all 1", 3, SW_MINIMIZE, "CBAd", 'C');
    ZShow("minimize all 2", 2, SW_MINIMIZE, "BAdc", 'B');
    ZShow("minimize all 3", 1, SW_MINIMIZE, "Adcb", 'A');
    ZShow("minimize all 4", 0, SW_MINIMIZE, "dcba", '?');
    ZShow("restore one", 1, SW_RESTORE, "Bdca", 'B');
    ZTestSuccessors();

    for (int i = 0; i < ZORDER_WINDOWS; i++)
        DestroyWindow(ZWindows[i]);
    UnregisterClassW(Class.lpszClassName, Class.hInstance);
}
