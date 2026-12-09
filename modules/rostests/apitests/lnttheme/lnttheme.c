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
#include <winnls.h>
#include <shellapi.h>
#include <commctrl.h>
#include <uxtheme.h>
#include <vssym32.h>
#include <dwmapi.h>
#include <libernt/lnttheme.h>

#include "fixture.h"
#include "reference.h"
#include "breezeref.h"
#include "defaultref.h"
#include "classicref.h"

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
typedef HRESULT(WINAPI *PFN_BLURBEHIND)(HLNTSTYLE);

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
static PFN_BLURBEHIND pBlurBehind;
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
    pBlurBehind = (PFN_BLURBEHIND)GetProcAddress(Engine, "LntThemeGetStyleBlurBehind");
    ok(pLoad && pClose && pColor && pShade && pSysColors && pName && pOpenStyle && pCloseStyle && pHasFrame &&
           pMargins && pRender && pBlurBehind,
       "lnttheme.dll misses exports\n");
    return pLoad && pClose && pColor && pShade && pSysColors && pName && pOpenStyle && pCloseStyle && pHasFrame &&
           pMargins && pRender && pBlurBehind;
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
           WriteFixtureFile(L"widgets\\fidelity.svg", FixtureFidelity, sizeof(FixtureFidelity) - 1) &&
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

static HRESULT
StyleBlurBehind(VOID)
{
    HLNTSTYLE Style = NULL;
    HRESULT Result;

    if (pOpenStyle(FixtureRoot, NULL, 0, &Style) != S_OK || !Style)
        return E_FAIL;
    Result = pBlurBehind(Style);
    pCloseStyle(Style);
    return Result;
}

static VOID
TestStyleBlurBehind(VOID)
{
    static const char Off[] = "[BlurBehindEffect]\nenabled=false\n";
    static const char On[] = "[Wallpaper]\ndefaultWidth=1920\n[BlurBehindEffect]\nenabled=true\n";
    static const char Other[] = "[AdaptiveTransparency]\nenabled=true\n";
    WCHAR Path[MAX_PATH];
    HRESULT Result;

    ok(pBlurBehind(NULL) == E_INVALIDARG, "A missing style did not fail\n");
    Result = StyleBlurBehind();
    ok(Result == S_OK, "A style without settings does not blur behind its dialogs: 0x%lx\n", Result);
    ok(WriteFixtureFile(L"metadata.desktop", Off, sizeof(Off) - 1), "metadata.desktop could not be written\n");
    Result = StyleBlurBehind();
    ok(Result == S_FALSE, "metadata.desktop did not turn the blur off: 0x%lx\n", Result);
    ok(WriteFixtureFile(L"plasmarc", On, sizeof(On) - 1), "plasmarc could not be written\n");
    Result = StyleBlurBehind();
    ok(Result == S_OK, "plasmarc did not take precedence over metadata.desktop: 0x%lx\n", Result);
    ok(WriteFixtureFile(L"plasmarc", Other, sizeof(Other) - 1), "plasmarc could not be written\n");
    Result = StyleBlurBehind();
    ok(Result == S_OK, "A plasmarc without the group did not keep the blur on: 0x%lx\n", Result);
    ok(WriteFixtureFile(L"plasmarc", Off, sizeof(Off) - 1), "plasmarc could not be written\n");
    Result = StyleBlurBehind();
    ok(Result == S_FALSE, "plasmarc did not turn the blur off: 0x%lx\n", Result);
    wsprintfW(Path, L"%s\\plasmarc", FixtureRoot);
    DeleteFileW(Path);
    wsprintfW(Path, L"%s\\metadata.desktop", FixtureRoot);
    DeleteFileW(Path);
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

static const char DialogBackground[] =
    "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"40\" height=\"40\">\n"
    "<rect id=\"center\" x=\"0\" y=\"4\" width=\"10\" height=\"6\" fill=\"#5030c0\"/>\n"
    "<rect id=\"top\" x=\"0\" y=\"0\" width=\"10\" height=\"4\" fill=\"#c0a030\"/>\n"
    "<rect id=\"left\" x=\"20\" y=\"0\" width=\"2\" height=\"6\" fill=\"#a030c0\"/>\n"
    "<rect id=\"bottom\" x=\"30\" y=\"0\" width=\"10\" height=\"4\" fill=\"#30a0c0\"/>\n"
    "</svg>\n";

static const char ScrollBarImage[] =
    "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"40\" height=\"40\">\n"
    "<rect id=\"slider-center\" x=\"0\" y=\"0\" width=\"6\" height=\"6\" fill=\"#10e0a0\"/>\n"
    "<rect id=\"background-vertical-center\" x=\"10\" y=\"0\" width=\"6\" height=\"6\" fill=\"#e0a010\"/>\n"
    "<rect id=\"hint-scrollbar-size\" x=\"20\" y=\"0\" width=\"6\" height=\"6\" fill=\"#000000\"/>\n"
    "</svg>\n";

static const char ViewItemImage[] =
    "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"40\" height=\"40\">\n"
    "<rect id=\"hover-center\" x=\"0\" y=\"0\" width=\"6\" height=\"6\" fill=\"#f0a0f0\"/>\n"
    "</svg>\n";

static const char ButtonImage[] =
    "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"40\" height=\"40\">\n"
    "<rect id=\"toolbutton-focus-center\" x=\"0\" y=\"0\" width=\"6\" height=\"6\" fill=\"#e0e010\"/>\n"
    "</svg>\n";

static const char HeadingImage[] =
    "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"40\" height=\"40\">\n"
    "<rect id=\"header-center\" x=\"0\" y=\"0\" width=\"10\" height=\"10\" fill=\"#20c060\"/>\n"
    "<rect id=\"footer-center\" x=\"20\" y=\"0\" width=\"10\" height=\"10\" fill=\"#c02060\"/>\n"
    "</svg>\n";

static const char LineImage[] =
    "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"10\" height=\"10\">\n"
    "<rect id=\"vertical-line\" x=\"0\" y=\"0\" width=\"1\" height=\"1\" fill=\"#e01010\"/>\n"
    "<rect id=\"horizontal-line\" x=\"4\" y=\"0\" width=\"1\" height=\"1\" fill=\"#e01010\"/>\n"
    "</svg>\n";

static const char TabBarImage[] =
    "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"40\" height=\"40\">\n"
    "<rect id=\"south-active-tab-center\" x=\"0\" y=\"0\" width=\"10\" height=\"10\" fill=\"#1090e0\"/>\n"
    "<rect id=\"north-active-tab-center\" x=\"20\" y=\"0\" width=\"10\" height=\"10\" fill=\"#10b0e0\"/>\n"
    "</svg>\n";

static const char LineEditImage[] =
    "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"40\" height=\"40\">\n"
    "<rect id=\"base-center\" x=\"0\" y=\"0\" width=\"10\" height=\"10\" fill=\"#d0d0d0\"/>\n"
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

static INT
KickoffTextWidth(HDC Dc, PCWSTR Text)
{
    SIZE Size = { 0, 0 };

    GetTextExtentPoint32W(Dc, Text, lstrlenW(Text), &Size);
    return Size.cx;
}

static ULONG *
PrintLauncher(HWND Menu, const RECT *Rect, HBITMAP *Bitmap)
{
    BITMAPINFO Info = { { sizeof(BITMAPINFOHEADER), Rect->right, -Rect->bottom, 1, 32, BI_RGB } };
    HDC Dc = GetDC(NULL), Memory = CreateCompatibleDC(Dc);
    ULONG *Bits = NULL;
    HGDIOBJ Old;

    *Bitmap = CreateDIBSection(Dc, &Info, DIB_RGB_COLORS, (PVOID *)&Bits, NULL, 0);
    Old = SelectObject(Memory, *Bitmap);
    if (!*Bitmap || !PrintWindow(Menu, Memory, PW_CLIENTONLY))
        Bits = NULL;
    SelectObject(Memory, Old);
    DeleteDC(Memory);
    ReleaseDC(NULL, Dc);
    return Bits;
}

static VOID
CheckAvatarColor(const ULONG *Bits, LONG Stride, LONG Right, LONG Bottom)
{
    static const ULONG Palette[] = { 0xe93a9a, 0xe93d58, 0xe9643a, 0xef973c, 0xe8cb2d, 0xb6e521,
                                     0x3dd425, 0x00d485, 0x00d3b8, 0x3daee9, 0xb875dc, 0x926ee4 };
    static const struct
    {
        PCWSTR Name;
        INT Index;
    } Expected[] = { { L"Administrator", 2 }, { L"Ahmed", 4 }, { L"User", 1 }, { L"LiberNT", 7 } };
    WCHAR Name[256];
    DWORD Size = sizeof(Name) - sizeof(WCHAR), Type;
    UINT Counts[_countof(Palette)] = { 0 }, Best = 0;
    INT Want = -1;
    HKEY Key;

    Name[0] = 0;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer", 0, KEY_QUERY_VALUE,
                      &Key) == ERROR_SUCCESS)
    {
        if (RegQueryValueExW(Key, L"Logon User Name", NULL, &Type, (LPBYTE)Name, &Size) != ERROR_SUCCESS ||
            Type != REG_SZ)
        {
            Name[0] = 0;
        }
        else
            Name[Size / sizeof(WCHAR)] = 0;
        RegCloseKey(Key);
    }
    Size = _countof(Name);
    if (!Name[0] && !GetUserNameW(Name, &Size))
        Name[0] = 0;
    for (UINT i = 0; i < _countof(Expected); i++)
    {
        if (!lstrcmpW(Name, Expected[i].Name))
            Want = Expected[i].Index;
    }
    if (Want < 0 || !Bits)
    {
        skip("No Plasma reference colour for the avatar of %ls\n", Name);
        return;
    }
    for (LONG Y = 0; Y < Bottom; Y++)
    {
        for (LONG X = 0; X < Right; X++)
        {
            ULONG Pixel = Bits[Y * Stride + X] & 0xFFFFFF;

            for (UINT i = 0; i < _countof(Palette); i++)
                Counts[i] += Pixel == Palette[i];
        }
    }
    for (UINT i = 1; i < _countof(Palette); i++)
    {
        if (Counts[i] > Counts[Best])
            Best = i;
    }
    ok(Counts[Best] > 0 && Best == (UINT)Want, "The avatar of %ls is drawn in palette colour %u (%u pixels), Plasma uses %d\n",
       Name, Best, Counts[Best], Want);
}

static VOID
TestKickoff(HWND Tray)
{
    static const INT DL = 2, DT = 4, DR = 0, DB = 4;
    NONCLIENTMETRICSW Metrics = { sizeof(Metrics) };
    MONITORINFO Monitor = { sizeof(Monitor) };
    TEXTMETRICW Text;
    HWND Menu, Edit;
    RECT Rect, EditRect;
    HDC Screen;
    HFONT Font;
    HGDIOBJ OldFont;
    HKEY Key;
    HBITMAP Bitmap;
    WCHAR Favorite[MAX_PATH + 1];
    INT Dpi, H, D, Cell, TabW, SideW, Columns, Width, LayoutH, HeaderH, FooterH, LabelIcon, SearchLeft, BodyTop;
    INT CellLeft, CategoryH, Configure;
    UINT Center = 0, HeaderRows = 0, FooterRows = 0, LineRows = 0, EdgeRows = 0, Empty = 0, Ink = 0, Slider = 0;
    ULONG *Bits;

    ExpandEnvironmentStringsW(L"%SystemRoot%\\system32\\notepad.exe", Favorite, MAX_PATH);
    Favorite[lstrlenW(Favorite) + 1] = 0;
    ok(RegCreateKeyExW(HKEY_CURRENT_USER, L"Software\\LiberNT\\Kickoff", 0, NULL, 0, KEY_ALL_ACCESS, NULL, &Key, NULL) ==
           ERROR_SUCCESS,
       "The launcher key could not be created\n");
    RegSetValueExW(Key, L"Favorites", 0, REG_MULTI_SZ, (const BYTE *)Favorite, (lstrlenW(Favorite) + 2) * sizeof(WCHAR));

    Screen = GetDC(NULL);
    Dpi = GetDeviceCaps(Screen, LOGPIXELSY);
    SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(Metrics), &Metrics, 0);
    Font = CreateFontIndirectW(&Metrics.lfMessageFont);
    OldFont = SelectObject(Screen, Font);
    GetTextMetricsW(Screen, &Text);
    H = Text.tmAscent + Text.tmDescent;
    D = Text.tmDescent;
    TabW = MulDiv(22, Dpi, 96) + MulDiv(4, Dpi, 96) +
           max(KickoffTextWidth(Screen, L"Applications"), KickoffTextWidth(Screen, L"Places"));
    SelectObject(Screen, OldFont);
    DeleteObject(Font);
    ReleaseDC(NULL, Screen);

    Cell = MulDiv(8, Dpi, 96) + MulDiv(48, Dpi, 96) + D + 2 * H + MulDiv(8, Dpi, 96);
    SideW = max(2 * TabW + DL, MulDiv(22, Dpi, 96) + D + DL + DR);
    GetMonitorInfoW(MonitorFromWindow(Tray, MONITOR_DEFAULTTONEAREST), &Monitor);
    Columns = min(Monitor.rcWork.right - Monitor.rcWork.left, Monitor.rcWork.bottom - Monitor.rcWork.top) <
                      4 * Cell + SideW ? 2 : 4;
    Width = SideW + DL + 1 + Columns * Cell + DL + DR;
    LayoutH = max(max(MulDiv(18, Dpi, 96), H), MulDiv(22, Dpi, 96));
    HeaderH = LayoutH + DT + DB + DB;
    FooterH = MulDiv(8, Dpi, 96) + max(MulDiv(18, Dpi, 96), max(MulDiv(22, Dpi, 96), H)) + MulDiv(8, Dpi, 96);
    LabelIcon = H < MulDiv(16, Dpi, 96) ? H : H < MulDiv(22, Dpi, 96) ? MulDiv(16, Dpi, 96) : MulDiv(22, Dpi, 96);
    SearchLeft = SideW + DL + DL;
    BodyTop = DT + HeaderH;
    CellLeft = SideW + DL + 1 + DL;
    CategoryH = MulDiv(4, Dpi, 96) + max(MulDiv(22, Dpi, 96), H) + MulDiv(4, Dpi, 96);
    Configure = Width - DR - DR - MulDiv(22, Dpi, 96) - DL - MulDiv(22, Dpi, 96);

    AllowSetForegroundWindow(ASFW_ANY);
    SendMessageW(Tray, WM_USER + 260, 0, 0);
    ok(FindWindowW(L"StartMenu2", NULL) == NULL || !IsWindowVisible(FindWindowW(L"StartMenu2", NULL)),
       "Under a Plasma style the Start button opened the default Start menu\n");
    Menu = FindWindowW(L"PlasmaKickoff", NULL);
    ok(Menu && IsWindowVisible(Menu), "Under a Plasma style the Start button did not open the Kickoff launcher\n");
    if (!Menu || !IsWindowVisible(Menu))
    {
        RegDeleteValueW(Key, L"Favorites");
        RegCloseKey(Key);
        return;
    }
    GetClientRect(Menu, &Rect);
    ok(Rect.right == Width, "The launcher is %ld wide, expected sidebar %d + %d + line 1 + %d cells of %d + %d = %d\n",
       Rect.right, SideW, DL, Columns, Cell, DL + DR, Width);
    ok(Rect.bottom >= DT + HeaderH + Columns * Cell + FooterH,
       "The launcher is %ld high, less than the header %d, %d rows of %d and the footer %d\n", Rect.bottom, HeaderH,
       Columns, Cell, FooterH);
    Edit = FindWindowExW(Menu, NULL, L"EDIT", NULL);
    ok(Edit != NULL, "The launcher has no search field\n");
    if (Edit)
    {
        GetWindowRect(Edit, &EditRect);
        MapWindowPoints(NULL, Menu, (LPPOINT)&EditRect, 2);
        ok(EditRect.left == SearchLeft + MulDiv(8, Dpi, 96) + LabelIcon,
           "The search text starts at %ld, expected after the search field edge %d, a gap of 8 and the search icon %d\n",
           EditRect.left, SearchLeft, LabelIcon);
    }

    Bits = PrintLauncher(Menu, &Rect, &Bitmap);
    ok(Bits != NULL, "The launcher could not be printed\n");
    CheckAvatarColor(Bits, Rect.right, SearchLeft, BodyTop);
    for (LONG Y = 0; Bits && Y < Rect.bottom; Y++)
    {
        if (Y < BodyTop)
            HeaderRows += (Bits[Y * Rect.right + Rect.right - 1] & 0xFFFFFF) == 0x20C060;
        else if (Y >= Rect.bottom - FooterH)
            FooterRows += (Bits[Y * Rect.right + SideW + DL - 1] & 0xFFFFFF) == 0xC02060;
        else
        {
            Center += (Bits[Y * Rect.right + DL - 1] & 0xFFFFFF) == 0x5030C0;
            LineRows += (Bits[Y * Rect.right + SideW + DL] & 0xFFFFFF) == 0xE01010;
            EdgeRows += (Bits[Y * Rect.right] & 0xFFFFFF) == 0x5030C0;
        }
    }
    {
        LONG Body = Rect.bottom - BodyTop - FooterH;

        ok(HeaderRows == (UINT)BodyTop, "%u of the %d top rows show the Plasma heading\n", HeaderRows, BodyTop);
        ok(FooterRows == (UINT)FooterH, "%u of the %d bottom rows show the Plasma footer heading\n", FooterRows, FooterH);
        ok(Center == (UINT)Body, "%u of the %ld rows between header and footer show the dialog\n", Center, Body);
        ok(LineRows == (UINT)Body, "%u of the %ld body rows show the sidebar separator at x %d\n", LineRows, Body,
           SideW + DL);
        ok(EdgeRows == (UINT)Body,
           "%u of the %ld body rows show the dialog without its left border at the left screen edge\n", EdgeRows, Body);
    }
    ok(Bits && (Bits[(Rect.bottom - 1) * Rect.right + DL + 1] & 0xFFFFFF) == 0x1090E0,
       "The Applications tab is not drawn as the active tab\n");
    ok(Bits && (Bits[(Rect.bottom - 1) * Rect.right + DL + TabW + 1] & 0xFFFFFF) == 0xC02060,
       "The Places tab is drawn as the active tab\n");
    ok(Bits && (Bits[(DT + DT + LayoutH / 2) * Rect.right + SearchLeft + 2] & 0xFFFFFF) == 0xD0D0D0,
       "The search field does not start where the sidebar ends\n");
    for (LONG Y = BodyTop; Bits && Y < BodyTop + Cell; Y++)
    {
        for (LONG X = CellLeft; X < CellLeft + Cell; X++)
            Ink += (Bits[Y * Rect.right + X] & 0xFFFFFF) != 0x5030C0;
        for (LONG X = CellLeft + Cell; X < CellLeft + 2 * Cell && X < Rect.right; X++)
            Empty += (Bits[Y * Rect.right + X] & 0xFFFFFF) == 0x5030C0;
    }
    ok(Ink > (UINT)(Cell * Cell) / 20, "The first favourite cell shows %u drawn pixels\n", Ink);
    ok(Empty == (UINT)(Cell * Cell), "%u of the %d pixels of the second cell are empty with a single favourite\n", Empty,
       Cell * Cell);
    ok(Bits && (Bits[(DT + DT + LayoutH / 2 - MulDiv(11, Dpi, 96)) * Rect.right + Configure] & 0xFFFFFF) != 0xE0E010,
       "The configure button shows keyboard focus while the search field has it\n");
    DeleteObject(Bitmap);

    if (Edit)
        SendMessageW(Edit, WM_KEYDOWN, VK_TAB, 0);
    Bits = PrintLauncher(Menu, &Rect, &Bitmap);
    ok(Bits && (Bits[(DT + DT + LayoutH / 2 - MulDiv(11, Dpi, 96)) * Rect.right + Configure] & 0xFFFFFF) == 0xE0E010,
       "Tab from the search field did not move the keyboard focus to the configure button\n");
    DeleteObject(Bitmap);

    SendMessageW(Menu, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(DL + MulDiv(30, Dpi, 96), BodyTop + CategoryH + MulDiv(4, Dpi, 96) + CategoryH / 2));
    SendMessageW(Menu, WM_LBUTTONUP, 0, MAKELPARAM(DL + MulDiv(30, Dpi, 96), BodyTop + CategoryH + MulDiv(4, Dpi, 96) + CategoryH / 2));
    Bits = PrintLauncher(Menu, &Rect, &Bitmap);
    for (LONG Y = BodyTop; Bits && Y < BodyTop + MulDiv(6, Dpi, 96); Y++)
        Slider += (Bits[Y * Rect.right + Rect.right - 1 - DR - MulDiv(3, Dpi, 96)] & 0xFFFFFF) == 0x10E0A0;
    ok(Slider == (UINT)MulDiv(6, Dpi, 96), "All Applications overflows but %u rows show the scroll bar handle\n", Slider);
    DeleteObject(Bitmap);

    ok(GetPropW(Menu, L"LiberNT.Dwm.SystemBackdropType") == NULL && GetPropW(Menu, L"LiberNT.Dwm.BackdropRegion") == NULL,
       "The launcher keeps the compositor material of the default theme over its Plasma dialog background\n");
    SendMessageW(Tray, WM_USER + 260, 0, 0);
    ok(!IsWindowVisible(Menu), "The Start button did not close the launcher\n");
    SendMessageW(Tray, WM_USER + 260, 0, 0);
    ok(IsWindowVisible(Menu), "The Start button did not reopen the launcher it had just closed\n");
    SendMessageW(Tray, WM_USER + 260, 0, 0);
    ok(!IsWindowVisible(Menu), "The Start button did not close the reopened launcher\n");
    RegDeleteValueW(Key, L"Favorites");
    RegCloseKey(Key);
}

static VOID
TestCalendarFrame(HWND Tray)
{
    static const INT DL = 2, DT = 4, DR = 0, DB = 4;
    NONCLIENTMETRICSW Metrics = { sizeof(Metrics) };
    HWND Clock = NULL, Calendar, Old;
    RECT Rect;
    HDC Screen;
    HFONT Font;
    HGDIOBJ OldFont;
    TEXTMETRICW Text;
    HBITMAP Bitmap;
    ULONG *Bits;
    SYSTEMTIME Now;
    WCHAR First[4];
    INT Dpi, H, TitleH, Labels, Content, ContentH, Header, SwipeTop, SwipeH, CellW, CellH, X0, FirstDay, Leading, Index;
    INT DayX, DayY, TabTop;
    UINT HeadingRows = 0;

    Screen = GetDC(NULL);
    Dpi = GetDeviceCaps(Screen, LOGPIXELSY);
    SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(Metrics), &Metrics, 0);
    Font = CreateFontIndirectW(&Metrics.lfMessageFont);
    OldFont = SelectObject(Screen, Font);
    GetTextMetricsW(Screen, &Text);
    H = Text.tmAscent + Text.tmDescent;
    SelectObject(Screen, OldFont);
    DeleteObject(Font);
    Metrics.lfMessageFont.lfHeight = MulDiv(Metrics.lfMessageFont.lfHeight, 135, 100);
    Font = CreateFontIndirectW(&Metrics.lfMessageFont);
    OldFont = SelectObject(Screen, Font);
    GetTextMetricsW(Screen, &Text);
    TitleH = Text.tmAscent + Text.tmDescent;
    SelectObject(Screen, OldFont);
    DeleteObject(Font);
    ReleaseDC(NULL, Screen);

    Labels = H < 16 ? H : H < 22 ? 16 : H < 32 ? 22 : H < 48 ? 32 : 48;
    Content = 35 * Labels;
    ContentH = max(25 * MulDiv(18, Dpi, 96), 25 * Labels) + 1;
    Header = max(MulDiv(22, Dpi, 96), TitleH) + MulDiv(4, Dpi, 96) + max(H, MulDiv(22, Dpi, 96));
    SwipeTop = DT + Header;
    SwipeH = ContentH - 1 - Header;
    CellW = (Content - 8) / 7;
    CellH = (SwipeH - TitleH - 7) / 7;
    X0 = DL + Content - 1 - (7 * CellW + 6);
    GetLocalTime(&Now);
    FirstDay = 0;
    if (GetLocaleInfoEx(LOCALE_NAME_USER_DEFAULT, LOCALE_IFIRSTDAYOFWEEK, First, _countof(First)))
        FirstDay = (First[0] - L'0' + 1) % 7;
    {
        static const INT Offsets[12] = { 0, 3, 2, 5, 0, 3, 5, 1, 4, 6, 2, 4 };
        INT Year = Now.wMonth < 3 ? Now.wYear - 1 : Now.wYear;
        INT Weekday = (Year + Year / 4 - Year / 100 + Year / 400 + Offsets[Now.wMonth - 1] + 1) % 7;

        Leading = (Weekday + 7 - FirstDay) % 7;
        if (Leading == 0)
            Leading = 7;
    }
    Index = Leading + Now.wDay - 1;
    DayX = X0 + (Index % 7) * (CellW + 1);
    DayY = SwipeTop + (1 + Index / 7) * (CellH + 1);
    TabTop = DT + max(MulDiv(22, Dpi, 96), TitleH) + MulDiv(4, Dpi, 96) + max(H, MulDiv(22, Dpi, 96)) - H;

    EnumChildWindows(Tray, FindClock, (LPARAM)&Clock);
    ok(Clock != NULL, "The taskbar has no clock\n");
    if (!Clock)
        return;
    AllowSetForegroundWindow(ASFW_ANY);
    SendMessageW(Clock, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(2, 2));
    SendMessageW(Clock, WM_LBUTTONUP, 0, MAKELPARAM(2, 2));
    Old = FindWindowW(L"TrayCalendar", NULL);
    ok(!Old || !IsWindowVisible(Old), "Under a Plasma style the clock opened the default calendar\n");
    Calendar = FindWindowW(L"PlasmaDigitalClock", NULL);
    ok(Calendar && IsWindowVisible(Calendar), "Under a Plasma style the clock did not open the Plasma calendar\n");
    if (!Calendar || !IsWindowVisible(Calendar))
        return;
    GetClientRect(Calendar, &Rect);
    ok(Rect.right == Content + DL + DR && Rect.bottom == ContentH + DT + DB,
       "The calendar is %ldx%ld, expected %dx%d from the label icon size %d\n", Rect.right, Rect.bottom,
       Content + DL + DR, ContentH + DT + DB, Labels);
    Bits = PrintLauncher(Calendar, &Rect, &Bitmap);
    ok(Bits != NULL, "The calendar could not be printed\n");
    for (LONG Y = 0; Bits && Y < DT + Header && Y < Rect.bottom; Y++)
        HeadingRows += (Bits[Y * Rect.right + Rect.right - 1] & 0xFFFFFF) == 0x20C060;
    ok(HeadingRows == (UINT)(DT + Header), "%u of the %d top rows show the Plasma heading\n", HeadingRows, DT + Header);
    ok(Bits && DayY + 2 < Rect.bottom && (Bits[(DayY + 2) * Rect.right + DayX + 2] & 0xFFFFFF) == 0xF0A0F0,
       "Today (cell %d at %d,%d) is not highlighted\n", Index, DayX, DayY);
    ok(Bits && (Bits[(DayY + 2) * Rect.right + DayX + CellW + 3] & 0xFFFFFF) != 0xF0A0F0,
       "The day after today is highlighted\n");
    ok(Bits && (Bits[(TabTop + 1) * Rect.right + DL + 1] & 0xFFFFFF) == 0x10B0E0, "The Days tab is not the active tab\n");
    ok(Bits && (Bits[(Rect.bottom - 1) * Rect.right + Rect.right / 2] & 0xFFFFFF) == 0xE01010,
       "The calendar has no separator line on the panel side\n");
    DeleteObject(Bitmap);
    ok(GetPropW(Calendar, L"LiberNT.Dwm.SystemBackdropType") == NULL &&
           GetPropW(Calendar, L"LiberNT.Dwm.BackdropRegion") == NULL,
       "The calendar keeps the compositor material of the default theme over its Plasma dialog background\n");
    SendMessageW(Clock, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(2, 2));
    SendMessageW(Clock, WM_LBUTTONUP, 0, MAKELPARAM(2, 2));
    ok(!IsWindowVisible(Calendar), "The clock did not close the Plasma calendar\n");
}

static BOOL CALLBACK
FindQuickSettingsButton(HWND Window, LPARAM Param)
{
    WCHAR Class[64];

    if (GetClassNameW(Window, Class, _countof(Class)) && !lstrcmpW(Class, L"TrayQuickSettingsButton"))
    {
        *(HWND *)Param = Window;
        return FALSE;
    }
    return TRUE;
}

static UINT
CountInk(const ULONG *Bits, LONG Stride, LONG Left, LONG Top, LONG Right, LONG Bottom, ULONG Background)
{
    UINT Count = 0;

    for (LONG Y = Top; Bits && Y < Bottom; Y++)
    {
        for (LONG X = Left; X < Right; X++)
            Count += (Bits[Y * Stride + X] & 0xFFFFFF) != Background;
    }
    return Count;
}

static HWND g_ArrivalPage;
static RECT g_ArrivalList;
static UINT g_ArrivalInk;
static BOOL g_ArrivalSeen;

static LRESULT CALLBACK
ArrivalOwnerProc(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam)
{
    if (Message == WM_APP + 9 && LOWORD(lParam) == NIN_BALLOONSHOW && !g_ArrivalSeen)
    {
        RECT Rect;
        HBITMAP Bitmap;
        ULONG *Bits;

        g_ArrivalSeen = TRUE;
        GetClientRect(g_ArrivalPage, &Rect);
        Bits = PrintLauncher(g_ArrivalPage, &Rect, &Bitmap);
        g_ArrivalInk = CountInk(Bits, Rect.right, g_ArrivalList.left, g_ArrivalList.top, g_ArrivalList.right,
                                g_ArrivalList.bottom, 0x5030C0);
        if (Bitmap)
            DeleteObject(Bitmap);
        return 0;
    }
    return DefWindowProcW(Window, Message, wParam, lParam);
}

static VOID
TestPlasmaNotificationArrival(HWND Popup, UINT InkBefore, INT Left, INT Top, INT Right, INT Bottom)
{
    NOTIFYICONDATAW Data = { sizeof(Data) };
    WNDCLASSW Class = { 0 };
    HWND Owner;

    Class.lpfnWndProc = ArrivalOwnerProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = L"LntArrivalOwner";
    RegisterClassW(&Class);
    Owner = CreateWindowExW(0, L"LntArrivalOwner", L"lnttheme", 0, 0, 0, 0, 0, NULL, NULL, NULL, NULL);
    ok(Owner != NULL, "The notification owner could not be created\n");
    if (!Owner)
        return;
    g_ArrivalPage = Popup;
    SetRect(&g_ArrivalList, Left, Top, Right, Bottom);
    g_ArrivalInk = 0;
    g_ArrivalSeen = FALSE;
    Data.hWnd = Owner;
    Data.uID = 8;
    Data.uFlags = NIF_ICON | NIF_TIP | NIF_INFO | NIF_MESSAGE;
    Data.uCallbackMessage = WM_APP + 9;
    Data.hIcon = LoadIconW(NULL, (LPCWSTR)IDI_INFORMATION);
    lstrcpyW(Data.szTip, L"lnttheme");
    lstrcpyW(Data.szInfoTitle, L"Update ready");
    lstrcpyW(Data.szInfo, L"Restart to finish.");
    Data.dwInfoFlags = NIIF_INFO;
    ok(Shell_NotifyIconW(NIM_ADD, &Data), "The notification could not be sent\n");
    ok(g_ArrivalSeen, "The owner was not told synchronously that its balloon is shown\n");
    ok(g_ArrivalInk > InkBefore,
       "A notification that arrives while the page is open is not listed by the time its owner hears of it: "
       "%u pixels of ink at the top of the list, %u before\n",
       g_ArrivalInk, InkBefore);
    Shell_NotifyIconW(NIM_DELETE, &Data);
    DestroyWindow(Owner);
    UnregisterClassW(L"LntArrivalOwner", GetModuleHandleW(NULL));
}

static VOID
TestPlasmaNotifications(HWND Popup, INT DL, INT DT, INT RowH, INT DB, INT GridTop, INT CellW)
{
    NOTIFYICONDATAW Data = { sizeof(Data) };
    HWND Owner, Calendar, Clock;
    HBITMAP Bitmap;
    ULONG *Bits;
    RECT Rect;
    INT Dpi, Band = DT + RowH + DB, Header, ListTop, Tool;
    UINT HeadingRows = 0, Ink;
    HDC Screen = GetDC(NULL);

    Dpi = GetDeviceCaps(Screen, LOGPIXELSY);
    ReleaseDC(NULL, Screen);
    Header = MulDiv(22, Dpi, 96) + MulDiv(4, Dpi, 96);
    ListTop = Band + Header + MulDiv(8, Dpi, 96);
    Tool = MulDiv(22, Dpi, 96);
    Owner = CreateWindowExW(0, L"STATIC", L"lnttheme", 0, 0, 0, 0, 0, NULL, NULL, NULL, NULL);
    Data.hWnd = Owner;
    Data.uID = 7;
    Data.uFlags = NIF_ICON | NIF_TIP | NIF_INFO;
    Data.hIcon = LoadIconW(NULL, (LPCWSTR)IDI_INFORMATION);
    lstrcpyW(Data.szTip, L"lnttheme");
    lstrcpyW(Data.szInfoTitle, L"Backup finished");
    lstrcpyW(Data.szInfo, L"All files were copied.");
    Data.dwInfoFlags = NIIF_INFO;
    ok(Shell_NotifyIconW(NIM_ADD, &Data), "The notification could not be sent\n");

    SendMessageW(Popup, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(DL + 10, GridTop + 4));
    SendMessageW(Popup, WM_LBUTTONUP, 0, MAKELPARAM(DL + 10, GridTop + 4));
    Calendar = FindWindowW(L"TrayCalendar", NULL);
    Clock = FindWindowW(L"PlasmaDigitalClock", NULL);
    ok((!Calendar || !IsWindowVisible(Calendar)) && (!Clock || !IsWindowVisible(Clock)),
       "The Notifications item opened a calendar instead of its page\n");
    ok(IsWindowVisible(Popup), "The Notifications item closed the system tray instead of showing its page\n");
    if (!IsWindowVisible(Popup))
        goto Cleanup;
    GetClientRect(Popup, &Rect);
    Bits = PrintLauncher(Popup, &Rect, &Bitmap);
    for (LONG Y = 0; Bits && Y < Rect.bottom; Y++)
        HeadingRows += (Bits[Y * Rect.right + Rect.right - 1] & 0xFFFFFF) == 0x20C060;
    ok(HeadingRows == (UINT)(Band + Header),
       "%u rows show the Plasma heading, expected the title row and the do-not-disturb row, %d\n", HeadingRows,
       Band + Header);
    Ink = CountInk(Bits, Rect.right, MulDiv(8, Dpi, 96), ListTop, Rect.right - MulDiv(8, Dpi, 96) - MulDiv(30, Dpi, 96),
                   ListTop + MulDiv(30, Dpi, 96), 0x5030C0);
    ok(Ink > 0, "The notification is not listed at the top of the page\n");
    if (Bitmap)
        DeleteObject(Bitmap);

    SendMessageW(Popup, WM_LBUTTONDOWN, MK_LBUTTON,
                 MAKELPARAM(Rect.right - MulDiv(8, Dpi, 96) - MulDiv(15, Dpi, 96), ListTop + MulDiv(15, Dpi, 96)));
    SendMessageW(Popup, WM_LBUTTONUP, 0,
                 MAKELPARAM(Rect.right - MulDiv(8, Dpi, 96) - MulDiv(15, Dpi, 96), ListTop + MulDiv(15, Dpi, 96)));
    Bits = PrintLauncher(Popup, &Rect, &Bitmap);
    Ink = CountInk(Bits, Rect.right, MulDiv(8, Dpi, 96), ListTop, Rect.right - MulDiv(8, Dpi, 96) - MulDiv(30, Dpi, 96),
                   ListTop + MulDiv(30, Dpi, 96), 0x5030C0);
    ok(Bits && Ink == 0, "%u pixels of the closed notification are still drawn\n", Ink);
    if (Bitmap)
        DeleteObject(Bitmap);
    TestPlasmaNotificationArrival(Popup, Ink, MulDiv(8, Dpi, 96), ListTop,
                                  Rect.right - MulDiv(8, Dpi, 96) - MulDiv(30, Dpi, 96), ListTop + MulDiv(30, Dpi, 96));

    SendMessageW(Popup, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(DL + Tool / 2, DT + RowH / 2));
    SendMessageW(Popup, WM_LBUTTONUP, 0, MAKELPARAM(DL + Tool / 2, DT + RowH / 2));
    Bits = PrintLauncher(Popup, &Rect, &Bitmap);
    HeadingRows = 0;
    for (LONG Y = 0; Bits && Y < Rect.bottom; Y++)
        HeadingRows += (Bits[Y * Rect.right + Rect.right - 1] & 0xFFFFFF) == 0x20C060;
    ok(HeadingRows == (UINT)Band, "After Back %u rows show the Plasma heading, expected the title row, %d\n", HeadingRows,
       Band);
    ok(Bits && (Bits[(GridTop + 1) * Rect.right + DL + CellW - 2] & 0xFFFFFF) == 0xF0A0F0,
       "Back did not return to the item grid\n");
    if (Bitmap)
        DeleteObject(Bitmap);

Cleanup:
    Shell_NotifyIconW(NIM_DELETE, &Data);
    DestroyWindow(Owner);
}

static VOID
TestPlasmaAudio(HWND Popup, INT DL, INT DT, INT RowH, INT DB, INT GridTop, INT CellW, INT FontH)
{
    HWND Flyout;
    HBITMAP Bitmap;
    ULONG *Bits;
    RECT Rect;
    INT Band = DT + RowH + DB, Tool, Dpi;
    UINT HeadingRows = 0;
    HDC Screen = GetDC(NULL);

    Dpi = GetDeviceCaps(Screen, LOGPIXELSY);
    ReleaseDC(NULL, Screen);
    Tool = MulDiv(22, Dpi, 96);
    SendMessageW(Popup, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(DL + CellW + 10, GridTop + 4));
    SendMessageW(Popup, WM_LBUTTONUP, 0, MAKELPARAM(DL + CellW + 10, GridTop + 4));
    Flyout = FindWindowW(L"TrayVolumeFlyout", NULL);
    ok(!Flyout || !IsWindowVisible(Flyout), "The Audio Volume item opened the volume flyout instead of its page\n");
    ok(IsWindowVisible(Popup), "The Audio Volume item closed the system tray instead of showing its page\n");
    if (!IsWindowVisible(Popup))
        return;
    GetClientRect(Popup, &Rect);
    Bits = PrintLauncher(Popup, &Rect, &Bitmap);
    for (LONG Y = 0; Bits && Y < Rect.bottom; Y++)
        HeadingRows += (Bits[Y * Rect.right + Rect.right - 1] & 0xFFFFFF) == 0x20C060;
    ok(HeadingRows + 1 >= (UINT)(Band + FontH) && HeadingRows <= (UINT)(Band + FontH),
       "%u rows show the Plasma heading, expected the title row and the tab bar, %d\n", HeadingRows, Band + FontH);
    ok(Bits && (Bits[(Band + FontH / 2) * Rect.right + DL + 4] & 0xFFFFFF) == 0x10B0E0,
       "The Devices tab is not the current tab when the page opens\n");
    ok(Bits && (Bits[(Band + FontH / 2) * Rect.right + Rect.right - 8] & 0xFFFFFF) != 0x10B0E0,
       "The Applications tab is marked current when the page opens\n");
    if (Bitmap)
        DeleteObject(Bitmap);

    SendMessageW(Popup, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(Rect.right - 20, Band + FontH / 2));
    SendMessageW(Popup, WM_LBUTTONUP, 0, MAKELPARAM(Rect.right - 20, Band + FontH / 2));
    Bits = PrintLauncher(Popup, &Rect, &Bitmap);
    ok(Bits && (Bits[(Band + FontH / 2) * Rect.right + Rect.right - 8] & 0xFFFFFF) == 0x10B0E0 &&
           (Bits[(Band + FontH / 2) * Rect.right + DL + 4] & 0xFFFFFF) != 0x10B0E0,
       "Clicking the Applications tab did not make it current\n");
    if (Bitmap)
        DeleteObject(Bitmap);

    SendMessageW(Popup, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(DL + Tool / 2, DT + RowH / 2));
    SendMessageW(Popup, WM_LBUTTONUP, 0, MAKELPARAM(DL + Tool / 2, DT + RowH / 2));
    Bits = PrintLauncher(Popup, &Rect, &Bitmap);
    ok(Bits && (Bits[(GridTop + 1) * Rect.right + DL + 2 * CellW - 2] & 0xFFFFFF) == 0xF0A0F0 &&
           (Bits[(GridTop + 1) * Rect.right + DL + CellW - 2] & 0xFFFFFF) != 0xF0A0F0,
       "Back did not return from the Audio Volume page to the item grid with the Audio Volume item current\n");
    if (Bitmap)
        DeleteObject(Bitmap);
}

typedef DWORD(WINAPI *PFN_TEST_GET_OVERLAY)(GUID *);
typedef DWORD(WINAPI *PFN_TEST_GET_SCHEME)(HKEY, GUID **);
typedef LONG(WINAPI *PFN_TEST_POWER_INFO)(INT, PVOID, ULONG, PVOID, ULONG);

static INT
CurrentPowerMode(HMODULE PowrProf)
{
    static const GUID Balanced = { 0x381B4222, 0xF694, 0x41F0, { 0x96, 0x85, 0xFF, 0x5B, 0xB2, 0x60, 0xDF, 0x2E } };
    static const GUID Modes[3] = {
        { 0x961CC777, 0x2547, 0x4F9D, { 0x81, 0x74, 0x7D, 0x86, 0x18, 0x1B, 0x8A, 0x7A } },
        { 0 },
        { 0xDED574B5, 0x45A0, 0x4F42, { 0x87, 0x37, 0x46, 0x34, 0x5C, 0x09, 0xC2, 0x38 } }
    };
    PFN_TEST_GET_OVERLAY GetOverlay = (PFN_TEST_GET_OVERLAY)GetProcAddress(PowrProf, "PowerGetActualOverlayScheme");
    PFN_TEST_GET_SCHEME GetScheme = (PFN_TEST_GET_SCHEME)GetProcAddress(PowrProf, "PowerGetActiveScheme");
    GUID Overlay, *Scheme = NULL;
    BOOL IsBalanced;

    if (!GetOverlay || !GetScheme || GetScheme(NULL, &Scheme) != ERROR_SUCCESS || !Scheme)
        return -1;
    IsBalanced = IsEqualGUID(Scheme, &Balanced);
    LocalFree(Scheme);
    if (!IsBalanced || GetOverlay(&Overlay) != ERROR_SUCCESS)
        return -1;
    for (INT i = 0; i < 3; i++)
    {
        if (IsEqualGUID(&Overlay, &Modes[i]))
            return i;
    }
    return -1;
}

static ULONG
KeptOnState(HMODULE PowrProf)
{
    PFN_TEST_POWER_INFO Query = (PFN_TEST_POWER_INFO)GetProcAddress(PowrProf, "CallNtPowerInformation");
    ULONG State = 0;

    if (!Query || Query(SystemExecutionState, NULL, 0, &State, sizeof(State)) != 0)
        return 0;
    return State & (ES_SYSTEM_REQUIRED | ES_DISPLAY_REQUIRED);
}

static VOID
ClickClient(HWND Window, INT X, INT Y)
{
    POINT Point = { X, Y };

    ClientToScreen(Window, &Point);
    SetCursorPos(Point.x, Point.y);
    SendMessageW(Window, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(X, Y));
    SendMessageW(Window, WM_LBUTTONUP, 0, MAKELPARAM(X, Y));
}

static VOID
TestPlasmaPower(HWND Popup, INT DL, INT DT, INT RowH, INT DB, INT GridTop, INT CellW, INT CellH, INT FontH)
{
    HMODULE PowrProf = LoadLibraryW(L"powrprof.dll");
    HWND Flyout;
    HBITMAP Bitmap;
    ULONG *Bits, Before;
    RECT Rect;
    INT Band = DT + RowH + DB, Tool, Dpi, Mode, SliderLeft, SliderRight, SliderY, SwitchY;
    UINT HeadingRows = 0;
    HDC Screen = GetDC(NULL);

    Dpi = GetDeviceCaps(Screen, LOGPIXELSY);
    ReleaseDC(NULL, Screen);
    Tool = MulDiv(22, Dpi, 96);
    ok(PowrProf != NULL, "powrprof.dll could not be loaded\n");
    if (!PowrProf)
        return;
    Mode = CurrentPowerMode(PowrProf);
    SendMessageW(Popup, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(DL + 10, GridTop + 2 * CellH + 4));
    SendMessageW(Popup, WM_LBUTTONUP, 0, MAKELPARAM(DL + 10, GridTop + 2 * CellH + 4));
    Flyout = FindWindowW(L"TrayPowerFlyout", NULL);
    ok(!Flyout || !IsWindowVisible(Flyout), "The Power and Battery item opened the power flyout instead of its page\n");
    ok(IsWindowVisible(Popup), "The Power and Battery item closed the system tray instead of showing its page\n");
    if (!IsWindowVisible(Popup))
        goto Cleanup;
    GetClientRect(Popup, &Rect);
    Bits = PrintLauncher(Popup, &Rect, &Bitmap);
    for (LONG Y = 0; Bits && Y < Rect.bottom; Y++)
        HeadingRows += (Bits[Y * Rect.right + Rect.right - 1] & 0xFFFFFF) == 0x20C060;
    ok(HeadingRows == (UINT)Band, "%u rows show the Plasma heading, expected the title row only, %d\n", HeadingRows, Band);
    if (Bitmap)
        DeleteObject(Bitmap);
    if (Mode < 0)
    {
        skip("No power mode is active, the power profile slider is not shown\n");
        goto Back;
    }

    SliderLeft = MulDiv(6 + 32 + 18, Dpi, 96);
    SliderRight = Rect.right - MulDiv(6, Dpi, 96);
    SliderY = Band + MulDiv(6, Dpi, 96) + FontH + MulDiv(4, Dpi, 96) + MulDiv(10, Dpi, 96);
    ClickClient(Popup, SliderRight - 2, SliderY);
    ok(CurrentPowerMode(PowrProf) == 2, "The right end of the power profile slider set mode %d, not best performance\n",
       CurrentPowerMode(PowrProf));
    ClickClient(Popup, SliderLeft + 2, SliderY);
    ok(CurrentPowerMode(PowrProf) == 0, "The left end of the power profile slider set mode %d, not best power efficiency\n",
       CurrentPowerMode(PowrProf));
    ClickClient(Popup, SliderLeft + (SliderRight - SliderLeft) * Mode / 2 - (Mode - 1) * MulDiv(8, Dpi, 96), SliderY);
    ok(CurrentPowerMode(PowrProf) == Mode, "The power profile slider set mode %d, not the initial mode %d\n",
       CurrentPowerMode(PowrProf), Mode);

    SwitchY = Band + MulDiv(6 + 4 + 20 + 4 + 22 + 4 + 6, Dpi, 96) + FontH + MulDiv(6 + 5, Dpi, 96) + MulDiv(11, Dpi, 96);
    Before = KeptOnState(PowrProf);
    ClickClient(Popup, SliderLeft + MulDiv(10, Dpi, 96), SwitchY);
    ok(KeptOnState(PowrProf) == (ES_SYSTEM_REQUIRED | ES_DISPLAY_REQUIRED),
       "Blocking sleep left the kept-on state at 0x%lx\n", KeptOnState(PowrProf));
    ClickClient(Popup, SliderLeft + MulDiv(10, Dpi, 96), SwitchY);
    ok(KeptOnState(PowrProf) == Before, "Unblocking sleep left the kept-on state at 0x%lx, it was 0x%lx\n",
       KeptOnState(PowrProf), Before);

Back:
    SendMessageW(Popup, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(DL + Tool / 2, DT + RowH / 2));
    SendMessageW(Popup, WM_LBUTTONUP, 0, MAKELPARAM(DL + Tool / 2, DT + RowH / 2));
Cleanup:
    FreeLibrary(PowrProf);
}

typedef HANDLE(WINAPI *PFN_TEST_FIND_RADIO)(PVOID, HANDLE *);
typedef BOOL(WINAPI *PFN_TEST_RADIO_CLOSE)(HANDLE);

static BOOL
HasBluetoothRadio(VOID)
{
    HMODULE Module = LoadLibraryW(L"bluetoothapis.dll");
    PFN_TEST_FIND_RADIO FindFirst;
    PFN_TEST_RADIO_CLOSE FindClose2;
    DWORD Params = sizeof(DWORD);
    HANDLE Find, Radio = NULL;
    BOOL Found = FALSE;

    if (!Module)
        return FALSE;
    FindFirst = (PFN_TEST_FIND_RADIO)GetProcAddress(Module, "BluetoothFindFirstRadio");
    FindClose2 = (PFN_TEST_RADIO_CLOSE)GetProcAddress(Module, "BluetoothFindRadioClose");
    if (FindFirst && FindClose2 && (Find = FindFirst(&Params, &Radio)) != NULL)
    {
        Found = TRUE;
        FindClose2(Find);
        CloseHandle(Radio);
    }
    FreeLibrary(Module);
    return Found;
}

static VOID
TestPlasmaBluetooth(HWND Popup, INT DL, INT DT, INT RowH, INT DB, INT GridTop, INT CellH)
{
    HWND Flyout;
    HBITMAP Bitmap;
    ULONG *Bits;
    RECT Rect;
    INT Band = DT + RowH + DB, Tool, Dpi, Expected;
    UINT HeadingRows = 0;
    HDC Screen = GetDC(NULL);

    Dpi = GetDeviceCaps(Screen, LOGPIXELSY);
    ReleaseDC(NULL, Screen);
    Tool = MulDiv(22, Dpi, 96);
    Expected = Band + (HasBluetoothRadio() ? MulDiv(22 + 4, Dpi, 96) : 0);
    ClickClient(Popup, DL + 10, GridTop + CellH + 4);
    Flyout = FindWindowW(L"TrayBluetoothFlyout", NULL);
    ok(!Flyout || !IsWindowVisible(Flyout), "The Bluetooth item opened the Bluetooth flyout instead of its page\n");
    ok(IsWindowVisible(Popup), "The Bluetooth item closed the system tray instead of showing its page\n");
    if (!IsWindowVisible(Popup))
        return;
    GetClientRect(Popup, &Rect);
    Bits = PrintLauncher(Popup, &Rect, &Bitmap);
    for (LONG Y = 0; Bits && Y < Rect.bottom; Y++)
        HeadingRows += (Bits[Y * Rect.right + Rect.right - 1] & 0xFFFFFF) == 0x20C060;
    ok(HeadingRows == (UINT)Expected, "%u rows show the Plasma heading, expected %d for the adapters present\n",
       HeadingRows, Expected);
    if (Bitmap)
        DeleteObject(Bitmap);
    ClickClient(Popup, DL + Tool / 2, DT + RowH / 2);
}

static VOID
TestPlasmaNetworks(HWND Popup, INT DL, INT DT, INT RowH, INT DB, INT GridTop, INT CellW, INT CellH)
{
    GUITHREADINFO Info = { sizeof(Info) };
    HWND Flyout, Search;
    HBITMAP Bitmap;
    ULONG *Bits;
    RECT Rect;
    INT Band = DT + RowH + DB, Tool, Dpi, Expected;
    UINT HeadingRows = 0;
    HDC Screen = GetDC(NULL);

    Dpi = GetDeviceCaps(Screen, LOGPIXELSY);
    ReleaseDC(NULL, Screen);
    Tool = MulDiv(22, Dpi, 96);
    Expected = Band + MulDiv(30 + 4, Dpi, 96);
    ClickClient(Popup, DL + CellW + 10, GridTop + CellH + 4);
    Flyout = FindWindowW(L"TrayNetworkFlyout", NULL);
    ok(!Flyout || !IsWindowVisible(Flyout), "The Networks item opened the network flyout instead of its page\n");
    ok(IsWindowVisible(Popup), "The Networks item closed the system tray instead of showing its page\n");
    if (!IsWindowVisible(Popup))
        return;
    GetClientRect(Popup, &Rect);
    Bits = PrintLauncher(Popup, &Rect, &Bitmap);
    for (LONG Y = 0; Bits && Y < Rect.bottom; Y++)
        HeadingRows += (Bits[Y * Rect.right] & 0xFFFFFF) == 0x20C060;
    ok(HeadingRows == (UINT)Expected, "%u rows show the Plasma heading, expected the title row and the toolbar, %d\n",
       HeadingRows, Expected);
    if (Bitmap)
        DeleteObject(Bitmap);
    Search = FindWindowExW(Popup, NULL, L"Edit", NULL);
    ok(Search && IsWindowVisible(Search), "The Networks page has no search field\n");
    ok(GetGUIThreadInfo(GetWindowThreadProcessId(Popup, NULL), &Info) && Info.hwndFocus == Search,
       "The search field does not have the focus when the page opens, %p has it\n", Info.hwndFocus);
    ClickClient(Popup, DL + Tool / 2, DT + RowH / 2);
    ok(!Search || !IsWindow(Search), "The search field outlives the Networks page\n");
}

static VOID
TestPlasmaTrayMessages(HWND Tray, HWND Popup, INT DL, INT DT, INT RowH, INT DB, INT FontH)
{
    HWND Flyout;
    HBITMAP Bitmap;
    ULONG *Bits;
    RECT Rect;
    INT Band = DT + RowH + DB;

    SendMessageW(Tray, WM_USER + 270, 0, 0);
    Flyout = FindWindowW(L"TrayVolumeFlyout", NULL);
    ok(!Flyout || !IsWindowVisible(Flyout), "Under a Plasma style the volume icon opened the volume flyout\n");
    ok(IsWindowVisible(Popup), "Under a Plasma style the volume icon closed the system tray\n");
    GetClientRect(Popup, &Rect);
    Bits = PrintLauncher(Popup, &Rect, &Bitmap);
    ok(Bits && ((Bits[(Band + FontH / 2) * Rect.right + DL + 4] & 0xFFFFFF) == 0x10B0E0 ||
                (Bits[(Band + FontH / 2) * Rect.right + Rect.right - 8] & 0xFFFFFF) == 0x10B0E0),
       "The volume icon did not show the Audio Volume page\n");
    if (Bitmap)
        DeleteObject(Bitmap);
    SendMessageW(Tray, WM_USER + 271, 0, 0);
    Flyout = FindWindowW(L"TrayNetworkFlyout", NULL);
    ok(!Flyout || !IsWindowVisible(Flyout), "Under a Plasma style the network icon opened the network flyout\n");
    ok(IsWindowVisible(Popup) && FindWindowExW(Popup, NULL, L"Edit", NULL) != NULL,
       "The network icon did not switch the system tray to the Networks page\n");
}

static VOID
TestPlasmaTray(HWND Tray)
{
    static const INT DL = 2, DT = 4, DR = 0, DB = 4;
    NONCLIENTMETRICSW Metrics = { sizeof(Metrics) };
    HWND Button = NULL, Popup, Flyout;
    RECT Rect;
    HDC Screen;
    HFONT Font;
    HGDIOBJ OldFont;
    TEXTMETRICW Text;
    HBITMAP Bitmap;
    ULONG *Bits;
    INT Dpi, H, TitleH, Content, RowH, GridTop, CellW, CellH;
    UINT HeadingRows = 0;

    Screen = GetDC(NULL);
    Dpi = GetDeviceCaps(Screen, LOGPIXELSY);
    SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(Metrics), &Metrics, 0);
    Font = CreateFontIndirectW(&Metrics.lfMessageFont);
    OldFont = SelectObject(Screen, Font);
    GetTextMetricsW(Screen, &Text);
    H = Text.tmAscent + Text.tmDescent;
    SelectObject(Screen, OldFont);
    DeleteObject(Font);
    Metrics.lfMessageFont.lfHeight = MulDiv(Metrics.lfMessageFont.lfHeight, 135, 100);
    Font = CreateFontIndirectW(&Metrics.lfMessageFont);
    OldFont = SelectObject(Screen, Font);
    GetTextMetricsW(Screen, &Text);
    TitleH = Text.tmAscent + Text.tmDescent;
    SelectObject(Screen, OldFont);
    DeleteObject(Font);
    ReleaseDC(NULL, Screen);
    Content = 24 * MulDiv(18, Dpi, 96);
    RowH = max(max(MulDiv(18, Dpi, 96), MulDiv(22, Dpi, 96)), TitleH);
    GridTop = DT + RowH + DB + MulDiv(4, Dpi, 96);
    CellW = Content / 2;
    CellH = 2 * H + 2 * MulDiv(4, Dpi, 96);

    EnumChildWindows(Tray, FindQuickSettingsButton, (LPARAM)&Button);
    ok(Button != NULL, "The taskbar has no quick settings button\n");
    if (!Button)
        return;
    SetCursorPos(0, 0);
    AllowSetForegroundWindow(ASFW_ANY);
    SendMessageW(Button, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(2, 2));
    SendMessageW(Button, WM_LBUTTONUP, 0, MAKELPARAM(2, 2));
    Flyout = FindWindowW(L"TrayQuickSettingsFlyout", NULL);
    ok(!Flyout || !IsWindowVisible(Flyout), "Under a Plasma style the button opened the quick settings flyout\n");
    Popup = FindWindowW(L"PlasmaSystemTray", NULL);
    ok(Popup && IsWindowVisible(Popup), "Under a Plasma style the button did not open the Plasma system tray\n");
    if (!Popup || !IsWindowVisible(Popup))
        return;
    GetClientRect(Popup, &Rect);
    ok(Rect.right == Content + DL + DR && Rect.bottom == Content + DT + DB,
       "The system tray is %ldx%ld, expected 24 grid units plus the dialog margins, %dx%d\n", Rect.right, Rect.bottom,
       Content + DL + DR, Content + DT + DB);
    Bits = PrintLauncher(Popup, &Rect, &Bitmap);
    ok(Bits != NULL, "The system tray could not be printed\n");
    for (LONG Y = 0; Bits && Y < DT + RowH + DB; Y++)
        HeadingRows += (Bits[Y * Rect.right + Rect.right - 1] & 0xFFFFFF) == 0x20C060;
    ok(HeadingRows == (UINT)(DT + RowH + DB), "%u of the %d top rows show the Plasma heading\n", HeadingRows,
       DT + RowH + DB);
    ok(Bits && (Bits[(DT + RowH + DB) * Rect.right + Rect.right - 1] & 0xFFFFFF) != 0x20C060,
       "The Plasma heading reaches into the item grid\n");
    ok(Bits && (Bits[(GridTop + 1) * Rect.right + DL + CellW - 2] & 0xFFFFFF) == 0xF0A0F0,
       "The first item of the grid is not highlighted when the system tray opens\n");
    ok(Bits && (Bits[(GridTop + 1) * Rect.right + DL + 2 * CellW - 2] & 0xFFFFFF) == 0x5030C0,
       "The second item of the grid is highlighted when the system tray opens\n");
    ok(Bits && (Bits[(GridTop + CellH + 1) * Rect.right + DL + CellW - 2] & 0xFFFFFF) == 0x5030C0,
       "The grid rows are not %d pixels high\n", CellH);
    DeleteObject(Bitmap);
    ok(GetPropW(Popup, L"LiberNT.Dwm.SystemBackdropType") == NULL && GetPropW(Popup, L"LiberNT.Dwm.BackdropRegion") == NULL,
       "The system tray keeps the compositor material of the default theme over its Plasma dialog background\n");
    TestPlasmaNotifications(Popup, DL, DT, RowH, DB, GridTop, CellW);
    TestPlasmaAudio(Popup, DL, DT, RowH, DB, GridTop, CellW, H);
    TestPlasmaPower(Popup, DL, DT, RowH, DB, GridTop, CellW, CellH, H);
    TestPlasmaBluetooth(Popup, DL, DT, RowH, DB, GridTop, CellH);
    TestPlasmaNetworks(Popup, DL, DT, RowH, DB, GridTop, CellW, CellH);
    TestPlasmaTrayMessages(Tray, Popup, DL, DT, RowH, DB, H);
    SendMessageW(Button, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(2, 2));
    SendMessageW(Button, WM_LBUTTONUP, 0, MAKELPARAM(2, 2));
    ok(!IsWindowVisible(Popup), "The button did not close the system tray\n");
    SendMessageW(Button, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(2, 2));
    SendMessageW(Button, WM_LBUTTONUP, 0, MAKELPARAM(2, 2));
    ok(IsWindowVisible(Popup), "The button did not reopen the system tray it had just closed\n");
    SendMessageW(Button, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(2, 2));
    SendMessageW(Button, WM_LBUTTONUP, 0, MAKELPARAM(2, 2));
    ok(!IsWindowVisible(Popup), "The button did not close the reopened system tray\n");
}

static UINT g_ToastEvents[16][2];
static UINT g_cToastEvents;

static LRESULT CALLBACK
ToastOwnerProc(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam)
{
    if (Message == WM_APP + 7)
    {
        if (g_cToastEvents < _countof(g_ToastEvents))
        {
            g_ToastEvents[g_cToastEvents][0] = (UINT)wParam;
            g_ToastEvents[g_cToastEvents][1] = (UINT)lParam;
            g_cToastEvents++;
        }
        return 0;
    }
    return DefWindowProcW(Window, Message, wParam, lParam);
}

static BOOL
ToastSaw(UINT Id, UINT Event)
{
    for (UINT i = 0; i < g_cToastEvents; i++)
    {
        if (g_ToastEvents[i][0] == Id && g_ToastEvents[i][1] == Event)
            return TRUE;
    }
    return FALSE;
}

static HWND
FindToast(HWND Other)
{
    HWND Window = NULL;

    while ((Window = FindWindowExW(NULL, Window, L"PlasmaNotificationPopup", NULL)) != NULL)
    {
        if (Window != Other && IsWindowVisible(Window))
            return Window;
    }
    return NULL;
}

static BOOL CALLBACK
FindVisibleBalloon(HWND Window, LPARAM Param)
{
    WCHAR Class[64];
    DWORD Process = 0;

    GetWindowThreadProcessId(Window, &Process);
    if (IsWindowVisible(Window) && GetClassNameW(Window, Class, _countof(Class)) &&
        !lstrcmpW(Class, L"tooltips_class32") && (GetWindowLongW(Window, GWL_STYLE) & TTS_BALLOON))
    {
        *(HWND *)Param = Window;
        return FALSE;
    }
    return TRUE;
}

static UINT
ToastHeaderRows(HWND Toast, LONG Height)
{
    RECT Rect;
    HBITMAP Bitmap;
    ULONG *Bits;
    UINT Rows = 0;

    GetClientRect(Toast, &Rect);
    Bits = PrintLauncher(Toast, &Rect, &Bitmap);
    for (LONG Y = 0; Bits && Y < min(Height, Rect.bottom); Y++)
        Rows += (Bits[Y * Rect.right] & 0xFFFFFF) == 0x20C060;
    if (Bitmap)
        DeleteObject(Bitmap);
    return Rows;
}

static const char TranslucentDialog[] =
    "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"40\" height=\"40\">\n"
    "<rect id=\"center\" x=\"0\" y=\"4\" width=\"10\" height=\"6\" fill=\"#5030c0\" fill-opacity=\"0.5\"/>\n"
    "<rect id=\"top\" x=\"0\" y=\"0\" width=\"10\" height=\"4\" fill=\"#c0a030\"/>\n"
    "<rect id=\"left\" x=\"20\" y=\"0\" width=\"2\" height=\"6\" fill=\"#a030c0\"/>\n"
    "<rect id=\"bottom\" x=\"30\" y=\"0\" width=\"10\" height=\"4\" fill=\"#30a0c0\"/>\n"
    "<rect id=\"shadow-hint-top-margin\" x=\"0\" y=\"12\" width=\"1\" height=\"6\" fill-opacity=\"0\"/>\n"
    "<rect id=\"shadow-hint-bottom-margin\" x=\"2\" y=\"12\" width=\"1\" height=\"6\" fill-opacity=\"0\"/>\n"
    "<rect id=\"shadow-hint-left-margin\" x=\"0\" y=\"20\" width=\"6\" height=\"1\" fill-opacity=\"0\"/>\n"
    "<rect id=\"shadow-hint-right-margin\" x=\"0\" y=\"22\" width=\"6\" height=\"1\" fill-opacity=\"0\"/>\n"
    "<rect id=\"shadow-top\" x=\"10\" y=\"12\" width=\"4\" height=\"8\" fill-opacity=\"0.2\"/>\n"
    "<rect id=\"shadow-bottom\" x=\"16\" y=\"12\" width=\"4\" height=\"8\" fill-opacity=\"0.2\"/>\n"
    "<rect id=\"shadow-left\" x=\"10\" y=\"22\" width=\"8\" height=\"4\" fill-opacity=\"0.2\"/>\n"
    "<rect id=\"shadow-right\" x=\"20\" y=\"22\" width=\"8\" height=\"4\" fill-opacity=\"0.2\"/>\n"
    "<rect id=\"shadow-topleft\" x=\"0\" y=\"30\" width=\"8\" height=\"8\" fill-opacity=\"0.6\"/>\n"
    "<rect id=\"shadow-topright\" x=\"10\" y=\"30\" width=\"8\" height=\"8\" fill-opacity=\"0.6\"/>\n"
    "<rect id=\"shadow-bottomleft\" x=\"20\" y=\"30\" width=\"8\" height=\"8\" fill-opacity=\"0.6\"/>\n"
    "<rect id=\"shadow-bottomright\" x=\"30\" y=\"30\" width=\"8\" height=\"8\" fill-opacity=\"0.6\"/>\n"
    "</svg>\n";

static VOID
TranslucentDialogPaths(PWSTR Root, PWSTR Dialogs, PWSTR Path)
{
    ExpandEnvironmentStringsW(L"%LOCALAPPDATA%\\KDE\\plasma\\desktoptheme\\lnttest\\translucent", Root, MAX_PATH);
    wsprintfW(Dialogs, L"%s\\dialogs", Root);
    wsprintfW(Path, L"%s\\background.svg", Dialogs);
}

static VOID
InstallTranslucentDialog(VOID)
{
    WCHAR Root[MAX_PATH], Dialogs[MAX_PATH], Path[MAX_PATH];

    TranslucentDialogPaths(Root, Dialogs, Path);
    CreateDirectoryW(Root, NULL);
    CreateDirectoryW(Dialogs, NULL);
    ok(WriteFile2(Path, TranslucentDialog, sizeof(TranslucentDialog) - 1), "The translucent dialog could not be written\n");
}

static VOID
RemoveTranslucentDialog(VOID)
{
    WCHAR Root[MAX_PATH], Dialogs[MAX_PATH], Path[MAX_PATH];

    TranslucentDialogPaths(Root, Dialogs, Path);
    DeleteFileW(Path);
    RemoveDirectoryW(Dialogs);
    RemoveDirectoryW(Root);
}

static HWND
FindPlasmaShadow(HWND Popup, const RECT *Expected, PCSTR What)
{
    HWND Shadow = GetWindow(Popup, GW_HWNDNEXT);
    WCHAR Class[32] = L"";
    RECT Rect = { 0 };

    if (Shadow)
        GetClassNameW(Shadow, Class, _countof(Class));
    ok(Shadow && !lstrcmpW(Class, L"PlasmaShadow"), "The window right below the %s is %p of class '%ls', expected its shadow\n",
       What, Shadow, Class);
    if (!Shadow || lstrcmpW(Class, L"PlasmaShadow"))
        return NULL;
    ok(IsWindowVisible(Shadow), "The shadow of the %s is not shown with it\n", What);
    ok((GetWindowLongW(Shadow, GWL_EXSTYLE) & (WS_EX_LAYERED | WS_EX_TRANSPARENT)) == (WS_EX_LAYERED | WS_EX_TRANSPARENT),
       "The shadow of the %s does not let the mouse through\n", What);
    GetWindowRect(Shadow, &Rect);
    ok(EqualRect(&Rect, Expected), "The shadow of the %s covers (%ld,%ld)-(%ld,%ld), expected (%ld,%ld)-(%ld,%ld)\n", What,
       Rect.left, Rect.top, Rect.right, Rect.bottom, Expected->left, Expected->top, Expected->right, Expected->bottom);
    return Shadow;
}

static BOOL
PopupOnPanel(HWND Popup, HWND Tray)
{
    RECT Window, Panel;

    return GetWindowRect(Popup, &Window) && GetWindowRect(Tray, &Panel) && Window.bottom == Panel.top;
}

static BOOL
SetPopupAnimations(BOOL Animate)
{
    BOOL Previous = TRUE;

    ok(SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &Previous, 0),
       "The client area animation setting could not be read, error %lu\n", GetLastError());
    ok(SystemParametersInfoW(SPI_SETCLIENTAREAANIMATION, 0, (PVOID)(ULONG_PTR)Animate, 0),
       "The client area animation setting could not be changed, error %lu\n", GetLastError());
    return Previous;
}

typedef struct _SLIDE_GHOSTS
{
    HWND List[32];
    UINT Count;
    UINT New;
} SLIDE_GHOSTS;

static BOOL CALLBACK
CollectSlideGhost(HWND hwnd, LPARAM lParam)
{
    SLIDE_GHOSTS *Ghosts = (SLIDE_GHOSTS *)lParam;
    WCHAR Class[32];
    UINT i;

    if (!IsWindowVisible(hwnd) || !GetClassNameW(hwnd, Class, _countof(Class)) || wcscmp(Class, L"PlasmaSlideOut"))
        return TRUE;
    for (i = 0; i < Ghosts->Count && Ghosts->List[i] != hwnd; i++)
        ;
    if (i == Ghosts->Count)
    {
        Ghosts->New++;
        if (Ghosts->Count < _countof(Ghosts->List))
            Ghosts->List[Ghosts->Count++] = hwnd;
    }
    return TRUE;
}

static VOID
TestPopupWithoutAnimations(HWND Tray)
{
    HWND Button = NULL, Popup;
    SLIDE_GHOSTS Ghosts = { { NULL }, 0, 0 };
    BOOL Animate;

    EnumChildWindows(Tray, FindQuickSettingsButton, (LPARAM)&Button);
    if (!Button)
    {
        skip("The taskbar has no quick settings button\n");
        return;
    }
    Animate = SetPopupAnimations(FALSE);
    AllowSetForegroundWindow(ASFW_ANY);
    SendMessageW(Button, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(2, 2));
    SendMessageW(Button, WM_LBUTTONUP, 0, MAKELPARAM(2, 2));
    Popup = FindWindowW(L"PlasmaSystemTray", NULL);
    ok(Popup && IsWindowVisible(Popup), "The Plasma system tray did not open with the animations turned off\n");
    if (Popup && IsWindowVisible(Popup))
    {
        ok(PopupOnPanel(Popup, Tray), "The system tray did not open on the panel with the animations turned off\n");
        EnumWindows(CollectSlideGhost, (LPARAM)&Ghosts);
        Ghosts.New = 0;
        SendMessageW(Button, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(2, 2));
        SendMessageW(Button, WM_LBUTTONUP, 0, MAKELPARAM(2, 2));
        ok(!IsWindowVisible(Popup), "The button did not close the system tray\n");
        EnumWindows(CollectSlideGhost, (LPARAM)&Ghosts);
        ok(Ghosts.New == 0, "The system tray slid out with the animations turned off\n");
    }
    SetPopupAnimations(Animate);
}

static VOID
TestTrayPageTransition(HWND Tray)
{
    HMODULE Hold = LoadLibraryW(L"lnttheme_hold.dll");
    HOOKPROC HoldProc = Hold ? (HOOKPROC)GetProcAddress(Hold, "HoldMessagesHook") : NULL;
    HBITMAP Audio = NULL, Networks = NULL, Start = NULL;
    ULONG *AudioBits, *NetworksBits, *StartBits;
    LONG Same = 0, Changed = 0, Total = 0;
    HHOOK Hook = NULL;
    HWND Popup;
    BOOL Animate;
    RECT Rect;

    if (!HoldProc)
    {
        skip("The message hold hook lnttheme_hold.dll is missing\n");
        if (Hold)
            FreeLibrary(Hold);
        return;
    }
    Animate = SetPopupAnimations(FALSE);
    AllowSetForegroundWindow(ASFW_ANY);
    SendMessageW(Tray, WM_USER + 270, 0, 0);
    Popup = FindWindowW(L"PlasmaSystemTray", NULL);
    ok(Popup && IsWindowVisible(Popup), "The Plasma system tray did not open on its audio page\n");
    if (Popup && IsWindowVisible(Popup))
    {
        SetPropW(Popup, L"LiberNT.Test.HoldTimers", (HANDLE)1);
        Hook = SetWindowsHookExW(WH_GETMESSAGE, HoldProc, Hold, GetWindowThreadProcessId(Popup, NULL));
        ok(Hook != NULL, "The timers of the system tray could not be held, error %lu\n", GetLastError());
        GetClientRect(Popup, &Rect);
        SendMessageW(Tray, WM_USER + 271, 0, 0);
        NetworksBits = PrintLauncher(Popup, &Rect, &Networks);
        SendMessageW(Tray, WM_USER + 270, 0, 0);
        AudioBits = PrintLauncher(Popup, &Rect, &Audio);
        SetPopupAnimations(TRUE);
        SendMessageW(Tray, WM_USER + 271, 0, 0);
        StartBits = PrintLauncher(Popup, &Rect, &Start);
        ok(AudioBits && NetworksBits && StartBits, "The system tray pages could not be printed\n");
        for (LONG y = Rect.bottom / 4; AudioBits && NetworksBits && StartBits && y < Rect.bottom * 3 / 4; y++)
        {
            for (LONG x = 0; x < Rect.right; x++)
            {
                Total++;
                Same += StartBits[y * Rect.right + x] == AudioBits[y * Rect.right + x];
                Changed += NetworksBits[y * Rect.right + x] != AudioBits[y * Rect.right + x];
            }
        }
        ok(Changed > 0, "The networks page draws the same as the audio page\n");
        ok(Same == Total, "%ld of %ld pixels show the audio page when the networks page starts to come in\n", Same,
           Total);
        if (Hook)
            UnhookWindowsHookEx(Hook);
        RemovePropW(Popup, L"LiberNT.Test.HoldTimers");
        SendMessageW(Tray, WM_USER + 271, 0, 0);
        ok(!IsWindowVisible(Popup), "The networks icon did not close the system tray on its networks page\n");
    }
    if (Audio)
        DeleteObject(Audio);
    if (Networks)
        DeleteObject(Networks);
    if (Start)
        DeleteObject(Start);
    SetPopupAnimations(Animate);
    FreeLibrary(Hold);
}

static VOID
TestTraySearchRepaint(HWND Tray)
{
    HMODULE Hold = LoadLibraryW(L"lnttheme_hold.dll");
    HOOKPROC HoldProc = Hold ? (HOOKPROC)GetProcAddress(Hold, "HoldMessagesHook") : NULL;
    HHOOK Hook = NULL;
    HWND Popup, Search = NULL;
    BOOL Animate;

    if (!HoldProc)
    {
        skip("The message hold hook lnttheme_hold.dll is missing\n");
        if (Hold)
            FreeLibrary(Hold);
        return;
    }
    Animate = SetPopupAnimations(FALSE);
    AllowSetForegroundWindow(ASFW_ANY);
    SendMessageW(Tray, WM_USER + 271, 0, 0);
    Popup = FindWindowW(L"PlasmaSystemTray", NULL);
    ok(Popup && IsWindowVisible(Popup), "The Plasma system tray did not open on its networks page\n");
    if (Popup)
        Search = FindWindowExW(Popup, NULL, L"Edit", NULL);
    ok(Search && IsWindowVisible(Search), "The networks page of the system tray has no search field\n");
    if (Search && IsWindowVisible(Search))
    {
        SetPropW(Popup, L"LiberNT.Test.HoldTimers", (HANDLE)1);
        SetPropW(Popup, L"LiberNT.Test.HoldPaint", (HANDLE)1);
        SetPropW(Search, L"LiberNT.Test.HoldTimers", (HANDLE)1);
        SetPropW(Search, L"LiberNT.Test.HoldPaint", (HANDLE)1);
        Hook = SetWindowsHookExW(WH_GETMESSAGE, HoldProc, Hold, GetWindowThreadProcessId(Popup, NULL));
        ok(Hook != NULL, "The timers and paints of the system tray could not be held, error %lu\n", GetLastError());
        RedrawWindow(Search, NULL, NULL, RDW_INVALIDATE | RDW_UPDATENOW);
        ok(!GetUpdateRect(Search, NULL, FALSE), "Repainting the search field of the networks page invalidated it again\n");
        ok(GetUpdateRect(Popup, NULL, FALSE),
           "Repainting the search field of the networks page did not make the system tray present it\n");
        RedrawWindow(Popup, NULL, NULL, RDW_VALIDATE | RDW_NOCHILDREN);
        InvalidateRect(Popup, NULL, FALSE);
        ok(!GetUpdateRect(Search, NULL, FALSE),
           "Invalidating the system tray invalidated the search field of its networks page\n");
        if (Hook)
            UnhookWindowsHookEx(Hook);
        RemovePropW(Search, L"LiberNT.Test.HoldPaint");
        RemovePropW(Search, L"LiberNT.Test.HoldTimers");
        RemovePropW(Popup, L"LiberNT.Test.HoldPaint");
        RemovePropW(Popup, L"LiberNT.Test.HoldTimers");
    }
    if (Popup && IsWindowVisible(Popup))
    {
        SendMessageW(Tray, WM_USER + 271, 0, 0);
        ok(!IsWindowVisible(Popup), "The networks icon did not close the system tray on its networks page\n");
    }
    SetPopupAnimations(Animate);
    FreeLibrary(Hold);
}

#define TNWM_GETPANELROW (WM_USER + 0x7607)
#define TRAYICON_APP 0
#define TRAYICON_VOLUME 2

static HWND g_TrayEventPopup, g_TrayEventSearch;
static BOOL g_TrayPopupHidden, g_TraySearchGone;

static VOID CALLBACK
TrayPageEvent(HWINEVENTHOOK Hook, DWORD Event, HWND hwnd, LONG idObject, LONG idChild, DWORD Thread, DWORD Time)
{
    if (idObject != OBJID_WINDOW)
        return;
    if (Event == EVENT_OBJECT_HIDE && hwnd == g_TrayEventPopup)
        g_TrayPopupHidden = TRUE;
    if ((Event == EVENT_OBJECT_DESTROY || Event == EVENT_OBJECT_HIDE) && hwnd == g_TrayEventSearch)
        g_TraySearchGone = TRUE;
}

static BOOL
GetVolumeIconRect(RECT *Rect)
{
    NOTIFYICONIDENTIFIER Icon = { sizeof(Icon) };

    Icon.hWnd = FindWindowW(L"SystemTray_Main", NULL);
    Icon.uID = WM_APP + 0x4CB;
    return Icon.hWnd && SUCCEEDED(Shell_NotifyIconGetRect(&Icon, Rect));
}

static VOID
TestTrayIconClickSwitchesPage(HWND Tray)
{
    INPUT Input[2];
    HWINEVENTHOOK Hook;
    DWORD Pid = 0;
    UINT_PTR Guard;
    BOOL Animate;
    RECT Rect;
    MSG Msg;

    if (!GetVolumeIconRect(&Rect))
    {
        skip("The volume icon is not on the panel\n");
        return;
    }
    Animate = SetPopupAnimations(FALSE);
    AllowSetForegroundWindow(ASFW_ANY);
    SendMessageW(Tray, WM_USER + 271, 0, 0);
    g_TrayEventPopup = FindWindowW(L"PlasmaSystemTray", NULL);
    g_TrayEventSearch = g_TrayEventPopup ? FindWindowExW(g_TrayEventPopup, NULL, L"Edit", NULL) : NULL;
    ok(g_TrayEventPopup && IsWindowVisible(g_TrayEventPopup), "The Plasma system tray did not open on its networks page\n");
    ok(g_TrayEventSearch != NULL, "The networks page of the system tray has no search field\n");
    if (g_TrayEventSearch)
    {
        g_TrayPopupHidden = g_TraySearchGone = FALSE;
        GetWindowThreadProcessId(Tray, &Pid);
        Hook = SetWinEventHook(EVENT_OBJECT_DESTROY, EVENT_OBJECT_HIDE, NULL, TrayPageEvent, Pid, 0,
                               WINEVENT_OUTOFCONTEXT);
        ok(Hook != NULL, "The window events of explorer could not be watched, error %lu\n", GetLastError());
        ZeroMemory(Input, sizeof(Input));
        Input[0].type = Input[1].type = INPUT_MOUSE;
        Input[0].mi.dwFlags = MOUSEEVENTF_LEFTDOWN;
        Input[1].mi.dwFlags = MOUSEEVENTF_LEFTUP;
        SetCursorPos((Rect.left + Rect.right) / 2, (Rect.top + Rect.bottom) / 2);
        ok(SendInput(2, Input, sizeof(INPUT)) == 2, "The click on the volume icon could not be sent\n");
        Guard = SetTimer(NULL, 0, 10000, NULL);
        while (Hook && !g_TrayPopupHidden && !g_TraySearchGone && GetMessageW(&Msg, NULL, 0, 0))
        {
            if (Msg.message == WM_TIMER && Msg.wParam == Guard)
                break;
            DispatchMessageW(&Msg);
        }
        KillTimer(NULL, Guard);
        if (Hook)
            UnhookWinEvent(Hook);
        SetCursorPos(0, 0);
        ok(!g_TrayPopupHidden && IsWindowVisible(g_TrayEventPopup),
           "Clicking the volume icon closed the system tray instead of switching it to its audio page\n");
        ok(g_TraySearchGone, "The system tray stayed on its networks page when the volume icon was clicked\n");
    }
    if (g_TrayEventPopup && IsWindowVisible(g_TrayEventPopup))
    {
        SendMessageW(Tray, WM_USER + 270, 0, 0);
        ok(!IsWindowVisible(g_TrayEventPopup), "The volume icon did not close the system tray on its audio page\n");
    }
    SetPopupAnimations(Animate);
}

static VOID
TestTrayPanelRows(HWND Tray)
{
    NOTIFYICONDATAW Data = { sizeof(Data) };
    NOTIFYICONIDENTIFIER Icon = { sizeof(Icon) };
    HWND Notify = FindWindowExW(Tray, NULL, L"TrayNotifyWnd", NULL);
    HWND Pager = Notify ? FindWindowExW(Notify, NULL, L"SysPager", NULL) : NULL;
    HWND Owner;
    LONG Before, After, Expected;
    RECT Volume, Rect, Panel;
    BOOL bShown, bHorizontal;

    ok(Pager != NULL, "The taskbar has no notification icons\n");
    if (!Pager || !GetVolumeIconRect(&Volume))
    {
        skip("The volume icon is not on the panel\n");
        return;
    }
    GetWindowRect(Tray, &Panel);
    bHorizontal = Panel.right - Panel.left >= Panel.bottom - Panel.top;
    ok(SendMessageW(Pager, TNWM_GETPANELROW, TRAYICON_APP, 0) == -1,
       "Application icons report a row of the system tray applets\n");
    Before = (LONG)SendMessageW(Pager, TNWM_GETPANELROW, TRAYICON_VOLUME, 0);
    ok(Before >= 0, "The volume icon on the panel has no row, got %ld\n", Before);
    Owner = CreateWindowExW(0, L"STATIC", L"", 0, 0, 0, 0, 0, NULL, NULL, NULL, NULL);
    Data.hWnd = Owner;
    Data.uID = 1;
    Data.uFlags = NIF_ICON | NIF_TIP;
    Data.hIcon = LoadIconW(NULL, (LPCWSTR)IDI_APPLICATION);
    lstrcpyW(Data.szTip, L"Row test");
    ok(Shell_NotifyIconW(NIM_ADD, &Data), "The test icon could not be added\n");
    Icon.hWnd = Owner;
    Icon.uID = 1;
    bShown = SUCCEEDED(Shell_NotifyIconGetRect(&Icon, &Rect));
    GetVolumeIconRect(&Volume);
    Expected = Before + (bShown && (bHorizontal ? Rect.left < Volume.left : Rect.top < Volume.top));
    After = (LONG)SendMessageW(Pager, TNWM_GETPANELROW, TRAYICON_VOLUME, 0);
    ok(After == Expected, "The volume icon is on row %ld with a test icon %s it, expected %ld\n", After,
       !bShown ? "hidden from the panel next to" : (bHorizontal ? Rect.left < Volume.left : Rect.top < Volume.top) ? "before" : "after",
       Expected);
    Shell_NotifyIconW(NIM_DELETE, &Data);
    ok(SendMessageW(Pager, TNWM_GETPANELROW, TRAYICON_VOLUME, 0) == Before,
       "The volume icon did not go back to row %ld once the test icon was removed\n", Before);
    DestroyWindow(Owner);
}

static VOID
TestToastShadow(HWND Toast, LONG Dpi)
{
    LONG Margin = MulDiv(6, Dpi, 96), Tile = MulDiv(8, Dpi, 96), W, H;
    RECT Window, Expected, Rect;
    HWND Shadow, Hit;
    HBITMAP Bitmap;
    ULONG *Bits;
    POINT Pt;

    GetWindowRect(Toast, &Window);
    Expected = Window;
    InflateRect(&Expected, Margin, Margin);
    Shadow = FindPlasmaShadow(Toast, &Expected, "notification pop-up");
    if (!Shadow)
        return;
    GetClientRect(Shadow, &Rect);
    W = Rect.right;
    H = Rect.bottom;
    Bits = PrintLauncher(Shadow, &Rect, &Bitmap);
    ok(Bits != NULL, "The shadow of the notification pop-up could not be printed\n");
    if (Bits)
    {
        const struct
        {
            LONG X, Y;
            ULONG Alpha;
            PCSTR Name;
        } Checks[] = {
            { 0, 0, 153, "top left corner" },
            { W - 1, 0, 153, "top right corner" },
            { 0, H - 1, 153, "bottom left corner" },
            { W - 1, H - 1, 153, "bottom right corner" },
            { W / 2, 0, 51, "top side" },
            { W / 2, H - 1, 51, "bottom side" },
            { 0, H / 2, 51, "left side" },
            { W - 1, H / 2, 51, "right side" },
            { Tile - 1, H / 2, 51, "inner edge of the left side" },
            { Tile, H / 2, 0, "window area next to the left side" },
            { W / 2, H / 2, 0, "centre under the window" },
        };

        for (UINT i = 0; i < _countof(Checks); i++)
        {
            ULONG Pixel = Bits[Checks[i].Y * W + Checks[i].X];

            ok((Pixel & 0xFFFFFF) == 0 && labs((LONG)(Pixel >> 24) - (LONG)Checks[i].Alpha) <= 1,
               "The %s of the shadow at (%ld,%ld) is %08lx, expected black at alpha %lu\n", Checks[i].Name, Checks[i].X,
               Checks[i].Y, Pixel, Checks[i].Alpha);
        }
    }
    if (Bitmap)
        DeleteObject(Bitmap);
    Pt.x = Window.left - Margin / 2;
    Pt.y = (Window.top + Window.bottom) / 2;
    Hit = WindowFromPoint(Pt);
    ok(Hit != Shadow && Hit != Toast, "A click on the shadow at (%ld,%ld) went to %p\n", Pt.x, Pt.y, Hit);
}

static UINT
CountTranslucentBackground(const ULONG *Bits, LONG Width, LONG Height)
{
    UINT Count = 0;

    for (LONG i = 0; Bits && i < Width * Height; i++)
    {
        ULONG Pixel = Bits[i];

        Count += (Pixel >> 24) >= 127 && (Pixel >> 24) <= 128 && labs((LONG)((Pixel >> 16) & 0xFF) - 0x28) <= 1 &&
                 labs((LONG)((Pixel >> 8) & 0xFF) - 0x18) <= 1 && labs((LONG)(Pixel & 0xFF) - 0x60) <= 1;
    }
    return Count;
}

static VOID
TestPlasmaToastTranslucent(VOID)
{
    NOTIFYICONDATAW Data = { sizeof(Data) };
    HWND Owner, Toast;
    RECT Rect;
    HDC Screen;
    HBITMAP Bitmap;
    ULONG *Bits, Pixel, Opaque = 0;
    LONG X, Y, Gap, Dpi;

    Screen = GetDC(NULL);
    Dpi = GetDeviceCaps(Screen, LOGPIXELSY);
    Gap = MulDiv(30, Dpi, 96) + 1;
    ReleaseDC(NULL, Screen);
    InstallTranslucentDialog();

    Owner = CreateWindowExW(0, L"STATIC", L"lnttheme", 0, 0, 0, 0, 0, NULL, NULL, NULL, NULL);
    Data.hWnd = Owner;
    Data.uID = 21;
    Data.uFlags = NIF_ICON | NIF_TIP | NIF_INFO;
    Data.hIcon = LoadIconW(NULL, (LPCWSTR)IDI_APPLICATION);
    lstrcpyW(Data.szTip, L"lnttheme");
    lstrcpyW(Data.szInfoTitle, L"Backup finished");
    lstrcpyW(Data.szInfo, L"All files were copied.");
    ok(Shell_NotifyIconW(NIM_ADD, &Data), "The notification could not be sent\n");
    Toast = FindToast(NULL);
    ok(Toast != NULL, "No Plasma notification pop-up opened under the translucent style\n");
    if (Toast)
    {
        ok((GetWindowLongW(Toast, GWL_EXSTYLE) & WS_EX_LAYERED) != 0,
           "The pop-up is not a layered window that carries its own alpha\n");
        ok(GetPropW(Toast, L"LiberNT.Dwm.BackgroundEffect") == (HANDLE)1,
           "The pop-up does not ask the compositor to blur behind it\n");
        GetClientRect(Toast, &Rect);
        Bits = PrintLauncher(Toast, &Rect, &Bitmap);
        Pixel = Bits ? Bits[Gap * Rect.right + Rect.right - 3] : 0;
        ok((Pixel >> 24) >= 127 && (Pixel >> 24) <= 128 && labs((LONG)((Pixel >> 16) & 0xFF) - 0x28) <= 1 &&
           labs((LONG)((Pixel >> 8) & 0xFF) - 0x18) <= 1 && labs((LONG)(Pixel & 0xFF) - 0x60) <= 1,
           "The dialog centre of the %ldx%ld pop-up is %08lx, expected the half transparent premultiplied 80281860\n",
           Rect.right, Rect.bottom, Pixel);
        for (Y = Gap + 2; Bits && Y < Rect.bottom - 4; Y++)
        {
            for (X = 2; X < Rect.right - 20; X++)
                Opaque += (Bits[Y * Rect.right + X] >> 24) == 255;
        }
        ok(Opaque > 0, "The text is not drawn opaque over the translucent dialog\n");
        if (Bitmap)
            DeleteObject(Bitmap);
        TestToastShadow(Toast, Dpi);
    }
    Shell_NotifyIconW(NIM_DELETE, &Data);
    DestroyWindow(Owner);
    RemoveTranslucentDialog();
}

static VOID
ClickClock(HWND Clock)
{
    AllowSetForegroundWindow(ASFW_ANY);
    SendMessageW(Clock, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(2, 2));
    SendMessageW(Clock, WM_LBUTTONUP, 0, MAKELPARAM(2, 2));
}

static VOID
TestCalendarReopen(HWND Tray)
{
    HWND Clock = NULL, Calendar;

    EnumChildWindows(Tray, FindClock, (LPARAM)&Clock);
    if (!Clock)
    {
        skip("The taskbar has no clock\n");
        return;
    }
    ClickClock(Clock);
    Calendar = FindWindowW(L"PlasmaDigitalClock", NULL);
    ok(Calendar && IsWindowVisible(Calendar), "The clock did not open the Plasma calendar right after closing it\n");
    if (!Calendar || !IsWindowVisible(Calendar))
        return;
    ClickClock(Clock);
    ok(!IsWindowVisible(Calendar), "The clock did not close the Plasma calendar\n");
    ClickClock(Clock);
    ok(IsWindowVisible(Calendar), "The clock did not reopen the calendar it had just closed\n");
    ClickClock(Clock);
    ok(!IsWindowVisible(Calendar), "The clock did not close the reopened calendar\n");
}

static VOID
TestCalendarTranslucent(HWND Tray)
{
    HWND Clock = NULL, Calendar, Shadow;
    RECT Rect, Window, Expected;
    HDC Screen;
    LONG Margin;
    HBITMAP Bitmap;
    ULONG *Bits;
    UINT Translucent, Opaque = 0;

    EnumChildWindows(Tray, FindClock, (LPARAM)&Clock);
    if (!Clock)
    {
        skip("The taskbar has no clock\n");
        return;
    }
    InstallTranslucentDialog();
    ClickClock(Clock);
    Calendar = FindWindowW(L"PlasmaDigitalClock", NULL);
    ok(Calendar && IsWindowVisible(Calendar), "The Plasma calendar did not open under the translucent style\n");
    if (Calendar && IsWindowVisible(Calendar))
    {
        ok(GetPropW(Calendar, L"LiberNT.Dwm.BackgroundEffect") == (HANDLE)1,
           "The calendar does not ask the compositor to blur behind it\n");
        GetClientRect(Calendar, &Rect);
        Bits = PrintLauncher(Calendar, &Rect, &Bitmap);
        Translucent = CountTranslucentBackground(Bits, Rect.right, Rect.bottom);
        for (LONG i = 0; Bits && i < Rect.right * Rect.bottom; i++)
            Opaque += (Bits[i] >> 24) == 255;
        ok(Translucent > (UINT)Rect.right,
           "%u pixels of the %ldx%ld calendar show the half transparent premultiplied dialog centre 80281860\n",
           Translucent, Rect.right, Rect.bottom);
        ok(Opaque > 0, "Nothing is drawn opaque over the translucent calendar\n");
        if (Bitmap)
            DeleteObject(Bitmap);
        GetWindowRect(Calendar, &Window);
        Screen = GetDC(NULL);
        Margin = MulDiv(6, GetDeviceCaps(Screen, LOGPIXELSY), 96);
        ReleaseDC(NULL, Screen);
        SetRect(&Expected, Window.left - (Window.left > 0 ? Margin : 0), Window.top - Margin,
                Window.right + (Window.right < GetSystemMetrics(SM_CXSCREEN) ? Margin : 0), Window.bottom);
        Shadow = FindPlasmaShadow(Calendar, &Expected, "calendar");
        ClickClock(Clock);
        ok(!IsWindowVisible(Calendar), "The clock did not close the translucent calendar\n");
        ok(!Shadow || !IsWindowVisible(Shadow), "The shadow of the calendar stayed on screen after it closed\n");
    }
    RemoveTranslucentDialog();
}

static VOID
TestPlasmaTrayTranslucent(HWND Tray)
{
    HWND Button = NULL, Popup, Edit;
    RECT Rect, Field;
    HBITMAP Bitmap;
    ULONG *Bits;
    UINT Translucent, Opaque = 0, Area = 0, FieldOpaque = 0;
    BOOL Animate;

    EnumChildWindows(Tray, FindQuickSettingsButton, (LPARAM)&Button);
    if (!Button)
    {
        skip("The taskbar has no quick settings button\n");
        return;
    }
    InstallTranslucentDialog();
    Animate = SetPopupAnimations(FALSE);
    AllowSetForegroundWindow(ASFW_ANY);
    SendMessageW(Button, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(2, 2));
    SendMessageW(Button, WM_LBUTTONUP, 0, MAKELPARAM(2, 2));
    Popup = FindWindowW(L"PlasmaSystemTray", NULL);
    ok(Popup && IsWindowVisible(Popup), "The Plasma system tray did not open under the translucent style\n");
    if (Popup && IsWindowVisible(Popup))
    {
        RECT Window, Expected, Moved;
        HDC Screen = GetDC(NULL);
        LONG Margin = MulDiv(6, GetDeviceCaps(Screen, LOGPIXELSY), 96);

        ReleaseDC(NULL, Screen);
        GetWindowRect(Popup, &Window);
        SetRect(&Expected, Window.left - (Window.left > 0 ? Margin : 0), Window.top - Margin,
                Window.right + (Window.right < GetSystemMetrics(SM_CXSCREEN) ? Margin : 0), Window.bottom);
        if (FindPlasmaShadow(Popup, &Expected, "system tray"))
        {
            SetWindowPos(Popup, Tray, Window.left, Window.top - 40, 0, 0, SWP_NOSIZE | SWP_NOACTIVATE);
            SendMessageW(Popup, WM_NULL, 0, 0);
            Moved = Expected;
            OffsetRect(&Moved, 0, -40);
            FindPlasmaShadow(Popup, &Moved, "system tray moved off the panel");
            RedrawWindow(Popup, NULL, NULL, RDW_INVALIDATE | RDW_UPDATENOW);
            ok(PopupOnPanel(Popup, Tray), "The system tray did not present itself back on the panel\n");
            FindPlasmaShadow(Popup, &Expected, "system tray presented back on the panel");
        }
    }
    if (Popup && IsWindowVisible(Popup))
    {
        ok(GetPropW(Popup, L"LiberNT.Dwm.BackgroundEffect") == (HANDLE)1,
           "The system tray does not ask the compositor to blur behind it\n");
        GetClientRect(Popup, &Rect);
        Bits = PrintLauncher(Popup, &Rect, &Bitmap);
        Translucent = CountTranslucentBackground(Bits, Rect.right, Rect.bottom);
        for (LONG i = 0; Bits && i < Rect.right * Rect.bottom; i++)
            Opaque += (Bits[i] >> 24) == 255;
        ok(Translucent > (UINT)Rect.right,
           "%u pixels of the %ldx%ld system tray show the half transparent premultiplied dialog centre 80281860\n",
           Translucent, Rect.right, Rect.bottom);
        ok(Opaque > 0, "Nothing is drawn opaque over the translucent system tray\n");
        if (Bitmap)
            DeleteObject(Bitmap);

        SendMessageW(Tray, WM_USER + 271, 0, 0);
        Edit = FindWindowExW(Popup, NULL, L"Edit", NULL);
        ok(Edit && IsWindowVisible(Edit), "The Networks page of the translucent system tray has no search field\n");
        if (Edit && IsWindowVisible(Edit))
        {
            GetWindowRect(Edit, &Field);
            MapWindowPoints(NULL, Popup, (LPPOINT)&Field, 2);
            Bits = PrintLauncher(Popup, &Rect, &Bitmap);
            for (LONG Y = max(Field.top, 0); Bits && Y < min(Field.bottom, Rect.bottom); Y++)
            {
                for (LONG X = max(Field.left, 0); X < min(Field.right, Rect.right); X++)
                {
                    Area++;
                    FieldOpaque += (Bits[Y * Rect.right + X] >> 24) == 255;
                }
            }
            ok(Area > 0 && FieldOpaque == Area,
               "%u of the %u pixels of the search field are drawn opaque into the translucent system tray\n",
               FieldOpaque, Area);
            if (Bitmap)
                DeleteObject(Bitmap);
        }
        SendMessageW(Button, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(2, 2));
        SendMessageW(Button, WM_LBUTTONUP, 0, MAKELPARAM(2, 2));
        ok(!IsWindowVisible(Popup), "The button did not close the translucent system tray\n");
    }
    SetPopupAnimations(Animate);
    RemoveTranslucentDialog();
}

static VOID
TestKickoffTranslucent(HWND Tray)
{
    HWND Menu, Edit;
    RECT Rect, Field;
    HBITMAP Bitmap;
    ULONG *Bits, Back;
    UINT Translucent, Area = 0, FieldOpaque = 0, Ink = 0;

    InstallTranslucentDialog();
    AllowSetForegroundWindow(ASFW_ANY);
    SendMessageW(Tray, WM_USER + 260, 0, 0);
    Menu = FindWindowW(L"PlasmaKickoff", NULL);
    ok(Menu && IsWindowVisible(Menu), "The Kickoff launcher did not open under the translucent style\n");
    if (Menu && IsWindowVisible(Menu))
    {
        ok(GetPropW(Menu, L"LiberNT.Dwm.BackgroundEffect") == (HANDLE)1,
           "The launcher does not ask the compositor to blur behind it\n");
        GetClientRect(Menu, &Rect);
        Bits = PrintLauncher(Menu, &Rect, &Bitmap);
        Translucent = CountTranslucentBackground(Bits, Rect.right, Rect.bottom);
        ok(Translucent > (UINT)Rect.right,
           "%u pixels of the %ldx%ld launcher show the half transparent premultiplied dialog centre 80281860\n",
           Translucent, Rect.right, Rect.bottom);
        Edit = FindWindowExW(Menu, NULL, L"Edit", NULL);
        ok(Edit && IsWindowVisible(Edit), "The translucent launcher has no search field\n");
        if (Bits && Edit && IsWindowVisible(Edit))
        {
            GetWindowRect(Edit, &Field);
            MapWindowPoints(NULL, Menu, (LPPOINT)&Field, 2);
            IntersectRect(&Field, &Field, &Rect);
            Back = Bits[(Field.bottom - 1) * Rect.right + Field.right - 1];
            for (LONG Y = Field.top; Y < Field.bottom; Y++)
            {
                for (LONG X = Field.left; X < Field.right; X++)
                {
                    Area++;
                    FieldOpaque += (Bits[Y * Rect.right + X] >> 24) == 255;
                    Ink += Bits[Y * Rect.right + X] != Back;
                }
            }
            ok(Area > 0 && FieldOpaque == Area,
               "%u of the %u pixels of the search field are drawn opaque into the translucent launcher\n",
               FieldOpaque, Area);
            ok(Ink > 2 * (UINT)(Field.bottom - Field.top),
               "Only %u pixels of the empty search field of the translucent launcher differ from its background\n", Ink);
        }
        if (Bitmap)
            DeleteObject(Bitmap);
        SendMessageW(Tray, WM_USER + 260, 0, 0);
        ok(!IsWindowVisible(Menu), "The Start button did not close the translucent launcher\n");
    }
    RemoveTranslucentDialog();
}

static VOID
TestPlasmaToast(VOID)
{
    static const INT DL = 2, DT = 4, DR = 0, DB = 4;
    WNDCLASSW Class = { 0 };
    NOTIFYICONDATAW First = { sizeof(First) }, Second;
    NONCLIENTMETRICSW Metrics = { sizeof(Metrics) };
    HWND Owner, ToastA, ToastB, Balloon = NULL;
    RECT Work, RectA, RectB, Rect;
    HDC Screen;
    HFONT Font;
    HGDIOBJ OldFont;
    TEXTMETRICW Text;
    HBITMAP Bitmap;
    ULONG *Bits;
    INT Dpi, NormalH, SummaryH, W, HA, HB, Grid;

    Screen = GetDC(NULL);
    Dpi = GetDeviceCaps(Screen, LOGPIXELSY);
    SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(Metrics), &Metrics, 0);
    Font = CreateFontIndirectW(&Metrics.lfMessageFont);
    OldFont = SelectObject(Screen, Font);
    GetTextMetricsW(Screen, &Text);
    NormalH = Text.tmAscent + Text.tmDescent;
    SelectObject(Screen, OldFont);
    DeleteObject(Font);
    Metrics.lfMessageFont.lfHeight = MulDiv(Metrics.lfMessageFont.lfHeight, 110, 100);
    Metrics.lfMessageFont.lfWeight = FW_SEMIBOLD;
    Font = CreateFontIndirectW(&Metrics.lfMessageFont);
    OldFont = SelectObject(Screen, Font);
    GetTextMetricsW(Screen, &Text);
    SummaryH = Text.tmAscent + Text.tmDescent;
    SelectObject(Screen, OldFont);
    DeleteObject(Font);
    ReleaseDC(NULL, Screen);
    Grid = MulDiv(18, Dpi, 96);
    W = 18 * Grid + DL + DR;
    HA = MulDiv(30, Dpi, 96) + MulDiv(4, Dpi, 96) + SummaryH + NormalH + DT + DB;
    HB = MulDiv(30, Dpi, 96) + max(MulDiv(4, Dpi, 96) + SummaryH + NormalH, MulDiv(52, Dpi, 96)) + DT + DB;
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &Work, 0);

    Class.lpfnWndProc = ToastOwnerProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = L"LntToastOwner";
    RegisterClassW(&Class);
    Owner = CreateWindowExW(0, L"LntToastOwner", L"lnttheme", 0, 0, 0, 0, 0, NULL, NULL, NULL, NULL);
    ok(Owner != NULL, "The notification owner could not be created\n");
    if (!Owner)
        return;
    g_cToastEvents = 0;
    First.hWnd = Owner;
    First.uID = 11;
    First.uFlags = NIF_ICON | NIF_TIP | NIF_INFO | NIF_MESSAGE;
    First.uCallbackMessage = WM_APP + 7;
    First.hIcon = LoadIconW(NULL, (LPCWSTR)IDI_APPLICATION);
    lstrcpyW(First.szTip, L"lnttheme");
    lstrcpyW(First.szInfoTitle, L"Backup finished");
    lstrcpyW(First.szInfo, L"All files were copied.");
    First.dwInfoFlags = NIIF_NONE;
    Second = First;
    Second.uID = 12;
    lstrcpyW(Second.szInfoTitle, L"Update ready");
    lstrcpyW(Second.szInfo, L"Restart to finish.");
    Second.dwInfoFlags = NIIF_INFO;

    ok(Shell_NotifyIconW(NIM_ADD, &First), "The first notification could not be sent\n");
    ToastA = FindToast(NULL);
    ok(ToastA != NULL, "Under a Plasma style a balloon does not open a Plasma notification pop-up\n");
    EnumWindows(FindVisibleBalloon, (LPARAM)&Balloon);
    ok(Balloon == NULL, "Under a Plasma style a balloon still shows the tooltip balloon\n");
    ok(ToastSaw(11, NIN_BALLOONSHOW), "The owner was not told that its balloon is shown\n");
    if (!ToastA)
        goto Cleanup;
    GetWindowRect(ToastA, &RectA);
    ok(RectA.right - RectA.left == W && RectA.bottom - RectA.top == HA,
       "The pop-up is %ldx%ld, expected 18 grid units plus the dialog margins by the header, summary and body, %dx%d\n",
       RectA.right - RectA.left, RectA.bottom - RectA.top, W, HA);
    ok(RectA.right == Work.right - 2 * Grid && RectA.bottom == Work.bottom - 2 * Grid,
       "The pop-up ends at (%ld, %ld), expected two grid units inside the work area, (%ld, %ld)\n", RectA.right,
       RectA.bottom, Work.right - 2 * Grid, Work.bottom - 2 * Grid);
    ok(ToastHeaderRows(ToastA, HA) == (UINT)MulDiv(28, Dpi, 96),
       "%u rows of the left column show the heading, expected the 30 pixel header less the 2 pixel countdown bar\n",
       ToastHeaderRows(ToastA, HA));
    GetClientRect(ToastA, &Rect);
    Bits = PrintLauncher(ToastA, &Rect, &Bitmap);
    ok(CountInk(Bits, Rect.right, DL, MulDiv(34, Dpi, 96), DL + 18 * Grid, MulDiv(34, Dpi, 96) + SummaryH, 0x5030C0) > 0,
       "The summary is not drawn under the header\n");
    ok(CountInk(Bits, Rect.right, DL, MulDiv(34, Dpi, 96) + SummaryH, DL + 18 * Grid - Grid,
                MulDiv(34, Dpi, 96) + SummaryH + NormalH, 0x5030C0) > 0,
       "The body is not drawn under the summary\n");
    if (Bitmap)
        DeleteObject(Bitmap);

    ok(Shell_NotifyIconW(NIM_ADD, &Second), "The second notification could not be sent\n");
    ToastB = FindToast(ToastA);
    ok(ToastB != NULL && IsWindowVisible(ToastA), "A second balloon does not open a second pop-up next to the first\n");
    if (!ToastB)
        goto Cleanup;
    GetWindowRect(ToastB, &RectB);
    ok(RectB.bottom - RectB.top == HB && RectB.right == RectA.right && RectB.bottom == RectA.top - Grid,
       "The second pop-up is at (%ld, %ld)-(%ld, %ld), expected %d high and one grid unit above the first\n",
       RectB.left, RectB.top, RectB.right, RectB.bottom, HB);
    GetClientRect(ToastB, &Rect);
    Bits = PrintLauncher(ToastB, &Rect, &Bitmap);
    ok(CountInk(Bits, Rect.right, DL + 18 * Grid - MulDiv(48, Dpi, 96), MulDiv(34, Dpi, 96), DL + 18 * Grid,
                MulDiv(82, Dpi, 96), 0x5030C0) > 0,
       "An information balloon shows no 48 pixel icon in the pop-up\n");
    if (Bitmap)
        DeleteObject(Bitmap);

    SetCursorPos((RectB.left + RectB.right) / 2, (RectB.top + RectB.bottom) / 2);
    SendMessageW(ToastB, WM_MOUSEMOVE, 0, MAKELPARAM(W / 2, HB / 2));
    ok(ToastHeaderRows(ToastB, HB) == (UINT)MulDiv(30, Dpi, 96),
       "The countdown bar is still drawn while the pointer is over the pop-up: %u heading rows instead of %d\n",
       ToastHeaderRows(ToastB, HB), MulDiv(30, Dpi, 96));
    SetCursorPos(0, 0);
    SendMessageW(ToastB, WM_MOUSELEAVE, 0, 0);
    ok(ToastHeaderRows(ToastB, HB) == (UINT)MulDiv(28, Dpi, 96),
       "The countdown bar does not come back when the pointer leaves the pop-up\n");

    SendMessageW(ToastA, WM_LBUTTONDOWN, MK_LBUTTON,
                 MAKELPARAM(DL + 18 * Grid + MulDiv(4, Dpi, 96) - MulDiv(15, Dpi, 96), MulDiv(15, Dpi, 96)));
    SendMessageW(ToastA, WM_LBUTTONUP, 0,
                 MAKELPARAM(DL + 18 * Grid + MulDiv(4, Dpi, 96) - MulDiv(15, Dpi, 96), MulDiv(15, Dpi, 96)));
    ok(!IsWindow(ToastA) || !IsWindowVisible(ToastA), "The close button does not close the pop-up\n");
    ok(ToastSaw(11, NIN_BALLOONTIMEOUT), "Closing the pop-up does not tell the owner that the balloon was dismissed\n");
    ok(!ToastSaw(11, NIN_BALLOONUSERCLICK), "The close button reports a click on the balloon\n");
    SendMessageW(ToastB, WM_TIMER, 3, 0);
    GetWindowRect(ToastB, &RectB);
    ok(RectB.right == Work.right - 2 * Grid && RectB.bottom == Work.bottom - 2 * Grid,
       "After the first pop-up closed the second ends at (%ld, %ld), expected the first position (%ld, %ld)\n",
       RectB.right, RectB.bottom, Work.right - 2 * Grid, Work.bottom - 2 * Grid);

    SendMessageW(ToastB, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(W / 2, HB - MulDiv(10, Dpi, 96)));
    SendMessageW(ToastB, WM_LBUTTONUP, 0, MAKELPARAM(W / 2, HB - MulDiv(10, Dpi, 96)));
    ok(!IsWindow(ToastB) || !IsWindowVisible(ToastB), "A click on the pop-up does not close it\n");
    ok(ToastSaw(12, NIN_BALLOONUSERCLICK), "A click on the pop-up is not reported to the owner\n");

    ok(Shell_NotifyIconW(NIM_MODIFY, &First), "The first notification could not be sent again\n");
    ToastA = FindToast(NULL);
    ok(ToastA != NULL, "A new balloon on the same icon does not open a pop-up\n");
    Shell_NotifyIconW(NIM_DELETE, &First);
    ok(!ToastA || !IsWindow(ToastA) || !IsWindowVisible(ToastA), "Removing the icon leaves its pop-up open\n");
    ok(ToastSaw(11, NIN_BALLOONHIDE), "Removing the icon does not tell the owner that its balloon is hidden\n");

Cleanup:
    Shell_NotifyIconW(NIM_DELETE, &First);
    Shell_NotifyIconW(NIM_DELETE, &Second);
    DestroyWindow(Owner);
    UnregisterClassW(L"LntToastOwner", GetModuleHandleW(NULL));
}

static VOID
TestTaskbar(VOID)
{
    WCHAR Root[MAX_PATH], Path[MAX_PATH], Previous[MAX_PATH] = L"";
    DWORD PreviousSize = sizeof(Previous);
    BOOL HadPrevious, Animate;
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
    wsprintfW(Path, L"%s\\dialogs", Root);
    CreateDirectoryW(Path, NULL);
    wsprintfW(Path, L"%s\\dialogs\\background.svg", Root);
    ok(WriteFile2(Path, DialogBackground, sizeof(DialogBackground) - 1), "The dialog image could not be written\n");
    wsprintfW(Path, L"%s\\widgets\\plasmoidheading.svg", Root);
    ok(WriteFile2(Path, HeadingImage, sizeof(HeadingImage) - 1), "The heading image could not be written\n");
    wsprintfW(Path, L"%s\\widgets\\line.svg", Root);
    ok(WriteFile2(Path, LineImage, sizeof(LineImage) - 1), "The line image could not be written\n");
    wsprintfW(Path, L"%s\\widgets\\tabbar.svg", Root);
    ok(WriteFile2(Path, TabBarImage, sizeof(TabBarImage) - 1), "The tab bar image could not be written\n");
    wsprintfW(Path, L"%s\\widgets\\lineedit.svg", Root);
    ok(WriteFile2(Path, LineEditImage, sizeof(LineEditImage) - 1), "The line edit image could not be written\n");
    wsprintfW(Path, L"%s\\widgets\\scrollbar.svg", Root);
    ok(WriteFile2(Path, ScrollBarImage, sizeof(ScrollBarImage) - 1), "The scroll bar image could not be written\n");
    wsprintfW(Path, L"%s\\widgets\\viewitem.svg", Root);
    ok(WriteFile2(Path, ViewItemImage, sizeof(ViewItemImage) - 1), "The view item image could not be written\n");
    wsprintfW(Path, L"%s\\widgets\\button.svg", Root);
    ok(WriteFile2(Path, ButtonImage, sizeof(ButtonImage) - 1), "The button image could not be written\n");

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
    TestKickoff(Tray);
    TestCalendarFrame(Tray);
    Animate = SetPopupAnimations(FALSE);
    TestPlasmaTray(Tray);
    SetPopupAnimations(Animate);
    TestCalendarReopen(Tray);
    TestPopupWithoutAnimations(Tray);
    TestTrayPageTransition(Tray);
    TestTraySearchRepaint(Tray);
    TestTrayIconClickSwitchesPage(Tray);
    TestTrayPanelRows(Tray);
    TestCalendarTranslucent(Tray);
    TestPlasmaTrayTranslucent(Tray);
    TestKickoffTranslucent(Tray);
    TestPlasmaToast();
    TestPlasmaToastTranslucent();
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

static VOID
RenderBreezeParts(PCWSTR Output)
{
    HANDLE File = CreateFileW(Output, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    HTHEME Theme = OpenThemeData(NULL, L"BUTTON");
    HDC Memory = CreateCompatibleDC(NULL);
    DWORD Written;

    if (File == INVALID_HANDLE_VALUE || !Theme || !Memory)
        ExitProcess(1);
    for (UINT Case = 0; Case < _countof(BreezeReferences); Case++)
    {
        HTHEME CaseTheme = OpenThemeData(NULL, BreezeReferences[Case].ClassName);
        BITMAPINFO Info;
        ULONG *Bits = NULL;
        HBITMAP Bitmap;
        HGDIOBJ Old;
        RECT Rect = { 0, 0, BreezeReferences[Case].Width, BreezeReferences[Case].Height };

        ZeroMemory(&Info, sizeof(Info));
        Info.bmiHeader.biSize = sizeof(Info.bmiHeader);
        Info.bmiHeader.biWidth = Rect.right;
        Info.bmiHeader.biHeight = -Rect.bottom;
        Info.bmiHeader.biPlanes = 1;
        Info.bmiHeader.biBitCount = 32;
        Bitmap = CreateDIBSection(Memory, &Info, DIB_RGB_COLORS, (PVOID *)&Bits, NULL, 0);
        if (!Bitmap || !Bits)
            ExitProcess(1);
        Old = SelectObject(Memory, Bitmap);
        if (CaseTheme)
            DrawThemeBackground(CaseTheme, Memory, BreezeReferences[Case].PartId, BreezeReferences[Case].StateId, &Rect,
                                NULL);
        GdiFlush();
        WriteFile(File, Bits, Rect.right * Rect.bottom * sizeof(ULONG), &Written, NULL);
        SelectObject(Memory, Old);
        DeleteObject(Bitmap);
        if (CaseTheme)
            CloseThemeData(CaseTheme);
    }
    {
        SIZE Size = { 0, 0 };
        COLORREF Colors[3] = { 0, 0, 0 };

        GetThemePartSize(Theme, NULL, BP_CHECKBOX, CBS_UNCHECKEDNORMAL, NULL, TS_TRUE, &Size);
        WriteFile(File, &Size, sizeof(Size), &Written, NULL);
        GetThemePartSize(Theme, NULL, BP_RADIOBUTTON, RBS_CHECKEDHOT, NULL, TS_DRAW, &Size);
        WriteFile(File, &Size, sizeof(Size), &Written, NULL);
        GetThemeColor(Theme, BP_PUSHBUTTON, PBS_NORMAL, TMT_TEXTCOLOR, &Colors[0]);
        GetThemeColor(Theme, BP_PUSHBUTTON, PBS_DISABLED, TMT_TEXTCOLOR, &Colors[1]);
        GetThemeColor(Theme, BP_CHECKBOX, CBS_CHECKEDNORMAL, TMT_TEXTCOLOR, &Colors[2]);
        WriteFile(File, Colors, sizeof(Colors), &Written, NULL);
    }
    {
        HTHEME Window = OpenThemeData(NULL, L"WINDOW");
        COLORREF Caption[2] = { 0, 0 };
        ULONG Pixels[2] = { 0xDEADBEEF, 0xDEADBEEF };
        BITMAPINFO Info;
        ULONG *Bits = NULL;
        HBITMAP Bitmap;
        HGDIOBJ Old;
        RECT Rect = { 0, 0, 100, 30 };

        ZeroMemory(&Info, sizeof(Info));
        Info.bmiHeader.biSize = sizeof(Info.bmiHeader);
        Info.bmiHeader.biWidth = 100;
        Info.bmiHeader.biHeight = -30;
        Info.bmiHeader.biPlanes = 1;
        Info.bmiHeader.biBitCount = 32;
        Bitmap = CreateDIBSection(Memory, &Info, DIB_RGB_COLORS, (PVOID *)&Bits, NULL, 0);
        if (Window && Bitmap && Bits)
        {
            Old = SelectObject(Memory, Bitmap);
            GetThemeColor(Window, WP_CAPTION, CS_ACTIVE, TMT_TEXTCOLOR, &Caption[0]);
            GetThemeColor(Window, WP_CAPTION, CS_INACTIVE, TMT_TEXTCOLOR, &Caption[1]);
            DrawThemeBackground(Window, Memory, WP_CAPTION, CS_ACTIVE, &Rect, NULL);
            GdiFlush();
            Pixels[0] = Bits[15 * 100 + 50];
            Pixels[1] = Bits[0];
            SelectObject(Memory, Old);
        }
        {
            typedef BOOL(WINAPI * PFN_DWM_BUTTON)(HDC, const RECT *, UINT, ULONG, BOOL, BOOL);
            PFN_DWM_BUTTON pDwmButton =
                (PFN_DWM_BUTTON)GetProcAddress(GetModuleHandleW(L"uxtheme.dll"), "ThemeDwmDrawCaptionButton");
            RECT Button = { 0, 0, 46, 30 };

            if (pDwmButton && Bitmap && Bits)
            {
                Old = SelectObject(Memory, Bitmap);
                ZeroMemory(Bits, 100 * 30 * sizeof(ULONG));
                pDwmButton(Memory, &Button, 0, 0, TRUE, FALSE);
                GdiFlush();
                SelectObject(Memory, Old);
            }
        }
        WriteFile(File, Caption, sizeof(Caption), &Written, NULL);
        WriteFile(File, Pixels, sizeof(Pixels), &Written, NULL);
        if (Bits)
            WriteFile(File, &Bits[13 * 100 + 21], sizeof(ULONG), &Written, NULL);
        {
            typedef BOOL(WINAPI * PFN_DWM_OUTLINE)(BOOL, COLORREF *);
            PFN_DWM_OUTLINE pOutline =
                (PFN_DWM_OUTLINE)GetProcAddress(GetModuleHandleW(L"uxtheme.dll"), "ThemeDwmGetFrameOutline");
            COLORREF Outline[2] = { CLR_INVALID, CLR_INVALID };

            if (!pOutline || !pOutline(TRUE, &Outline[0]) || !pOutline(FALSE, &Outline[1]))
                Outline[0] = Outline[1] = CLR_INVALID;
            WriteFile(File, Outline, sizeof(Outline), &Written, NULL);
        }
        if (Bitmap)
            DeleteObject(Bitmap);
        if (Window)
            CloseThemeData(Window);
    }
    CloseThemeData(Theme);
    DeleteDC(Memory);
    CloseHandle(File);
}

static ULONG
DrawDwmCloseStroke(VOID)
{
    typedef BOOL(WINAPI * PFN_DWM_BUTTON)(HDC, const RECT *, UINT, ULONG, BOOL, BOOL);
    PFN_DWM_BUTTON pDwmButton =
        (PFN_DWM_BUTTON)GetProcAddress(LoadLibraryW(L"uxtheme.dll"), "ThemeDwmDrawCaptionButton");
    RECT Button = { 0, 0, 46, 30 };
    BITMAPINFO Info;
    ULONG *Bits = NULL, Result = 0xDEADBEEF;
    HDC Memory = CreateCompatibleDC(NULL);
    HBITMAP Bitmap;
    HGDIOBJ Old;

    ZeroMemory(&Info, sizeof(Info));
    Info.bmiHeader.biSize = sizeof(Info.bmiHeader);
    Info.bmiHeader.biWidth = 46;
    Info.bmiHeader.biHeight = -30;
    Info.bmiHeader.biPlanes = 1;
    Info.bmiHeader.biBitCount = 32;
    Bitmap = CreateDIBSection(Memory, &Info, DIB_RGB_COLORS, (PVOID *)&Bits, NULL, 0);
    if (pDwmButton && Bitmap && Bits)
    {
        Old = SelectObject(Memory, Bitmap);
        pDwmButton(Memory, &Button, 0, 0, TRUE, FALSE);
        GdiFlush();
        Result = Bits[13 * 46 + 21];
        SelectObject(Memory, Old);
    }
    if (Bitmap)
        DeleteObject(Bitmap);
    DeleteDC(Memory);
    return Result;
}

static ULONG
CompareInactiveCloseButton(VOID)
{
    typedef HRESULT(WINAPI * PFN_OPEN)(HLNTWIDGETSTYLE *);
    typedef VOID(WINAPI * PFN_CLOSE)(HLNTWIDGETSTYLE);
    typedef HRESULT(WINAPI * PFN_DRAW)(HLNTWIDGETSTYLE, HDC, const LNT_MSSTYLES_PART *, const RECT *, const RECT *);
    HMODULE Engine = LoadLibraryW(L"lnttheme.dll");
    PFN_OPEN pOpen = Engine ? (PFN_OPEN)GetProcAddress(Engine, "LntThemeOpenActiveWidgetStyle") : NULL;
    PFN_CLOSE pClose = Engine ? (PFN_CLOSE)GetProcAddress(Engine, "LntThemeCloseWidgetStyle") : NULL;
    PFN_DRAW pDraw = Engine ? (PFN_DRAW)GetProcAddress(Engine, "LntThemeDrawWidgetPart") : NULL;
    LNT_MSSTYLES_PART Part = { NULL, L"WINDOW", NULL, NULL, WP_CLOSEBUTTON, 5, GetDpiForSystem() };
    RECT Rect = { 0, 0, 46, 30 };
    HLNTWIDGETSTYLE Style = NULL;
    HTHEME Theme = OpenThemeData(NULL, L"WINDOW");
    BITMAPINFO Info;
    HBITMAP Bitmaps[2] = { NULL, NULL };
    ULONG *Bits[2] = { NULL, NULL }, Mismatch = MAXDWORD;
    HDC Memory = CreateCompatibleDC(NULL);
    HGDIOBJ Old;

    ZeroMemory(&Info, sizeof(Info));
    Info.bmiHeader.biSize = sizeof(Info.bmiHeader);
    Info.bmiHeader.biWidth = 46;
    Info.bmiHeader.biHeight = -30;
    Info.bmiHeader.biPlanes = 1;
    Info.bmiHeader.biBitCount = 32;
    for (UINT i = 0; i < 2; i++)
        Bitmaps[i] = CreateDIBSection(Memory, &Info, DIB_RGB_COLORS, (PVOID *)&Bits[i], NULL, 0);
    if (Theme && pOpen && pClose && pDraw && Bits[0] && Bits[1] && pOpen(&Style) == S_OK)
    {
        for (UINT i = 0; i < 46 * 30; i++)
            Bits[0][i] = Bits[1][i] = 0x00F0F0F0;
        Old = SelectObject(Memory, Bitmaps[0]);
        DrawThemeBackground(Theme, Memory, WP_CLOSEBUTTON, 5, &Rect, NULL);
        SelectObject(Memory, Bitmaps[1]);
        pDraw(Style, Memory, &Part, &Rect, NULL);
        GdiFlush();
        SelectObject(Memory, Old);
        Mismatch = 0;
        for (UINT i = 0; i < 46 * 30; i++)
            Mismatch += (Bits[0][i] & 0x00FFFFFF) != (Bits[1][i] & 0x00FFFFFF);
    }
    if (Style)
        pClose(Style);
    for (UINT i = 0; i < 2; i++)
    {
        if (Bitmaps[i])
            DeleteObject(Bitmaps[i]);
    }
    if (Theme)
        CloseThemeData(Theme);
    DeleteDC(Memory);
    return Mismatch;
}

static VOID
RenderSelectionChange(PCWSTR Output)
{
    HANDLE File = CreateFileW(Output, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    ULONG Strokes[3];
    DWORD Written;
    HKEY Key;

    if (File == INVALID_HANDLE_VALUE)
        ExitProcess(1);
    Strokes[0] = DrawDwmCloseStroke();
    if (RegCreateKeyExW(HKEY_CURRENT_USER, LNT_THEME_KEY, 0, NULL, 0, KEY_SET_VALUE, NULL, &Key, NULL) == ERROR_SUCCESS)
    {
        RegSetValueExW(Key, LNT_THEME_VALUE_WIDGETSTYLE, 0, REG_SZ, (const BYTE *)L"Breeze", sizeof(L"Breeze"));
        RegCloseKey(Key);
    }
    Strokes[1] = DrawDwmCloseStroke();
    Strokes[2] = CompareInactiveCloseButton();
    WriteFile(File, Strokes, sizeof(Strokes), &Written, NULL);
    CloseHandle(File);
}

typedef HRESULT(WINAPI *PFN_TEST_COMPOSITION)(BOOL *);

static VOID
RenderBreezeCaption(PCWSTR Output)
{
    static const MAT2 Identity = { { 0, 1 }, { 0, 0 }, { 0, 0 }, { 0, 1 } };
    NONCLIENTMETRICSW Metrics = { sizeof(Metrics) };
    TITLEBARINFOEX Info = { sizeof(Info) };
    WINDOWINFO Window = { sizeof(Window) };
    HANDLE File = CreateFileW(Output, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    HMODULE DwmApi = LoadLibraryW(L"dwmapi.dll");
    PFN_TEST_COMPOSITION pComposition = DwmApi ? (PFN_TEST_COMPOSITION)GetProcAddress(DwmApi, "DwmIsCompositionEnabled") : NULL;
    BOOL Composited = FALSE;
    GLYPHMETRICS Glyph;
    HDC Dc = GetDC(NULL);
    HFONT Font;
    HGDIOBJ Old;
    HWND Wnd;
    HKEY Key;
    char Line[256];
    DWORD Written;
    INT Dpi = GetDeviceCaps(Dc, LOGPIXELSY), Grid, Small, Button, Gap, Right, Top;

    if (File == INVALID_HANDLE_VALUE)
        ExitProcess(1);
    if (RegCreateKeyExW(HKEY_CURRENT_USER, LNT_THEME_KEY, 0, NULL, 0, KEY_SET_VALUE, NULL, &Key, NULL) == ERROR_SUCCESS)
    {
        RegSetValueExW(Key, LNT_THEME_VALUE_WIDGETSTYLE, 0, REG_SZ, (const BYTE *)L"Breeze", sizeof(L"Breeze"));
        RegCloseKey(Key);
    }
    SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(Metrics), &Metrics, 0);
    Metrics.lfCaptionFont.lfHeight = MulDiv(Metrics.lfCaptionFont.lfHeight, 96, Dpi);
    Font = CreateFontIndirectW(&Metrics.lfCaptionFont);
    Old = SelectObject(Dc, Font);
    GetGlyphOutlineW(Dc, L'M', GGO_METRICS, &Glyph, 0, NULL, &Identity);
    SelectObject(Dc, Old);
    DeleteObject(Font);
    ReleaseDC(NULL, Dc);
    Grid = (INT)Glyph.gmBlackBoxY + ((INT)Glyph.gmBlackBoxY % 2);
    Small = Grid / 4 > 2 ? Grid / 4 : 2;
    Button = MulDiv(2 * Grid, Dpi, 96);
    Gap = MulDiv(2 * Small, Dpi, 96);
    if (pComposition)
        pComposition(&Composited);
    Wnd = CreateWindowExW(0, L"STATIC", L"Breeze caption", WS_OVERLAPPEDWINDOW, 40, 40, 420, 240, NULL, NULL, NULL, NULL);
    ShowWindow(Wnd, SW_SHOWNOACTIVATE);
    UpdateWindow(Wnd);
    GetWindowInfo(Wnd, &Window);
    SendMessageW(Wnd, WM_GETTITLEBARINFOEX, 0, (LPARAM)&Info);
    Right = Window.rcWindow.right - (INT)Window.cxWindowBorders - (Composited ? 0 : 1) - Gap;
    Top = Window.rcWindow.top + (INT)Window.cyWindowBorders + Gap;
    wsprintfA(Line, "grid %d button %d gap %d close %ld %ld %ld %ld max %ld %ld min %ld %ld right %d top %d\n", Grid,
              Button, Gap, Info.rgrect[5].left, Info.rgrect[5].top, Info.rgrect[5].right, Info.rgrect[5].bottom,
              Info.rgrect[3].left, Info.rgrect[3].right, Info.rgrect[2].left, Info.rgrect[2].right, Right, Top);
    WriteFile(File, Line, lstrlenA(Line), &Written, NULL);
    wsprintfA(Line, "size %d spacing %d margin %d\n",
              Info.rgrect[5].right - Info.rgrect[5].left == Button && Info.rgrect[5].bottom - Info.rgrect[5].top == Button,
              Info.rgrect[3].right == Info.rgrect[5].left - Gap && Info.rgrect[2].right == Info.rgrect[3].left - Gap,
              Info.rgrect[5].right == Right && Info.rgrect[5].top == Top);
    WriteFile(File, Line, lstrlenA(Line), &Written, NULL);
    if (Composited)
    {
        typedef HRESULT(WINAPI * PFN_TEST_ATTRIBUTE)(HWND, DWORD, PVOID, DWORD);
        PFN_TEST_ATTRIBUTE pAttribute = (PFN_TEST_ATTRIBUTE)GetProcAddress(DwmApi, "DwmGetWindowAttribute");
        RECT Bounds = { 0 };

        if (pAttribute)
            pAttribute(Wnd, DWMWA_EXTENDED_FRAME_BOUNDS, &Bounds, sizeof(Bounds));
        wsprintfA(Line, "resizeonly %d bounds %d\n", GetPropW(Wnd, L"LiberNT.Dwm.ResizeOnlyFrame") != NULL,
                  Bounds.left == Window.rcWindow.left + (LONG)Window.cxWindowBorders &&
                      Bounds.right == Window.rcWindow.right - (LONG)Window.cxWindowBorders &&
                      Bounds.top == Window.rcWindow.top + (LONG)Window.cyWindowBorders &&
                      Bounds.bottom == Window.rcWindow.bottom - (LONG)Window.cyWindowBorders);
        WriteFile(File, Line, lstrlenA(Line), &Written, NULL);
    }
    DestroyWindow(Wnd);
    CloseHandle(File);
}

static VOID
RenderThemeMetrics(PCWSTR Output)
{
    typedef HRESULT(WINAPI *PFN_REAPPLY)(VOID);
    typedef ULONG(WINAPI *PFN_COUNT)(VOID);
    HANDLE File = CreateFileW(Output, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    PFN_REAPPLY pReapply = (PFN_REAPPLY)GetProcAddress(LoadLibraryW(L"uxtheme.dll"), "ReapplyThemeSysMetrics");
    HMODULE Engine = LoadLibraryW(L"lnttheme.dll");
    PFN_COUNT pCount = Engine ? (PFN_COUNT)GetProcAddress(Engine, "LntThemeGetMsstylesValueCount") : NULL;
    ULONG Before = pCount ? pCount() : 0;
    char Line[64];
    DWORD Written;
    BOOL Flat = FALSE;
    HRESULT Result;

    if (File == INVALID_HANDLE_VALUE || !pReapply)
        ExitProcess(1);
    if (GetEnvironmentVariableW(L"LNTTHEME_SWITCH", NULL, 0))
    {
        typedef HRESULT(WINAPI *PFN_SET_STYLE)(LPCWSTR, LPCWSTR, LPCWSTR, DWORD);
        PFN_SET_STYLE pSetStyle =
            (PFN_SET_STYLE)GetProcAddress(GetModuleHandleW(L"uxtheme.dll"), MAKEINTRESOURCEA(65));
        WCHAR Path[MAX_PATH], ColorName[MAX_PATH], SizeName[MAX_PATH];
        NONCLIENTMETRICSW Metrics = { sizeof(Metrics) };
        BOOL Gradient = FALSE;

        HTHEME Theme = OpenThemeData(NULL, L"BUTTON");

        if (Theme)
            CloseThemeData(Theme);
        Result = E_FAIL;
        if (pSetStyle && IsAppThemed() &&
            SUCCEEDED(GetCurrentThemeName(Path, _countof(Path), ColorName, _countof(ColorName), SizeName,
                                          _countof(SizeName))))
        {
            pSetStyle(NULL, NULL, NULL, 0);
            Result = pSetStyle(Path, ColorName, SizeName, 0);
        }
        SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(Metrics), &Metrics, 0);
        SystemParametersInfoW(SPI_GETGRADIENTCAPTIONS, 0, &Gradient, 0);
        wsprintfA(Line, "metrics %d %d %d %d %d %d\n", Metrics.iBorderWidth, Metrics.iCaptionWidth,
                  Metrics.iCaptionHeight, Metrics.lfCaptionFont.lfHeight, Metrics.iMenuHeight, Gradient);
        WriteFile(File, Line, lstrlenA(Line), &Written, NULL);
    }
    else
        Result = pReapply();
    SystemParametersInfoW(SPI_GETFLATMENU, 0, &Flat, 0);
    wsprintfA(Line, "result %08lx flat %d\n", Result, Flat);
    WriteFile(File, Line, lstrlenA(Line), &Written, NULL);
    for (INT Index = 0; Index <= COLOR_MENUBAR; Index++)
    {
        wsprintfA(Line, "color %d %06lx\n", Index, GetSysColor(Index));
        WriteFile(File, Line, lstrlenA(Line), &Written, NULL);
    }
    wsprintfA(Line, "values %lu\n", pCount ? pCount() - Before : 0);
    WriteFile(File, Line, lstrlenA(Line), &Written, NULL);
    CloseHandle(File);
}

static BOOL
RunChild(PCWSTR Variable, PCWSTR Output)
{
    WCHAR Self[MAX_PATH], Command[MAX_PATH * 2];
    STARTUPINFOW Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Process;
    DWORD Code = 1;

    GetModuleFileNameW(NULL, Self, _countof(Self));
    wsprintfW(Command, L"\"%s\" lnttheme", Self);
    SetEnvironmentVariableW(Variable, Output);
    if (!CreateProcessW(Self, Command, NULL, NULL, FALSE, 0, NULL, NULL, &Startup, &Process))
    {
        SetEnvironmentVariableW(Variable, NULL);
        return FALSE;
    }
    SetEnvironmentVariableW(Variable, NULL);
    WaitForSingleObject(Process.hProcess, INFINITE);
    GetExitCodeProcess(Process.hProcess, &Code);
    CloseHandle(Process.hThread);
    CloseHandle(Process.hProcess);
    return Code == 0;
}

static const INT PropertyIds[] = {
    201, 202, 203, 204, 205, 206, 207, 208, 209, 210, 211, 212, 213, 214, 215, 216,
    217, 401, 402, 403, 600, 601, 602, 603, 604, 605, 606, 607, 608, 801, 802, 803,
    804, 805, 806, 807, 808, 809, 1001, 1201, 1202, 1203, 1204, 1205, 1206, 1207, 1208, 1209,
    1210, 1301, 1401, 1402, 1404, 1601, 1602, 1603, 1604, 1605, 1606, 1607, 1608, 1609, 1610, 1611,
    1612, 1613, 1614, 1615, 1616, 1617, 1618, 1619, 1620, 1621, 1622, 1623, 1624, 1625, 1626, 1627,
    1628, 1629, 1630, 1631, 1801, 1802, 1803, 1804, 1805, 1806, 1807, 1808, 1809, 1810, 2001, 2002,
    2003, 2004, 2005, 2006, 2007, 2008, 2009, 2010, 2201, 2202, 2203, 2204, 2205, 2206, 2207, 2208,
    2209, 2210, 2211, 2212, 2213, 2214, 2215, 2216, 2217, 2218, 2219, 2220, 2401, 2402, 2403, 2404,
    2405, 2406, 2407, 2408, 2409, 2410, 2411, 2412, 2413, 2414, 2415, 2416, 2417, 2418, 2419, 2420,
    2421, 2422, 2423, 2424, 2425, 2426, 2427, 2428, 2429, 2430, 2431, 2432, 2433, 2434, 2601, 3001,
    3002, 3003, 3004, 3005, 3006, 3008, 3009, 3010, 3201, 3202, 3401, 3402, 3403, 3404, 3405, 3406,
    3407, 3408, 3409, 3410, 3411, 3601, 3602, 3603, 3801, 3802, 3803, 3804, 3805, 3806, 3807, 3808,
    3809, 3810, 3811, 3812, 3813, 3814, 3815, 3816, 3817, 3818, 3819, 3820, 3821, 3822, 3823, 3824,
    3825, 3826, 3827, 4001, 4002, 4003, 4004, 4005, 4006, 4007, 4008, 4009, 4010, 4011, 4012, 4013,
    4014, 4015, 5001, 5002, 5003, 5004, 5005, 5006,
};

static ULONG
HashBytes(ULONG Hash, const void *Data, SIZE_T Size)
{
    const BYTE *Bytes = Data;

    for (SIZE_T i = 0; i < Size; i++)
        Hash = (Hash ^ Bytes[i]) * 16777619u;
    return Hash;
}

static VOID
RenderThemeProperties(PCWSTR Output)
{
    typedef ULONG(WINAPI *PFN_COUNT)(VOID);
    HANDLE File = CreateFileW(Output, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    HMODULE Engine = LoadLibraryW(L"lnttheme.dll");
    PFN_COUNT pCount = Engine ? (PFN_COUNT)GetProcAddress(Engine, "LntThemeGetMsstylesValueCount") : NULL;
    ULONG Before = pCount ? pCount() : 0, Used;
    char Line[160];
    DWORD Written;

    if (File == INVALID_HANDLE_VALUE)
        ExitProcess(1);
    if (GetEnvironmentVariableW(L"LNTTHEME_DARK", NULL, 0))
    {
        typedef INT(WINAPI *PFN_MODE)(INT);
        PFN_MODE pSetMode = (PFN_MODE)GetProcAddress(GetModuleHandleW(L"uxtheme.dll"), MAKEINTRESOURCEA(135));

        if (pSetMode)
            pSetMode(2);
    }
    for (UINT Class = 0; Class < _countof(ThemeClasses); Class++)
    {
        HTHEME Theme = OpenThemeData(NULL, ThemeClasses[Class]);

        if (!Theme)
            continue;
        {
            ULONG SysHash = 2166136261u;

            static const INT Ranges[][2] = { { 0, 100 }, { 801, 810 }, { 1001, 1003 }, { 1201, 1211 },
                                             { 1301, 1302 }, { 1401, 1402 } };

            for (UINT Range = 0; Range < _countof(Ranges); Range++)
            for (INT Id = Ranges[Range][0]; Id < Ranges[Range][1]; Id++)
            {
                LOGFONTW Font = { 0 };
                WCHAR Text[MAX_PATH] = L"";
                INT Value = 0;
                HRESULT Results[3];
                COLORREF Color = GetThemeSysColor(Theme, Id);
                BOOL Flag = GetThemeSysBool(Theme, Id);
                INT Size = GetThemeSysSize(Theme, Id);

                Results[0] = GetThemeSysFont(Theme, Id, &Font);
                Results[1] = GetThemeSysInt(Theme, Id, &Value);
                Results[2] = GetThemeSysString(Theme, Id, Text, _countof(Text));
                SysHash = HashBytes(SysHash, Results, sizeof(Results));
                SysHash = HashBytes(SysHash, &Color, sizeof(Color));
                SysHash = HashBytes(SysHash, &Flag, sizeof(Flag));
                SysHash = HashBytes(SysHash, &Size, sizeof(Size));
                SysHash = HashBytes(SysHash, &Font, sizeof(Font));
                SysHash = HashBytes(SysHash, &Value, sizeof(Value));
                SysHash = HashBytes(SysHash, Text, sizeof(Text));
            }
            for (INT Part = 0; Part < 40; Part++)
            {
                for (INT State = 0; State < 4; State++)
                {
                    BOOL Defined = IsThemePartDefined(Theme, Part, State);

                    SysHash = HashBytes(SysHash, &Defined, sizeof(Defined));
                }
            }
            wsprintfA(Line, "sys %ls %08lx\n", ThemeClasses[Class], SysHash);
            WriteFile(File, Line, lstrlenA(Line), &Written, NULL);
        }
        for (INT Part = 0; Part < 40; Part++)
        {
            for (INT State = 0; State < 4; State++)
            {
                ULONG Hash = 2166136261u;

                if (Part && !IsThemePartDefined(Theme, Part, 0))
                    continue;
                for (UINT Index = 0; Index < _countof(PropertyIds); Index++)
                {
                    INT Id = PropertyIds[Index], Value = 0;
                    BOOL Flag = FALSE;
                    COLORREF Color = 0;
                    MARGINS Margins = { 0 };
                    POINT Point = { 0, 0 };
                    RECT Rect = { 0 };
                    WCHAR Text[MAX_PATH] = L"";
                    INTLIST List = { 0 };
                    LOGFONTW Font = { 0 };
                    HRESULT Results[13];
                    INT Metric = 0;
                    PROPERTYORIGIN Origin = PO_NOTFOUND;

                    Results[0] = GetThemeInt(Theme, Part, State, Id, &Value);
                    Results[1] = GetThemeBool(Theme, Part, State, Id, &Flag);
                    Results[2] = GetThemeColor(Theme, Part, State, Id, &Color);
                    Results[3] = GetThemeEnumValue(Theme, Part, State, Id, &Value);
                    Results[4] = GetThemeMargins(Theme, NULL, Part, State, Id, NULL, &Margins);
                    Results[5] = GetThemePosition(Theme, Part, State, Id, &Point);
                    Results[6] = GetThemeRect(Theme, Part, State, Id, &Rect);
                    Results[7] = GetThemeString(Theme, Part, State, Id, Text, _countof(Text));
                    Results[8] = GetThemeFilename(Theme, Part, State, Id, Text, _countof(Text));
                    Results[9] = GetThemeIntList(Theme, Part, State, Id, &List);
                    Results[10] = GetThemeFont(Theme, NULL, Part, State, Id, &Font);
                    Results[11] = GetThemeMetric(Theme, NULL, Part, State, Id, &Metric);
                    Results[12] = GetThemePropertyOrigin(Theme, Part, State, Id, &Origin);
                    Hash = HashBytes(Hash, &Metric, sizeof(Metric));
                    Hash = HashBytes(Hash, &Origin, sizeof(Origin));
                    Hash = HashBytes(Hash, Results, sizeof(Results));
                    Hash = HashBytes(Hash, &Value, sizeof(Value));
                    Hash = HashBytes(Hash, &Flag, sizeof(Flag));
                    Hash = HashBytes(Hash, &Color, sizeof(Color));
                    Hash = HashBytes(Hash, &Margins, sizeof(Margins));
                    Hash = HashBytes(Hash, &Point, sizeof(Point));
                    Hash = HashBytes(Hash, &Rect, sizeof(Rect));
                    Hash = HashBytes(Hash, Text, sizeof(Text));
                    Hash = HashBytes(Hash, &List, sizeof(List));
                    Hash = HashBytes(Hash, &Font, sizeof(Font));
                    if (!State && Id == TMT_FONT && !lstrcmpW(ThemeClasses[Class], L"EXPLORERBAR"))
                    {
                        ULONG Single = HashBytes(2166136261u, Results, sizeof(Results));

                        Single = HashBytes(Single, &Value, sizeof(Value));
                        Single = HashBytes(Single, &Color, sizeof(Color));
                        Single = HashBytes(Single, Text, sizeof(Text));
                        Single = HashBytes(Single, &Font, sizeof(Font));
                        if (Id == TMT_FONT)
                            wsprintfA(Line, "%ls %d id %d hr %08lx h %ld w %ld i %u face %ls\n", ThemeClasses[Class], Part, Id,
                                      Results[10], Font.lfHeight, Font.lfWeight, Font.lfItalic, Font.lfFaceName);
                        else
                            wsprintfA(Line, "%ls %d id %d %08lx\n", ThemeClasses[Class], Part, Id, Single);
                        WriteFile(File, Line, lstrlenA(Line), &Written, NULL);
                    }
                }
                {
                    RECT Bounds = { 0, 0, 120, 64 };
                    RECT Content = { 0 }, Extent = { 0 };
                    SIZE Sizes[3] = { { 0 } };
                    HRESULT Results[5];
                    BOOL Transparent;

                    for (INT Kind = 0; Kind < 3; Kind++)
                        GetThemePartSize(Theme, NULL, Part, State, &Bounds, (THEMESIZE)Kind, &Sizes[Kind]);
                    Results[0] = GetThemeBackgroundContentRect(Theme, NULL, Part, State, &Bounds, &Content);
                    Results[1] = GetThemeBackgroundExtent(Theme, NULL, Part, State, &Bounds, &Extent);
                    Transparent = IsThemeBackgroundPartiallyTransparent(Theme, Part, State);
                    Results[2] = Results[3] = Results[4] = 0;
                    Hash = HashBytes(Hash, Sizes, sizeof(Sizes));
                    Hash = HashBytes(Hash, Results, sizeof(Results));
                    Hash = HashBytes(Hash, &Content, sizeof(Content));
                    Hash = HashBytes(Hash, &Extent, sizeof(Extent));
                    Hash = HashBytes(Hash, &Transparent, sizeof(Transparent));
                }
                wsprintfA(Line, "%ls %d %d %08lx\n", ThemeClasses[Class], Part, State, Hash);
                WriteFile(File, Line, lstrlenA(Line), &Written, NULL);
            }
        }
        CloseThemeData(Theme);
    }
    Used = pCount ? pCount() - Before : 0;
    {
        PFN_COUNT pBitmaps = Engine ? (PFN_COUNT)GetProcAddress(Engine, "LntThemeGetMsstylesBitmapCount") : NULL;

        wsprintfA(Line, "bitmaps %lu\n", pBitmaps ? pBitmaps() : 0);
        WriteFile(File, Line, lstrlenA(Line), &Written, NULL);
    }
    wsprintfA(Line, "values %lu\n", Used);
    WriteFile(File, Line, lstrlenA(Line), &Written, NULL);
    CloseHandle(File);
}

static BOOL
RunRenderChild(PCWSTR Output)
{
    return RunChild(L"LNTTHEME_RENDER", Output);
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
CompareWithReference(char *Text, const char *const *Reference, PCSTR What, PCSTR Mode)
{
    UINT Index = 0, Differences = 0;
    char *Line, *Next;

    for (Line = Text; Line && *Line; Line = Next)
    {
        Next = strchr(Line, '\n');
        if (Next)
            *Next++ = 0;
        if (*Line && Line[strlen(Line) - 1] == '\r')
            Line[strlen(Line) - 1] = 0;
        if (!strncmp(Line, "bitmaps ", 8) || !strncmp(Line, "values ", 7) || !strncmp(Line, "drawn ", 6))
            continue;
        if (!Reference[Index])
        {
            ok(0, "%s %s: unexpected extra result '%s'\n", What, Mode, Line);
            Differences++;
            break;
        }
        if (strcmp(Line, Reference[Index]) && Differences++ < 10)
            ok(0, "%s %s: '%s' instead of the recorded '%s'\n", What, Mode, Line, Reference[Index]);
        Index++;
    }
    ok(Reference[Index] == NULL, "%s %s: the results stop before the recorded result '%s'\n", What, Mode,
       Reference[Index] ? Reference[Index] : "");
    ok(Differences == 0, "%s %s: %u results differ from the original msstyles implementation\n", What, Mode,
       Differences);
    return Index;
}


static VOID
TestDefaultStyleFidelity(VOID)
{
    static const struct
    {
        PCSTR Name;
        BOOL Dark;
        const char *const *Reference;
    } Modes[] = { { "light", FALSE, DefaultRendersLight }, { "dark", TRUE, DefaultRendersDark } };

    for (UINT Mode = 0; Mode < _countof(Modes); Mode++)
    {
        WCHAR Path[MAX_PATH];
        char *Text, *Drawn;

        wsprintfW(Path, L"%s\\parts-%hs.txt", FixtureRoot, Modes[Mode].Name);
        SetEnvironmentVariableW(L"LNTTHEME_DARK", Modes[Mode].Dark ? L"1" : NULL);
        ok(RunRenderChild(Path), "%s: the render failed\n", Modes[Mode].Name);
        SetEnvironmentVariableW(L"LNTTHEME_DARK", NULL);
        Text = ReadText(Path);
        ok(Text != NULL, "%s: the renders could not be read\n", Modes[Mode].Name);
        if (!Text)
            continue;
        Drawn = strstr(Text, "drawn ");
        ok(Drawn && atoi(Drawn + 6) > 0, "%s: the engine drew no part\n", Modes[Mode].Name);
        CompareWithReference(Text, Modes[Mode].Reference, "renders", Modes[Mode].Name);
        HeapFree(GetProcessHeap(), 0, Text);
    }
}

typedef struct _THEME_SEEN
{
    BOOL Global, Style, Scheme, Widgets;
} THEME_SEEN;

typedef struct _BREEZE_SEEN
{
    BOOL Global, Dark, Style, Light, DarkScheme;
} BREEZE_SEEN;

static BOOL CALLBACK
CollectBreeze(LNT_THEME_KIND Kind, PCWSTR Id, PCWSTR Name, PVOID Context)
{
    BREEZE_SEEN *Seen = Context;

    if (Kind == LntThemeKindGlobal && !lstrcmpW(Id, L"org.kde.breeze.desktop") && !lstrcmpW(Name, L"Breeze"))
        Seen->Global = TRUE;
    if (Kind == LntThemeKindGlobal && !lstrcmpW(Id, L"org.kde.breezedark.desktop") && !lstrcmpW(Name, L"Breeze Dark"))
        Seen->Dark = TRUE;
    if (Kind == LntThemeKindPlasmaStyle && !lstrcmpW(Id, L"default") && !lstrcmpW(Name, L"Breeze"))
        Seen->Style = TRUE;
    if (Kind == LntThemeKindColorScheme && !lstrcmpW(Id, L"BreezeLight"))
        Seen->Light = TRUE;
    if (Kind == LntThemeKindColorScheme && !lstrcmpW(Id, L"BreezeDark"))
        Seen->DarkScheme = TRUE;
    return TRUE;
}

static VOID
TestShippedBreeze(VOID)
{
    typedef HRESULT(WINAPI *PFN_ENUM)(LNT_ENUM_THEME_PROC, PVOID);
    HMODULE Engine = GetModuleHandleW(L"lnttheme.dll");
    PFN_ENUM pEnum = Engine ? (PFN_ENUM)GetProcAddress(Engine, "LntThemeEnumThemes") : NULL;
    BREEZE_SEEN Seen = { FALSE, FALSE, FALSE, FALSE, FALSE };
    WCHAR Path[MAX_PATH];

    ok(pEnum != NULL, "lnttheme.dll misses LntThemeEnumThemes\n");
    if (!pEnum)
        return;
    ExpandEnvironmentStringsW(L"%SystemRoot%\\Resources\\Themes\\KDE\\plasma\\desktoptheme\\default\\dialogs\\background.svg",
                              Path, _countof(Path));
    ok(GetFileAttributesW(Path) != INVALID_FILE_ATTRIBUTES, "The system has no Breeze Plasma style\n");
    ok(pEnum(CollectBreeze, &Seen) == S_OK, "The themes could not be listed\n");
    ok(Seen.Global && Seen.Dark, "The system offers no Breeze (%d) or Breeze Dark (%d) global theme\n", Seen.Global,
       Seen.Dark);
    ok(Seen.Style, "The system offers no Breeze Plasma style\n");
    ok(Seen.Light && Seen.DarkScheme, "The system offers no BreezeLight (%d) or BreezeDark (%d) colour scheme\n",
       Seen.Light, Seen.DarkScheme);
}

static BOOL CALLBACK
CollectTheme(LNT_THEME_KIND Kind, PCWSTR Id, PCWSTR Name, PVOID Context)
{
    THEME_SEEN *Seen = Context;

    if (Kind == LntThemeKindGlobal && !lstrcmpW(Id, L"org.lnttest") && !lstrcmpW(Name, L"Fixture"))
        Seen->Global = TRUE;
    if (Kind == LntThemeKindPlasmaStyle && !lstrcmpW(Id, L"lnttest"))
        Seen->Style = TRUE;
    if (Kind == LntThemeKindColorScheme && !lstrcmpW(Id, L"LntTest") && !lstrcmpW(Name, L"Test Scheme"))
        Seen->Scheme = TRUE;
    if (Kind == LntThemeKindWidgets && !lstrcmpW(Id, L"lnttest"))
        Seen->Widgets = TRUE;
    return TRUE;
}

static BOOL
ReadSelectionValue(PCWSTR Value, PWSTR Buffer, DWORD Size)
{
    Buffer[0] = 0;
    return RegGetValueW(HKEY_CURRENT_USER, LNT_THEME_KEY, Value, RRF_RT_REG_SZ, NULL, Buffer, &Size) == ERROR_SUCCESS;
}

static VOID
TestThemeSelection(VOID)
{
    static const char Defaults[] = "[kdeglobals][General]\nColorScheme=LntTest\n\n[plasmarc][Theme]\nname=lnttest\n";
    typedef HRESULT(WINAPI *PFN_ENUM)(LNT_ENUM_THEME_PROC, PVOID);
    typedef HRESULT(WINAPI *PFN_APPLY)(PCWSTR);
    typedef HRESULT(WINAPI *PFN_CLEAR)(VOID);
    HMODULE Engine = GetModuleHandleW(L"lnttheme.dll");
    PFN_ENUM pEnum = (PFN_ENUM)GetProcAddress(Engine, "LntThemeEnumThemes");
    PFN_APPLY pApply = (PFN_APPLY)GetProcAddress(Engine, "LntThemeApplyGlobalTheme");
    PFN_CLEAR pClear = (PFN_CLEAR)GetProcAddress(Engine, "LntThemeClearSelection");
    WCHAR Root[MAX_PATH], Path[MAX_PATH], Saved[3][MAX_PATH], Value[MAX_PATH];
    static const PCWSTR Names[3] = { LNT_THEME_VALUE_COLORS, LNT_THEME_VALUE_STYLE, LNT_THEME_VALUE_WIDGETS };
    BOOL Had[3];
    THEME_SEEN Seen = { FALSE, FALSE, FALSE, FALSE };
    HKEY Key;

    ok(pEnum && pApply && pClear, "lnttheme.dll misses the theme selection exports\n");
    if (!pEnum || !pApply || !pClear)
        return;
    for (UINT i = 0; i < 3; i++)
        Had[i] = ReadSelectionValue(Names[i], Saved[i], sizeof(Saved[i]));

    ExpandEnvironmentStringsW(L"%LOCALAPPDATA%\\KDE", Root, _countof(Root));
    CreateDirectoryW(Root, NULL);
    wsprintfW(Path, L"%s\\color-schemes", Root);
    CreateDirectoryW(Path, NULL);
    wsprintfW(Path, L"%s\\color-schemes\\LntTest.colors", Root);
    WriteFile2(Path, FixtureColors, sizeof(FixtureColors) - 1);
    wsprintfW(Path, L"%s\\plasma", Root);
    CreateDirectoryW(Path, NULL);
    wsprintfW(Path, L"%s\\plasma\\desktoptheme", Root);
    CreateDirectoryW(Path, NULL);
    wsprintfW(Path, L"%s\\plasma\\desktoptheme\\lnttest", Root);
    CreateDirectoryW(Path, NULL);
    wsprintfW(Path, L"%s\\plasma\\look-and-feel", Root);
    CreateDirectoryW(Path, NULL);
    wsprintfW(Path, L"%s\\plasma\\look-and-feel\\org.lnttest", Root);
    CreateDirectoryW(Path, NULL);
    wsprintfW(Path, L"%s\\plasma\\look-and-feel\\org.lnttest\\metadata.json", Root);
    WriteFile2(Path, FixtureMetadata, sizeof(FixtureMetadata) - 1);
    wsprintfW(Path, L"%s\\plasma\\look-and-feel\\org.lnttest\\contents", Root);
    CreateDirectoryW(Path, NULL);
    wsprintfW(Path, L"%s\\plasma\\look-and-feel\\org.lnttest\\contents\\defaults", Root);
    WriteFile2(Path, Defaults, sizeof(Defaults) - 1);
    wsprintfW(Path, L"%s\\Kvantum", Root);
    CreateDirectoryW(Path, NULL);
    wsprintfW(Path, L"%s\\Kvantum\\lnttest", Root);
    CreateDirectoryW(Path, NULL);
    wsprintfW(Path, L"%s\\Kvantum\\lnttest\\lnttest.kvconfig", Root);
    WriteFile2(Path, WidgetConfig, sizeof(WidgetConfig) - 1);

    ok(pEnum(CollectTheme, &Seen) == S_OK, "Listing the themes failed\n");
    ok(Seen.Global, "The fixture global theme was not listed with its name\n");
    ok(Seen.Style, "The fixture Plasma style was not listed\n");
    ok(Seen.Scheme, "The fixture colour scheme was not listed with its name\n");
    ok(Seen.Widgets, "The fixture Kvantum theme was not listed\n");

    {
        COLORREF Face = GetSysColor(COLOR_BTNFACE), Window = GetSysColor(COLOR_WINDOW);
        WCHAR Stored[32] = L"", Expected[32];
        DWORD StoredSize = sizeof(Stored);
        COLORREF SchemeFace = ReferenceColors[LntColorStateActive][LntColorSetWindow][LntBackgroundNormal];

        DWORD UserLight = 2, LightBefore = 1, Light = 2, LightSize = sizeof(DWORD);
        HKEY Personalize = NULL;

        RegCreateKeyExW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize", 0,
                        NULL, 0, KEY_ALL_ACCESS, NULL, &Personalize, NULL);
        if (Personalize)
        {
            RegQueryValueExW(Personalize, L"AppsUseLightTheme", NULL, NULL, (LPBYTE)&UserLight, &LightSize);
            RegSetValueExW(Personalize, L"AppsUseLightTheme", 0, REG_DWORD, (const BYTE *)&LightBefore,
                           sizeof(LightBefore));
        }
        ok(pApply(L"org.lnttest") == S_OK, "Applying the global theme failed\n");
        LightSize = sizeof(DWORD);
        RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
                     L"AppsUseLightTheme", RRF_RT_REG_DWORD, NULL, &Light, &LightSize);
        ok(Light == 0, "The dark fixture scheme left apps in light mode (%lu)\n", Light);
        ok(GetSysColor(COLOR_BTNFACE) == SchemeFace,
           "The dialog colour is 0x%06lx instead of the scheme window background 0x%06lx\n",
           GetSysColor(COLOR_BTNFACE), SchemeFace);
        ok(GetSysColor(COLOR_WINDOW) == ReferenceColors[LntColorStateActive][LntColorSetView][LntBackgroundNormal],
           "The window colour is 0x%06lx instead of the scheme view background\n", GetSysColor(COLOR_WINDOW));
        RegGetValueW(HKEY_CURRENT_USER, L"Control Panel\\Colors", L"ButtonFace", RRF_RT_REG_SZ, NULL, Stored,
                     &StoredSize);
        wsprintfW(Expected, L"%u %u %u", GetRValue(SchemeFace), GetGValue(SchemeFace), GetBValue(SchemeFace));
        ok(!lstrcmpW(Stored, Expected), "The saved dialog colour is '%ls' instead of '%ls'\n", Stored, Expected);
        ok(pClear() == S_OK, "Clearing the selection failed\n");
        ok(GetSysColor(COLOR_BTNFACE) == Face && GetSysColor(COLOR_WINDOW) == Window,
           "Clearing the selection left the colours 0x%06lx 0x%06lx instead of 0x%06lx 0x%06lx\n",
           GetSysColor(COLOR_BTNFACE), GetSysColor(COLOR_WINDOW), Face, Window);
        LightSize = sizeof(DWORD);
        Light = 2;
        RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
                     L"AppsUseLightTheme", RRF_RT_REG_DWORD, NULL, &Light, &LightSize);
        ok(Light == LightBefore, "Clearing the selection left the app mode %lu instead of %lu\n", Light, LightBefore);
        if (Personalize)
        {
            if (UserLight != 2)
                RegSetValueExW(Personalize, L"AppsUseLightTheme", 0, REG_DWORD, (const BYTE *)&UserLight,
                               sizeof(UserLight));
            RegCloseKey(Personalize);
        }
    }
    ok(pApply(L"org.lnttest") == S_OK, "Applying the global theme failed\n");
    ok(ReadSelectionValue(LNT_THEME_VALUE_COLORS, Value, sizeof(Value)) && !lstrcmpW(Value, L"LntTest"),
       "The global theme selected the colour scheme '%ls'\n", Value);
    ok(ReadSelectionValue(LNT_THEME_VALUE_STYLE, Value, sizeof(Value)) && !lstrcmpW(Value, L"lnttest"),
       "The global theme selected the Plasma style '%ls'\n", Value);
    ok(ReadSelectionValue(LNT_THEME_VALUE_GLOBAL, Value, sizeof(Value)) && !lstrcmpW(Value, L"org.lnttest"),
       "The applied global theme is recorded as '%ls'\n", Value);
    ok(pApply(L"no.such.theme") == HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND), "A missing global theme was applied\n");
    ok(pClear() == S_OK, "Clearing the selection failed\n");
    ok(!ReadSelectionValue(LNT_THEME_VALUE_COLORS, Value, sizeof(Value)) &&
           !ReadSelectionValue(LNT_THEME_VALUE_STYLE, Value, sizeof(Value)) &&
           !ReadSelectionValue(LNT_THEME_VALUE_GLOBAL, Value, sizeof(Value)),
       "The selection is still set after clearing it\n");

    if (RegCreateKeyExW(HKEY_CURRENT_USER, LNT_THEME_KEY, 0, NULL, 0, KEY_ALL_ACCESS, NULL, &Key, NULL) == ERROR_SUCCESS)
    {
        for (UINT i = 0; i < 3; i++)
        {
            if (Had[i])
                RegSetValueExW(Key, Names[i], 0, REG_SZ, (const BYTE *)Saved[i], (lstrlenW(Saved[i]) + 1) * sizeof(WCHAR));
        }
        RegCloseKey(Key);
    }
}

static VOID
TestBreezeControls(VOID)
{
    static const PCWSTR Names[3] = { LNT_THEME_VALUE_COLORS, LNT_THEME_VALUE_WIDGETSTYLE, LNT_THEME_VALUE_WIDGETS };
    WCHAR Root[MAX_PATH], Path[MAX_PATH], Output[MAX_PATH], Saved[3][MAX_PATH];
    BOOL Had[3];
    HKEY Key;
    HANDLE File;
    ULONG *Bits;
    DWORD Size, Read = 0;
    SIZE_T Offset = 0;

    ExpandEnvironmentStringsW(L"%LOCALAPPDATA%\\KDE", Root, _countof(Root));
    CreateDirectoryW(Root, NULL);
    wsprintfW(Path, L"%s\\color-schemes", Root);
    CreateDirectoryW(Path, NULL);
    wsprintfW(Path, L"%s\\color-schemes\\LntTest.colors", Root);
    ok(WriteFile2(Path, FixtureColors, sizeof(FixtureColors) - 1), "The fixture colour scheme could not be written\n");
    if (RegCreateKeyExW(HKEY_CURRENT_USER, LNT_THEME_KEY, 0, NULL, 0, KEY_ALL_ACCESS, NULL, &Key, NULL) != ERROR_SUCCESS)
    {
        ok(0, "The theme key could not be created\n");
        return;
    }
    for (UINT i = 0; i < 3; i++)
    {
        Size = sizeof(Saved[i]);
        Had[i] = RegQueryValueExW(Key, Names[i], NULL, NULL, (LPBYTE)Saved[i], &Size) == ERROR_SUCCESS;
    }
    RegSetValueExW(Key, LNT_THEME_VALUE_COLORS, 0, REG_SZ, (const BYTE *)L"LntTest", sizeof(L"LntTest"));
    RegSetValueExW(Key, LNT_THEME_VALUE_WIDGETSTYLE, 0, REG_SZ, (const BYTE *)L"Breeze", sizeof(L"Breeze"));
    RegDeleteValueW(Key, LNT_THEME_VALUE_WIDGETS);
    GetTempPathW(_countof(Output), Output);
    lstrcatW(Output, L"lntbreeze.bin");
    ok(RunChild(L"LNTTHEME_BREEZE", Output), "The Breeze render child failed\n");
    for (UINT i = 0; i < 3; i++)
    {
        if (Had[i])
            RegSetValueExW(Key, Names[i], 0, REG_SZ, (const BYTE *)Saved[i], (lstrlenW(Saved[i]) + 1) * sizeof(WCHAR));
        else
            RegDeleteValueW(Key, Names[i]);
    }
    RegCloseKey(Key);

    File = CreateFileW(Output, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    ok(File != INVALID_HANDLE_VALUE, "The Breeze render output is missing\n");
    if (File == INVALID_HANDLE_VALUE)
        return;
    Size = GetFileSize(File, NULL);
    Bits = HeapAlloc(GetProcessHeap(), 0, Size + 64);
    if (Bits)
        ReadFile(File, Bits, Size, &Read, NULL);
    CloseHandle(File);
    DeleteFileW(Output);
    if (!Bits)
        return;
    for (UINT Case = 0; Case < _countof(BreezeReferences); Case++)
    {
        SIZE_T Count = (SIZE_T)BreezeReferences[Case].Width * BreezeReferences[Case].Height;
        UINT Mismatches = 0;

        if ((Offset + Count) * sizeof(ULONG) > Read)
        {
            ok(0, "Breeze case %u is missing from the render output\n", Case);
            break;
        }
        for (SIZE_T i = 0; i < Count; i++)
        {
            ULONG Expected = ReferencePixel(BreezeReferences[Case].Runs, BreezeReferences[Case].Count, i);

            if (ChannelDistance(Bits[Offset + i], Expected) > BreezeReferences[Case].Tolerance && Mismatches++ < 4)
                ok(0, "Breeze case %u: pixel %Iu,%Iu is 0x%08lx instead of KDE's 0x%08lx\n", Case,
                   i % BreezeReferences[Case].Width, i / BreezeReferences[Case].Width, Bits[Offset + i], Expected);
        }
        ok(Mismatches == 0, "Breeze case %u (%ls part %d state %d) differs from KDE in %u pixels\n", Case,
           BreezeReferences[Case].ClassName, BreezeReferences[Case].PartId, BreezeReferences[Case].StateId,
           Mismatches);
        Offset += Count;
    }
    if ((Offset * sizeof(ULONG)) + 2 * sizeof(SIZE) + 3 * sizeof(COLORREF) <= Read)
    {
        const SIZE *Sizes = (const SIZE *)(Bits + Offset);
        const COLORREF *Colors = (const COLORREF *)(Sizes + 2);

        ok(Sizes[0].cx == 20 && Sizes[0].cy == 20, "The Breeze check box is %ldx%ld instead of 20x20\n", Sizes[0].cx,
           Sizes[0].cy);
        ok(Sizes[1].cx == 20 && Sizes[1].cy == 20, "The Breeze radio button is %ldx%ld instead of 20x20\n",
           Sizes[1].cx, Sizes[1].cy);
        ok(Colors[0] == ReferenceColors[LntColorStateActive][LntColorSetButton][LntForegroundNormal],
           "The push button text is 0x%06lx instead of the button foreground\n", Colors[0]);
        ok(Colors[1] == ReferenceColors[LntColorStateDisabled][LntColorSetButton][LntForegroundNormal],
           "The disabled push button text is 0x%06lx instead of the disabled button foreground\n", Colors[1]);
        ok(Colors[2] == ReferenceColors[LntColorStateActive][LntColorSetWindow][LntForegroundNormal],
           "The check box text is 0x%06lx instead of the window foreground\n", Colors[2]);
        if ((Offset * sizeof(ULONG)) + 2 * sizeof(SIZE) + 5 * sizeof(COLORREF) + 2 * sizeof(ULONG) <= Read)
        {
            const COLORREF *Caption = Colors + 3;
            const ULONG *Pixels = (const ULONG *)(Caption + 2);
            COLORREF Title = ReferenceColors[LntColorStateActive][LntColorSetHeader][LntBackgroundNormal];

            ok(Caption[0] == ReferenceColors[LntColorStateActive][LntColorSetHeader][LntForegroundNormal],
               "The active caption text is 0x%06lx instead of the header foreground\n", Caption[0]);
            ok(Caption[1] == ReferenceColors[LntColorStateInactive][LntColorSetHeader][LntForegroundNormal],
               "The inactive caption text is 0x%06lx instead of the inactive header foreground\n", Caption[1]);
            ok(Pixels[0] == (0xFF000000 | (GetRValue(Title) << 16) | (GetGValue(Title) << 8) | GetBValue(Title)),
               "The title bar is 0x%08lx instead of the header background\n", Pixels[0]);
            ok(Pixels[1] == 0, "The rounded title bar corner is 0x%08lx instead of transparent\n", Pixels[1]);
            if ((Offset * sizeof(ULONG)) + 2 * sizeof(SIZE) + 5 * sizeof(COLORREF) + 3 * sizeof(ULONG) <= Read)
            {
                ULONG Cross = Pixels[2];
                COLORREF Text = ReferenceColors[LntColorStateActive][LntColorSetHeader][LntForegroundNormal];

                ULONG Alpha = Cross >> 24;
                BOOL Matches = Alpha >= 0x80;

                for (INT Shift = 0; Shift < 24 && Matches; Shift += 8)
                {
                    INT Expected = (Text >> (16 - Shift)) & 0xFF;
                    INT Actual = (INT)((((Cross >> Shift) & 0xFF) * 255 + Alpha / 2) / (Alpha ? Alpha : 1));

                    Matches = abs(Actual - Expected) <= 3;
                }
                ok(Matches, "The compositor close button stroke is 0x%08lx instead of the Breeze cross in 0x%06lx\n",
                   Cross, Text);
                if ((Offset * sizeof(ULONG)) + 2 * sizeof(SIZE) + 7 * sizeof(COLORREF) + 3 * sizeof(ULONG) <= Read)
                {
                    const COLORREF *Outline = (const COLORREF *)(Pixels + 3);

                    ok(Outline[0] == RGB(8, 16, 25), "The active window outline is 0x%06lx instead of KDE's 0x%06lx\n",
                       Outline[0], RGB(8, 16, 25));
                    ok(Outline[1] == RGB(8, 16, 25), "The inactive window outline is 0x%06lx instead of KDE's 0x%06lx\n",
                       Outline[1], RGB(8, 16, 25));
                }
                else
                    ok(0, "The window outline result is missing\n");
            }
            else
                ok(0, "The compositor close button result is missing\n");
        }
        else
            ok(0, "The window decoration results are missing from the render output\n");
    }
    else
        ok(0, "The Breeze part sizes and colours are missing from the render output\n");
    HeapFree(GetProcessHeap(), 0, Bits);
}

static VOID
TestBreezeCaptionLayout(VOID)
{
    static const PCWSTR Names[3] = { LNT_THEME_VALUE_COLORS, LNT_THEME_VALUE_WIDGETSTYLE, LNT_THEME_VALUE_WIDGETS };
    WCHAR Output[MAX_PATH], Saved[3][MAX_PATH];
    char *Text;
    BOOL Had[3];
    DWORD Size;
    HKEY Key;

    if (RegCreateKeyExW(HKEY_CURRENT_USER, LNT_THEME_KEY, 0, NULL, 0, KEY_ALL_ACCESS, NULL, &Key, NULL) != ERROR_SUCCESS)
    {
        ok(0, "The theme key could not be created\n");
        return;
    }
    for (UINT i = 0; i < 3; i++)
    {
        Size = sizeof(Saved[i]);
        Had[i] = RegQueryValueExW(Key, Names[i], NULL, NULL, (LPBYTE)Saved[i], &Size) == ERROR_SUCCESS;
        RegDeleteValueW(Key, Names[i]);
    }
    GetTempPathW(_countof(Output), Output);
    lstrcatW(Output, L"lntcaption.txt");
    ok(RunChild(L"LNTTHEME_CAPTION", Output), "The caption child failed\n");
    for (UINT i = 0; i < 3; i++)
    {
        if (Had[i])
            RegSetValueExW(Key, Names[i], 0, REG_SZ, (const BYTE *)Saved[i], (lstrlenW(Saved[i]) + 1) * sizeof(WCHAR));
        else
            RegDeleteValueW(Key, Names[i]);
    }
    RegCloseKey(Key);
    Text = ReadText(Output);
    DeleteFileW(Output);
    ok(Text != NULL, "The caption child wrote nothing\n");
    if (!Text)
        return;
    trace("%s", Text);
    ok(strstr(Text, "size 1 ") != NULL, "The Breeze caption buttons are not two KDecoration grid units square\n");
    ok(strstr(Text, "spacing 1 ") != NULL, "The Breeze caption buttons are not two small spacings apart\n");
    ok(strstr(Text, "margin 1\n") != NULL, "The Breeze close button is not two small spacings from the top right\n");
    ok(strstr(Text, "resizeonly") != NULL && strstr(Text, "resizeonly 1 ") != NULL,
       "A Breeze window does not mark its frame as resize-only for the compositor\n");
    ok(strstr(Text, "bounds 1\n") != NULL,
       "The extended frame bounds of a Breeze window include its invisible resize borders\n");
    HeapFree(GetProcessHeap(), 0, Text);
}

static VOID
TestSelectionChangeInRunningProcess(VOID)
{
    static const PCWSTR Names[3] = { LNT_THEME_VALUE_COLORS, LNT_THEME_VALUE_WIDGETSTYLE, LNT_THEME_VALUE_WIDGETS };
    WCHAR Output[MAX_PATH], Saved[3][MAX_PATH];
    ULONG Strokes[3] = { 0, 0, MAXDWORD };
    BOOL Had[3];
    DWORD Size, Read = 0;
    HANDLE File;
    HKEY Key;

    if (RegCreateKeyExW(HKEY_CURRENT_USER, LNT_THEME_KEY, 0, NULL, 0, KEY_ALL_ACCESS, NULL, &Key, NULL) != ERROR_SUCCESS)
    {
        ok(0, "The theme key could not be created\n");
        return;
    }
    for (UINT i = 0; i < 3; i++)
    {
        Size = sizeof(Saved[i]);
        Had[i] = RegQueryValueExW(Key, Names[i], NULL, NULL, (LPBYTE)Saved[i], &Size) == ERROR_SUCCESS;
        RegDeleteValueW(Key, Names[i]);
    }
    GetTempPathW(_countof(Output), Output);
    lstrcatW(Output, L"lntreload.bin");
    ok(RunChild(L"LNTTHEME_RELOAD", Output), "The selection change child failed\n");
    for (UINT i = 0; i < 3; i++)
    {
        if (Had[i])
            RegSetValueExW(Key, Names[i], 0, REG_SZ, (const BYTE *)Saved[i], (lstrlenW(Saved[i]) + 1) * sizeof(WCHAR));
        else
            RegDeleteValueW(Key, Names[i]);
    }
    RegCloseKey(Key);
    File = CreateFileW(Output, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    if (File != INVALID_HANDLE_VALUE)
    {
        ReadFile(File, Strokes, sizeof(Strokes), &Read, NULL);
        CloseHandle(File);
        DeleteFileW(Output);
    }
    ok(Read == sizeof(Strokes), "The selection change child wrote %lu bytes\n", Read);
    ok(Strokes[0] != Strokes[1],
       "A running process kept drawing the old caption button (0x%08lx) after Breeze was selected (0x%08lx)\n",
       Strokes[0], Strokes[1]);
    ok(Strokes[2] == 0, "The inactive close button differs from Breeze in %lu pixels\n", Strokes[2]);
}

static VOID
TestDefaultStyleProperties(VOID)
{
    static const struct
    {
        PCSTR Name;
        BOOL Dark;
        const char *const *Reference;
    } Modes[] = { { "light", FALSE, DefaultPropertiesLight }, { "dark", TRUE, DefaultPropertiesDark } };
    WCHAR Path[MAX_PATH];

    GetTempPathW(_countof(Path), Path);
    lstrcatW(Path, L"lntprop.txt");
    for (UINT Mode = 0; Mode < _countof(Modes); Mode++)
    {
        char *Text, *Values, *Bitmaps;

        SetEnvironmentVariableW(L"LNTTHEME_DARK", Modes[Mode].Dark ? L"1" : NULL);
        ok(RunChild(L"LNTTHEME_PROPERTIES", Path), "%s: the property run failed\n", Modes[Mode].Name);
        SetEnvironmentVariableW(L"LNTTHEME_DARK", NULL);
        Text = ReadText(Path);
        ok(Text != NULL, "%s: the property run produced no output\n", Modes[Mode].Name);
        if (!Text)
            continue;
        Values = strstr(Text, "values ");
        Bitmaps = strstr(Text, "bitmaps ");
        ok(Values && strtoul(Values + 7, NULL, 10) > 0, "%s: no property value came from the engine\n",
           Modes[Mode].Name);
        ok(Bitmaps && strtoul(Bitmaps + 8, NULL, 10) > 0, "%s: no bitmap came from the engine\n", Modes[Mode].Name);
        ok(strstr(Text, "EXPLORERBAR 1 id 210 hr 00000000 h 0 w 700 ") != NULL,
           "%s: the bold explorer bar header font is read as regular\n", Modes[Mode].Name);
        CompareWithReference(Text, Modes[Mode].Reference, "properties", Modes[Mode].Name);
        HeapFree(GetProcessHeap(), 0, Text);
    }
    DeleteFileW(Path);
}

static VOID
CompareDefaultStyleMetrics(BOOL Switch)
{
    PCSTR Name = Switch ? "switch" : "reapply";
    WCHAR Path[MAX_PATH];
    char *Text, *Values;

    GetTempPathW(_countof(Path), Path);
    lstrcatW(Path, L"lntmetric.txt");
    SetEnvironmentVariableW(L"LNTTHEME_SWITCH", Switch ? L"1" : NULL);
    ok(RunChild(L"LNTTHEME_METRICS", Path), "%s: the metric run failed\n", Name);
    SetEnvironmentVariableW(L"LNTTHEME_SWITCH", NULL);
    Text = ReadText(Path);
    ok(Text != NULL, "%s: the metric run produced no output\n", Name);
    if (Text)
    {
        Values = strstr(Text, "values ");
        ok(strstr(Text, "result 00000000 ") != NULL, "%s: the theme was not applied\n", Name);
        ok(Values && strtoul(Values + 7, NULL, 10) > 0, "%s: no theme metric came from the engine\n", Name);
        CompareWithReference(Text, Switch ? DefaultMetricsSwitch : DefaultMetricsReapply, "metrics", Name);
        HeapFree(GetProcessHeap(), 0, Text);
    }
    DeleteFileW(Path);
}

static VOID
TestDefaultStyleMetrics(VOID)
{
    CompareDefaultStyleMetrics(FALSE);
    CompareDefaultStyleMetrics(TRUE);
}

static const BYTE ProbePng[] = {
    0x89, 0x50, 0x4e, 0x47, 0x0d, 0x0a, 0x1a, 0x0a, 0x00, 0x00, 0x00, 0x0d, 0x49, 0x48, 0x44, 0x52, 0x00, 0x00, 0x00,
    0x02, 0x00, 0x00, 0x00, 0x02, 0x08, 0x06, 0x00, 0x00, 0x00, 0x72, 0xb6, 0x0d, 0x24, 0x00, 0x00, 0x00, 0x14, 0x49,
    0x44, 0x41, 0x54, 0x78, 0x9c, 0x63, 0xf8, 0xcf, 0xc0, 0xf0, 0x1f, 0x08, 0x1b, 0x18, 0xc0, 0x34, 0x10, 0x00, 0x00,
    0x3f, 0xd7, 0x08, 0x79, 0x8f, 0x13, 0x8a, 0x8a, 0x00, 0x00, 0x00, 0x00, 0x49, 0x45, 0x4e, 0x44, 0xae, 0x42, 0x60,
    0x82 };

static VOID
TestMsstylesPngImage(VOID)
{
    typedef HRESULT(WINAPI * PFN_OPEN)(PCWSTR, PCWSTR, PCWSTR, HLNTMSSTYLES *);
    typedef VOID(WINAPI * PFN_CLOSE)(HLNTMSSTYLES);
    typedef HBITMAP(WINAPI * PFN_BITMAP)(HLNTMSSTYLES, PCWSTR, BOOL *, BOOL *);
    static const ULONG Expected[2][2] = { { 0xFFFF0000, 0x80008000 }, { 0x00000000, 0xFFFFFFFF } };
    HMODULE Engine = LoadLibraryW(L"lnttheme.dll");
    PFN_OPEN pOpen = Engine ? (PFN_OPEN)GetProcAddress(Engine, "LntThemeOpenMsstyles") : NULL;
    PFN_CLOSE pClose = Engine ? (PFN_CLOSE)GetProcAddress(Engine, "LntThemeCloseMsstyles") : NULL;
    PFN_BITMAP pBitmap = Engine ? (PFN_BITMAP)GetProcAddress(Engine, "LntThemeGetMsstylesBitmap") : NULL;
    WCHAR Source[MAX_PATH], Path[MAX_PATH];
    HLNTMSSTYLES Theme = NULL;
    BOOL HasAlpha = FALSE, HasDefault = TRUE;
    HANDLE Update;
    HBITMAP Bitmap;
    DIBSECTION Dib;

    ok(pOpen && pClose && pBitmap, "The theme engine exports are missing\n");
    if (!pOpen || !pClose || !pBitmap)
        return;
    ExpandEnvironmentStringsW(L"%SystemRoot%\\Resources\\Themes\\Aero\\aero.msstyles", Source, _countof(Source));
    GetTempPathW(_countof(Path), Path);
    lstrcatW(Path, L"lntpng.msstyles");
    ok(CopyFileW(Source, Path, FALSE), "The visual style could not be copied: %lu\n", GetLastError());
    Update = BeginUpdateResourceW(Path, FALSE);
    ok(Update != NULL, "BeginUpdateResourceW failed: %lu\n", GetLastError());
    if (!Update)
        return;
    ok(UpdateResourceW(Update, L"IMAGE", L"TEST_PROBE_PNG", MAKELANGID(LANG_NEUTRAL, SUBLANG_NEUTRAL), (PVOID)ProbePng,
                       sizeof(ProbePng)),
       "UpdateResourceW failed: %lu\n", GetLastError());
    ok(EndUpdateResourceW(Update, FALSE), "EndUpdateResourceW failed: %lu\n", GetLastError());
    ok(pOpen(Path, NULL, NULL, &Theme) == S_OK && Theme, "The visual style with a PNG image did not open\n");
    if (Theme)
    {
        Bitmap = pBitmap(Theme, L"Test\\Probe.png", &HasAlpha, &HasDefault);
        ok(Bitmap != NULL, "The PNG image of the visual style was not loaded\n");
        if (Bitmap && GetObjectW(Bitmap, sizeof(Dib), &Dib) == sizeof(Dib))
        {
            const ULONG *Bits = Dib.dsBm.bmBits;
            LONG Height = labs(Dib.dsBmih.biHeight);

            ok(Dib.dsBm.bmBitsPixel == 32 && Dib.dsBmih.biWidth == 2 && Height == 2,
               "The PNG image is %ldx%ld at %u bits\n", Dib.dsBmih.biWidth, Height, Dib.dsBm.bmBitsPixel);
            ok(HasAlpha, "The PNG image reports no alpha\n");
            ok(!HasDefault, "The PNG image uses the default transparent colour\n");
            for (LONG Y = 0; Bits && Y < 2 && Dib.dsBm.bmBitsPixel == 32 && Height == 2; Y++)
            {
                for (LONG X = 0; X < 2; X++)
                {
                    LONG Row = Dib.dsBmih.biHeight > 0 ? 1 - Y : Y;

                    ok(Bits[Row * 2 + X] == Expected[Y][X], "PNG pixel %ld,%ld is 0x%08lx instead of 0x%08lx\n", X, Y,
                       Bits[Row * 2 + X], Expected[Y][X]);
                }
            }
        }
        pClose(Theme);
    }
    DeleteFileW(Path);
}

static VOID
TestClassicStyle(VOID)
{
    WCHAR Path[MAX_PATH];
    char *Text;

    GetTempPathW(_countof(Path), Path);
    lstrcatW(Path, L"lntclassic.txt");
    ok(RunChild(L"LNTTHEME_CLASSIC", Path), "The classic theme run failed\n");
    Text = ReadText(Path);
    ok(Text != NULL, "The classic theme run produced no output\n");
    if (Text)
    {
        CompareWithReference(Text, ClassicResults, "classic", "theme");
        HeapFree(GetProcessHeap(), 0, Text);
    }
    DeleteFileW(Path);
}

static BOOL
InstallFontTheme(PCWSTR Id, const char *Defaults)
{
    WCHAR Path[MAX_PATH];

    ExpandEnvironmentStringsW(L"%LOCALAPPDATA%\\KDE", Path, _countof(Path));
    CreateDirectoryW(Path, NULL);
    lstrcatW(Path, L"\\plasma");
    CreateDirectoryW(Path, NULL);
    lstrcatW(Path, L"\\look-and-feel");
    CreateDirectoryW(Path, NULL);
    lstrcatW(Path, L"\\");
    lstrcatW(Path, Id);
    CreateDirectoryW(Path, NULL);
    lstrcatW(Path, L"\\contents");
    CreateDirectoryW(Path, NULL);
    lstrcatW(Path, L"\\defaults");
    return WriteFile2(Path, Defaults, lstrlenA(Defaults));
}

static VOID
TestGlobalThemeFont(VOID)
{
    typedef HRESULT(WINAPI * PFN_APPLY)(PCWSTR);
    typedef HRESULT(WINAPI * PFN_CLEAR)(VOID);
    HMODULE Engine = LoadLibraryW(L"lnttheme.dll");
    PFN_APPLY pApply = Engine ? (PFN_APPLY)GetProcAddress(Engine, "LntThemeApplyGlobalTheme") : NULL;
    PFN_CLEAR pClear = Engine ? (PFN_CLEAR)GetProcAddress(Engine, "LntThemeClearSelection") : NULL;
    NONCLIENTMETRICSW Before = { sizeof(Before) }, Applied = { sizeof(Applied) }, After = { sizeof(After) };
    LOGFONTW IconBefore, IconApplied, IconAfter;
    HDC Screen = GetDC(NULL);
    INT Height = -MulDiv(11, GetDeviceCaps(Screen, LOGPIXELSY), 72);

    ReleaseDC(NULL, Screen);
    ok(pApply && pClear, "The theme engine exports are missing\n");
    if (!pApply || !pClear)
        return;
    ok(InstallFontTheme(L"org.lnttest.font", "[kdeglobals][General]\nfont=FreeSans,11,-1,5,700,0,0,0,0,0\n"),
       "The font theme could not be installed\n");
    ok(InstallFontTheme(L"org.lnttest.nofont", "[kdeglobals][General]\nfont=LntNoSuchFamily,11,-1,5,400,0,0,0,0,0\n"),
       "The missing font theme could not be installed\n");
    SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(Before), &Before, 0);
    SystemParametersInfoW(SPI_GETICONTITLELOGFONT, sizeof(IconBefore), &IconBefore, 0);

    ok(pApply(L"org.lnttest.font") == S_OK, "The font theme was not applied\n");
    SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(Applied), &Applied, 0);
    SystemParametersInfoW(SPI_GETICONTITLELOGFONT, sizeof(IconApplied), &IconApplied, 0);
    ok(!lstrcmpW(Applied.lfMessageFont.lfFaceName, L"FreeSans") && Applied.lfMessageFont.lfHeight == Height &&
           Applied.lfMessageFont.lfWeight == FW_BOLD,
       "The message font is %ls %ld %ld instead of the KDE font FreeSans %d bold\n", Applied.lfMessageFont.lfFaceName,
       Applied.lfMessageFont.lfHeight, Applied.lfMessageFont.lfWeight, Height);
    ok(!lstrcmpW(Applied.lfCaptionFont.lfFaceName, L"FreeSans") && !lstrcmpW(Applied.lfMenuFont.lfFaceName, L"FreeSans") &&
           !lstrcmpW(Applied.lfStatusFont.lfFaceName, L"FreeSans") &&
           !lstrcmpW(Applied.lfSmCaptionFont.lfFaceName, L"FreeSans") && !lstrcmpW(IconApplied.lfFaceName, L"FreeSans"),
       "The caption %ls, menu %ls, status %ls, small caption %ls or icon title %ls font is not the KDE font\n",
       Applied.lfCaptionFont.lfFaceName, Applied.lfMenuFont.lfFaceName, Applied.lfStatusFont.lfFaceName,
       Applied.lfSmCaptionFont.lfFaceName, IconApplied.lfFaceName);

    ok(pClear() == S_OK, "The selection was not cleared\n");
    SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(After), &After, 0);
    SystemParametersInfoW(SPI_GETICONTITLELOGFONT, sizeof(IconAfter), &IconAfter, 0);
    ok(!lstrcmpW(After.lfMessageFont.lfFaceName, Before.lfMessageFont.lfFaceName) &&
           After.lfMessageFont.lfHeight == Before.lfMessageFont.lfHeight &&
           After.lfMessageFont.lfWeight == Before.lfMessageFont.lfWeight &&
           !lstrcmpW(After.lfCaptionFont.lfFaceName, Before.lfCaptionFont.lfFaceName) &&
           !lstrcmpW(IconAfter.lfFaceName, IconBefore.lfFaceName),
       "Clearing the theme left the message font %ls %ld instead of %ls %ld\n", After.lfMessageFont.lfFaceName,
       After.lfMessageFont.lfHeight, Before.lfMessageFont.lfFaceName, Before.lfMessageFont.lfHeight);

    ok(pApply(L"org.lnttest.nofont") == S_OK, "The missing font theme was not applied\n");
    SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(Applied), &Applied, 0);
    ok(!lstrcmpW(Applied.lfMessageFont.lfFaceName, Before.lfMessageFont.lfFaceName) &&
           Applied.lfMessageFont.lfHeight == Before.lfMessageFont.lfHeight,
       "A font that is not installed replaced the message font with %ls %ld\n", Applied.lfMessageFont.lfFaceName,
       Applied.lfMessageFont.lfHeight);
    pClear();

    ok(InstallFontTheme(L"org.lnttest.defaultfont", "[kdeglobals][General]\nfixed=Hack,10,-1,5,400,0,0,0,0,0\n"),
       "The theme without a font could not be installed\n");
    ok(pApply(L"org.lnttest.defaultfont") == S_OK, "The theme without a font was not applied\n");
    SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(Applied), &Applied, 0);
    Screen = GetDC(NULL);
    Height = -(LONG)(10.0 * GetDeviceCaps(Screen, LOGPIXELSY) / 72.0 + 0.5);
    ReleaseDC(NULL, Screen);
    ok(!lstrcmpW(Applied.lfMessageFont.lfFaceName, L"Noto Sans") && Applied.lfMessageFont.lfHeight == Height &&
           Applied.lfMessageFont.lfWeight == FW_NORMAL,
       "A theme without a font set the message font %ls %ld %ld instead of the Plasma default Noto Sans %d\n",
       Applied.lfMessageFont.lfFaceName, Applied.lfMessageFont.lfHeight, Applied.lfMessageFont.lfWeight, Height);
    pClear();
}

static VOID
TestBreezeTitleBar(VOID)
{
    typedef HRESULT(WINAPI * PFN_APPLY)(PCWSTR);
    typedef HRESULT(WINAPI * PFN_CLEAR)(VOID);
    static const MAT2 Identity = { { 0, 1 }, { 0, 0 }, { 0, 0 }, { 0, 1 } };
    HMODULE Engine = LoadLibraryW(L"lnttheme.dll");
    PFN_APPLY pApply = Engine ? (PFN_APPLY)GetProcAddress(Engine, "LntThemeApplyGlobalTheme") : NULL;
    PFN_CLEAR pClear = Engine ? (PFN_CLEAR)GetProcAddress(Engine, "LntThemeClearSelection") : NULL;
    NONCLIENTMETRICSW Before = { sizeof(Before) }, Applied = { sizeof(Applied) }, After = { sizeof(After) };
    LOGFONTW Logical;
    GLYPHMETRICS Glyph;
    TEXTMETRICW Text;
    HDC Screen;
    HFONT Font;
    HGDIOBJ Old;
    INT Dpi, Grid, Small, Button, Margin, FontHeight, Title;

    ok(pApply && pClear, "The theme engine exports are missing\n");
    if (!pApply || !pClear)
        return;
    ok(InstallFontTheme(L"org.lnttest.breezedeco", "[kdeglobals][KDE]\nwidgetStyle=Breeze\n"),
       "The Breeze decoration theme could not be installed\n");
    SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(Before), &Before, 0);
    ok(pApply(L"org.lnttest.breezedeco") == S_OK, "The Breeze decoration theme was not applied\n");
    SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(Applied), &Applied, 0);

    Screen = GetDC(NULL);
    Dpi = GetDeviceCaps(Screen, LOGPIXELSY);
    Logical = Applied.lfCaptionFont;
    Logical.lfHeight = MulDiv(Logical.lfHeight, 96, Dpi);
    Font = CreateFontIndirectW(&Logical);
    Old = SelectObject(Screen, Font);
    GetGlyphOutlineW(Screen, L'M', GGO_METRICS, &Glyph, 0, NULL, &Identity);
    SelectObject(Screen, Old);
    DeleteObject(Font);
    Font = CreateFontIndirectW(&Applied.lfCaptionFont);
    Old = SelectObject(Screen, Font);
    GetTextMetricsW(Screen, &Text);
    SelectObject(Screen, Old);
    DeleteObject(Font);
    ReleaseDC(NULL, Screen);
    Grid = (INT)Glyph.gmBlackBoxY + ((INT)Glyph.gmBlackBoxY % 2);
    Small = Grid / 4 > 2 ? Grid / 4 : 2;
    Button = MulDiv(2 * Grid, Dpi, 96);
    Margin = MulDiv(2 * Small, Dpi, 96);
    FontHeight = Text.tmAscent + Text.tmDescent;
    Title = Margin + (FontHeight > Button ? FontHeight : Button) + Margin;
    ok(GetSystemMetrics(SM_CYCAPTION) == Title,
       "A Breeze title bar is %d pixels, KDE gives two margins of %d around max(font %d, button %d) = %d\n",
       GetSystemMetrics(SM_CYCAPTION), Margin, FontHeight, Button, Title);

    ok(pClear() == S_OK, "The selection was not cleared\n");
    SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(After), &After, 0);
    ok(After.iCaptionHeight == Before.iCaptionHeight, "Clearing Breeze left the caption height at %d instead of %d\n",
       After.iCaptionHeight, Before.iCaptionHeight);
}

static ULONG
HashDib(HDC Memory, HBITMAP Bitmap, const ULONG *Bits, LONG Count)
{
    GdiFlush();
    return HashBytes(2166136261u, Bits, Count * sizeof(ULONG));
}

static VOID
WriteLine(HANDLE File, const char *Line)
{
    DWORD Written;

    WriteFile(File, Line, lstrlenA(Line), &Written, NULL);
}

static VOID
RenderClassic(PCWSTR Output)
{
    typedef HRESULT(WINAPI *PFN_SET_STYLE)(LPCWSTR, LPCWSTR, LPCWSTR, DWORD);
    static const UINT Buttons[] = { DFCS_CAPTIONCLOSE, DFCS_CAPTIONMIN, DFCS_CAPTIONMAX, DFCS_CAPTIONRESTORE,
                                    DFCS_CAPTIONHELP };
    HANDLE File = CreateFileW(Output, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    PFN_SET_STYLE pSetStyle =
        (PFN_SET_STYLE)GetProcAddress(LoadLibraryW(L"uxtheme.dll"), MAKEINTRESOURCEA(65));
    WCHAR Path[MAX_PATH], ColorName[MAX_PATH], SizeName[MAX_PATH];
    NONCLIENTMETRICSW Metrics = { sizeof(Metrics) };
    BITMAPINFO Info = { { sizeof(BITMAPINFOHEADER), 200, -120, 1, 32, BI_RGB } };
    ULONG *Bits = NULL, Hash;
    HDC Memory = CreateCompatibleDC(NULL);
    HBITMAP Bitmap = CreateDIBSection(Memory, &Info, DIB_RGB_COLORS, (PVOID *)&Bits, NULL, 0);
    HGDIOBJ Old = SelectObject(Memory, Bitmap);
    HTHEME Theme = OpenThemeData(NULL, L"BUTTON");
    char Line[128];
    HWND Window;
    RECT Rect;

    if (File == INVALID_HANDLE_VALUE || !pSetStyle || !Bits)
        ExitProcess(1);
    if (Theme)
        CloseThemeData(Theme);
    if (!IsAppThemed() || FAILED(GetCurrentThemeName(Path, _countof(Path), ColorName, _countof(ColorName), SizeName,
                                                     _countof(SizeName))))
        ExitProcess(2);
    pSetStyle(NULL, NULL, NULL, 0);
    wsprintfA(Line, "active %d\n", IsThemeActive());
    WriteLine(File, Line);
    for (INT Index = 0; Index <= COLOR_MENUBAR; Index++)
    {
        wsprintfA(Line, "color %d %06lx\n", Index, GetSysColor(Index));
        WriteLine(File, Line);
    }
    SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(Metrics), &Metrics, 0);
    wsprintfA(Line, "metrics %d %d %d %d %d %d %d %ls\n", Metrics.iBorderWidth, Metrics.iScrollWidth,
              Metrics.iCaptionWidth, Metrics.iCaptionHeight, Metrics.iMenuHeight, Metrics.lfCaptionFont.lfHeight,
              Metrics.lfCaptionFont.lfWeight, Metrics.lfCaptionFont.lfFaceName);
    WriteLine(File, Line);
    for (UINT Index = 0; Index < _countof(Buttons); Index++)
    {
        SetRect(&Rect, 0, 0, 18, 16);
        FillRect(Memory, &Rect, GetSysColorBrush(COLOR_WINDOW));
        DrawFrameControl(Memory, &Rect, DFC_CAPTION, Buttons[Index]);
        DrawFrameControl(Memory, &Rect, DFC_CAPTION, Buttons[Index] | DFCS_PUSHED);
        Hash = HashDib(Memory, Bitmap, Bits, 200 * 120);
        wsprintfA(Line, "caption %u %08lx\n", Buttons[Index], Hash);
        WriteLine(File, Line);
    }
    SetRect(&Rect, 0, 0, 200, 120);
    FillRect(Memory, &Rect, GetSysColorBrush(COLOR_BTNFACE));
    SetRect(&Rect, 10, 10, 90, 50);
    DrawEdge(Memory, &Rect, EDGE_RAISED, BF_RECT);
    SetRect(&Rect, 100, 10, 190, 50);
    DrawEdge(Memory, &Rect, EDGE_SUNKEN, BF_RECT);
    wsprintfA(Line, "edges %08lx\n", HashDib(Memory, Bitmap, Bits, 200 * 120));
    WriteLine(File, Line);
    Window = CreateWindowExW(0, L"STATIC", L"Classic", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 40, 40, 200, 120, NULL,
                             NULL, GetModuleHandleW(NULL), NULL);
    if (Window)
    {
        SetRect(&Rect, 0, 0, 200, 120);
        FillRect(Memory, &Rect, GetSysColorBrush(COLOR_WINDOW));
        PrintWindow(Window, Memory, 0);
        wsprintfA(Line, "window %08lx\n", HashDib(Memory, Bitmap, Bits, 200 * 120));
        WriteLine(File, Line);
        DestroyWindow(Window);
    }
    pSetStyle(Path, ColorName, SizeName, 0);
    wsprintfA(Line, "restored %d\n", IsThemeActive());
    WriteLine(File, Line);
    SelectObject(Memory, Old);
    DeleteObject(Bitmap);
    DeleteDC(Memory);
    CloseHandle(File);
}

START_TEST(lnttheme)
{
    WCHAR RenderOutput[MAX_PATH];

    if (GetEnvironmentVariableW(L"LNTTHEME_RENDER", RenderOutput, _countof(RenderOutput)))
    {
        RenderThemeParts(RenderOutput);
        return;
    }
    if (GetEnvironmentVariableW(L"LNTTHEME_CLASSIC", RenderOutput, _countof(RenderOutput)))
    {
        RenderClassic(RenderOutput);
        return;
    }
    if (GetEnvironmentVariableW(L"LNTTHEME_METRICS", RenderOutput, _countof(RenderOutput)))
    {
        RenderThemeMetrics(RenderOutput);
        return;
    }
    if (GetEnvironmentVariableW(L"LNTTHEME_PROPERTIES", RenderOutput, _countof(RenderOutput)))
    {
        RenderThemeProperties(RenderOutput);
        return;
    }
    if (GetEnvironmentVariableW(L"LNTTHEME_CAPTION", RenderOutput, _countof(RenderOutput)))
    {
        RenderBreezeCaption(RenderOutput);
        return;
    }
    if (GetEnvironmentVariableW(L"LNTTHEME_RELOAD", RenderOutput, _countof(RenderOutput)))
    {
        RenderSelectionChange(RenderOutput);
        return;
    }
    if (GetEnvironmentVariableW(L"LNTTHEME_BREEZE", RenderOutput, _countof(RenderOutput)))
    {
        RenderBreezeParts(RenderOutput);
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
    TestStyleBlurBehind();
    TestWidgets();
    TestUxthemeButton();
    TestDefaultStyleFidelity();
    TestMsstylesPngImage();
    TestDefaultStyleProperties();
    TestDefaultStyleMetrics();
    TestClassicStyle();
    TestGlobalThemeFont();
    TestBreezeTitleBar();
    TestThemeSelection();
    TestShippedBreeze();
    TestBreezeControls();
    TestSelectionChangeInRunningProcess();
    TestBreezeCaptionLayout();
    TestTaskbar();
}
