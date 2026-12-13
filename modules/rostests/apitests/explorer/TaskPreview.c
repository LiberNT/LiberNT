/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check that the taskbar preview of an UpdateLayeredWindow window shows the picture the screen shows
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#define COBJMACROS
#include <apitest.h>
#include <windows.h>
#include <commctrl.h>
#include <shellapi.h>
#include <shlobj.h>
#include <propsys.h>

#define PICTURE_WIDTH  240
#define PICTURE_HEIGHT 120
#define PICTURE_PIXEL  0xFFFF0000
#define PAINTED_COLOR  RGB(0, 0, 255)

static const GUID AppIdFormat = { 0x9f4c2855, 0x9f79, 0x4b39, { 0xa8, 0xd0, 0xe1, 0xd4, 0x2d, 0xe1, 0xd5, 0xf3 } };
static const GUID PropertyStoreId = { 0x886d8eeb, 0x8cf2, 0x4446, { 0x8d, 0x02, 0xcd, 0xba, 0x1d, 0xbd, 0xcf, 0x99 } };
static HWND TaskWindow, Toolbar, Preview;
static BOOL IconAsked;

static LRESULT CALLBACK LayeredProc(HWND Window, UINT Message, WPARAM WParam, LPARAM LParam)
{
    if (Message == WM_GETICON)
    {
        IconAsked = TRUE;
        return (LRESULT)LoadIconW(NULL, (LPCWSTR)IDI_APPLICATION);
    }
    if (Message == WM_PAINT)
    {
        PAINTSTRUCT Paint;
        HBRUSH Brush = CreateSolidBrush(PAINTED_COLOR);

        BeginPaint(Window, &Paint);
        FillRect(Paint.hdc, &Paint.rcPaint, Brush);
        EndPaint(Window, &Paint);
        DeleteObject(Brush);
        return 0;
    }
    return DefWindowProcW(Window, Message, WParam, LParam);
}

static BOOL CALLBACK FindTaskWindow(HWND Window, LPARAM Param)
{
    WCHAR Name[32];

    if (!GetClassNameW(Window, Name, ARRAYSIZE(Name)) || lstrcmpW(Name, L"MSTaskSwWClass"))
        return TRUE;
    *(HWND *)Param = Window;
    return FALSE;
}

static VOID CALLBACK PreviewShown(HWINEVENTHOOK Hook, DWORD Event, HWND Window, LONG Object, LONG Child, DWORD Thread,
                                  DWORD Time)
{
    WCHAR Name[32];

    if (Object == OBJID_WINDOW && GetClassNameW(Window, Name, ARRAYSIZE(Name)) && !lstrcmpW(Name, L"TrayTaskPreview"))
        Preview = Window;
}

static BOOL SetAppId(HWND Window, PCWSTR AppId)
{
    PROPERTYKEY Key = { AppIdFormat, 5 };
    IPropertyStore *Store;
    PROPVARIANT Value;
    HRESULT Result = SHGetPropertyStoreForWindow(Window, &PropertyStoreId, (void **)&Store);

    if (FAILED(Result))
        return FALSE;
    Value.vt = VT_LPWSTR;
    Value.pwszVal = (PWSTR)AppId;
    Result = IPropertyStore_SetValue(Store, &Key, &Value);
    IPropertyStore_Release(Store);
    return SUCCEEDED(Result);
}

static HBITMAP CreatePicture(HDC Dc, LONG Width, LONG Height, ULONG **Bits)
{
    BITMAPINFO Info = { { sizeof(BITMAPINFOHEADER), Width, -Height, 1, 32, BI_RGB } };

    return CreateDIBSection(Dc, &Info, DIB_RGB_COLORS, (void **)Bits, NULL, 0);
}

static BOOL ShowPicture(HWND Window)
{
    SIZE Size = { PICTURE_WIDTH, PICTURE_HEIGHT };
    POINT Origin = { 0, 0 };
    BLENDFUNCTION Blend = { AC_SRC_OVER, 0, 255, AC_SRC_ALPHA };
    HDC Dc = CreateCompatibleDC(NULL);
    ULONG *Bits = NULL;
    HBITMAP Bitmap = CreatePicture(Dc, Size.cx, Size.cy, &Bits);
    HGDIOBJ Old;
    BOOL Shown;

    if (!Bitmap)
    {
        DeleteDC(Dc);
        return FALSE;
    }
    for (LONG i = 0; i < Size.cx * Size.cy; i++)
        Bits[i] = PICTURE_PIXEL;
    Old = SelectObject(Dc, Bitmap);
    Shown = UpdateLayeredWindow(Window, NULL, NULL, &Size, Dc, &Origin, 0, &Blend, ULW_ALPHA);
    SelectObject(Dc, Old);
    DeleteObject(Bitmap);
    DeleteDC(Dc);
    return Shown;
}

static BOOL WaitFor(HANDLE Explorer, const BOOL *Asked, const HWND *Shown)
{
    MSG Message;

    while (Asked ? !*Asked : !*Shown)
    {
        if (MsgWaitForMultipleObjects(1, &Explorer, FALSE, INFINITE, QS_ALLINPUT) != WAIT_OBJECT_0 + 1)
            return FALSE;
        while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
        {
            TranslateMessage(&Message);
            DispatchMessageW(&Message);
        }
    }
    return TRUE;
}

static BOOL LastButton(HANDLE Explorer, RECT *Rect)
{
    INT Index = (INT)SendMessageW(Toolbar, TB_BUTTONCOUNT, 0, 0) - 1;
    RECT *Remote = VirtualAllocEx(Explorer, NULL, sizeof(*Rect), MEM_COMMIT, PAGE_READWRITE);
    SIZE_T Done = 0;
    BOOL Found;

    if (!Remote)
        return FALSE;
    Found = SendMessageW(Toolbar, TB_GETITEMRECT, Index, (LPARAM)Remote) &&
            ReadProcessMemory(Explorer, Remote, Rect, sizeof(*Rect), &Done) && Done == sizeof(*Rect);
    VirtualFreeEx(Explorer, Remote, 0, MEM_RELEASE);
    if (Found)
        MapWindowPoints(Toolbar, NULL, (POINT *)Rect, 2);
    return Found;
}

static VOID CheckPreview(VOID)
{
    HDC Dc = CreateCompatibleDC(NULL);
    LONG Width, Height, Picture = 0, Painted = 0;
    ULONG *Bits = NULL;
    HBITMAP Bitmap;
    HGDIOBJ Old;
    RECT Client;

    GetClientRect(Preview, &Client);
    Width = Client.right;
    Height = Client.bottom;
    Bitmap = CreatePicture(Dc, Width, Height, &Bits);
    ok(Bitmap != NULL, "A picture of %ldx%ld could not be created\n", Width, Height);
    if (Bitmap)
    {
        Old = SelectObject(Dc, Bitmap);
        ok(PrintWindow(Preview, Dc, PW_CLIENTONLY), "The preview could not be printed: %lu\n", GetLastError());
        GdiFlush();
        for (LONG i = 0; i < Width * Height; i++)
        {
            Picture += (Bits[i] & 0xFFFFFF) == (PICTURE_PIXEL & 0xFFFFFF);
            Painted += (Bits[i] & 0xFFFFFF) == 0x0000FF;
        }
        ok(Picture >= Width * Height / 4 && Painted == 0,
           "The %ldx%ld preview has %ld pixels of the window's picture and %ld of what its WM_PAINT draws\n",
           Width, Height, Picture, Painted);
        SelectObject(Dc, Old);
        DeleteObject(Bitmap);
    }
    DeleteDC(Dc);
}

START_TEST(TaskPreview)
{
    HWND Tray = FindWindowW(L"Shell_TrayWnd", NULL), Window;
    WNDCLASSW Class = { 0 };
    DWORD ProcessId = 0;
    HWINEVENTHOOK Hook;
    HANDLE Explorer;
    LRESULT Start;
    POINT Cursor;
    RECT Button;

    if (Tray)
        EnumChildWindows(Tray, FindTaskWindow, (LPARAM)&TaskWindow);
    Toolbar = TaskWindow ? FindWindowExW(TaskWindow, NULL, TOOLBARCLASSNAMEW, NULL) : NULL;
    if (!Toolbar)
    {
        win_skip("The taskbar has no task toolbar\n");
        return;
    }
    CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    GetWindowThreadProcessId(TaskWindow, &ProcessId);
    Explorer = OpenProcess(SYNCHRONIZE | PROCESS_VM_OPERATION | PROCESS_VM_READ, FALSE, ProcessId);
    ok(Explorer != NULL, "The explorer process could not be opened: %lu\n", GetLastError());
    Class.lpfnWndProc = LayeredProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = L"TaskPreview";
    RegisterClassW(&Class);
    Start = SendMessageW(Toolbar, TB_BUTTONCOUNT, 0, 0);
    Window = CreateWindowExW(WS_EX_APPWINDOW | WS_EX_LAYERED, L"TaskPreview", L"Layered picture", WS_POPUP, 40, 40,
                             PICTURE_WIDTH, PICTURE_HEIGHT, NULL, NULL, Class.hInstance, NULL);
    ok(Window != NULL && SetAppId(Window, L"LiberNT.Test.TaskPreview") && ShowPicture(Window),
       "The layered window could not be created: %lu\n", GetLastError());
    Hook = SetWinEventHook(EVENT_OBJECT_SHOW, EVENT_OBJECT_SHOW, NULL, PreviewShown, 0, 0, WINEVENT_OUTOFCONTEXT);
    ok(Hook != NULL, "The window events could not be hooked\n");
    GetCursorPos(&Cursor);
    if (Window && Hook && Explorer)
    {
        ShowWindow(Window, SW_SHOWNOACTIVATE);
        ok(WaitFor(Explorer, &IconAsked, NULL), "Explorer went away before it listed the window\n");
        SendMessageW(TaskWindow, WM_NULL, 0, 0);
        ok(SendMessageW(Toolbar, TB_BUTTONCOUNT, 0, 0) == Start + 1, "The taskbar has %d buttons instead of %d\n",
           (int)SendMessageW(Toolbar, TB_BUTTONCOUNT, 0, 0), (int)Start + 1);
        ok(GetForegroundWindow() != Window, "The window is in the foreground\n");
        if (LastButton(Explorer, &Button))
        {
            SetCursorPos((Button.left + Button.right) / 2, (Button.top + Button.bottom) / 2);
            ok(WaitFor(Explorer, NULL, &Preview), "Explorer went away before it showed a preview\n");
            if (Preview)
                CheckPreview();
        }
        else
        {
            ok(FALSE, "The button of the window was not found\n");
        }
    }
    SetCursorPos(Cursor.x, Cursor.y);
    if (Hook)
        UnhookWinEvent(Hook);
    if (Window)
        DestroyWindow(Window);
    UnregisterClassW(L"TaskPreview", GetModuleHandleW(NULL));
    if (Explorer)
        CloseHandle(Explorer);
    CoUninitialize();
}
