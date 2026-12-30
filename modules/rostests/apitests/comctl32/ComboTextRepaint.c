/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests that a drop-down list erases the old text when its selection changes
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <wingdi.h>
#include <winuser.h>
#include <commctrl.h>
#include <uxtheme.h>
#include <vsstyle.h>

#define COMBO_WIDTH 160
#define COMBO_HEIGHT 24

typedef struct _CAPTURE
{
    INT Width;
    INT Height;
    COLORREF Pixels[COMBO_WIDTH * COMBO_HEIGHT * 4];
} CAPTURE, *PCAPTURE;

typedef enum _SELECT_MODE
{
    SelectMessage,
    SelectKey,
    SelectClick
} SELECT_MODE;

static CAPTURE Reference[2], Current;

static
BOOL
Capture(
    _In_ HWND Combo,
    _In_ const COMBOBOXINFO *Info,
    _Out_ PCAPTURE Result)
{
    BITMAPINFO Header = { { sizeof(BITMAPINFOHEADER) } };
    HBITMAP Bitmap, OldBitmap;
    BOOL Success = FALSE;
    HDC Dc, MemoryDc;
    PVOID Bits;

    Result->Width = Info->rcItem.right - Info->rcItem.left;
    Result->Height = Info->rcItem.bottom - Info->rcItem.top;
    if (Result->Width <= 0 || Result->Height <= 0 ||
        Result->Width * Result->Height > (INT)ARRAYSIZE(Result->Pixels))
        return FALSE;

    Header.bmiHeader.biWidth = Result->Width;
    Header.bmiHeader.biHeight = -Result->Height;
    Header.bmiHeader.biPlanes = 1;
    Header.bmiHeader.biBitCount = 32;
    Dc = GetDC(Combo);
    if (!Dc)
        return FALSE;
    MemoryDc = CreateCompatibleDC(Dc);
    Bitmap = CreateDIBSection(Dc, &Header, DIB_RGB_COLORS, &Bits, NULL, 0);
    if (MemoryDc && Bitmap)
    {
        OldBitmap = SelectObject(MemoryDc, Bitmap);
        Success = BitBlt(MemoryDc, 0, 0, Result->Width, Result->Height, Dc,
                         Info->rcItem.left, Info->rcItem.top, SRCCOPY);
        GdiFlush();
        if (Success)
            CopyMemory(Result->Pixels, Bits, Result->Width * Result->Height * sizeof(COLORREF));
        SelectObject(MemoryDc, OldBitmap);
    }
    if (Bitmap)
        DeleteObject(Bitmap);
    if (MemoryDc)
        DeleteDC(MemoryDc);
    ReleaseDC(Combo, Dc);
    return Success;
}

static
INT
CountDifferences(
    _In_ const CAPTURE *First,
    _In_ const CAPTURE *Second)
{
    INT i, Count = 0;

    for (i = 0; i < First->Width * First->Height; i++)
        Count += (First->Pixels[i] ^ Second->Pixels[i]) & 0xFFFFFF ? 1 : 0;
    return Count;
}

static
VOID
SelectAndRepaint(
    _In_ HWND Combo,
    _In_ INT Item)
{
    SendMessageW(Combo, CB_SETCURSEL, Item, 0);
    RedrawWindow(Combo, NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_UPDATENOW);
}

static
VOID
TestSelect(
    _In_ HWND Combo,
    _In_ const COMBOBOXINFO *Info,
    _In_ PCSTR Context,
    _In_ SELECT_MODE Mode,
    _In_ INT Item)
{
    static const PCSTR Names[] = { "CB_SETCURSEL", "arrow key", "click" };
    INT Differences = -1;
    LPARAM Point;

    SelectAndRepaint(Combo, !Item);
    switch (Mode)
    {
    case SelectMessage:
        SendMessageW(Combo, CB_SETCURSEL, Item, 0);
        break;
    case SelectKey:
        SendMessageW(Combo, WM_KEYDOWN, Item ? VK_DOWN : VK_UP, 0);
        SendMessageW(Combo, WM_KEYUP, Item ? VK_DOWN : VK_UP, 0);
        break;
    case SelectClick:
        SendMessageW(Combo, CB_SHOWDROPDOWN, TRUE, 0);
        Point = MAKELPARAM(5, Item * SendMessageW(Info->hwndList, LB_GETITEMHEIGHT, 0, 0) + 2);
        SendMessageW(Info->hwndList, WM_MOUSEMOVE, 0, Point);
        SendMessageW(Info->hwndList, WM_LBUTTONDOWN, MK_LBUTTON, Point);
        SendMessageW(Info->hwndList, WM_LBUTTONUP, 0, Point);
        break;
    }
    ok(SendMessageW(Combo, CB_GETCURSEL, 0, 0) == Item, "%s %s: item %d is not selected\n",
       Context, Names[Mode], Item);

    UpdateWindow(Combo);
    if (Capture(Combo, Info, &Current))
        Differences = CountDifferences(&Current, &Reference[Item]);
    ok(Differences == 0, "%s %s: item %d differs from a full repaint in %d pixels\n",
       Context, Names[Mode], Item, Differences);
}

static
VOID
TestCombo(
    _In_ HWND Parent,
    _In_ PCSTR Context,
    _In_ BOOL Themed)
{
    COMBOBOXINFO Info = { sizeof(Info) };
    HWND Combo;
    HTHEME Theme;
    INT Item;

    Combo = CreateWindowExW(0, WC_COMBOBOXW, L"", WS_CHILD | WS_VISIBLE | WS_TABSTOP | CBS_DROPDOWNLIST,
                            10, 10, COMBO_WIDTH, 120, Parent, NULL, NULL, NULL);
    ok(Combo != NULL, "%s: CreateWindowExW failed: %lu\n", Context, GetLastError());
    if (!Combo)
        return;
    Theme = GetWindowTheme(Combo);
    ok(!!Theme == Themed, "%s: theme %p\n", Context, Theme);
    if (Themed && Theme && !IsThemePartDefined(Theme, CP_READONLY, 0))
        skip("%s: CP_READONLY is missing, testing only the fallback repaint\n", Context);

    SendMessageW(Combo, WM_SETFONT, (WPARAM)GetStockObject(DEFAULT_GUI_FONT), FALSE);
    SendMessageW(Combo, CB_ADDSTRING, 0, (LPARAM)L"MWMWMWMWMW");
    SendMessageW(Combo, CB_ADDSTRING, 0, (LPARAM)L"ililililil");
    ok(GetComboBoxInfo(Combo, &Info), "%s: GetComboBoxInfo failed: %lu\n", Context, GetLastError());
    SetFocus(Combo);
    ok(GetFocus() == Combo, "%s: the focus is on %p\n", Context, GetFocus());

    for (Item = 0; Item < 2; Item++)
    {
        SelectAndRepaint(Combo, Item);
        ok(Capture(Combo, &Info, &Reference[Item]), "%s: no capture of item %d\n", Context, Item);
    }
    ok(CountDifferences(&Reference[0], &Reference[1]) != 0, "%s: both items look the same\n", Context);

    for (Item = 1; Item >= 0; Item--)
    {
        TestSelect(Combo, &Info, Context, SelectMessage, Item);
        TestSelect(Combo, &Info, Context, SelectKey, Item);
        TestSelect(Combo, &Info, Context, SelectClick, Item);
    }
    DestroyWindow(Combo);
}

static
VOID
TestCombos(VOID)
{
    ACTCTXW ActCtxInfo = { sizeof(ActCtxInfo) };
    WCHAR Path[MAX_PATH], *Separator;
    ULONG_PTR Cookie;
    HANDLE ActCtx;
    HWND Parent;

    InitCommonControls();
    SetCursorPos(0, 0);
    Parent = CreateWindowExW(0, L"STATIC", L"", WS_OVERLAPPEDWINDOW | WS_VISIBLE,
                             100, 100, 300, 250, NULL, NULL, NULL, NULL);
    ok(Parent != NULL, "CreateWindowExW failed: %lu\n", GetLastError());
    if (!Parent)
        return;
    SetForegroundWindow(Parent);

    if (IsThemeActive() && IsAppThemed())
        TestCombo(Parent, "v6", TRUE);
    else
        skip("The process has no active theme\n");

    GetModuleFileNameW(NULL, Path, ARRAYSIZE(Path));
    Separator = wcsrchr(Path, L'\\');
    if (Separator)
        wcscpy(Separator + 1, L"comctl32v5.manifest");
    ActCtxInfo.lpSource = Path;
    ActCtx = CreateActCtxW(&ActCtxInfo);
    if (ActCtx == INVALID_HANDLE_VALUE)
    {
        skip("comctl32v5.manifest is not next to the test\n");
    }
    else
    {
        BOOL Activated = ActivateActCtx(ActCtx, &Cookie);

        ok(Activated, "ActivateActCtx failed: %lu\n", GetLastError());
        if (Activated)
        {
            TestCombo(Parent, "v5", FALSE);
            DeactivateActCtx(0, Cookie);
        }
        ReleaseActCtx(ActCtx);
    }
    DestroyWindow(Parent);
}

START_TEST(ComboTextRepaint)
{
    BOOL Animation = TRUE;

    ok(SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &Animation, 0),
       "SPI_GETCLIENTAREAANIMATION failed: %lu\n", GetLastError());
    ok(SystemParametersInfoW(SPI_SETCLIENTAREAANIMATION, 0, NULL, 0),
       "SPI_SETCLIENTAREAANIMATION failed: %lu\n", GetLastError());
    TestCombos();
    SystemParametersInfoW(SPI_SETCLIENTAREAANIMATION, 0, (PVOID)(ULONG_PTR)Animation, 0);
}
