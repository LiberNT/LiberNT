/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Verify that system move and size commands respect mouse capture
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#define CAPTURE_BUTTON_ID 17

typedef struct _MOVE_MESSAGES
{
    UINT Entered;
    UINT Exited;
    UINT Clicked;
} MOVE_MESSAGES;

static LRESULT CALLBACK
MoveTestWindowProc(HWND Window, UINT Message, WPARAM WParam, LPARAM LParam)
{
    MOVE_MESSAGES *Messages = (MOVE_MESSAGES *)GetWindowLongPtrW(Window, GWLP_USERDATA);

    if (Message == WM_NCCREATE)
    {
        const CREATESTRUCTW *Create = (const CREATESTRUCTW *)LParam;
        SetWindowLongPtrW(Window, GWLP_USERDATA, (LONG_PTR)Create->lpCreateParams);
    }
    else if (Messages)
    {
        switch (Message)
        {
            case WM_ENTERSIZEMOVE:
                Messages->Entered++;
                break;
            case WM_EXITSIZEMOVE:
                Messages->Exited++;
                break;
            case WM_DRAWITEM:
                return TRUE;
            case WM_COMMAND:
                if (LOWORD(WParam) == CAPTURE_BUTTON_ID && HIWORD(WParam) == BN_CLICKED)
                    Messages->Clicked++;
                break;
        }
    }
    return DefWindowProcW(Window, Message, WParam, LParam);
}

static void
ExerciseSystemCommand(HWND Window, HWND Owner, UINT Command, MOVE_MESSAGES *Messages)
{
    HWND ReleaseTarget = Owner ? Owner : Window;
    HWND Captured;
    UINT Entered = Messages->Entered;
    UINT Exited = Messages->Exited;
    UINT ExpectedLoops = (Owner == NULL);
    MSG Release;
    BOOL Posted;

    if (Owner)
        SetCapture(Owner);
    Captured = GetCapture();
    ok(Captured == Owner, "Capture before command %#x, expected %p, got %p\n", Command, Owner, Captured);
    if (Captured != Owner)
    {
        if (Captured)
            ReleaseCapture();
        return;
    }
    Posted = PostMessageW(ReleaseTarget, WM_LBUTTONUP, 0, MAKELPARAM(8, 8));
    ok(Posted, "Release could not be queued for command %#x: %lu\n", Command, GetLastError());
    if (Posted)
    {
        SendMessageW(Window, WM_SYSCOMMAND, Command, 0);
        ok(Messages->Entered - Entered == ExpectedLoops,
           "Command %#x with capture %p entered %u loops\n",
           Command, Owner, Messages->Entered - Entered);
        ok(Messages->Exited - Exited == ExpectedLoops,
           "Command %#x with capture %p exited %u loops\n",
           Command, Owner, Messages->Exited - Exited);
        ok(GetCapture() == Owner, "Command %#x changed capture from %p to %p\n",
           Command, Owner, GetCapture());
        ok(!!PeekMessageW(&Release, ReleaseTarget, WM_LBUTTONUP, WM_LBUTTONUP, PM_REMOVE) == !!Owner,
           "Unexpected release delivery for command %#x with capture %p\n", Command, Owner);
    }
    if (GetCapture())
        ReleaseCapture();
}

static void
ExerciseCaptionWithPressedButton(HWND Window, HWND Button, MOVE_MESSAGES *Messages)
{
    UINT Clicks = Messages->Clicked;
    UINT Entered = Messages->Entered;
    POINT ButtonPoint = {8, 8};
    RECT Bounds;
    MSG Release;
    BOOL Posted, Pending;
    const LPARAM ClickPoint = MAKELPARAM(8, 8);

    if (!GetWindowRect(Window, &Bounds) || !ClientToScreen(Button, &ButtonPoint))
    {
        ok(FALSE, "Could not locate the caption and button: %lu\n", GetLastError());
        return;
    }
    SetCursorPos(ButtonPoint.x, ButtonPoint.y);
    SendMessageW(Button, WM_LBUTTONDOWN, MK_LBUTTON, ClickPoint);
    ok(GetCapture() == Button, "Button press did not establish capture\n");
    ok(SendMessageW(Button, BM_GETSTATE, 0, 0) & BST_PUSHED, "Button did not stay pressed\n");
    Posted = PostMessageW(Button, WM_LBUTTONUP, 0, ClickPoint);
    ok(Posted, "Could not queue button release: %lu\n", GetLastError());
    if (Posted)
    {
        SendMessageW(Window, WM_NCLBUTTONDOWN, HTCAPTION, MAKELPARAM(Bounds.left + 40, Bounds.top + 15));
        ok(Messages->Entered == Entered, "Caption entered a move loop during a button press\n");
        ok(GetCapture() == Button, "Caption took capture from the button\n");
        Pending = PeekMessageW(&Release, Button, WM_LBUTTONUP, WM_LBUTTONUP, PM_REMOVE);
        ok(Pending, "Caption consumed the queued button release\n");
        if (Pending)
            DispatchMessageW(&Release);
        ok(Messages->Clicked == Clicks + 1, "Button generated %u clicks\n", Messages->Clicked - Clicks);
        ok(GetCapture() == NULL, "Button release left capture set\n");
        ok(!(SendMessageW(Button, BM_GETSTATE, 0, 0) & BST_PUSHED), "Button release left it pressed\n");
    }
    else
    {
        SendMessageW(Button, WM_LBUTTONUP, 0, ClickPoint);
    }
    if (GetCapture())
        ReleaseCapture();
}

START_TEST(MoveSizeCapture)
{
    static const WCHAR ClassName[] = L"MoveCaptureTest";
    static const UINT Commands[] = {SC_MOVE, SC_SIZE | WMSZ_RIGHT};
    MOVE_MESSAGES Messages = {0};
    WNDCLASSW Class = {0};
    HWND Window, Button = NULL, Owners[3];
    POINT Cursor;
    UINT i, j;

    if (!GetCursorPos(&Cursor))
    {
        ok(FALSE, "Could not save cursor position: %lu\n", GetLastError());
        return;
    }
    Class.lpfnWndProc = MoveTestWindowProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = ClassName;
    if (!RegisterClassW(&Class))
    {
        ok(FALSE, "Could not register the test class: %lu\n", GetLastError());
        return;
    }
    Window = CreateWindowExW(WS_EX_TOPMOST, ClassName, L"Move and size",
                            WS_OVERLAPPEDWINDOW | WS_VISIBLE, 40, 40, 240, 180,
                            NULL, NULL, Class.hInstance, &Messages);
    if (Window)
        Button = CreateWindowW(L"BUTTON", L"Press", WS_CHILD | WS_VISIBLE | BS_OWNERDRAW,
                               15, 15, 80, 35, Window, (HMENU)UlongToHandle(CAPTURE_BUTTON_ID),
                               Class.hInstance, NULL);
    ok(Window && Button, "Could not create the test controls: %lu\n", GetLastError());
    if (Button)
    {
        SetForegroundWindow(Window);
        Owners[0] = NULL;
        Owners[1] = Window;
        Owners[2] = Button;
        for (i = 0; i < ARRAYSIZE(Commands); ++i)
            for (j = 0; j < ARRAYSIZE(Owners); ++j)
                ExerciseSystemCommand(Window, Owners[j], Commands[i], &Messages);
        ExerciseCaptionWithPressedButton(Window, Button, &Messages);
    }
    if (Window)
        DestroyWindow(Window);
    UnregisterClassW(ClassName, Class.hInstance);
    SetCursorPos(Cursor.x, Cursor.y);
}
