/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Toolbar theme handle lifetime and custom text colors
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */
#include <apitest.h>
#include <windows.h>
#include <commctrl.h>
#include <uxtheme.h>

static LRESULT CALLBACK
ColorProc(HWND Window, UINT Message, WPARAM WParam, LPARAM LParam, UINT_PTR Id, DWORD_PTR Data)
{
    if (Message == WM_NOTIFY)
    {
        NMTBCUSTOMDRAW *Draw = (NMTBCUSTOMDRAW *)LParam;
        if (Draw->nmcd.hdr.code == NM_CUSTOMDRAW)
        {
            if (Draw->nmcd.dwDrawStage == CDDS_PREPAINT)
                return CDRF_NOTIFYITEMDRAW;
            if (Draw->nmcd.dwDrawStage == CDDS_ITEMPREPAINT)
            {
                Draw->clrText = *(const COLORREF *)Data;
                return TBCDRF_USECDCOLORS | TBCDRF_NOBACKGROUND;
            }
        }
    }
    return DefSubclassProc(Window, Message, WParam, LParam);
}

static void
TestTextColor(HWND Parent, HWND Toolbar)
{
    COLORREF Ink;
    TBBUTTON Button = { I_IMAGENONE, 77, TBSTATE_ENABLED, BTNS_BUTTON | BTNS_AUTOSIZE | BTNS_SHOWTEXT,
                        { 0 }, 0, (INT_PTR)L"MMMMMMMMMMMM" };
    HDC Dc = CreateCompatibleDC(NULL);
    BITMAPINFO Info = { { sizeof(BITMAPINFOHEADER), 400, -40, 1, 32, BI_RGB } };
    DWORD *Pixels;
    HBITMAP DIB = CreateDIBSection(Dc, &Info, DIB_RGB_COLORS, (void **)&Pixels, NULL, 0);
    HGDIOBJ Previous;
    UINT i, j, Found;

    ok(Dc && DIB, "Failed to make toolbar surface\n");
    if (DIB && Dc)
    {
        Previous = SelectObject(Dc, DIB);
        ok(SetWindowSubclass(Parent, ColorProc, 1, (DWORD_PTR)&Ink), "Failed to subclass parent\n");
        SendMessageW(Toolbar, TB_BUTTONSTRUCTSIZE, sizeof(Button), 0);
        ok(SendMessageW(Toolbar, TB_ADDBUTTONSW, 1, (LPARAM)&Button), "Failed to add button\n");
        SendMessageW(Toolbar, TB_AUTOSIZE, 0, 0);
        for (i = 0; i < 2; ++i)
        {
            UINT Left = 400, Right = 0;
            RECT Item = { 0 };
            Ink = i ? RGB(255, 0, 255) : RGB(0, 255, 0);
            PatBlt(Dc, 0, 0, 400, 40, WHITENESS);
            SendMessageW(Toolbar, WM_PRINTCLIENT, (WPARAM)Dc, PRF_CLIENT | PRF_ERASEBKGND);
            GdiFlush();
            for (j = 0, Found = 0; j < 400 * 40; ++j)
            {
                DWORD Color = Pixels[j];
                if (i ? (GetGValue(Color) < 80 && GetRValue(Color) > 200 && GetBValue(Color) > 200) :
                        (GetGValue(Color) > 200 && GetRValue(Color) < 80 && GetBValue(Color) < 80))
                {
                    Left = min(Left, j % 400);
                    Right = max(Right, j % 400);
                    ++Found;
                }
            }
            ok(SendMessageW(Toolbar, TB_GETITEMRECT, 0, (LPARAM)&Item), "Missing item bounds\n");
            ok((INT)Left - Item.left < 12 && Item.right - (INT)Right <= 16,
               "Image-free button [%ld,%ld) has text from %u to %u\n", Item.left, Item.right, Left, Right);
            ok(Found >= 8, "Text ignored TBCDRF_USECDCOLORS, color %#lx, %u matching pixels\n", Ink, Found);
        }
        RemoveWindowSubclass(Parent, ColorProc, 1);
        SelectObject(Dc, Previous);
    }
    if (DIB)
        DeleteObject(DIB);
    if (Dc)
        DeleteDC(Dc);
}

START_TEST(ToolbarTheme)
{
    INITCOMMONCONTROLSEX Controls = { sizeof(Controls), ICC_BAR_CLASSES };
    HWND Parent, Toolbar;
    HTHEME Theme;
    DWORD i;

    ok(InitCommonControlsEx(&Controls), "Could not load toolbar controls\n");
    Parent = CreateWindowW(L"STATIC", NULL, WS_POPUP, 0, 0, 400, 40, NULL, NULL, GetModuleHandleW(NULL), NULL);
    ok(Parent != NULL, "Could not create parent\n");
    if (!Parent)
        return;
    Toolbar = CreateWindowW(TOOLBARCLASSNAMEW, NULL, WS_CHILD | TBSTYLE_LIST | TBSTYLE_FLAT | CCS_NORESIZE, 0, 0, 400, 40,
                            Parent, NULL, GetModuleHandleW(NULL), NULL);
    ok(Toolbar != NULL, "Could not create toolbar\n");
    if (!IsThemeActive() || !IsAppThemed())
    {
        skip("No active visual style\n");
    }
    else if (Toolbar)
    {
        TestTextColor(Parent, Toolbar);
        for (i = 0; i < 2; ++i)
        {
            ok_eq_int(SetWindowTheme(Toolbar, L"Explorer", NULL), S_OK);
            SendMessageW(Toolbar, WM_THEMECHANGED, 0, 0);
            Theme = GetWindowTheme(Toolbar);
            ok(Theme != NULL, "Missing toolbar theme, pass %lu\n", i);
            ok_eq_int(SetWindowTheme(Toolbar, L"", L""), S_OK);
            ok(!GetWindowTheme(Toolbar), "Disabled toolbar still has a theme, pass %lu\n", i);
        }
    }
    DestroyWindow(Parent);
}
