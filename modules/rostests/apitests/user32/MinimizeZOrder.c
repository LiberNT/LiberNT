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

static LRESULT CALLBACK ZOrderProc(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam)
{
    if (Message == WM_WINDOWPOSCHANGED && Window == ZTrackedWindow)
        ZMinimizeFlags = ((WINDOWPOS *)lParam)->flags;
    return DefWindowProcW(Window, Message, wParam, lParam);
}

static void ZPump(void)
{
    DWORD Start = GetTickCount();
    MSG Msg;

    while (GetTickCount() - Start < 250)
    {
        while (PeekMessageW(&Msg, NULL, 0, 0, PM_REMOVE))
            DispatchMessageW(&Msg);
        Sleep(5);
    }
}

static char ZName(HWND Window)
{
    for (int i = 0; i < ZORDER_WINDOWS; i++)
    {
        if (ZWindows[i] == Window)
            return (char)('A' + i);
    }
    return '?';
}

static void ZCheck(const char *Step, const char *ExpectedOrder, char ExpectedForeground)
{
    char Order[ZORDER_WINDOWS + 1] = {0};
    int Count = 0;

    for (HWND Window = GetTopWindow(NULL); Window != NULL; Window = GetWindow(Window, GW_HWNDNEXT))
    {
        for (int i = 0; i < ZORDER_WINDOWS && Count < ZORDER_WINDOWS; i++)
        {
            if (Window == ZWindows[i])
                Order[Count++] = IsIconic(Window) ? (char)('a' + i) : (char)('A' + i);
        }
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
    ShowWindow(ZWindows[Index], Command);
    ZPump();
    ZCheck(Step, ExpectedOrder, ExpectedForeground);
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

    for (int i = 0; i < ZORDER_WINDOWS; i++)
        DestroyWindow(ZWindows[i]);
    UnregisterClassW(Class.lpszClassName, Class.hInstance);
}
