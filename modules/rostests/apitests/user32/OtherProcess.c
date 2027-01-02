/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test for what a process may do with the objects of another one
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#include "precomp.h"

typedef struct _SHARED_OBJECTS
{
    HWND Window;
    HDC Dc;
    HDC WindowDc;
    HBITMAP Bitmap;
    HBRUSH Brush;
    HPEN Pen;
    HFONT Font;
    HRGN Region;
    HMENU Menu;
    DWORD ThreadId;
    LPARAM MenuKey;
    BOOL MenuSent;
} SHARED_OBJECTS;

static SHARED_OBJECTS *Shared;
static HWND Mine;
static HANDLE Ready;

static LRESULT CALLBACK
OtherProc(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam)
{
    if (Message == WM_SYSCOMMAND && (wParam & 0xFFF0) == SC_KEYMENU)
    {
        Shared->MenuKey = lParam;
        Shared->MenuSent = InSendMessage();
        SetEvent(Ready);
        return 0;
    }
    return DefWindowProcW(Window, Message, wParam, lParam);
}

static void
HoldObjects(void)
{
    WNDCLASSW Class = { 0 };
    MSG Message;

    Class.style = CS_OWNDC;
    Class.lpfnWndProc = OtherProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = L"OtherProcessClass";
    RegisterClassW(&Class);
    Shared->Window = CreateWindowExW(0, Class.lpszClassName, L"Other", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 50, 50, 300, 200,
                                     NULL, NULL, Class.hInstance, NULL);
    ok(Shared->Window != NULL, "No window, error %lu\n", GetLastError());
    Shared->Dc = CreateCompatibleDC(NULL);
    Shared->WindowDc = GetDC(Shared->Window);
    Shared->Bitmap = CreateBitmap(16, 16, 1, 1, NULL);
    Shared->Brush = CreateSolidBrush(RGB(1, 2, 3));
    Shared->Pen = CreatePen(PS_SOLID, 1, RGB(1, 2, 3));
    Shared->Font = CreateFontW(20, 0, 0, 0, 400, 0, 0, 0, 0, 0, 0, 0, 0, L"Arial");
    Shared->Region = CreateRectRgn(0, 0, 10, 10);
    Shared->Menu = CreatePopupMenu();
    AppendMenuW(Shared->Menu, MF_STRING, 9, L"First");
    Shared->ThreadId = GetCurrentThreadId();
    SetEvent(Ready);
    while (GetMessageW(&Message, NULL, 0, 0) > 0)
        DispatchMessageW(&Message);
    ok(SetTextColor(Shared->Dc, 0) != CLR_INVALID, "The DC is gone\n");
    ok(GetObjectType(Shared->Bitmap) == OBJ_BITMAP, "The bitmap is gone\n");
    ok(GetObjectType(Shared->Region) == OBJ_REGION, "The region is gone\n");
}

#define ok_call(Expression, Success, Error) do { \
    BOOL _Result; \
    DWORD _Error; \
    SetLastError(0xdead); \
    _Result = (Expression) != 0; \
    _Error = GetLastError(); \
    ok(_Result == (Success) && _Error == (Error), "%s: %d, error %lu\n", #Expression, _Result, _Error); \
} while (0)

static void
TryWindow(void)
{
    HWND Window = Shared->Window;
    RAWINPUTDEVICE Device = { 1, 6, 0, Window };
    TRACKMOUSEEVENT Track = { sizeof(Track), TME_LEAVE, Window };
    CHANGEFILTERSTRUCT Filter = { sizeof(Filter) };
    HRGN Region = CreateRectRgn(0, 0, 5, 5);

    ok_call(SetWindowLongPtrW(Window, GWLP_WNDPROC, (LONG_PTR)DefWindowProcW), FALSE, ERROR_ACCESS_DENIED);
    ok_call(SetClassLongPtrW(Window, GCLP_WNDPROC, (LONG_PTR)DefWindowProcW), FALSE, ERROR_ACCESS_DENIED);
    ok_call(DestroyWindow(Window), FALSE, ERROR_ACCESS_DENIED);
    ok_call(SetTimer(Window, 8, 0x7fffffff, NULL), FALSE, ERROR_ACCESS_DENIED);
    ok_call(ChangeWindowMessageFilterEx(Window, WM_USER + 1, MSGFLT_ALLOW, &Filter), FALSE, ERROR_ACCESS_DENIED);
    ok_call(SetWindowRgn(Window, Region, FALSE), TRUE, 0xdead);
    ok_call(RegisterRawInputDevices(&Device, 1, sizeof(Device)), FALSE, ERROR_INVALID_PARAMETER);
    Device.dwFlags = RIDEV_INPUTSINK;
    ok_call(RegisterRawInputDevices(&Device, 1, sizeof(Device)), FALSE, ERROR_INVALID_PARAMETER);
    Device.hwndTarget = Mine;
    ok_call(RegisterRawInputDevices(&Device, 1, sizeof(Device)), TRUE, 0xdead);
    Device.hwndTarget = NULL;
    Device.dwFlags = RIDEV_REMOVE;
    ok_call(RegisterRawInputDevices(&Device, 1, sizeof(Device)), TRUE, 0xdead);
    ok_call(TrackMouseEvent(&Track), TRUE, 0xdead);
    ok_call(IsWindow(Window), TRUE, 0xdead);
}

/* The default procedure acts on the window of another process as it does on one of the caller */
static void
TryDefault(void)
{
    HWND Window = Shared->Window;
    RECT Rect = { 0, 0, 100, 100 };
    RECT Own = { 0, 0, 100, 100 };
    WCHAR Text[40] = L"";

    ok_call(DefWindowProcW(Window, WM_GETTEXTLENGTH, 0, 0) == 5, TRUE, 0xdead);
    ok_call(DefWindowProcA(Window, WM_GETTEXTLENGTH, 0, 0) == 5, TRUE, 0xdead);
    ok_call(DefWindowProcW(Window, WM_GETTEXT, ARRAYSIZE(Text), (LPARAM)Text) == 5, TRUE, 0xdead);
    ok(wcscmp(Text, L"Other") == 0, "The text is %ls\n", Text);
    ok_call(DefWindowProcW(Window, WM_SETTEXT, 0, (LPARAM)L"Changed"), TRUE, 0xdead);
    InternalGetWindowText(Window, Text, ARRAYSIZE(Text));
    ok(wcscmp(Text, L"Changed") == 0, "The text is %ls\n", Text);
    ok_call(DefWindowProcW(Window, WM_NCCALCSIZE, 0, (LPARAM)&Rect), FALSE, 0xdead);
    DefWindowProcW(Mine, WM_NCCALCSIZE, 0, (LPARAM)&Own);
    ok(EqualRect(&Rect, &Own) && Rect.left > 0, "The client area is %s, not %s\n", wine_dbgstr_rect(&Rect), wine_dbgstr_rect(&Own));
    ok_call(DefWindowProcW(Window, WM_NCHITTEST, 0, MAKELPARAM(100, 65)) == HTCAPTION, TRUE, 0xdead);
    ok_call(DefWindowProcW(Window, WM_SETREDRAW, FALSE, 0), FALSE, 0xdead);
    ok(!IsWindowVisible(Window), "The window is drawn\n");
    ok_call(DefWindowProcW(Window, WM_SETREDRAW, TRUE, 0), FALSE, 0xdead);
    ok(IsWindowVisible(Window), "The window is not drawn\n");
    ok_call(DefWindowProcW(Window, WM_QUERYOPEN, 0, 0), TRUE, 0xdead);
    ok_call(DefWindowProcW(Window, WM_QUERYENDSESSION, 0, 0), TRUE, 0xdead);
    ok_call(DefWindowProcW(Window, WM_APP, 0, 0), FALSE, 0xdead);
    ok_call(DefWindowProcW(Window, WM_CLOSE, 0, 0), FALSE, ERROR_ACCESS_DENIED);
    ok_call(DefWindowProcW(Window, WM_NCDESTROY, 0, 0), FALSE, 0xdead);
    Text[0] = UNICODE_NULL;
    InternalGetWindowText(Window, Text, ARRAYSIZE(Text));
    ok(wcscmp(Text, L"Changed") == 0, "The text is %ls\n", Text);
    DefWindowProcW(Window, WM_SYSCOMMAND, SC_MINIMIZE, 0);
    ok(IsIconic(Window), "The window is not minimized\n");
    ok(OpenIcon(Window), "OpenIcon failed\n");
    ok(!IsIconic(Window), "The window is minimized\n");
    ok_call(OpenIcon(Window), TRUE, 0xdead);
    ok_call(OpenIcon((HWND)0x12345678), FALSE, ERROR_INVALID_WINDOW_HANDLE);
    ok_call(AnimateWindow(Window, 1, AW_HIDE | AW_BLEND), FALSE, 0xdead);
    ok(!IsWindowVisible(Window), "The window is shown\n");
    ok_call(AnimateWindow((HWND)0x12345678, 1, AW_HIDE | AW_BLEND), FALSE, ERROR_INVALID_WINDOW_HANDLE);
}

/* The loops of menus and moves run only for the windows of the calling thread */
static void
TryLoops(HANDLE Process)
{
    HWND Window = Shared->Window;
    HMENU Menu = CreatePopupMenu();
    HANDLE Wait[2];
    MSG Message;

    AppendMenuW(Menu, MF_STRING, 5, L"Own");
    /* Ends a loop that runs all the same */
    PostMessageW(Mine, WM_KEYDOWN, VK_ESCAPE, 0);
    ok_call(TrackPopupMenu(Menu, TPM_RETURNCMD, 100, 100, 0, Window, NULL), FALSE, ERROR_INVALID_PARAMETER);
    ok(PeekMessageW(&Message, Mine, WM_KEYDOWN, WM_KEYDOWN, PM_REMOVE), "The menu took the input\n");
    PostMessageW(Mine, WM_KEYDOWN, VK_ESCAPE, 0);
    ok_call(TrackPopupMenu(Menu, TPM_RETURNCMD, 100, 100, 0, GetDesktopWindow(), NULL), FALSE, ERROR_INVALID_PARAMETER);
    ok(PeekMessageW(&Message, Mine, WM_KEYDOWN, WM_KEYDOWN, PM_REMOVE), "The menu took the input\n");
    ok_call(TrackPopupMenu(Menu, TPM_RETURNCMD, 100, 100, 0, (HWND)0x12345678, NULL), FALSE, ERROR_INVALID_WINDOW_HANDLE);
    PostMessageW(Mine, WM_KEYDOWN, VK_ESCAPE, 0);
    ok_call(DefWindowProcW(Window, WM_POPUPSYSTEMMENU, 0, MAKELPARAM(100, 100)), FALSE, ERROR_INVALID_PARAMETER);
    ok(PeekMessageW(&Message, Mine, WM_KEYDOWN, WM_KEYDOWN, PM_REMOVE), "The menu took the input\n");
    PostMessageW(Mine, WM_KEYDOWN, VK_ESCAPE, 0);
    ok_call(DefWindowProcW(Window, WM_SYSCOMMAND, SC_MOVE, 0), FALSE, 0xdead);
    ok_call(DefWindowProcW(Window, WM_SYSCOMMAND, SC_SIZE, 0), FALSE, 0xdead);
    ok_call(DefWindowProcW(Window, WM_SYSCOMMAND, SC_MOUSEMENU, MAKELPARAM(60, 60)), FALSE, 0xdead);
    /* The keyboard opens the menu in the thread of the window */
    ok_call(DefWindowProcW(Window, WM_SYSCOMMAND, SC_KEYMENU, 'x'), FALSE, 0xdead);
    ok(PeekMessageW(&Message, Mine, WM_KEYDOWN, WM_KEYDOWN, PM_REMOVE), "A loop took the input\n");
    Wait[0] = Ready;
    Wait[1] = Process;
    ok(WaitForMultipleObjects(2, Wait, FALSE, INFINITE) == WAIT_OBJECT_0, "The other process ended\n");
    ok(Shared->MenuKey == 'x' && !Shared->MenuSent, "Key %Ix, sent %d\n", (size_t)Shared->MenuKey, Shared->MenuSent);
    DestroyMenu(Menu);
}

static void
TryOthers(void)
{
    HOOKPROC Proc = (HOOKPROC)DefWindowProcW;
    HMENU Menu = Shared->Menu;

    ok_call(AppendMenuW(Menu, MF_STRING, 1, L"Item"), TRUE, 0xdead);
    ok_call(GetMenuItemCount(Menu) == 2, TRUE, 0xdead);
    ok_call(ModifyMenuW(Menu, 0, MF_BYPOSITION | MF_STRING, 2, L"Two"), TRUE, 0xdead);
    ok_call(EnableMenuItem(Menu, 0, MF_BYPOSITION | MF_GRAYED), FALSE, 0xdead);
    ok_call(CheckMenuItem(Menu, 0, MF_BYPOSITION | MF_CHECKED), FALSE, 0xdead);
    ok_call(DeleteMenu(Menu, 0, MF_BYPOSITION), TRUE, 0xdead);
    ok_call(SetMenuDefaultItem(Menu, 0, TRUE), TRUE, 0xdead);
    ok_call(SetWindowsHookExW(WH_GETMESSAGE, Proc, NULL, Shared->ThreadId), FALSE, ERROR_ACCESS_DENIED);
    ok_call(SetWindowsHookExW(WH_GETMESSAGE, Proc, NULL, 0), FALSE, ERROR_HOOK_NEEDS_HMOD);
    ok_call(SetWindowsHookExW(WH_GETMESSAGE, Proc, NULL, 0x12345), FALSE, ERROR_INVALID_PARAMETER);
    ok_call(SetWindowsHookExW(WH_KEYBOARD_LL, Proc, GetModuleHandleW(NULL), Shared->ThreadId), FALSE, ERROR_GLOBAL_ONLY_HOOK);
}

static void
TryDrawing(void)
{
    HDC Dc = CreateCompatibleDC(NULL);
    BITMAP Bitmap;
    LOGBRUSH Brush;
    LOGPEN Pen;
    RECT Rect;
    BYTE Bits[64];

    ok_call(SelectObject(Shared->Dc, GetStockObject(BLACK_BRUSH)), FALSE, ERROR_INVALID_PARAMETER);
    ok_call(PatBlt(Shared->WindowDc, 0, 0, 5, 5, BLACKNESS), FALSE, 0xdead);
    ok_call(GetPixel(Shared->WindowDc, 0, 0) != CLR_INVALID, FALSE, 0xdead);
    ok_call(BitBlt(Dc, 0, 0, 5, 5, Shared->WindowDc, 0, 0, SRCCOPY), FALSE, 0xdead);
    ok_call(SetTextColor(Shared->Dc, 0) != CLR_INVALID, FALSE, ERROR_INVALID_PARAMETER);
    ok_call(SaveDC(Shared->Dc), FALSE, 0xdead);
    ok_call(DeleteDC(Shared->Dc), FALSE, 0xdead);

    ok_call(GetObjectW(Shared->Bitmap, sizeof(Bitmap), &Bitmap), FALSE, 0xdead);
    ok_call(GetBitmapBits(Shared->Bitmap, sizeof(Bits), Bits), FALSE, ERROR_INVALID_HANDLE);
    ok_call(SetBitmapBits(Shared->Bitmap, 32, Bits), FALSE, ERROR_INVALID_HANDLE);
    ok_call(SelectObject(Dc, Shared->Bitmap), FALSE, 0xdead);
    ok_call(DeleteObject(Shared->Bitmap), FALSE, 0xdead);
    ok_call(GetObjectW(Shared->Brush, sizeof(Brush), &Brush), FALSE, ERROR_INVALID_PARAMETER);
    ok_call(SelectObject(Dc, Shared->Brush), FALSE, 0xdead);
    ok_call(DeleteObject(Shared->Brush), FALSE, 0xdead);
    ok_call(GetObjectW(Shared->Pen, sizeof(Pen), &Pen), FALSE, ERROR_INVALID_PARAMETER);
    ok_call(DeleteObject(Shared->Pen), FALSE, 0xdead);
    ok_call(SelectObject(Dc, Shared->Font), FALSE, 0xdead);
    ok_call(DeleteObject(Shared->Font), FALSE, 0xdead);
    ok_call(GetRgnBox(Shared->Region, &Rect), FALSE, 0xdead);
    ok_call(OffsetRgn(Shared->Region, 1, 1), FALSE, 0xdead);
    ok_call(DeleteObject(Shared->Region), FALSE, 0xdead);
    DeleteDC(Dc);
}

START_TEST(OtherProcess)
{
    char **Arguments;
    WCHAR Self[MAX_PATH], Command[MAX_PATH + 40];
    STARTUPINFOW Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Process;
    HANDLE Map, Wait[2];
    DWORD Exit = 1;

    Map = CreateFileMappingW(INVALID_HANDLE_VALUE, NULL, PAGE_READWRITE, 0, sizeof(*Shared), L"OtherProcessObjects");
    Shared = MapViewOfFile(Map, FILE_MAP_WRITE, 0, 0, 0);
    Ready = CreateEventW(NULL, FALSE, FALSE, L"OtherProcessReady");
    Wait[0] = Ready;
    ok(Shared != NULL && Wait[0] != NULL, "No shared state, error %lu\n", GetLastError());
    if (winetest_get_mainargs(&Arguments) >= 3)
    {
        HoldObjects();
        return;
    }

    Mine = CreateWindowExW(0, L"Static", L"Mine", WS_OVERLAPPEDWINDOW, 400, 50, 200, 200, NULL, NULL, NULL, NULL);
    GetModuleFileNameW(NULL, Self, ARRAYSIZE(Self));
    wsprintfW(Command, L"\"%s\" OtherProcess child", Self);
    if (!CreateProcessW(NULL, Command, NULL, NULL, FALSE, 0, NULL, NULL, &Startup, &Process))
    {
        ok(FALSE, "No process, error %lu\n", GetLastError());
        return;
    }
    Wait[1] = Process.hProcess;
    if (WaitForMultipleObjects(2, Wait, FALSE, INFINITE) == WAIT_OBJECT_0)
    {
        TryWindow();
        TryDrawing();
        TryLoops(Process.hProcess);
        TryDefault();
        TryOthers();
        PostThreadMessageW(Shared->ThreadId, WM_QUIT, 0, 0);
    }
    WaitForSingleObject(Process.hProcess, INFINITE);
    GetExitCodeProcess(Process.hProcess, &Exit);
    ok(Exit == 0, "The process with the objects ended with %lu\n", Exit);
    CloseHandle(Process.hThread);
    CloseHandle(Process.hProcess);
    DestroyWindow(Mine);
    UnmapViewOfFile(Shared);
    CloseHandle(Map);
    CloseHandle(Wait[0]);
}
