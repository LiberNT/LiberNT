/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     The Settings sidebar follows the LiberNT design: head, account, pill search, then the navigation
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <windows.h>
#include <commctrl.h>
#include <dwmapi.h>

#define IDC_SEARCH 100

typedef struct _CHROME_FIND
{
    HWND Tree;
    HWND HeadToolbar;
    LONG HeadBottom;
    LONG SidebarRight;
    HWND Parent;
} CHROME_FIND;

static BOOL CALLBACK
ChromeFindChild(HWND Window, LPARAM Param)
{
    CHROME_FIND *Find = (CHROME_FIND *)Param;
    WCHAR Class[64];
    RECT Rect;

    if (GetParent(Window) != Find->Parent || !IsWindowVisible(Window) || !GetClassNameW(Window, Class, _countof(Class)))
        return TRUE;
    GetWindowRect(Window, &Rect);
    MapWindowPoints(NULL, Find->Parent, (POINT *)&Rect, 2);
    if (!lstrcmpiW(Class, WC_TREEVIEWW))
        Find->Tree = Window;
    if (!lstrcmpiW(Class, TOOLBARCLASSNAMEW) && Rect.top < Find->HeadBottom && Rect.left < Find->SidebarRight)
        Find->HeadToolbar = Window;
    return TRUE;
}

static LONG
ContentGutter(HWND Window)
{
    HWND Child = NULL;
    RECT Client, Box;

    GetClientRect(Window, &Client);
    while ((Child = FindWindowExW(Window, Child, L"ScrollBar", NULL)) != NULL)
    {
        if (!IsWindowVisible(Child))
            continue;
        GetWindowRect(Child, &Box);
        MapWindowPoints(NULL, Window, (POINT *)&Box, 2);
        if (Box.top > Client.top && Box.right > Client.right - 24)
            return Client.right - Box.left;
    }
    return 0;
}

START_TEST(SettingsChrome)
{
    WCHAR Path[MAX_PATH];
    STARTUPINFOW Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Info;
    CHROME_FIND Find = { 0 };
    HWND Window, Search;
    RECT SearchRect, TreeRect;
    LONG Center, PaneTop = 0;
    UINT Dpi;
    GetWindowsDirectoryW(Path, _countof(Path));
    lstrcatW(Path, L"\\ImmersiveControlPanel\\systemsettings.exe");
    if (!CreateProcessW(Path, NULL, NULL, NULL, FALSE, 0, NULL, NULL, &Startup, &Info))
    {
        skip("systemsettings.exe did not start: %lu\n", GetLastError());
        return;
    }
    WaitForInputIdle(Info.hProcess, INFINITE);
    Window = FindWindowW(L"LiberNTSettingsWindow", NULL);
    ok(Window != NULL, "The Settings window is missing\n");
    if (!Window)
        goto Done;
    Dpi = GetDpiForWindow(Window);
    Search = GetDlgItem(Window, IDC_SEARCH);
    ok(Search != NULL, "The search box is missing\n");
    Find.Parent = Window;
    Find.HeadBottom = MulDiv(48, Dpi, 96);
    Find.SidebarRight = MulDiv(248, Dpi, 96);
    EnumChildWindows(Window, ChromeFindChild, (LPARAM)&Find);
    ok(Find.Tree != NULL, "The navigation list is missing\n");
    ok(Find.HeadToolbar == NULL, "The sidebar head still shows navigation buttons\n");
    if (!Search || !Find.Tree)
        goto Close;
    ok(!(GetWindowLongPtrW(Search, GWL_EXSTYLE) & WS_EX_CLIENTEDGE), "The search box has a sunken edge instead of a pill\n");
    GetWindowRect(Search, &SearchRect);
    MapWindowPoints(NULL, Window, (POINT *)&SearchRect, 2);
    GetWindowRect(Find.Tree, &TreeRect);
    MapWindowPoints(NULL, Window, (POINT *)&TreeRect, 2);
    ok(TreeRect.left == MulDiv(8, Dpi, 96) && TreeRect.right == MulDiv(248, Dpi, 96),
       "The navigation spans %ld to %ld instead of 8 to the sidebar edge at 248, where its scrollbar gutter sits\n",
       TreeRect.left, TreeRect.right);
    ok(SearchRect.left == MulDiv(8 + 1 + 12 + 16 + 8, Dpi, 96),
       "The search text starts at %ld instead of after the border, the 12 pixel padding, the 16 pixel icon and the 8 "
       "pixel gap\n",
       SearchRect.left);
    {
        HDC Dc = GetDC(Window);
        LONG X, Y, Ink = 0, Early = 0, Top = (SearchRect.top + SearchRect.bottom) / 2 - MulDiv(8, Dpi, 96),
             Bottom = (SearchRect.top + SearchRect.bottom) / 2 + MulDiv(8, Dpi, 96);
        COLORREF Fill;

        RedrawWindow(Window, NULL, NULL, RDW_INVALIDATE | RDW_UPDATENOW);
        Fill = GetPixel(Dc, MulDiv(8 + 4, Dpi, 96), (SearchRect.top + SearchRect.bottom) / 2);
        for (Y = Top; Y < Bottom; Y++)
        {
            for (X = MulDiv(8 + 3, Dpi, 96); X < MulDiv(8 + 1 + 12 + 2 + 2, Dpi, 96); X++)
            {
                COLORREF Color = GetPixel(Dc, X, Y);
                LONG Contrast = abs(GetRValue(Fill) - GetRValue(Color)) + abs(GetGValue(Fill) - GetGValue(Color)) +
                                abs(GetBValue(Fill) - GetBValue(Color));

                if (Contrast > 3 * 40)
                {
                    if (X < MulDiv(8 + 1 + 12 + 2, Dpi, 96))
                        Early++;
                    else
                        Ink++;
                }
            }
        }
        ReleaseDC(Window, Dc);
        ok(Early == 0 && Ink > 0,
           "The search glyph inks %ld pixels before x 23 and %ld at 23: its 16 pixel box must start at 21, after the "
           "border and the 12 pixel padding\n",
           Early, Ink);
    }
    ok((LONG)SendMessageW(Find.Tree, TVM_GETITEMHEIGHT, 0, 0) == MulDiv(40, Dpi, 96),
       "Navigation items are %ld pixels apart instead of 38 plus a gap of 2\n",
       (LONG)SendMessageW(Find.Tree, TVM_GETITEMHEIGHT, 0, 0));
    ok(SearchRect.left > MulDiv(8, Dpi, 96) && SearchRect.right < MulDiv(240, Dpi, 96),
       "The search text spans %ld to %ld outside the pill\n", SearchRect.left, SearchRect.right);
    Center = (SearchRect.top + SearchRect.bottom) / 2;
    ok(abs(TreeRect.top - (Center + MulDiv(16, Dpi, 96) + MulDiv(10, Dpi, 96))) <= 1,
       "The navigation starts at %ld instead of 10 below the 32 pixel search pill centred at %ld\n", TreeRect.top,
       Center);

    {
        RECT Client;
        HDC Dc;
        COLORREF Top, Bottom;
        LONG X = MulDiv(248 + 4, Dpi, 96);

        RedrawWindow(Window, NULL, NULL, RDW_INVALIDATE | RDW_UPDATENOW | RDW_ALLCHILDREN);
        GetClientRect(Window, &Client);
        Dc = GetDC(Window);
        while (PaneTop < Client.bottom / 2 && GetPixel(Dc, Client.right - MulDiv(200, Dpi, 96), PaneTop) == RGB(0, 0, 0))
            PaneTop++;
        if (PaneTop >= Client.bottom / 2)
            PaneTop = 0;
        Top = GetPixel(Dc, X, PaneTop + MulDiv(6, Dpi, 96));
        Bottom = GetPixel(Dc, X, Client.bottom / 2);
        ReleaseDC(Window, Dc);
        ok(Top == Bottom, "The title area beside the sidebar is 0x%06lx instead of the content pane's 0x%06lx\n", Top,
           Bottom);
    }

    {
        RECT Edit;
        HDC Dc;
        COLORREF Back;
        LONG X, Y, Ink = 0;

        GetClientRect(Search, &Edit);
        RedrawWindow(Search, NULL, NULL, RDW_INVALIDATE | RDW_UPDATENOW);
        Dc = GetDC(Search);
        Back = GetPixel(Dc, Edit.right - 2, Edit.bottom / 2);
        for (Y = 0; Y < Edit.bottom; Y++)
        {
            for (X = Edit.right / 4; X < Edit.right / 2; X++)
                Ink += GetPixel(Dc, X, Y) != Back;
        }
        ReleaseDC(Search, Dc);
        ok(Ink > 0, "The focused, empty search box hides its placeholder\n");
        {
            BITMAPINFO Info = { { sizeof(BITMAPINFOHEADER), 0, 0, 1, 32, BI_RGB } };
            HDC Source = GetDC(Window), Memory = CreateCompatibleDC(Source);
            RECT Box;
            PVOID Bits = NULL;
            HBITMAP Bitmap;
            LONG Width, Height;

            GetWindowRect(Search, &Box);
            MapWindowPoints(NULL, Window, (POINT *)&Box, 2);
            Width = Box.right - Box.left + MulDiv(8, Dpi, 96);
            Height = Box.bottom - Box.top;
            Info.bmiHeader.biWidth = Width;
            Info.bmiHeader.biHeight = -Height;
            Bitmap = CreateDIBSection(Memory, &Info, DIB_RGB_COLORS, &Bits, NULL, 0);
            if (Bitmap && Bits)
            {
                HGDIOBJ Old = SelectObject(Memory, Bitmap);
                const BYTE *Pixels = Bits;
                BYTE PillAlpha, EditAlpha;

                BitBlt(Memory, 0, 0, Width, Height, Source, Box.left - MulDiv(8, Dpi, 96), Box.top, SRCCOPY);
                GdiFlush();
                PillAlpha = Pixels[((Height / 2) * Width + MulDiv(4, Dpi, 96)) * 4 + 3];
                EditAlpha = Pixels[((Height / 2) * Width + Width - MulDiv(4, Dpi, 96)) * 4 + 3];
                ok(PillAlpha == EditAlpha, "On the glass the search pill has alpha %u and its text area %u\n", PillAlpha,
                   EditAlpha);
                SelectObject(Memory, Old);
            }
            if (Bitmap)
                DeleteObject(Bitmap);
            DeleteDC(Memory);
            ReleaseDC(Window, Source);
        }
    }

    {
        HDC Dc = GetDC(Window);
        COLORREF Pane = GetPixel(Dc, MulDiv(248 + 4, Dpi, 96), PaneTop + MulDiv(6, Dpi, 96));
        LONG X, Y, TitleTop = -1, TitleBottom = -1, Content = -1, Stray = 0;

        for (Y = max(MulDiv(40, Dpi, 96), PaneTop + MulDiv(6, Dpi, 96)); Y < MulDiv(160, Dpi, 96); Y++)
        {
            BOOL Ink = FALSE;

            for (X = MulDiv(248 + 44, Dpi, 96); X < MulDiv(248 + 44 + 60, Dpi, 96) && !Ink; X++)
                Ink = GetPixel(Dc, X, Y) != Pane;
            for (X = MulDiv(248 + 8, Dpi, 96); X < MulDiv(248 + 40, Dpi, 96); X++)
                Stray += Y < MulDiv(100, Dpi, 96) && GetPixel(Dc, X, Y) != Pane;
            if (Ink && TitleTop < 0)
                TitleTop = Y;
            if (Ink && TitleTop >= 0 && Content < 0 && Y > TitleBottom + MulDiv(4, Dpi, 96) && TitleBottom >= 0)
                Content = Y;
            if (Ink && Content < 0)
                TitleBottom = Y;
        }
        ReleaseDC(Window, Dc);
        ok(TitleTop >= MulDiv(50, Dpi, 96) && TitleBottom <= MulDiv(86, Dpi, 96),
           "The page title spans %ld to %ld instead of the 36 pixel box ending 10 above the 96 pixel header\n", TitleTop,
           TitleBottom);
        ok(Content == MulDiv(112, Dpi, 96) - 1,
           "The page content starts at %ld instead of the shadow row above the first card at 112\n", Content);
        ok(Stray == 0, "%ld pixels are drawn in the 44 pixel pane padding beside the title\n", Stray);
    }

Close:
    PostMessageW(Window, WM_CLOSE, 0, 0);
Done:
    WaitForSingleObject(Info.hProcess, INFINITE);
    CloseHandle(Info.hThread);
    CloseHandle(Info.hProcess);
}

typedef HRESULT(WINAPI *PFN_DWM_FLUSH)(VOID);
typedef HRESULT(WINAPI *PFN_DWM_GET_ATTRIBUTE)(HWND, DWORD, PVOID, DWORD);

static DWORD
ChooseCaptionTheme(PCWSTR Option)
{
    WCHAR Path[MAX_PATH], Command[MAX_PATH * 2];
    STARTUPINFOW Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Info;
    DWORD Code = MAXDWORD;

    GetWindowsDirectoryW(Path, _countof(Path));
    lstrcatW(Path, L"\\ImmersiveControlPanel\\systemsettings.exe");
    wsprintfW(Command, L"\"%s\" /selftest settings-choose personalization Theme \"%s\"", Path, Option);
    if (!CreateProcessW(Path, Command, NULL, NULL, FALSE, 0, NULL, NULL, &Startup, &Info))
        return GetLastError();
    WaitForSingleObject(Info.hProcess, INFINITE);
    GetExitCodeProcess(Info.hProcess, &Code);
    CloseHandle(Info.hThread);
    CloseHandle(Info.hProcess);
    return Code;
}

static VOID
CheckEarzuCard(PCWSTR Theme, COLORREF WantPane, COLORREF WantCard)
{
    WCHAR Path[MAX_PATH];
    STARTUPINFOW Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Info;
    HWND Window;

    ok(ChooseCaptionTheme(Theme) == 0, "The %ls theme could not be chosen\n", Theme);
    GetWindowsDirectoryW(Path, _countof(Path));
    lstrcatW(Path, L"\\ImmersiveControlPanel\\systemsettings.exe");
    if (!CreateProcessW(Path, NULL, NULL, NULL, FALSE, 0, NULL, NULL, &Startup, &Info))
    {
        skip("systemsettings.exe did not start: %lu\n", GetLastError());
        return;
    }
    WaitForInputIdle(Info.hProcess, INFINITE);
    Window = FindWindowW(L"LiberNTSettingsWindow", NULL);
    ok(Window != NULL, "The Settings window is missing under %ls\n", Theme);
    if (Window && GetDpiForWindow(Window) == 96)
    {
        RECT Client;
        LONG Space, Left, Right;
        HDC Dc = GetDC(Window);
        COLORREF Pane, Card;

        GetClientRect(Window, &Client);
        Space = max(0, Client.right - 248 - 2 * 44 - ContentGutter(Window));
        Left = 248 + 44 + (Space - min(Space, 800)) / 2;
        Right = Left + min(Space, 800);
        Pane = GetPixel(Dc, Left - 20, 104);
        Card = GetPixel(Dc, (Left + Right) / 2, 116);
        ReleaseDC(Window, Dc);
        ok(Pane == WantPane, "The %ls pane reads 0x%06lx instead of Chrome's surface-pane 0x%06lx\n", Theme, Pane,
           WantPane);
        {
            typedef HRESULT(WINAPI * PFN_FLUSH)(VOID);
            PFN_FLUSH pFlush = (PFN_FLUSH)GetProcAddress(LoadLibraryW(L"dwmapi.dll"), "DwmFlush");
            HDC Screen;
            POINT Origin = { (Left + Right) / 2, 20 };
            COLORREF Strip;

            if (pFlush)
            {
                pFlush();
                pFlush();
            }
            ClientToScreen(Window, &Origin);
            Screen = GetDC(NULL);
            Strip = GetPixel(Screen, Origin.x, Origin.y);
            ReleaseDC(NULL, Screen);
            ok(Strip == WantPane,
               "The %ls title strip over the pane is 0x%06lx on screen instead of the opaque .set-head-bg pane 0x%06lx\n",
               Theme, Strip, WantPane);
        }
        ok(Card == WantCard, "The %ls card reads 0x%06lx instead of Chrome's surface-card over the pane 0x%06lx\n",
           Theme, Card, WantCard);
    }
    if (Window)
        PostMessageW(Window, WM_CLOSE, 0, 0);
    WaitForSingleObject(Info.hProcess, INFINITE);
    CloseHandle(Info.hThread);
    CloseHandle(Info.hProcess);
}

START_TEST(SettingsCaption)
{
    HMODULE DwmApi = LoadLibraryW(L"dwmapi.dll");
    PFN_DWM_FLUSH pFlush = DwmApi ? (PFN_DWM_FLUSH)GetProcAddress(DwmApi, "DwmFlush") : NULL;
    PFN_DWM_GET_ATTRIBUTE pGet = DwmApi ? (PFN_DWM_GET_ATTRIBUTE)GetProcAddress(DwmApi, "DwmGetWindowAttribute") : NULL;
    WCHAR Path[MAX_PATH];
    STARTUPINFOW Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Info;
    WINDOWINFO Frame = { sizeof(Frame) };
    RECT Bounds;
    HWND Window;
    UINT Dpi;

    ok(pFlush && pGet, "dwmapi.dll misses DwmFlush or DwmGetWindowAttribute\n");
    if (!pFlush || !pGet)
        return;
    ok(ChooseCaptionTheme(L"Earzu") == 0, "The Earzu theme could not be chosen\n");
    GetWindowsDirectoryW(Path, _countof(Path));
    lstrcatW(Path, L"\\ImmersiveControlPanel\\systemsettings.exe");
    if (!CreateProcessW(Path, NULL, NULL, NULL, FALSE, 0, NULL, NULL, &Startup, &Info))
    {
        skip("systemsettings.exe did not start: %lu\n", GetLastError());
        ChooseCaptionTheme(L"LiberNT");
        return;
    }
    WaitForInputIdle(Info.hProcess, INFINITE);
    Window = FindWindowW(L"LiberNTSettingsWindow", NULL);
    ok(Window != NULL, "The Settings window is missing\n");
    if (Window)
    {
        Dpi = GetDpiForWindow(Window);
        SetWindowPos(Window, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
        GetWindowInfo(Window, &Frame);
        ok(pGet(Window, DWMWA_CAPTION_BUTTON_BOUNDS, &Bounds, sizeof(Bounds)) == S_OK,
           "The caption button bounds could not be read\n");
        ok(Bounds.top == MulDiv(8, Dpi, 96) && Bounds.bottom == MulDiv(40, Dpi, 96),
           "The Earzu caption buttons span y %ld to %ld instead of the chrome bar's 8 to 40\n", Bounds.top, Bounds.bottom);
        ok(Bounds.right == Frame.rcWindow.right - Frame.rcWindow.left - (LONG)Frame.cxWindowBorders - MulDiv(8, Dpi, 96),
           "The Earzu caption buttons end at %ld instead of 8 inside the visible right edge\n", Bounds.right);
        ok(Bounds.right - Bounds.left == 3 * MulDiv(40, Dpi, 96) + 2 * MulDiv(2, Dpi, 96),
           "The Earzu caption buttons are %ld wide instead of three 40 pixel buttons 2 apart\n", Bounds.right - Bounds.left);
        {
            LONG X, Y, First = -1, Last = -1;
            HDC Screen;
            COLORREF Back;

            RedrawWindow(Window, NULL, NULL, RDW_INVALIDATE | RDW_FRAME | RDW_UPDATENOW);
            pFlush();
            pFlush();
            Screen = GetDC(NULL);
            Back = GetPixel(Screen, Frame.rcWindow.left + Bounds.right - MulDiv(3, Dpi, 96),
                            Frame.rcWindow.top + Bounds.top + MulDiv(3, Dpi, 96));
            for (Y = Frame.rcWindow.top + Bounds.top; Y < Frame.rcWindow.top + MulDiv(48, Dpi, 96); Y++)
            {
                for (X = Frame.rcWindow.left + Bounds.right - MulDiv(30, Dpi, 96);
                     X < Frame.rcWindow.left + Bounds.right - MulDiv(10, Dpi, 96); X++)
                {
                    COLORREF Color = GetPixel(Screen, X, Y);

                    if (abs(GetRValue(Color) - GetRValue(Back)) + abs(GetGValue(Color) - GetGValue(Back)) +
                            abs(GetBValue(Color) - GetBValue(Back)) > 120)
                    {
                        if (First < 0)
                            First = Y - Frame.rcWindow.top;
                        Last = Y - Frame.rcWindow.top;
                    }
                }
            }
            ReleaseDC(NULL, Screen);
            ok(First >= 0 && abs((First + Last) - 2 * MulDiv(24, Dpi, 96)) <= 2,
               "The Earzu close glyph is drawn from y %ld to %ld instead of centred at 24\n", First, Last);
            ok(Last - First + 1 == MulDiv(12, Dpi, 96),
               "The Earzu close glyph is %ld pixels tall instead of the unscaled 12 of Dismiss16Regular\n", Last - First + 1);
        }
        if (Dpi == 96)
        {
            static const struct
            {
                LONG Dx;
                LONG Y;
                BOOL Below;
                COLORREF Chrome;
            } Shadow[] = { { 0, 111, FALSE, RGB(243, 247, 253) }, { 0, 0, TRUE, RGB(230, 234, 240) },
                           { 0, 1, TRUE, RGB(240, 244, 250) }, { -1, 160, FALSE, RGB(239, 243, 249) } };
            RECT Client;
            LONG Space, Left, Right, X, Y, Bottom, Drawn = 0;
            HDC Dc = GetDC(Window);
            COLORREF Pane, Card;

            GetClientRect(Window, &Client);
            Space = max(0, Client.right - 248 - 2 * 44 - ContentGutter(Window));
            Left = 248 + 44 + (Space - min(Space, 800)) / 2;
            Right = Left + min(Space, 800);
            Pane = GetPixel(Dc, Left - 20, 104);
            ok(Pane == RGB(244, 248, 254), "The Earzu pane reads 0x%06lx instead of Chrome's surface-pane\n", Pane);
            Card = GetPixel(Dc, Left + 12, 120);
            for (Bottom = 120; Bottom < 600 && GetPixel(Dc, Left + 12, Bottom) == Card; Bottom++)
                ;
            Bottom++;
            for (UINT i = 0; i < _countof(Shadow); i++)
            {
                COLORREF Color = GetPixel(Dc, Shadow[i].Dx ? Left + Shadow[i].Dx : (Left + Right) / 2,
                                          Shadow[i].Below ? Bottom + Shadow[i].Y : Shadow[i].Y);

                ok(abs(GetRValue(Color) - GetRValue(Shadow[i].Chrome)) <= 1 &&
                       abs(GetGValue(Color) - GetGValue(Shadow[i].Chrome)) <= 1 &&
                       abs(GetBValue(Color) - GetBValue(Shadow[i].Chrome)) <= 1,
                   "The header card shadow at %ld,%ld reads 0x%06lx instead of Chrome's 0x%06lx\n", Shadow[i].Dx,
                   Shadow[i].Below ? Bottom + Shadow[i].Y : Shadow[i].Y, Color, Shadow[i].Chrome);
            }
            for (Y = 98; Y < 111; Y++)
            {
                for (X = Left - 8; X < Right + 8; X++)
                    Drawn += GetPixel(Dc, X, Y) != Pane;
            }
            ReleaseDC(Window, Dc);
            ok(Drawn == 0, "%ld pixels are drawn between the header and the shadow row above the first card\n", Drawn);
        }
        PostMessageW(Window, WM_CLOSE, 0, 0);
    }
    WaitForSingleObject(Info.hProcess, INFINITE);
    CloseHandle(Info.hThread);
    CloseHandle(Info.hProcess);
    CheckEarzuCard(L"Earzu", RGB(244, 248, 254), RGB(252, 254, 255));
    CheckEarzuCard(L"Earzu Dark", RGB(18, 24, 31), RGB(28, 36, 46));
    ok(ChooseCaptionTheme(L"LiberNT") == 0, "The LiberNT theme could not be chosen back\n");
}

static DWORD
ChooseSetting(PCWSTR Title, PCWSTR Option)
{
    WCHAR Path[MAX_PATH], Command[MAX_PATH * 2];
    STARTUPINFOW Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Info;
    DWORD Code = MAXDWORD;

    GetWindowsDirectoryW(Path, _countof(Path));
    lstrcatW(Path, L"\\ImmersiveControlPanel\\systemsettings.exe");
    wsprintfW(Command, L"\"%s\" /selftest settings-choose personalization \"%s\" \"%s\"", Path, Title, Option);
    if (!CreateProcessW(Path, Command, NULL, NULL, FALSE, 0, NULL, NULL, &Startup, &Info))
        return GetLastError();
    WaitForSingleObject(Info.hProcess, INFINITE);
    GetExitCodeProcess(Info.hProcess, &Code);
    CloseHandle(Info.hThread);
    CloseHandle(Info.hProcess);
    return Code;
}

static LONG
VisibleSelects(HWND Window)
{
    HWND Child = NULL;
    LONG Count = 0;

    while ((Child = FindWindowExW(Window, Child, L"ComboBox", NULL)) != NULL)
        Count += IsWindowVisible(Child) != FALSE;
    return Count;
}

START_TEST(ThemeRepaint)
{
    typedef HRESULT(WINAPI * PFN_APPLY)(PCWSTR);
    HMODULE Engine = LoadLibraryW(L"lnttheme.dll");
    PFN_APPLY pApply = Engine ? (PFN_APPLY)GetProcAddress(Engine, "LntThemeApplyGlobalTheme") : NULL;
    WCHAR Path[MAX_PATH], Command[MAX_PATH * 2];
    STARTUPINFOW Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Info;
    HWND Window;

    ok(pApply != NULL, "lnttheme.dll misses LntThemeApplyGlobalTheme\n");
    if (!pApply)
        return;
    ok(ChooseSetting(L"Theme", L"LiberNT") == 0 && ChooseSetting(L"Theme mode", L"Dark") == 0,
       "The dark LiberNT theme could not be chosen\n");
    GetWindowsDirectoryW(Path, _countof(Path));
    lstrcatW(Path, L"\\ImmersiveControlPanel\\systemsettings.exe");
    wsprintfW(Command, L"\"%s\" ms-settings:personalization", Path);
    SetCursorPos(0, 0);
    if (!CreateProcessW(Path, Command, NULL, NULL, FALSE, 0, NULL, NULL, &Startup, &Info))
    {
        skip("systemsettings.exe did not start: %lu\n", GetLastError());
        ChooseSetting(L"Theme mode", L"Light");
        return;
    }
    WaitForInputIdle(Info.hProcess, INFINITE);
    Window = FindWindowW(L"LiberNTSettingsWindow", NULL);
    ok(Window != NULL, "The Settings window is missing\n");
    if (Window && GetDpiForWindow(Window) == 96)
    {
        RECT Client;
        LONG Left, Selects;
        HDC Dc;
        COLORREF Before, Card, Pane;

        GetWindowRect(Window, &Client);
        SetWindowPos(Window, NULL, 0, 0, Client.right - Client.left, GetSystemMetrics(SM_CYSCREEN),
                     SWP_NOZORDER | SWP_NOACTIVATE);
        RedrawWindow(Window, NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_UPDATENOW | RDW_ALLCHILDREN);
        GetClientRect(Window, &Client);
        Dc = GetDC(Window);
        Left = 248 + 44 + (max(0, Client.right - 248 - 2 * 44 - ContentGutter(Window)) -
                           min(max(0, Client.right - 248 - 2 * 44 - ContentGutter(Window)), 800)) / 2;
        Before = GetPixel(Dc, Left + 8, 144);
        ReleaseDC(Window, Dc);
        Selects = VisibleSelects(Window);
        ok(pApply(L"org.libernt.earzu") == S_OK, "The Earzu global theme could not be applied\n");
        SuspendThread(Info.hThread);
        Dc = GetDC(Window);
        GetClientRect(Window, &Client);
        Left = 248 + 44 + (max(0, Client.right - 248 - 2 * 44 - ContentGutter(Window)) -
                           min(max(0, Client.right - 248 - 2 * 44 - ContentGutter(Window)), 800)) / 2;
        Card = GetPixel(Dc, Left + 8, 144);
        Pane = GetPixel(Dc, Left - 20, 104);
        ReleaseDC(Window, Dc);
        if (Client.bottom >= 800)
        {
            ok(VisibleSelects(Window) == Selects - 1,
               "When the theme change returns, Settings shows %ld drop-downs instead of %ld without the LiberNT Theme mode row\n",
               VisibleSelects(Window), Selects - 1);
            {
                HWND Row = NULL;
                COLORREF Button = CLR_INVALID;

                while ((Row = FindWindowExW(Window, Row, L"Button", NULL)) != NULL)
                {
                    RECT Box;

                    GetClientRect(Row, &Box);
                    if (IsWindowVisible(Row) && (GetWindowLongW(Row, GWL_STYLE) & BS_TYPEMASK) == BS_OWNERDRAW &&
                        Box.right > 300)
                    {
                        Dc = GetDC(Row);
                        Button = GetPixel(Dc, 12, 4);
                        ReleaseDC(Row, Dc);
                        if (Button != CLR_INVALID)
                            break;
                    }
                }
                ok(Button == RGB(252, 254, 255),
                   "When the theme change returns, a Settings row button still shows 0x%06lx instead of Earzu's card\n",
                   Button);
            }
        }
        else
            skip("The window is too short to show every row of the page\n");
        ResumeThread(Info.hThread);
        ok(Before != RGB(252, 254, 255), "The dark LiberNT card already reads like Earzu\n");
        ok(Card == RGB(252, 254, 255) && Pane == RGB(244, 248, 254),
           "When the theme change returns, Settings still shows card 0x%06lx and pane 0x%06lx instead of Earzu's "
           "0x%06lx and 0x%06lx\n",
           Card, Pane, RGB(252, 254, 255), RGB(244, 248, 254));
    }
    if (Window)
        PostMessageW(Window, WM_CLOSE, 0, 0);
    WaitForSingleObject(Info.hProcess, INFINITE);
    CloseHandle(Info.hThread);
    CloseHandle(Info.hProcess);
    ok(ChooseSetting(L"Theme", L"LiberNT") == 0 && ChooseSetting(L"Theme mode", L"Light") == 0,
       "The light LiberNT theme could not be chosen back\n");
}
