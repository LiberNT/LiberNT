/*
 * PROJECT:     LiberNT API Tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Tests that PrintScreen captures what was just drawn and does not hold up input
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include <tlhelp32.h>

#define CAPTURE_RUNS 9
#define CAPTURE_WAIT 5000
#define STALL_WAIT 5000
#define STALL_LIMIT 2000

typedef HRESULT (WINAPI *PDWM_FLUSH)(VOID);
typedef LONG (NTAPI *PNT_PROCESS)(HANDLE);

static COLORREF FillColor;
static HWND TestWnd;
static PDWM_FLUSH pDwmFlush;

static LRESULT CALLBACK
CaptureWndProc(HWND Wnd, UINT Msg, WPARAM wParam, LPARAM lParam)
{
    PAINTSTRUCT Paint;
    HBRUSH Brush;
    HDC Dc;

    switch (Msg)
    {
        case WM_ERASEBKGND:
            return 1;
        case WM_PAINT:
            Dc = BeginPaint(Wnd, &Paint);
            Brush = CreateSolidBrush(FillColor);
            FillRect(Dc, &Paint.rcPaint, Brush);
            DeleteObject(Brush);
            EndPaint(Wnd, &Paint);
            return 0;
    }
    return DefWindowProcW(Wnd, Msg, wParam, lParam);
}

static VOID
Pump(DWORD Milliseconds)
{
    DWORD Start = GetTickCount();
    MSG Msg;

    do
    {
        while (PeekMessageW(&Msg, NULL, 0, 0, PM_REMOVE))
        {
            TranslateMessage(&Msg);
            DispatchMessageW(&Msg);
        }
        Sleep(10);
    } while (GetTickCount() - Start < Milliseconds);
}

static VOID
Paint(COLORREF Color)
{
    FillColor = Color;
    InvalidateRect(TestWnd, NULL, FALSE);
    UpdateWindow(TestWnd);
}

static VOID
PressSnapshot(VOID)
{
    INPUT Input[2];

    ZeroMemory(Input, sizeof(Input));
    Input[0].type = INPUT_KEYBOARD;
    Input[0].ki.wVk = VK_SNAPSHOT;
    Input[1] = Input[0];
    Input[1].ki.dwFlags = KEYEVENTF_KEYUP;
    SendInput(ARRAYSIZE(Input), Input, sizeof(INPUT));
}

static BOOL
WaitForSnapshot(DWORD Sequence, DWORD Milliseconds, BOOL PumpMessages, PDWORD Elapsed)
{
    DWORD Start = GetTickCount();

    while (GetClipboardSequenceNumber() == Sequence)
    {
        if (GetTickCount() - Start >= Milliseconds)
        {
            *Elapsed = GetTickCount() - Start;
            return FALSE;
        }
        if (PumpMessages)
            Pump(10);
        else
            Sleep(10);
    }
    *Elapsed = GetTickCount() - Start;
    return TRUE;
}

static BOOL
ReadSnapshotPixel(POINT Point, COLORREF *Color)
{
    BITMAPINFO Info;
    BITMAP Bitmap;
    HBITMAP Handle;
    PDWORD Bits;
    HDC Dc;
    LONG x, y;
    ULONG Try;
    BOOL Ret = FALSE;

    for (Try = 0; Try < 50 && !OpenClipboard(NULL); Try++)
        Sleep(20);
    if (Try == 50)
        return FALSE;
    Handle = (HBITMAP)GetClipboardData(CF_BITMAP);
    if (Handle && GetObjectW(Handle, sizeof(Bitmap), &Bitmap))
    {
        x = Point.x - GetSystemMetrics(SM_XVIRTUALSCREEN);
        y = Point.y - GetSystemMetrics(SM_YVIRTUALSCREEN);
        Bits = HeapAlloc(GetProcessHeap(), 0, (SIZE_T)Bitmap.bmWidth * Bitmap.bmHeight * sizeof(DWORD));
        if (Bits && x >= 0 && y >= 0 && x < Bitmap.bmWidth && y < Bitmap.bmHeight)
        {
            ZeroMemory(&Info, sizeof(Info));
            Info.bmiHeader.biSize = sizeof(Info.bmiHeader);
            Info.bmiHeader.biWidth = Bitmap.bmWidth;
            Info.bmiHeader.biHeight = -Bitmap.bmHeight;
            Info.bmiHeader.biPlanes = 1;
            Info.bmiHeader.biBitCount = 32;
            Info.bmiHeader.biCompression = BI_RGB;
            Dc = GetDC(NULL);
            if (GetDIBits(Dc, Handle, 0, Bitmap.bmHeight, Bits, &Info, DIB_RGB_COLORS) == Bitmap.bmHeight)
            {
                DWORD Pixel = Bits[y * Bitmap.bmWidth + x];

                *Color = RGB((Pixel >> 16) & 0xFF, (Pixel >> 8) & 0xFF, Pixel & 0xFF);
                Ret = TRUE;
            }
            ReleaseDC(NULL, Dc);
        }
        if (Bits)
            HeapFree(GetProcessHeap(), 0, Bits);
    }
    CloseClipboard();
    return Ret;
}

static VOID
TestCaptureAfterRepaint(VOID)
{
    static const COLORREF Colors[2] = { RGB(0xC0, 0x30, 0x20), RGB(0x20, 0xA0, 0x40) };
    RECT Rect;
    POINT Center;
    COLORREF Captured;
    DWORD Sequence, Elapsed;
    ULONG i, Fresh = 0, Taken = 0;

    GetWindowRect(TestWnd, &Rect);
    Center.x = (Rect.left + Rect.right) / 2;
    Center.y = (Rect.top + Rect.bottom) / 2;
    for (i = 0; i < CAPTURE_RUNS; i++)
    {
        COLORREF Old = Colors[i & 1], New = Colors[(i + 1) & 1];

        Paint(Old);
        if (pDwmFlush)
            pDwmFlush();
        Pump(300);
        Paint(New);
        Sequence = GetClipboardSequenceNumber();
        PressSnapshot();
        if (!WaitForSnapshot(Sequence, CAPTURE_WAIT, TRUE, &Elapsed))
            continue;
        Taken++;
        if (!ReadSnapshotPixel(Center, &Captured))
            continue;
        if (Captured == New)
            Fresh++;
        else
            trace("run %lu: captured 0x%06lx, painted 0x%06lx over 0x%06lx\n", i, Captured, New, Old);
    }
    ok(Taken == CAPTURE_RUNS, "PrintScreen put %lu of %u bitmaps on the clipboard\n", Taken, CAPTURE_RUNS);
    ok(Fresh == Taken && Taken != 0, "%lu of %lu captures show the color painted just before PrintScreen\n",
       Fresh, Taken);
}

static VOID
EnableDebugPrivilege(VOID)
{
    TOKEN_PRIVILEGES Privileges;
    HANDLE Token;

    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_ADJUST_PRIVILEGES, &Token))
        return;
    Privileges.PrivilegeCount = 1;
    Privileges.Privileges[0].Attributes = SE_PRIVILEGE_ENABLED;
    if (LookupPrivilegeValueW(NULL, L"SeDebugPrivilege", &Privileges.Privileges[0].Luid))
        AdjustTokenPrivileges(Token, FALSE, &Privileges, 0, NULL, NULL);
    CloseHandle(Token);
}

static HANDLE
OpenCompositor(VOID)
{
    PROCESSENTRY32W Entry = { sizeof(Entry) };
    DWORD Session = 0, Other;
    HANDLE Snapshot, Process = NULL;

    ProcessIdToSessionId(GetCurrentProcessId(), &Session);
    Snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (Snapshot == INVALID_HANDLE_VALUE)
        return NULL;
    if (Process32FirstW(Snapshot, &Entry))
    {
        do
        {
            if (!_wcsicmp(Entry.szExeFile, L"dwm.exe") && ProcessIdToSessionId(Entry.th32ProcessID, &Other) &&
                Other == Session)
            {
                Process = OpenProcess(PROCESS_SUSPEND_RESUME, FALSE, Entry.th32ProcessID);
                break;
            }
        } while (Process32NextW(Snapshot, &Entry));
    }
    CloseHandle(Snapshot);
    return Process;
}

static VOID
SendKey(WORD Key, DWORD Flags)
{
    INPUT Input;

    ZeroMemory(&Input, sizeof(Input));
    Input.type = INPUT_KEYBOARD;
    Input.ki.wVk = Key;
    Input.ki.dwFlags = Flags;
    SendInput(1, &Input, sizeof(INPUT));
}

static DWORD WINAPI
SnapshotThread(PVOID Parameter)
{
    UNREFERENCED_PARAMETER(Parameter);
    PressSnapshot();
    SendKey(VK_F24, 0);
    return 0;
}

static BOOL
WaitForKeyDown(WORD Key, DWORD Milliseconds, PDWORD Elapsed)
{
    DWORD Start = GetTickCount();

    while (!(GetAsyncKeyState(Key) & 0x8000))
    {
        if (GetTickCount() - Start >= Milliseconds)
        {
            *Elapsed = GetTickCount() - Start;
            return FALSE;
        }
        Sleep(10);
    }
    *Elapsed = GetTickCount() - Start;
    return TRUE;
}

static VOID
TestStoppedCompositor(VOID)
{
    HMODULE Ntdll = GetModuleHandleW(L"ntdll.dll");
    PNT_PROCESS pNtSuspendProcess = (PNT_PROCESS)GetProcAddress(Ntdll, "NtSuspendProcess");
    PNT_PROCESS pNtResumeProcess = (PNT_PROCESS)GetProcAddress(Ntdll, "NtResumeProcess");
    HANDLE Compositor, Thread;
    DWORD Sequence, Elapsed, Waited;
    BOOL Arrived, Taken;
    LONG Status;

    EnableDebugPrivilege();
    Compositor = OpenCompositor();
    if (!Compositor || !pNtSuspendProcess || !pNtResumeProcess)
    {
        skip("the compositor process cannot be stopped: %lu\n", GetLastError());
        if (Compositor)
            CloseHandle(Compositor);
        return;
    }
    ok(!(GetAsyncKeyState(VK_F24) & 0x8000), "F24 is already down\n");
    Paint(RGB(0x30, 0x40, 0xB0));
    if (pDwmFlush)
        pDwmFlush();
    Pump(300);
    Paint(RGB(0xB0, 0xB0, 0x30));

    Sequence = GetClipboardSequenceNumber();
    Status = pNtSuspendProcess(Compositor);
    ok(Status == 0, "NtSuspendProcess returned 0x%08lx\n", Status);
    if (Status != 0)
    {
        CloseHandle(Compositor);
        return;
    }
    Thread = CreateThread(NULL, 0, SnapshotThread, NULL, 0, NULL);
    ok(Thread != NULL, "CreateThread failed: %lu\n", GetLastError());
    Arrived = WaitForKeyDown(VK_F24, STALL_WAIT, &Elapsed);
    Status = pNtResumeProcess(Compositor);
    ok(Status == 0, "NtResumeProcess returned 0x%08lx\n", Status);
    ok(Arrived && Elapsed < STALL_LIMIT, "with the compositor stopped, the key pressed after PrintScreen %s after %lu ms\n",
       Arrived ? "arrived" : "had not arrived", Elapsed);
    if (Thread)
    {
        ok(WaitForSingleObject(Thread, 10000) == WAIT_OBJECT_0, "SendInput did not return\n");
        CloseHandle(Thread);
    }
    SendKey(VK_F24, KEYEVENTF_KEYUP);
    Taken = WaitForSnapshot(Sequence, CAPTURE_WAIT, TRUE, &Waited);
    ok(Taken, "PrintScreen put no bitmap on the clipboard once the compositor ran again\n");
    CloseHandle(Compositor);
    Pump(500);
}

START_TEST(PrintScreenCapture)
{
    WNDCLASSW Class = { 0 };
    HMODULE Dwmapi = LoadLibraryW(L"dwmapi.dll");

    pDwmFlush = Dwmapi ? (PDWM_FLUSH)GetProcAddress(Dwmapi, "DwmFlush") : NULL;
    Class.lpfnWndProc = CaptureWndProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = L"PrintScreenCapture";
    Class.hCursor = LoadCursorW(NULL, (LPCWSTR)IDC_ARROW);
    RegisterClassW(&Class);
    TestWnd = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, Class.lpszClassName, NULL, WS_POPUP | WS_VISIBLE,
                              200, 200, 240, 160, NULL, NULL, Class.hInstance, NULL);
    ok(TestWnd != NULL, "CreateWindowExW failed: %lu\n", GetLastError());
    if (!TestWnd)
        return;
    Pump(500);

    TestCaptureAfterRepaint();
    TestStoppedCompositor();

    DestroyWindow(TestWnd);
    UnregisterClassW(Class.lpszClassName, Class.hInstance);
    if (Dwmapi)
        FreeLibrary(Dwmapi);
}
