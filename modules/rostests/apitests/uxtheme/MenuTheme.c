/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Test the MENU visual style class
 * COPYRIGHT:   Copyright 2026 Ostap Brehin <osbre@protonmail.com>
 */

#include <apitest.h>
#include <windows.h>
#include <uxtheme.h>
#include <libernt/lnttheme.h>
#include <vsstyle.h>
#include <vssym32.h>

#define TEXT_WIDTH 64
#define TEXT_HEIGHT 24
#define TEXT_BACKGROUND 0x00202020

static void
test_text_color(HTHEME Theme, int Part, int State, COLORREF Expected)
{
    COLORREF Color = 0xdeadbe;
    HRESULT hr;

    hr = GetThemeColor(Theme, Part, State, TMT_TEXTCOLOR, &Color);
    ok(hr == S_OK, "part %d state %d: GetThemeColor returned 0x%08lx\n", Part, State, hr);
    if (GetSysColor(COLOR_MENUTEXT) == RGB(0, 0, 0))
        ok(Color == Expected, "part %d state %d: text color 0x%06lx, expected 0x%06lx\n", Part, State, Color, Expected);
}

static void
test_draw_text(HTHEME Theme, int Part, int State)
{
    BITMAPINFO Info = {{sizeof(BITMAPINFOHEADER), TEXT_WIDTH, -TEXT_HEIGHT, 1, 32, BI_RGB}};
    RECT Rect = {0, 0, TEXT_WIDTH, TEXT_HEIGHT};
    DTTOPTS Options = {sizeof(Options)};
    HBITMAP Bitmap, OldBitmap;
    DWORD *Bits;
    HDC Dc;
    HRESULT hr;
    int i, Lit = 0, Other = 0;

    Dc = CreateCompatibleDC(NULL);
    ok(Dc != NULL, "CreateCompatibleDC failed\n");
    Bitmap = CreateDIBSection(Dc, &Info, DIB_RGB_COLORS, (void **)&Bits, NULL, 0);
    ok(Bitmap != NULL, "CreateDIBSection failed\n");
    if (!Dc || !Bitmap)
        goto Cleanup;
    OldBitmap = SelectObject(Dc, Bitmap);
    for (i = 0; i < TEXT_WIDTH * TEXT_HEIGHT; i++)
        Bits[i] = TEXT_BACKGROUND;

    Options.dwFlags = DTT_TEXTCOLOR;
    Options.crText = RGB(255, 255, 255);
    hr = DrawThemeTextEx(Theme, Dc, Part, State, L"File", -1, DT_SINGLELINE | DT_CENTER | DT_VCENTER, &Rect, &Options);
    ok(hr == S_OK, "part %d state %d: DrawThemeTextEx returned 0x%08lx\n", Part, State, hr);
    GdiFlush();
    for (i = 0; i < TEXT_WIDTH * TEXT_HEIGHT; i++)
    {
        if (Bits[i] == 0x00ffffff)
            Lit++;
        else if (Bits[i] != TEXT_BACKGROUND)
            Other++;
    }
    ok(Lit > 0, "part %d state %d: no pixel in the text color\n", Part, State);
    ok(Lit + Other < TEXT_WIDTH * TEXT_HEIGHT / 2, "part %d state %d: %d of %d pixels changed\n",
       Part, State, Lit + Other, TEXT_WIDTH * TEXT_HEIGHT);
    SelectObject(Dc, OldBitmap);

Cleanup:
    if (Bitmap)
        DeleteObject(Bitmap);
    if (Dc)
        DeleteDC(Dc);
}

static void
test_draw_background(HTHEME Theme, int Part, int State, BOOL ExpectUntouched)
{
    BITMAPINFO Info = {{sizeof(BITMAPINFOHEADER), TEXT_WIDTH, -TEXT_HEIGHT, 1, 32, BI_RGB}};
    RECT Rect = {0, 0, TEXT_WIDTH, TEXT_HEIGHT};
    HBITMAP Bitmap, OldBitmap;
    DWORD *Bits, Center;
    HDC Dc;
    HRESULT hr;
    int i, Changed = 0, Uneven = 0;

    Dc = CreateCompatibleDC(NULL);
    ok(Dc != NULL, "CreateCompatibleDC failed\n");
    Bitmap = CreateDIBSection(Dc, &Info, DIB_RGB_COLORS, (void **)&Bits, NULL, 0);
    ok(Bitmap != NULL, "CreateDIBSection failed\n");
    if (!Dc || !Bitmap)
    {
        if (Bitmap)
            DeleteObject(Bitmap);
        if (Dc)
            DeleteDC(Dc);
        return;
    }
    OldBitmap = SelectObject(Dc, Bitmap);
    for (i = 0; i < TEXT_WIDTH * TEXT_HEIGHT; i++)
        Bits[i] = TEXT_BACKGROUND;

    hr = DrawThemeBackground(Theme, Dc, Part, State, &Rect, NULL);
    ok(hr == S_OK, "part %d state %d: DrawThemeBackground returned 0x%08lx\n", Part, State, hr);
    GdiFlush();
    Center = Bits[(TEXT_HEIGHT / 2) * TEXT_WIDTH + TEXT_WIDTH / 2];
    for (i = 0; i < TEXT_WIDTH * TEXT_HEIGHT; i++)
    {
        if (Bits[i] != TEXT_BACKGROUND)
            Changed++;
        if (Bits[i] != Center)
            Uneven++;
    }
    if (ExpectUntouched)
        ok(Changed == 0, "part %d state %d: %d of %d pixels changed\n", Part, State, Changed, TEXT_WIDTH * TEXT_HEIGHT);
    else
        ok(Uneven == 0, "part %d state %d: %d of %d pixels differ from the center 0x%06lx\n",
           Part, State, Uneven, TEXT_WIDTH * TEXT_HEIGHT, Center);
    SelectObject(Dc, OldBitmap);
    DeleteObject(Bitmap);
    DeleteDC(Dc);
}

START_TEST(MenuTheme)
{
    WNDCLASSW Class = {0};
    HTHEME Theme;
    HWND Window;

    if (!IsThemeActive())
    {
        skip("No visual style is active\n");
        return;
    }

    Class.lpfnWndProc = DefWindowProcW;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = L"MenuThemeTest";
    RegisterClassW(&Class);
    Window = CreateWindowExW(0, Class.lpszClassName, L"MenuTheme", WS_OVERLAPPEDWINDOW,
                             0, 0, 200, 100, NULL, NULL, Class.hInstance, NULL);
    ok(Window != NULL, "CreateWindowExW failed: %lu\n", GetLastError());
    if (!Window)
        return;

    SetLastError(0xdeadbeef);
    Theme = OpenThemeData(Window, VSCLASS_MENU);
    ok(Theme != NULL, "OpenThemeData(MENU) failed: 0x%08lx\n", GetLastError());
    if (Theme)
    {
        ok(IsThemePartDefined(Theme, MENU_BARITEM, 0), "MENU_BARITEM is not defined\n");
        ok(IsThemePartDefined(Theme, MENU_POPUPITEM, 0), "MENU_POPUPITEM is not defined\n");

        test_text_color(Theme, MENU_BARITEM, MBI_NORMAL, RGB(0, 0, 0));
        test_text_color(Theme, MENU_BARITEM, MBI_HOT, RGB(0, 0, 0));
        test_text_color(Theme, MENU_BARITEM, MBI_PUSHED, RGB(0, 0, 0));
        test_text_color(Theme, MENU_BARITEM, MBI_DISABLED, RGB(0x6d, 0x6d, 0x6d));
        test_text_color(Theme, MENU_BARITEM, MBI_DISABLEDHOT, RGB(0x6d, 0x6d, 0x6d));
        test_text_color(Theme, MENU_BARITEM, MBI_DISABLEDPUSHED, RGB(0x6d, 0x6d, 0x6d));
        test_text_color(Theme, MENU_POPUPITEM, MPI_NORMAL, RGB(0, 0, 0));
        test_text_color(Theme, MENU_POPUPITEM, MPI_HOT, RGB(0, 0, 0));
        test_text_color(Theme, MENU_POPUPITEM, MPI_DISABLED, RGB(0x9f, 0x9f, 0x9f));
        test_text_color(Theme, MENU_POPUPITEM, MPI_DISABLEDHOT, RGB(0x9f, 0x9f, 0x9f));

        test_draw_text(Theme, MENU_BARITEM, MBI_NORMAL);
        test_draw_text(Theme, MENU_POPUPITEM, MPI_NORMAL);
        test_draw_background(Theme, MENU_BARITEM, MBI_NORMAL, TRUE);
        test_draw_background(Theme, MENU_BARBACKGROUND, MB_ACTIVE, FALSE);

        CloseThemeData(Theme);
    }

    DestroyWindow(Window);
    UnregisterClassW(Class.lpszClassName, Class.hInstance);
}

START_TEST(MenuPopup)
{
    static const struct
    {
        int Part, State;
    } Cases[] =
    {
        { MENU_POPUPBACKGROUND, 0 },
        { MENU_POPUPGUTTER, 0 },
        { MENU_POPUPITEM, MPI_NORMAL },
        { MENU_POPUPITEM, MPI_DISABLED },
        { MENU_POPUPITEM, MPI_HOT },
        { MENU_POPUPITEM, MPI_DISABLEDHOT },
        { MENU_POPUPSEPARATOR, 0 }
    };
    BITMAPINFO Info = {{sizeof(BITMAPINFOHEADER), TEXT_WIDTH, -TEXT_HEIGHT, 1, 32, BI_RGB}};
    RECT Rect = {0, 0, TEXT_WIDTH, TEXT_HEIGHT};
    HWND Window;
    HTHEME Theme;
    HDC Dc;
    HBITMAP Bitmap, OldBitmap;
    DWORD *Bits;
    UINT i, x, y;

    Window = CreateWindowW(L"STATIC", NULL, WS_POPUP, 0, 0, TEXT_WIDTH, TEXT_HEIGHT, NULL, NULL, NULL, NULL);
    ok(Window != NULL, "CreateWindow failed with %lu\n", GetLastError());
    if (!Window)
        return;
    Theme = OpenThemeData(Window, VSCLASS_MENU);
    ok(Theme != NULL, "OpenThemeData failed with %lu\n", GetLastError());
    if (!Theme)
    {
        DestroyWindow(Window);
        return;
    }

    Dc = CreateCompatibleDC(NULL);
    Bitmap = CreateDIBSection(Dc, &Info, DIB_RGB_COLORS, (void **)&Bits, NULL, 0);
    ok(Dc && Bitmap, "Cannot create the drawing surface, error %lu\n", GetLastError());
    if (Dc && Bitmap)
    {
        OldBitmap = SelectObject(Dc, Bitmap);
        for (i = 0; i < _countof(Cases); ++i)
        {
            int Part = Cases[i].Part, State = Cases[i].State;
            UINT Rows = 0, Changed = 0, Uneven = 0;
            BOOL Hot = Part == MENU_POPUPITEM && (State == MPI_HOT || State == MPI_DISABLEDHOT);
            DWORD Background = 0x00389abd;
            BOOL Transparent, ExpectedTransparent = Part == MENU_POPUPITEM || Part == MENU_POPUPSEPARATOR;
            HRESULT hr;

            Transparent = !!IsThemeBackgroundPartiallyTransparent(Theme, Part, State);
            ok(Transparent == ExpectedTransparent, "Part %d state %d reports partial transparency %d, expected %d\n",
               Part, State, Transparent, ExpectedTransparent);

            for (x = 0; x < TEXT_WIDTH * TEXT_HEIGHT; ++x)
                Bits[x] = Background;
            hr = DrawThemeBackground(Theme, Dc, Part, State, &Rect, NULL);
            ok(hr == S_OK, "part %d state %d returned %#lx\n", Part, State, hr);
            GdiFlush();

            for (y = 0; y < TEXT_HEIGHT; ++y)
            {
                UINT Before = Changed;
                for (x = 0; x < TEXT_WIDTH; ++x)
                {
                    DWORD Pixel = Bits[y * TEXT_WIDTH + x];
                    if (Pixel != Background)
                        ++Changed;
                    if (Pixel != Bits[0])
                        ++Uneven;
                }
                if (Before != Changed)
                    ++Rows;
            }

            if (Part == MENU_POPUPSEPARATOR)
                ok(Rows == 1 && Changed == TEXT_WIDTH, "Separator painted %u pixels on %u rows\n", Changed, Rows);
            else if (Part == MENU_POPUPITEM && !Hot)
                ok(!Changed, "Item state %d covered %u background pixels\n", State, Changed);
            else
                ok(Changed && !Uneven, "part %d state %d changed %u pixels with %u differing from the corner\n",
                   Part, State, Changed, Uneven);

            if (Hot)
            {
                DWORD Color = Bits[0];
                for (x = 0; x < TEXT_WIDTH * TEXT_HEIGHT; ++x)
                    Bits[x] = TEXT_BACKGROUND;
                hr = DrawThemeBackground(Theme, Dc, Part, State, &Rect, NULL);
                GdiFlush();
                ok(hr == S_OK && Bits[0] != TEXT_BACKGROUND && Bits[0] != Color,
                   "State %d returned %#lx, over light %#lx, over dark %#lx\n", State, hr, Color, Bits[0]);
            }
        }
        SelectObject(Dc, OldBitmap);
    }
    if (Bitmap)
        DeleteObject(Bitmap);
    if (Dc)
        DeleteDC(Dc);
    CloseThemeData(Theme);
    DestroyWindow(Window);
}

static int get_color_brightness(COLORREF Color)
{
    return (299 * GetRValue(Color) + 587 * GetGValue(Color) + 114 * GetBValue(Color)) / 1000;
}

static void test_menu_bar_states(HTHEME Theme, HDC Dc)
{
    static const int BarStates[] = {MBI_NORMAL, MBI_HOT, MBI_PUSHED};
    RECT Rect = {0, 0, TEXT_WIDTH, TEXT_HEIGHT};
    COLORREF SystemText = GetSysColor(COLOR_MENUTEXT);
    UINT Index;

    for (Index = 0; Index < ARRAYSIZE(BarStates); Index++)
    {
        int State = BarStates[Index];
        COLORREF Background, Text = CLR_INVALID;
        int Brightness;
        HRESULT hr;

        hr = DrawThemeBackground(Theme, Dc, MENU_BARBACKGROUND, MB_ACTIVE, &Rect, NULL);
        ok_hr(hr, S_OK);
        hr = DrawThemeBackground(Theme, Dc, MENU_BARITEM, State, &Rect, NULL);
        ok_hr(hr, S_OK);
        Background = GetPixel(Dc, TEXT_WIDTH / 2, TEXT_HEIGHT / 2);
        Brightness = get_color_brightness(Background);
        ok(abs(get_color_brightness(SystemText) - Brightness) >= 96,
           "Menu bar state %d has poor contrast for system text %#lx on %#lx\n", State, SystemText, Background);
        hr = GetThemeColor(Theme, MENU_BARITEM, State, TMT_TEXTCOLOR, &Text);
        ok_hr(hr, S_OK);
        ok(abs(get_color_brightness(Text) - Brightness) >= 96,
           "Menu bar state %d has poor contrast for themed text %#lx on %#lx\n", State, Text, Background);
    }
}

static void test_menu_bar_contrast(HTHEME Theme)
{
    BITMAPINFO Info = {{sizeof(BITMAPINFOHEADER), TEXT_WIDTH, -TEXT_HEIGHT, 1, 32, BI_RGB}};
    HDC Dc = CreateCompatibleDC(NULL);
    HBITMAP Bitmap, OldBitmap;
    DWORD *Bits;

    ok(Dc != NULL, "Could not create a memory DC\n");
    if (!Dc)
        return;
    Bitmap = CreateDIBSection(Dc, &Info, DIB_RGB_COLORS, (void **)&Bits, NULL, 0);
    ok(Bitmap != NULL, "Could not create the menu bar bitmap\n");
    if (Bitmap)
    {
        OldBitmap = SelectObject(Dc, Bitmap);
        test_menu_bar_states(Theme, Dc);
        SelectObject(Dc, OldBitmap);
        DeleteObject(Bitmap);
    }
    DeleteDC(Dc);
}

START_TEST(MenuBarContrast)
{
    WCHAR Selection[64];
    DWORD Size = sizeof(Selection);
    HWND Window;
    HTHEME Theme;

    if (!IsThemeActive())
    {
        skip("No visual style is active\n");
        return;
    }
    if (GetSysColor(COLOR_MENUTEXT) != RGB(0, 0, 0) &&
        (RegGetValueW(HKEY_CURRENT_USER, LNT_THEME_KEY, LNT_THEME_VALUE_GLOBAL,
                      RRF_RT_REG_SZ, NULL, Selection, &Size) != ERROR_SUCCESS ||
         lstrcmpW(Selection, L"org.libernt.earzudark")))
    {
        skip("This test uses the default light palette or Earzu Dark\n");
        return;
    }

    Window = CreateWindowExW(0, L"STATIC", L"Menu bar contrast", WS_OVERLAPPEDWINDOW,
                            0, 0, 180, 90, NULL, NULL, GetModuleHandleW(NULL), NULL);
    ok(Window != NULL, "Could not create the theme window\n");
    if (!Window)
        return;
    Theme = OpenThemeData(Window, VSCLASS_MENU);
    ok(Theme != NULL, "Could not open MENU theme\n");
    if (Theme)
    {
        test_menu_bar_contrast(Theme);
        CloseThemeData(Theme);
    }
    DestroyWindow(Window);
}
