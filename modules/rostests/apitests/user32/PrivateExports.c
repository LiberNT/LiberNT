/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for the user32 exports that have no documentation or only a number
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#define ORDINAL(n) ((void *)GetProcAddress(GetModuleHandleW(L"user32.dll"), MAKEINTRESOURCEA(n)))
#define EXPORT(n) ((void *)GetProcAddress(GetModuleHandleW(L"user32.dll"), n))

static HWND Window;

static void TestPrefixCount(void)
{
    static const struct
    {
        const WCHAR *Text;
        INT Length;
        DWORD Result;
        const WCHAR *Output;
    } Tests[] =
    {
        { L"abc", 3, 0x0000ffff, L"abc" },
        { L"a&b&&c", 6, 0x00020001, L"ab&c" },
        { L"&&&&", 4, 0x0002ffff, L"&&" },
        { L"abc", -1, 0x0000ffff, L"" },
    };
    DWORD (WINAPI *PrefixCount)(const WCHAR *, INT, WCHAR *, INT) = ORDINAL(2555);
    WCHAR Output[16];
    DWORD Result;
    UINT i;

    ok(PrefixCount != NULL, "ordinal 2555 is missing\n");
    if (!PrefixCount)
        return;
    for (i = 0; i < _countof(Tests); i++)
    {
        winetest_push_context("%ls", Tests[i].Text);
        Output[0] = 0;
        Result = PrefixCount(Tests[i].Text, Tests[i].Length, Output, _countof(Output) - 1);
        ok(Result == Tests[i].Result, "result 0x%lx, expected 0x%lx\n", Result, Tests[i].Result);
        ok(!wcscmp(Output, Tests[i].Output), "output %ls, expected %ls\n", Output, Tests[i].Output);
        Result = PrefixCount(Tests[i].Text, Tests[i].Length, NULL, 0);
        ok(Result == Tests[i].Result, "without output 0x%lx, expected 0x%lx\n", Result, Tests[i].Result);
        winetest_pop_context();
    }
    Result = PrefixCount(L"abcd&ef", 7, Output, 3);
    ok(Result == 0xffff, "short output: 0x%lx\n", Result);
    ok(!wcscmp(Output, L"abc"), "short output: %ls\n", Output);
}

static void TestTransformRect(void)
{
    BOOL (WINAPI *TransformRect)(RECT *, LONG_PTR, LONG_PTR) = ORDINAL(2558);
    RECT Rect = { 1, 2, 3, 4 };

    ok(TransformRect != NULL, "ordinal 2558 is missing\n");
    if (!TransformRect)
        return;
    ok(TransformRect(&Rect, -1, -1), "the transform failed\n");
    ok(Rect.left == 1 && Rect.top == 2 && Rect.right == 3 && Rect.bottom == 4, "the rectangle changed\n");
    ok(TransformRect(NULL, -1, -2), "the transform of no rectangle failed\n");
    SetLastError(0xbeef);
    ok(!TransformRect(&Rect, 0x10011, -1), "a bad target context succeeded\n");
    ok(GetLastError() == ERROR_INVALID_PARAMETER, "error %lu\n", GetLastError());
    SetLastError(0xbeef);
    ok(!TransformRect(&Rect, -1, 0x10011), "a bad source context succeeded\n");
    ok(GetLastError() == ERROR_INVALID_PARAMETER, "error %lu\n", GetLastError());
}

static void TestDpiContexts(void)
{
    BOOL (WINAPI *IsValid)(ULONG_PTR) = EXPORT("IsValidDpiAwarenessContext");
    ULONG Dpi;
    BOOL Scale;

    ok(IsValid != NULL, "IsValidDpiAwarenessContext is missing\n");
    for (Dpi = 0; IsValid && Dpi < 0x200; Dpi++)
    {
        Scale = Dpi >= 96 && Dpi <= 480 && Dpi % 24 == 0;
        winetest_push_context("dpi %lu", Dpi);
        ok_int(IsValid(Dpi << 8 | 0x10), Dpi == 96);
        ok_int(IsValid(Dpi << 8 | 0x11), Scale);
        ok_int(IsValid(Dpi << 8 | 0x12), Dpi == 0);
        ok_int(IsValid(Dpi << 8 | 0x22), Dpi == 0);
        winetest_pop_context();
    }
}

static void TestStringConversion(void)
{
    INT (WINAPI *ToWide)(WORD, const char *, INT, WCHAR **, INT, BOOL) = EXPORT("MBToWCSEx");
    INT (WINAPI *ToMulti)(WORD, const WCHAR *, INT, char **, INT, BOOL) = EXPORT("WCSToMBEx");
    WCHAR Wide[8], *WidePointer = Wide;
    char Multi[8], *MultiPointer = Multi;

    ok(ToWide && ToMulti, "an export is missing\n");
    if (!ToWide || !ToMulti)
        return;

    memset(Wide, 0xcc, sizeof(Wide));
    ok_int(ToWide(0, "abc", 3, &WidePointer, _countof(Wide), FALSE), 3);
    ok(Wide[2] == 'c' && Wide[3] == 0xcccc, "output %x %x\n", Wide[2], Wide[3]);
    ok_int(ToWide(0, "abc", -1, &WidePointer, _countof(Wide), FALSE), 4);
    ok(Wide[3] == 0, "no terminator: %x\n", Wide[3]);
    ok_int(ToWide(0, "abc", 3, &WidePointer, 2, FALSE), 2);
    ok_int(ToWide(1252, "\xe9", 1, &WidePointer, _countof(Wide), FALSE), 1);
    ok(Wide[0] == 0xe9, "output %x\n", Wide[0]);
    ok_int(ToWide(0, NULL, 3, &WidePointer, _countof(Wide), FALSE), 0);
    ok_int(ToWide(0, "abc", 0, &WidePointer, _countof(Wide), FALSE), 0);
    ok_int(ToWide(0, "abc", 3, &WidePointer, 0, FALSE), 0);
    ok_int(ToWide(0, "abc", 3, &WidePointer, -1, FALSE), 0);
    WidePointer = NULL;
    ok_int(ToWide(0, "abc", -1, &WidePointer, -1, TRUE), 4);
    ok(WidePointer && !wcscmp(WidePointer, L"abc"), "allocated output %ls\n", WidePointer);
    HeapFree(GetProcessHeap(), 0, WidePointer);

    memset(Multi, 0xcc, sizeof(Multi));
    ok_int(ToMulti(0, L"abc", 3, &MultiPointer, _countof(Multi), FALSE), 3);
    ok(Multi[2] == 'c' && Multi[3] == (char)0xcc, "output %x %x\n", Multi[2], Multi[3]);
    ok_int(ToMulti(0, L"abc", -1, &MultiPointer, _countof(Multi), FALSE), 4);
    ok_int(ToMulti(0, L"abc", 3, &MultiPointer, 2, FALSE), 2);
    ok_int(ToMulti(0, NULL, 3, &MultiPointer, _countof(Multi), FALSE), 0);
    MultiPointer = NULL;
    ok_int(ToMulti(0, L"abc", -1, &MultiPointer, -1, TRUE), 4);
    ok(MultiPointer && !strcmp(MultiPointer, "abc"), "allocated output %s\n", MultiPointer);
    HeapFree(GetProcessHeap(), 0, MultiPointer);
}

static void TestMessageBoxStrings(void)
{
    const WCHAR *(WINAPI *GetString)(UINT) = EXPORT("MB_GetString");
    const WCHAR *Text;
    UINT i;

    ok(GetString != NULL, "MB_GetString is missing\n");
    if (!GetString)
        return;
    for (i = 0; i < 11; i++)
    {
        Text = GetString(i);
        ok(Text && Text[0], "string %u is empty\n", i);
    }
    ok(GetString(0) == GetString(0), "the string moved\n");
    ok(GetString(11) == NULL, "string 11 exists\n");
    ok(GetString((UINT)-1) == NULL, "string -1 exists\n");
}

static void TestWindowQueries(void)
{
    UINT (WINAPI *WindowDpi)(HWND) = ORDINAL(2707);
    DWORD (WINAPI *RealOwner)(HWND) = ORDINAL(2712);
    HWND (WINAPI *InternalGetWindow)(HWND, UINT) = ORDINAL(2523);
    BOOL (WINAPI *IsGdiScaled)(HWND) = ORDINAL(2635);
    BOOL (WINAPI *ProcessGdiScaled)(void) = ORDINAL(2565);
    BOOL (WINAPI *IsCoreWindow)(HWND) = ORDINAL(2572);
    UINT (WINAPI *InternalPos)(HWND, RECT *, POINT *) = EXPORT("GetInternalWindowPos");
    LONG (WINAPI *BaseUnits)(void) = ORDINAL(2700);
    WINDOWPLACEMENT Placement = { sizeof(Placement) };
    RECT Rect = { 0 };
    POINT Point = { 0 };
    HWND Children[3];
    UINT Index, Command;

    ok(WindowDpi && RealOwner && InternalGetWindow && IsGdiScaled && ProcessGdiScaled && IsCoreWindow && InternalPos &&
       BaseUnits, "an export is missing\n");
    if (!WindowDpi || !RealOwner || !InternalGetWindow || !IsGdiScaled || !ProcessGdiScaled || !IsCoreWindow ||
        !InternalPos || !BaseUnits)
        return;

    ok_int(WindowDpi(Window), GetDpiForWindow(Window));
    SetLastError(0xbeef);
    ok_int(WindowDpi((HWND)0x1234), 0);
    ok(GetLastError() == ERROR_INVALID_PARAMETER, "error %lu\n", GetLastError());

    ok_int(RealOwner(Window), GetCurrentProcessId());
    for (Index = 0; Index < ARRAYSIZE(Children); Index++)
    {
        Children[Index] = CreateWindowExW(0, L"STATIC", L"", WS_CHILD | WS_VISIBLE, 0, 0, 10, 10, Window, NULL,
                                          GetModuleHandleW(NULL), NULL);
        ok(Children[Index] != NULL, "error %lu\n", GetLastError());
    }
    for (Command = GW_HWNDFIRST; Command <= GW_CHILD; Command++)
    {
        for (Index = 0; Index < ARRAYSIZE(Children); Index++)
        {
            ok(InternalGetWindow(Children[Index], Command) == GetWindow(Children[Index], Command),
               "child %u, command %u: another window\n", Index, Command);
        }
    }
    ok(InternalGetWindow(Window, GW_CHILD) == GetWindow(Window, GW_CHILD), "another child\n");
    ok(InternalGetWindow(Children[1], GW_HWNDFIRST) == InternalGetWindow(Window, GW_CHILD), "another first child\n");
    for (Index = 0; Index < ARRAYSIZE(Children); Index++)
        DestroyWindow(Children[Index]);
    SetLastError(0xbeef);
    ok(InternalGetWindow(Window, 7) == NULL, "command 7 succeeded\n");
    ok(GetLastError() == ERROR_INVALID_GW_COMMAND, "error %lu\n", GetLastError());
    SetLastError(0xbeef);
    ok(InternalGetWindow((HWND)0x1234, GW_HWNDFIRST) == NULL, "a bad window succeeded\n");
    ok(GetLastError() == ERROR_INVALID_WINDOW_HANDLE, "error %lu\n", GetLastError());

    ok_int(ProcessGdiScaled(), FALSE);
    ok_int(IsGdiScaled(Window), FALSE);
    SetLastError(0xbeef);
    ok_int(IsGdiScaled((HWND)0x1234), FALSE);
    ok(GetLastError() == ERROR_INVALID_PARAMETER, "error %lu\n", GetLastError());
    ok_int(IsCoreWindow(Window), FALSE);

    ok(GetWindowPlacement(Window, &Placement), "GetWindowPlacement failed\n");
    ok_int(InternalPos(Window, &Rect, &Point), Placement.showCmd);
    ok(EqualRect(&Rect, &Placement.rcNormalPosition), "another normal position\n");
    ok(Point.x == Placement.ptMinPosition.x && Point.y == Placement.ptMinPosition.y, "another minimized position\n");
    ok_int(InternalPos(Window, NULL, NULL), Placement.showCmd);
    if (GetDpiForSystem() == 96)
        ok_long(BaseUnits(), GetDialogBaseUnits());
}

static void TestDrawFrame(void)
{
    static const struct
    {
        DWORD Type;
        INT Color;
    } Tests[] = { { 0x00, COLOR_SCROLLBAR }, { 0x03, COLOR_SCROLLBAR }, { 0x30, COLOR_MENUTEXT - 1 } };
    BOOL (WINAPI *DrawFrame)(HDC, const RECT *, INT, DWORD) = EXPORT("DrawFrame");
    HDC Screen = GetDC(NULL), Dc = CreateCompatibleDC(Screen);
    HBITMAP Bitmap = CreateCompatibleBitmap(Screen, 8, 8), Previous = SelectObject(Dc, Bitmap);
    RECT Rect = { 1, 1, 7, 7 };
    UINT i;

    ok(DrawFrame != NULL, "DrawFrame is missing\n");
    for (i = 0; DrawFrame && i < _countof(Tests); i++)
    {
        winetest_push_context("type 0x%lx", Tests[i].Type);
        PatBlt(Dc, 0, 0, 8, 8, WHITENESS);
        ok_int(DrawFrame(Dc, &Rect, 1, Tests[i].Type), TRUE);
        ok_long(GetPixel(Dc, 1, 1), GetNearestColor(Dc, GetSysColor(Tests[i].Color)));
        ok_long(GetPixel(Dc, 6, 6), GetNearestColor(Dc, GetSysColor(Tests[i].Color)));
        ok_long(GetPixel(Dc, 0, 0), RGB(255, 255, 255));
        ok_long(GetPixel(Dc, 3, 3), RGB(255, 255, 255));
        ok_long(GetPixel(Dc, 7, 7), RGB(255, 255, 255));
        winetest_pop_context();
    }
    SelectObject(Dc, Previous);
    DeleteObject(Bitmap);
    DeleteDC(Dc);
    ReleaseDC(NULL, Screen);
}

static DWORD WINAPI WaitThread(void *Parameter)
{
    HANDLE *Events = Parameter;
    MSG Message;

    PeekMessageW(&Message, NULL, 0, 0, PM_NOREMOVE);
    SetEvent(Events[0]);
    WaitForSingleObject(Events[1], INFINITE);
    return 0;
}

static void TestThreadState(void)
{
    BOOL (WINAPI *IsAttached)(DWORD) = ORDINAL(2528);
    BOOL (WINAPI *ForceNumpad)(BOOL) = ORDINAL(2600);
    BOOL (WINAPI *DisableCursorScaling)(void) = ORDINAL(2598);
    HANDLE Events[2], Thread, Other;
    DWORD ThreadId, OtherId;

    ok(IsAttached && ForceNumpad && DisableCursorScaling, "an export is missing\n");
    if (!IsAttached || !ForceNumpad || !DisableCursorScaling)
        return;

    ok_int(DisableCursorScaling(), TRUE);

    ok_int(ForceNumpad(TRUE), FALSE);
    ok_int(ForceNumpad(FALSE), TRUE);
    ok_int(ForceNumpad(FALSE), FALSE);

    ok_int(IsAttached(GetCurrentThreadId()), TRUE);
    SetLastError(0xbeef);
    ok_int(IsAttached(1), FALSE);
    ok(GetLastError() == ERROR_INVALID_PARAMETER, "error %lu\n", GetLastError());
    Events[0] = CreateEventW(NULL, TRUE, FALSE, NULL);
    Events[1] = CreateEventW(NULL, TRUE, FALSE, NULL);
    Thread = CreateThread(NULL, 0, WaitThread, Events, 0, &ThreadId);
    ok(Thread != NULL, "CreateThread failed with %lu\n", GetLastError());
    if (Thread)
    {
        WaitForSingleObject(Events[0], INFINITE);
        ok_int(IsAttached(ThreadId), FALSE);
        ok(AttachThreadInput(GetCurrentThreadId(), ThreadId, TRUE), "AttachThreadInput failed\n");
        ok_int(IsAttached(ThreadId), TRUE);
        AttachThreadInput(GetCurrentThreadId(), ThreadId, FALSE);
        ok_int(IsAttached(ThreadId), FALSE);
        ResetEvent(Events[0]);
        Other = CreateThread(NULL, 0, WaitThread, Events, 0, &OtherId);
        ok(Other != NULL, "CreateThread failed with %lu\n", GetLastError());
        if (Other)
        {
            WaitForSingleObject(Events[0], INFINITE);
            ok(AttachThreadInput(ThreadId, OtherId, TRUE), "AttachThreadInput failed\n");
            ok_int(IsAttached(ThreadId), FALSE);
            ok_int(IsAttached(OtherId), FALSE);
            ok(AttachThreadInput(GetCurrentThreadId(), ThreadId, TRUE), "AttachThreadInput failed\n");
            ok_int(IsAttached(ThreadId), TRUE);
            ok_int(IsAttached(OtherId), TRUE);
            AttachThreadInput(ThreadId, OtherId, FALSE);
            ok_int(IsAttached(ThreadId), TRUE);
            ok_int(IsAttached(OtherId), FALSE);
            AttachThreadInput(GetCurrentThreadId(), ThreadId, FALSE);
        }
        SetEvent(Events[1]);
        if (Other)
        {
            WaitForSingleObject(Other, INFINITE);
            CloseHandle(Other);
        }
        WaitForSingleObject(Thread, INFINITE);
        CloseHandle(Thread);
    }
    CloseHandle(Events[0]);
    CloseHandle(Events[1]);
}

START_TEST(PrivateExports)
{
    Window = CreateWindowW(L"STATIC", L"PrivateExports", WS_OVERLAPPEDWINDOW, 10, 20, 200, 100, NULL, NULL, NULL, NULL);
    ok(Window != NULL, "CreateWindowW failed with %lu\n", GetLastError());
    TestPrefixCount();
    TestTransformRect();
    TestDpiContexts();
    TestStringConversion();
    TestMessageBoxStrings();
    TestWindowQueries();
    TestDrawFrame();
    TestThreadState();
    DestroyWindow(Window);
}
