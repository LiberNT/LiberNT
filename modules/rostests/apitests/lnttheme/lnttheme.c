/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Colour schemes and frames of the theme engine against what KDE renders for the same theme
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <stdlib.h>
#include <string.h>
#include <wingdi.h>
#include <winuser.h>
#include <winreg.h>
#include <uxtheme.h>
#include <vssym32.h>
#include <libernt/lnttheme.h>

#include "fixture.h"
#include "reference.h"

typedef HRESULT(WINAPI *PFN_LOAD)(PCWSTR, HLNTCOLORS *);
typedef VOID(WINAPI *PFN_CLOSE)(HLNTCOLORS);
typedef HRESULT(WINAPI *PFN_COLOR)(HLNTCOLORS, LNT_COLOR_SET, LNT_COLOR_STATE, LNT_COLOR_ROLE, COLORREF *);
typedef HRESULT(WINAPI *PFN_SHADE)(HLNTCOLORS, LNT_COLOR_SET, LNT_SHADE_ROLE, COLORREF *);
typedef HRESULT(WINAPI *PFN_SYSCOLORS)(HLNTCOLORS, COLORREF *, UINT);
typedef HRESULT(WINAPI *PFN_NAME)(HLNTCOLORS, PWSTR, UINT);
typedef HRESULT(WINAPI *PFN_OPENSTYLE)(PCWSTR, HLNTCOLORS, DWORD, HLNTSTYLE *);
typedef VOID(WINAPI *PFN_CLOSESTYLE)(HLNTSTYLE);
typedef HRESULT(WINAPI *PFN_HASFRAME)(HLNTSTYLE, PCWSTR, PCWSTR);
typedef HRESULT(WINAPI *PFN_MARGINS)(HLNTSTYLE, PCWSTR, PCWSTR, DWORD, UINT, PLNT_FRAME_MARGINS);
typedef HRESULT(WINAPI *PFN_RENDER)(HLNTSTYLE, PCWSTR, PCWSTR, DWORD, INT, INT, UINT, LNT_COLOR_SET, LNT_SVG_STATUS,
                                    HBITMAP *);

static PFN_LOAD pLoad;
static PFN_CLOSE pClose;
static PFN_COLOR pColor;
static PFN_SHADE pShade;
static PFN_SYSCOLORS pSysColors;
static PFN_NAME pName;
static PFN_OPENSTYLE pOpenStyle;
static PFN_CLOSESTYLE pCloseStyle;
static PFN_HASFRAME pHasFrame;
static PFN_MARGINS pMargins;
static PFN_RENDER pRender;
static WCHAR FixtureRoot[MAX_PATH];

static BOOL
LoadEngine(VOID)
{
    HMODULE Engine = LoadLibraryW(L"lnttheme.dll");

    ok(Engine != NULL, "lnttheme.dll could not be loaded, error %lu\n", GetLastError());
    if (!Engine)
        return FALSE;
    pLoad = (PFN_LOAD)GetProcAddress(Engine, "LntThemeLoadColorScheme");
    pClose = (PFN_CLOSE)GetProcAddress(Engine, "LntThemeCloseColorScheme");
    pColor = (PFN_COLOR)GetProcAddress(Engine, "LntThemeGetSchemeColor");
    pShade = (PFN_SHADE)GetProcAddress(Engine, "LntThemeGetShadeColor");
    pSysColors = (PFN_SYSCOLORS)GetProcAddress(Engine, "LntThemeGetSysColors");
    pName = (PFN_NAME)GetProcAddress(Engine, "LntThemeGetSchemeName");
    pOpenStyle = (PFN_OPENSTYLE)GetProcAddress(Engine, "LntThemeOpenStyle");
    pCloseStyle = (PFN_CLOSESTYLE)GetProcAddress(Engine, "LntThemeCloseStyle");
    pHasFrame = (PFN_HASFRAME)GetProcAddress(Engine, "LntThemeHasFrame");
    pMargins = (PFN_MARGINS)GetProcAddress(Engine, "LntThemeGetFrameMargins");
    pRender = (PFN_RENDER)GetProcAddress(Engine, "LntThemeRenderFrame");
    ok(pLoad && pClose && pColor && pShade && pSysColors && pName && pOpenStyle && pCloseStyle && pHasFrame &&
           pMargins && pRender,
       "lnttheme.dll misses exports\n");
    return pLoad && pClose && pColor && pShade && pSysColors && pName && pOpenStyle && pCloseStyle && pHasFrame &&
           pMargins && pRender;
}

static BOOL
WriteFixtureFile(PCWSTR Name, const void *Data, DWORD Size)
{
    WCHAR Path[MAX_PATH];
    HANDLE File;
    DWORD Written = 0;
    BOOL Ok;

    wsprintfW(Path, L"%s\\%s", FixtureRoot, Name);
    File = CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (File == INVALID_HANDLE_VALUE)
        return FALSE;
    Ok = WriteFile(File, Data, Size, &Written, NULL) && Written == Size;
    CloseHandle(File);
    return Ok;
}

static BOOL
CreateFixture(VOID)
{
    WCHAR Widgets[MAX_PATH];

    GetTempPathW(_countof(FixtureRoot), FixtureRoot);
    lstrcatW(FixtureRoot, L"lnttheme-fixture");
    CreateDirectoryW(FixtureRoot, NULL);
    wsprintfW(Widgets, L"%s\\widgets", FixtureRoot);
    CreateDirectoryW(Widgets, NULL);
    return WriteFixtureFile(L"Test.colors", FixtureColors, sizeof(FixtureColors) - 1) &&
           WriteFixtureFile(L"colors", FixtureColors, sizeof(FixtureColors) - 1) &&
           WriteFixtureFile(L"metadata.json", FixtureMetadata, sizeof(FixtureMetadata) - 1) &&
           WriteFixtureFile(L"widgets\\frame.svg", FixtureFrame, sizeof(FixtureFrame) - 1) &&
           WriteFixtureFile(L"widgets\\stretch.svg", FixtureStretch, sizeof(FixtureStretch) - 1) &&
           WriteFixtureFile(L"widgets\\rules.svg", FixtureRules, sizeof(FixtureRules) - 1) &&
           WriteFixtureFile(L"widgets\\packed.svgz", FixturePacked, sizeof(FixturePacked));
}

static VOID
TestColorScheme(VOID)
{
    WCHAR Path[MAX_PATH], Name[64];
    HLNTCOLORS Colors = NULL, Defaults = NULL;
    COLORREF Color, SysColors[COLOR_MENUBAR + 1];
    UINT Mismatches = 0;
    HRESULT Result;

    wsprintfW(Path, L"%s\\Test.colors", FixtureRoot);
    Result = pLoad(Path, &Colors);
    ok(Result == S_OK && Colors, "Loading the colour scheme returned 0x%lx\n", Result);
    if (!Colors)
        return;
    for (INT State = 0; State < 3; State++)
    {
        for (INT Set = 0; Set < 7; Set++)
        {
            for (INT Role = 0; Role < 18; Role++)
            {
                Color = 0xFFFFFFFF;
                pColor(Colors, (LNT_COLOR_SET)Set, (LNT_COLOR_STATE)State, (LNT_COLOR_ROLE)Role, &Color);
                if (Color != ReferenceColors[State][Set][Role] && Mismatches++ < 12)
                    ok(0, "State %d set %d role %d is 0x%06lx instead of 0x%06lx\n", State, Set, Role, Color,
                       ReferenceColors[State][Set][Role]);
            }
        }
    }
    ok(Mismatches == 0, "%u of 378 scheme colours differ from KDE\n", Mismatches);
    Mismatches = 0;
    for (INT Set = 0; Set < 7; Set++)
    {
        for (INT Role = 0; Role < 5; Role++)
        {
            Color = 0xFFFFFFFF;
            pShade(Colors, (LNT_COLOR_SET)Set, (LNT_SHADE_ROLE)Role, &Color);
            if (Color != ReferenceShades[Set][Role] && Mismatches++ < 8)
                ok(0, "Shade %d of set %d is 0x%06lx instead of 0x%06lx\n", Role, Set, Color,
                   ReferenceShades[Set][Role]);
        }
    }
    ok(Mismatches == 0, "%u of 35 shades differ from KDE\n", Mismatches);

    Result = pName(Colors, Name, _countof(Name));
    ok(Result == S_OK && !lstrcmpW(Name, L"Test Scheme"), "The scheme name is %ls (0x%lx)\n", Name, Result);

    Result = pSysColors(Colors, SysColors, _countof(SysColors));
    ok(Result == S_OK, "LntThemeGetSysColors returned 0x%lx\n", Result);
    ok(SysColors[COLOR_WINDOW] == ReferenceColors[0][LntColorSetView][LntBackgroundNormal],
       "COLOR_WINDOW is 0x%06lx\n", SysColors[COLOR_WINDOW]);
    ok(SysColors[COLOR_WINDOWTEXT] == ReferenceColors[0][LntColorSetView][LntForegroundNormal],
       "COLOR_WINDOWTEXT is 0x%06lx\n", SysColors[COLOR_WINDOWTEXT]);
    ok(SysColors[COLOR_BTNFACE] == ReferenceColors[0][LntColorSetWindow][LntBackgroundNormal],
       "COLOR_BTNFACE is 0x%06lx\n", SysColors[COLOR_BTNFACE]);
    ok(SysColors[COLOR_HIGHLIGHT] == ReferenceColors[0][LntColorSetSelection][LntBackgroundNormal],
       "COLOR_HIGHLIGHT is 0x%06lx\n", SysColors[COLOR_HIGHLIGHT]);
    ok(SysColors[COLOR_GRAYTEXT] == ReferenceColors[2][LntColorSetWindow][LntForegroundNormal],
       "COLOR_GRAYTEXT is 0x%06lx\n", SysColors[COLOR_GRAYTEXT]);
    ok(SysColors[COLOR_ACTIVECAPTION] == RGB(5, 6, 7), "COLOR_ACTIVECAPTION is 0x%06lx\n",
       SysColors[COLOR_ACTIVECAPTION]);
    ok(SysColors[COLOR_INFOBK] == ReferenceColors[0][LntColorSetTooltip][LntBackgroundNormal],
       "COLOR_INFOBK is 0x%06lx\n", SysColors[COLOR_INFOBK]);
    pClose(Colors);

    Result = pLoad(NULL, &Defaults);
    ok(Result == S_OK && Defaults, "Loading the default scheme returned 0x%lx\n", Result);
    if (Defaults)
    {
        pColor(Defaults, LntColorSetWindow, LntColorStateActive, LntBackgroundNormal, &Color);
        ok(Color == RGB(239, 240, 241), "The default window background is 0x%06lx\n", Color);
        pClose(Defaults);
    }
    wsprintfW(Path, L"%s\\Missing.colors", FixtureRoot);
    Colors = (HLNTCOLORS)1;
    Result = pLoad(Path, &Colors);
    ok(FAILED(Result) && !Colors, "Loading a missing scheme returned 0x%lx\n", Result);
}

static UINT
ChannelDistance(ULONG First, ULONG Second)
{
    UINT Distance = 0;

    for (INT Shift = 0; Shift < 32; Shift += 8)
    {
        INT Delta = (INT)((First >> Shift) & 0xFF) - (INT)((Second >> Shift) & 0xFF);

        if ((UINT)abs(Delta) > Distance)
            Distance = abs(Delta);
    }
    return Distance;
}

static ULONG
ReferencePixel(const ULONG *Runs, SIZE_T Count, SIZE_T Index)
{
    for (SIZE_T i = 0; i + 1 < Count; i += 2)
    {
        if (Index < Runs[i])
            return Runs[i + 1];
        Index -= Runs[i];
    }
    return 0xDEADBEEF;
}

static VOID
TestFrames(VOID)
{
    HLNTSTYLE Style = NULL;
    LNT_FRAME_MARGINS Margins;
    HBITMAP Bitmap;
    DIBSECTION Section;
    HRESULT Result;

    Result = pOpenStyle(FixtureRoot, NULL, 0, &Style);
    ok(Result == S_OK && Style, "Opening the style returned 0x%lx\n", Result);
    if (!Style)
        return;

    ok(pHasFrame(Style, L"widgets/frame", NULL) == S_OK, "The plain frame is missing\n");
    ok(pHasFrame(Style, L"widgets/frame", L"pressed") == S_OK, "The pressed frame is missing\n");
    ok(pHasFrame(Style, L"widgets/frame", L"south") == S_FALSE, "A south frame was found\n");
    ok(pHasFrame(Style, L"widgets/missing", NULL) == HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND),
       "A missing image was found\n");

    pMargins(Style, L"widgets/frame", NULL, LNT_FRAME_BORDER_ALL, 96, &Margins);
    ok(Margins.Left == 4 && Margins.Top == 6 && Margins.Right == 4 && Margins.Bottom == 4,
       "The margins are %d,%d,%d,%d instead of 4,6,4,4\n", Margins.Left, Margins.Top, Margins.Right, Margins.Bottom);
    pMargins(Style, L"widgets/frame", NULL, LNT_FRAME_BORDER_ALL & ~LNT_FRAME_BORDER_TOP, 96, &Margins);
    ok(Margins.Left == 4 && Margins.Top == 0 && Margins.Right == 4 && Margins.Bottom == 4,
       "Without the top border the margins are %d,%d,%d,%d instead of 4,0,4,4\n", Margins.Left, Margins.Top,
       Margins.Right, Margins.Bottom);
    pMargins(Style, L"widgets/frame", NULL, LNT_FRAME_BORDER_ALL, 192, &Margins);
    ok(Margins.Left == 8 && Margins.Top == 12 && Margins.Right == 8 && Margins.Bottom == 8,
       "At 192 DPI the margins are %d,%d,%d,%d instead of 8,12,8,8\n", Margins.Left, Margins.Top, Margins.Right,
       Margins.Bottom);
    pMargins(Style, L"widgets/stretch", NULL, LNT_FRAME_BORDER_ALL, 96, &Margins);
    ok(Margins.Left == 0 && Margins.Top == 0 && Margins.Right == 0 && Margins.Bottom == 0,
       "Without border padding the margins are %d,%d,%d,%d\n", Margins.Left, Margins.Top, Margins.Right,
       Margins.Bottom);

    for (UINT Case = 0; Case < _countof(ReferenceFrames); Case++)
    {
        UINT Mismatches = 0;

        Bitmap = NULL;
        Result = pRender(Style, ReferenceFrames[Case].Image, ReferenceFrames[Case].Prefix, ReferenceFrames[Case].Borders,
                         ReferenceFrames[Case].Width, ReferenceFrames[Case].Height, ReferenceFrames[Case].Dpi,
                         (LNT_COLOR_SET)ReferenceFrames[Case].Set, (LNT_SVG_STATUS)ReferenceFrames[Case].Status,
                         &Bitmap);
        ok(Result == S_OK && Bitmap, "Frame %u: rendering returned 0x%lx\n", Case, Result);
        if (!Bitmap)
            continue;
        if (GetObjectW(Bitmap, sizeof(Section), &Section) == sizeof(Section) && Section.dsBm.bmBits)
        {
            const ULONG *Bits = Section.dsBm.bmBits;
            SIZE_T Count = (SIZE_T)ReferenceFrames[Case].Width * ReferenceFrames[Case].Height;

            for (SIZE_T i = 0; i < Count; i++)
            {
                ULONG Expected = ReferencePixel(ReferenceFrames[Case].Runs, ReferenceFrames[Case].Count, i);

                if (ChannelDistance(Bits[i], Expected) > ReferenceFrames[Case].Tolerance && Mismatches++ < 4)
                    ok(0, "Frame %u: pixel %Iu,%Iu is 0x%08lx instead of 0x%08lx\n", Case,
                       i % ReferenceFrames[Case].Width, i / ReferenceFrames[Case].Width, Bits[i], Expected);
            }
        }
        else
            ok(0, "Frame %u: the bitmap is not a DIB section\n", Case);
        ok(Mismatches == 0, "Frame %u: %u pixels differ from KDE\n", Case, Mismatches);
        DeleteObject(Bitmap);
    }

    Bitmap = NULL;
    Result = pRender(Style, L"widgets/packed", NULL, LNT_FRAME_BORDER_ALL, 9, 9, 96, LntColorSetWindow,
                     LntSvgStatusNormal, &Bitmap);
    ok(Result == S_OK && Bitmap, "Rendering a compressed image returned 0x%lx\n", Result);
    if (Bitmap && GetObjectW(Bitmap, sizeof(Section), &Section) == sizeof(Section) && Section.dsBm.bmBits)
    {
        const ULONG *Bits = Section.dsBm.bmBits;

        ok(Bits[0] == 0xFF204060 && Bits[80] == 0xFF204060, "The compressed image shows 0x%08lx 0x%08lx\n", Bits[0],
           Bits[80]);
    }
    if (Bitmap)
        DeleteObject(Bitmap);
    pCloseStyle(Style);
}

static const char TaskbarPanel[] =
    "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"40\" height=\"40\">\n"
    "<rect id=\"south-center\" x=\"0\" y=\"2\" width=\"10\" height=\"8\" fill=\"#c03050\"/>\n"
    "<rect id=\"south-top\" x=\"0\" y=\"0\" width=\"10\" height=\"2\" fill=\"#30c050\"/>\n"
    "</svg>\n";

static BOOL
WriteFile2(PCWSTR Path, const void *Data, DWORD Size)
{
    HANDLE File = CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    DWORD Written = 0;
    BOOL Ok;

    if (File == INVALID_HANDLE_VALUE)
        return FALSE;
    Ok = WriteFile(File, Data, Size, &Written, NULL) && Written == Size;
    CloseHandle(File);
    return Ok;
}

static const char TaskFrames[] =
    "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"40\" height=\"40\">\n"
    "<rect id=\"focus-center\" x=\"0\" y=\"0\" width=\"10\" height=\"10\" fill=\"#2050c0\"/>\n"
    "<rect id=\"normal-center\" x=\"20\" y=\"0\" width=\"10\" height=\"10\" fill=\"#c0a020\"/>\n"
    "</svg>\n";

static BOOL CALLBACK
FindTaskToolbar(HWND Window, LPARAM Param)
{
    WCHAR Class[64];

    if (GetClassNameW(Window, Class, _countof(Class)) && !lstrcmpW(Class, L"ToolbarWindow32") &&
        GetParent(Window) && GetClassNameW(GetParent(Window), Class, _countof(Class)) &&
        !lstrcmpW(Class, L"MSTaskSwWClass"))
    {
        *(HWND *)Param = Window;
        return FALSE;
    }
    return TRUE;
}

static UINT
CountWindowColor(HWND Window, ULONG Color)
{
    RECT Rect;
    HDC Screen = GetDC(NULL);
    UINT Count = 0;
    BITMAPINFO Info;
    ULONG *Bits = NULL;
    HBITMAP Bitmap;
    HDC Memory;
    HGDIOBJ Old;

    GetClientRect(Window, &Rect);
    ZeroMemory(&Info, sizeof(Info));
    Info.bmiHeader.biSize = sizeof(Info.bmiHeader);
    Info.bmiHeader.biWidth = Rect.right;
    Info.bmiHeader.biHeight = -Rect.bottom;
    Info.bmiHeader.biPlanes = 1;
    Info.bmiHeader.biBitCount = 32;
    Bitmap = CreateDIBSection(Screen, &Info, DIB_RGB_COLORS, (PVOID *)&Bits, NULL, 0);
    Memory = CreateCompatibleDC(Screen);
    Old = SelectObject(Memory, Bitmap);
    if (Bitmap && PrintWindow(Window, Memory, PW_CLIENTONLY))
    {
        for (LONG i = 0; Bits && i < Rect.right * Rect.bottom; i++)
        {
            if ((Bits[i] & 0xFFFFFF) == Color)
                Count++;
        }
    }
    SelectObject(Memory, Old);
    DeleteDC(Memory);
    DeleteObject(Bitmap);
    ReleaseDC(NULL, Screen);
    return Count;
}

static VOID
TestTaskFrames(HWND Tray)
{
    WCHAR Path[MAX_PATH];
    HWND Toolbar = NULL;
    UINT Focus;

    ExpandEnvironmentStringsW(L"%LOCALAPPDATA%\\KDE\\plasma\\desktoptheme\\lnttest\\widgets\\tasks.svg", Path,
                              _countof(Path));
    ok(WriteFile2(Path, TaskFrames, sizeof(TaskFrames) - 1), "The task frames could not be written\n");
    EnumChildWindows(Tray, FindTaskToolbar, (LPARAM)&Toolbar);
    ok(Toolbar != NULL, "The taskbar has no task buttons\n");
    if (!Toolbar)
        return;
    SendMessageW(Tray, WM_THEMECHANGED, 0, 0);
    SendMessageW(GetParent(Toolbar), WM_THEMECHANGED, 0, 0);
    RedrawWindow(Tray, NULL, NULL, RDW_ERASE | RDW_INVALIDATE | RDW_FRAME | RDW_ALLCHILDREN | RDW_UPDATENOW);
    Focus = CountWindowColor(Toolbar, 0x2050C0) + CountWindowColor(Toolbar, 0xC0A020);
    ok(Focus > 0, "No task button shows a task frame of the Plasma style\n");
    trace("Task frame pixels %u\n", Focus);
}

static const char LightPanel[] =
    "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"40\" height=\"40\">\n"
    "<rect id=\"south-center\" x=\"0\" y=\"2\" width=\"10\" height=\"8\" fill=\"#f0f0f0\"/>\n"
    "<rect id=\"south-top\" x=\"0\" y=\"0\" width=\"10\" height=\"2\" fill=\"#d0d0d0\"/>\n"
    "</svg>\n";

static const char LightColors[] =
    "[Colors:Window]\n"
    "BackgroundNormal=240,240,240\n"
    "ForegroundNormal=20,20,20\n";

static BOOL CALLBACK
FindClock(HWND Window, LPARAM Param)
{
    WCHAR Class[64];

    if (GetClassNameW(Window, Class, _countof(Class)) && !lstrcmpW(Class, L"TrayClockWClass"))
    {
        *(HWND *)Param = Window;
        return FALSE;
    }
    return TRUE;
}

static VOID
TestLightPanelText(HWND Tray, HKEY Key)
{
    WCHAR Root[MAX_PATH], Path[MAX_PATH];
    HWND Clock = NULL;
    RECT Rect;
    HDC Screen;
    UINT Dark = 0, White = 0;

    ExpandEnvironmentStringsW(L"%LOCALAPPDATA%\\KDE\\plasma\\desktoptheme\\lnttest2", Root, _countof(Root));
    CreateDirectoryW(Root, NULL);
    wsprintfW(Path, L"%s\\widgets", Root);
    CreateDirectoryW(Path, NULL);
    wsprintfW(Path, L"%s\\metadata.json", Root);
    WriteFile2(Path, FixtureMetadata, sizeof(FixtureMetadata) - 1);
    wsprintfW(Path, L"%s\\colors", Root);
    WriteFile2(Path, LightColors, sizeof(LightColors) - 1);
    wsprintfW(Path, L"%s\\widgets\\panel-background.svg", Root);
    WriteFile2(Path, LightPanel, sizeof(LightPanel) - 1);
    RegSetValueExW(Key, LNT_THEME_VALUE_STYLE, 0, REG_SZ, (const BYTE *)L"lnttest2", sizeof(L"lnttest2"));
    SendMessageW(Tray, WM_THEMECHANGED, 0, 0);
    EnumChildWindows(Tray, FindClock, (LPARAM)&Clock);
    ok(Clock != NULL, "The taskbar has no clock\n");
    if (!Clock)
        return;
    SendMessageW(Clock, WM_THEMECHANGED, 0, 0);
    RedrawWindow(Tray, NULL, NULL, RDW_ERASE | RDW_INVALIDATE | RDW_FRAME | RDW_ALLCHILDREN | RDW_UPDATENOW);
    GetClientRect(Clock, &Rect);
    Screen = GetDC(NULL);
    {
        BITMAPINFO Info = { { sizeof(BITMAPINFOHEADER), Rect.right, -Rect.bottom, 1, 32, BI_RGB } };
        ULONG *Bits = NULL;
        HBITMAP Bitmap = CreateDIBSection(Screen, &Info, DIB_RGB_COLORS, (PVOID *)&Bits, NULL, 0);
        HDC Memory = CreateCompatibleDC(Screen);
        HGDIOBJ Old = SelectObject(Memory, Bitmap);

        ok(Bitmap && PrintWindow(Clock, Memory, 0), "The clock could not be printed\n");
        for (LONG i = 0; Bits && i < Rect.right * Rect.bottom; i++)
        {
            ULONG Pixel = Bits[i] & 0xFFFFFF;
            ULONG Luma = (((Pixel >> 16) & 0xFF) * 299 + ((Pixel >> 8) & 0xFF) * 587 + (Pixel & 0xFF) * 114) / 1000;

            if (Luma < 100)
                Dark++;
            if (Pixel == 0xFFFFFF)
                White++;
        }
        SelectObject(Memory, Old);
        DeleteDC(Memory);
        DeleteObject(Bitmap);
    }
    ReleaseDC(NULL, Screen);
    ok(Dark > 10, "On a light Plasma panel the clock shows %u dark pixels and %u white ones\n", Dark, White);
}

static VOID
TestTaskbar(VOID)
{
    WCHAR Root[MAX_PATH], Path[MAX_PATH], Previous[MAX_PATH] = L"";
    DWORD PreviousSize = sizeof(Previous);
    BOOL HadPrevious;
    HWND Tray = FindWindowW(L"Shell_TrayWnd", NULL);
    RECT Rect;
    HDC Screen;
    HKEY Key;
    UINT Border = 0, Center = 0;

    if (!Tray)
    {
        skip("No taskbar\n");
        return;
    }
    ExpandEnvironmentStringsW(L"%LOCALAPPDATA%\\KDE", Root, _countof(Root));
    CreateDirectoryW(Root, NULL);
    lstrcatW(Root, L"\\plasma");
    CreateDirectoryW(Root, NULL);
    lstrcatW(Root, L"\\desktoptheme");
    CreateDirectoryW(Root, NULL);
    lstrcatW(Root, L"\\lnttest");
    CreateDirectoryW(Root, NULL);
    wsprintfW(Path, L"%s\\widgets", Root);
    CreateDirectoryW(Path, NULL);
    wsprintfW(Path, L"%s\\metadata.json", Root);
    ok(WriteFile2(Path, FixtureMetadata, sizeof(FixtureMetadata) - 1), "The style metadata could not be written\n");
    wsprintfW(Path, L"%s\\widgets\\panel-background.svg", Root);
    ok(WriteFile2(Path, TaskbarPanel, sizeof(TaskbarPanel) - 1), "The panel image could not be written\n");

    ok(RegCreateKeyExW(HKEY_CURRENT_USER, LNT_THEME_KEY, 0, NULL, 0, KEY_ALL_ACCESS, NULL, &Key, NULL) ==
           ERROR_SUCCESS,
       "The theme key could not be created\n");
    HadPrevious = RegQueryValueExW(Key, LNT_THEME_VALUE_STYLE, NULL, NULL, (LPBYTE)Previous, &PreviousSize) ==
                  ERROR_SUCCESS;
    RegSetValueExW(Key, LNT_THEME_VALUE_STYLE, 0, REG_SZ, (const BYTE *)L"lnttest", sizeof(L"lnttest"));
    SendMessageW(Tray, WM_THEMECHANGED, 0, 0);
    RedrawWindow(Tray, NULL, NULL, RDW_ERASE | RDW_INVALIDATE | RDW_FRAME | RDW_ALLCHILDREN | RDW_UPDATENOW);

    GetClientRect(Tray, &Rect);
    Screen = GetDC(NULL);
    {
        BITMAPINFO Info = { { sizeof(BITMAPINFOHEADER), Rect.right, -Rect.bottom, 1, 32, BI_RGB } };
        ULONG *Bits = NULL;
        HBITMAP Bitmap = CreateDIBSection(Screen, &Info, DIB_RGB_COLORS, (PVOID *)&Bits, NULL, 0);
        HDC Memory = CreateCompatibleDC(Screen);
        HGDIOBJ Old = SelectObject(Memory, Bitmap);

        ok(Bitmap && PrintWindow(Tray, Memory, PW_CLIENTONLY), "The taskbar could not be printed\n");
        for (INT X = 4; Bits && X < Rect.right - 4; X += 8)
        {
            if ((Bits[X] & 0xFFFFFF) == 0x30C050)
                Border++;
            if ((Bits[(Rect.bottom / 2) * Rect.right + X] & 0xFFFFFF) == 0xC03050)
                Center++;
        }
        SelectObject(Memory, Old);
        DeleteDC(Memory);
        DeleteObject(Bitmap);
    }
    ReleaseDC(NULL, Screen);
    ok(Border > 0, "No pixel of the top taskbar row shows the panel border of the Plasma style\n");
    ok(Center > 0, "No pixel of the middle taskbar row shows the panel centre of the Plasma style\n");
    trace("Panel border pixels %u, centre pixels %u\n", Border, Center);
    TestTaskFrames(Tray);
    TestLightPanelText(Tray, Key);

    if (HadPrevious)
        RegSetValueExW(Key, LNT_THEME_VALUE_STYLE, 0, REG_SZ, (const BYTE *)Previous,
                       (lstrlenW(Previous) + 1) * sizeof(WCHAR));
    else
        RegDeleteValueW(Key, LNT_THEME_VALUE_STYLE);
    RegCloseKey(Key);
    SendMessageW(Tray, WM_THEMECHANGED, 0, 0);
    RedrawWindow(Tray, NULL, NULL, RDW_ERASE | RDW_INVALIDATE | RDW_FRAME | RDW_ALLCHILDREN | RDW_UPDATENOW);
}

static const char WidgetConfig[] =
    "[%General]\n"
    "author=LiberNT tests\n"
    "\n"
    "[PanelButtonCommand]\n"
    "frame=true\n"
    "frame.element=button\n"
    "frame.top=3\n"
    "frame.bottom=4\n"
    "frame.left=2\n"
    "frame.right=5\n"
    "interior=true\n"
    "interior.element=button\n"
    "text.normal.color=#123456\n"
    "text.press.color=white\n"
    "\n"
    "[PanelButtonTool]\n"
    "inherits=PanelButtonCommand\n"
    "frame.top=1\n";

static const char WidgetImage[] =
    "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"100\" height=\"100\">\n"
    "<rect id=\"button-normal\" x=\"10\" y=\"10\" width=\"10\" height=\"10\" fill=\"#808080\"/>\n"
    "<rect id=\"button-pressed\" x=\"30\" y=\"10\" width=\"10\" height=\"10\" fill=\"#404040\"/>\n"
    "<rect id=\"button-normal-top\" x=\"10\" y=\"0\" width=\"10\" height=\"3\" fill=\"#ff0000\"/>\n"
    "<rect id=\"button-normal-bottom\" x=\"10\" y=\"20\" width=\"10\" height=\"4\" fill=\"#00ff00\"/>\n"
    "<rect id=\"button-normal-left\" x=\"8\" y=\"10\" width=\"2\" height=\"10\" fill=\"#0000ff\"/>\n"
    "<rect id=\"button-normal-right\" x=\"20\" y=\"10\" width=\"5\" height=\"10\" fill=\"#ffff00\"/>\n"
    "<rect id=\"button-normal-topleft\" x=\"8\" y=\"0\" width=\"2\" height=\"3\" fill=\"#ff00ff\"/>\n"
    "<rect id=\"button-normal-topright\" x=\"20\" y=\"0\" width=\"5\" height=\"3\" fill=\"#00ffff\"/>\n"
    "<rect id=\"button-normal-bottomleft\" x=\"8\" y=\"20\" width=\"2\" height=\"4\" fill=\"#800000\"/>\n"
    "<rect id=\"button-normal-bottomright\" x=\"20\" y=\"20\" width=\"5\" height=\"4\" fill=\"#008000\"/>\n"
    "</svg>\n";

typedef HRESULT(WINAPI *PFN_OPENWIDGETS)(PCWSTR, HLNTWIDGETS *);
typedef VOID(WINAPI *PFN_CLOSEWIDGETS)(HLNTWIDGETS);
typedef HRESULT(WINAPI *PFN_WIDGETMARGINS)(HLNTWIDGETS, PCWSTR, UINT, PLNT_FRAME_MARGINS);
typedef HRESULT(WINAPI *PFN_RENDERWIDGET)(HLNTWIDGETS, PCWSTR, PCWSTR, DWORD, INT, INT, UINT, HBITMAP *);

static ULONG
WidgetPixel(PFN_RENDERWIDGET Render, HLNTWIDGETS Widgets, PCWSTR Section, PCWSTR State, DWORD Flags, INT X, INT Y)
{
    HBITMAP Bitmap = NULL;
    DIBSECTION Section2;
    ULONG Pixel = 0xDEADBEEF;

    if (SUCCEEDED(Render(Widgets, Section, State, Flags, 30, 20, 96, &Bitmap)) && Bitmap &&
        GetObjectW(Bitmap, sizeof(Section2), &Section2) == sizeof(Section2))
        Pixel = ((const ULONG *)Section2.dsBm.bmBits)[Y * 30 + X];
    if (Bitmap)
        DeleteObject(Bitmap);
    return Pixel;
}

static VOID
TestWidgets(VOID)
{
    HMODULE Engine = GetModuleHandleW(L"lnttheme.dll");
    PFN_OPENWIDGETS pOpen = (PFN_OPENWIDGETS)GetProcAddress(Engine, "LntThemeOpenWidgets");
    PFN_CLOSEWIDGETS pCloseW = (PFN_CLOSEWIDGETS)GetProcAddress(Engine, "LntThemeCloseWidgets");
    PFN_WIDGETMARGINS pWidgetMargins = (PFN_WIDGETMARGINS)GetProcAddress(Engine, "LntThemeGetWidgetMargins");
    PFN_RENDERWIDGET pRenderW = (PFN_RENDERWIDGET)GetProcAddress(Engine, "LntThemeRenderWidget");
    WCHAR Root[MAX_PATH], Path[MAX_PATH];
    HLNTWIDGETS Widgets = NULL;
    LNT_FRAME_MARGINS Margins;
    HRESULT Result;

    ok(pOpen && pCloseW && pWidgetMargins && pRenderW, "lnttheme.dll misses the widget exports\n");
    if (!pOpen || !pCloseW || !pWidgetMargins || !pRenderW)
        return;
    wsprintfW(Root, L"%s\\lntkv", FixtureRoot);
    CreateDirectoryW(Root, NULL);
    wsprintfW(Path, L"%s\\lntkv.kvconfig", Root);
    WriteFile2(Path, WidgetConfig, sizeof(WidgetConfig) - 1);
    wsprintfW(Path, L"%s\\lntkv.svg", Root);
    WriteFile2(Path, WidgetImage, sizeof(WidgetImage) - 1);
    Result = pOpen(Root, &Widgets);
    ok(Result == S_OK && Widgets, "Opening the widget theme returned 0x%lx\n", Result);
    if (!Widgets)
        return;

    pWidgetMargins(Widgets, L"PanelButtonCommand", 96, &Margins);
    ok(Margins.Left == 2 && Margins.Top == 3 && Margins.Right == 5 && Margins.Bottom == 4,
       "The button margins are %d,%d,%d,%d instead of 2,3,5,4\n", Margins.Left, Margins.Top, Margins.Right,
       Margins.Bottom);
    pWidgetMargins(Widgets, L"PanelButtonTool", 192, &Margins);
    ok(Margins.Left == 4 && Margins.Top == 2 && Margins.Right == 10 && Margins.Bottom == 8,
       "The inherited tool button margins at 192 DPI are %d,%d,%d,%d instead of 4,2,10,8\n", Margins.Left,
       Margins.Top, Margins.Right, Margins.Bottom);
    ok(pWidgetMargins(Widgets, L"NoSuchSection", 96, &Margins) == S_FALSE, "A missing section has a frame\n");

    ok(WidgetPixel(pRenderW, Widgets, L"PanelButtonCommand", L"normal", 0, 0, 0) == 0xFFFF00FF, "Wrong top left\n");
    ok(WidgetPixel(pRenderW, Widgets, L"PanelButtonCommand", L"normal", 0, 10, 1) == 0xFFFF0000, "Wrong top\n");
    ok(WidgetPixel(pRenderW, Widgets, L"PanelButtonCommand", L"normal", 0, 29, 2) == 0xFF00FFFF, "Wrong top right\n");
    ok(WidgetPixel(pRenderW, Widgets, L"PanelButtonCommand", L"normal", 0, 1, 10) == 0xFF0000FF, "Wrong left\n");
    ok(WidgetPixel(pRenderW, Widgets, L"PanelButtonCommand", L"normal", 0, 25, 10) == 0xFFFFFF00, "Wrong right\n");
    ok(WidgetPixel(pRenderW, Widgets, L"PanelButtonCommand", L"normal", 0, 10, 10) == 0xFF808080, "Wrong interior\n");
    ok(WidgetPixel(pRenderW, Widgets, L"PanelButtonCommand", L"normal", 0, 10, 16) == 0xFF00FF00, "Wrong bottom\n");
    ok(WidgetPixel(pRenderW, Widgets, L"PanelButtonCommand", L"normal", 0, 29, 19) == 0xFF008000,
       "Wrong bottom right\n");
    ok(WidgetPixel(pRenderW, Widgets, L"PanelButtonCommand", L"pressed", 0, 10, 10) == 0xFF404040,
       "The pressed interior is wrong\n");
    ok(WidgetPixel(pRenderW, Widgets, L"PanelButtonCommand", L"pressed", 0, 10, 1) == 0xFFFF0000,
       "The pressed frame does not fall back to the normal one\n");
    ok(WidgetPixel(pRenderW, Widgets, L"PanelButtonCommand", L"focused", 0, 10, 10) == 0xFF808080,
       "The focused interior does not fall back to the normal one\n");
    ok(WidgetPixel(pRenderW, Widgets, L"PanelButtonCommand", L"pressed", LNT_WIDGET_INACTIVE, 10, 10) == 0xFF404040,
       "The inactive pressed interior does not fall back to the active one\n");
    ok(WidgetPixel(pRenderW, Widgets, L"PanelButtonTool", L"normal", 0, 10, 0) == 0xFFFF0000,
       "The inherited tool button has a wrong top frame\n");
    ok(WidgetPixel(pRenderW, Widgets, L"PanelButtonTool", L"normal", 0, 10, 1) == 0xFF808080,
       "The inherited tool button has a wrong interior\n");
    ok(WidgetPixel(pRenderW, Widgets, L"NoSuchSection", L"normal", 0, 10, 10) == 0,
       "A missing section draws something\n");
    pCloseW(Widgets);
}

static VOID
TestUxthemeButton(VOID)
{
    WCHAR Root[MAX_PATH], Path[MAX_PATH], Previous[MAX_PATH] = L"";
    DWORD PreviousSize = sizeof(Previous);
    BITMAPINFO Info;
    ULONG *Bits = NULL;
    HBITMAP Bitmap, Old;
    HDC Memory;
    HTHEME Theme;
    RECT Rect = { 0, 0, 30, 20 };
    HKEY Key;
    BOOL HadPrevious;

    ExpandEnvironmentStringsW(L"%LOCALAPPDATA%\\KDE", Root, _countof(Root));
    CreateDirectoryW(Root, NULL);
    lstrcatW(Root, L"\\Kvantum");
    CreateDirectoryW(Root, NULL);
    lstrcatW(Root, L"\\lnttest");
    CreateDirectoryW(Root, NULL);
    wsprintfW(Path, L"%s\\lnttest.kvconfig", Root);
    WriteFile2(Path, WidgetConfig, sizeof(WidgetConfig) - 1);
    wsprintfW(Path, L"%s\\lnttest.svg", Root);
    WriteFile2(Path, WidgetImage, sizeof(WidgetImage) - 1);
    if (RegCreateKeyExW(HKEY_CURRENT_USER, LNT_THEME_KEY, 0, NULL, 0, KEY_ALL_ACCESS, NULL, &Key, NULL) != ERROR_SUCCESS)
    {
        ok(0, "The theme key could not be created\n");
        return;
    }
    HadPrevious = RegQueryValueExW(Key, LNT_THEME_VALUE_WIDGETS, NULL, NULL, (LPBYTE)Previous, &PreviousSize) ==
                  ERROR_SUCCESS;
    RegSetValueExW(Key, LNT_THEME_VALUE_WIDGETS, 0, REG_SZ, (const BYTE *)L"lnttest", sizeof(L"lnttest"));

    ZeroMemory(&Info, sizeof(Info));
    Info.bmiHeader.biSize = sizeof(Info.bmiHeader);
    Info.bmiHeader.biWidth = 30;
    Info.bmiHeader.biHeight = -20;
    Info.bmiHeader.biPlanes = 1;
    Info.bmiHeader.biBitCount = 32;
    Memory = CreateCompatibleDC(NULL);
    Bitmap = CreateDIBSection(Memory, &Info, DIB_RGB_COLORS, (PVOID *)&Bits, NULL, 0);
    Old = SelectObject(Memory, Bitmap);
    Theme = OpenThemeData(NULL, L"BUTTON");
    ok(Theme != NULL, "No BUTTON theme data\n");
    if (Theme && Bits)
    {
        ok(DrawThemeBackground(Theme, Memory, BP_PUSHBUTTON, PBS_PRESSED, &Rect, NULL) == S_OK,
           "DrawThemeBackground failed\n");
        GdiFlush();
        ok((Bits[10 * 30 + 10] & 0xFFFFFF) == 0x404040,
           "The pressed push button interior is 0x%06lx instead of the Kvantum one\n", Bits[10 * 30 + 10] & 0xFFFFFF);
        ok((Bits[1 * 30 + 10] & 0xFFFFFF) == 0xFF0000,
           "The pressed push button top frame is 0x%06lx instead of the Kvantum one\n", Bits[1 * 30 + 10] & 0xFFFFFF);
        {
            COLORREF Text = 0;

            ok(GetThemeColor(Theme, BP_PUSHBUTTON, PBS_NORMAL, TMT_TEXTCOLOR, &Text) == S_OK &&
                   Text == RGB(0x12, 0x34, 0x56),
               "The normal push button text colour is 0x%06lx instead of the Kvantum one\n", Text);
            ok(GetThemeColor(Theme, BP_PUSHBUTTON, PBS_PRESSED, TMT_TEXTCOLOR, &Text) == S_OK &&
                   Text == RGB(255, 255, 255),
               "The pressed push button text colour is 0x%06lx instead of the Kvantum one\n", Text);
        }
        CloseThemeData(Theme);
    }
    SelectObject(Memory, Old);
    DeleteObject(Bitmap);
    DeleteDC(Memory);
    if (HadPrevious)
        RegSetValueExW(Key, LNT_THEME_VALUE_WIDGETS, 0, REG_SZ, (const BYTE *)Previous,
                       (lstrlenW(Previous) + 1) * sizeof(WCHAR));
    else
        RegDeleteValueW(Key, LNT_THEME_VALUE_WIDGETS);
    RegCloseKey(Key);
}

static const PCWSTR ThemeClasses[] = { L"BUTTON",    L"CLOCK",       L"COMBOBOX", L"EDIT",       L"EXPLORERBAR",
                                       L"HEADER",    L"LISTVIEW",    L"MENU",     L"MENUBAND",   L"NAVIGATION",
                                       L"PAGE",      L"PROGRESS",    L"REBAR",    L"SCROLLBAR",  L"SPIN",
                                       L"STARTPANEL", L"STATUS",     L"TAB",      L"TASKBAND",   L"TASKBAR",
                                       L"TASKDIALOG", L"TOOLBAR",    L"TOOLTIP",  L"TRACKBAR",   L"TRAYNOTIFY",
                                       L"TREEVIEW",  L"WINDOW" };

static const SIZE RenderSizes[] = { { 7, 5 }, { 41, 23 }, { 120, 64 } };

static VOID
RenderThemeParts(PCWSTR Output)
{
    HANDLE File = CreateFileW(Output, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    BITMAPINFO Info;
    ULONG *Bits = NULL;
    HDC Memory = CreateCompatibleDC(NULL);
    HBITMAP Bitmap;
    HGDIOBJ Old;
    char Line[160];
    DWORD Written;
    typedef ULONG(WINAPI *PFN_COUNT)(VOID);
    PFN_COUNT pCount;

    ZeroMemory(&Info, sizeof(Info));
    Info.bmiHeader.biSize = sizeof(Info.bmiHeader);
    Info.bmiHeader.biWidth = 120;
    Info.bmiHeader.biHeight = -64;
    Info.bmiHeader.biPlanes = 1;
    Info.bmiHeader.biBitCount = 32;
    Bitmap = CreateDIBSection(Memory, &Info, DIB_RGB_COLORS, (PVOID *)&Bits, NULL, 0);
    Old = SelectObject(Memory, Bitmap);
    if (GetEnvironmentVariableW(L"LNTTHEME_DARK", NULL, 0))
    {
        typedef INT(WINAPI *PFN_SETPREFERREDAPPMODE)(INT);
        PFN_SETPREFERREDAPPMODE pSetPreferredAppMode =
            (PFN_SETPREFERREDAPPMODE)GetProcAddress(GetModuleHandleW(L"uxtheme.dll"), MAKEINTRESOURCEA(135));

        if (pSetPreferredAppMode)
            pSetPreferredAppMode(2);
    }
    for (UINT Class = 0; Class < _countof(ThemeClasses); Class++)
    {
        HTHEME Theme = OpenThemeData(NULL, ThemeClasses[Class]);

        if (!Theme)
            continue;
        for (INT PartId = 0; PartId < 40; PartId++)
        {
            for (INT StateId = 0; StateId < 24; StateId++)
            {
                if (!IsThemePartDefined(Theme, PartId, StateId))
                    continue;
                for (UINT Size = 0; Size < _countof(RenderSizes); Size++)
                {
                    RECT Rect = { 0, 0, RenderSizes[Size].cx, RenderSizes[Size].cy };
                    ULONG Hash = 2166136261u;

                    for (INT i = 0; i < 120 * 64; i++)
                        Bits[i] = 0x00ABCDEF;
                    DrawThemeBackground(Theme, Memory, PartId, StateId, &Rect, NULL);
                    GdiFlush();
                    for (INT i = 0; i < 120 * 64; i++)
                        Hash = (Hash ^ Bits[i]) * 16777619u;
                    wsprintfA(Line, "%ls %d %d %u %08lx\r\n", ThemeClasses[Class], PartId, StateId, Size, Hash);
                    WriteFile(File, Line, lstrlenA(Line), &Written, NULL);
                }
            }
        }
        CloseThemeData(Theme);
    }
    pCount = (PFN_COUNT)GetProcAddress(GetModuleHandleW(L"lnttheme.dll"), "LntThemeGetMsstylesDrawCount");
    wsprintfA(Line, "drawn %lu\r\n", pCount ? pCount() : 0);
    WriteFile(File, Line, lstrlenA(Line), &Written, NULL);
    SelectObject(Memory, Old);
    DeleteObject(Bitmap);
    DeleteDC(Memory);
    CloseHandle(File);
}

static BOOL
RunRenderChild(PCWSTR Output)
{
    WCHAR Self[MAX_PATH], Command[MAX_PATH * 2];
    STARTUPINFOW Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Process;
    DWORD Code = 1;

    GetModuleFileNameW(NULL, Self, _countof(Self));
    wsprintfW(Command, L"\"%s\" lnttheme", Self);
    SetEnvironmentVariableW(L"LNTTHEME_RENDER", Output);
    if (!CreateProcessW(Self, Command, NULL, NULL, FALSE, 0, NULL, NULL, &Startup, &Process))
        return FALSE;
    SetEnvironmentVariableW(L"LNTTHEME_RENDER", NULL);
    WaitForSingleObject(Process.hProcess, INFINITE);
    GetExitCodeProcess(Process.hProcess, &Code);
    CloseHandle(Process.hThread);
    CloseHandle(Process.hProcess);
    return Code == 0;
}

static char *
ReadText(PCWSTR Path)
{
    HANDLE File = CreateFileW(Path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    DWORD Size, Read = 0;
    char *Text;

    if (File == INVALID_HANDLE_VALUE)
        return NULL;
    Size = GetFileSize(File, NULL);
    Text = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, Size + 1);
    if (Text)
        ReadFile(File, Text, Size, &Read, NULL);
    CloseHandle(File);
    return Text;
}

static UINT
CompareRenders(PCWSTR OldPath, PCWSTR NewPath, PCSTR Mode)
{
    char *OldText = ReadText(OldPath), *NewText = ReadText(NewPath), *OldLine, *NewLine, *OldNext, *NewNext;
    UINT Entries = 0, Differences = 0;

    ok(OldText && NewText, "%s: the renders could not be read\n", Mode);
    if (!OldText || !NewText)
        return 0;
    for (OldLine = OldText, NewLine = NewText; OldLine && *OldLine && NewLine && *NewLine;
         OldLine = OldNext, NewLine = NewNext)
    {
        OldNext = strchr(OldLine, '\n');
        NewNext = strchr(NewLine, '\n');
        if (OldNext)
            *OldNext++ = 0;
        if (NewNext)
            *NewNext++ = 0;
        if (!strncmp(NewLine, "drawn ", 6))
        {
            trace("%s: the new engine drew %s of the part renders\n", Mode, NewLine + 6);
            ok(atoi(NewLine + 6) > 0, "%s: the new engine drew no part\n", Mode);
            continue;
        }
        Entries++;
        if (strcmp(OldLine, NewLine) && Differences++ < 10)
            ok(0, "%s: old engine '%s', new engine '%s'\n", Mode, OldLine, NewLine);
    }
    ok(Entries > 0, "%s: no theme part was rendered\n", Mode);
    ok(Differences == 0, "%s: %u of %u theme part renders differ between the old and the new engine\n", Mode,
       Differences, Entries);
    HeapFree(GetProcessHeap(), 0, OldText);
    HeapFree(GetProcessHeap(), 0, NewText);
    return Entries;
}

static VOID
TestDefaultStyleFidelity(VOID)
{
    static const struct
    {
        PCSTR Name;
        BOOL Dark;
    } Modes[] = { { "light", FALSE }, { "dark", TRUE } };
    DWORD Engine, PreviousEngine = 0, PreviousSize = sizeof(PreviousEngine);
    BOOL HadPrevious;
    HKEY Key;

    if (RegCreateKeyExW(HKEY_CURRENT_USER, LNT_THEME_KEY, 0, NULL, 0, KEY_ALL_ACCESS, NULL, &Key, NULL) != ERROR_SUCCESS)
    {
        ok(0, "The theme key could not be created\n");
        return;
    }
    HadPrevious = RegQueryValueExW(Key, LNT_THEME_VALUE_ENGINE, NULL, NULL, (LPBYTE)&PreviousEngine,
                                   &PreviousSize) == ERROR_SUCCESS;
    ok(HadPrevious && PreviousEngine == 1, "The new theme engine does not draw the default theme by default\n");
    for (UINT Mode = 0; Mode < _countof(Modes); Mode++)
    {
        WCHAR OldPath[MAX_PATH], NewPath[MAX_PATH];

        wsprintfW(OldPath, L"%s\\parts-old-%hs.txt", FixtureRoot, Modes[Mode].Name);
        wsprintfW(NewPath, L"%s\\parts-new-%hs.txt", FixtureRoot, Modes[Mode].Name);
        SetEnvironmentVariableW(L"LNTTHEME_DARK", Modes[Mode].Dark ? L"1" : NULL);
        Engine = 0;
        RegSetValueExW(Key, LNT_THEME_VALUE_ENGINE, 0, REG_DWORD, (const BYTE *)&Engine, sizeof(Engine));
        ok(RunRenderChild(OldPath), "%s: the old engine render failed\n", Modes[Mode].Name);
        Engine = 1;
        RegSetValueExW(Key, LNT_THEME_VALUE_ENGINE, 0, REG_DWORD, (const BYTE *)&Engine, sizeof(Engine));
        ok(RunRenderChild(NewPath), "%s: the new engine render failed\n", Modes[Mode].Name);
        SetEnvironmentVariableW(L"LNTTHEME_DARK", NULL);
        CompareRenders(OldPath, NewPath, Modes[Mode].Name);
    }
    if (HadPrevious)
        RegSetValueExW(Key, LNT_THEME_VALUE_ENGINE, 0, REG_DWORD, (const BYTE *)&PreviousEngine,
                       sizeof(PreviousEngine));
    else
        RegDeleteValueW(Key, LNT_THEME_VALUE_ENGINE);
    RegCloseKey(Key);
}

START_TEST(lnttheme)
{
    WCHAR RenderOutput[MAX_PATH];

    if (GetEnvironmentVariableW(L"LNTTHEME_RENDER", RenderOutput, _countof(RenderOutput)))
    {
        RenderThemeParts(RenderOutput);
        return;
    }
    if (!LoadEngine())
        return;
    if (!CreateFixture())
    {
        ok(0, "The fixture theme could not be written, error %lu\n", GetLastError());
        return;
    }
    TestColorScheme();
    TestFrames();
    TestWidgets();
    TestUxthemeButton();
    TestDefaultStyleFidelity();
    TestTaskbar();
}
