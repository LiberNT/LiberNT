/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     An empty text field shows the box that the page lays over it
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#define CONST_VTABLE
#include <apitest.h>
#include <objbase.h>
#include <oleauto.h>
#include <exdisp.h>
#include <mshtml.h>

#define FIELD_WIDTH 200
#define FIELD_HEIGHT 20
#define WATCHDOG_ID 78

static HWND g_Field;
static BOOL g_Expired;

static BOOL CALLBACK FindField(HWND Window, LPARAM Parameter)
{
    WCHAR Name[32];

    if (GetClassNameW(Window, Name, RTL_NUMBER_OF(Name)) && !_wcsicmp(Name, L"Edit"))
        g_Field = Window;
    return !g_Field;
}

static VOID CALLBACK Watchdog(HWND Window, UINT Message, UINT_PTR Id, DWORD Time)
{
    g_Expired = TRUE;
}

static HWND WaitForField(HWND Host)
{
    UINT_PTR Timer = SetTimer(NULL, WATCHDOG_ID, 15000, Watchdog);
    MSG Message;

    g_Field = NULL;
    g_Expired = FALSE;
    for (;;)
    {
        EnumChildWindows(Host, FindField, 0);
        if (g_Field || g_Expired || GetMessageW(&Message, NULL, 0, 0) <= 0)
            break;
        TranslateMessage(&Message);
        DispatchMessageW(&Message);
    }
    KillTimer(NULL, Timer);
    return g_Field;
}

static COLORREF FieldColor(HWND Field)
{
    HDC Screen = GetDC(NULL), Memory = CreateCompatibleDC(Screen);
    HBITMAP Bitmap = CreateCompatibleBitmap(Screen, FIELD_WIDTH, FIELD_HEIGHT);
    HGDIOBJ Old = SelectObject(Memory, Bitmap);
    COLORREF Color;

    PatBlt(Memory, 0, 0, FIELD_WIDTH, FIELD_HEIGHT, BLACKNESS);
    SendMessageW(Field, WM_PRINTCLIENT, (WPARAM)Memory, PRF_CLIENT | PRF_ERASEBKGND);
    Color = GetPixel(Memory, FIELD_WIDTH / 2, FIELD_HEIGHT / 2);
    SelectObject(Memory, Old);
    DeleteObject(Bitmap);
    DeleteDC(Memory);
    ReleaseDC(NULL, Screen);
    return Color;
}

static COLORREF FocusedColor(HWND Field)
{
    COLORREF Color;
    HDC Dc;

    UpdateWindow(Field);
    SetFocus(Field);
    ok(GetFocus() == Field, "the focus is at %p\n", GetFocus());
    UpdateWindow(Field);
    Dc = GetDC(Field);
    Color = GetPixel(Dc, FIELD_WIDTH / 2, FIELD_HEIGHT / 2);
    ReleaseDC(Field, Dc);
    return Color;
}

static VOID TestField(PCSTR Cover, PCSTR Attributes, COLORREF Expected)
{
    WCHAR Folder[MAX_PATH], Path[MAX_PATH + 16];
    CHAR Page[1024];
    COLORREF Color;
    HWND Host, Field;
    HANDLE File;
    DWORD Written;

    _snprintf(Page, RTL_NUMBER_OF(Page),
              "<!DOCTYPE html><html><body style=\"margin:0\"><div style=\"position:relative;width:%dpx\">"
              "<div style=\"position:absolute;left:0;top:0;width:%dpx;height:%dpx;z-index:5;%s\"></div>"
              "<input type=\"text\" %s style=\"display:block;width:%dpx;height:%dpx;border:0;padding:0;margin:0\">"
              "</div></body></html>",
              FIELD_WIDTH, FIELD_WIDTH, FIELD_HEIGHT, Cover, Attributes, FIELD_WIDTH, FIELD_HEIGHT);
    GetTempPathW(RTL_NUMBER_OF(Folder), Folder);
    _snwprintf(Path, RTL_NUMBER_OF(Path), L"%lsFieldCover.htm", Folder);
    File = CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    ok(File != INVALID_HANDLE_VALUE, "CreateFile failed with %lu\n", GetLastError());
    if (File == INVALID_HANDLE_VALUE)
        return;
    WriteFile(File, Page, (DWORD)strlen(Page), &Written, NULL);
    CloseHandle(File);
    Host = CreateWindowExW(0, L"AtlAxWin", Path, WS_OVERLAPPEDWINDOW | WS_VISIBLE, 0, 0, 400, 300, NULL, NULL,
                           GetModuleHandleW(NULL), NULL);
    ok(Host != NULL, "[%s|%s] CreateWindow(AtlAxWin) failed with %lu\n", Cover, Attributes, GetLastError());
    if (!Host)
    {
        DeleteFileW(Path);
        return;
    }
    Field = WaitForField(Host);
    ok(Field != NULL, "[%s|%s] the page has no text field\n", Cover, Attributes);
    if (Field)
    {
        Color = FieldColor(Field);
        ok(Color == Expected, "[%s|%s] the field shows %06lx, expected %06lx\n", Cover, Attributes, Color, Expected);
        Color = FocusedColor(Field);
        ok(Color == Expected, "[%s|%s] the field with the focus shows %06lx, expected %06lx\n", Cover, Attributes, Color, Expected);
    }
    DestroyWindow(Host);
    DeleteFileW(Path);
}

START_TEST(FieldCover)
{
    BOOL (WINAPI *pAtlAxWinInit)(VOID);
    HMODULE Atl = LoadLibraryW(L"atl.dll");

    pAtlAxWinInit = Atl ? (PVOID)GetProcAddress(Atl, "AtlAxWinInit") : NULL;
    ok(OleInitialize(NULL) == S_OK, "OleInitialize failed\n");
    if (!pAtlAxWinInit || !pAtlAxWinInit())
    {
        skip("atl.dll has no control host\n");
        return;
    }
    TestField("background:#00ff00", "", RGB(0, 255, 0));
    TestField("background:#00ff00;visibility:hidden", "", RGB(255, 255, 255));
    TestField("background:#00ff00;top:100px", "", RGB(255, 255, 255));
    OleUninitialize();
}
