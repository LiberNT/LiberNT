/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the reading order of labels and buttons with WS_EX_RTLREADING
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include <apitest.h>
#include <windows.h>
#include <commctrl.h>

#define CX 160
#define CY 40

static HWND Parent;
static HDC MemoryDc;
static DWORD *Bits;

static void
Draw(PCWSTR Class, DWORD Style, DWORD ExStyle, PCWSTR Text, DWORD *Pixels)
{
    HWND Control = CreateWindowExW(ExStyle, Class, Text, WS_CHILD | WS_VISIBLE | Style, 0, 0, CX, CY, Parent, (HMENU)1,
                                   GetModuleHandleW(NULL), NULL);
    RECT Rect = { 0, 0, CX, CY };

    ok(Control != NULL, "No control: %lu\n", GetLastError());
    SendMessageW(Control, WM_SETFONT, (WPARAM)GetStockObject(DEFAULT_GUI_FONT), FALSE);
    FillRect(MemoryDc, &Rect, GetStockObject(WHITE_BRUSH));
    SendMessageW(Control, WM_PRINTCLIENT, (WPARAM)MemoryDc, PRF_CLIENT);
    GdiFlush();
    memcpy(Pixels, Bits, CX * CY * sizeof(DWORD));
    DestroyWindow(Control);
}

static void
TestControl(PCWSTR Class, DWORD Style, BOOL Marks)
{
    static DWORD Plain[CX * CY], Marked[CX * CY], Swapped[CX * CY];
    static const DWORD Sides[] = { 0, WS_EX_RIGHT };
    UINT i;

    for (i = 0; i < ARRAYSIZE(Sides); i++)
    {
        winetest_push_context("%ls %lx, ex style %lx", Class, Style, Sides[i]);
        /* The colon ends the sentence: on the left when the text is read from the right */
        Draw(Class, Style, Sides[i], L"nas:", Plain);
        Draw(Class, Style, Sides[i], L":nas", Swapped);
        Draw(Class, Style, Sides[i] | WS_EX_RTLREADING, L"nas:", Marked);
        ok(memcmp(Plain, Swapped, sizeof(Plain)), "Nothing can be told from the picture\n");
        ok(!memcmp(Marked, Marks ? Swapped : Plain, sizeof(Plain)), "The text is read from the %s\n",
           !memcmp(Marked, Swapped, sizeof(Plain)) ? "right" : !memcmp(Marked, Plain, sizeof(Plain)) ? "left" : "wrong place");
        winetest_pop_context();
    }
}

static void
TestAll(BOOL Version6)
{
    static const DWORD Labels[] =
    {
        SS_LEFT, SS_CENTER, SS_RIGHT, SS_SIMPLE, SS_LEFTNOWORDWRAP, SS_SIMPLE | SS_NOPREFIX, SS_LEFT | SS_NOPREFIX,
        SS_LEFT | SS_NOPREFIX | SS_EDITCONTROL, SS_LEFT | SS_CENTERIMAGE, SS_LEFT | SS_ENDELLIPSIS,
        SS_LEFT | WS_DISABLED,
    };
    static const DWORD Buttons[] =
    {
        BS_PUSHBUTTON, BS_DEFPUSHBUTTON, BS_AUTOCHECKBOX, BS_AUTORADIOBUTTON, BS_GROUPBOX, BS_PUSHBUTTON | BS_MULTILINE,
        BS_AUTOCHECKBOX | BS_PUSHLIKE, BS_PUSHBUTTON | WS_DISABLED,
    };
    static DWORD First[CX * CY];
    static const DWORD Buttons6[] = { BS_SPLITBUTTON, BS_COMMANDLINK };
    /* Only the labels of version 6 follow the style on every system, the others where Hebrew and Arabic are enabled */
    BOOL MiddleEast = GetSystemMetrics(SM_MIDEASTENABLED) != 0;
    UINT i;

    for (i = 0; i < ARRAYSIZE(Labels); i++)
        TestControl(WC_STATICW, Labels[i], Version6 || MiddleEast);
    /* On Windows 11 the first button of the process, and no later one, follows the style on every system */
    Draw(WC_BUTTONW, BS_PUSHBUTTON, WS_EX_RTLREADING, L"nas:", First);
    for (i = 0; i < ARRAYSIZE(Buttons); i++)
        TestControl(WC_BUTTONW, Buttons[i], MiddleEast);
    for (i = 0; Version6 && i < ARRAYSIZE(Buttons6); i++)
        TestControl(WC_BUTTONW, Buttons6[i], MiddleEast);
}

START_TEST(RtlReading)
{
    BITMAPINFO Info = { { sizeof(Info.bmiHeader), CX, -CY, 1, 32, BI_RGB } };
    ACTCTXW Context = { sizeof(Context) };
    WCHAR Path[MAX_PATH], *Separator;
    HBITMAP Bitmap, Old;
    ULONG_PTR Cookie;
    HANDLE ActCtx;

    InitCommonControls();
    Parent = CreateWindowExW(0, L"#32770", L"", WS_POPUP, 0, 0, CX, CY, NULL, NULL, GetModuleHandleW(NULL), NULL);
    MemoryDc = CreateCompatibleDC(NULL);
    Bitmap = CreateDIBSection(NULL, &Info, DIB_RGB_COLORS, (void **)&Bits, NULL, 0);
    ok(Parent && MemoryDc && Bitmap, "Nothing to draw on: %lu\n", GetLastError());
    if (!Parent || !MemoryDc || !Bitmap)
        return;
    Old = SelectObject(MemoryDc, Bitmap);

    winetest_push_context("version 6");
    TestAll(TRUE);
    winetest_pop_context();

    GetModuleFileNameW(NULL, Path, MAX_PATH);
    Separator = wcsrchr(Path, L'\\');
    if (Separator)
        wcscpy(Separator + 1, L"comctl32v5.manifest");
    Context.lpSource = Path;
    ActCtx = CreateActCtxW(&Context);
    if (ActCtx == INVALID_HANDLE_VALUE || !ActivateActCtx(ActCtx, &Cookie))
    {
        skip("comctl32v5.manifest is not next to the test\n");
    }
    else
    {
        winetest_push_context("version 5");
        TestAll(FALSE);
        winetest_pop_context();
        DeactivateActCtx(0, Cookie);
        ReleaseActCtx(ActCtx);
    }

    SelectObject(MemoryDc, Old);
    DeleteObject(Bitmap);
    DeleteDC(MemoryDc);
    DestroyWindow(Parent);
}
