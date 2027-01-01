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
    DWORD ThreadId;
} SHARED_OBJECTS;

static SHARED_OBJECTS *Shared;
static HWND Mine;

static void
HoldObjects(HANDLE Ready)
{
    WNDCLASSW Class = { 0 };
    MSG Message;

    Class.style = CS_OWNDC;
    Class.lpfnWndProc = DefWindowProcW;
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
    Wait[0] = CreateEventW(NULL, FALSE, FALSE, L"OtherProcessReady");
    ok(Shared != NULL && Wait[0] != NULL, "No shared state, error %lu\n", GetLastError());
    if (winetest_get_mainargs(&Arguments) >= 3)
    {
        HoldObjects(Wait[0]);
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
