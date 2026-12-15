/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test when popup menus show the keyboard cues (access key underlines)
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"

#define CUE_WIDTH  120
#define CUE_HEIGHT 24
#define TOUCH_LIMIT 60000

static HMENU s_hMenu;
static UINT s_DrawState;
static BOOL s_Drawn, s_Seen;
static ULONG s_Pixels[CUE_WIDTH * CUE_HEIGHT];

static VOID
CaptureItem(HWND hwndMenu)
{
    BITMAPINFO Info = { { sizeof(Info.bmiHeader), CUE_WIDTH, -CUE_HEIGHT, 1, 32 } };
    HDC hdcMenu = GetDC(hwndMenu), hdcMem = CreateCompatibleDC(hdcMenu);
    PVOID Bits = NULL;
    HBITMAP hbm = CreateDIBSection(hdcMem, &Info, DIB_RGB_COLORS, &Bits, NULL, 0), hOld;
    RECT Item;
    POINT Origin;

    ZeroMemory(s_Pixels, sizeof(s_Pixels));
    if (hbm && Bits && GetMenuItemRect(NULL, s_hMenu, 0, &Item))
    {
        Origin.x = Item.left;
        Origin.y = Item.top;
        ScreenToClient(hwndMenu, &Origin);
        hOld = SelectObject(hdcMem, hbm);
        BitBlt(hdcMem, 0, 0, CUE_WIDTH, CUE_HEIGHT, hdcMenu, Origin.x, Origin.y, SRCCOPY);
        GdiFlush();
        CopyMemory(s_Pixels, Bits, sizeof(s_Pixels));
        SelectObject(hdcMem, hOld);
    }
    if (hbm)
        DeleteObject(hbm);
    DeleteDC(hdcMem);
    ReleaseDC(hwndMenu, hdcMenu);
}

static LRESULT CALLBACK
CueOwnerProc(HWND hwnd, UINT uMsg, WPARAM wParam, LPARAM lParam)
{
    if (uMsg == WM_ENTERIDLE && wParam == MSGF_MENU)
    {
        HWND hwndMenu = FindWindowW(L"#32768", NULL);

        if (!s_Seen && hwndMenu && IsWindowVisible(hwndMenu))
        {
            UpdateWindow(hwndMenu);
            CaptureItem(hwndMenu);
            s_Seen = TRUE;
            EndMenu();
        }
        return 0;
    }
    if (uMsg == WM_MEASUREITEM)
    {
        MEASUREITEMSTRUCT *pmis = (MEASUREITEMSTRUCT *)lParam;

        pmis->itemWidth = 80;
        pmis->itemHeight = 20;
        return TRUE;
    }
    if (uMsg == WM_DRAWITEM)
    {
        s_DrawState = ((DRAWITEMSTRUCT *)lParam)->itemState;
        s_Drawn = TRUE;
        return TRUE;
    }
    return DefWindowProcW(hwnd, uMsg, wParam, lParam);
}

static BOOL
ShowMenu(HWND hwnd, UINT Flags, PCWSTR Text)
{
    s_hMenu = CreatePopupMenu();
    AppendMenuW(s_hMenu, Flags, 100, Text);
    s_Seen = s_Drawn = FALSE;
    s_DrawState = 0;
    TrackPopupMenu(s_hMenu, 0, 100, 100, 0, hwnd, NULL);
    DestroyMenu(s_hMenu);
    s_hMenu = NULL;
    return s_Seen;
}

static BOOL
OwnerDrawHidesCues(HWND hwnd)
{
    ok(ShowMenu(hwnd, MF_OWNERDRAW, (PCWSTR)(ULONG_PTR)1), "The owner-drawn menu did not open\n");
    ok(s_Drawn, "The owner-drawn item was not drawn\n");
    return (s_DrawState & ODS_NOACCEL) != 0;
}

static BOOL
TextShowsCues(HWND hwnd)
{
    static ULONG Plain[CUE_WIDTH * CUE_HEIGHT];

    ok(ShowMenu(hwnd, MF_STRING, L"Abcdef"), "The plain menu did not open\n");
    CopyMemory(Plain, s_Pixels, sizeof(Plain));
    ok(ShowMenu(hwnd, MF_STRING, L"&Abcdef"), "The menu with an access key did not open\n");
    return memcmp(Plain, s_Pixels, sizeof(Plain)) != 0;
}

static VOID
SendMouseMove(VOID)
{
    INPUT Mouse = { INPUT_MOUSE };

    Mouse.mi.dx = 1;
    Mouse.mi.dwFlags = MOUSEEVENTF_MOVE;
    ok(SendInput(1, &Mouse, sizeof(INPUT)) == 1, "The mouse move could not be sent, error %lu\n", GetLastError());
}

static VOID
SendShiftTap(VOID)
{
    INPUT Key[2] = { { INPUT_KEYBOARD }, { INPUT_KEYBOARD } };

    Key[0].ki.wVk = VK_SHIFT;
    Key[1].ki.wVk = VK_SHIFT;
    Key[1].ki.dwFlags = KEYEVENTF_KEYUP;
    ok(SendInput(2, Key, sizeof(INPUT)) == 2, "The key tap could not be sent, error %lu\n", GetLastError());
}

static BOOL
SendTouchTap(HWND hwnd)
{
    POINTER_TOUCH_INFO Touch = { { PT_TOUCH } };
    INPUT_MESSAGE_SOURCE Source = { IMDT_UNAVAILABLE };
    UINT_PTR Limit;
    BOOL Arrived = FALSE;
    MSG Msg;

    if (!InitializeTouchInjection(1, TOUCH_FEEDBACK_NONE))
    {
        skip("No touch injection, error %lu\n", GetLastError());
        return FALSE;
    }
    Touch.pointerInfo.ptPixelLocation.x = Touch.pointerInfo.ptPixelLocation.y = 20;
    Touch.pointerInfo.pointerFlags = POINTER_FLAG_DOWN | POINTER_FLAG_INRANGE | POINTER_FLAG_INCONTACT;
    if (!InjectTouchInput(1, &Touch))
    {
        ok(0, "The touch down could not be sent, error %lu\n", GetLastError());
        return FALSE;
    }
    Touch.pointerInfo.pointerFlags = POINTER_FLAG_UP;
    if (!InjectTouchInput(1, &Touch))
    {
        ok(0, "The touch up could not be sent, error %lu\n", GetLastError());
        return FALSE;
    }
    /* Only a lost button-up reaches this limit */
    Limit = SetTimer(NULL, 0, TOUCH_LIMIT, NULL);
    ok(Limit != 0, "The limit for the touch could not be set, error %lu\n", GetLastError());
    while (Limit && !Arrived && GetMessageW(&Msg, NULL, 0, 0) > 0 &&
           !(Msg.hwnd == NULL && Msg.message == WM_TIMER && Msg.wParam == Limit))
    {
        if (Msg.hwnd == hwnd && Msg.message == WM_LBUTTONUP)
        {
            Arrived = GetCurrentInputMessageSource(&Source) && Source.deviceType == IMDT_TOUCH;
            ok(Arrived, "A button-up came from device type %d\n", Source.deviceType);
        }
        TranslateMessage(&Msg);
        DispatchMessageW(&Msg);
    }
    if (Limit)
        KillTimer(NULL, Limit);
    ok(Arrived, "The touch tap sent no button-up to the window\n");
    return Arrived;
}

START_TEST(MenuKeyboardCues)
{
    WNDCLASSW Class = { 0 };
    BOOL Cues = FALSE;
    HWND hwnd;

    Class.lpfnWndProc = CueOwnerProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = L"MenuKeyboardCues";
    RegisterClassW(&Class);
    hwnd = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_TOPMOST, Class.lpszClassName, L"Cues", WS_POPUP | WS_VISIBLE, 0, 0, 40, 40, NULL,
                           NULL, Class.hInstance, NULL);
    ok(hwnd != NULL, "The owner window could not be created\n");
    if (!hwnd)
        return;
    SetForegroundWindow(hwnd);
    SystemParametersInfoW(SPI_GETKEYBOARDCUES, 0, &Cues, 0);
    SystemParametersInfoW(SPI_SETKEYBOARDCUES, 0, (PVOID)(ULONG_PTR)FALSE, 0);

    SendMouseMove();
    SendMessageW(hwnd, WM_CHANGEUISTATE, MAKEWPARAM(UIS_SET, UISF_HIDEACCEL), 0);
    ok(OwnerDrawHidesCues(hwnd), "An owner-drawn item of a mouse-opened menu is drawn without ODS_NOACCEL\n");
    ok(!TextShowsCues(hwnd), "A mouse-opened menu underlines its access keys\n");

    SendMessageW(hwnd, WM_CHANGEUISTATE, MAKEWPARAM(UIS_CLEAR, UISF_HIDEACCEL), 0);
    ok(OwnerDrawHidesCues(hwnd), "The owner's keyboard cue state cleared ODS_NOACCEL of a mouse-opened menu\n");
    ok(!TextShowsCues(hwnd), "The owner's keyboard cue state made a mouse-opened menu underline its access keys\n");
    SendMessageW(hwnd, WM_CHANGEUISTATE, MAKEWPARAM(UIS_SET, UISF_HIDEACCEL), 0);

    SystemParametersInfoW(SPI_SETKEYBOARDCUES, 0, (PVOID)(ULONG_PTR)TRUE, 0);
    ok(OwnerDrawHidesCues(hwnd), "With keyboard cues always on, a mouse-opened menu's owner-drawn item lost ODS_NOACCEL\n");
    ok(TextShowsCues(hwnd), "With keyboard cues always on, a menu does not underline its access keys\n");
    SystemParametersInfoW(SPI_SETKEYBOARDCUES, 0, (PVOID)(ULONG_PTR)FALSE, 0);

    SendShiftTap();
    ok(!OwnerDrawHidesCues(hwnd), "An owner-drawn item of a menu opened after keyboard input gets ODS_NOACCEL\n");
    SendShiftTap();
    ok(TextShowsCues(hwnd), "A menu opened after keyboard input does not underline its access keys\n");

    SendMouseMove();
    ok(OwnerDrawHidesCues(hwnd), "An owner-drawn item of a menu opened after mouse input is drawn without ODS_NOACCEL\n");
    ok(!TextShowsCues(hwnd), "A menu opened after mouse input underlines its access keys\n");

    SendShiftTap();
    if (SendTouchTap(hwnd))
        ok(OwnerDrawHidesCues(hwnd), "An owner-drawn item of a menu opened after a touch tap is drawn without ODS_NOACCEL\n");

    SystemParametersInfoW(SPI_SETKEYBOARDCUES, 0, (PVOID)(ULONG_PTR)Cues, 0);
    DestroyWindow(hwnd);
}
