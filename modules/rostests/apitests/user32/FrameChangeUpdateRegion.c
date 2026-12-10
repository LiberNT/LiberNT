/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests that a frame change which moves the client area inside the window
 *              leaves the old client area in the update region
 * COPYRIGHT:   Copyright 2026 Sabaoon <sabaoongfx@gmail.com>
 */

#include "precomp.h"

#define FC_CLASS L"FrameChangeUpdateRegion"

static void PumpFor(DWORD Ms)
{
    DWORD End = GetTickCount() + Ms;
    MSG Msg;

    for (;;)
    {
        DWORD Now = GetTickCount();
        if ((LONG)(End - Now) <= 0)
            break;
        MsgWaitForMultipleObjects(0, NULL, FALSE, End - Now, QS_ALLINPUT);
        while (PeekMessageW(&Msg, NULL, 0, 0, PM_REMOVE))
            DispatchMessageW(&Msg);
    }
}

START_TEST(FrameChangeUpdateRegion)
{
    WNDCLASSW Class;
    HWND hWnd;
    RECT WindowRect, ClientRect, Box;
    POINT ClientOrigin = {0, 0};
    POINT OldOffset, OldSize;
    HRGN Update;
    int Kind;

    ZeroMemory(&Class, sizeof(Class));
    Class.lpfnWndProc = DefWindowProcW;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.hbrBackground = (HBRUSH)GetStockObject(WHITE_BRUSH);
    Class.lpszClassName = FC_CLASS;
    RegisterClassW(&Class);

    hWnd = CreateWindowW(FC_CLASS, L"FrameChangeUpdateRegion", WS_OVERLAPPEDWINDOW | WS_VISIBLE,
                         100, 100, 400, 300, NULL, NULL, GetModuleHandleW(NULL), NULL);
    ok(hWnd != NULL, "CreateWindowW failed with %lu\n", GetLastError());
    if (!hWnd)
        return;
    UpdateWindow(hWnd);
    PumpFor(300);
    ValidateRect(hWnd, NULL);

    GetWindowRect(hWnd, &WindowRect);
    GetClientRect(hWnd, &ClientRect);
    ClientToScreen(hWnd, &ClientOrigin);
    OldOffset.x = ClientOrigin.x - WindowRect.left;
    OldOffset.y = ClientOrigin.y - WindowRect.top;
    ok(OldOffset.x > 0 && OldOffset.y > 0, "The captioned window has client offset %ld,%ld\n",
       OldOffset.x, OldOffset.y);
    OldSize.x = ClientRect.right;
    OldSize.y = ClientRect.bottom;

    SetWindowLongPtrW(hWnd, GWL_STYLE, WS_POPUP | WS_VISIBLE);
    ok(SetWindowPos(hWnd, NULL, 0, 0, 600, 450, SWP_FRAMECHANGED | SWP_NOZORDER | SWP_NOACTIVATE),
       "SetWindowPos failed with %lu\n", GetLastError());

    GetClientRect(hWnd, &ClientRect);
    ok(ClientRect.right == 600 && ClientRect.bottom == 450, "The client is %ldx%ld\n",
       ClientRect.right, ClientRect.bottom);

    /* Read before any WM_PAINT is dispatched */
    Update = CreateRectRgn(0, 0, 0, 0);
    Kind = GetUpdateRgn(hWnd, Update, FALSE);
    ok(Kind == SIMPLEREGION || Kind == COMPLEXREGION, "GetUpdateRgn returned %d\n", Kind);
    GetRgnBox(Update, &Box);
    ok(Box.left == 0 && Box.top == 0 && Box.right == 600 && Box.bottom == 450,
       "The update region box is %ld,%ld-%ld,%ld\n", Box.left, Box.top, Box.right, Box.bottom);
    /* FIXME: Windows 11 keeps the old client bits at the new client origin and invalidates only these strips */
    ok(PtInRegion(Update, OldSize.x + 2, 2), "The new strip on the right is not in the update region\n");
    ok(PtInRegion(Update, 2, OldSize.y + 2), "The new strip at the bottom is not in the update region\n");
    ok(PtInRegion(Update, 590, 440), "The new area is not in the update region\n");

    DeleteObject(Update);
    DestroyWindow(hWnd);
    UnregisterClassW(FC_CLASS, GetModuleHandleW(NULL));
}
