/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Colour schemes and frames of the theme engine against what KDE renders for the same theme
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <math.h>
#include <zlib.h>
#include <stdlib.h>
#include <string.h>
#include <wingdi.h>
#include <winuser.h>
#include <winreg.h>
#include <winnls.h>
#include <shellapi.h>
#include <propsys.h>
#include <commctrl.h>
#include <uxtheme.h>
#include <vssym32.h>
#include <dwmapi.h>
#include <libernt/lnttheme.h>
#include <libernt/dwmframe.h>
#include <libernt/lntspi.h>
#include <libernt/colorscheme.h>
#include <dwmapi.h>
#include <libernt/shelltoast.h>
#include <libernt/mediasession.h>

#include "fixture.h"
#include "events.h"
#include "reference.h"
#include "breezeref.h"
#include "defaultref.h"
#include "classicref.h"

#define COBJMACROS
#include <objbase.h>
#include <initguid.h>
#include <mmdeviceapi.h>
#include <functiondiscoverykeys_devpkey.h>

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
           WriteFixtureFile(L"widgets\\parity.svg", FixtureParity, sizeof(FixtureParity) - 1) &&
           WriteFixtureFile(L"widgets\\elements.svg", FixtureElements, sizeof(FixtureElements) - 1) &&
           WriteFixtureFile(L"widgets\\packed.svgz", FixturePacked, sizeof(FixturePacked));
}

static BOOL
WriteInflatedFixture(PCWSTR Name, SIZE_T Padding)
{
    SIZE_T Size = sizeof(FixtureFrame) - 1 + Padding, Bound;
    PBYTE Plain, Packed;
    z_stream Stream = { 0 };
    BOOL Ok = FALSE;

    if (deflateInit2(&Stream, Z_BEST_SPEED, Z_DEFLATED, 16 + MAX_WBITS, 8, Z_DEFAULT_STRATEGY) != Z_OK)
        return FALSE;
    Bound = deflateBound(&Stream, (uLong)Size);
    Plain = VirtualAlloc(NULL, Size, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    Packed = VirtualAlloc(NULL, Bound, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (Plain && Packed)
    {
        CopyMemory(Plain, FixtureFrame, sizeof(FixtureFrame) - 1);
        FillMemory(Plain + sizeof(FixtureFrame) - 1, Padding, '\n');
        Stream.next_in = Plain;
        Stream.avail_in = (uInt)Size;
        Stream.next_out = Packed;
        Stream.avail_out = (uInt)Bound;
        Ok = deflate(&Stream, Z_FINISH) == Z_STREAM_END && WriteFixtureFile(Name, Packed, (DWORD)Stream.total_out);
    }
    deflateEnd(&Stream);
    if (Plain)
        VirtualFree(Plain, 0, MEM_RELEASE);
    if (Packed)
        VirtualFree(Packed, 0, MEM_RELEASE);
    return Ok;
}

static VOID
TestPackedSize(VOID)
{
    static const struct { PCWSTR File, Image; SIZE_T Padding; BOOL Loads; } Cases[] =
    {
        { L"widgets\\short.svgz", L"widgets/short", 4096, TRUE },
        { L"widgets\\long.svgz", L"widgets/long", 64 * 1024 * 1024, FALSE },
    };
    HLNTSTYLE Style = NULL;
    WCHAR Path[MAX_PATH];
    UINT Index;

    ok(pOpenStyle(FixtureRoot, NULL, 0, &Style) == S_OK && Style, "The fixture style was not opened\n");
    if (!Style)
        return;
    for (Index = 0; Index < _countof(Cases); Index++)
    {
        HBITMAP Bitmap = NULL;
        HRESULT Result;

        ok(WriteInflatedFixture(Cases[Index].File, Cases[Index].Padding), "%ls was not written\n", Cases[Index].File);
        Result = pRender(Style, Cases[Index].Image, NULL, LNT_FRAME_BORDER_ALL, 40, 40, 96, LntColorSetWindow,
                         LntSvgStatusNormal, &Bitmap);
        ok((Result == S_OK && Bitmap) == Cases[Index].Loads, "An image with %Iu bytes more than needed gave 0x%lx\n",
           (size_t)Cases[Index].Padding, Result);
        if (Bitmap)
            DeleteObject(Bitmap);
        wsprintfW(Path, L"%s\\%s", FixtureRoot, Cases[Index].File);
        DeleteFileW(Path);
    }
    pCloseStyle(Style);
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

typedef HRESULT(WINAPI *PFN_DRAWELEMENT)(HLNTSTYLE, HDC, const RECT *, PCWSTR, PCWSTR, LNT_COLOR_SET, LNT_SVG_STATUS);
typedef HRESULT(WINAPI *PFN_ELEMENTSIZE)(HLNTSTYLE, PCWSTR, PCWSTR, UINT, SIZE *);

static VOID
TestTurnedBackLines(HLNTSTYLE Style, HDC Dc, PFN_DRAWELEMENT pDrawElement)
{
    static const PCWSTR Elements[2] = { L"turnright", L"turnleft" };
    BITMAPINFO Info = { { sizeof(BITMAPINFOHEADER), 20, -10, 1, 32, BI_RGB } };
    RECT Rect = { 0, 0, 20, 10 };
    ULONG Pixels[2][10][20];
    UINT Differences = 0;

    for (UINT i = 0; i < _countof(Elements); i++)
    {
        ULONG *Bits = NULL;
        HBITMAP Bitmap = CreateDIBSection(Dc, &Info, DIB_RGB_COLORS, (void **)&Bits, NULL, 0);
        HBITMAP Old;
        HRESULT Result;

        ok(Bitmap && Bits, "Element %ls: the bitmap could not be created\n", Elements[i]);
        if (!Bitmap || !Bits)
            return;
        ZeroMemory(Bits, sizeof(Pixels[i]));
        Old = SelectObject(Dc, Bitmap);
        Result = pDrawElement(Style, Dc, &Rect, L"widgets/elements", Elements[i], LntColorSetWindow, LntSvgStatusNormal);
        ok(Result == S_OK, "Element %ls: drawing returned 0x%lx\n", Elements[i], Result);
        GdiFlush();
        CopyMemory(Pixels[i], Bits, sizeof(Pixels[i]));
        SelectObject(Dc, Old);
        DeleteObject(Bitmap);
    }
    ok(Pixels[0][5][15] == 0xFF232629, "The round end of a line that turns back is 0x%08lx\n", Pixels[0][5][15]);
    for (UINT Y = 0; Y < 10; Y++)
    {
        for (UINT X = 0; X < 20; X++)
            Differences += ChannelDistance(Pixels[0][Y][X], Pixels[1][Y][19 - X]) > 1;
    }
    ok(Differences == 0, "A line that turns back on the left differs from one on the right in %u pixels\n", Differences);
}

static VOID
TestElements(VOID)
{
    HMODULE Engine = GetModuleHandleW(L"lnttheme.dll");
    PFN_DRAWELEMENT pDrawElement = (PFN_DRAWELEMENT)GetProcAddress(Engine, "LntThemeDrawElement");
    PFN_ELEMENTSIZE pElementSize = (PFN_ELEMENTSIZE)GetProcAddress(Engine, "LntThemeGetElementSize");
    HLNTSTYLE Style = NULL;
    HRESULT Result;
    HDC Dc;

    ok(pDrawElement && pElementSize, "lnttheme.dll misses the element exports\n");
    if (!pDrawElement || !pElementSize)
        return;
    Result = pOpenStyle(FixtureRoot, NULL, 0, &Style);
    ok(Result == S_OK && Style, "Opening the style returned 0x%lx\n", Result);
    if (!Style)
        return;
    Dc = CreateCompatibleDC(NULL);
    for (UINT Case = 0; Case < _countof(ReferenceElements); Case++)
    {
        BITMAPINFO Info = { 0 };
        RECT Rect = { 0, 0, ReferenceElements[Case].Width, ReferenceElements[Case].Height };
        ULONG *Bits = NULL;
        HBITMAP Bitmap, Old;
        UINT Mismatches = 0;
        SIZE_T Count = (SIZE_T)ReferenceElements[Case].Width * ReferenceElements[Case].Height;

        Info.bmiHeader.biSize = sizeof(Info.bmiHeader);
        Info.bmiHeader.biWidth = ReferenceElements[Case].Width;
        Info.bmiHeader.biHeight = -ReferenceElements[Case].Height;
        Info.bmiHeader.biPlanes = 1;
        Info.bmiHeader.biBitCount = 32;
        Bitmap = CreateDIBSection(Dc, &Info, DIB_RGB_COLORS, (void **)&Bits, NULL, 0);
        ok(Bitmap && Bits, "Element %ls: the bitmap could not be created\n", ReferenceElements[Case].Element);
        if (!Bitmap || !Bits)
            continue;
        ZeroMemory(Bits, Count * sizeof(*Bits));
        Old = SelectObject(Dc, Bitmap);
        Result = pDrawElement(Style, Dc, &Rect, L"widgets/elements", ReferenceElements[Case].Element, LntColorSetWindow,
                              LntSvgStatusNormal);
        ok(Result == S_OK, "Element %ls: drawing returned 0x%lx\n", ReferenceElements[Case].Element, Result);
        GdiFlush();
        for (SIZE_T i = 0; i < Count; i++)
        {
            ULONG Expected = ReferencePixel(ReferenceElements[Case].Runs, ReferenceElements[Case].Count, i);

            if (ChannelDistance(Bits[i], Expected) > ReferenceElements[Case].Tolerance && Mismatches++ < 4)
                ok(0, "Element %ls: pixel %Iu,%Iu is 0x%08lx instead of 0x%08lx\n", ReferenceElements[Case].Element,
                   (size_t)i % ReferenceElements[Case].Width, (size_t)i / ReferenceElements[Case].Width, Bits[i], Expected);
        }
        ok(Mismatches == 0, "Element %ls: %u pixels differ from KDE\n", ReferenceElements[Case].Element, Mismatches);
        SelectObject(Dc, Old);
        DeleteObject(Bitmap);
    }

    for (UINT Case = 0; Case < _countof(ReferenceElementSizes); Case++)
    {
        SIZE Size = { 0, 0 };

        Result = pElementSize(Style, L"widgets/elements", ReferenceElementSizes[Case].Element, 96, &Size);
        if (ReferenceElementSizes[Case].Width < 0)
        {
            ok(Result == S_FALSE, "Element %ls: KDE has no such element, the size query returned 0x%lx\n",
               ReferenceElementSizes[Case].Element, Result);
            continue;
        }
        ok(Result == S_OK && Size.cx == ReferenceElementSizes[Case].Width && Size.cy == ReferenceElementSizes[Case].Height,
           "Element %ls: the size is %ldx%ld (0x%lx) instead of %ldx%ld\n", ReferenceElementSizes[Case].Element, Size.cx,
           Size.cy, Result, ReferenceElementSizes[Case].Width, ReferenceElementSizes[Case].Height);
    }

    {
        RECT Rect = { 0, 0, 14, 8 };

        Result = pDrawElement(Style, Dc, &Rect, L"widgets/elements", L"broken", LntColorSetWindow, LntSvgStatusNormal);
        ok(Result == S_FALSE, "A path KDE rejects was drawn, 0x%lx\n", Result);
    }
    TestTurnedBackLines(Style, Dc, pDrawElement);
    DeleteDC(Dc);
    pCloseStyle(Style);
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
                       (size_t)i % ReferenceFrames[Case].Width, (size_t)i / ReferenceFrames[Case].Width, Bits[i], Expected);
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

static const char TranslucentTaskbarPanel[] =
    "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"40\" height=\"40\">\n"
    "<rect id=\"south-center\" x=\"0\" y=\"2\" width=\"10\" height=\"8\" fill=\"#336699\" fill-opacity=\"0.5\"/>\n"
    "<rect id=\"south-top\" x=\"0\" y=\"0\" width=\"10\" height=\"2\" fill=\"#ffffff\" fill-opacity=\"0.5\"/>\n"
    "<rect id=\"shadow-topleft\" x=\"20\" y=\"0\" width=\"4\" height=\"4\" fill=\"#000000\" fill-opacity=\"0.5\"/>\n"
    "<rect id=\"shadow-top\" x=\"24\" y=\"0\" width=\"4\" height=\"4\" fill=\"#000000\" fill-opacity=\"0.5\"/>\n"
    "<rect id=\"shadow-topright\" x=\"28\" y=\"0\" width=\"4\" height=\"4\" fill=\"#000000\" fill-opacity=\"0.5\"/>\n"
    "<rect id=\"shadow-right\" x=\"28\" y=\"4\" width=\"4\" height=\"4\" fill=\"#000000\" fill-opacity=\"0.5\"/>\n"
    "<rect id=\"shadow-bottomright\" x=\"28\" y=\"8\" width=\"4\" height=\"4\" fill=\"#000000\" fill-opacity=\"0.5\"/>\n"
    "<rect id=\"shadow-bottom\" x=\"24\" y=\"8\" width=\"4\" height=\"4\" fill=\"#000000\" fill-opacity=\"0.5\"/>\n"
    "<rect id=\"shadow-bottomleft\" x=\"20\" y=\"8\" width=\"4\" height=\"4\" fill=\"#000000\" fill-opacity=\"0.5\"/>\n"
    "<rect id=\"shadow-left\" x=\"20\" y=\"4\" width=\"4\" height=\"4\" fill=\"#000000\" fill-opacity=\"0.5\"/>\n"
    "</svg>\n";

static const char DockTasks[] =
    "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"40\" height=\"40\">\n"
    "<g id=\"running\"><rect x=\"10\" y=\"10\" width=\"5\" height=\"5\" fill=\"#ff00ff\"/></g>\n"
    "<rect id=\"hover-center\" x=\"20\" y=\"10\" width=\"10\" height=\"10\" fill=\"#00ff00\"/>\n"
    "<rect id=\"stack-center\" x=\"20\" y=\"25\" width=\"10\" height=\"10\" fill=\"#0000ff\"/>\n"
    "<rect id=\"focus-center\" x=\"0\" y=\"25\" width=\"10\" height=\"10\" fill=\"#ff8000\"/>\n"
    "</svg>\n";

static const char TaskbarGlassSettings[] =
    "[BlurBehindEffect]\nenabled=true\n\n[LiberNT:Glass]\nsaturation=1.7\nwidgets/panel-background=40\n";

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

static BOOL
WriteSolidWallpaper(PCWSTR Path, COLORREF Color)
{
    BYTE File[54 + 16 * 9 * 3] = { 'B', 'M' };
    BITMAPFILEHEADER *Header = (BITMAPFILEHEADER *)File;
    BITMAPINFOHEADER *Info = (BITMAPINFOHEADER *)(File + sizeof(BITMAPFILEHEADER));
    BYTE *Pixel = File + 54;

    Header->bfSize = sizeof(File);
    Header->bfOffBits = 54;
    Info->biSize = sizeof(*Info);
    Info->biWidth = 16;
    Info->biHeight = 9;
    Info->biPlanes = 1;
    Info->biBitCount = 24;
    for (UINT i = 0; i < 16 * 9; i++, Pixel += 3)
    {
        Pixel[0] = GetBValue(Color);
        Pixel[1] = GetGValue(Color);
        Pixel[2] = GetRValue(Color);
    }
    return WriteFile2(Path, File, sizeof(File));
}

static VOID
TestAdaptiveGlass(VOID)
{
    typedef HRESULT(WINAPI *PFN_LUMA)(HLNTSTYLE, const RECT *, PULONG);
    typedef HRESULT(WINAPI *PFN_ADAPTIVE)(HLNTSTYLE, PCWSTR, ULONG, COLORREF *, PULONG);
    static const char Tinted[] = "[LiberNT:Glass]\nsaturation=1.7\nwidgets/panel-background=40\ndialogs/background-k=0.5\n"
                                 "tint-l0=0.5\ntint-l1=1\ntint-a0=0.4\ntint-a1=0.8\ntint-chroma=0\ntint-hue=0\n"
                                 "mica-a0=0.2\nmica-a1=0.6\n";
    static const char Dimmed[] = "[LiberNT:Glass]\nwallpaper-dim=true\n";
    static const struct
    {
        PCWSTR Image;
        ULONG Luma;
        COLORREF Tint;
        ULONG Alpha;
    } Tints[] = {
        { L"widgets/panel-background", 0, RGB(99, 99, 99), 102 },
        { L"widgets/panel-background", 500, RGB(174, 174, 174), 153 },
        { L"widgets/panel-background", 1000, RGB(255, 255, 255), 204 },
        { L"dialogs/background", 1000, RGB(255, 255, 255), 102 },
        { L"mica", 500, RGB(174, 174, 174), 102 },
    };
    static const struct
    {
        COLORREF Color;
        BOOL Dim;
        ULONG Luma;
    } Walls[] = {
        { RGB(0, 0, 0), FALSE, 0 },
        { RGB(128, 128, 128), FALSE, 500 },
        { RGB(255, 255, 255), FALSE, 1000 },
        { RGB(255, 255, 255), TRUE, 500 },
        { RGB(128, 128, 128), TRUE, 420 },
    };
    HMODULE Engine = GetModuleHandleW(L"lnttheme.dll");
    PFN_LUMA pLuma = (PFN_LUMA)GetProcAddress(Engine, "LntThemeGetWallpaperLuma");
    PFN_ADAPTIVE pAdaptive = (PFN_ADAPTIVE)GetProcAddress(Engine, "LntThemeGetAdaptiveGlass");
    WCHAR Saved[MAX_PATH] = L"", Path[MAX_PATH], Temp[MAX_PATH];
    RECT Band = { 200, 520, 600, 580 };
    HLNTSTYLE Style = NULL;
    COLORREF Tint;
    ULONG Alpha, Luma;
    HRESULT Result;

    ok(pLuma && pAdaptive, "lnttheme.dll misses the adaptive glass exports\n");
    if (!pLuma || !pAdaptive)
        return;
    ok(WriteFixtureFile(L"plasmarc", Tinted, sizeof(Tinted) - 1), "plasmarc could not be written\n");
    if (pOpenStyle(FixtureRoot, NULL, 0, &Style) == S_OK && Style)
    {
        for (UINT i = 0; i < _countof(Tints); i++)
        {
            Tint = CLR_INVALID;
            Alpha = 0;
            Result = pAdaptive(Style, Tints[i].Image, Tints[i].Luma, &Tint, &Alpha);
            ok(Result == S_OK && Tint == Tints[i].Tint && Alpha == Tints[i].Alpha,
               "Over a backdrop luminance of %lu the %ls glass is 0x%lx, tint 0x%06lx at alpha %lu instead of 0x%06lx at "
               "%lu\n", Tints[i].Luma, Tints[i].Image, Result, Tint, Alpha, Tints[i].Tint, Tints[i].Alpha);
        }
        ok(pAdaptive(Style, L"widgets/panel-background", 1001, &Tint, &Alpha) == E_INVALIDARG,
           "A luminance past 1 did not fail\n");
        pCloseStyle(Style);
        Style = NULL;
    }
    ok(WriteFixtureFile(L"plasmarc", Dimmed, sizeof(Dimmed) - 1), "plasmarc could not be written\n");
    if (pOpenStyle(FixtureRoot, NULL, 0, &Style) == S_OK && Style)
    {
        ok(pAdaptive(Style, L"widgets/panel-background", 500, &Tint, &Alpha) == S_FALSE,
           "A style without tint values gave an adaptive glass\n");
        SystemParametersInfoW(SPI_GETDESKWALLPAPER, _countof(Saved), Saved, 0);
        GetTempPathW(_countof(Temp), Temp);
        for (UINT i = 0; i < _countof(Walls); i++)
        {
            wsprintfW(Path, L"%slntwall%u-%06lx.bmp", Temp, i, (ULONG)Walls[i].Color);
            ok(WriteSolidWallpaper(Path, Walls[i].Color), "The wallpaper %ls could not be written\n", Path);
            ok(SystemParametersInfoW(SPI_SETDESKWALLPAPER, 0, Path, SPIF_UPDATEINIFILE),
               "The wallpaper %ls could not be set\n", Path);
            ok(Walls[i].Dim ? WriteFixtureFile(L"plasmarc", Dimmed, sizeof(Dimmed) - 1) :
                              WriteFixtureFile(L"plasmarc", Tinted, sizeof(Tinted) - 1),
               "plasmarc could not be written\n");
            Luma = 1234;
            Result = pLuma(Style, &Band, &Luma);
            ok(Result == S_OK && Luma == Walls[i].Luma,
               "Over a 0x%06lx wallpaper%s the backdrop luminance is 0x%lx, %lu instead of %lu\n", (ULONG)Walls[i].Color,
               Walls[i].Dim ? " dimmed in dark mode" : "", Result, Luma, Walls[i].Luma);
            DeleteFileW(Path);
        }
        SystemParametersInfoW(SPI_SETDESKWALLPAPER, 0, Saved, SPIF_UPDATEINIFILE);
        pCloseStyle(Style);
    }
    wsprintfW(Path, L"%s\\plasmarc", FixtureRoot);
    DeleteFileW(Path);
}

/* Spec wallpaperSync R(): where app windows cover a sample of a glass surface, the highest one below the surface
 * counts as luma .95, or .17 when it or the theme is dark */
static VOID
TestBackdropLuma(VOID)
{
    typedef HRESULT(WINAPI *PFN_BACKDROP)(HLNTSTYLE, const RECT *, HWND, PULONG);
    static const char Light[] = "[LiberNT:Glass]\ntint-l0=0.9\ntint-l1=1\ntint-a0=0.4\ntint-a1=0.8\ntint-chroma=0\n"
                                "tint-hue=0\n";
    PFN_BACKDROP pBackdrop = (PFN_BACKDROP)GetProcAddress(GetModuleHandleW(L"lnttheme.dll"), "LntThemeGetBackdropLuma");
    RECT Surface = { 100, 100, 580, 580 };
    WCHAR Path[MAX_PATH];
    HLNTSTYLE Style = NULL;
    HWND Base, Window;
    ULONG Luma;
    BOOL Dark = TRUE;

    ok(pBackdrop != NULL, "lnttheme.dll misses LntThemeGetBackdropLuma\n");
    if (!pBackdrop)
        return;
    ok(WriteFixtureFile(L"plasmarc", Light, sizeof(Light) - 1), "plasmarc could not be written\n");
    Base = CreateWindowExW(0, L"STATIC", L"", WS_POPUP | WS_VISIBLE, Surface.left, Surface.top,
                           Surface.right - Surface.left, Surface.bottom - Surface.top, NULL, NULL, NULL, NULL);
    Window = CreateWindowExW(0, L"STATIC", L"", WS_POPUP | WS_VISIBLE, Surface.left, Surface.top, 240,
                             Surface.bottom - Surface.top, NULL, NULL, NULL, NULL);
    ok(Base != NULL && Window != NULL, "The occluding windows could not be created\n");
    if (Base && Window)
    {
        SetWindowPos(Window, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
        ok(DwmSetWindowAttribute(Base, DWMWA_USE_IMMERSIVE_DARK_MODE, &Dark, sizeof(Dark)) == S_OK,
           "The lower window could not be made dark\n");
    }
    if (Base && Window && pOpenStyle(FixtureRoot, NULL, 0, &Style) == S_OK && Style)
    {
        Luma = 0;
        ok(pBackdrop(Style, &Surface, NULL, &Luma) == S_OK && Luma == 560,
           "A shell surface half over a light window and half over a dark one has luma %lu instead of 560\n", Luma);
        Luma = 0;
        ok(pBackdrop(Style, &Surface, Window, &Luma) == S_OK && Luma == 180,
           "A window's own surface counts the window itself or those above it: luma %lu instead of 180\n", Luma);
        DwmSetWindowAttribute(Window, DWMWA_USE_IMMERSIVE_DARK_MODE, &Dark, sizeof(Dark));
        Luma = 0;
        ok(pBackdrop(Style, &Surface, NULL, &Luma) == S_OK && Luma == 180,
           "A shell surface over two dark windows has luma %lu instead of 180\n", Luma);
        pCloseStyle(Style);
    }
    if (Window)
        DestroyWindow(Window);
    if (Base)
        DestroyWindow(Base);
    wsprintfW(Path, L"%s\\plasmarc", FixtureRoot);
    DeleteFileW(Path);
}

static VOID
WriteLayoutThemeScheme(PCWSTR Root, PCWSTR Id, const char *Layout, const char *Scheme)
{
    char Defaults[128];
    WCHAR Path[MAX_PATH];

    wsprintfW(Path, L"%s\\plasma\\look-and-feel\\%s", Root, Id);
    CreateDirectoryW(Path, NULL);
    wsprintfW(Path, L"%s\\plasma\\look-and-feel\\%s\\metadata.json", Root, Id);
    WriteFile2(Path, FixtureMetadata, sizeof(FixtureMetadata) - 1);
    wsprintfW(Path, L"%s\\plasma\\look-and-feel\\%s\\contents", Root, Id);
    CreateDirectoryW(Path, NULL);
    wsprintfW(Path, L"%s\\plasma\\look-and-feel\\%s\\contents\\defaults", Root, Id);
    wsprintfA(Defaults, "[kdeglobals][General]\nColorScheme=%s\n\n[plasmarc][Theme]\nname=lnttest\n", Scheme);
    WriteFile2(Path, Defaults, lstrlenA(Defaults));
    if (!Layout)
        return;
    wsprintfW(Path, L"%s\\plasma\\look-and-feel\\%s\\contents\\layouts", Root, Id);
    CreateDirectoryW(Path, NULL);
    wsprintfW(Path, L"%s\\plasma\\look-and-feel\\%s\\contents\\layouts\\org.kde.plasma.desktop-layout.js", Root, Id);
    WriteFile2(Path, Layout, lstrlenA(Layout));
}

static VOID
WriteLayoutTheme(PCWSTR Root, PCWSTR Id, const char *Layout)
{
    WriteLayoutThemeScheme(Root, Id, Layout, "LntTest");
}

static VOID
SetGlobalThemeValue(PCWSTR Id)
{
    HKEY Key;

    if (RegCreateKeyExW(HKEY_CURRENT_USER, LNT_THEME_KEY, 0, NULL, 0, KEY_SET_VALUE, NULL, &Key, NULL) != ERROR_SUCCESS)
        return;
    if (Id)
        RegSetValueExW(Key, LNT_THEME_VALUE_GLOBAL, 0, REG_SZ, (const BYTE *)Id, (lstrlenW(Id) + 1) * sizeof(WCHAR));
    else
        RegDeleteValueW(Key, LNT_THEME_VALUE_GLOBAL);
    RegCloseKey(Key);
}

static VOID
WriteLayoutThemes(VOID)
{
    WCHAR Root[MAX_PATH], Path[MAX_PATH];

    ExpandEnvironmentStringsW(L"%LOCALAPPDATA%\\KDE", Root, _countof(Root));
    CreateDirectoryW(Root, NULL);
    wsprintfW(Path, L"%s\\plasma", Root);
    CreateDirectoryW(Path, NULL);
    wsprintfW(Path, L"%s\\plasma\\look-and-feel", Root);
    CreateDirectoryW(Path, NULL);
    WriteLayoutTheme(Root, L"org.lnttest.kickoff", "loadTemplate(\"org.kde.plasma.desktop.defaultPanel\")\n");
    WriteLayoutTheme(Root, L"org.lnttest.plain", NULL);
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
    if (Bitmap && PrintWindow(Window, Memory, PW_CLIENTONLY | PW_RENDERFULLCONTENT))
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
    if (!*Bitmap || !PrintWindow(Menu, Memory, PW_CLIENTONLY | PW_RENDERFULLCONTENT))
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
       "A global theme whose layout has Kickoff opened the default Start menu\n");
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

    SetGlobalThemeValue(L"org.lnttest.plain");
    AllowSetForegroundWindow(ASFW_ANY);
    SendMessageW(Tray, WM_USER + 260, 0, 0);
    Edit = FindWindowW(L"StartMenu2", NULL);
    ok(Edit && IsWindowVisible(Edit), "A global theme without a layout did not open the default Start menu\n");
    ok(!IsWindowVisible(Menu), "A global theme without a layout opened the Kickoff launcher\n");
    if (Edit)
        SendMessageW(Edit, WM_ACTIVATE, WA_INACTIVE, 0);
    SetGlobalThemeValue(L"org.lnttest.kickoff");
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

#define POPUP_LIMIT 60000

static BOOL g_PopupHangs;

static BOOL
TellPopup(HWND Popup, UINT Message, WPARAM wParam, LPARAM lParam)
{
    if (!g_PopupHangs && !SendMessageTimeoutW(Popup, Message, wParam, lParam, SMTO_NORMAL, POPUP_LIMIT, NULL))
    {
        g_PopupHangs = TRUE;
        ok(0, "The system tray does not answer message 0x%x, error %lu\n", Message, GetLastError());
    }
    return !g_PopupHangs;
}

static BOOL
ClickPopup(HWND Popup, INT X, INT Y)
{
    return TellPopup(Popup, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(X, Y)) &&
           TellPopup(Popup, WM_LBUTTONUP, 0, MAKELPARAM(X, Y));
}

/* Identifies the top notification by the start of its title. The line above the title shows an age, which changes. */
static ULONG
TopNotification(HWND Popup, INT Dpi, INT ListTop)
{
    LONG Left = MulDiv(8, Dpi, 96), Top = ListTop + MulDiv(30, Dpi, 96);
    ULONG Hash = 2166136261u, *Bits = NULL;
    HBITMAP Bitmap = NULL;
    RECT Rect;

    GetClientRect(Popup, &Rect);
    if (TellPopup(Popup, WM_NULL, 0, 0))
        Bits = PrintLauncher(Popup, &Rect, &Bitmap);
    ok(Bits != NULL, "The notification page could not be printed\n");
    for (LONG Y = Top; Bits && Y < Top + MulDiv(20, Dpi, 96); Y++)
    {
        for (LONG X = Left; X < Left + MulDiv(160, Dpi, 96); X++)
            Hash = (Hash ^ (Bits[Y * Rect.right + X] & 0xFFFFFF)) * 16777619u;
    }
    if (Bitmap)
        DeleteObject(Bitmap);
    return Bits ? Hash : 0;
}

static VOID
CloseTopNotification(HWND Popup, INT Dpi, INT ListTop, ULONG Own, ULONG Below, PCWSTR Name)
{
    RECT Rect;
    ULONG Top = TopNotification(Popup, Dpi, ListTop);

    ok(Top == Own, "The %ls notification is not at the top of the page any more\n", Name);
    if (!Own || Top != Own)
        return;
    GetClientRect(Popup, &Rect);
    if (!ClickPopup(Popup, Rect.right - MulDiv(8, Dpi, 96) - MulDiv(15, Dpi, 96), ListTop + MulDiv(15, Dpi, 96)))
        return;
    Top = TopNotification(Popup, Dpi, ListTop);
    ok(Top != Own, "The closed %ls notification is still drawn\n", Name);
    ok(Top == Below, "Closing the %ls notification did not bring back the one below it\n", Name);
}

static VOID
FillNotification(NOTIFYICONDATAW *Data, HWND Owner, UINT Id, PCWSTR Text)
{
    ZeroMemory(Data, sizeof(*Data));
    Data->cbSize = sizeof(*Data);
    Data->hWnd = Owner;
    Data->uID = Id;
    Data->uFlags = NIF_ICON | NIF_TIP | NIF_INFO;
    Data->hIcon = LoadIconW(NULL, (LPCWSTR)IDI_INFORMATION);
    lstrcpyW(Data->szTip, L"lnttheme");
    wsprintfW(Data->szInfoTitle, L"%u.%lu", Id, GetTickCount());
    lstrcpyW(Data->szInfo, Text);
    Data->dwInfoFlags = NIIF_INFO;
}

static HWND g_ArrivalPage;
static INT g_ArrivalDpi, g_ArrivalTop;
static ULONG g_ArrivalRow;
static BOOL g_ArrivalSeen;

static LRESULT CALLBACK
ArrivalOwnerProc(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam)
{
    if (Message == WM_APP + 9 && LOWORD(lParam) == NIN_BALLOONSHOW && !g_ArrivalSeen)
    {
        g_ArrivalSeen = TRUE;
        g_ArrivalRow = TopNotification(g_ArrivalPage, g_ArrivalDpi, g_ArrivalTop);
        return 0;
    }
    return DefWindowProcW(Window, Message, wParam, lParam);
}

static VOID
TestPlasmaNotificationArrival(HWND Popup, INT Dpi, INT ListTop, ULONG Below)
{
    NOTIFYICONDATAW Data;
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
    g_ArrivalDpi = Dpi;
    g_ArrivalTop = ListTop;
    g_ArrivalRow = 0;
    g_ArrivalSeen = FALSE;
    FillNotification(&Data, Owner, 8, L"Restart to finish.");
    Data.uFlags |= NIF_MESSAGE;
    Data.uCallbackMessage = WM_APP + 9;
    ok(Shell_NotifyIconW(NIM_ADD, &Data), "The notification could not be sent\n");
    ok(g_ArrivalSeen, "The owner was not told synchronously that its balloon is shown\n");
    ok(g_ArrivalRow && g_ArrivalRow != Below,
       "A notification that arrives while the page is open is not listed by the time its owner hears of it\n");
    if (g_ArrivalRow && g_ArrivalRow != Below)
        CloseTopNotification(Popup, Dpi, ListTop, g_ArrivalRow, Below, L"arriving");
    Shell_NotifyIconW(NIM_DELETE, &Data);
    DestroyWindow(Owner);
    UnregisterClassW(L"LntArrivalOwner", GetModuleHandleW(NULL));
}

static VOID
TestPlasmaNotifications(HWND Popup, INT DL, INT DT, INT RowH, INT DB, INT GridTop, INT CellW)
{
    NOTIFYICONDATAW Data, Seed;
    HWND Owner, Calendar, Clock;
    HBITMAP Bitmap;
    ULONG *Bits;
    RECT Rect;
    INT Dpi, Band = DT + RowH + DB, Header, ListTop, Tool;
    UINT HeadingRows = 0;
    ULONG First, Below, Own;
    HDC Screen = GetDC(NULL);

    Dpi = GetDeviceCaps(Screen, LOGPIXELSY);
    ReleaseDC(NULL, Screen);
    Header = MulDiv(22, Dpi, 96) + MulDiv(4, Dpi, 96);
    ListTop = Band + Header + MulDiv(8, Dpi, 96);
    Tool = MulDiv(22, Dpi, 96);
    g_PopupHangs = FALSE;
    Owner = CreateWindowExW(0, L"STATIC", L"lnttheme", 0, 0, 0, 0, 0, NULL, NULL, NULL, NULL);
    ok(Owner != NULL, "The notification owner could not be created\n");
    if (!Owner)
        return;
    FillNotification(&Seed, Owner, 6, L"This one has to stay.");
    FillNotification(&Data, Owner, 7, L"All files were copied.");

    if (!ClickPopup(Popup, DL + 10, GridTop + 4))
        goto Cleanup;
    First = TopNotification(Popup, Dpi, ListTop);
    ok(Shell_NotifyIconW(NIM_ADD, &Seed), "The earlier notification could not be sent\n");
    Below = TopNotification(Popup, Dpi, ListTop);
    ok(First && Below && Below != First, "The earlier notification is not listed at the top of the page\n");
    if (!First || !Below || Below == First || !ClickPopup(Popup, DL + Tool / 2, DT + RowH / 2))
        goto Cleanup;
    ok(Shell_NotifyIconW(NIM_ADD, &Data), "The notification could not be sent\n");
    if (!ClickPopup(Popup, DL + 10, GridTop + 4))
        goto Cleanup;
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
    if (Bitmap)
        DeleteObject(Bitmap);
    Own = TopNotification(Popup, Dpi, ListTop);
    ok(Own && Own != Below, "The notification is not listed at the top of the page\n");
    if (Own && Own != Below)
        CloseTopNotification(Popup, Dpi, ListTop, Own, Below, L"new");
    TestPlasmaNotificationArrival(Popup, Dpi, ListTop, Below);
    CloseTopNotification(Popup, Dpi, ListTop, Below, First, L"earlier");
    if (g_PopupHangs)
        goto Cleanup;

    if (!ClickPopup(Popup, DL + Tool / 2, DT + RowH / 2))
        goto Cleanup;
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
    Shell_NotifyIconW(NIM_DELETE, &Seed);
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
    ClickPopup(Popup, DL + 4, Band + FontH / 2);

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

static UINT g_MediaCommands[8];
static UINT g_cMediaCommands;
static UINT g_MediaRequestMessage;
static LPARAM g_MediaRequests[8][2];
static UINT g_cMediaRequests;

static LRESULT CALLBACK
MediaSessionProc(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam)
{
    if (g_MediaRequestMessage && Message == g_MediaRequestMessage)
    {
        if (g_cMediaRequests < _countof(g_MediaRequests))
        {
            g_MediaRequests[g_cMediaRequests][0] = (LPARAM)wParam;
            g_MediaRequests[g_cMediaRequests++][1] = lParam;
        }
        return TRUE;
    }
    if (Message == WM_APPCOMMAND)
    {
        if (g_cMediaCommands < _countof(g_MediaCommands))
            g_MediaCommands[g_cMediaCommands++] = GET_APPCOMMAND_LPARAM(lParam);
        return TRUE;
    }
    return DefWindowProcW(Window, Message, wParam, lParam);
}

static VOID
PumpMediaSession(HWND Session)
{
    MSG Message;

    while (PeekMessageW(&Message, Session, 0, 0, PM_REMOVE))
        DispatchMessageW(&Message);
}

static VOID
TestPlasmaMedia(HWND Popup, INT DL, INT DT, INT RowH, INT DB, INT GridTop, INT CellW, INT CellH)
{
    WNDCLASSW Class = { 0 };
    HWND Session;
    RECT Rect;
    INT Dpi, Tool, FooterTop, RowLeft, ButtonY;
    HDC Screen = GetDC(NULL);

    Dpi = GetDeviceCaps(Screen, LOGPIXELSY);
    ReleaseDC(NULL, Screen);
    Tool = MulDiv(22, Dpi, 96);
    Class.lpfnWndProc = MediaSessionProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = L"LiberNTMediaSession";
    RegisterClassW(&Class);
    Session = CreateWindowExW(0, Class.lpszClassName, L"Sunrise\nLiberNT Ensemble", 0, 0, 0, 0, 0, HWND_MESSAGE, NULL,
                              Class.hInstance, NULL);
    ok(Session != NULL, "The media session could not be created\n");
    if (!Session)
        return;
    SetPropW(Session, L"LiberNTMediaStatus", (HANDLE)(ULONG_PTR)4);
    SetPropW(Session, L"LiberNTMediaTick", (HANDLE)(ULONG_PTR)GetTickCount());
    SetPropW(Session, MEDIA_SESSION_CONTROLS,
             (HANDLE)(ULONG_PTR)(MEDIA_SESSION_CONTROL_PLAY | MEDIA_SESSION_CONTROL_PAUSE | MEDIA_SESSION_CONTROL_STOP |
                                 MEDIA_SESSION_CONTROL_NEXT | MEDIA_SESSION_CONTROL_PREVIOUS));

    GetClientRect(Popup, &Rect);
    FooterTop = Rect.bottom - DB - MulDiv(79, Dpi, 96);
    ButtonY = FooterTop + MulDiv(4 + 26 + 5 + 20, Dpi, 96);
    RowLeft = DL + (24 * MulDiv(18, Dpi, 96) - MulDiv(244, Dpi, 96)) / 2;
    ClickClient(Popup, DL + CellW + 10, GridTop + 2 * CellH + 4);
    ok(IsWindowVisible(Popup), "The Media Player item closed the system tray\n");
    g_cMediaCommands = 0;
    ClickClient(Popup, RowLeft + MulDiv(40 + 18 + 40 + 4 + 20, Dpi, 96), ButtonY);
    PumpMediaSession(Session);
    ok(g_cMediaCommands == 1 && g_MediaCommands[0] == APPCOMMAND_MEDIA_PLAY_PAUSE,
       "The play button of the Media Player page sent %u commands, the first %u\n", g_cMediaCommands,
       g_cMediaCommands ? g_MediaCommands[0] : 0);
    ClickClient(Popup, RowLeft + MulDiv(40 + 18 + 20, Dpi, 96), ButtonY);
    ClickClient(Popup, RowLeft + MulDiv(40 + 18 + 40 + 4 + 40 + 4 + 20, Dpi, 96), ButtonY);
    ClickClient(Popup, RowLeft + MulDiv(20, Dpi, 96), ButtonY);
    PumpMediaSession(Session);
    ok(g_cMediaCommands == 3 && g_MediaCommands[1] == APPCOMMAND_MEDIA_PREVIOUSTRACK &&
           g_MediaCommands[2] == APPCOMMAND_MEDIA_NEXTTRACK,
       "Previous, next and the disabled shuffle button sent %u commands: %u, %u\n", g_cMediaCommands,
       g_MediaCommands[1], g_MediaCommands[2]);
    {
        ULONG *Bits;
        HBITMAP Bitmap;
        UINT Before[2] = { 0, 0 };
        INT RowTop = FooterTop + MulDiv(4, Dpi, 96), RowBottom = RowTop + MulDiv(26, Dpi, 96);
        INT RowLeft2 = DL + (24 * MulDiv(18, Dpi, 96) - MulDiv(372, Dpi, 96)) / 2;

        SetPropW(Session, L"LiberNTMediaStatus", (HANDLE)(ULONG_PTR)5);
        for (UINT Pass = 0; Pass < 2; Pass++)
        {
            if (Pass)
            {
                SetPropW(Session, L"LiberNTMediaLength", (HANDLE)(ULONG_PTR)225000);
                SetPropW(Session, L"LiberNTMediaPosition", (HANDLE)(ULONG_PTR)60000);
                SetPropW(Session, L"LiberNTMediaPositionTick", (HANDLE)(ULONG_PTR)GetTickCount());
            }
            SendMessageW(Popup, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(DL + Tool / 2, DT + RowH / 2));
            SendMessageW(Popup, WM_LBUTTONUP, 0, MAKELPARAM(DL + Tool / 2, DT + RowH / 2));
            ClickClient(Popup, DL + CellW + 10, GridTop + 2 * CellH + 4);
            GetClientRect(Popup, &Rect);
            Bits = PrintLauncher(Popup, &Rect, &Bitmap);
            for (INT Y = RowTop; Bits && Y < RowBottom; Y++)
            {
                for (INT X = RowLeft2; X < RowLeft2 + MulDiv(372, Dpi, 96); X++)
                    Before[Pass] += (Bits[Y * Rect.right + X] & 0xFFFFFF) != (Bits[Y * Rect.right + DL + 2] & 0xFFFFFF);
            }
            if (Bitmap)
                DeleteObject(Bitmap);
        }
        ok(Before[0] == 0, "Without a track length the seek row shows %u pixels\n", Before[0]);
        ok(Before[1] > 0, "A track with a length and a position shows no elapsed time, progress or remaining time\n");
    }
    g_MediaRequestMessage = RegisterWindowMessageW(MEDIA_SESSION_REQUEST_MESSAGE);
    g_cMediaRequests = 0;
    SetPropW(Session, L"LiberNTMediaShuffle", (HANDLE)(ULONG_PTR)2);
    SetPropW(Session, L"LiberNTMediaRepeat", (HANDLE)(ULONG_PTR)3);
    SendMessageW(Popup, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(DL + Tool / 2, DT + RowH / 2));
    SendMessageW(Popup, WM_LBUTTONUP, 0, MAKELPARAM(DL + Tool / 2, DT + RowH / 2));
    ClickClient(Popup, DL + CellW + 10, GridTop + 2 * CellH + 4);
    ClickClient(Popup, RowLeft + MulDiv(20, Dpi, 96), ButtonY);
    ClickClient(Popup, RowLeft + MulDiv(40 + 18 + 40 + 4 + 40 + 4 + 40 + 18 + 20, Dpi, 96), ButtonY);
    PumpMediaSession(Session);
    ok(g_cMediaRequests == 2, "Shuffle and repeat sent %u requests\n", g_cMediaRequests);
    ok(g_cMediaRequests > 0 && g_MediaRequests[0][0] == MEDIA_SESSION_REQUEST_SHUFFLE && g_MediaRequests[0][1] == FALSE,
       "Shuffle on asked for kind %Id value %Id instead of shuffle off\n", (ptrdiff_t)g_MediaRequests[0][0], (ptrdiff_t)g_MediaRequests[0][1]);
    ok(g_cMediaRequests > 1 && g_MediaRequests[1][0] == MEDIA_SESSION_REQUEST_REPEAT && g_MediaRequests[1][1] == 1,
       "Repeat list asked for kind %Id value %Id instead of repeat track\n", (ptrdiff_t)g_MediaRequests[1][0], (ptrdiff_t)g_MediaRequests[1][1]);
    g_cMediaRequests = 0;
    SetPropW(Session, L"LiberNTMediaRepeat", (HANDLE)(ULONG_PTR)2);
    SendMessageW(Popup, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(DL + Tool / 2, DT + RowH / 2));
    SendMessageW(Popup, WM_LBUTTONUP, 0, MAKELPARAM(DL + Tool / 2, DT + RowH / 2));
    ClickClient(Popup, DL + CellW + 10, GridTop + 2 * CellH + 4);
    ClickClient(Popup, RowLeft + MulDiv(40 + 18 + 40 + 4 + 40 + 4 + 40 + 18 + 20, Dpi, 96), ButtonY);
    SetPropW(Session, L"LiberNTMediaRepeat", (HANDLE)(ULONG_PTR)1);
    SendMessageW(Popup, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(DL + Tool / 2, DT + RowH / 2));
    SendMessageW(Popup, WM_LBUTTONUP, 0, MAKELPARAM(DL + Tool / 2, DT + RowH / 2));
    ClickClient(Popup, DL + CellW + 10, GridTop + 2 * CellH + 4);
    ClickClient(Popup, RowLeft + MulDiv(40 + 18 + 40 + 4 + 40 + 4 + 40 + 18 + 20, Dpi, 96), ButtonY);
    PumpMediaSession(Session);
    ok(g_cMediaRequests == 2 && g_MediaRequests[0][1] == 0 && g_MediaRequests[1][1] == 2,
       "Repeat track and repeat none asked for %u requests: %Id, %Id instead of none, list\n", g_cMediaRequests,
       (ptrdiff_t)g_MediaRequests[0][1], (ptrdiff_t)g_MediaRequests[1][1]);
    g_MediaRequestMessage = 0;
    g_cMediaCommands = 0;
    SetPropW(Session, MEDIA_SESSION_CONTROLS, (HANDLE)(ULONG_PTR)(MEDIA_SESSION_CONTROL_PAUSE | MEDIA_SESSION_CONTROL_NEXT));
    SendMessageW(Popup, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(DL + Tool / 2, DT + RowH / 2));
    SendMessageW(Popup, WM_LBUTTONUP, 0, MAKELPARAM(DL + Tool / 2, DT + RowH / 2));
    ClickClient(Popup, DL + CellW + 10, GridTop + 2 * CellH + 4);
    ClickClient(Popup, RowLeft + MulDiv(40 + 18 + 20, Dpi, 96), ButtonY);
    ClickClient(Popup, RowLeft + MulDiv(40 + 18 + 40 + 4 + 20, Dpi, 96), ButtonY);
    ClickClient(Popup, RowLeft + MulDiv(40 + 18 + 40 + 4 + 40 + 4 + 20, Dpi, 96), ButtonY);
    PumpMediaSession(Session);
    ok(g_cMediaCommands == 1 && g_MediaCommands[0] == APPCOMMAND_MEDIA_NEXTTRACK,
       "A paused player that cannot play or go back sent %u commands, the first %u, instead of next only\n",
       g_cMediaCommands, g_cMediaCommands ? g_MediaCommands[0] : 0);
    SendMessageW(Popup, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(DL + Tool / 2, DT + RowH / 2));
    SendMessageW(Popup, WM_LBUTTONUP, 0, MAKELPARAM(DL + Tool / 2, DT + RowH / 2));

    DestroyWindow(Session);
    g_cMediaCommands = 0;
    ClickClient(Popup, DL + CellW + 10, GridTop + 2 * CellH + 4);
    ClickClient(Popup, RowLeft + MulDiv(40 + 18 + 40 + 4 + 20, Dpi, 96), ButtonY);
    ok(g_cMediaCommands == 0, "Without a media session the system tray still opened a Media Player page\n");
    SendMessageW(Popup, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(DL + Tool / 2, DT + RowH / 2));
    SendMessageW(Popup, WM_LBUTTONUP, 0, MAKELPARAM(DL + Tool / 2, DT + RowH / 2));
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
    TestPlasmaMedia(Popup, DL, DT, RowH, DB, GridTop, CellW, CellH);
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

static VOID
GetShadowedWindowRect(HWND Popup, RECT *Window, RECT *Shadow)
{
    RECT After;

    do
    {
        GetWindowRect(Popup, Window);
        SendMessageW(Popup, WM_NULL, 0, 0);
        GetWindowRect(GetWindow(Popup, GW_HWNDNEXT), Shadow);
        GetWindowRect(Popup, &After);
    } while (!EqualRect(Window, &After));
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
    if (g_TrayPopupHidden || g_TraySearchGone)
        PostThreadMessageW(GetCurrentThreadId(), WM_NULL, 0, 0);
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

static BOOL
IsAbove(HWND Upper, HWND Lower)
{
    HWND Window = Lower;

    while ((Window = GetWindow(Window, GW_HWNDPREV)) != NULL)
    {
        if (Window == Upper)
            return TRUE;
    }
    return FALSE;
}

static VOID
TestCalendarReopen(HWND Tray)
{
    HWND Clock = NULL, Calendar;
    BOOL Animate;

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
    Animate = SetPopupAnimations(FALSE);
    ClickClock(Clock);
    ClickClock(Clock);
    ok(IsWindowVisible(Calendar) && IsAbove(Tray, Calendar), "The calendar and its shadow open above the taskbar\n");
    SetPopupAnimations(Animate);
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
        RECT Window, Expected, Moved, Shadow;
        HDC Screen = GetDC(NULL);
        LONG Margin = MulDiv(6, GetDeviceCaps(Screen, LOGPIXELSY), 96);

        ReleaseDC(NULL, Screen);
        GetWindowRect(Popup, &Window);
        SetRect(&Expected, Window.left - (Window.left > 0 ? Margin : 0), Window.top - Margin,
                Window.right + (Window.right < GetSystemMetrics(SM_CXSCREEN) ? Margin : 0), Window.bottom);
        ok(IsAbove(Tray, Popup), "The system tray and its shadow open above the taskbar\n");
        if (FindPlasmaShadow(Popup, &Expected, "system tray"))
        {
            SetWindowPos(Popup, Tray, Window.left, Window.top - 40, 0, 0, SWP_NOSIZE | SWP_NOACTIVATE);
            GetShadowedWindowRect(Popup, &Moved, &Shadow);
            trace("The system tray is %ld pixels off the panel\n", Window.top - Moved.top);
            OffsetRect(&Moved, Expected.left - Window.left, Expected.top - Window.top);
            ok(Shadow.left == Moved.left && Shadow.top == Moved.top,
               "The shadow of the moved system tray is at (%ld,%ld), expected (%ld,%ld)\n", Shadow.left, Shadow.top,
               Moved.left, Moved.top);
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

typedef struct _SHELL_TOAST_REPLY
{
    UINT Calls;
    ULONG Outcome;
    WCHAR Key[SHELL_TOAST_KEY_LENGTH];
    HWND Sender;
} SHELL_TOAST_REPLY;

static SHELL_TOAST_REPLY g_ShellToastReply;

static LRESULT CALLBACK
ShellToastReplyProc(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam)
{
    const COPYDATASTRUCT *Data = (const COPYDATASTRUCT *)lParam;

    if (Message == WM_COPYDATA && Data && Data->dwData == SHELL_TOAST_RESULT &&
        Data->cbData == sizeof(SHELL_TOAST_KEY_DATA))
    {
        const SHELL_TOAST_KEY_DATA *Result = Data->lpData;

        g_ShellToastReply.Calls++;
        g_ShellToastReply.Outcome = Result->Outcome;
        lstrcpynW(g_ShellToastReply.Key, Result->Key, _countof(g_ShellToastReply.Key));
        g_ShellToastReply.Sender = (HWND)wParam;
        return TRUE;
    }
    if (Message == WM_DESTROY)
        PostQuitMessage(0);
    return DefWindowProcW(Window, Message, wParam, lParam);
}

static PCWSTR g_ShellToastIcon;

static LRESULT
SendShellToast(HWND Tray, HWND Reply, ULONG_PTR Kind, PCWSTR Key, PCWSTR Title)
{
    static SHELL_TOAST_SHOW_DATA Show;
    SHELL_TOAST_KEY_DATA Close;
    COPYDATASTRUCT Data;

    ZeroMemory(&Show, sizeof(Show));
    ZeroMemory(&Close, sizeof(Close));
    Data.dwData = Kind;
    if (Kind == SHELL_TOAST_SHOW)
    {
        Show.Reply = (ULONG_PTR)Reply;
        lstrcpynW(Show.Key, Key, _countof(Show.Key));
        lstrcpyW(Show.App, L"LiberNT API test");
        if (g_ShellToastIcon)
            lstrcpynW(Show.IconPath, g_ShellToastIcon, _countof(Show.IconPath));
        lstrcpynW(Show.Title, Title, _countof(Show.Title));
        lstrcpyW(Show.Text, L"Sent by the notification platform.");
        Data.cbData = sizeof(Show);
        Data.lpData = &Show;
    }
    else
    {
        lstrcpynW(Close.Key, Key, _countof(Close.Key));
        Data.cbData = sizeof(Close);
        Data.lpData = &Close;
    }
    return SendMessageW(Tray, WM_COPYDATA, (WPARAM)Reply, (LPARAM)&Data);
}

typedef struct _ICON_PIPE
{
    HANDLE Pipe;
    HANDLE Stop;
    BOOL Opened;
} ICON_PIPE;

static DWORD WINAPI
IconPipeThread(PVOID Context)
{
    ICON_PIPE *Icon = (ICON_PIPE *)Context;
    OVERLAPPED Overlapped = { 0 };
    HANDLE Waits[2];
    DWORD Bytes;

    Overlapped.hEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (ConnectNamedPipe(Icon->Pipe, &Overlapped) || GetLastError() == ERROR_PIPE_CONNECTED)
        Icon->Opened = TRUE;
    else if (GetLastError() == ERROR_IO_PENDING)
    {
        Waits[0] = Overlapped.hEvent;
        Waits[1] = Icon->Stop;
        if (WaitForMultipleObjects(2, Waits, FALSE, INFINITE) != WAIT_OBJECT_0)
            CancelIo(Icon->Pipe);
        if (GetOverlappedResult(Icon->Pipe, &Overlapped, &Bytes, TRUE))
            Icon->Opened = TRUE;
    }
    CloseHandle(Icon->Pipe);
    CloseHandle(Overlapped.hEvent);
    return 0;
}

static VOID
TestShellToastIconPath(HWND Tray, HWND Reply)
{
    static const PCWSTR Paths[] = { L"\\\\.\\pipe\\lnttheme-toast-icon", L"//./pipe/lnttheme-toast-icon",
                                    L"\\\\?\\pipe\\lnttheme-toast-icon" };
    ICON_PIPE Icon;
    HANDLE Thread;

    for (UINT Index = 0; Index < _countof(Paths); Index++)
    {
        ZeroMemory(&Icon, sizeof(Icon));
        Icon.Stop = CreateEventW(NULL, TRUE, FALSE, NULL);
        Icon.Pipe = CreateNamedPipeW(Paths[0], PIPE_ACCESS_DUPLEX | FILE_FLAG_OVERLAPPED, PIPE_TYPE_BYTE, 1, 512, 512, 0, NULL);
        ok(Icon.Stop != NULL && Icon.Pipe != INVALID_HANDLE_VALUE, "The icon pipe could not be created, error %lu\n",
           GetLastError());
        Thread = CreateThread(NULL, 0, IconPipeThread, &Icon, 0, NULL);
        g_ShellToastIcon = Paths[Index];
        ok(SendShellToast(Tray, Reply, SHELL_TOAST_SHOW, L"apitest-icon", L"Icon") == TRUE,
           "A toast with the icon %ls was not taken\n", Paths[Index]);
        g_ShellToastIcon = NULL;
        SetEvent(Icon.Stop);
        WaitForSingleObject(Thread, INFINITE);
        CloseHandle(Thread);
        CloseHandle(Icon.Stop);
        ok(!Icon.Opened, "The shell opened %ls for a program's toast\n", Paths[Index]);
        SendShellToast(Tray, Reply, SHELL_TOAST_CLOSE, L"apitest-icon", NULL);
    }
}

static UINT
CountToasts(VOID)
{
    HWND Window = NULL;
    UINT Count = 0;

    while ((Window = FindWindowExW(NULL, Window, L"PlasmaNotificationPopup", NULL)) != NULL)
        Count += IsWindowVisible(Window) != FALSE;
    return Count;
}

static BOOL
RunChild(PCWSTR Variable, PCWSTR Output);

typedef struct _TOAST_REPLY_THREAD
{
    HANDLE Ready;
    HWND Window;
} TOAST_REPLY_THREAD;

static DWORD WINAPI
ToastReplyThread(PVOID Context)
{
    TOAST_REPLY_THREAD *Start = (TOAST_REPLY_THREAD *)Context;
    WNDCLASSW Class = { 0 };
    MSG Message;

    Class.lpfnWndProc = ShellToastReplyProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = L"LntThemeShellToastReply";
    RegisterClassW(&Class);
    Start->Window = CreateWindowExW(0, Class.lpszClassName, NULL, WS_POPUP, 0, 0, 0, 0, NULL, NULL, Class.hInstance, NULL);
    SetEvent(Start->Ready);
    while (GetMessageW(&Message, NULL, 0, 0) > 0)
        DispatchMessageW(&Message);
    return 0;
}

/* The shell does not wait for the window of a thread that takes no messages */
static HWND
CreateToastReply(VOID)
{
    TOAST_REPLY_THREAD Start = { CreateEventW(NULL, TRUE, FALSE, NULL), NULL };
    HANDLE Thread = CreateThread(NULL, 0, ToastReplyThread, &Start, 0, NULL);

    if (Thread)
    {
        WaitForSingleObject(Start.Ready, INFINITE);
        CloseHandle(Thread);
    }
    CloseHandle(Start.Ready);
    return Start.Window;
}

/* Another program uses the key of a toast it does not own */
static VOID
RunForeignToast(VOID)
{
    HWND Tray = FindWindowW(L"Shell_TrayWnd", NULL), Reply = CreateToastReply();
    UINT Before = CountToasts();
    INT Failed = 0;

    if (!Tray || !Reply || Before == 0)
        ExitProcess(1);
    if (SendShellToast(Tray, Reply, SHELL_TOAST_CLOSE, L"apitest-owner", NULL) != TRUE || CountToasts() != Before)
        Failed |= 2;
    Before = CountToasts();
    if (SendShellToast(Tray, Reply, SHELL_TOAST_SHOW, L"apitest-owner", L"Not yours") != TRUE ||
        CountToasts() != Before + 1)
        Failed |= 4;
    if (SendShellToast(Tray, Reply, SHELL_TOAST_CLOSE, L"apitest-owner", NULL) != TRUE || CountToasts() != Before)
        Failed |= 8;
    SendMessageW(Reply, WM_CLOSE, 0, 0);
    ExitProcess(Failed);
}

static VOID
TestShellToastHandoff(HWND Tray)
{
    static const INT DL = 2;
    HWND Reply, Toast;
    RECT Rect;
    HDC Screen;
    INT Dpi, Grid;
    UINT Before;
    COPYDATASTRUCT Bad = { SHELL_TOAST_SHOW, 4, L"bad" };

    Screen = GetDC(NULL);
    Dpi = GetDeviceCaps(Screen, LOGPIXELSY);
    ReleaseDC(NULL, Screen);
    Grid = MulDiv(18, Dpi, 96);
    Reply = CreateToastReply();
    ok(Reply != NULL, "The reply window could not be created\n");
    if (!Reply)
        return;
    ZeroMemory(&g_ShellToastReply, sizeof(g_ShellToastReply));

    ok(SendMessageW(Tray, WM_COPYDATA, (WPARAM)Reply, (LPARAM)&Bad) == FALSE, "A malformed toast was accepted\n");
    Before = CountToasts();
    ok(SendShellToast(Tray, Reply, SHELL_TOAST_SHOW, L"apitest-close", L"Backup finished") == TRUE,
       "The shell did not take the notification platform's toast under a Plasma style\n");
    Toast = FindToast(NULL);
    ok(CountToasts() == Before + 1 && Toast != NULL, "The toast is not shown as a Plasma notification pop-up\n");
    if (Toast)
    {
        SendMessageW(Toast, WM_LBUTTONDOWN, MK_LBUTTON,
                     MAKELPARAM(DL + 18 * Grid + MulDiv(4, Dpi, 96) - MulDiv(15, Dpi, 96), MulDiv(15, Dpi, 96)));
        SendMessageW(Toast, WM_LBUTTONUP, 0,
                     MAKELPARAM(DL + 18 * Grid + MulDiv(4, Dpi, 96) - MulDiv(15, Dpi, 96), MulDiv(15, Dpi, 96)));
        ok(!IsWindow(Toast) || !IsWindowVisible(Toast), "The close button did not close the toast\n");
        ok(g_ShellToastReply.Calls == 1 && g_ShellToastReply.Outcome == ShellToastClosed &&
               !lstrcmpW(g_ShellToastReply.Key, L"apitest-close") && g_ShellToastReply.Sender == Tray,
           "Closing the toast was reported %u times, outcome %lu, key %ls\n", g_ShellToastReply.Calls,
           g_ShellToastReply.Outcome, g_ShellToastReply.Key);
    }

    ok(SendShellToast(Tray, Reply, SHELL_TOAST_SHOW, L"apitest-click", L"Update ready") == TRUE,
       "The second toast was not taken\n");
    Toast = FindToast(NULL);
    ok(Toast != NULL, "The second toast is not shown\n");
    if (Toast)
    {
        GetClientRect(Toast, &Rect);
        SendMessageW(Toast, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(Rect.right / 2, Rect.bottom - MulDiv(10, Dpi, 96)));
        SendMessageW(Toast, WM_LBUTTONUP, 0, MAKELPARAM(Rect.right / 2, Rect.bottom - MulDiv(10, Dpi, 96)));
        ok(g_ShellToastReply.Calls == 2 && g_ShellToastReply.Outcome == ShellToastActivated &&
               !lstrcmpW(g_ShellToastReply.Key, L"apitest-click"),
           "A click on the toast was reported %u times, outcome %lu, key %ls\n", g_ShellToastReply.Calls,
           g_ShellToastReply.Outcome, g_ShellToastReply.Key);
    }

    Before = CountToasts();
    ok(SendShellToast(Tray, Reply, SHELL_TOAST_SHOW, L"apitest-update", L"Downloading") == TRUE,
       "The third toast was not taken\n");
    ok(SendShellToast(Tray, Reply, SHELL_TOAST_SHOW, L"apitest-update", L"Downloaded") == TRUE,
       "The update of the third toast was not taken\n");
    ok(CountToasts() == Before + 1, "Updating a toast added a pop-up: %u instead of %u\n", CountToasts(), Before + 1);
    ok(SendShellToast(Tray, Reply, SHELL_TOAST_CLOSE, L"apitest-update", NULL) == TRUE,
       "The platform could not close its toast\n");
    ok(CountToasts() == Before, "The platform's close left %u pop-ups instead of %u\n", CountToasts(), Before);
    ok(g_ShellToastReply.Calls == 2, "The platform's own close was reported back to it\n");
    ok(SendShellToast(Tray, Reply, SHELL_TOAST_CLOSE, L"apitest-update", NULL) == TRUE,
       "Closing a toast twice failed\n");

    Before = CountToasts();
    ok(SendShellToast(Tray, Reply, SHELL_TOAST_SHOW, L"apitest-owner", L"Mine") == TRUE, "The own toast was not taken\n");
    Toast = FindToast(NULL);
    ok(Toast != NULL, "The own toast is not shown\n");
    if (Toast)
    {
        /* A toast under the pointer does not expire */
        GetWindowRect(Toast, &Rect);
        SetCursorPos((Rect.left + Rect.right) / 2, (Rect.top + Rect.bottom) / 2);
        SendMessageW(Toast, WM_MOUSEMOVE, 0, MAKELPARAM((Rect.right - Rect.left) / 2, (Rect.bottom - Rect.top) / 2));
    }
    ok(RunChild(L"LNTTHEME_TOAST", L"1"), "Another program could close or replace this program's toast\n");
    ok(CountToasts() == Before + 1, "%u pop-ups after another program used the same key, expected %u\n", CountToasts(),
       Before + 1);
    ok(SendShellToast(Tray, Reply, SHELL_TOAST_CLOSE, L"apitest-owner", NULL) == TRUE, "The own toast was not closed\n");
    ok(CountToasts() == Before, "%u pop-ups after closing the own toast, expected %u\n", CountToasts(), Before);
    TestShellToastIconPath(Tray, Reply);
    SendMessageW(Reply, WM_CLOSE, 0, 0);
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
WriteTaskbarStyle(VOID)
{
    WCHAR Root[MAX_PATH], Path[MAX_PATH];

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
    wsprintfW(Path, L"%s\\plasmarc", Root);
    ok(WriteFile2(Path, TaskbarGlassSettings, sizeof(TaskbarGlassSettings) - 1), "The style settings could not be written\n");
    wsprintfW(Path, L"%s\\widgets\\tasks.svg", Root);
    ok(WriteFile2(Path, DockTasks, sizeof(DockTasks) - 1), "The task image could not be written\n");
    wsprintfW(Path, L"%s\\translucent", Root);
    CreateDirectoryW(Path, NULL);
    wsprintfW(Path, L"%s\\translucent\\widgets", Root);
    CreateDirectoryW(Path, NULL);
    wsprintfW(Path, L"%s\\translucent\\widgets\\panel-background.svg", Root);
    ok(WriteFile2(Path, TranslucentTaskbarPanel, sizeof(TranslucentTaskbarPanel) - 1),
       "The translucent panel image could not be written\n");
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
}

static VOID
TestTaskbar(VOID)
{
    WCHAR Previous[MAX_PATH] = L"", PreviousGlobal[MAX_PATH] = L"";
    DWORD PreviousSize = sizeof(Previous), PreviousGlobalSize;
    BOOL HadPrevious, HadPreviousGlobal, Animate;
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
    WriteTaskbarStyle();

    ok(RegCreateKeyExW(HKEY_CURRENT_USER, LNT_THEME_KEY, 0, NULL, 0, KEY_ALL_ACCESS, NULL, &Key, NULL) ==
           ERROR_SUCCESS,
       "The theme key could not be created\n");
    HadPrevious = RegQueryValueExW(Key, LNT_THEME_VALUE_STYLE, NULL, NULL, (LPBYTE)Previous, &PreviousSize) ==
                  ERROR_SUCCESS;
    RegSetValueExW(Key, LNT_THEME_VALUE_STYLE, 0, REG_SZ, (const BYTE *)L"lnttest", sizeof(L"lnttest"));
    PreviousGlobalSize = sizeof(PreviousGlobal);
    HadPreviousGlobal = RegQueryValueExW(Key, LNT_THEME_VALUE_GLOBAL, NULL, NULL, (LPBYTE)PreviousGlobal,
                                         &PreviousGlobalSize) == ERROR_SUCCESS;
    WriteLayoutThemes();
    SetGlobalThemeValue(L"org.lnttest.kickoff");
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
    TestShellToastHandoff(Tray);
    TestPlasmaToastTranslucent();
    TestLightPanelText(Tray, Key);

    if (HadPrevious)
        RegSetValueExW(Key, LNT_THEME_VALUE_STYLE, 0, REG_SZ, (const BYTE *)Previous,
                       (lstrlenW(Previous) + 1) * sizeof(WCHAR));
    else
        RegDeleteValueW(Key, LNT_THEME_VALUE_STYLE);
    SetGlobalThemeValue(HadPreviousGlobal ? PreviousGlobal : NULL);
    RegCloseKey(Key);
    SendMessageW(Tray, WM_THEMECHANGED, 0, 0);
    RedrawWindow(Tray, NULL, NULL, RDW_ERASE | RDW_INVALIDATE | RDW_FRAME | RDW_ALLCHILDREN | RDW_UPDATENOW);
}

static const char WidgetConfig[] =
    "[%General]\n"
    "author=LiberNT tests\n"
    "scroll_width=14\n"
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
    "text.default.color=#abcdef\n"
    "\n"
    "[LntTestTextOnly]\n"
    "text.normal.color=#654321\n"
    "\n"
    "[PanelButtonTool]\n"
    "inherits=PanelButtonCommand\n"
    "frame.top=1\n"
    "\n"
    "[ScrollbarGroove]\n"
    "frame=false\n"
    "interior=true\n"
    "interior.element=groove\n"
    "\n"
    "[ScrollbarSlider]\n"
    "frame=false\n"
    "interior=true\n"
    "interior.element=slider\n"
    "\n"
    "[IndicatorArrow]\n"
    "indicator.element=arrow\n"
    "indicator.size=10\n";

static const char WidgetImage[] =
    "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"100\" height=\"100\">\n"
    "<rect id=\"button-normal\" x=\"10\" y=\"10\" width=\"10\" height=\"10\" fill=\"#808080\"/>\n"
    "<rect id=\"button-pressed\" x=\"30\" y=\"10\" width=\"10\" height=\"10\" fill=\"#404040\"/>\n"
    "<rect id=\"button-default\" x=\"70\" y=\"10\" width=\"10\" height=\"10\" fill=\"#2060c0\"/>\n"
    "<rect id=\"button-normal-top\" x=\"10\" y=\"0\" width=\"10\" height=\"3\" fill=\"#ff0000\"/>\n"
    "<rect id=\"button-normal-bottom\" x=\"10\" y=\"20\" width=\"10\" height=\"4\" fill=\"#00ff00\"/>\n"
    "<rect id=\"button-normal-left\" x=\"8\" y=\"10\" width=\"2\" height=\"10\" fill=\"#0000ff\"/>\n"
    "<rect id=\"button-normal-right\" x=\"20\" y=\"10\" width=\"5\" height=\"10\" fill=\"#ffff00\"/>\n"
    "<rect id=\"button-normal-topleft\" x=\"8\" y=\"0\" width=\"2\" height=\"3\" fill=\"#ff00ff\"/>\n"
    "<rect id=\"button-normal-topright\" x=\"20\" y=\"0\" width=\"5\" height=\"3\" fill=\"#00ffff\"/>\n"
    "<rect id=\"button-normal-bottomleft\" x=\"8\" y=\"20\" width=\"2\" height=\"4\" fill=\"#800000\"/>\n"
    "<rect id=\"button-normal-bottomright\" x=\"20\" y=\"20\" width=\"5\" height=\"4\" fill=\"#008000\"/>\n"
    "<rect id=\"groove-normal\" x=\"50\" y=\"30\" width=\"10\" height=\"10\" fill=\"#00ff00\"/>\n"
    "<g id=\"slider-normal\"><rect x=\"50\" y=\"50\" width=\"10\" height=\"10\" fill=\"#ff0000\"/>"
    "<rect x=\"60\" y=\"50\" width=\"10\" height=\"10\" fill=\"#0000ff\"/></g>\n"
    "<rect id=\"arrow-right-normal\" x=\"80\" y=\"80\" width=\"10\" height=\"10\" fill=\"#ff8000\"/>\n"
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
    ok(WidgetPixel(pRenderW, Widgets, L"IndicatorArrow", L"right-normal", 0, 15, 10) == 0xFFFF8000,
       "The arrow indicator is not drawn from its indicator element at the centre\n");
    ok(WidgetPixel(pRenderW, Widgets, L"IndicatorArrow", L"right-pressed", 0, 10, 5) == 0xFFFF8000 &&
           WidgetPixel(pRenderW, Widgets, L"IndicatorArrow", L"right-normal", 0, 9, 10) == 0 &&
           WidgetPixel(pRenderW, Widgets, L"IndicatorArrow", L"right-normal", 0, 20, 10) == 0,
       "The arrow indicator is not its indicator.size square centred in the widget\n");
    ok(WidgetPixel(pRenderW, Widgets, L"ScrollbarGroove", L"default", 0, 10, 10) == 0xFF00FF00,
       "A section without a default element does not draw its normal one for the default state\n");
    {
        typedef HRESULT(WINAPI * PFN_TEXTCOLOR)(HLNTWIDGETS, PCWSTR, PCWSTR, DWORD, COLORREF *);
        PFN_TEXTCOLOR pTextColor = (PFN_TEXTCOLOR)GetProcAddress(Engine, "LntThemeGetWidgetTextColor");
        COLORREF Text = 0;

        ok(pTextColor && pTextColor(Widgets, L"LntTestTextOnly", L"default", 0, &Text) == S_OK &&
               Text == RGB(0x65, 0x43, 0x21),
           "A section without text.default.color gives 0x%06lx for the default state instead of its normal text colour\n",
           Text);
    }
    ok(WidgetPixel(pRenderW, Widgets, L"PanelButtonCommand", L"pressed", LNT_WIDGET_INACTIVE, 10, 10) == 0xFF404040,
       "The inactive pressed interior does not fall back to the active one\n");
    ok(WidgetPixel(pRenderW, Widgets, L"PanelButtonTool", L"normal", 0, 10, 0) == 0xFFFF0000,
       "The inherited tool button has a wrong top frame\n");
    ok(WidgetPixel(pRenderW, Widgets, L"PanelButtonTool", L"normal", 0, 10, 1) == 0xFF808080,
       "The inherited tool button has a wrong interior\n");
    ok(WidgetPixel(pRenderW, Widgets, L"NoSuchSection", L"normal", 0, 10, 10) == 0,
       "A missing section draws something\n");
    {
        static const POINT Probes[] = { { 0, 0 }, { 10, 1 }, { 29, 2 }, { 1, 10 }, { 25, 10 }, { 10, 16 }, { 29, 19 } };
        HBITMAP Bitmap = NULL;
        DIBSECTION Dib;

        ok(pRenderW(Widgets, L"PanelButtonCommand", L"normal", LNT_WIDGET_VERTICAL, 20, 30, 96, &Bitmap) == S_OK &&
               Bitmap && GetObjectW(Bitmap, sizeof(Dib), &Dib) == sizeof(Dib) && Dib.dsBm.bmWidth == 20 &&
               Dib.dsBm.bmHeight == 30,
           "A vertical widget could not be rendered at 20x30\n");
        for (UINT i = 0; Bitmap && i < _countof(Probes); i++)
        {
            ULONG Want = WidgetPixel(pRenderW, Widgets, L"PanelButtonCommand", L"normal", 0, Probes[i].x, Probes[i].y);
            ULONG Got = ((const ULONG *)Dib.dsBm.bmBits)[Probes[i].x * 20 + Probes[i].y];

            ok(Got == Want, "The vertical widget at %ld,%ld is 0x%08lx instead of the transposed 0x%08lx\n",
               Probes[i].y, Probes[i].x, Got, Want);
        }
        if (Bitmap)
            DeleteObject(Bitmap);
    }
    pCloseW(Widgets);
}

static LRESULT CALLBACK
MagentaParentProc(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam)
{
    if (Message == WM_ERASEBKGND || Message == WM_PRINTCLIENT || Message == WM_PAINT)
    {
        PAINTSTRUCT Paint;
        HDC Dc = Message == WM_PAINT ? BeginPaint(Window, &Paint) : (HDC)wParam;
        HBRUSH Brush = CreateSolidBrush(RGB(255, 0, 255));
        RECT Client;

        GetClientRect(Window, &Client);
        FillRect(Dc, &Client, Brush);
        DeleteObject(Brush);
        if (Message == WM_PAINT)
            EndPaint(Window, &Paint);
        return Message == WM_ERASEBKGND;
    }
    return DefWindowProcW(Window, Message, wParam, lParam);
}

static LRESULT CALLBACK
BlankParentProc(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam)
{
    if (Message == WM_ERASEBKGND)
        return 1;
    if (Message == WM_PRINTCLIENT)
        return 0;
    return DefWindowProcW(Window, Message, wParam, lParam);
}

static VOID
ThemeSelectionChanged(VOID)
{
    HWND Window = CreateWindowExW(0, L"STATIC", L"Theme change", WS_OVERLAPPEDWINDOW, 0, 0, 100, 100, NULL, NULL,
                                  GetModuleHandleW(NULL), NULL);

    if (Window)
    {
        SendMessageW(Window, WM_THEMECHANGED, 0, 0);
        DestroyWindow(Window);
    }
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
    ThemeSelectionChanged();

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
            ok(GetThemeColor(Theme, BP_PUSHBUTTON, PBS_DEFAULTED, TMT_TEXTCOLOR, &Text) == S_OK &&
                   Text == RGB(0xab, 0xcd, 0xef),
               "The default push button text colour is 0x%06lx instead of the Kvantum text.default colour\n", Text);
        }
        ok(DrawThemeBackground(Theme, Memory, BP_PUSHBUTTON, PBS_DEFAULTED, &Rect, NULL) == S_OK,
           "Drawing the default push button failed\n");
        GdiFlush();
        ok((Bits[10 * 30 + 10] & 0xFFFFFF) == 0x2060C0 && (Bits[1 * 30 + 10] & 0xFFFFFF) == 0xFF0000,
           "The default push button is 0x%06lx inside and 0x%06lx on top instead of the Kvantum default interior in the "
           "normal frame\n", Bits[10 * 30 + 10] & 0xFFFFFF, Bits[1 * 30 + 10] & 0xFFFFFF);
        CloseThemeData(Theme);
    }
    Theme = OpenThemeData(NULL, L"SCROLLBAR");
    ok(Theme != NULL, "No SCROLLBAR theme data\n");
    if (Theme && Bits)
    {
        RECT Vertical = { 0, 0, 10, 20 }, Horizontal = { 0, 0, 20, 10 };

        ok(DrawThemeBackground(Theme, Memory, SBP_THUMBBTNVERT, SCRBS_NORMAL, &Vertical, NULL) == S_OK,
           "Drawing the vertical thumb failed\n");
        GdiFlush();
        ok((Bits[2 * 30 + 5] & 0xFFFFFF) == 0xFF0000 && (Bits[17 * 30 + 5] & 0xFFFFFF) == 0x0000FF,
           "The vertical thumb is 0x%06lx above and 0x%06lx below instead of the transposed Kvantum slider\n",
           Bits[2 * 30 + 5] & 0xFFFFFF, Bits[17 * 30 + 5] & 0xFFFFFF);
        ok(DrawThemeBackground(Theme, Memory, SBP_THUMBBTNHORZ, SCRBS_NORMAL, &Horizontal, NULL) == S_OK,
           "Drawing the horizontal thumb failed\n");
        GdiFlush();
        ok((Bits[5 * 30 + 2] & 0xFFFFFF) == 0xFF0000 && (Bits[5 * 30 + 17] & 0xFFFFFF) == 0x0000FF,
           "The horizontal thumb is 0x%06lx left and 0x%06lx right instead of the Kvantum slider\n",
           Bits[5 * 30 + 2] & 0xFFFFFF, Bits[5 * 30 + 17] & 0xFFFFFF);
        ok(DrawThemeBackground(Theme, Memory, SBP_LOWERTRACKVERT, SCRBS_NORMAL, &Vertical, NULL) == S_OK,
           "Drawing the track failed\n");
        GdiFlush();
        ok((Bits[10 * 30 + 5] & 0xFFFFFF) == 0x00FF00, "The track is 0x%06lx instead of the Kvantum groove\n",
           Bits[10 * 30 + 5] & 0xFFFFFF);
        Bits[10 * 30 + 5] = 0x123456;
        ok(DrawThemeBackground(Theme, Memory, SBP_ARROWBTN, ABS_UPNORMAL, &Vertical, NULL) == S_OK,
           "Drawing the arrow cell failed\n");
        GdiFlush();
        ok((Bits[10 * 30 + 5] & 0xFFFFFF) == 0x00FF00,
           "The arrow cell is 0x%06lx instead of the groove of an arrowless Kvantum scrollbar\n",
           Bits[10 * 30 + 5] & 0xFFFFFF);
        Bits[10 * 30 + 5] = 0x123456;
        ok(DrawThemeBackground(Theme, Memory, SBP_GRIPPERVERT, SCRBS_NORMAL, &Vertical, NULL) == S_OK,
           "Drawing the gripper failed\n");
        GdiFlush();
        ok((Bits[10 * 30 + 5] & 0xFFFFFF) == 0x123456, "The gripper drew 0x%06lx over the Kvantum slider\n",
           Bits[10 * 30 + 5] & 0xFFFFFF);
        ok(!IsThemeBackgroundPartiallyTransparent(Theme, SBP_LOWERTRACKVERT, SCRBS_NORMAL),
           "The opaque Kvantum groove is reported transparent\n");
        ok(IsThemeBackgroundPartiallyTransparent(Theme, SBP_GRIPPERVERT, SCRBS_NORMAL),
           "The gripper the Kvantum theme does not draw is reported opaque\n");
        CloseThemeData(Theme);
    }
    {
        HWND Host = CreateWindowExW(WS_EX_TOOLWINDOW, L"STATIC", L"", WS_POPUP | WS_VISIBLE, 0, 0, 60, 200, NULL, NULL,
                                    NULL, NULL);
        HWND Bar = Host ? CreateWindowExW(0, L"SCROLLBAR", L"", WS_CHILD | WS_VISIBLE | SBS_VERT, 0, 0, 20, 200, Host,
                                          NULL, NULL, NULL)
                        : NULL;
        SCROLLINFO Info = { sizeof(Info), SIF_ALL, 0, 99, 20, 0 };
        SCROLLBARINFO Bar2 = { sizeof(Bar2) };

        ok(Bar != NULL, "The scrollbar control could not be created\n");
        if (Bar)
        {
            HDC Dc;
            LONG Length;
            COLORREF Top, Bottom, Track;

            SetScrollInfo(Bar, SB_CTL, &Info, TRUE);
            RedrawWindow(Bar, NULL, NULL, RDW_INVALIDATE | RDW_UPDATENOW);
            GetScrollBarInfo(Bar, OBJID_CLIENT, &Bar2);
            Length = Bar2.xyThumbBottom - Bar2.xyThumbTop;
            Dc = GetDC(Bar);
            Top = GetPixel(Dc, 10, Bar2.xyThumbTop + Length / 4);
            Bottom = GetPixel(Dc, 10, Bar2.xyThumbBottom - 1 - Length / 4);
            Track = GetPixel(Dc, 10, Bar2.xyThumbBottom + 10);
            ReleaseDC(Bar, Dc);
            ok(Length > 0 && Top == RGB(255, 0, 0) && Bottom == RGB(0, 0, 255),
               "The scrollbar control thumb (%ld long) is 0x%06lx above and 0x%06lx below instead of the Kvantum "
               "slider\n", Length, Top, Bottom);
            ok(Track == RGB(0, 255, 0), "The scrollbar control track is 0x%06lx instead of the Kvantum groove\n", Track);
        }
        if (Host)
            DestroyWindow(Host);
    }
    {
        WNDCLASSW Class = { 0 };
        HWND Host, Bar;
        SCROLLINFO Info = { sizeof(Info), SIF_ALL, 0, 99, 20, 0 };
        SCROLLBARINFO Geometry = { sizeof(Geometry) };

        RegSetValueExW(Key, LNT_THEME_VALUE_WIDGETS, 0, REG_SZ, (const BYTE *)L"Earzu", sizeof(L"Earzu"));

        ThemeSelectionChanged();
        Class.lpfnWndProc = MagentaParentProc;
        Class.hInstance = GetModuleHandleW(NULL);
        Class.lpszClassName = L"LntMagentaParent";
        RegisterClassW(&Class);
        Host = CreateWindowExW(WS_EX_TOOLWINDOW, L"LntMagentaParent", L"", WS_POPUP | WS_VISIBLE, 0, 0, 60, 200, NULL,
                               NULL, GetModuleHandleW(NULL), NULL);
        Bar = Host ? CreateWindowExW(0, L"SCROLLBAR", L"", WS_CHILD | WS_VISIBLE | SBS_VERT, 0, 0,
                                     GetSystemMetrics(SM_CXVSCROLL), 200, Host, NULL, NULL, NULL)
                   : NULL;
        ok(Bar != NULL, "The Earzu scrollbar control could not be created\n");
        if (Bar)
        {
            HDC Dc;
            LONG Middle, Lane = GetSystemMetrics(SM_CXVSCROLL) / 2;
            COLORREF Track, Thumb;

            UpdateWindow(Host);
            SetScrollInfo(Bar, SB_CTL, &Info, TRUE);
            RedrawWindow(Bar, NULL, NULL, RDW_INVALIDATE | RDW_UPDATENOW);
            GetScrollBarInfo(Bar, OBJID_CLIENT, &Geometry);
            Middle = (Geometry.xyThumbTop + Geometry.xyThumbBottom) / 2;
            Dc = GetDC(Bar);
            Track = GetPixel(Dc, Lane, Geometry.xyThumbBottom + 10);
            Thumb = GetPixel(Dc, Lane, Middle);
            ReleaseDC(Bar, Dc);
            ok(Track == RGB(255, 0, 255), "The transparent Earzu track shows 0x%06lx instead of its parent\n", Track);
            ok(Thumb == RGB(140, 0, 140), "The Earzu thumb over its parent is 0x%06lx instead of 0x8c008c\n", Thumb);
        }
        if (Host)
        {
            HWND View = CreateWindowExW(0, L"STATIC", L"", WS_CHILD | WS_VISIBLE | WS_BORDER | WS_VSCROLL, 0, 0, 60, 200,
                                        Host, NULL, NULL, NULL);
            SCROLLBARINFO NonClient = { sizeof(NonClient) };

            ok(View != NULL, "The scrolled child could not be created\n");
            if (View)
            {
                RECT Window;
                HDC Dc;
                COLORREF Track;

                SetScrollInfo(View, SB_VERT, &Info, TRUE);
                RedrawWindow(View, NULL, NULL, RDW_INVALIDATE | RDW_FRAME | RDW_UPDATENOW);
                GetScrollBarInfo(View, OBJID_VSCROLL, &NonClient);
                GetWindowRect(View, &Window);
                Dc = GetWindowDC(View);
                Track = GetPixel(Dc, (NonClient.rcScrollBar.left + NonClient.rcScrollBar.right) / 2 - Window.left,
                                 NonClient.rcScrollBar.top - Window.top + NonClient.xyThumbBottom + 10);
                ReleaseDC(View, Dc);
                ok(Track == RGB(255, 0, 255),
                   "The transparent Earzu track of a bordered child window shows 0x%06lx instead of its parent\n", Track);
                DestroyWindow(View);
            }
        }
        if (Host)
            DestroyWindow(Host);
        UnregisterClassW(L"LntMagentaParent", GetModuleHandleW(NULL));
        RegSetValueExW(Key, LNT_THEME_VALUE_WIDGETS, 0, REG_SZ, (const BYTE *)L"lnttest", sizeof(L"lnttest"));
        ThemeSelectionChanged();
    }
    {
        WNDCLASSW Class = { 0 };
        HWND Host, View;

        RegSetValueExW(Key, LNT_THEME_VALUE_WIDGETS, 0, REG_SZ, (const BYTE *)L"Earzu", sizeof(L"Earzu"));

        ThemeSelectionChanged();
        Class.lpfnWndProc = BlankParentProc;
        Class.hInstance = GetModuleHandleW(NULL);
        Class.lpszClassName = L"LntBlankParent";
        RegisterClassW(&Class);
        Host = CreateWindowExW(0, L"LntBlankParent", L"", WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN, 0, 0, 300, 200, NULL,
                               NULL, GetModuleHandleW(NULL), NULL);
        View = Host ? CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"",
                                      WS_CHILD | WS_VISIBLE | WS_HSCROLL | WS_VSCROLL | ES_MULTILINE, 0, 0, 200, 150, Host, NULL, NULL, NULL)
                    : NULL;
        ok(View != NULL, "The edit control in a parent that paints nothing could not be created\n");
        if (View)
        {
            SCROLLBARINFO NonClient = { sizeof(NonClient) };
            HBRUSH Poison = CreateSolidBrush(RGB(255, 0, 255));
            RECT Window, Bar, Corner;
            HDC Dc;
            COLORREF Track, Between;

            ShowWindow(Host, SW_MAXIMIZE);
            UpdateWindow(Host);
            GetScrollBarInfo(View, OBJID_VSCROLL, &NonClient);
            GetWindowRect(View, &Window);
            Bar = NonClient.rcScrollBar;
            OffsetRect(&Bar, -Window.left, -Window.top);
            SetRect(&Corner, Bar.left, Bar.bottom, Bar.right, Bar.bottom + GetSystemMetrics(SM_CYHSCROLL));
            Dc = GetWindowDC(View);
            FillRect(Dc, &Bar, Poison);
            FillRect(Dc, &Corner, Poison);
            ReleaseDC(View, Dc);
            DeleteObject(Poison);
            RedrawWindow(View, NULL, NULL, RDW_INVALIDATE | RDW_FRAME | RDW_UPDATENOW);
            Dc = GetWindowDC(View);
            Track = GetPixel(Dc, (Bar.left + Bar.right) / 2, Bar.top + (Bar.bottom - Bar.top) * 3 / 4);
            Between = GetPixel(Dc, (Corner.left + Corner.right) / 2, (Corner.top + Corner.bottom) / 2);
            ReleaseDC(View, Dc);
            ok(Track == GetSysColor(COLOR_WINDOW),
               "The transparent Earzu track of an edit control whose parent paints nothing is 0x%06lx instead of the "
               "view background 0x%06lx\n", Track, GetSysColor(COLOR_WINDOW));
            ok(Between == Track, "The corner between the Earzu scroll bars is 0x%06lx instead of the track's 0x%06lx\n",
               Between, Track);
        }
        if (Host)
            DestroyWindow(Host);
        UnregisterClassW(L"LntBlankParent", GetModuleHandleW(NULL));
        RegSetValueExW(Key, LNT_THEME_VALUE_WIDGETS, 0, REG_SZ, (const BYTE *)L"lnttest", sizeof(L"lnttest"));
        ThemeSelectionChanged();
    }
    SelectObject(Memory, Old);
    DeleteObject(Bitmap);
    DeleteDC(Memory);
    if (HadPrevious)
        RegSetValueExW(Key, LNT_THEME_VALUE_WIDGETS, 0, REG_SZ, (const BYTE *)Previous,
                       (lstrlenW(Previous) + 1) * sizeof(WCHAR));
    else
        RegDeleteValueW(Key, LNT_THEME_VALUE_WIDGETS);
    ThemeSelectionChanged();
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

                    for (INT Pass = 0; Pass < 3; Pass++)
                    {
                        for (INT i = 0; i < 120 * 64; i++)
                            Bits[i] = 0x00ABCDEF;
                        DrawThemeBackground(Theme, Memory, PartId, StateId, &Rect, NULL);
                        GdiFlush();
                    }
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
    ThemeSelectionChanged();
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

typedef struct _COLOR_TABLES
{
    COLORREF Live[COLOR_MENUBAR + 1];
    COLORREF Defaults[COLOR_MENUBAR + 1];
} COLOR_TABLES;

static BOOL
ReadColorTables(COLOR_TABLES *Tables)
{
    typedef BOOL(WINAPI * PFN_GET)(BOOL, INT, COLORREF *);
    PFN_GET pGet = (PFN_GET)GetProcAddress(GetModuleHandleW(L"user32.dll"), "UserGetSysColorTable");

    return pGet && pGet(FALSE, COLOR_MENUBAR + 1, Tables->Live) && pGet(TRUE, COLOR_MENUBAR + 1, Tables->Defaults);
}

static VOID
WriteColorTables(const COLOR_TABLES *Tables)
{
    typedef BOOL(WINAPI * PFN_SET)(BOOL, INT, const INT *, const COLORREF *);
    PFN_SET pSet = (PFN_SET)GetProcAddress(GetModuleHandleW(L"user32.dll"), "UserSetSysColorTable");
    INT Elements[COLOR_MENUBAR + 1];

    for (INT Index = 0; Index <= COLOR_MENUBAR; Index++)
        Elements[Index] = Index;
    if (pSet)
    {
        pSet(FALSE, COLOR_MENUBAR + 1, Elements, Tables->Live);
        pSet(TRUE, COLOR_MENUBAR + 1, Elements, Tables->Defaults);
    }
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
    BOOL Flat = FALSE, Switch;
    COLOR_TABLES Saved, Applied;
    HRESULT Result;

    if (File == INVALID_HANDLE_VALUE || !pReapply)
        ExitProcess(1);
    Switch = GetEnvironmentVariableW(L"LNTTHEME_SWITCH", NULL, 0) != 0;
    if (Switch && !ReadColorTables(&Saved))
        ExitProcess(3);
    if (Switch)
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
    if (!ReadColorTables(&Applied))
    {
        CloseHandle(File);
        if (Switch)
            WriteColorTables(&Saved);
        ExitProcess(4);
    }
    for (INT Index = 0; Index <= COLOR_MENUBAR; Index++)
    {
        wsprintfA(Line, "color %d %06lx\n", Index, Applied.Live[Index]);
        WriteFile(File, Line, lstrlenA(Line), &Written, NULL);
    }
    wsprintfA(Line, "values %lu\n", pCount ? pCount() - Before : 0);
    WriteFile(File, Line, lstrlenA(Line), &Written, NULL);
    CloseHandle(File);
    if (Switch)
        WriteColorTables(&Saved);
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

typedef struct _EARZU_SEEN
{
    BOOL Global;
    BOOL GlobalDark;
    BOOL Style;
    BOOL StyleDark;
    BOOL Scheme;
    BOOL SchemeDark;
} EARZU_SEEN;

static BOOL CALLBACK
CollectEarzu(LNT_THEME_KIND Kind, PCWSTR Id, PCWSTR Name, PVOID Context)
{
    EARZU_SEEN *Seen = Context;

    if (Kind == LntThemeKindGlobal && !lstrcmpW(Id, L"org.libernt.earzu") && !lstrcmpW(Name, L"Earzu"))
        Seen->Global = TRUE;
    if (Kind == LntThemeKindGlobal && !lstrcmpW(Id, L"org.libernt.earzudark") && !lstrcmpW(Name, L"Earzu Dark"))
        Seen->GlobalDark = TRUE;
    if (Kind == LntThemeKindPlasmaStyle && !lstrcmpW(Id, L"earzu"))
        Seen->Style = TRUE;
    if (Kind == LntThemeKindPlasmaStyle && !lstrcmpW(Id, L"earzu-dark"))
        Seen->StyleDark = TRUE;
    if (Kind == LntThemeKindColorScheme && !lstrcmpW(Id, L"Earzu"))
        Seen->Scheme = TRUE;
    if (Kind == LntThemeKindColorScheme && !lstrcmpW(Id, L"EarzuDark"))
        Seen->SchemeDark = TRUE;
    return TRUE;
}

static VOID
TestShippedEarzu(VOID)
{
    typedef HRESULT(WINAPI *PFN_ENUM)(LNT_ENUM_THEME_PROC, PVOID);
    HMODULE Engine = GetModuleHandleW(L"lnttheme.dll");
    PFN_ENUM pEnum = Engine ? (PFN_ENUM)GetProcAddress(Engine, "LntThemeEnumThemes") : NULL;
    EARZU_SEEN Seen = { FALSE, FALSE, FALSE, FALSE, FALSE, FALSE };
    static const PCWSTR Files[] = {
        L"%SystemRoot%\\Resources\\Themes\\KDE\\plasma\\desktoptheme\\earzu\\translucent\\dialogs\\background.svg",
        L"%SystemRoot%\\Resources\\Themes\\KDE\\plasma\\desktoptheme\\earzu-dark\\opaque\\widgets\\panel-background.svg",
        L"%SystemRoot%\\Resources\\Themes\\KDE\\plasma\\look-and-feel\\org.libernt.earzu\\contents\\defaults",
        L"%SystemRoot%\\Resources\\Themes\\KDE\\aurorae\\themes\\earzu\\decoration.svg",
        L"%SystemRoot%\\Resources\\Themes\\KDE\\aurorae\\themes\\earzu-dark\\close.svg",
    };
    WCHAR Path[MAX_PATH];

    ok(pEnum != NULL, "lnttheme.dll misses LntThemeEnumThemes\n");
    if (!pEnum)
        return;
    for (UINT i = 0; i < _countof(Files); i++)
    {
        ExpandEnvironmentStringsW(Files[i], Path, _countof(Path));
        ok(GetFileAttributesW(Path) != INVALID_FILE_ATTRIBUTES, "The system misses %ls\n", Path);
    }
    ok(pEnum(CollectEarzu, &Seen) == S_OK, "The themes could not be listed\n");
    ok(Seen.Global && Seen.GlobalDark, "The system offers no Earzu (%d) or Earzu Dark (%d) global theme\n", Seen.Global,
       Seen.GlobalDark);
    ok(Seen.Style && Seen.StyleDark, "The system offers no earzu (%d) or earzu-dark (%d) Plasma style\n", Seen.Style,
       Seen.StyleDark);
    ok(Seen.Scheme && Seen.SchemeDark, "The system offers no Earzu (%d) or EarzuDark (%d) colour scheme\n", Seen.Scheme,
       Seen.SchemeDark);
    {
        typedef HRESULT(WINAPI *PFN_GLASS)(HLNTSTYLE, PCWSTR, PULONG, PULONG);
        PFN_GLASS pGlass = (PFN_GLASS)GetProcAddress(Engine, "LntThemeGetStyleGlass");
        static const struct
        {
            PCWSTR Style;
            PCWSTR Image;
            HRESULT Result;
            ULONG Blur;
            ULONG Saturation;
        } Glass[] = {
            { L"earzu", L"widgets/panel-background", S_OK, 40, 170 },
            { L"earzu", L"dialogs/background", S_OK, 60, 170 },
            { L"earzu-dark", L"widgets/tooltip", S_OK, 60, 150 },
            { L"earzu", L"widgets/button", S_FALSE, 0, 100 },
        };

        ok(pGlass != NULL, "lnttheme.dll misses LntThemeGetStyleGlass\n");
        for (UINT i = 0; pGlass && i < _countof(Glass); i++)
        {
            WCHAR Template[MAX_PATH];
            HLNTSTYLE Style = NULL;
            ULONG Blur = 1, Saturation = 1;
            HRESULT Result;

            wsprintfW(Template, L"%%SystemRoot%%\\Resources\\Themes\\KDE\\plasma\\desktoptheme\\%s", Glass[i].Style);
            ExpandEnvironmentStringsW(Template, Path, _countof(Path));
            if (pOpenStyle(Path, NULL, 0, &Style) != S_OK || !Style)
            {
                ok(FALSE, "The %ls style could not be opened\n", Glass[i].Style);
                continue;
            }
            Result = pGlass(Style, Glass[i].Image, &Blur, &Saturation);
            ok(Result == Glass[i].Result && Blur == Glass[i].Blur && Saturation == Glass[i].Saturation,
               "The %ls glass behind %ls is 0x%08lx, blur %lu, saturation %lu\n", Glass[i].Style, Glass[i].Image,
               Result, Blur, Saturation);
            pCloseStyle(Style);
        }
    }
    {
        static const struct
        {
            PCWSTR Image;
            INT Width, Height;
        } Plates[] = {
            { L"dialogs/background", 320, 200 },
            { L"widgets/tooltip", 160, 34 },
        };
        HLNTSTYLE Style = NULL;

        ExpandEnvironmentStringsW(L"%SystemRoot%\\Resources\\Themes\\KDE\\plasma\\desktoptheme\\earzu", Path,
                                  _countof(Path));
        ok(pOpenStyle(Path, NULL, LNT_STYLE_TRANSLUCENT, &Style) == S_OK && Style,
           "The translucent earzu style could not be opened\n");
        for (UINT i = 0; Style && i < _countof(Plates); i++)
        {
            HBITMAP Bitmap = NULL;
            DIBSECTION Dib;
            ULONG Pixel = 0xDEADBEEF;

            if (pRender(Style, Plates[i].Image, NULL, LNT_FRAME_BORDER_ALL, Plates[i].Width, Plates[i].Height, 96,
                        LntColorSetWindow, LntSvgStatusNormal, &Bitmap) == S_OK &&
                Bitmap && GetObjectW(Bitmap, sizeof(Dib), &Dib) == sizeof(Dib) && Dib.dsBm.bmBits)
                Pixel = ((const ULONG *)Dib.dsBm.bmBits)[(Plates[i].Height / 2) * Plates[i].Width + Plates[i].Width / 2];
            if (Bitmap)
                DeleteObject(Bitmap);
            ok(Pixel == 0xBDB0B6BC, "The light Earzu %ls plate is 0x%08lx instead of 0xBDB0B6BC\n", Plates[i].Image,
               Pixel);
        }
        if (Style)
            pCloseStyle(Style);
    }
    {
        static const PCWSTR Styles[] = { L"earzu", L"earzu-dark" };

        for (UINT i = 0; i < _countof(Styles); i++)
        {
            WCHAR Template[MAX_PATH];
            HLNTSTYLE Style = NULL;
            HBITMAP Bitmap = NULL;
            DIBSECTION Dib;
            ULONG Centre = 0, Rim = 0xFFFFFFFF;

            wsprintfW(Template, L"%%SystemRoot%%\\Resources\\Themes\\KDE\\plasma\\desktoptheme\\%s", Styles[i]);
            ExpandEnvironmentStringsW(Template, Path, _countof(Path));
            if (pOpenStyle(Path, NULL, 0, &Style) != S_OK || !Style)
            {
                ok(FALSE, "The %ls style could not be opened\n", Styles[i]);
                continue;
            }
            if (pRender(Style, L"widgets/tasks", L"focus", LNT_FRAME_BORDER_ALL, 48, 48, 96, LntColorSetWindow,
                        LntSvgStatusNormal, &Bitmap) == S_OK &&
                Bitmap && GetObjectW(Bitmap, sizeof(Dib), &Dib) == sizeof(Dib) && Dib.dsBm.bmBits)
            {
                Centre = ((const ULONG *)Dib.dsBm.bmBits)[24 * 48 + 24];
                Rim = ((const ULONG *)Dib.dsBm.bmBits)[0 * 48 + 24];
            }
            if (Bitmap)
                DeleteObject(Bitmap);
            ok(Centre >> 24 != 0, "The %ls focused dock cell draws no plate (0x%08lx)\n", Styles[i], Centre);
            ok(Rim >> 24 <= Centre >> 24,
               "The %ls focused dock cell draws a ring: its rim 0x%08lx is stronger than its plate 0x%08lx\n",
               Styles[i], Rim, Centre);
            pCloseStyle(Style);
        }
    }
    {
        PFN_OPENWIDGETS pOpen = (PFN_OPENWIDGETS)GetProcAddress(Engine, "LntThemeOpenWidgets");
        PFN_CLOSEWIDGETS pCloseW = (PFN_CLOSEWIDGETS)GetProcAddress(Engine, "LntThemeCloseWidgets");
        PFN_RENDERWIDGET pRenderW = (PFN_RENDERWIDGET)GetProcAddress(Engine, "LntThemeRenderWidget");
        static const struct
        {
            PCWSTR State;
            INT X, Y;
            ULONG Pixel;
            PCWSTR What;
        } Button[] = {
            { L"normal", 10, 10, 0xB8B8B8B8, L"fill-control interior" },
            { L"normal", 10, 0, 0x12000000, L"stroke-control-top edge" },
            { L"normal", 0, 10, 0x12000000, L"stroke-control side" },
            { L"normal", 10, 19, 0x2B000000, L"stroke-control-bottom edge" },
            { L"pressed", 10, 19, 0x12000000, L"pressed stroke-control bottom edge" },
            { L"disabled", 10, 0, 0x12000000, L"disabled stroke-control top edge" },
        };
        static const struct
        {
            PCWSTR Section, State;
            DWORD Flags;
            INT Width, Height, X, Y;
            ULONG Pixel;
            PCWSTR What;
        } Scroll[] = {
            { L"ScrollbarSlider", L"normal", 0, 40, 14, 20, 7, 0x73000000, L"3 px thumb centre" },
            { L"ScrollbarSlider", L"normal", 0, 40, 14, 20, 4, 0x00000000, L"3 px thumb lane" },
            { L"ScrollbarSlider", L"focused", 0, 40, 14, 20, 4, 0x73000000, L"6 px hovered thumb" },
            { L"ScrollbarSlider", L"normal", LNT_WIDGET_VERTICAL, 14, 40, 7, 20, 0x73000000, L"vertical thumb centre" },
            { L"ScrollbarSlider", L"normal", LNT_WIDGET_VERTICAL, 14, 40, 4, 20, 0x00000000, L"vertical thumb lane" },
            { L"ScrollbarSlider", L"normal", 0, 40, 14, 2, 7, 0x00000000, L"5.5 px thumb end inset" },
            { L"ScrollbarGroove", L"normal", 0, 40, 14, 20, 2, 0x00000000, L"transparent groove" },
        };
        HLNTWIDGETS Widgets = NULL;

        ExpandEnvironmentStringsW(L"%SystemRoot%\\Resources\\Themes\\KDE\\Kvantum\\Earzu", Path, _countof(Path));
        ok(pOpen && pCloseW && pRenderW && pOpen(Path, &Widgets) == S_OK && Widgets,
           "The shipped Earzu Kvantum theme could not be opened\n");
        for (UINT i = 0; Widgets && i < _countof(Button); i++)
        {
            ULONG Pixel = WidgetPixel(pRenderW, Widgets, L"PanelButtonCommand", Button[i].State, 0, Button[i].X,
                                      Button[i].Y);

            ok(Pixel == Button[i].Pixel, "The Earzu push button %ls is 0x%08lx instead of 0x%08lx\n", Button[i].What,
               Pixel, Button[i].Pixel);
        }
        for (UINT i = 0; Widgets && i < _countof(Scroll); i++)
        {
            HBITMAP Bitmap = NULL;
            DIBSECTION Dib;
            ULONG Pixel = 0xDEADBEEF;

            if (pRenderW(Widgets, Scroll[i].Section, Scroll[i].State, Scroll[i].Flags, Scroll[i].Width, Scroll[i].Height,
                         96, &Bitmap) == S_OK &&
                Bitmap && GetObjectW(Bitmap, sizeof(Dib), &Dib) == sizeof(Dib))
                Pixel = ((const ULONG *)Dib.dsBm.bmBits)[Scroll[i].Y * Scroll[i].Width + Scroll[i].X];
            if (Bitmap)
                DeleteObject(Bitmap);
            ok(Pixel == Scroll[i].Pixel, "The Earzu scrollbar %ls is 0x%08lx instead of 0x%08lx\n", Scroll[i].What,
               Pixel, Scroll[i].Pixel);
        }
        if (Widgets)
            pCloseW(Widgets);
    }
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
TestGlobalThemeLauncher(VOID)
{
    static const struct
    {
        PCWSTR Id;
        const char *Layout;
        LNT_LAUNCHER Expected;
    } Cases[] = {
        { L"org.lnttest.kickoff", "loadTemplate(\"org.kde.plasma.desktop.defaultPanel\")\n", LntLauncherKickoff },
        { L"org.lnttest.kicker",
          "var panel = new Panel\npanel.location = \"bottom\"\npanel.addWidget(\"org.kde.plasma.kicker\")\n"
          "panel.addWidget(\"org.kde.plasma.icontasks\")\n",
          LntLauncherKicker },
        { L"org.lnttest.dashboard", "var panel = new Panel\npanel.addWidget('org.kde.plasma.kickerdash')\n",
          LntLauncherDashboard },
        { L"org.lnttest.aero", "var panel = new Panel\npanel.addWidget(\"org.libernt.aero.start\")\n", LntLauncherAero },
        { L"org.lnttest.plain", NULL, LntLauncherDefault },
    };
    typedef HRESULT(WINAPI *PFN_APPLY)(PCWSTR);
    typedef HRESULT(WINAPI *PFN_CLEAR)(VOID);
    typedef HRESULT(WINAPI *PFN_LAUNCHER)(LNT_LAUNCHER *);
    HMODULE Engine = GetModuleHandleW(L"lnttheme.dll");
    PFN_APPLY pApply = (PFN_APPLY)GetProcAddress(Engine, "LntThemeApplyGlobalTheme");
    PFN_CLEAR pClear = (PFN_CLEAR)GetProcAddress(Engine, "LntThemeClearSelection");
    PFN_LAUNCHER pLauncher = (PFN_LAUNCHER)GetProcAddress(Engine, "LntThemeGetActiveLauncher");
    WCHAR Root[MAX_PATH], Path[MAX_PATH], Saved[MAX_PATH];
    LNT_LAUNCHER Launcher;
    BOOL Had;

    ok(pApply && pClear && pLauncher, "lnttheme.dll misses the launcher export\n");
    if (!pApply || !pClear || !pLauncher)
        return;
    Had = ReadSelectionValue(LNT_THEME_VALUE_GLOBAL, Saved, sizeof(Saved));
    ExpandEnvironmentStringsW(L"%LOCALAPPDATA%\\KDE", Root, _countof(Root));
    CreateDirectoryW(Root, NULL);
    wsprintfW(Path, L"%s\\plasma", Root);
    CreateDirectoryW(Path, NULL);
    wsprintfW(Path, L"%s\\plasma\\look-and-feel", Root);
    CreateDirectoryW(Path, NULL);
    for (UINT i = 0; i < _countof(Cases); i++)
    {
        WriteLayoutTheme(Root, Cases[i].Id, Cases[i].Layout);
        ok(pApply(Cases[i].Id) == S_OK, "Applying %ls failed\n", Cases[i].Id);
        Launcher = (LNT_LAUNCHER)-1;
        ok(pLauncher(&Launcher) == S_OK, "Reading the launcher of %ls failed\n", Cases[i].Id);
        ok(Launcher == Cases[i].Expected, "%ls: the launcher is %d instead of %d\n", Cases[i].Id, Launcher,
           Cases[i].Expected);
    }
    ok(pClear() == S_OK, "Clearing the selection failed\n");
    Launcher = (LNT_LAUNCHER)-1;
    ok(pLauncher(&Launcher) == S_OK && Launcher == LntLauncherDefault,
       "Without a global theme the launcher is %d instead of the default start menu\n", Launcher);
    ok(pLauncher(NULL) == E_INVALIDARG, "A missing output was accepted\n");
    if (Had)
        pApply(Saved);
}

static const char AuroraeDecoration[] =
    "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"60\" height=\"10\">\n"
    "<rect id=\"decoration-center\" x=\"0\" y=\"0\" width=\"10\" height=\"10\" fill=\"#3060c0\"/>\n"
    "<rect id=\"decoration-inactive-center\" x=\"20\" y=\"0\" width=\"10\" height=\"10\" fill=\"#808080\"/>\n"
    "<rect id=\"decoration-maximized-center\" x=\"40\" y=\"0\" width=\"10\" height=\"10\" fill=\"#20a040\"/>\n"
    "</svg>\n";
static const char AuroraeClose[] =
    "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"40\" height=\"10\">\n"
    "<rect id=\"active-center\" x=\"0\" y=\"0\" width=\"10\" height=\"10\" fill=\"#c02020\"/>\n"
    "<rect id=\"hover-center\" x=\"20\" y=\"0\" width=\"10\" height=\"10\" fill=\"#20c0c0\"/>\n"
    "</svg>\n";
static const char AuroraeMinimize[] =
    "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"20\" height=\"10\">\n"
    "<rect id=\"active-center\" x=\"0\" y=\"0\" width=\"10\" height=\"10\" fill=\"#a0a000\"/>\n"
    "</svg>\n";
static const char AuroraeConfig[] =
    "[General]\nActiveTextColor=10,20,30\nInactiveTextColor=200,100,50\nTitleAlignment=Right\n\n"
    "[Layout]\nBorderLeft=0\nBorderRight=0\nBorderBottom=0\nTitleEdgeTop=6\nTitleEdgeBottom=6\nTitleEdgeLeft=6\n"
    "TitleEdgeRight=6\nTitleBorderLeft=12\nTitleBorderRight=12\nTitleHeight=28\nButtonWidth=40\nButtonHeight=28\n"
    "ButtonSpacing=0\nButtonMarginTop=0\n";

static ULONG
DrawDecorationPart(HLNTWIDGETSTYLE Style, INT PartId, INT StateId, INT Width, INT Height, HRESULT *Result)
{
    typedef HRESULT(WINAPI * PFN_DRAW)(HLNTWIDGETSTYLE, HDC, const LNT_MSSTYLES_PART *, const RECT *, const RECT *);
    PFN_DRAW pDraw = (PFN_DRAW)GetProcAddress(GetModuleHandleW(L"lnttheme.dll"), "LntThemeDrawWidgetPart");
    LNT_MSSTYLES_PART Part = { NULL, L"WINDOW", NULL, NULL, PartId, StateId, 96 };
    BITMAPINFO Info = { { sizeof(BITMAPINFOHEADER), Width, -Height, 1, 32, BI_RGB } };
    RECT Rect = { 0, 0, Width, Height };
    HDC Memory = CreateCompatibleDC(NULL);
    ULONG *Bits = NULL, Pixel = MAXDWORD;
    HBITMAP Bitmap = CreateDIBSection(Memory, &Info, DIB_RGB_COLORS, (PVOID *)&Bits, NULL, 0);
    HGDIOBJ Old;

    *Result = E_FAIL;
    if (pDraw && Bits)
    {
        for (INT i = 0; i < Width * Height; i++)
            Bits[i] = 0x00F0F0F0;
        Old = SelectObject(Memory, Bitmap);
        *Result = pDraw(Style, Memory, &Part, &Rect, NULL);
        GdiFlush();
        Pixel = Bits[(Height / 2) * Width + Width / 2] & 0x00FFFFFF;
        SelectObject(Memory, Old);
    }
    if (Bitmap)
        DeleteObject(Bitmap);
    DeleteDC(Memory);
    return Pixel;
}

static ULONG
DrawDecorationOver(HLNTWIDGETSTYLE Style, INT PartId, INT StateId, INT Width, INT Height, ULONG Backdrop)
{
    typedef HRESULT(WINAPI * PFN_DRAW)(HLNTWIDGETSTYLE, HDC, const LNT_MSSTYLES_PART *, const RECT *, const RECT *);
    PFN_DRAW pDraw = (PFN_DRAW)GetProcAddress(GetModuleHandleW(L"lnttheme.dll"), "LntThemeDrawWidgetPart");
    LNT_MSSTYLES_PART Part = { NULL, L"WINDOW", NULL, NULL, PartId, StateId, 96 };
    BITMAPINFO Info = { { sizeof(BITMAPINFOHEADER), Width, -Height, 1, 32, BI_RGB } };
    RECT Rect = { 0, 0, Width, Height };
    HDC Memory = CreateCompatibleDC(NULL);
    ULONG *Bits = NULL, Pixel = 0;
    HBITMAP Bitmap = CreateDIBSection(Memory, &Info, DIB_RGB_COLORS, (PVOID *)&Bits, NULL, 0);
    HGDIOBJ Old;

    if (pDraw && Bits)
    {
        for (INT i = 0; i < Width * Height; i++)
            Bits[i] = Backdrop;
        Old = SelectObject(Memory, Bitmap);
        if (pDraw(Style, Memory, &Part, &Rect, NULL) == S_OK)
        {
            GdiFlush();
            Pixel = Bits[(Height / 2) * Width + Width / 2];
        }
        SelectObject(Memory, Old);
    }
    if (Bitmap)
        DeleteObject(Bitmap);
    DeleteDC(Memory);
    return Pixel;
}

static const char AuroraeGlyphClose[] =
    "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"124\" height=\"30\">\n"
    "<rect id=\"active-center\" x=\"0\" y=\"0\" width=\"10\" height=\"10\" fill=\"#203040\"/>\n"
    "<rect id=\"12-12-active-glyph\" x=\"12\" y=\"0\" width=\"12\" height=\"12\" fill=\"#ff00ff\"/>\n"
    "<rect id=\"16-16-active-glyph\" x=\"26\" y=\"0\" width=\"16\" height=\"16\" fill=\"#ff0000\"/>\n"
    "<rect id=\"20-20-active-glyph\" x=\"44\" y=\"0\" width=\"20\" height=\"20\" fill=\"#00ff00\"/>\n"
    "<rect id=\"24-24-active-glyph\" x=\"66\" y=\"0\" width=\"24\" height=\"24\" fill=\"#0000ff\"/>\n"
    "<rect id=\"28-28-active-glyph\" x=\"92\" y=\"0\" width=\"28\" height=\"28\" fill=\"#ffff00\"/>\n"
    "</svg>\n";

static BOOL
DecorationGlyphBox(HLNTWIDGETSTYLE Style, UINT Dpi, INT Width, INT Height, RECT *Box, ULONG *Ink)
{
    typedef HRESULT(WINAPI * PFN_DRAW)(HLNTWIDGETSTYLE, HDC, const LNT_MSSTYLES_PART *, const RECT *, const RECT *);
    PFN_DRAW pDraw = (PFN_DRAW)GetProcAddress(GetModuleHandleW(L"lnttheme.dll"), "LntThemeDrawWidgetPart");
    LNT_MSSTYLES_PART Part = { NULL, L"WINDOW", NULL, NULL, WP_CLOSEBUTTON, CBS_NORMAL, Dpi };
    BITMAPINFO Info = { { sizeof(BITMAPINFOHEADER), Width, -Height, 1, 32, BI_RGB } };
    RECT Rect = { 0, 0, Width, Height };
    HDC Memory = CreateCompatibleDC(NULL);
    ULONG *Bits = NULL;
    HBITMAP Bitmap = CreateDIBSection(Memory, &Info, DIB_RGB_COLORS, (PVOID *)&Bits, NULL, 0);
    HGDIOBJ Old;
    BOOL Found = FALSE;

    SetRect(Box, MAXLONG, MAXLONG, -1, -1);
    *Ink = 0;
    if (pDraw && Bits)
    {
        for (INT i = 0; i < Width * Height; i++)
            Bits[i] = 0x00F0F0F0;
        Old = SelectObject(Memory, Bitmap);
        pDraw(Style, Memory, &Part, &Rect, NULL);
        GdiFlush();
        for (INT y = 0; y < Height; y++)
        {
            for (INT x = 0; x < Width; x++)
            {
                ULONG Pixel = Bits[y * Width + x] & 0x00FFFFFF;

                if (Pixel == 0x203040 || Pixel == 0xF0F0F0)
                    continue;
                if (!Found)
                    *Ink = Pixel;
                Found = TRUE;
                Box->left = min(Box->left, x);
                Box->top = min(Box->top, y);
                Box->right = max(Box->right, x + 1);
                Box->bottom = max(Box->bottom, y + 1);
            }
        }
        SelectObject(Memory, Old);
    }
    if (Bitmap)
        DeleteObject(Bitmap);
    DeleteDC(Memory);
    return Found;
}

static VOID
TestAuroraeGlyphSizes(VOID)
{
    static const char Defaults[] = "[kdeglobals][General]\nColorScheme=LntTest\n\n[plasmarc][Theme]\nname=lnttest\n\n"
                                   "[kwinrc][org.kde.kdecoration2]\nlibrary=org.kde.kwin.aurorae\n"
                                   "theme=__aurorae__svg__lntglyph\n";
    static const PCWSTR Names[] = { LNT_THEME_VALUE_COLORS, LNT_THEME_VALUE_STYLE, LNT_THEME_VALUE_WIDGETS,
                                    LNT_THEME_VALUE_WIDGETSTYLE, LNT_THEME_VALUE_GLOBAL, LNT_THEME_VALUE_FONT,
                                    LNT_THEME_VALUE_DECORATION };
    static const struct
    {
        UINT Dpi;
        INT Width, Height, Size, Left, Top;
        ULONG Ink;
    } Cases[] = {
        { 96, 40, 28, 16, 12, 6, 0xFF0000 },  { 120, 50, 35, 20, 15, 7, 0x00FF00 },
        { 144, 60, 42, 24, 18, 9, 0x0000FF }, { 168, 70, 49, 28, 21, 10, 0xFFFF00 },
        { 192, 80, 56, 28, 26, 14, 0xFFFF00 }, { 96, 40, 14, 12, 14, 1, 0xFF00FF },
    };
    typedef HRESULT(WINAPI * PFN_APPLY)(PCWSTR);
    typedef HRESULT(WINAPI * PFN_OPEN)(HLNTWIDGETSTYLE *);
    typedef VOID(WINAPI * PFN_CLOSE)(HLNTWIDGETSTYLE);
    HMODULE Engine = GetModuleHandleW(L"lnttheme.dll");
    PFN_APPLY pApply = (PFN_APPLY)GetProcAddress(Engine, "LntThemeApplyGlobalTheme");
    PFN_OPEN pOpen = (PFN_OPEN)GetProcAddress(Engine, "LntThemeOpenActiveWidgetStyle");
    PFN_CLOSE pClose = (PFN_CLOSE)GetProcAddress(Engine, "LntThemeCloseWidgetStyle");
    WCHAR Root[MAX_PATH], Path[MAX_PATH], Saved[_countof(Names)][MAX_PATH];
    HLNTWIDGETSTYLE Style = NULL;
    BOOL Had[_countof(Names)];
    HKEY Key;

    ok(pApply && pOpen && pClose, "lnttheme.dll misses the widget style exports\n");
    if (!pApply || !pOpen || !pClose)
        return;
    for (UINT i = 0; i < _countof(Names); i++)
        Had[i] = ReadSelectionValue(Names[i], Saved[i], sizeof(Saved[i]));
    ExpandEnvironmentStringsW(L"%LOCALAPPDATA%\\KDE", Root, _countof(Root));
    CreateDirectoryW(Root, NULL);
    wsprintfW(Path, L"%s\\aurorae", Root);
    CreateDirectoryW(Path, NULL);
    wsprintfW(Path, L"%s\\aurorae\\themes", Root);
    CreateDirectoryW(Path, NULL);
    wsprintfW(Path, L"%s\\aurorae\\themes\\lntglyph", Root);
    CreateDirectoryW(Path, NULL);
    wsprintfW(Path, L"%s\\aurorae\\themes\\lntglyph\\decoration.svg", Root);
    WriteFile2(Path, AuroraeDecoration, sizeof(AuroraeDecoration) - 1);
    wsprintfW(Path, L"%s\\aurorae\\themes\\lntglyph\\close.svg", Root);
    WriteFile2(Path, AuroraeGlyphClose, sizeof(AuroraeGlyphClose) - 1);
    wsprintfW(Path, L"%s\\aurorae\\themes\\lntglyph\\lntglyphrc", Root);
    WriteFile2(Path, AuroraeConfig, sizeof(AuroraeConfig) - 1);
    wsprintfW(Path, L"%s\\plasma", Root);
    CreateDirectoryW(Path, NULL);
    wsprintfW(Path, L"%s\\plasma\\look-and-feel", Root);
    CreateDirectoryW(Path, NULL);
    wsprintfW(Path, L"%s\\plasma\\look-and-feel\\org.lnttest.glyph", Root);
    CreateDirectoryW(Path, NULL);
    wsprintfW(Path, L"%s\\plasma\\look-and-feel\\org.lnttest.glyph\\metadata.json", Root);
    WriteFile2(Path, FixtureMetadata, sizeof(FixtureMetadata) - 1);
    wsprintfW(Path, L"%s\\plasma\\look-and-feel\\org.lnttest.glyph\\contents", Root);
    CreateDirectoryW(Path, NULL);
    wsprintfW(Path, L"%s\\plasma\\look-and-feel\\org.lnttest.glyph\\contents\\defaults", Root);
    WriteFile2(Path, Defaults, sizeof(Defaults) - 1);

    ok(pApply(L"org.lnttest.glyph") == S_OK, "The glyph decoration global theme could not be applied\n");
    ok(pOpen(&Style) == S_OK && Style, "No widget style opened for the glyph decoration\n");
    if (Style)
    {
        for (UINT i = 0; i < _countof(Cases); i++)
        {
            RECT Box;
            ULONG Ink;
            BOOL Found = DecorationGlyphBox(Style, Cases[i].Dpi, Cases[i].Width, Cases[i].Height, &Box, &Ink);

            ok(Found, "No glyph was drawn on a %dx%d close button at %u DPI\n", Cases[i].Width, Cases[i].Height,
               Cases[i].Dpi);
            ok(Found && Ink == Cases[i].Ink && Box.left == Cases[i].Left && Box.top == Cases[i].Top &&
                   Box.right - Box.left == Cases[i].Size && Box.bottom - Box.top == Cases[i].Size,
               "The %dx%d close button at %u DPI drew glyph 0x%06lx at %ld,%ld %ldx%ld instead of the %d pixel "
               "variant at %d,%d\n",
               Cases[i].Width, Cases[i].Height, Cases[i].Dpi, Ink, Box.left, Box.top, Box.right - Box.left,
               Box.bottom - Box.top, Cases[i].Size, Cases[i].Left, Cases[i].Top);
        }
        pClose(Style);
    }
    if (RegCreateKeyExW(HKEY_CURRENT_USER, LNT_THEME_KEY, 0, NULL, 0, KEY_SET_VALUE, NULL, &Key, NULL) == ERROR_SUCCESS)
    {
        for (UINT i = 0; i < _countof(Names); i++)
        {
            if (Had[i])
                RegSetValueExW(Key, Names[i], 0, REG_SZ, (const BYTE *)Saved[i], (lstrlenW(Saved[i]) + 1) * sizeof(WCHAR));
            else
                RegDeleteValueW(Key, Names[i]);
        }
        RegCloseKey(Key);
    }
}

static VOID
TestAuroraeDecoration(VOID)
{
    static const char Defaults[] = "[kdeglobals][General]\nColorScheme=LntTest\n\n[plasmarc][Theme]\nname=lnttest\n\n"
                                   "[kwinrc][org.kde.kdecoration2]\nlibrary=org.kde.kwin.aurorae\n"
                                   "theme=__aurorae__svg__lnttest\n";
    static const PCWSTR Names[] = { LNT_THEME_VALUE_COLORS, LNT_THEME_VALUE_STYLE, LNT_THEME_VALUE_WIDGETS,
                                    LNT_THEME_VALUE_WIDGETSTYLE, LNT_THEME_VALUE_GLOBAL, LNT_THEME_VALUE_FONT,
                                    LNT_THEME_VALUE_DECORATION };
    typedef HRESULT(WINAPI * PFN_APPLY)(PCWSTR);
    typedef HRESULT(WINAPI * PFN_OPEN)(HLNTWIDGETSTYLE *);
    typedef VOID(WINAPI * PFN_CLOSE)(HLNTWIDGETSTYLE);
    typedef HRESULT(WINAPI * PFN_METRICS)(HLNTWIDGETSTYLE, const LOGFONTW *, UINT, PLNT_CAPTION_METRICS);
    typedef HRESULT(WINAPI * PFN_COLOR)(HLNTWIDGETSTYLE, const LNT_MSSTYLES_PART *, INT, COLORREF *);
    HMODULE Engine = GetModuleHandleW(L"lnttheme.dll");
    PFN_APPLY pApply = (PFN_APPLY)GetProcAddress(Engine, "LntThemeApplyGlobalTheme");
    PFN_OPEN pOpen = (PFN_OPEN)GetProcAddress(Engine, "LntThemeOpenActiveWidgetStyle");
    PFN_CLOSE pClose = (PFN_CLOSE)GetProcAddress(Engine, "LntThemeCloseWidgetStyle");
    PFN_METRICS pMetrics = (PFN_METRICS)GetProcAddress(Engine, "LntThemeGetWidgetCaptionMetrics");
    PFN_COLOR pColor = (PFN_COLOR)GetProcAddress(Engine, "LntThemeGetWidgetPartColor");
    WCHAR Root[MAX_PATH], Path[MAX_PATH], Saved[_countof(Names)][MAX_PATH], Value[MAX_PATH];
    LNT_MSSTYLES_PART Caption = { NULL, L"WINDOW", NULL, NULL, WP_CAPTION, CS_ACTIVE, 96 };
    LNT_CAPTION_METRICS Metrics;
    LOGFONTW Font = { -12 };
    HLNTWIDGETSTYLE Style = NULL;
    BOOL Had[_countof(Names)];
    COLORREF Color;
    HRESULT Result;
    ULONG Pixel;
    HKEY Key;

    ok(pApply && pOpen && pClose && pMetrics && pColor, "lnttheme.dll misses the widget style exports\n");
    if (!pApply || !pOpen || !pClose || !pMetrics || !pColor)
        return;
    for (UINT i = 0; i < _countof(Names); i++)
        Had[i] = ReadSelectionValue(Names[i], Saved[i], sizeof(Saved[i]));
    ExpandEnvironmentStringsW(L"%LOCALAPPDATA%\\KDE", Root, _countof(Root));
    CreateDirectoryW(Root, NULL);
    wsprintfW(Path, L"%s\\aurorae", Root);
    CreateDirectoryW(Path, NULL);
    wsprintfW(Path, L"%s\\aurorae\\themes", Root);
    CreateDirectoryW(Path, NULL);
    wsprintfW(Path, L"%s\\aurorae\\themes\\lnttest", Root);
    CreateDirectoryW(Path, NULL);
    wsprintfW(Path, L"%s\\aurorae\\themes\\lnttest\\decoration.svg", Root);
    WriteFile2(Path, AuroraeDecoration, sizeof(AuroraeDecoration) - 1);
    wsprintfW(Path, L"%s\\aurorae\\themes\\lnttest\\close.svg", Root);
    WriteFile2(Path, AuroraeClose, sizeof(AuroraeClose) - 1);
    wsprintfW(Path, L"%s\\aurorae\\themes\\lnttest\\minimize.svg", Root);
    WriteFile2(Path, AuroraeMinimize, sizeof(AuroraeMinimize) - 1);
    wsprintfW(Path, L"%s\\aurorae\\themes\\lnttest\\lnttestrc", Root);
    WriteFile2(Path, AuroraeConfig, sizeof(AuroraeConfig) - 1);
    wsprintfW(Path, L"%s\\plasma", Root);
    CreateDirectoryW(Path, NULL);
    wsprintfW(Path, L"%s\\plasma\\look-and-feel", Root);
    CreateDirectoryW(Path, NULL);
    wsprintfW(Path, L"%s\\plasma\\look-and-feel\\org.lnttest.aurorae", Root);
    CreateDirectoryW(Path, NULL);
    wsprintfW(Path, L"%s\\plasma\\look-and-feel\\org.lnttest.aurorae\\metadata.json", Root);
    WriteFile2(Path, FixtureMetadata, sizeof(FixtureMetadata) - 1);
    wsprintfW(Path, L"%s\\plasma\\look-and-feel\\org.lnttest.aurorae\\contents", Root);
    CreateDirectoryW(Path, NULL);
    wsprintfW(Path, L"%s\\plasma\\look-and-feel\\org.lnttest.aurorae\\contents\\defaults", Root);
    WriteFile2(Path, Defaults, sizeof(Defaults) - 1);

    ok(pApply(L"org.lnttest.aurorae") == S_OK, "The Aurorae global theme could not be applied\n");
    ok(ReadSelectionValue(LNT_THEME_VALUE_DECORATION, Value, sizeof(Value)) && !lstrcmpW(Value, L"lnttest"),
       "The global theme selected the decoration '%ls' instead of the Aurorae theme lnttest\n", Value);
    ok(pOpen(&Style) == S_OK && Style, "No widget style opened for an Aurorae decoration\n");
    if (Style)
    {
        ZeroMemory(&Metrics, sizeof(Metrics));
        Result = pMetrics(Style, &Font, 96, &Metrics);
        ok(Result == S_OK, "The Aurorae caption metrics returned 0x%lx\n", Result);
        ok(Metrics.ButtonSize == 28 && Metrics.ButtonWidth == 40 && Metrics.ButtonSpacing == 0 &&
               Metrics.SideMargin == 6 && Metrics.TopMargin == 6 && Metrics.BottomMargin == 6 && Metrics.Border == 0 &&
               Metrics.TitleMargin == 18,
           "The caption metrics are button %dx%d spacing %d side %d top %d bottom %d border %d title %d\n",
           Metrics.ButtonWidth, Metrics.ButtonSize, Metrics.ButtonSpacing, Metrics.SideMargin, Metrics.TopMargin,
           Metrics.BottomMargin, Metrics.Border, Metrics.TitleMargin);
        ok(Metrics.TitleAlignment == CA_RIGHT, "The caption title alignment is %d instead of right\n",
           Metrics.TitleAlignment);
        ok(Metrics.IconLeft == 6 && Metrics.IconWidth == 40 && Metrics.IconGap == 12,
           "The window icon is at %d, %d wide, %d before the title instead of TitleEdgeLeft 6, ButtonWidth 40 and "
           "TitleBorderLeft 12\n",
           Metrics.IconLeft, Metrics.IconWidth, Metrics.IconGap);
        Pixel = DrawDecorationPart(Style, WP_CAPTION, CS_ACTIVE, 200, 40, &Result);
        ok(Result == S_OK && Pixel == 0x3060c0, "The active caption drew 0x%06lx (0x%lx)\n", Pixel, Result);
        Pixel = DrawDecorationPart(Style, WP_CAPTION, CS_INACTIVE, 200, 40, &Result);
        ok(Result == S_OK && Pixel == 0x808080, "The inactive caption drew 0x%06lx (0x%lx)\n", Pixel, Result);
        Pixel = DrawDecorationPart(Style, WP_MAXCAPTION, MXCS_ACTIVE, 200, 40, &Result);
        ok(Result == S_OK && Pixel == 0x20a040, "The maximized caption drew 0x%06lx (0x%lx)\n", Pixel, Result);
        Pixel = DrawDecorationPart(Style, WP_CLOSEBUTTON, CBS_NORMAL, 40, 28, &Result);
        ok(Result == S_OK && Pixel == 0xc02020, "The close button drew 0x%06lx (0x%lx)\n", Pixel, Result);
        Pixel = DrawDecorationPart(Style, WP_CLOSEBUTTON, CBS_HOT, 40, 28, &Result);
        ok(Result == S_OK && Pixel == 0x20c0c0, "The hot close button drew 0x%06lx (0x%lx)\n", Pixel, Result);
        Pixel = DrawDecorationPart(Style, WP_MINBUTTON, MINBS_NORMAL, 40, 28, &Result);
        ok(Result == S_OK && Pixel == 0xa0a000, "The minimize button drew 0x%06lx (0x%lx)\n", Pixel, Result);
        DrawDecorationPart(Style, WP_MAXBUTTON, MAXBS_NORMAL, 40, 28, &Result);
        ok(Result == S_FALSE, "A maximize button the theme lacks returned 0x%lx\n", Result);
        Color = 0;
        ok(pColor(Style, &Caption, TMT_TEXTCOLOR, &Color) == S_OK && Color == RGB(10, 20, 30),
           "The active title colour is 0x%06lx\n", Color);
        Caption.StateId = CS_INACTIVE;
        Color = 0;
        ok(pColor(Style, &Caption, TMT_TEXTCOLOR, &Color) == S_OK && Color == RGB(200, 100, 50),
           "The inactive title colour is 0x%06lx\n", Color);
        {
            typedef HRESULT(WINAPI * PFN_GLASS)(HLNTWIDGETSTYLE, BOOL, PLNT_FRAME_GLASS);
            PFN_GLASS pGlass = (PFN_GLASS)GetProcAddress(Engine, "LntThemeGetWidgetFrameGlass");
            LNT_FRAME_GLASS Glass;

            ok(pGlass != NULL, "lnttheme.dll misses LntThemeGetWidgetFrameGlass\n");
            if (pGlass)
                ok(pGlass(Style, TRUE, &Glass) == S_FALSE, "An opaque decoration without glass reports a frame glass\n");
        }
        pClose(Style);
    }
    {
        typedef HRESULT(WINAPI * PFN_GLASS)(HLNTWIDGETSTYLE, BOOL, PLNT_FRAME_GLASS);
        PFN_GLASS pGlass = (PFN_GLASS)GetProcAddress(Engine, "LntThemeGetWidgetFrameGlass");
        static const char Mask[] = "<rect id=\"mask-center\" x=\"20\" y=\"0\" width=\"10\" height=\"10\" fill=\"#000000\"/>\n";
        static const struct
        {
            const char *Name;
            const char *Fill;
            BOOL Masked;
            BOOL Active;
            const char *Text;
            const char *InactiveText;
            HRESULT Result;
            COLORREF Tint;
            BYTE Alpha;
        } Frames[] = {
            { "half transparent", "fill=\"#3060c0\" fill-opacity=\"0.5\"", TRUE, TRUE, "10,20,30", "10,20,30", S_OK, RGB(0x30, 0x60, 0xc0), 128 },
            { "unfilled, dark title", "fill=\"#000000\" fill-opacity=\"0\"", TRUE, TRUE, "10,20,30", "10,20,30", S_OK, RGB(255, 255, 255), 0 },
            { "unfilled, light title", "fill=\"#000000\" fill-opacity=\"0\"", TRUE, TRUE, "235,235,235", "10,20,30", S_OK, RGB(1, 1, 1), 0 },
            { "unfilled, inactive, light title", "fill=\"#000000\" fill-opacity=\"0\"", TRUE, FALSE, "10,20,30", "235,235,235", S_OK, RGB(1, 1, 1), 0 },
            { "opaque", "fill=\"#3060c0\"", TRUE, TRUE, "10,20,30", "10,20,30", S_FALSE, 0, 0 },
            { "half transparent without a mask", "fill=\"#3060c0\" fill-opacity=\"0.5\"", FALSE, TRUE, "10,20,30", "10,20,30", S_FALSE, 0, 0 },
        };

        for (UINT i = 0; pGlass && i < _countof(Frames); i++)
        {
            LNT_FRAME_GLASS Glass = { 0 };
            char Text[1024];

            sprintf(Text,
                    "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"40\" height=\"10\">\n"
                    "<rect id=\"decoration-center\" x=\"0\" y=\"0\" width=\"10\" height=\"10\" %s/>\n%s</svg>\n",
                    Frames[i].Fill, Frames[i].Masked ? Mask : "");
            wsprintfW(Path, L"%s\\aurorae\\themes\\lnttest\\decoration.svg", Root);
            WriteFile2(Path, Text, strlen(Text));
            sprintf(Text, "[General]\nActiveTextColor=%s\nInactiveTextColor=%s\n\n[Layout]\nTitleHeight=28\n",
                    Frames[i].Text, Frames[i].InactiveText);
            wsprintfW(Path, L"%s\\aurorae\\themes\\lnttest\\lnttestrc", Root);
            WriteFile2(Path, Text, strlen(Text));
            ok(pApply(L"org.lnttest.aurorae") == S_OK, "The %s frame could not be applied\n", Frames[i].Name);
            Style = NULL;
            ok(pOpen(&Style) == S_OK && Style, "No widget style opened for the %s frame\n", Frames[i].Name);
            if (!Style)
                continue;
            Result = pGlass(Style, Frames[i].Active, &Glass);
            ok(Result == Frames[i].Result, "The glass of the %s frame returned 0x%lx instead of 0x%lx\n", Frames[i].Name,
               Result, Frames[i].Result);
            if (Result == S_OK && Frames[i].Result == S_OK)
            {
                ok(Glass.Blur96 == 20 && Glass.Saturation == 100, "The %s frame has blur %lu and saturation %lu\n",
                   Frames[i].Name, Glass.Blur96, Glass.Saturation);
                ok(abs((INT)Glass.Alpha - Frames[i].Alpha) <= 1 &&
                       abs(GetRValue(Glass.Tint) - GetRValue(Frames[i].Tint)) <= 1 &&
                       abs(GetGValue(Glass.Tint) - GetGValue(Frames[i].Tint)) <= 1 &&
                       abs(GetBValue(Glass.Tint) - GetBValue(Frames[i].Tint)) <= 1,
                   "The %s frame has the tint 0x%06lx at %u instead of 0x%06lx at %u\n", Frames[i].Name, Glass.Tint,
                   Glass.Alpha, Frames[i].Tint, Frames[i].Alpha);
            }
            pClose(Style);
        }
        wsprintfW(Path, L"%s\\aurorae\\themes\\lnttest\\decoration.svg", Root);
        WriteFile2(Path, AuroraeDecoration, sizeof(AuroraeDecoration) - 1);
        wsprintfW(Path, L"%s\\aurorae\\themes\\lnttest\\lnttestrc", Root);
        WriteFile2(Path, AuroraeConfig, sizeof(AuroraeConfig) - 1);
        ok(pApply(L"org.lnttest.aurorae") == S_OK, "The Aurorae global theme could not be restored\n");
    }
    if (RegCreateKeyExW(HKEY_CURRENT_USER, LNT_THEME_KEY, 0, NULL, 0, KEY_SET_VALUE, NULL, &Key, NULL) == ERROR_SUCCESS)
    {
        typedef HRESULT(WINAPI * PFN_GLASS)(HLNTWIDGETSTYLE, BOOL, PLNT_FRAME_GLASS);
        PFN_GLASS pGlass = (PFN_GLASS)GetProcAddress(Engine, "LntThemeGetWidgetFrameGlass");
        LNT_FRAME_GLASS Glass = { 0 };
        BOOL Composited = FALSE;

        RegSetValueExW(Key, LNT_THEME_VALUE_DECORATION, 0, REG_SZ, (const BYTE *)L"earzu", sizeof(L"earzu"));
        Style = NULL;
        if (pGlass && pOpen(&Style) == S_OK && Style)
        {
            Result = pGlass(Style, TRUE, &Glass);
            ok(Result == S_OK && Glass.Blur96 == 90 && Glass.Saturation == 170 && Glass.Tint == RGB(0xee, 0xf5, 0xfe) &&
                   abs((INT)Glass.Alpha - 209) <= 1,
               "The Earzu frame glass is 0x%lx: blur %lu, saturation %lu, tint 0x%06lx at %u\n", Result, Glass.Blur96,
               Glass.Saturation, Glass.Tint, Glass.Alpha);
            pClose(Style);
        }
        else
            ok(FALSE, "The Earzu decoration did not open\n");
        {
            static const struct
            {
                PCWSTR Decoration;
                BYTE Red, Green, Blue, Slack;
            } Strips[] = { { L"earzu", 244, 248, 254, 0 }, { L"earzu-dark", 19, 23, 31, 1 } };

            for (UINT i = 0; i < _countof(Strips); i++)
            {
                ULONG OverBlack = 0, OverWhite = 0;

                RegSetValueExW(Key, LNT_THEME_VALUE_DECORATION, 0, REG_SZ, (const BYTE *)Strips[i].Decoration,
                               (lstrlenW(Strips[i].Decoration) + 1) * sizeof(WCHAR));
                ThemeSelectionChanged();
                Style = NULL;
                if (pOpen(&Style) == S_OK && Style)
                {
                    OverBlack = DrawDecorationOver(Style, WP_CAPTION, CS_ACTIVE, 200, 28, 0xFF000000);
                    OverWhite = DrawDecorationOver(Style, WP_CAPTION, CS_ACTIVE, 200, 28, 0xFFFFFFFF);
                    pClose(Style);
                }
                ok(OverBlack == OverWhite && (OverBlack >> 24) == 0xFF &&
                       abs((INT)((OverBlack >> 16) & 0xFF) - Strips[i].Red) <= Strips[i].Slack &&
                       abs((INT)((OverBlack >> 8) & 0xFF) - Strips[i].Green) <= Strips[i].Slack &&
                       abs((INT)(OverBlack & 0xFF) - Strips[i].Blue) <= Strips[i].Slack,
                   "The %ls title strip is 0x%08lx over black and 0x%08lx over white instead of the spec's opaque "
                   "%u,%u,%u\n",
                   Strips[i].Decoration, OverBlack, OverWhite, Strips[i].Red, Strips[i].Green, Strips[i].Blue);
            }
            RegSetValueExW(Key, LNT_THEME_VALUE_DECORATION, 0, REG_SZ, (const BYTE *)L"earzu", sizeof(L"earzu"));
            ThemeSelectionChanged();
        }
        if (SUCCEEDED(DwmIsCompositionEnabled(&Composited)) && Composited)
        {
            HWND Window = CreateWindowExW(0, L"STATIC", L"Mica", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 0, 0, 300, 200, NULL,
                                          NULL, NULL, NULL);
            MARGINS Margins = { 0, 0, 40, 0 };

            ok(!GetPropW(Window, DWM_PROP_BACKDROP_REGION) && !GetPropW(Window, DWM_PROP_BACKDROP_COLOR) &&
                   !GetPropW(Window, DWM_PROP_BACKDROP_GLASS),
               "A window that keeps its frame has backdrop %Iu over %Iu, glass 0x%Ix, key 0x%Ix instead of the opaque "
               "title strip of the spec's .app-solid windows\n",
               (size_t)GetPropW(Window, DWM_PROP_SYSTEM_BACKDROP_TYPE),
               (size_t)GetPropW(Window, DWM_PROP_BACKDROP_REGION), (size_t)GetPropW(Window, DWM_PROP_BACKDROP_GLASS),
               (size_t)GetPropW(Window, DWM_PROP_BACKDROP_COLOR));
            ok(DwmExtendFrameIntoClientArea(Window, &Margins) == S_OK, "The frame could not be extended\n");
            ok((ULONG_PTR)GetPropW(Window, DWM_PROP_SYSTEM_BACKDROP_TYPE) == DWM_BACKDROP_TRANSIENT &&
                   (ULONG_PTR)GetPropW(Window, DWM_PROP_BACKDROP_REGION) == DWM_BACKDROP_REGION_NONCLIENT &&
                   (ULONG_PTR)GetPropW(Window, DWM_PROP_BACKDROP_GLASS) == DWM_BACKDROP_GLASS(90, 170) &&
                   (ULONG_PTR)GetPropW(Window, DWM_PROP_BACKDROP_COLOR) == (ULONG_PTR)RGB(0xee, 0xf5, 0xfe) + 1,
               "A window that extends its frame has backdrop %Iu over %Iu, glass 0x%Ix, key 0x%Ix instead of the mica\n",
               (size_t)GetPropW(Window, DWM_PROP_SYSTEM_BACKDROP_TYPE),
               (size_t)GetPropW(Window, DWM_PROP_BACKDROP_REGION), (size_t)GetPropW(Window, DWM_PROP_BACKDROP_GLASS),
               (size_t)GetPropW(Window, DWM_PROP_BACKDROP_COLOR));
            {
                TITLEBARINFOEX Bar = { sizeof(Bar) };
                WINDOWINFO Info = { sizeof(Info) };
                COLORREF Key = (COLORREF)((ULONG_PTR)GetPropW(Window, DWM_PROP_BACKDROP_COLOR) - 1), Left, Corner;
                LONG Middle;
                HDC Dc;

                RedrawWindow(Window, NULL, NULL, RDW_FRAME | RDW_INVALIDATE | RDW_UPDATENOW);
                GetWindowInfo(Window, &Info);
                SendMessageW(Window, WM_GETTITLEBARINFOEX, 0, (LPARAM)&Bar);
                Middle = (LONG)Info.cyWindowBorders + (Info.rcClient.top - Info.rcWindow.top - (LONG)Info.cyWindowBorders) / 2;
                Dc = GetWindowDC(Window);
                Left = GetPixel(Dc, (INT)Info.cxWindowBorders + 2, Middle);
                Corner = GetPixel(Dc, Bar.rgrect[5].left - Info.rcWindow.left + 2, Bar.rgrect[5].top - Info.rcWindow.top + 2);
                ReleaseDC(Window, Dc);
                ok(Left == Key && Corner == Key,
                   "The title bar of a window that extends its frame is %06lx before the icon and %06lx behind the close "
                   "button instead of the glass key %06lx\n",
                   Left, Corner, Key);
            }
            {
                static const PCWSTR Props[] = { DWM_PROP_SYSTEM_BACKDROP_TYPE, DWM_PROP_BACKDROP_REGION,
                                                DWM_PROP_BACKDROP_GLASS, DWM_PROP_BACKDROP_COLOR,
                                                DWM_PROP_BACKDROP_OPACITY };
                HKEY Restore;
                HWND Fresh;

                if (RegCreateKeyExW(HKEY_CURRENT_USER, LNT_THEME_KEY, 0, NULL, 0, KEY_SET_VALUE, NULL, &Restore, NULL) ==
                    ERROR_SUCCESS)
                {
                    for (UINT i = 0; i < _countof(Names); i++)
                    {
                        if (Had[i])
                            RegSetValueExW(Restore, Names[i], 0, REG_SZ, (const BYTE *)Saved[i],
                                           (lstrlenW(Saved[i]) + 1) * sizeof(WCHAR));
                        else
                            RegDeleteValueW(Restore, Names[i]);
                    }
                    RegCloseKey(Restore);
                }
                ThemeSelectionChanged();
                SendMessageW(Window, WM_THEMECHANGED, 0, 0);
                Fresh = CreateWindowExW(0, L"STATIC", L"Mica", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 0, 0, 300, 200, NULL,
                                        NULL, NULL, NULL);
                ok(Fresh != NULL && DwmExtendFrameIntoClientArea(Fresh, &Margins) == S_OK,
                   "The window after the switch could not extend its frame\n");
                for (UINT i = 0; Fresh && i < _countof(Props); i++)
                    ok(GetPropW(Window, Props[i]) == GetPropW(Fresh, Props[i]),
                       "After switching back from Earzu, %ls of a window open across the switch is 0x%Ix instead of the "
                       "0x%Ix of a window opened after it\n",
                       Props[i], (size_t)GetPropW(Window, Props[i]), (size_t)GetPropW(Fresh, Props[i]));
                if (Fresh)
                    DestroyWindow(Fresh);
            }
            DestroyWindow(Window);
        }
        RegCloseKey(Key);
    }
    if (RegCreateKeyExW(HKEY_CURRENT_USER, LNT_THEME_KEY, 0, NULL, 0, KEY_SET_VALUE, NULL, &Key, NULL) == ERROR_SUCCESS)
    {
        for (UINT i = 0; i < _countof(Names); i++)
        {
            if (Had[i])
                RegSetValueExW(Key, Names[i], 0, REG_SZ, (const BYTE *)Saved[i], (lstrlenW(Saved[i]) + 1) * sizeof(WCHAR));
            else
                RegDeleteValueW(Key, Names[i]);
        }
        RegCloseKey(Key);
    }
}


static const char ShellScheme[] =
    "[Colors:Window]\nBackgroundNormal=240,241,242\nBackgroundAlternate=230,231,232\nForegroundNormal=20,21,22\n"
    "ForegroundInactive=100,101,102\n\n[Colors:View]\nBackgroundNormal=250,251,252\nBackgroundAlternate=245,246,247\n"
    "ForegroundNormal=20,21,22\nForegroundLink=0,90,200\n\n[Colors:Button]\nBackgroundNormal=235,236,237\nForegroundNormal=20,21,22\n\n"
    "[Colors:Selection]\nBackgroundNormal=0,110,220\nForegroundNormal=255,255,255\n\n"
    "[General]\nColorScheme=LntShell\nName=Shell Test\n\n[LiberNT:Shell]\nSubtleHover=1,2,3\nCloseHover=200,30,40\n";

static VOID
TestShellColors(VOID)
{
    typedef HRESULT(WINAPI * PFN_SHELL)(PLNT_SHELL_COLORS);
    PFN_SHELL pShell = (PFN_SHELL)GetProcAddress(GetModuleHandleW(L"lnttheme.dll"), "LntThemeGetShellColors");
    WCHAR Root[MAX_PATH], Path[MAX_PATH], Saved[MAX_PATH];
    LNT_SHELL_COLORS Colors;
    BOOL Had;
    HKEY Key;

    ok(pShell != NULL, "lnttheme.dll misses LntThemeGetShellColors\n");
    if (!pShell)
        return;
    Had = ReadSelectionValue(LNT_THEME_VALUE_COLORS, Saved, sizeof(Saved));
    ExpandEnvironmentStringsW(L"%LOCALAPPDATA%\\KDE", Root, _countof(Root));
    CreateDirectoryW(Root, NULL);
    wsprintfW(Path, L"%s\\color-schemes", Root);
    CreateDirectoryW(Path, NULL);
    wsprintfW(Path, L"%s\\color-schemes\\LntShell.colors", Root);
    WriteFile2(Path, ShellScheme, sizeof(ShellScheme) - 1);
    if (RegCreateKeyExW(HKEY_CURRENT_USER, LNT_THEME_KEY, 0, NULL, 0, KEY_SET_VALUE, NULL, &Key, NULL) != ERROR_SUCCESS)
        return;
    RegSetValueExW(Key, LNT_THEME_VALUE_COLORS, 0, REG_SZ, (const BYTE *)L"LntShell", sizeof(L"LntShell"));
    ZeroMemory(&Colors, sizeof(Colors));
    ok(pShell(&Colors) == S_OK, "No shell colours came from the selected colour scheme\n");
    ok(Colors.Window == RGB(240, 241, 242) && Colors.Text == RGB(20, 21, 22) &&
           Colors.TextSecondary == RGB(100, 101, 102),
       "The window, text and secondary text are 0x%06lx 0x%06lx 0x%06lx\n", Colors.Window, Colors.Text,
       Colors.TextSecondary);
    ok(Colors.Card == RGB(250, 251, 252) && Colors.ControlFill == RGB(235, 236, 237) &&
           Colors.Accent == RGB(0, 110, 220) && Colors.AccentText == RGB(255, 255, 255) && !Colors.Dark,
       "The card, control, accent and accent text are 0x%06lx 0x%06lx 0x%06lx 0x%06lx dark %d\n", Colors.Card,
       Colors.ControlFill, Colors.Accent, Colors.AccentText, Colors.Dark);
    ok(Colors.Link == RGB(0, 90, 200), "The accent text is 0x%06lx instead of the view's link colour\n", Colors.Link);
    ok(Colors.SubtleHover == RGB(1, 2, 3) && Colors.CloseHover == RGB(200, 30, 40),
       "The [LiberNT:Shell] values gave hover 0x%06lx and close 0x%06lx\n", Colors.SubtleHover, Colors.CloseHover);
    RegDeleteValueW(Key, LNT_THEME_VALUE_COLORS);
    ok(pShell(&Colors) == S_FALSE, "Shell colours came without a selected colour scheme\n");
    if (Had)
        RegSetValueExW(Key, LNT_THEME_VALUE_COLORS, 0, REG_SZ, (const BYTE *)Saved, (lstrlenW(Saved) + 1) * sizeof(WCHAR));
    RegCloseKey(Key);
}


static VOID
TestGlobalThemePanel(VOID)
{
    typedef HRESULT(WINAPI * PFN_PANEL)(PLNT_PANEL_LAYOUT);
    PFN_PANEL pPanel = (PFN_PANEL)GetProcAddress(GetModuleHandleW(L"lnttheme.dll"), "LntThemeGetActivePanelLayout");
    WCHAR Root[MAX_PATH], Saved[MAX_PATH];
    LNT_PANEL_LAYOUT Layout;
    BOOL Had;
    HRESULT Result;

    ok(pPanel != NULL, "lnttheme.dll misses LntThemeGetActivePanelLayout\n");
    if (!pPanel)
        return;
    Had = ReadSelectionValue(LNT_THEME_VALUE_GLOBAL, Saved, sizeof(Saved));
    WriteLayoutThemes();
    ExpandEnvironmentStringsW(L"%LOCALAPPDATA%\\KDE", Root, _countof(Root));
    WriteLayoutTheme(Root, L"org.lnttest.dock",
                     "var dock = new Panel\ndock.location = \"bottom\"\ndock.alignment = \"center\"\n"
                     "dock.lengthMode = \"fit\"\ndock.height = 60\ndock.addWidget(\"org.kde.plasma.kickoff\")\n");
    SetGlobalThemeValue(L"org.lnttest.dock");
    ZeroMemory(&Layout, sizeof(Layout));
    Result = pPanel(&Layout);
    ok(Result == S_OK, "The dock layout returned 0x%lx\n", Result);
    ok(Layout.Location == LntPanelBottom && Layout.LengthMode == LntPanelLengthFit &&
           Layout.Alignment == LntPanelAlignCenter && Layout.Height == 60,
       "The dock panel is location %d length %d alignment %d height %d\n", Layout.Location, Layout.LengthMode,
       Layout.Alignment, Layout.Height);
    SetGlobalThemeValue(L"org.lnttest.kickoff");
    ZeroMemory(&Layout, sizeof(Layout));
    Layout.Height = -1;
    Result = pPanel(&Layout);
    ok(Result == S_OK && Layout.Location == LntPanelBottom && Layout.LengthMode == LntPanelLengthFill &&
           Layout.Height == 0,
       "The default panel template gave 0x%lx location %d length %d height %d\n", Result, Layout.Location,
       Layout.LengthMode, Layout.Height);
    SetGlobalThemeValue(L"org.lnttest.plain");
    ok(pPanel(&Layout) == S_FALSE, "A global theme without a layout script reported a panel\n");
    {
        typedef HRESULT(WINAPI * PFN_WIDGET_PANEL)(PCWSTR, PLNT_PANEL_LAYOUT, PUINT);
        PFN_WIDGET_PANEL pWidget =
            (PFN_WIDGET_PANEL)GetProcAddress(GetModuleHandleW(L"lnttheme.dll"), "LntThemeGetActiveWidgetPanel");
        UINT Index;

        ok(pWidget != NULL, "lnttheme.dll misses LntThemeGetActiveWidgetPanel\n");
        WriteLayoutTheme(Root, L"org.lnttest.docktray",
                         "var dock = new Panel\ndock.location = \"bottom\"\ndock.alignment = \"center\"\n"
                         "dock.lengthMode = \"fit\"\ndock.height = 60\ndock.addWidget(\"org.libernt.earzu.start\")\n"
                         "dock.addWidget(\"org.kde.plasma.icontasks\")\n\nvar tray = new Panel\n"
                         "tray.location = \"bottom\"\ntray.alignment = \"right\"\ntray.lengthMode = \"fit\"\n"
                         "tray.height = 52\ntray.addWidget('org.kde.plasma.systemtray')\n"
                         "tray.addWidget(\"org.kde.plasma.digitalclock\")\n");
        SetGlobalThemeValue(L"org.lnttest.docktray");
        ZeroMemory(&Layout, sizeof(Layout));
        Result = pPanel(&Layout);
        ok(Result == S_OK && Layout.Alignment == LntPanelAlignCenter && Layout.Height == 60,
           "With a second panel the first one gave 0x%lx alignment %d height %d\n", Result, Layout.Alignment,
           Layout.Height);
        if (pWidget)
        {
            static const struct
            {
                PCWSTR Widget;
                HRESULT Result;
                UINT Index;
                LNT_PANEL_ALIGNMENT Alignment;
                INT Height;
            } Widgets[] = {
                { L"org.kde.plasma.systemtray", S_OK, 1, LntPanelAlignRight, 52 },
                { L"org.kde.plasma.digitalclock", S_OK, 1, LntPanelAlignRight, 52 },
                { L"org.kde.plasma.icontasks", S_OK, 0, LntPanelAlignCenter, 60 },
                { L"org.kde.plasma.system", S_FALSE, 0, LntPanelAlignLeft, 0 },
                { L"org.kde.plasma.pager", S_FALSE, 0, LntPanelAlignLeft, 0 },
            };

            for (UINT i = 0; i < _countof(Widgets); i++)
            {
                ZeroMemory(&Layout, sizeof(Layout));
                Layout.Height = -1;
                Index = 7;
                Result = pWidget(Widgets[i].Widget, &Layout, &Index);
                if (Widgets[i].Result == S_OK)
                    ok(Result == S_OK && Index == Widgets[i].Index && Layout.Location == LntPanelBottom &&
                           Layout.LengthMode == LntPanelLengthFit && Layout.Alignment == Widgets[i].Alignment &&
                           Layout.Height == Widgets[i].Height,
                       "%ls is in panel %u (0x%lx) at location %d length %d alignment %d height %d\n",
                       Widgets[i].Widget, Index, Result, Layout.Location, Layout.LengthMode, Layout.Alignment,
                       Layout.Height);
                else
                    ok(Result == S_FALSE, "%ls, which no panel holds, gave 0x%lx in panel %u\n", Widgets[i].Widget,
                       Result, Index);
            }
            ok(pWidget(NULL, &Layout, &Index) == E_INVALIDARG && pWidget(L"org.kde.plasma.systemtray", NULL, &Index) ==
                   E_INVALIDARG && pWidget(L"org.kde.plasma.systemtray", &Layout, NULL) == E_INVALIDARG,
               "A missing widget, layout or index was accepted\n");
            SetGlobalThemeValue(L"org.lnttest.dock");
            ok(pWidget(L"org.kde.plasma.systemtray", &Layout, &Index) == S_FALSE,
               "A dock without a system tray reported one\n");
            SetGlobalThemeValue(L"org.lnttest.kickoff");
            ok(pWidget(L"org.kde.plasma.systemtray", &Layout, &Index) == S_FALSE,
               "The default panel template, whose widgets the script does not name, reported the system tray\n");
            SetGlobalThemeValue(L"org.lnttest.plain");
            ok(pWidget(L"org.kde.plasma.systemtray", &Layout, &Index) == S_FALSE,
               "A global theme without a layout script reported the system tray\n");
        }
    }
    SetGlobalThemeValue(Had ? Saved : NULL);
}

static VOID
SetLayoutValue(PCWSTR Id)
{
    HKEY Key;

    if (RegCreateKeyExW(HKEY_CURRENT_USER, LNT_THEME_KEY, 0, NULL, 0, KEY_SET_VALUE, NULL, &Key, NULL) != ERROR_SUCCESS)
        return;
    if (Id)
        RegSetValueExW(Key, LNT_THEME_VALUE_LAYOUT, 0, REG_SZ, (const BYTE *)Id, (lstrlenW(Id) + 1) * sizeof(WCHAR));
    else
        RegDeleteValueW(Key, LNT_THEME_VALUE_LAYOUT);
    RegCloseKey(Key);
}

typedef struct _LAYOUT_SEEN
{
    BOOL Default;
    BOOL Classic;
    BOOL Dock;
    BOOL Kickoff;
    BOOL Plain;
} LAYOUT_SEEN;

static BOOL CALLBACK
CollectLayouts(LNT_THEME_KIND Kind, PCWSTR Id, PCWSTR Name, PVOID Context)
{
    LAYOUT_SEEN *Seen = (LAYOUT_SEEN *)Context;

    if (Kind != LntThemeKindLayout)
        return TRUE;
    Seen->Default |= !lstrcmpW(Id, LNT_LAYOUT_DEFAULT);
    Seen->Classic |= !lstrcmpW(Id, LNT_LAYOUT_CLASSIC);
    Seen->Dock |= !lstrcmpW(Id, L"org.lnttest.dock");
    Seen->Kickoff |= !lstrcmpW(Id, L"org.lnttest.kickoff");
    Seen->Plain |= !lstrcmpW(Id, L"org.lnttest.plain");
    return TRUE;
}

static VOID
TestLayoutChoice(VOID)
{
    typedef HRESULT(WINAPI * PFN_SET_PART)(LNT_THEME_KIND, PCWSTR);
    typedef HRESULT(WINAPI * PFN_ACTIVE_LAYOUT)(LNT_LAYOUT *);
    typedef HRESULT(WINAPI * PFN_PANEL)(PLNT_PANEL_LAYOUT);
    typedef HRESULT(WINAPI * PFN_LAUNCHER)(LNT_LAUNCHER *);
    typedef HRESULT(WINAPI * PFN_ENUM)(LNT_ENUM_THEME_PROC, PVOID);
    HMODULE Engine = GetModuleHandleW(L"lnttheme.dll");
    PFN_SET_PART pSet = (PFN_SET_PART)GetProcAddress(Engine, "LntThemeSetPart");
    PFN_ACTIVE_LAYOUT pActive = (PFN_ACTIVE_LAYOUT)GetProcAddress(Engine, "LntThemeGetActiveLayout");
    PFN_PANEL pPanel = (PFN_PANEL)GetProcAddress(Engine, "LntThemeGetActivePanelLayout");
    PFN_LAUNCHER pLauncher = (PFN_LAUNCHER)GetProcAddress(Engine, "LntThemeGetActiveLauncher");
    PFN_ENUM pEnum = (PFN_ENUM)GetProcAddress(Engine, "LntThemeEnumThemes");
    WCHAR Root[MAX_PATH], Saved[MAX_PATH], SavedGlobal[MAX_PATH], Value[MAX_PATH];
    LAYOUT_SEEN Seen = { FALSE, FALSE, FALSE, FALSE, FALSE };
    LNT_PANEL_LAYOUT Panel;
    LNT_LAUNCHER Launcher;
    LNT_LAYOUT Layout;
    BOOL Had, HadGlobal;
    HRESULT Result;

    ok(pActive != NULL, "lnttheme.dll misses LntThemeGetActiveLayout\n");
    if (!pSet || !pActive || !pPanel || !pLauncher || !pEnum)
        return;
    Had = ReadSelectionValue(LNT_THEME_VALUE_LAYOUT, Saved, sizeof(Saved));
    HadGlobal = ReadSelectionValue(LNT_THEME_VALUE_GLOBAL, SavedGlobal, sizeof(SavedGlobal));
    WriteLayoutThemes();
    ExpandEnvironmentStringsW(L"%LOCALAPPDATA%\\KDE", Root, _countof(Root));
    WriteLayoutTheme(Root, L"org.lnttest.dock",
                     "var dock = new Panel\ndock.location = \"bottom\"\ndock.alignment = \"center\"\n"
                     "dock.lengthMode = \"fit\"\ndock.height = 60\ndock.addWidget(\"org.kde.plasma.kickoff\")\n");
    SetGlobalThemeValue(L"org.lnttest.kickoff");
    SetLayoutValue(NULL);

    Result = pSet(LntThemeKindLayout, L"org.lnttest.dock");
    ok(Result == S_OK, "Choosing the dock layout returned 0x%lx\n", Result);
    ok(ReadSelectionValue(LNT_THEME_VALUE_LAYOUT, Value, sizeof(Value)) && !lstrcmpW(Value, L"org.lnttest.dock"),
       "The layout choice was not stored\n");
    Layout = (LNT_LAYOUT)-1;
    ZeroMemory(&Panel, sizeof(Panel));
    ok(pActive(&Layout) == S_OK && Layout == LntLayoutScript, "The chosen dock layout is layout %d\n", Layout);
    ok(pPanel(&Panel) == S_OK && Panel.LengthMode == LntPanelLengthFit && Panel.Alignment == LntPanelAlignCenter &&
           Panel.Height == 60,
       "The chosen layout's panel did not replace the global theme's: length %d alignment %d height %d\n",
       Panel.LengthMode, Panel.Alignment, Panel.Height);
    ok(pLauncher(&Launcher) == S_OK && Launcher == LntLauncherKickoff, "The chosen layout gave launcher %d\n", Launcher);

    ok(pSet(LntThemeKindLayout, LNT_LAYOUT_DEFAULT) == S_OK, "Choosing the default layout failed\n");
    ok(pActive(&Layout) == S_OK && Layout == LntLayoutDefault, "The default layout is layout %d\n", Layout);
    ok(pPanel(&Panel) == S_FALSE, "The default layout still reports the global theme's panel\n");
    ok(pLauncher(&Launcher) == S_OK && Launcher == LntLauncherDefault,
       "The default layout opens launcher %d instead of the LiberNT start menu\n", Launcher);

    ok(pSet(LntThemeKindLayout, LNT_LAYOUT_CLASSIC) == S_OK, "Choosing the classic layout failed\n");
    ok(pActive(&Layout) == S_OK && Layout == LntLayoutClassic, "The classic layout is layout %d\n", Layout);
    ok(pPanel(&Panel) == S_FALSE && pLauncher(&Launcher) == S_OK && Launcher == LntLauncherDefault,
       "The classic layout reports a panel or launcher %d from the global theme\n", Launcher);

    Result = pSet(LntThemeKindLayout, L"org.lnttest.plain");
    ok(Result == HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND), "A global theme without a layout script was accepted: 0x%lx\n",
       Result);
    Result = pSet(LntThemeKindLayout, L"org.lnttest.missing");
    ok(Result == HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND), "A missing layout was accepted: 0x%lx\n", Result);
    ok(pSet(LntThemeKindLayout, L"..\\org.lnttest.dock") == E_INVALIDARG, "A layout path was accepted\n");
    ok(ReadSelectionValue(LNT_THEME_VALUE_LAYOUT, Value, sizeof(Value)) && !lstrcmpW(Value, LNT_LAYOUT_CLASSIC),
       "A refused layout changed the stored choice\n");

    ok(pSet(LntThemeKindLayout, NULL) == S_OK, "Clearing the layout choice failed\n");
    ok(!ReadSelectionValue(LNT_THEME_VALUE_LAYOUT, Value, sizeof(Value)), "The cleared layout choice is still stored\n");
    ok(pActive(&Layout) == S_OK && Layout == LntLayoutScript && pLauncher(&Launcher) == S_OK &&
           Launcher == LntLauncherKickoff,
       "Without a choice the global theme's layout is not used: layout %d launcher %d\n", Layout, Launcher);
    SetGlobalThemeValue(L"org.lnttest.plain");
    ok(pActive(&Layout) == S_OK && Layout == LntLayoutDefault,
       "A global theme without a layout script gave layout %d\n", Layout);
    ok(pActive(NULL) == E_INVALIDARG, "A missing layout pointer was accepted\n");

    ok(pEnum(CollectLayouts, &Seen) == S_OK, "The themes could not be listed\n");
    ok(Seen.Default && Seen.Classic && Seen.Dock && Seen.Kickoff && !Seen.Plain,
       "The layouts listed are default %d classic %d dock %d kickoff %d plain %d\n", Seen.Default, Seen.Classic,
       Seen.Dock, Seen.Kickoff, Seen.Plain);
    SetLayoutValue(Had ? Saved : NULL);
    SetGlobalThemeValue(HadGlobal ? SavedGlobal : NULL);
}


static struct
{
    DWORD Pid;
    HWND Window;
} FindProcessWindow;

static BOOL CALLBACK
FindWindowOfProcess(HWND Window, LPARAM Param)
{
    DWORD Pid = 0;

    GetWindowThreadProcessId(Window, &Pid);
    if (Pid == FindProcessWindow.Pid && IsWindowVisible(Window) && !GetWindow(Window, GW_OWNER))
    {
        FindProcessWindow.Window = Window;
        return FALSE;
    }
    return TRUE;
}

static BOOL CALLBACK
FindDockShadow(HWND Window, LPARAM Param)
{
    WCHAR Class[32];

    if (IsWindowVisible(Window) && GetClassNameW(Window, Class, _countof(Class)) && !lstrcmpW(Class, L"PlasmaShadow"))
    {
        RECT Shadow, *Dock = (RECT *)Param;

        GetWindowRect(Window, &Shadow);
        if (Shadow.left < Dock->left && Shadow.right > Dock->right && Shadow.top < Dock->top &&
            Shadow.bottom > Dock->bottom && Shadow.left > Dock->left - 64)
        {
            *Dock = Shadow;
            return FALSE;
        }
    }
    return TRUE;
}

static BOOL
DockShadowAround(const RECT *Dock, LONG Margin)
{
    RECT Shadow = *Dock;

    EnumWindows(FindDockShadow, (LPARAM)&Shadow);
    return Dock->left - Shadow.left == Margin && Shadow.right - Dock->right == Margin && Dock->top - Shadow.top == Margin &&
           Shadow.bottom - Dock->bottom == Margin;
}

static BOOL CALLBACK
FindTaskSwitch(HWND Window, LPARAM Param)
{
    WCHAR Class[64];

    if (GetClassNameW(Window, Class, _countof(Class)) && !lstrcmpW(Class, L"MSTaskSwWClass"))
    {
        *(HWND *)Param = Window;
        return FALSE;
    }
    return TRUE;
}

static BOOL CALLBACK
FindTrayNotify(HWND Window, LPARAM Param)
{
    HWND Notify = FindWindowExW(Window, NULL, L"TrayNotifyWnd", NULL);

    if (Notify && IsWindowVisible(Window))
    {
        *(HWND *)Param = Notify;
        return FALSE;
    }
    return TRUE;
}

typedef struct _SURFACE_INK
{
    ULONG Brightest;
    ULONG BrightestAlpha;
    ULONG ShadowPixels;
    ULONG LeftEdgeAlpha;
} SURFACE_INK;

static BOOL
ReadSurfaceInk(HWND Window, LONG Exclude, SURFACE_INK *Ink)
{
    BITMAPINFO Info = { { sizeof(BITMAPINFOHEADER) } };
    RECT Rect;
    PULONG Bits = NULL;
    HDC Screen = GetDC(NULL), Memory = CreateCompatibleDC(Screen);
    HBITMAP Bitmap;
    HGDIOBJ Old;
    BOOL Printed = FALSE;

    ZeroMemory(Ink, sizeof(*Ink));
    GetWindowRect(Window, &Rect);
    Info.bmiHeader.biWidth = Rect.right - Rect.left;
    Info.bmiHeader.biHeight = -(Rect.bottom - Rect.top);
    Info.bmiHeader.biPlanes = 1;
    Info.bmiHeader.biBitCount = 32;
    Info.bmiHeader.biCompression = BI_RGB;
    Bitmap = CreateDIBSection(Memory, &Info, DIB_RGB_COLORS, (PVOID *)&Bits, NULL, 0);
    if (Bitmap && Bits)
    {
        Old = SelectObject(Memory, Bitmap);
        Printed = PrintWindow(Window, Memory, PW_RENDERFULLCONTENT);
        GdiFlush();
        for (LONG i = 0; Printed && i < (Rect.right - Rect.left) * (Rect.bottom - Rect.top); i++)
        {
            ULONG Red = (Bits[i] >> 16) & 0xFF;

            if (i % (Rect.right - Rect.left) >= Rect.right - Rect.left - Exclude)
                continue;
            if (Red > Ink->Brightest)
            {
                Ink->Brightest = Red;
                Ink->BrightestAlpha = Bits[i] >> 24;
            }
            Ink->ShadowPixels += (Bits[i] & 0x00FFFFFF) == 0 && (Bits[i] >> 24) != 0;
            if (i % (Rect.right - Rect.left) == 0)
                Ink->LeftEdgeAlpha = max(Ink->LeftEdgeAlpha, Bits[i] >> 24);
        }
        SelectObject(Memory, Old);
        DeleteObject(Bitmap);
    }
    DeleteDC(Memory);
    ReleaseDC(NULL, Screen);
    return Printed;
}

static LONG
DockCellsRight(HWND Tray, UINT Dpi)
{
    HWND Rebar = FindWindowExW(Tray, NULL, L"ReBarWindow32", NULL);
    HWND Tasks = Rebar ? FindWindowExW(Rebar, NULL, L"MSTaskSwWClass", NULL) : NULL;
    RECT Rect = { 0 };

    if (!Tasks || !GetWindowRect(Tasks, &Rect))
        return 0;
    return Rect.right - MulDiv(4, Dpi, 96);
}

static BOOL
ReadInkSpan(HWND Window, PLONG Left, PLONG Right, PLONG Hole)
{
    BITMAPINFO Info = { { sizeof(BITMAPINFOHEADER) } };
    RECT Rect;
    PULONG Bits = NULL;
    HDC Memory = CreateCompatibleDC(NULL);
    HBITMAP Bitmap;
    HGDIOBJ Old;
    BOOL Printed = FALSE;
    LONG Width, Height;

    *Left = MAXLONG;
    *Right = -1;
    *Hole = 0;
    GetWindowRect(Window, &Rect);
    Width = Rect.right - Rect.left;
    Height = Rect.bottom - Rect.top;
    Info.bmiHeader.biWidth = Width;
    Info.bmiHeader.biHeight = -Height;
    Info.bmiHeader.biPlanes = 1;
    Info.bmiHeader.biBitCount = 32;
    Info.bmiHeader.biCompression = BI_RGB;
    Bitmap = CreateDIBSection(Memory, &Info, DIB_RGB_COLORS, (PVOID *)&Bits, NULL, 0);
    if (Bitmap && Bits)
    {
        Old = SelectObject(Memory, Bitmap);
        Printed = PrintWindow(Window, Memory, PW_RENDERFULLCONTENT);
        GdiFlush();
        for (LONG y = 0; Printed && y < Height; y++)
        {
            for (LONG x = 0; x < Width; x++)
            {
                if ((Bits[y * Width + x] >> 24) >= 0x40)
                {
                    *Left = min(*Left, x);
                    *Right = max(*Right, x);
                }
            }
        }
        for (LONG x = *Left, Run = 0; Printed && x <= *Right; x++)
        {
            BOOL Ink = FALSE;

            for (LONG y = 0; y < Height && !Ink; y++)
                Ink = (Bits[y * Width + x] >> 24) >= 0x40;
            Run = Ink ? 0 : Run + 1;
            *Hole = max(*Hole, Run);
        }
        SelectObject(Memory, Old);
        DeleteObject(Bitmap);
    }
    DeleteDC(Memory);
    return Printed && *Right >= 0;
}

static ULONG
ReadWindowPixel(HWND Window, LONG x, LONG y)
{
    BITMAPINFO Info = { { sizeof(BITMAPINFOHEADER) } };
    RECT Rect;
    PULONG Bits = NULL;
    HDC Memory = CreateCompatibleDC(NULL);
    HBITMAP Bitmap;
    HGDIOBJ Old;
    ULONG Pixel = 0xFFFFFFFF;

    GetWindowRect(Window, &Rect);
    Info.bmiHeader.biWidth = Rect.right - Rect.left;
    Info.bmiHeader.biHeight = -(Rect.bottom - Rect.top);
    Info.bmiHeader.biPlanes = 1;
    Info.bmiHeader.biBitCount = 32;
    Info.bmiHeader.biCompression = BI_RGB;
    Bitmap = CreateDIBSection(Memory, &Info, DIB_RGB_COLORS, (PVOID *)&Bits, NULL, 0);
    if (Bitmap && Bits && x >= 0 && y >= 0 && x < Rect.right - Rect.left && y < Rect.bottom - Rect.top)
    {
        Old = SelectObject(Memory, Bitmap);
        if (PrintWindow(Window, Memory, PW_RENDERFULLCONTENT))
        {
            GdiFlush();
            Pixel = Bits[y * (Rect.right - Rect.left) + x];
        }
        SelectObject(Memory, Old);
    }
    if (Bitmap)
        DeleteObject(Bitmap);
    DeleteDC(Memory);
    return Pixel;
}

static ULONG
BrightestChannelFloor(HWND Window)
{
    RECT Client;
    ULONG Best = 0;
    HDC Dc;

    GetClientRect(Window, &Client);
    RedrawWindow(Window, NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_UPDATENOW);
    Dc = GetDC(Window);
    for (LONG y = 0; Dc && y < Client.bottom; y++)
    {
        for (LONG x = 0; x < Client.right; x++)
        {
            COLORREF Pixel = GetPixel(Dc, x, y);
            ULONG Floor = min(GetRValue(Pixel), min(GetGValue(Pixel), GetBValue(Pixel)));

            if (Pixel != CLR_INVALID && Floor > Best)
                Best = Floor;
        }
    }
    if (Dc)
        ReleaseDC(Window, Dc);
    return Best;
}

static const char DockTrayLayout[] =
    "var dock = new Panel\ndock.location = \"bottom\"\ndock.alignment = \"center\"\n"
    "dock.lengthMode = \"fit\"\ndock.height = 60\ndock.addWidget(\"org.kde.plasma.icontasks\")\n\n"
    "var tray = new Panel\ntray.location = \"bottom\"\ntray.alignment = \"right\"\n"
    "tray.lengthMode = \"fit\"\ntray.height = 60\ntray.addWidget(\"org.kde.plasma.systemtray\")\n"
    "tray.addWidget(\"org.kde.plasma.digitalclock\")\n";

static VOID
TestTaskbarDockTray(HWND Tray, PCWSTR Root, const MONITORINFO *Monitor, UINT Dpi)
{
    HWND Notify = NULL, Host, Desk, Clock;
    RECT Single, InDock, Split, Rect, VolumeBefore = { 0 }, VolumeAfter = { 0 };
    BOOL Composited = FALSE, HadVolume;

    EnumWindows(FindTrayNotify, (LPARAM)&Notify);
    GetWindowRect(Tray, &Single);
    HadVolume = GetVolumeIconRect(&VolumeBefore);
    ok(Notify != NULL && IsChild(Tray, Notify), "The single dock does not hold the notification area\n");
    if (!Notify)
        return;
    GetWindowRect(Notify, &InDock);
    WriteLayoutTheme(Root, L"org.lnttest.docktray", DockTrayLayout);
    SetGlobalThemeValue(L"org.lnttest.docktray");
    SendMessageW(Tray, WM_THEMECHANGED, 0, 0);
    SendMessageW(Tray, WM_APP + 0x101, 0, 0);
    GetWindowRect(Tray, &Split);
    {
        HWND Start = FindWindowExW(Tray, NULL, L"Button", NULL), Rebar = FindWindowExW(Tray, NULL, L"ReBarWindow32", NULL);
        HWND Tasks = Rebar ? FindWindowExW(Rebar, NULL, L"MSTaskSwWClass", NULL) : NULL;
        HWND Cells = Tasks ? FindWindowExW(Tasks, NULL, L"ToolbarWindow32", NULL) : NULL;
        LONG Count = Cells ? (LONG)SendMessageW(Cells, TB_BUTTONCOUNT, 0, 0) : 0;
        LONG Inset = (Split.bottom - Split.top - MulDiv(48, Dpi, 96)) / 2;
        LONG Expected = Inset * 2 + MulDiv(48, Dpi, 96);
        RECT StartRect = { 0 }, CellRect = { 0 };

        if (Count > 0)
            Expected += MulDiv(2, Dpi, 96) + Count * MulDiv(48, Dpi, 96) + (Count - 1) * MulDiv(2, Dpi, 96);
        GetWindowRect(Start, &StartRect);
        GetWindowRect(Cells, &CellRect);
        ok(StartRect.top - Split.top == Inset, "The split dock's Start cell is %ld below the top instead of %ld\n",
           StartRect.top - Split.top, Inset);
        ok(StartRect.left - Split.left == Inset && (!Count || CellRect.left - StartRect.right == MulDiv(2, Dpi, 96)) &&
               Split.right - Split.left == Expected,
           "The split dock is %ld wide with Start %ld in and the cells %ld after it instead of cells of 48 with gaps of "
           "2 and the same %ld inset at both ends as above and below, %ld wide\n",
           Split.right - Split.left, StartRect.left - Split.left, CellRect.left - StartRect.right, Inset, Expected);
    }
    Notify = NULL;
    EnumWindows(FindTrayNotify, (LPARAM)&Notify);
    ok(Notify != NULL && !IsChild(Tray, Notify), "The notification area stays inside the dock (%p)\n", Notify);
    ok(abs((Split.left - Monitor->rcMonitor.left) - (Monitor->rcMonitor.right - Split.right)) <= 1 &&
           Split.bottom - Split.top == MulDiv(60, Dpi, 96) &&
           Monitor->rcMonitor.bottom - Split.bottom == MulDiv(8, Dpi, 96),
       "The dock without the tray moved to %ld,%ld-%ld,%ld\n", Split.left, Split.top, Split.right, Split.bottom);
    if (!Notify || IsChild(Tray, Notify))
        return;
    Host = GetAncestor(Notify, GA_ROOT);
    ok(GetWindow(Host, GW_OWNER) == Tray && (GetWindowLongW(Host, GWL_EXSTYLE) & WS_EX_NOACTIVATE) &&
           (GetWindowLongW(Host, GWL_EXSTYLE) & WS_EX_TOOLWINDOW),
       "The tray panel %p has owner %p and extended style 0x%lx\n", Host, GetWindow(Host, GW_OWNER),
       GetWindowLongW(Host, GWL_EXSTYLE));
    GetWindowRect(Notify, &Rect);
    ok(Monitor->rcMonitor.right - Rect.right == MulDiv(12, Dpi, 96) + MulDiv(8, Dpi, 96) &&
           Monitor->rcMonitor.bottom - Rect.bottom == MulDiv(14, Dpi, 96) + MulDiv(6, Dpi, 96) &&
           Rect.bottom - Rect.top == MulDiv(48, Dpi, 96) - 2 * MulDiv(6, Dpi, 96),
       "The tray content ends %ld from the right and %ld from the bottom, %ld high, instead of the spec's 20, 20 and 36\n",
       Monitor->rcMonitor.right - Rect.right, Monitor->rcMonitor.bottom - Rect.bottom, Rect.bottom - Rect.top);
    {
        HWND Chevron = FindWindowExW(Notify, NULL, L"TrayChevronButton", NULL);
        HWND Quick = FindWindowExW(Notify, NULL, L"TrayQuickSettingsButton", NULL);
        HWND Pager = FindWindowExW(Notify, NULL, L"SysPager", NULL);
        HWND TrayClock = FindWindowExW(Notify, NULL, L"TrayClockWClass", NULL);
        LONG Gap = MulDiv(2, Dpi, 96), Cell = MulDiv(20, Dpi, 96), Pad = MulDiv(10, Dpi, 96), Between = MulDiv(10, Dpi, 96);
        LONG Width, InkLeft = 0, InkRight = 0, InkHole = 0;
        RECT C = { 0 }, Q = { 0 }, P = { 0 }, K = { 0 };

        GetWindowRect(Quick, &Q);
        GetWindowRect(TrayClock, &K);
        GetWindowRect(Pager, &P);
        Width = Q.right - Q.left;
        ok(K.left - Q.right == Gap && K.right == Rect.right,
           "The clock starts %ld after the control centre and ends %ld before the tray content instead of the spec's gap "
           "of 2\n", K.left - Q.right, Rect.right - K.right);
        ok(Width == MulDiv(32, Dpi, 96) || (Width - 2 * Pad + Between) % (Cell + Between) == 0,
           "The control centre is %ld wide instead of the spec's padding 10 around 20 pixel icons 10 apart\n", Width);
        if (Chevron && IsWindowVisible(Chevron))
        {
            GetWindowRect(Chevron, &C);
            ok(C.right - C.left == MulDiv(32, Dpi, 96) &&
                   (P.right > P.left ? P.left - C.right == Gap && Q.left - P.right == Gap : Q.left - C.right == Gap),
               "The show hidden icons button is %ld wide at %ld, %ld before the control centre, instead of the spec's 32 "
               "with gaps of 2\n", C.right - C.left, C.left, Q.left - C.right);
        }
        ok(TrayClock && ReadInkSpan(TrayClock, &InkLeft, &InkRight, &InkHole) && InkLeft >= Pad - 1 &&
               InkLeft <= Pad + 3 && (K.right - K.left) - InkRight - 1 >= Pad - 1 &&
               (K.right - K.left) - InkRight - 1 <= Pad + 2 && InkHole < MulDiv(6, Dpi, 96),
           "The clock ink spans %ld-%ld with a %ld pixel hole in its %ld pixel button instead of the spec's "
           "right-aligned lines with padding 10 and no bell\n", InkLeft, InkRight, InkHole, K.right - K.left);
    }
    {
        HRGN Region = CreateRectRgn(0, 0, 0, 0);
        RECT Window;
        LONG Box = MulDiv(48, Dpi, 96), Bottom = MulDiv(14, Dpi, 96), Right = MulDiv(12, Dpi, 96);
        LONG Pad = MulDiv(8, Dpi, 96), Top;

        GetWindowRect(Host, &Window);
        Top = Monitor->rcMonitor.bottom - Bottom - Box - Window.top;
        ok(GetWindowRgn(Host, Region) != ERROR, "The tray panel has no window region\n");
        ok(PtInRegion(Region, Rect.left - Pad - Window.left, Top) &&
               PtInRegion(Region, Monitor->rcMonitor.right - Right - 1 - Window.left, Top + Box - 1) &&
               !PtInRegion(Region, Rect.left - Pad - Window.left, Top - 1) &&
               !PtInRegion(Region, Rect.left - Pad - 1 - Window.left, Top) &&
               !PtInRegion(Region, Rect.left - Pad - Window.left, Top + Box),
           "The tray panel region is not the spec's %ld pixel box\n", Box);
        DeleteObject(Region);
    }
    Desk = FindWindowExW(Host, NULL, L"TrayShowDesktopButtonWClass", NULL);
    ok(Desk != NULL, "The show desktop strip is not on the tray panel\n");
    if (Desk && IsWindowVisible(Desk))
    {
        GetWindowRect(Desk, &Rect);
        ok(Rect.right == Monitor->rcMonitor.right && Rect.bottom == Monitor->rcMonitor.bottom &&
               Rect.right - Rect.left == MulDiv(12, Dpi, 96) && Rect.bottom - Rect.top == MulDiv(76, Dpi, 96),
           "The show desktop strip is %ld,%ld-%ld,%ld instead of the screen's last 12 by 76 pixels\n", Rect.left,
           Rect.top, Rect.right, Rect.bottom);
        if (Dpi == 96)
        {
            POINT Cursor;
            COLORREF Pill[5];
            HDC Dc;

            GetCursorPos(&Cursor);
            SetCursorPos((Rect.left + Rect.right) / 2, (Rect.top + Rect.bottom) / 2);
            SendMessageW(Desk, WM_MOUSEMOVE, 0, MAKELPARAM(6, 38));
            RedrawWindow(Desk, NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_UPDATENOW);
            Dc = GetDC(Desk);
            Pill[0] = GetPixel(Dc, 5, 38);
            Pill[1] = GetPixel(Dc, 6, 27);
            Pill[2] = GetPixel(Dc, 5, 25);
            Pill[3] = GetPixel(Dc, 4, 38);
            Pill[4] = GetPixel(Dc, 7, 38);
            ReleaseDC(Desk, Dc);
            SetCursorPos(Cursor.x, Cursor.y);
            ok(Pill[0] == RGB(230, 230, 230) && Pill[1] == RGB(230, 230, 230) && Pill[2] == RGB(0, 0, 0) &&
                   Pill[3] == RGB(0, 0, 0) && Pill[4] == RGB(0, 0, 0),
               "The hovered strip shows 0x%06lx 0x%06lx inside and 0x%06lx 0x%06lx 0x%06lx outside instead of the "
               "spec's 2 by 24 #ffffffe6 pill\n", Pill[0], Pill[1], Pill[2], Pill[3], Pill[4]);
        }
    }
    if (SUCCEEDED(DwmIsCompositionEnabled(&Composited)) && Composited)
        ok((ULONG_PTR)GetPropW(Host, DWM_PROP_BACKDROP_GLASS) == DWM_BACKDROP_GLASS(0, 100) &&
               (ULONG_PTR)GetPropW(Host, DWM_PROP_BACKDROP_OPACITY) == 1 &&
               (ULONG_PTR)GetPropW(Host, DWM_PROP_BACKDROP_REGION) == DWM_BACKDROP_REGION_WINDOW,
           "The tray panel glass is 0x%Ix at opacity %Iu over region %Iu instead of the bare backdrop\n",
           (size_t)GetPropW(Host, DWM_PROP_BACKDROP_GLASS), (size_t)GetPropW(Host, DWM_PROP_BACKDROP_OPACITY),
           (size_t)GetPropW(Host, DWM_PROP_BACKDROP_REGION));
    Clock = FindWindowExW(Notify, NULL, L"TrayClockWClass", NULL);
    ok(Clock != NULL && BrightestChannelFloor(Clock) >= 240, "The clock over the wallpaper draws no white text\n");
    {
        HWND Quick = FindWindowExW(Notify, NULL, L"TrayQuickSettingsButton", NULL);
        SURFACE_INK Ink;

        ok(Clock && ReadSurfaceInk(Clock, MulDiv(8 + 16, Dpi, 96), &Ink) && Ink.Brightest == 0xF5 &&
               Ink.BrightestAlpha >= 0xF5 && Ink.ShadowPixels > 0 && Ink.LeftEdgeAlpha > 0,
           "The clock text is %lu at alpha %lu with %lu shadow pixels and left edge alpha %lu instead of the spec's "
           "#fffffff5 over its 2 and 24 pixel text shadows\n", Ink.Brightest, Ink.BrightestAlpha, Ink.ShadowPixels,
           Ink.LeftEdgeAlpha);
        ok(Quick && ReadSurfaceInk(Quick, 0, &Ink) && Ink.ShadowPixels > 0,
           "The quick settings glyph has %lu shadow pixels instead of the spec's icon shadow\n", Ink.ShadowPixels);
        if (Clock)
        {
            RECT Panel, Face;
            HRGN Region = CreateRectRgn(0, 0, 0, 0);
            LONG Above, Left, Middle;
            ULONG Over, Beside;

            GetWindowRect(Host, &Panel);
            GetWindowRect(Clock, &Face);
            Middle = (Face.left + Face.right) / 2 - Panel.left;
            Above = Monitor->rcMonitor.bottom - MulDiv(14, Dpi, 96) - MulDiv(48, Dpi, 96) - MulDiv(3, Dpi, 96) - Panel.top;
            Left = Face.left - MulDiv(4, Dpi, 96) - Panel.left;
            Over = ReadWindowPixel(Host, Middle, Above);
            Beside = ReadWindowPixel(Host, Left, (Face.top + Face.bottom) / 2 - Panel.top);
            GetWindowRgn(Host, Region);
            ok(Over != 0xFFFFFFFF && (Over >> 24) != 0 && (Over & 0x00FFFFFF) == 0 && PtInRegion(Region, Middle, Above) &&
                   Beside != 0xFFFFFFFF && (Beside >> 24) != 0 && (Beside & 0x00FFFFFF) == 0,
               "The clock's 24 pixel text shadow does not spread over the panel: 0x%08lx above the tray box (shown %d), "
               "0x%08lx beside the clock\n", Over, PtInRegion(Region, Middle, Above), Beside);
            DeleteObject(Region);
        }
    }

    SetGlobalThemeValue(L"org.lnttest.kickoff");
    SendMessageW(Tray, WM_THEMECHANGED, 0, 0);
    SendMessageW(Tray, WM_APP + 0x101, 0, 0);
    ok(IsChild(Tray, Notify) && !IsWindowVisible(Host),
       "A filling panel leaves the notification area outside the taskbar (%d) or shows the tray panel (%d)\n",
       IsChild(Tray, Notify), IsWindowVisible(Host));
    Desk = FindWindowExW(Notify, NULL, L"TrayShowDesktopButtonWClass", NULL);
    ok(Desk != NULL, "The show desktop button did not return to the notification area\n");
    GetWindowRect(Notify, &Rect);
    ok(!HadVolume || (GetVolumeIconRect(&VolumeAfter) &&
                      VolumeAfter.right - VolumeAfter.left == VolumeBefore.right - VolumeBefore.left &&
                      VolumeAfter.top == Rect.top && VolumeAfter.bottom == Rect.bottom),
       "Back from the tray panel the volume icon is %ldx%ld at %ld-%ld instead of %ld wide over the notification "
       "area's %ld-%ld\n", VolumeAfter.right - VolumeAfter.left, VolumeAfter.bottom - VolumeAfter.top, VolumeAfter.top,
       VolumeAfter.bottom, VolumeBefore.right - VolumeBefore.left, Rect.top, Rect.bottom);
}

static BOOL
TrayQuickSettingsShown(HWND Tray)
{
    HWND Notify = NULL, Button;

    EnumWindows(FindTrayNotify, (LPARAM)&Notify);
    Button = Notify ? FindWindowExW(Notify, NULL, L"TrayQuickSettingsButton", NULL) : NULL;
    return Button && IsWindowVisible(Button);
}

static VOID
TestTaskbarLayoutChoice(HWND Tray, const MONITORINFO *Monitor)
{
    WCHAR Saved[MAX_PATH];
    HWND Notify = NULL;
    BOOL Had = ReadSelectionValue(LNT_THEME_VALUE_LAYOUT, Saved, sizeof(Saved));
    LONG Screen = Monitor->rcMonitor.right - Monitor->rcMonitor.left;
    RECT Rect;

    SetGlobalThemeValue(L"org.lnttest.kickoff");
    SetLayoutValue(L"org.lnttest.docktray");
    SendMessageW(Tray, WM_THEMECHANGED, 0, 0);
    SendMessageW(Tray, WM_APP + 0x101, 0, 0);
    GetWindowRect(Tray, &Rect);
    EnumWindows(FindTrayNotify, (LPARAM)&Notify);
    ok(Rect.right - Rect.left < Screen && Notify && !IsChild(Tray, Notify),
       "The chosen dock layout over a filling global theme gave a %ld of %ld pixel taskbar holding the tray (%d)\n",
       Rect.right - Rect.left, Screen, Notify && IsChild(Tray, Notify));

    SetGlobalThemeValue(L"org.lnttest.docktray");
    SetLayoutValue(LNT_LAYOUT_DEFAULT);
    SendMessageW(Tray, WM_THEMECHANGED, 0, 0);
    SendMessageW(Tray, WM_APP + 0x101, 0, 0);
    GetWindowRect(Tray, &Rect);
    ok(Rect.right - Rect.left >= Screen && TrayQuickSettingsShown(Tray),
       "The default layout over the dock global theme gave a %ld of %ld pixel taskbar, quick settings shown %d\n",
       Rect.right - Rect.left, Screen, TrayQuickSettingsShown(Tray));

    SetLayoutValue(LNT_LAYOUT_CLASSIC);
    SendMessageW(Tray, WM_THEMECHANGED, 0, 0);
    SendMessageW(Tray, WM_APP + 0x101, 0, 0);
    GetWindowRect(Tray, &Rect);
    ok(Rect.right - Rect.left >= Screen && !TrayQuickSettingsShown(Tray),
       "The classic layout gave a %ld of %ld pixel taskbar, quick settings shown %d\n", Rect.right - Rect.left, Screen,
       TrayQuickSettingsShown(Tray));

    SetLayoutValue(NULL);
    SendMessageW(Tray, WM_THEMECHANGED, 0, 0);
    SendMessageW(Tray, WM_APP + 0x101, 0, 0);
    GetWindowRect(Tray, &Rect);
    ok(Rect.right - Rect.left < Screen, "Without a layout choice the dock global theme gave a %ld of %ld pixel taskbar\n",
       Rect.right - Rect.left, Screen);

    SetLayoutValue(Had ? Saved : NULL);
    SetGlobalThemeValue(L"org.lnttest.kickoff");
    SendMessageW(Tray, WM_THEMECHANGED, 0, 0);
    SendMessageW(Tray, WM_APP + 0x101, 0, 0);
}

typedef struct _BAND_CLEAR
{
    HWND Tray;
    LONG Threshold;
    HWND Minimized[16];
    UINT Count;
} BAND_CLEAR;

static BOOL CALLBACK
ClearBandProc(HWND Window, LPARAM Param)
{
    BAND_CLEAR *Clear = (BAND_CLEAR *)Param;
    LONG ExStyle = GetWindowLongW(Window, GWL_EXSTYLE);
    RECT Rect;

    if (Window == Clear->Tray || Window == GetShellWindow() || !IsWindowVisible(Window) || IsIconic(Window) ||
        (ExStyle & WS_EX_TOOLWINDOW) || (GetWindow(Window, GW_OWNER) && !(ExStyle & WS_EX_APPWINDOW)) ||
        !GetWindowRect(Window, &Rect) || Clear->Count == _countof(Clear->Minimized))
        return TRUE;
    if (IsZoomed(Window) || Rect.bottom >= Clear->Threshold)
    {
        ShowWindow(Window, SW_MINIMIZE);
        Clear->Minimized[Clear->Count++] = Window;
    }
    return TRUE;
}

static BOOL s_DrainAsked;

static LRESULT CALLBACK
DrainTaskProc(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam)
{
    if (Message == WM_GETICON && !s_DrainAsked)
    {
        s_DrainAsked = TRUE;
        PostMessageW(Window, WM_NULL, 0, 0);
        return (LRESULT)LoadIconW(NULL, (PCWSTR)IDI_APPLICATION);
    }
    return DefWindowProcW(Window, Message, wParam, lParam);
}

/* Posts a notification about the drain task and waits until the band asks that task for its icon */
static VOID
NotifyDrainTask(HWND TaskSwitch, UINT ShellHook, UINT Event, HWND Drain)
{
    MSG Message;

    s_DrainAsked = FALSE;
    PostMessageW(TaskSwitch, ShellHook, Event, (LPARAM)Drain);
    while (!s_DrainAsked && GetMessageW(&Message, NULL, 0, 0))
    {
        TranslateMessage(&Message);
        DispatchMessageW(&Message);
    }
}

/* Shell hooks reach the task band as posted messages, and a redraw of a task asks it for its icon without changing the
 * layout. So the band handled every notification posted before a redraw that asks the drain task */
static HWND
CreateDrainTask(HWND TaskSwitch, UINT ShellHook)
{
    WNDCLASSW Class = { 0, DrainTaskProc, 0, 0, GetModuleHandleW(NULL), NULL, NULL, NULL, NULL, L"LntTaskDrain" };
    HWND Drain;

    RegisterClassW(&Class);
    Drain = CreateWindowExW(0, Class.lpszClassName, L"Task drain", WS_OVERLAPPEDWINDOW, 0, 0, 100, 100, NULL, NULL,
                            Class.hInstance, NULL);
    ok(Drain != NULL, "The drain task could not be created\n");
    if (Drain)
    {
        static const IID IidPropertyStore = { 0x886d8eeb, 0x8cf2, 0x4446,
                                              { 0x8d, 0x02, 0xcd, 0xba, 0x1d, 0xbd, 0xcf, 0x99 } };
        static const PROPERTYKEY KeyAppId = { { 0x9f4c2855, 0x9f79, 0x4b39,
                                                { 0xa8, 0xd0, 0xe1, 0xd4, 0x2d, 0xe1, 0xd5, 0xf3 } }, 5 };
        WCHAR AppId[] = L"LiberNT.Test.TaskDrain";
        IPropertyStore *Store = NULL;
        PROPVARIANT Value;

        /* Its own group, so the band asks this window and not a grouped sibling for the icon */
        if (SUCCEEDED(SHGetPropertyStoreForWindow(Drain, &IidPropertyStore, (void **)&Store)) && Store)
        {
            PropVariantInit(&Value);
            Value.vt = VT_LPWSTR;
            Value.pwszVal = AppId;
            Store->lpVtbl->SetValue(Store, &KeyAppId, &Value);
            Store->lpVtbl->Release(Store);
        }
        NotifyDrainTask(TaskSwitch, ShellHook, HSHELL_WINDOWCREATED, Drain);
        NotifyDrainTask(TaskSwitch, ShellHook, HSHELL_REDRAW, Drain);
    }
    return Drain;
}

static VOID
TestTaskbarDockSolid(HWND Tray, const MONITORINFO *Monitor, UINT Dpi)
{
    HWND Window, Notify = NULL, Host, Desk, Clock, Start, TaskSwitch = NULL;
    RECT Floating, Rect, Work, Content;
    SURFACE_INK Ink;
    LONG Screen = Monitor->rcMonitor.right - Monitor->rcMonitor.left, Bottom = Monitor->rcMonitor.bottom;
    UINT ShellHook = RegisterWindowMessageW(L"SHELLHOOK");
    BOOL Animate = SetPopupAnimations(FALSE);

    SetGlobalThemeValue(L"org.lnttest.docktray");
    SendMessageW(Tray, WM_THEMECHANGED, 0, 0);
    SendMessageW(Tray, WM_APP + 0x101, 0, 0);
    SendMessageW(Tray, WM_APP + 0x104, 0, 0);
    EnumChildWindows(Tray, FindTaskSwitch, (LPARAM)&TaskSwitch);
    Window = CreateWindowExW(0, L"STATIC", L"Dock touch", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 40,
                             Bottom - MulDiv(100, Dpi, 96) - 200, 300, 200, NULL, NULL, NULL, NULL);
    ok(Window != NULL, "The test window could not be created\n");
    SendMessageW(TaskSwitch, ShellHook, HSHELL_WINDOWCREATED, (LPARAM)Window);
    SendMessageW(Tray, WM_APP + 0x104, 0, 0);
    GetWindowRect(Tray, &Floating);
    Start = FindWindowExW(Tray, NULL, L"Button", NULL);
    ok(Floating.right - Floating.left < Screen && Bottom - Floating.bottom == MulDiv(8, Dpi, 96),
       "With no window in the band the dock is %ld,%ld-%ld,%ld instead of floating\n", Floating.left, Floating.top,
       Floating.right, Floating.bottom);
    SetWindowPos(Window, NULL, 40, Bottom - MulDiv(50, Dpi, 96) - 200, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    SendMessageW(Tray, WM_APP + 0x104, 0, 0);
    GetWindowRect(Tray, &Rect);
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &Work, 0);
    ok(Rect.left == Monitor->rcMonitor.left && Rect.right == Monitor->rcMonitor.right && Rect.bottom == Bottom &&
           Rect.bottom - Rect.top == MulDiv(60, Dpi, 96),
       "With a window in the taskbar band the taskbar is %ld,%ld-%ld,%ld instead of the spec's full-width 60 pixel plate\n",
       Rect.left, Rect.top, Rect.right, Rect.bottom);
    ok(Bottom - Work.bottom == MulDiv(60, Dpi, 96), "The solid taskbar reserves %ld pixels instead of 60\n",
       Bottom - Work.bottom);
    {
        BOOL Composited = FALSE;

        if (SUCCEEDED(DwmIsCompositionEnabled(&Composited)) && Composited)
            ok(GetPropW(Tray, DWM_PROP_CORNER_RADIUS) == NULL && !DockShadowAround(&Rect, MulDiv(4, Dpi, 96)),
               "The plate keeps the dock's rounded corners (%Iu) or its shadow\n",
               (size_t)GetPropW(Tray, DWM_PROP_CORNER_RADIUS));
    }
    GetWindowRect(Start, &Rect);
    Content.right = DockCellsRight(Tray, Dpi);
    ok(abs((Rect.left - Monitor->rcMonitor.left) - (Monitor->rcMonitor.right - Content.right)) <= 1 &&
           Bottom - Rect.bottom == (MulDiv(60, Dpi, 96) - MulDiv(48, Dpi, 96)) / 2,
       "The dock cells span %ld-%ld at bottom %ld instead of staying centred on the plate's 60 pixel row\n", Rect.left,
       Content.right, Bottom - Rect.bottom);
    EnumWindows(FindTrayNotify, (LPARAM)&Notify);
    Host = Notify ? GetAncestor(Notify, GA_ROOT) : NULL;
    ok(Notify && !IsChild(Tray, Notify), "The solid taskbar took the tray back\n");
    if (Notify)
    {
        GetWindowRect(Notify, &Rect);
        ok(Monitor->rcMonitor.right - Rect.right == MulDiv(12, Dpi, 96) + MulDiv(8, Dpi, 96) &&
               Bottom - Rect.bottom == MulDiv(6, Dpi, 96) + MulDiv(6, Dpi, 96),
           "The solid tray content ends %ld from the right and %ld from the bottom instead of the spec's 20 and 12\n",
           Monitor->rcMonitor.right - Rect.right, Bottom - Rect.bottom);
        Desk = FindWindowExW(Host, NULL, L"TrayShowDesktopButtonWClass", NULL);
        if (Desk && IsWindowVisible(Desk))
        {
            GetWindowRect(Desk, &Rect);
            ok(Rect.bottom == Bottom && Rect.bottom - Rect.top == MulDiv(60, Dpi, 96),
               "The solid show desktop strip is %ld pixels high instead of 60\n", Rect.bottom - Rect.top);
        }
        Clock = FindWindowExW(Notify, NULL, L"TrayClockWClass", NULL);
        ok(Clock && ReadSurfaceInk(Clock, MulDiv(8 + 16, Dpi, 96), &Ink) && Ink.LeftEdgeAlpha == 0,
           "The clock over the solid plate keeps the wallpaper text shadow (edge alpha %lu)\n", Ink.LeftEdgeAlpha);
    }
    {
        static const IID IidPropertyStore = { 0x886d8eeb, 0x8cf2, 0x4446, { 0x8d, 0x02, 0xcd, 0xba, 0x1d, 0xbd, 0xcf, 0x99 } };
        static const PROPERTYKEY KeyAppId = { { 0x9f4c2855, 0x9f79, 0x4b39, { 0xa8, 0xd0, 0xe1, 0xd4, 0x2d, 0xe1, 0xd5, 0xf3 } },
                                              5 };
        WCHAR AppId[] = L"LiberNT.Test.SolidPlateTask";
        IPropertyStore *Store = NULL;
        PROPVARIANT Value;
        HWND Second, Drain;
        RECT Band, Grown, Shrunk;

        /* The band eases to a new width: every read below waits for the queued notifications and ends the ease */
        Drain = CreateDrainTask(TaskSwitch, ShellHook);
        SendMessageW(Tray, WM_APP + 0x105, 1000, 0);
        GetWindowRect(TaskSwitch, &Band);
        Second = CreateWindowExW(0, L"STATIC", L"Dock task", WS_OVERLAPPEDWINDOW, 40, 40, 200, 100, NULL, NULL, NULL,
                                 NULL);
        ok(Second != NULL && SUCCEEDED(SHGetPropertyStoreForWindow(Second, &IidPropertyStore, (void **)&Store)) &&
               Store != NULL,
           "The task window or its property store could not be created\n");
        if (Store)
        {
            PropVariantInit(&Value);
            Value.vt = VT_LPWSTR;
            Value.pwszVal = AppId;
            ok(SUCCEEDED(Store->lpVtbl->SetValue(Store, &KeyAppId, &Value)), "The task window got no app id\n");
            Store->lpVtbl->Release(Store);
        }
        PostMessageW(TaskSwitch, ShellHook, HSHELL_WINDOWCREATED, (LPARAM)Second);
        NotifyDrainTask(TaskSwitch, ShellHook, HSHELL_REDRAW, Drain);
        SendMessageW(Tray, WM_APP + 0x105, 1000, 0);
        GetWindowRect(TaskSwitch, &Grown);

        GetWindowRect(Start, &Rect);
        Content.right = DockCellsRight(Tray, Dpi);
        ok(Grown.right - Grown.left > Band.right - Band.left &&
               abs((Rect.left - Monitor->rcMonitor.left) - (Monitor->rcMonitor.right - Content.right)) <= 1,
           "A task added on the solid plate left the task band %ld wide (was %ld) and the cells at %ld-%ld\n",
           Grown.right - Grown.left, Band.right - Band.left, Rect.left, Content.right);
        PostMessageW(TaskSwitch, ShellHook, HSHELL_WINDOWDESTROYED, (LPARAM)Second);
        NotifyDrainTask(TaskSwitch, ShellHook, HSHELL_REDRAW, Drain);
        DestroyWindow(Second);
        SendMessageW(Tray, WM_APP + 0x105, 1000, 0);
        GetWindowRect(TaskSwitch, &Shrunk);
        ok(Shrunk.right - Shrunk.left == Band.right - Band.left,
           "Closing the task on the solid plate left the task band %ld wide instead of %ld\n", Shrunk.right - Shrunk.left,
           Band.right - Band.left);
        PostMessageW(TaskSwitch, ShellHook, HSHELL_WINDOWDESTROYED, (LPARAM)Drain);
        DestroyWindow(Drain);
        UnregisterClassW(L"LntTaskDrain", GetModuleHandleW(NULL));
    }

    SetWindowPos(Window, NULL, 40, Bottom - MulDiv(100, Dpi, 96) - 200, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    SendMessageW(Tray, WM_APP + 0x104, 0, 0);
    GetWindowRect(Tray, &Rect);
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &Work, 0);
    ok(Rect.right - Rect.left < Screen && Bottom - Rect.bottom == MulDiv(8, Dpi, 96) &&
           Rect.bottom - Rect.top == MulDiv(60, Dpi, 96) && Bottom - Work.bottom == MulDiv(76, Dpi, 96),
       "Moving the window out of the band left the taskbar %ld,%ld-%ld,%ld reserving %ld pixels\n", Rect.left, Rect.top,
       Rect.right, Rect.bottom, Bottom - Work.bottom);
    if (Notify)
    {
        Clock = FindWindowExW(Notify, NULL, L"TrayClockWClass", NULL);
        ok(Clock && ReadSurfaceInk(Clock, MulDiv(8 + 16, Dpi, 96), &Ink) && Ink.ShadowPixels > 0,
           "The clock back over the wallpaper has no shadow\n");
    }

    ShowWindow(Window, SW_MAXIMIZE);
    {
        RECT Maximized;
        LONG Overhang;
        MSG Message;

        GetWindowRect(Window, &Maximized);
        Overhang = Maximized.bottom - (Bottom - MulDiv(76, Dpi, 96));
        SendMessageW(Tray, WM_APP + 0x104, 0, 0);
        while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
            DispatchMessageW(&Message);
        GetWindowRect(Window, &Maximized);
        ok(Maximized.bottom == Bottom - MulDiv(60, Dpi, 96) + Overhang && IsZoomed(Window),
           "The maximized window ends at %ld instead of %ld on the solid taskbar's larger work area\n", Maximized.bottom,
           Bottom - MulDiv(60, Dpi, 96) + Overhang);
    }
    {
        RECT Visible = { 0 };
        HWND Later;

        GetClientRect(Window, &Visible);
        MapWindowPoints(Window, NULL, (LPPOINT)&Visible, 2);
        ok(Visible.bottom == Bottom - MulDiv(60, Dpi, 96),
           "The window maximized before the solid switch ends its content at %ld instead of the plate top %ld\n",
           Visible.bottom, Bottom - MulDiv(60, Dpi, 96));
        Later = CreateWindowExW(0, L"STATIC", L"Dock later", WS_OVERLAPPEDWINDOW, 60, 60, 300, 200, NULL, NULL, NULL,
                                NULL);
        ShowWindow(Later, SW_MAXIMIZE);
        SendMessageW(Tray, WM_APP + 0x104, 0, 0);
        SetRectEmpty(&Visible);
        if (Later)
        {
            GetClientRect(Later, &Visible);
            MapWindowPoints(Later, NULL, (LPPOINT)&Visible, 2);
        }
        ok(Later && Visible.bottom == Bottom - MulDiv(60, Dpi, 96),
           "A window maximized over the solid plate ends its content at %ld instead of the plate top %ld\n",
           Visible.bottom, Bottom - MulDiv(60, Dpi, 96));
        if (Later)
            DestroyWindow(Later);
        SendMessageW(Tray, WM_APP + 0x104, 0, 0);
    }
    GetWindowRect(Tray, &Rect);
    ok(Rect.right - Rect.left == Screen && Rect.bottom == Bottom, "A maximized window left the dock floating\n");
    DestroyWindow(Window);
    SendMessageW(TaskSwitch, ShellHook, HSHELL_WINDOWDESTROYED, (LPARAM)Window);
    SendMessageW(Tray, WM_APP + 0x104, 0, 0);
    GetWindowRect(Tray, &Rect);
    ok(Rect.right - Rect.left < Screen && Bottom - Rect.bottom == MulDiv(8, Dpi, 96),
       "Closing the maximized window left the taskbar %ld,%ld-%ld,%ld\n", Rect.left, Rect.top, Rect.right, Rect.bottom);
    SetPopupAnimations(Animate);
}

typedef struct _DOCK_GLASS
{
    LONG Screen;
    HWND Plate;
    HWND Capsule;
} DOCK_GLASS;

static BOOL CALLBACK
FindDockGlass(HWND Window, LPARAM Param)
{
    DOCK_GLASS *Glass = (DOCK_GLASS *)Param;
    WCHAR Class[64];
    RECT Rect;

    if (GetClassNameW(Window, Class, _countof(Class)) && !lstrcmpW(Class, L"PlasmaTaskbarGlass") &&
        IsWindowVisible(Window) && GetWindowRect(Window, &Rect))
    {
        if (Rect.right - Rect.left == Glass->Screen)
            Glass->Plate = Window;
        else
            Glass->Capsule = Window;
    }
    return TRUE;
}

static double
SpecEaseOut(double x)
{
    double Low = 0.0, High = 1.0, t = 0.5;

    for (INT i = 0; i < 48; i++)
    {
        t = (Low + High) / 2.0;
        if (3.0 * (1.0 - t) * (1.0 - t) * t * 0.1 + 3.0 * (1.0 - t) * t * t * 0.2 + t * t * t < x)
            Low = t;
        else
            High = t;
    }
    t = (Low + High) / 2.0;
    return 3.0 * (1.0 - t) * (1.0 - t) * t * 0.9 + 3.0 * (1.0 - t) * t * t + t * t * t;
}

static ULONG
OpaqueBlackRows(HWND Window, PULONG LongestRun, PULONG BlackAlpha)
{
    BITMAPINFO Info = { { sizeof(BITMAPINFOHEADER) } };
    ULONG_PTR KeyProp = (ULONG_PTR)GetPropW(Window, DWM_PROP_BACKDROP_COLOR);
    ULONG Key = KeyProp ? (ULONG)(KeyProp - 1) : 0, Rows = 0;
    RECT Rect;
    PULONG Bits = NULL;
    HDC Memory = CreateCompatibleDC(NULL);
    HBITMAP Bitmap;
    HGDIOBJ Old;
    LONG Width, Height;

    *LongestRun = 0;
    *BlackAlpha = 0;
    GetWindowRect(Window, &Rect);
    Width = Rect.right - Rect.left;
    Height = Rect.bottom - Rect.top;
    Info.bmiHeader.biWidth = Width;
    Info.bmiHeader.biHeight = -Height;
    Info.bmiHeader.biPlanes = 1;
    Info.bmiHeader.biBitCount = 32;
    Info.bmiHeader.biCompression = BI_RGB;
    Bitmap = CreateDIBSection(Memory, &Info, DIB_RGB_COLORS, (PVOID *)&Bits, NULL, 0);
    if (Bitmap && Bits)
    {
        Old = SelectObject(Memory, Bitmap);
        if (PrintWindow(Window, Memory, PW_RENDERFULLCONTENT))
        {
            GdiFlush();
            for (LONG y = 0; y < Height; y++)
            {
                ULONG Run = 0, Longest = 0;

                for (LONG x = 0; x < Width; x++)
                {
                    ULONG Pixel = Bits[y * Width + x];

                    if ((Pixel & 0x00FFFFFF) == 0)
                        *BlackAlpha = max(*BlackAlpha, Pixel >> 24);
                    if ((Pixel & 0x00FFFFFF) == 0 && ((Pixel >> 24) >= 0xC0 || ((Pixel >> 24) == 0 && KeyProp && Key != 0)))
                        Longest = max(Longest, ++Run);
                    else
                        Run = 0;
                }
                *LongestRun = max(*LongestRun, Longest);
                Rows += Longest >= 16;
            }
        }
        SelectObject(Memory, Old);
        DeleteObject(Bitmap);
    }
    DeleteDC(Memory);
    return Rows;
}

static VOID
CheckDockFrames(HWND Tray, HWND Panel, const DOCK_GLASS *Glass, PCSTR Direction, UINT Progress)
{
    HWND Windows[4] = { Tray, Panel, Glass->Plate, Glass->Capsule };
    static const PCSTR Names[4] = { "dock", "tray panel", "plate", "capsule glass" };

    for (UINT i = 0; i < _countof(Windows); i++)
    {
        ULONG Longest, Rows, BlackAlpha;

        if (!Windows[i])
            continue;
        Rows = OpaqueBlackRows(Windows[i], &Longest, &BlackAlpha);
        ok(Rows < 8, "Going %s at t=%u.%03u the %s shows an opaque black box (%lu rows, run %lu)\n", Direction,
           Progress / 1000, Progress % 1000, Names[i], Rows, Longest);
        trace("Going %s at t=%u.%03u the %s: black pixel alpha up to 0x%02lx\n", Direction, Progress / 1000,
              Progress % 1000, Names[i], BlackAlpha);
    }
}

static VOID
CheckDockMotion(HWND Tray, HWND Panel, const MONITORINFO *Monitor, UINT Dpi, BOOL Solid, UINT Progress,
                HANDLE Glass, HANDLE Tint)
{
    PCSTR Direction = Solid ? "solid" : "floating";
    LONG Screen = Monitor->rcMonitor.right - Monitor->rcMonitor.left, Bottom = Monitor->rcMonitor.bottom;
    LONG Height = MulDiv(60, Dpi, 96), From = MulDiv(Solid ? 76 : 60, Dpi, 96), Target = MulDiv(Solid ? 60 : 76, Dpi, 96);
    LONG Box = MulDiv(48, Dpi, 96), PadY = MulDiv(6, Dpi, 96), Band, Top;
    double Level = Solid ? Progress / 1000.0 : 1.0 - Progress / 1000.0;
    DOCK_GLASS Found = { Screen, NULL, NULL };
    HWND Notify = NULL;
    RECT Rect, Plate, Capsule;
    BYTE PlateAlpha = 0, CapsuleAlpha = 0;
    DWORD Flags;

    ok(SendMessageW(Tray, WM_APP + 0x105, Progress, 0) != 0, "Going %s the dock took no animation progress %u\n",
       Direction, Progress);
    EnumWindows(FindDockGlass, (LPARAM)&Found);
    if (Panel)
        Notify = FindWindowExW(Panel, NULL, L"TrayNotifyWnd", NULL);
    CheckDockFrames(Tray, Panel, &Found, Direction, Progress);
    GetWindowRect(Tray, &Rect);
    if (Progress >= 1000)
    {
        ok(!Found.Plate && !Found.Capsule, "Going %s the cross-fade windows stay shown after the animation\n", Direction);
        ok(GetPropW(Tray, DWM_PROP_BACKDROP_GLASS) == Glass, "Going %s the dock does not get its glass back\n",
           Direction);
        if (Solid)
            ok(Rect.left == Monitor->rcMonitor.left && Rect.right == Monitor->rcMonitor.right &&
                   Rect.bottom == Bottom && Rect.bottom - Rect.top == Height,
               "The settled solid taskbar is %ld,%ld-%ld,%ld\n", Rect.left, Rect.top, Rect.right, Rect.bottom);
        else
            ok(Rect.right - Rect.left < Screen && Bottom - Rect.bottom == MulDiv(8, Dpi, 96) &&
                   Rect.bottom - Rect.top == Height,
               "The settled floating dock is %ld,%ld-%ld,%ld\n", Rect.left, Rect.top, Rect.right, Rect.bottom);
        return;
    }
    Band = From + (LONG)floor((Target - From) * SpecEaseOut(Progress / 1000.0) + 0.5);
    ok(Rect.right - Rect.left < Screen && Rect.bottom - Rect.top == Height && Bottom - Rect.bottom == (Band - Height) / 2,
       "Going %s at t=%u.%03u the dock is %ld,%ld-%ld,%ld instead of a capsule %ld above the bottom\n", Direction,
       Progress / 1000, Progress % 1000, Rect.left, Rect.top, Rect.right, Rect.bottom, (Band - Height) / 2);
    ok(GetPropW(Tray, DWM_PROP_BACKDROP_GLASS) == (HANDLE)(ULONG_PTR)DWM_BACKDROP_GLASS(0, 100) &&
           GetPropW(Tray, DWM_PROP_BACKDROP_COLOR) == Tint,
       "Going %s the dock keeps its own glass instead of letting the cross-fade windows show\n", Direction);
    ok(Found.Plate && Found.Capsule, "Going %s at t=%u.%03u the plate (%p) or capsule glass (%p) is missing\n",
       Direction, Progress / 1000, Progress % 1000, Found.Plate, Found.Capsule);
    if (Found.Plate && Found.Capsule)
    {
        GetWindowRect(Found.Plate, &Plate);
        GetWindowRect(Found.Capsule, &Capsule);
        ok(Plate.left == Monitor->rcMonitor.left && Plate.bottom == Bottom && Plate.bottom - Plate.top == Band,
           "Going %s at t=%u.%03u the plate is %ld,%ld-%ld,%ld instead of %ld pixels high\n", Direction,
           Progress / 1000, Progress % 1000, Plate.left, Plate.top, Plate.right, Plate.bottom, Band);
        ok(EqualRect(&Capsule, &Rect), "Going %s the capsule glass is %ld,%ld-%ld,%ld, not under the dock\n",
           Direction, Capsule.left, Capsule.top, Capsule.right, Capsule.bottom);
        ok(GetPropW(Found.Plate, DWM_PROP_BACKDROP_GLASS) == Glass &&
               GetPropW(Found.Capsule, DWM_PROP_BACKDROP_GLASS) == Glass,
           "Going %s the cross-fade windows do not carry the panel's theme glass\n", Direction);
        ok(GetLayeredWindowAttributes(Found.Plate, NULL, &PlateAlpha, &Flags) &&
               GetLayeredWindowAttributes(Found.Capsule, NULL, &CapsuleAlpha, &Flags),
           "The cross-fade alphas could not be read, error %lu\n", GetLastError());
        ok(fabs(PlateAlpha - 255.0 * Level) <= 1.0 && PlateAlpha + CapsuleAlpha == 255,
           "Going %s at t=%u.%03u the plate is at alpha %u and the capsule glass at %u instead of a linear %.1f\n",
           Direction, Progress / 1000, Progress % 1000, PlateAlpha, CapsuleAlpha, 255.0 * Level);
    }
    if (Notify)
    {
        GetWindowRect(Notify, &Rect);
        Top = (Band - Box) / 2;
        ok(Bottom - Rect.bottom == Band - Top - Box + PadY,
           "Going %s at t=%u.%03u the tray content ends %ld above the bottom instead of %ld\n", Direction,
           Progress / 1000, Progress % 1000, Bottom - Rect.bottom, Band - Top - Box + PadY);
    }
}

static BOOL
IsCompositionHeld(VOID)
{
    return GetPropW(GetDesktopWindow(), DWM_PROP_COMPOSITION_HOLD) != NULL ||
           GetPropW(GetDesktopWindow(), DWM_PROP_SHELL_HOLD) != NULL;
}

static VOID
TestTaskbarDockStepHold(HWND Tray, HWND Panel, HWND Window, const MONITORINFO *Monitor, UINT Dpi)
{
    HMODULE Hold = LoadLibraryW(L"lnttheme_hold.dll");
    HOOKPROC RecordProc = Hold ? (HOOKPROC)GetProcAddress(Hold, "RecordEventHook") : NULL;
    HANDLE Mapping = CreateFileMappingW(INVALID_HANDLE_VALUE, NULL, PAGE_READWRITE, 0, sizeof(LNT_TEST_EVENTS),
                                        LNT_TEST_EVENT_MAPPING);
    LNT_TEST_EVENTS *Events = Mapping ? MapViewOfFile(Mapping, FILE_MAP_WRITE, 0, 0, sizeof(*Events)) : NULL;
    LONG Bottom = Monitor->rcMonitor.bottom, Moves = 0, Unheld = 0;
    HHOOK Hook = NULL;

    ok(RecordProc && Events, "The message recorder of lnttheme_hold.dll could not be set up\n");
    SetWindowPos(Window, NULL, 40, Bottom - MulDiv(50, Dpi, 96) - 200, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    SendMessageW(Tray, WM_APP + 0x104, 0, 0);
    ok(SendMessageW(Tray, WM_APP + 0x105, 250, 0) != 0, "The switch to solid took no animation progress\n");
    if (RecordProc && Events)
    {
        Events->Count = 0;
        SetPropW(Tray, LNT_TEST_EVENT_PROP, (HANDLE)1);
        if (Panel)
            SetPropW(Panel, LNT_TEST_EVENT_PROP, (HANDLE)4);
        Hook = SetWindowsHookExW(WH_CALLWNDPROCRET, RecordProc, Hold, GetWindowThreadProcessId(Tray, NULL));
        ok(Hook != NULL, "The message recorder could not be hooked, error %lu\n", GetLastError());
    }
    if (Hook)
    {
        ok(SendMessageW(Tray, WM_APP + 0x105, 500, 0) != 0, "The switch to solid took no second step\n");
        UnhookWindowsHookEx(Hook);
        for (LONG i = 0; i < min(Events->Count, LNT_TEST_EVENT_MAX); i++)
        {
            if (Events->Events[i].Message != WM_WINDOWPOSCHANGED)
                continue;
            Moves++;
            Unheld += !Events->Events[i].Held;
        }
        ok(Moves > 0 && Unheld == 0,
           "An animation step of the dock moved its windows %ld times, %ld of them while the compositor could show "
           "them unpainted\n", Moves, Unheld);
        if (Panel && Panel != Tray)
        {
            RECT Final = { 0 };
            LONG Stale = 0;

            GetWindowRgnBox(Panel, &Final);
            for (LONG i = 0; i < min(Events->Count, LNT_TEST_EVENT_MAX); i++)
            {
                const LNT_TEST_EVENT *Event = &Events->Events[i];

                if (Event->Tag == 4 && !Event->Child && Event->Message == WM_WINDOWPOSCHANGED &&
                    !EqualRect(&Event->Region, &Final))
                    Stale++;
            }
            ok(Stale == 0,
               "An animation step resized the tray panel %ld times before giving it its region %ld,%ld-%ld,%ld, so a "
               "frame shows the panel outside its shape\n", Stale, Final.left, Final.top, Final.right, Final.bottom);
        }
        ok(!IsCompositionHeld(),
           "An animation step of the dock left the composition held\n");
        SendMessageW(Tray, WM_APP + 0x105, 1000, 0);
        SetWindowPos(Window, NULL, 40, Bottom - MulDiv(100, Dpi, 96) - 200, 0, 0,
                     SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
        Events->Count = 0;
        Moves = Unheld = 0;
        Hook = SetWindowsHookExW(WH_CALLWNDPROCRET, RecordProc, Hold, GetWindowThreadProcessId(Tray, NULL));
        ok(Hook != NULL, "The message recorder could not be hooked again, error %lu\n", GetLastError());
        if (Hook)
        {
            SendMessageW(Tray, WM_APP + 0x104, 0, 0);
            UnhookWindowsHookEx(Hook);
            for (LONG i = 0; i < min(Events->Count, LNT_TEST_EVENT_MAX); i++)
            {
                if (Events->Events[i].Message != WM_WINDOWPOSCHANGED)
                    continue;
                Moves++;
                Unheld += !Events->Events[i].Held;
            }
            ok(Moves > 0 && Unheld == 0,
               "Switching the dock back to floating moved its windows %ld times, %ld of them while the compositor "
               "could show them half switched\n", Moves, Unheld);
        }
        {
            HDC Screen;
            COLORREF Solid, Start;
            POINT Probe = { Monitor->rcMonitor.left + MulDiv(20, Dpi, 96), Bottom - MulDiv(10, Dpi, 96) };

            SendMessageW(Tray, WM_APP + 0x105, 1000, 0);
            SetWindowPos(Window, NULL, 40, Bottom - MulDiv(50, Dpi, 96) - 200, 0, 0,
                         SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
            SendMessageW(Tray, WM_APP + 0x104, 0, 0);
            SendMessageW(Tray, WM_APP + 0x105, 1000, 0);
            DwmFlush();
            DwmFlush();
            Screen = GetDC(NULL);
            Solid = GetPixel(Screen, Probe.x, Probe.y);
            ReleaseDC(NULL, Screen);
            SetWindowPos(Window, NULL, 40, Bottom - MulDiv(100, Dpi, 96) - 200, 0, 0,
                         SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
            SendMessageW(Tray, WM_APP + 0x104, 0, 0);
            DwmFlush();
            DwmFlush();
            Screen = GetDC(NULL);
            Start = GetPixel(Screen, Probe.x, Probe.y);
            ReleaseDC(NULL, Screen);
            ok(abs(GetRValue(Start) - GetRValue(Solid)) + abs(GetGValue(Start) - GetGValue(Solid)) +
                   abs(GetBValue(Start) - GetBValue(Solid)) <= 12,
               "The first frame of the switch to floating shows 0x%06lx beside the dock instead of the solid bar's "
               "0x%06lx\n", Start, Solid);
        }
    }
    RemovePropW(Tray, LNT_TEST_EVENT_PROP);
    if (Panel)
        RemovePropW(Panel, LNT_TEST_EVENT_PROP);
    SetWindowPos(Window, NULL, 40, Bottom - MulDiv(100, Dpi, 96) - 200, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    SendMessageW(Tray, WM_APP + 0x104, 0, 0);
    SendMessageW(Tray, WM_APP + 0x105, 1000, 0);
    if (Events)
        UnmapViewOfFile(Events);
    if (Mapping)
        CloseHandle(Mapping);
    if (Hold)
        FreeLibrary(Hold);
}

static VOID
TestTaskbarDockFloatSettle(HWND Tray, HWND Window, const MONITORINFO *Monitor, UINT Dpi)
{
    HMODULE Hold = LoadLibraryW(L"lnttheme_hold.dll");
    HOOKPROC RecordProc = Hold ? (HOOKPROC)GetProcAddress(Hold, "RecordEventHook") : NULL;
    HANDLE Mapping = CreateFileMappingW(INVALID_HANDLE_VALUE, NULL, PAGE_READWRITE, 0, sizeof(LNT_TEST_EVENTS),
                                        LNT_TEST_EVENT_MAPPING);
    LNT_TEST_EVENTS *Events = Mapping ? MapViewOfFile(Mapping, FILE_MAP_WRITE, 0, 0, sizeof(*Events)) : NULL;
    LONG Bottom = Monitor->rcMonitor.bottom, Resized = -1, Hidden = -1;
    DOCK_GLASS Found = { Monitor->rcMonitor.right - Monitor->rcMonitor.left, NULL, NULL };
    HHOOK Hook = NULL;

    ok(RecordProc && Events, "The message recorder of lnttheme_hold.dll could not be set up\n");
    SetWindowPos(Window, NULL, 40, Bottom - MulDiv(50, Dpi, 96) - 200, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    SendMessageW(Tray, WM_APP + 0x104, 0, 0);
    SendMessageW(Tray, WM_APP + 0x105, 1000, 0);
    SetWindowPos(Window, NULL, 40, Bottom - MulDiv(100, Dpi, 96) - 200, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    SendMessageW(Tray, WM_APP + 0x104, 0, 0);
    ok(SendMessageW(Tray, WM_APP + 0x105, 750, 0) != 0, "The switch to floating took no animation progress\n");
    EnumWindows(FindDockGlass, (LPARAM)&Found);
    ok(Found.Plate != NULL && Found.Capsule != NULL, "The switch to floating shows no plate (%p) or capsule glass (%p)\n",
       Found.Plate, Found.Capsule);
    if (RecordProc && Events && Found.Plate && Found.Capsule)
    {
        Events->Count = 0;
        SetPropW(Tray, LNT_TEST_EVENT_PROP, (HANDLE)1);
        SetPropW(Found.Plate, LNT_TEST_EVENT_PROP, (HANDLE)2);
        SetPropW(Found.Capsule, LNT_TEST_EVENT_PROP, (HANDLE)3);
        Hook = SetWindowsHookExW(WH_CALLWNDPROCRET, RecordProc, Hold, GetWindowThreadProcessId(Tray, NULL));
        ok(Hook != NULL, "The message recorder could not be hooked, error %lu\n", GetLastError());
    }
    if (Hook)
    {
        ok(SendMessageW(Tray, WM_APP + 0x105, 1000, 0) != 0, "The switch to floating did not settle\n");
        UnhookWindowsHookEx(Hook);
        for (LONG i = 0; i < min(Events->Count, LNT_TEST_EVENT_MAX); i++)
        {
            const LNT_TEST_EVENT *Event = &Events->Events[i];

            if (Event->Tag == 1 && !Event->Child && Event->Message == WM_SIZE && Resized < 0)
                Resized = i;
            if (Event->Tag >= 2 && !Event->Child && Event->Message == WM_WINDOWPOSCHANGED && !Event->Visible &&
                Hidden < 0)
                Hidden = i;
            if (Event->Tag && !Event->Child && Event->Message == WM_WINDOWPOSCHANGED)
                ok(Event->Held, "Settling the switch to floating moved window %lu at message %ld while the compositor "
                   "could show it half settled\n", Event->Tag, i);
        }
        ok(Hidden >= 0, "Settling the switch to floating never hid the cross-fade glass\n");
        ok(!IsCompositionHeld(),
           "Settling the switch to floating left the composition held\n");
        {
            HWND Notify = FindWindowExW(NULL, NULL, L"Shell_TrayWnd", NULL), Panel = NULL, Scrim;
            RECT Pending;

            Notify = FindWindowExW(Tray, NULL, L"TrayNotifyWnd", NULL);
            if (!Notify)
            {
                HWND Candidate = NULL;

                while ((Candidate = FindWindowExW(NULL, Candidate, NULL, NULL)) != NULL && !Notify)
                {
                    if (GetWindowThreadProcessId(Candidate, NULL) == GetWindowThreadProcessId(Tray, NULL))
                        Notify = FindWindowExW(Candidate, NULL, L"TrayNotifyWnd", NULL);
                }
            }
            Panel = Notify ? GetAncestor(Notify, GA_ROOT) : NULL;
            Scrim = FindWindowW(L"PlasmaTaskbarScrim", NULL);
            ok(!GetUpdateRect(Tray, &Pending, FALSE),
               "Settling the switch to floating left the taskbar to repaint later at %ld,%ld-%ld,%ld\n", Pending.left,
               Pending.top, Pending.right, Pending.bottom);
            ok(!Panel || Panel == Tray || !GetUpdateRect(Panel, &Pending, FALSE),
               "Settling the switch to floating left the tray panel to repaint later at %ld,%ld-%ld,%ld\n",
               Pending.left, Pending.top, Pending.right, Pending.bottom);
            ok(!Notify || !GetUpdateRect(Notify, &Pending, FALSE),
               "Settling the switch to floating left the tray icons to repaint later at %ld,%ld-%ld,%ld\n",
               Pending.left, Pending.top, Pending.right, Pending.bottom);
            ok(Scrim && IsWindowVisible(Scrim), "Settling the switch to floating leaves no scrim shown\n");
        }
        trace("Floating settle: taskbar resized at %ld, cross-fade hidden at %ld of %ld\n", Resized, Hidden,
              Events->Count);
    }
    RemovePropW(Tray, LNT_TEST_EVENT_PROP);
    if (Found.Plate)
        RemovePropW(Found.Plate, LNT_TEST_EVENT_PROP);
    if (Found.Capsule)
        RemovePropW(Found.Capsule, LNT_TEST_EVENT_PROP);
    if (Events)
        UnmapViewOfFile(Events);
    if (Mapping)
        CloseHandle(Mapping);
    if (Hold)
        FreeLibrary(Hold);
}

static VOID
TestTaskbarDockSettleGap(HWND Tray, HWND Window, const MONITORINFO *Monitor, UINT Dpi)
{
    HMODULE Hold = LoadLibraryW(L"lnttheme_hold.dll");
    HOOKPROC RecordProc = Hold ? (HOOKPROC)GetProcAddress(Hold, "RecordEventHook") : NULL;
    HANDLE Mapping = CreateFileMappingW(INVALID_HANDLE_VALUE, NULL, PAGE_READWRITE, 0, sizeof(LNT_TEST_EVENTS),
                                        LNT_TEST_EVENT_MAPPING);
    LNT_TEST_EVENTS *Events = Mapping ? MapViewOfFile(Mapping, FILE_MAP_WRITE, 0, 0, sizeof(*Events)) : NULL;
    LONG Bottom = Monitor->rcMonitor.bottom, Resized = -1, Painted = -1, Hidden = -1;
    DOCK_GLASS Found = { Monitor->rcMonitor.right - Monitor->rcMonitor.left, NULL, NULL };
    HHOOK Hook = NULL;

    ok(RecordProc && Events, "The message recorder of lnttheme_hold.dll could not be set up\n");
    SetWindowPos(Window, NULL, 40, Bottom - MulDiv(50, Dpi, 96) - 200, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    SendMessageW(Tray, WM_APP + 0x104, 0, 0);
    ok(SendMessageW(Tray, WM_APP + 0x105, 750, 0) != 0, "The switch to solid took no animation progress\n");
    EnumWindows(FindDockGlass, (LPARAM)&Found);
    ok(Found.Plate != NULL, "The switch to solid shows no plate glass\n");
    if (RecordProc && Events && Found.Plate)
    {
        Events->Count = 0;
        SetPropW(Tray, LNT_TEST_EVENT_PROP, (HANDLE)1);
        SetPropW(Found.Plate, LNT_TEST_EVENT_PROP, (HANDLE)2);
        Hook = SetWindowsHookExW(WH_CALLWNDPROCRET, RecordProc, Hold, GetWindowThreadProcessId(Tray, NULL));
        ok(Hook != NULL, "The message recorder could not be hooked, error %lu\n", GetLastError());
    }
    if (Hook)
    {
        ok(SendMessageW(Tray, WM_APP + 0x105, 1000, 0) != 0, "The switch to solid did not settle\n");
        UnhookWindowsHookEx(Hook);
        for (LONG i = 0; i < min(Events->Count, LNT_TEST_EVENT_MAX); i++)
        {
            const LNT_TEST_EVENT *Event = &Events->Events[i];

            if (Event->Tag == 1 && !Event->Child && Event->Message == WM_SIZE)
                Resized = i;
            else if (Event->Tag == 1 && Event->Child && Event->Message == WM_PAINT && Resized >= 0 && Painted < Resized)
                Painted = i;
            else if (Event->Tag == 2 && !Event->Child && Event->Message == WM_WINDOWPOSCHANGED && !Event->Visible &&
                     Hidden < 0)
                Hidden = i;
        }
        ok(Resized >= 0 && Hidden >= 0 && Painted > Resized && Painted < Hidden,
           "Settling the switch to solid resized the taskbar at message %ld, hid the plate glass at %ld and painted the "
           "taskbar's controls at %ld, so a frame shows the unpainted taskbar without its plate\n", Resized, Hidden,
           Painted);
    }
    RemovePropW(Tray, LNT_TEST_EVENT_PROP);
    if (Found.Plate)
        RemovePropW(Found.Plate, LNT_TEST_EVENT_PROP);
    SetWindowPos(Window, NULL, 40, Bottom - MulDiv(100, Dpi, 96) - 200, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    SendMessageW(Tray, WM_APP + 0x104, 0, 0);
    SendMessageW(Tray, WM_APP + 0x105, 1000, 0);
    if (Events)
        UnmapViewOfFile(Events);
    if (Mapping)
        CloseHandle(Mapping);
    if (Hold)
        FreeLibrary(Hold);
}

static VOID
SetDockWallpaper(HWND Tray, PCWSTR Temp, COLORREF Color)
{
    WCHAR Path[MAX_PATH];

    wsprintfW(Path, L"%slntdock%06lx.bmp", Temp, (ULONG)Color);
    ok(WriteSolidWallpaper(Path, Color) && SystemParametersInfoW(SPI_SETDESKWALLPAPER, 0, Path, SPIF_UPDATEINIFILE),
       "The 0x%06lx wallpaper could not be set\n", (ULONG)Color);
    SendMessageW(Tray, WM_SETTINGCHANGE, SPI_SETDESKWALLPAPER, 0);
}

static VOID
CheckDockGlassTint(HWND Tray, PCSTR Scene, COLORREF Tint, ULONG Alpha, ULONG_PTR Key)
{
    ULONG_PTR Colorization = (ULONG_PTR)GetPropW(Tray, DWM_PROP_BACKDROP_COLORIZATION) - 1;
    ULONG_PTR Opacity = (ULONG_PTR)GetPropW(Tray, DWM_PROP_BACKDROP_OPACITY) - 1;

    ok(Colorization == Tint && Opacity == Alpha && (ULONG_PTR)GetPropW(Tray, DWM_PROP_BACKDROP_COLOR) == Key,
       "%s the dock glass tints 0x%06Ix at opacity %Iu over key 0x%06Ix instead of 0x%06lx at %lu over 0x%06Ix\n",
       Scene, (size_t)Colorization, (size_t)Opacity, (size_t)GetPropW(Tray, DWM_PROP_BACKDROP_COLOR) - 1, (ULONG)Tint, Alpha,
       (size_t)Key - 1);
}

static VOID
TestTaskbarDockAdaptive(HWND Tray)
{
    static const char Adaptive[] = "[BlurBehindEffect]\nenabled=true\n\n[LiberNT:Glass]\nsaturation=1.7\n"
                                   "widgets/panel-background=40\ntint-l0=0.5\ntint-l1=1\ntint-a0=0.4\ntint-a1=0.8\n"
                                   "tint-chroma=0\ntint-hue=0\n";
    HMODULE Hold = LoadLibraryW(L"lnttheme_hold.dll");
    HOOKPROC HoldProc = Hold ? (HOOKPROC)GetProcAddress(Hold, "HoldMessagesHook") : NULL;
    WCHAR Settings[MAX_PATH], Saved[MAX_PATH] = L"", Temp[MAX_PATH], Path[MAX_PATH];
    BOOL Animate = TRUE, Still = FALSE, Composited = FALSE;
    ULONG_PTR Key;
    HHOOK Hook = NULL;

    if (FAILED(DwmIsCompositionEnabled(&Composited)) || !Composited)
    {
        skip("The adaptive dock glass needs desktop composition\n");
        return;
    }
    ExpandEnvironmentStringsW(L"%LOCALAPPDATA%\\KDE\\plasma\\desktoptheme\\lnttest\\plasmarc", Settings,
                              _countof(Settings));
    GetTempPathW(_countof(Temp), Temp);
    SystemParametersInfoW(SPI_GETDESKWALLPAPER, _countof(Saved), Saved, 0);
    SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &Animate, 0);
    SystemParametersInfoW(SPI_SETCLIENTAREAANIMATION, 0, (PVOID)(ULONG_PTR)Still, 0);
    ok(WriteFile2(Settings, Adaptive, sizeof(Adaptive) - 1), "The adaptive style settings could not be written\n");
    SetDockWallpaper(Tray, Temp, RGB(0, 0, 0));
    SendMessageW(Tray, WM_THEMECHANGED, 0, 0);
    Key = (ULONG_PTR)GetPropW(Tray, DWM_PROP_BACKDROP_COLOR);
    ok(Key != 0, "The floating dock has no glass key\n");
    CheckDockGlassTint(Tray, "Over a black wallpaper", RGB(99, 99, 99), 102, Key);
    SetDockWallpaper(Tray, Temp, RGB(128, 128, 128));
    CheckDockGlassTint(Tray, "Over a mid grey wallpaper", RGB(174, 174, 174), 153, Key);
    SetDockWallpaper(Tray, Temp, RGB(255, 255, 255));
    CheckDockGlassTint(Tray, "Over a white wallpaper", RGB(255, 255, 255), 204, Key);

    SystemParametersInfoW(SPI_SETCLIENTAREAANIMATION, 0, (PVOID)(ULONG_PTR)TRUE, 0);
    if (HoldProc)
    {
        SetPropW(Tray, L"LiberNT.Test.HoldTimers", (HANDLE)1);
        Hook = SetWindowsHookExW(WH_GETMESSAGE, HoldProc, Hold, GetWindowThreadProcessId(Tray, NULL));
    }
    ok(Hook != NULL, "The dock timers could not be held, error %lu\n", GetLastError());
    if (Hook)
    {
        SetDockWallpaper(Tray, Temp, RGB(0, 0, 0));
        CheckDockGlassTint(Tray, "Right after the wallpaper turned black", RGB(255, 255, 255), 204, Key);
        ok(SendMessageW(Tray, WM_APP + 0x107, 500, 0) != 0, "The dock glass started no transition\n");
        CheckDockGlassTint(Tray, "Halfway through the 420 ms transition", RGB(174, 174, 174), 153, Key);
        ok(SendMessageW(Tray, WM_APP + 0x107, 1000, 0) != 0, "The dock glass transition ended early\n");
        CheckDockGlassTint(Tray, "At the end of the transition", RGB(99, 99, 99), 102, Key);
        ok(SendMessageW(Tray, WM_APP + 0x107, 500, 0) == 0, "The settled dock glass still takes transition steps\n");
        UnhookWindowsHookEx(Hook);
    }
    RemovePropW(Tray, L"LiberNT.Test.HoldTimers");
    if (Hold)
        FreeLibrary(Hold);

    SystemParametersInfoW(SPI_SETCLIENTAREAANIMATION, 0, (PVOID)(ULONG_PTR)Animate, 0);
    SystemParametersInfoW(SPI_SETDESKWALLPAPER, 0, Saved, SPIF_UPDATEINIFILE);
    WriteFile2(Settings, TaskbarGlassSettings, sizeof(TaskbarGlassSettings) - 1);
    SendMessageW(Tray, WM_THEMECHANGED, 0, 0);
    SendMessageW(Tray, WM_SETTINGCHANGE, SPI_SETDESKWALLPAPER, 0);
    for (UINT i = 0; i < 3; i++)
    {
        static const COLORREF Colors[3] = { RGB(0, 0, 0), RGB(128, 128, 128), RGB(255, 255, 255) };

        wsprintfW(Path, L"%slntdock%06lx.bmp", Temp, (ULONG)Colors[i]);
        DeleteFileW(Path);
    }
}

static VOID
MoveDockWindow(HWND Tray, HWND Window, LONG Bottom, LONG Distance)
{
    SetWindowPos(Window, NULL, 40, Bottom - Distance - 200, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    SendMessageW(Tray, WM_APP + 0x104, 0, 0);
}

static VOID
TestTaskbarDockStepCost(HWND Tray, HWND Panel, HWND Window, const MONITORINFO *Monitor, UINT Dpi)
{
    HMODULE Hold = LoadLibraryW(L"lnttheme_hold.dll");
    HOOKPROC RecordProc = Hold ? (HOOKPROC)GetProcAddress(Hold, "RecordEventHook") : NULL;
    HOOKPROC HoldProc = Hold ? (HOOKPROC)GetProcAddress(Hold, "HoldMessagesHook") : NULL;
    HANDLE Mapping = CreateFileMappingW(INVALID_HANDLE_VALUE, NULL, PAGE_READWRITE, 0, sizeof(LNT_TEST_EVENTS),
                                        LNT_TEST_EVENT_MAPPING);
    LNT_TEST_EVENTS *Events = Mapping ? MapViewOfFile(Mapping, FILE_MAP_WRITE, 0, 0, sizeof(*Events)) : NULL;
    DWORD Thread = GetWindowThreadProcessId(Tray, NULL);
    LONG Bottom = Monitor->rcMonitor.bottom, Solid = MulDiv(50, Dpi, 96), Floating = MulDiv(100, Dpi, 96);
    HHOOK Hook;

    ok(RecordProc && HoldProc && Events && Panel, "The message recorder could not be set up\n");
    if (!RecordProc || !HoldProc || !Events || !Panel)
        goto Done;

    for (UINT Direction = 0; Direction < 2; Direction++)
    {
        PCSTR Name = Direction ? "floating" : "solid";
        LONG Moves = 0, Sizes = 0, Paints = 0, Changes = 0;

        MoveDockWindow(Tray, Window, Bottom, Direction ? Floating : Solid);
        ok(SendMessageW(Tray, WM_APP + 0x105, 20, 0) != 0, "The switch to %s took no animation progress\n", Name);
        SetPropW(Tray, LNT_TEST_EVENT_PROP, (HANDLE)1);
        SetPropW(Panel, LNT_TEST_EVENT_PROP, (HANDLE)4);
        Events->Count = 0;
        Hook = SetWindowsHookExW(WH_CALLWNDPROCRET, RecordProc, Hold, Thread);
        ok(Hook != NULL, "The message recorder could not be hooked, error %lu\n", GetLastError());
        SendMessageW(Tray, WM_APP + 0x105, 200, 0);
        UnhookWindowsHookEx(Hook);
        for (LONG i = 0; i < min(Events->Count, LNT_TEST_EVENT_MAX); i++)
        {
            const LNT_TEST_EVENT *Event = &Events->Events[i];

            Moves += Event->Tag == 4 && !Event->Child && Event->Message == WM_WINDOWPOSCHANGED;
            Sizes += Event->Message == WM_SIZE;
            Paints += Event->Message == WM_PAINT || Event->Message == WM_ERASEBKGND;
        }
        ok(Moves == 1 && Sizes == 0 && Paints == 0,
           "A step of the switch to %s moved the tray panel %ld times, resized %ld windows and painted %ld times instead "
           "of only moving it\n", Name, Moves, Sizes, Paints);

        Events->Count = 0;
        Hook = SetWindowsHookExW(WH_CALLWNDPROCRET, RecordProc, Hold, Thread);
        ok(Hook != NULL, "The message recorder could not be hooked, error %lu\n", GetLastError());
        SendMessageW(Tray, WM_APP + 0x105, 1000, 0);
        UnhookWindowsHookEx(Hook);
        for (LONG i = 0; i < min(Events->Count, LNT_TEST_EVENT_MAX); i++)
            Changes += Events->Events[i].Tag == 4 && !Events->Events[i].Child &&
                       Events->Events[i].Message == WM_WINDOWPOSCHANGED;
        ok(Changes > 0 && Changes <= 2,
           "The last step of the switch to %s changed the tray panel %ld times instead of setting its region and size "
           "once\n", Name, Changes);
        RemovePropW(Tray, LNT_TEST_EVENT_PROP);
        RemovePropW(Panel, LNT_TEST_EVENT_PROP);
    }

    /* The time the switch itself takes must not be taken from the animation */
    Hook = SetWindowsHookExW(WH_GETMESSAGE, HoldProc, Hold, Thread);
    ok(Hook != NULL, "The timers could not be held, error %lu\n", GetLastError());
    if (Hook)
    {
        DOCK_GLASS Found = { Monitor->rcMonitor.right - Monitor->rcMonitor.left, NULL, NULL };
        BYTE Plate = 255;
        DWORD Flags;
        ULONGLONG Tick;

        SetPropW(Tray, L"LiberNT.Test.HoldTimers", (HANDLE)1);
        SendMessageW(Tray, WM_APP + 0x106, FALSE, 0);
        MoveDockWindow(Tray, Window, Bottom, Solid);
        for (Tick = GetTickCount64(); GetTickCount64() == Tick;)
            ;
        SendMessageW(Tray, WM_TIMER, 3, 0);
        EnumWindows(FindDockGlass, (LPARAM)&Found);
        ok(Found.Plate && GetLayeredWindowAttributes(Found.Plate, NULL, &Plate, &Flags) && Plate == 0,
           "The first step after the switch shows the bar (%p) at alpha %u: the animation ran before its first frame\n",
           Found.Plate, Plate);
        SendMessageW(Tray, WM_APP + 0x106, TRUE, 0);
        SendMessageW(Tray, WM_APP + 0x105, 1000, 0);
        RemovePropW(Tray, L"LiberNT.Test.HoldTimers");
        UnhookWindowsHookEx(Hook);
    }

Done:
    if (Events)
        UnmapViewOfFile(Events);
    if (Mapping)
        CloseHandle(Mapping);
    if (Hold)
        FreeLibrary(Hold);
}

static VOID
TestTaskbarDockMotion(HWND Tray, const MONITORINFO *Monitor, UINT Dpi)
{
    static const UINT Steps[] = { 0, 250, 500, 750, 1000 };
    HWND Window, Notify = NULL, Panel = NULL, TaskSwitch = NULL;
    LONG Bottom = Monitor->rcMonitor.bottom;
    UINT ShellHook = RegisterWindowMessageW(L"SHELLHOOK");
    HANDLE Glass, Tint;
    BOOL Composited = FALSE;

    if (FAILED(DwmIsCompositionEnabled(&Composited)) || !Composited)
    {
        skip("The cross-fade needs desktop composition\n");
        return;
    }
    SetGlobalThemeValue(L"org.lnttest.docktray");
    SendMessageW(Tray, WM_THEMECHANGED, 0, 0);
    SendMessageW(Tray, WM_APP + 0x101, 0, 0);
    SendMessageW(Tray, WM_APP + 0x104, 0, 0);
    EnumChildWindows(Tray, FindTaskSwitch, (LPARAM)&TaskSwitch);
    EnumWindows(FindTrayNotify, (LPARAM)&Notify);
    Panel = Notify ? GetAncestor(Notify, GA_ROOT) : NULL;
    Glass = GetPropW(Tray, DWM_PROP_BACKDROP_GLASS);
    Tint = GetPropW(Tray, DWM_PROP_BACKDROP_COLOR);
    ok(Glass != NULL && Tint != NULL, "The floating dock has no theme glass to cross-fade\n");
    Window = CreateWindowExW(0, L"STATIC", L"Dock motion", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 40,
                             Bottom - MulDiv(100, Dpi, 96) - 200, 300, 200, NULL, NULL, NULL, NULL);
    ok(Window != NULL, "The test window could not be created\n");
    SendMessageW(TaskSwitch, ShellHook, HSHELL_WINDOWCREATED, (LPARAM)Window);
    SendMessageW(Tray, WM_APP + 0x104, 0, 0);
    ok(SendMessageW(Tray, WM_APP + 0x106, TRUE, 0) == FALSE, "The dock animation was already held\n");

    SetWindowPos(Window, NULL, 40, Bottom - MulDiv(50, Dpi, 96) - 200, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    SendMessageW(Tray, WM_APP + 0x104, 0, 0);
    for (UINT i = 0; i < _countof(Steps); i++)
        CheckDockMotion(Tray, Panel, Monitor, Dpi, TRUE, Steps[i], Glass, Tint);

    SetWindowPos(Window, NULL, 40, Bottom - MulDiv(100, Dpi, 96) - 200, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    SendMessageW(Tray, WM_APP + 0x104, 0, 0);
    for (UINT i = 0; i < _countof(Steps); i++)
        CheckDockMotion(Tray, Panel, Monitor, Dpi, FALSE, Steps[i], Glass, Tint);

    TestTaskbarDockSettleGap(Tray, Window, Monitor, Dpi);
    TestTaskbarDockFloatSettle(Tray, Window, Monitor, Dpi);
    TestTaskbarDockStepHold(Tray, Panel, Window, Monitor, Dpi);
    TestTaskbarDockStepCost(Tray, Panel, Window, Monitor, Dpi);

    ok(SendMessageW(Tray, WM_APP + 0x106, FALSE, 0) == TRUE, "The dock animation hold was lost\n");
    DestroyWindow(Window);
    SendMessageW(TaskSwitch, ShellHook, HSHELL_WINDOWDESTROYED, (LPARAM)Window);
    SendMessageW(Tray, WM_APP + 0x104, 0, 0);
}

static struct
{
    HWND Tray;
    HWND Scrim;
    HWND Panel;
    HANDLE Ready;
    HANDLE Recorded;
    LONG Armed;
    LONG Seen;
    BOOL Rounded;
    BOOL ScrimShown;
    BOOL PanelSolid;
} WorkAreaProbe;

static LRESULT CALLBACK
WorkAreaProbeProc(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam)
{
    if (Message == WM_SETTINGCHANGE && wParam == SPI_SETWORKAREA && InterlockedCompareExchange(&WorkAreaProbe.Armed, 0, 0) &&
        !InterlockedCompareExchange(&WorkAreaProbe.Seen, 0, 0))
    {
        WorkAreaProbe.Rounded = GetPropW(WorkAreaProbe.Tray, DWM_PROP_CORNER_RADIUS) != NULL;
        WorkAreaProbe.ScrimShown = IsWindowVisible(WorkAreaProbe.Scrim);
        WorkAreaProbe.PanelSolid = GetPropW(WorkAreaProbe.Panel, L"LiberNT.Shell.TrayPanelSolid") != NULL;
        InterlockedExchange(&WorkAreaProbe.Seen, 1);
        SetEvent(WorkAreaProbe.Recorded);
    }
    return DefWindowProcW(Window, Message, wParam, lParam);
}

static DWORD WINAPI
WorkAreaProbeThread(PVOID Parameter)
{
    MSG Message;
    HWND Probe = CreateWindowExW(0, L"LntWorkAreaProbe", NULL, WS_POPUP, 0, 0, 0, 0, NULL, NULL, NULL, NULL);

    SetEvent(WorkAreaProbe.Ready);
    while (Probe && GetMessageW(&Message, NULL, 0, 0) > 0)
        DispatchMessageW(&Message);
    if (Probe)
        DestroyWindow(Probe);
    return 0;
}

static BOOL
ReadLayerColumn(HWND Window, LONG x, PULONG Top, PULONG Middle, PULONG Bottom)
{
    BITMAPINFO Info = { { sizeof(BITMAPINFOHEADER) } };
    RECT Rect;
    PULONG Bits = NULL;
    HDC Memory = CreateCompatibleDC(NULL);
    HBITMAP Bitmap;
    HGDIOBJ Old;
    LONG Width, Height;
    BOOL Printed = FALSE;

    GetWindowRect(Window, &Rect);
    Width = Rect.right - Rect.left;
    Height = Rect.bottom - Rect.top;
    Info.bmiHeader.biWidth = Width;
    Info.bmiHeader.biHeight = -Height;
    Info.bmiHeader.biPlanes = 1;
    Info.bmiHeader.biBitCount = 32;
    Info.bmiHeader.biCompression = BI_RGB;
    Bitmap = CreateDIBSection(Memory, &Info, DIB_RGB_COLORS, (PVOID *)&Bits, NULL, 0);
    if (Bitmap && Bits && x < Width && Height > 2)
    {
        Old = SelectObject(Memory, Bitmap);
        Printed = PrintWindow(Window, Memory, PW_RENDERFULLCONTENT);
        GdiFlush();
        *Top = Bits[x];
        *Middle = Bits[(Height / 2) * Width + x];
        *Bottom = Bits[(Height - 1) * Width + x];
        SelectObject(Memory, Old);
    }
    if (Bitmap)
        DeleteObject(Bitmap);
    DeleteDC(Memory);
    return Printed;
}

static VOID
TestTaskbarDockScrim(HWND Tray, const MONITORINFO *Monitor, UINT Dpi)
{
    HWND Scrim, Next, Window;
    RECT Rect;
    ULONG Top = 0, Middle = 0, Bottom = 0;
    LONG Edge = Monitor->rcMonitor.bottom;
    MONITORINFO Now = { sizeof(Now) };
    BOOL Composited = FALSE;
    BOOL Animate = SetPopupAnimations(FALSE);

    SetGlobalThemeValue(L"org.lnttest.docktray");
    SendMessageW(Tray, WM_THEMECHANGED, 0, 0);
    SendMessageW(Tray, WM_APP + 0x101, 0, 0);
    SendMessageW(Tray, WM_APP + 0x104, 0, 0);
    Scrim = FindWindowW(L"PlasmaTaskbarScrim", NULL);
    ok(Scrim != NULL && IsWindowVisible(Scrim), "The floating dock shows no bottom scrim\n");
    if (!Scrim)
    {
        SetPopupAnimations(Animate);
        return;
    }
    GetWindowRect(Scrim, &Rect);
    GetMonitorInfoW(MonitorFromWindow(Tray, MONITOR_DEFAULTTOPRIMARY), &Now);
    ok(Rect.left == Monitor->rcMonitor.left && Rect.right == Monitor->rcMonitor.right && Rect.bottom == Edge &&
           Rect.top == Now.rcWork.bottom && Rect.top < Rect.bottom,
       "The scrim covers %ld,%ld-%ld,%ld instead of only the bar below the work area at %ld\n", Rect.left, Rect.top,
       Rect.right, Rect.bottom, Now.rcWork.bottom);
    ok((GetWindowLongW(Scrim, GWL_EXSTYLE) & (WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE)) ==
           (WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE),
       "The scrim's extended style 0x%lx does not let the pointer through\n", GetWindowLongW(Scrim, GWL_EXSTYLE));
    for (Next = GetWindow(Tray, GW_HWNDNEXT); Next && Next != Scrim; Next = GetWindow(Next, GW_HWNDNEXT))
        ;
    ok(Next == Scrim, "The scrim is not below the dock\n");
    if (FAILED(DwmIsCompositionEnabled(&Composited)) || !Composited)
        skip("The scrim's own pixels need desktop composition\n");
    else
        ok(ReadLayerColumn(Scrim, 10, &Top, &Middle, &Bottom) && (Top >> 24) <= 1 && (Top & 0x00FFFFFF) == 0 &&
               abs((LONG)(Middle >> 24) - 0x40) <= 1 && (Middle & 0x00FFFFFF) == 0 && abs((LONG)(Bottom >> 24) - 0x80) <= 1 &&
               (Bottom & 0x00FFFFFF) == 0,
           "The scrim is 0x%08lx 0x%08lx 0x%08lx at its top, middle and bottom instead of the spec's fade to #00000080\n",
           Top, Middle, Bottom);

    {
        WNDCLASSW Class = { 0, WorkAreaProbeProc, 0, 0, GetModuleHandleW(NULL), NULL, NULL, NULL, NULL, L"LntWorkAreaProbe" };
        HWND Notify = NULL;
        HANDLE Thread;
        DWORD ThreadId = 0;

        RegisterClassW(&Class);
        EnumWindows(FindTrayNotify, (LPARAM)&Notify);
        ZeroMemory(&WorkAreaProbe, sizeof(WorkAreaProbe));
        WorkAreaProbe.Tray = Tray;
        WorkAreaProbe.Scrim = Scrim;
        WorkAreaProbe.Panel = Notify ? GetAncestor(Notify, GA_ROOT) : NULL;
        WorkAreaProbe.Ready = CreateEventW(NULL, TRUE, FALSE, NULL);
        WorkAreaProbe.Recorded = CreateEventW(NULL, TRUE, FALSE, NULL);
        Thread = CreateThread(NULL, 0, WorkAreaProbeThread, NULL, 0, &ThreadId);
        WaitForSingleObject(WorkAreaProbe.Ready, INFINITE);
        InterlockedExchange(&WorkAreaProbe.Armed, 1);
        Window = CreateWindowExW(0, L"STATIC", L"Scrim touch", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 40,
                                 Edge - MulDiv(50, Dpi, 96) - 200, 300, 200, NULL, NULL, NULL, NULL);
        SendMessageW(Tray, WM_APP + 0x104, 0, 0);
        WaitForSingleObject(WorkAreaProbe.Recorded, INFINITE);
        ok(InterlockedCompareExchange(&WorkAreaProbe.Seen, 0, 0) && !WorkAreaProbe.Rounded && !WorkAreaProbe.ScrimShown &&
               WorkAreaProbe.PanelSolid,
           "When the solid taskbar announced its work area (%ld) the dock was still rounded (%d), the scrim shown (%d) "
           "or the tray not solid (%d)\n", WorkAreaProbe.Seen, WorkAreaProbe.Rounded, WorkAreaProbe.ScrimShown,
           WorkAreaProbe.PanelSolid);
        InterlockedExchange(&WorkAreaProbe.Armed, 0);
        PostThreadMessageW(ThreadId, WM_QUIT, 0, 0);
        WaitForSingleObject(Thread, INFINITE);
        CloseHandle(Thread);
        CloseHandle(WorkAreaProbe.Ready);
        CloseHandle(WorkAreaProbe.Recorded);
        UnregisterClassW(L"LntWorkAreaProbe", GetModuleHandleW(NULL));
    }
    GetWindowRect(Tray, &Rect);
    ok(!IsWindowVisible(Scrim) && Rect.bottom == Edge,
       "The solid taskbar at %ld,%ld-%ld,%ld keeps the scrim (shown %d)\n", Rect.left, Rect.top, Rect.right, Rect.bottom,
       IsWindowVisible(Scrim));
    DestroyWindow(Window);
    SendMessageW(Tray, WM_APP + 0x104, 0, 0);
    GetWindowRect(Tray, &Rect);
    ok(IsWindowVisible(Scrim) && Edge - Rect.bottom == MulDiv(8, Dpi, 96),
       "The scrim %p (shown %d, now %p shown %d) did not come back with the floating dock at %ld,%ld-%ld,%ld\n", Scrim,
       IsWindowVisible(Scrim), FindWindowW(L"PlasmaTaskbarScrim", NULL),
       IsWindowVisible(FindWindowW(L"PlasmaTaskbarScrim", NULL)), Rect.left, Rect.top, Rect.right, Rect.bottom);

    SetGlobalThemeValue(L"org.lnttest.kickoff");
    SendMessageW(Tray, WM_THEMECHANGED, 0, 0);
    SendMessageW(Tray, WM_APP + 0x101, 0, 0);
    ok(!IsWindow(Scrim) || !IsWindowVisible(Scrim), "A filling panel keeps the dock's scrim\n");
    SetPopupAnimations(Animate);
}

static VOID
TestTaskbarDockLayoutLight(HWND Tray, HKEY Key, const MONITORINFO *Monitor, UINT Dpi)
{
    static const char LightColors[] = "[Colors:Window]\nBackgroundNormal=240,240,240\nForegroundNormal=20,20,20\n\n"
                                      "[General]\nName=Light Test\n";
    WCHAR Root[MAX_PATH], Path[MAX_PATH], Saved[MAX_PATH];
    BOOL Had = ReadSelectionValue(LNT_THEME_VALUE_LAYOUT, Saved, sizeof(Saved));
    DWORD Scheme = DwmSettingsReadColorScheme();
    LONG Bottom = Monitor->rcMonitor.bottom;
    HWND Window, Notify = NULL, Clock = NULL;
    SURFACE_INK Ink = { 0 };

    ExpandEnvironmentStringsW(L"%LOCALAPPDATA%\\KDE", Root, _countof(Root));
    CreateDirectoryW(Root, NULL);
    wsprintfW(Path, L"%s\\color-schemes", Root);
    CreateDirectoryW(Path, NULL);
    wsprintfW(Path, L"%s\\color-schemes\\LntLight.colors", Root);
    ok(WriteFile2(Path, LightColors, sizeof(LightColors) - 1), "The light colour scheme could not be written\n");
    WriteLayoutThemeScheme(Root, L"org.lnttest.docklight",
                           "var dock = new Panel\ndock.location = \"bottom\"\ndock.alignment = \"center\"\n"
                           "dock.lengthMode = \"fit\"\ndock.height = 60\ndock.addWidget(\"org.kde.plasma.icontasks\")\n\n"
                           "var tray = new Panel\ntray.location = \"bottom\"\ntray.alignment = \"right\"\n"
                           "tray.lengthMode = \"fit\"\ntray.height = 60\ntray.addWidget(\"org.kde.plasma.systemtray\")\n"
                           "tray.addWidget(\"org.kde.plasma.digitalclock\")\n",
                           "LntLight");
    DwmSettingsWriteColorScheme(DWM_COLOR_SCHEME_DARK);
    RegDeleteValueW(Key, LNT_THEME_VALUE_STYLE);
    SetGlobalThemeValue(NULL);
    SetLayoutValue(L"org.lnttest.docklight");
    SendMessageW(Tray, WM_THEMECHANGED, 0, 0);
    SendMessageW(Tray, WM_APP + 0x101, 0, 0);
    Window = CreateWindowExW(0, L"STATIC", L"Dock light", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 40,
                             Bottom - MulDiv(50, Dpi, 96) - 200, 300, 200, NULL, NULL, NULL, NULL);
    ok(Window != NULL, "The test window could not be created\n");
    SendMessageW(Tray, WM_APP + 0x104, 0, 0);
    EnumWindows(FindTrayNotify, (LPARAM)&Notify);
    if (Notify)
        Clock = FindWindowExW(Notify, NULL, L"TrayClockWClass", NULL);
    ok(Clock && ReadSurfaceInk(Clock, MulDiv(8 + 16, Dpi, 96), &Ink) && Ink.Brightest < 0x40,
       "In dark system mode the clock on the light layout style's solid plate is drawn up to %lu instead of in dark "
       "text\n",
       Ink.Brightest);
    DestroyWindow(Window);
    SendMessageW(Tray, WM_APP + 0x104, 0, 0);
    DwmSettingsWriteColorScheme(Scheme);
    SetLayoutValue(Had ? Saved : NULL);
    RegSetValueExW(Key, LNT_THEME_VALUE_STYLE, 0, REG_SZ, (const BYTE *)L"lnttest", sizeof(L"lnttest"));
    SetGlobalThemeValue(L"org.lnttest.kickoff");
    SendMessageW(Tray, WM_THEMECHANGED, 0, 0);
    SendMessageW(Tray, WM_APP + 0x101, 0, 0);
}

static VOID
TestTaskbarDockAnyAppearance(HWND Tray, HKEY Key, const MONITORINFO *Monitor, UINT Dpi)
{
    WCHAR Saved[MAX_PATH];
    BOOL Had = ReadSelectionValue(LNT_THEME_VALUE_LAYOUT, Saved, sizeof(Saved)), Composited = FALSE;
    LONG Screen = Monitor->rcMonitor.right - Monitor->rcMonitor.left;
    RECT Rect;

    RegDeleteValueW(Key, LNT_THEME_VALUE_STYLE);
    SetGlobalThemeValue(NULL);
    SetLayoutValue(L"org.lnttest.docktray");
    SendMessageW(Tray, WM_THEMECHANGED, 0, 0);
    SendMessageW(Tray, WM_APP + 0x101, 0, 0);
    SendMessageW(Tray, WM_APP + 0x104, 0, 0);
    GetWindowRect(Tray, &Rect);
    ok(Rect.right - Rect.left < Screen && Rect.bottom - Rect.top == MulDiv(60, Dpi, 96) &&
           Monitor->rcMonitor.bottom - Rect.bottom == MulDiv(8, Dpi, 96) &&
           abs((Rect.left - Monitor->rcMonitor.left) - (Monitor->rcMonitor.right - Rect.right)) <= 1,
       "The dock layout without a Plasma style gave a taskbar at %ld,%ld-%ld,%ld instead of the floating dock\n",
       Rect.left, Rect.top, Rect.right, Rect.bottom);
    if (SUCCEEDED(DwmIsCompositionEnabled(&Composited)) && Composited)
    {
        ULONG_PTR Tint = (ULONG_PTR)GetPropW(Tray, DWM_PROP_BACKDROP_COLORIZATION) - 1;
        ULONG_PTR Opacity = (ULONG_PTR)GetPropW(Tray, DWM_PROP_BACKDROP_OPACITY) - 1;

        ok((ULONG_PTR)GetPropW(Tray, DWM_PROP_BACKDROP_GLASS) == DWM_BACKDROP_GLASS(40, 170) &&
               abs((INT)GetRValue(Tint) - 0x33) <= 1 && abs((INT)GetGValue(Tint) - 0x66) <= 1 &&
               abs((INT)GetBValue(Tint) - 0x99) <= 1 && abs((INT)Opacity - 128) <= 1,
           "Without a Plasma style the dock glass is 0x%Ix with tint 0x%06Ix at %Iu instead of the layout package's "
           "panel-background (blur 40, saturation 1.7, #336699 at 0.5)\n",
           (size_t)GetPropW(Tray, DWM_PROP_BACKDROP_GLASS), (size_t)Tint, (size_t)Opacity);
    }
    SetLayoutValue(Had ? Saved : NULL);
    RegSetValueExW(Key, LNT_THEME_VALUE_STYLE, 0, REG_SZ, (const BYTE *)L"lnttest", sizeof(L"lnttest"));
    SetGlobalThemeValue(L"org.lnttest.kickoff");
    SendMessageW(Tray, WM_THEMECHANGED, 0, 0);
    SendMessageW(Tray, WM_APP + 0x101, 0, 0);
}

static COLORREF
CountLogoPixels(HDC Dc, LONG Cell, COLORREF Back, COLORREF Color, PLONG Count)
{
    COLORREF Seen[64];
    LONG Hits[64], x, y;
    UINT Used = 0, i, Best = 0;

    *Count = 0;
    for (y = Cell / 4; y < Cell - Cell / 4; y++)
    {
        for (x = Cell / 4; x < Cell - Cell / 4; x++)
        {
            COLORREF Pixel = GetPixel(Dc, x, y);

            if (Color != CLR_INVALID)
            {
                *Count += Pixel == Color;
                continue;
            }
            if (Pixel == Back)
                continue;
            for (i = 0; i < Used && Seen[i] != Pixel; i++)
                ;
            if (i == Used && Used < _countof(Seen))
            {
                Seen[Used] = Pixel;
                Hits[Used++] = 0;
            }
            if (i < Used)
                Hits[i]++;
        }
    }
    if (Color != CLR_INVALID)
        return Color;
    for (i = 1; i < Used; i++)
        Best = Hits[i] > Hits[Best] ? i : Best;
    if (Used == 0)
        return CLR_INVALID;
    *Count = Hits[Best];
    return Seen[Best];
}

static VOID
TestTaskbarDockStart(HWND Tray, const MONITORINFO *Monitor, UINT Dpi)
{
    RECT Rect, Work, Edit;
    HWND Menu, Search;
    POINT Cursor, Center;
    LONG Height, Width, Field;

    HWND Start = FindWindowExW(Tray, NULL, L"Button", NULL);
    LONG Cell = MulDiv(48, Dpi, 96), Edge = MulDiv(1, Dpi, 96), Corner = MulDiv(2, Dpi, 96);
    POINT Probe[4] = { { Edge, Cell / 2 }, { Cell / 2, Edge }, { Cell - 1 - Edge, Cell / 2 }, { Corner, Corner } };
    COLORREF Plain[4], Hover[4], Open[4], Logo = CLR_INVALID;
    LONG LogoPlain = 0, LogoHover = 0, LogoOpen = 0;
    HDC Dc;
    UINT i;

    ok(Start && GetClientRect(Start, &Rect) && Rect.right == Cell && Rect.bottom == Cell,
       "The Start button of the dock is %ldx%ld instead of the spec's %ld pixel cell\n", Rect.right, Rect.bottom, Cell);
    if (!Start)
        return;
    SendMessageW(Start, WM_MOUSELEAVE, 0, 0);
    RedrawWindow(Start, NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_UPDATENOW);
    Dc = GetDC(Start);
    for (i = 0; i < _countof(Probe); i++)
        Plain[i] = GetPixel(Dc, Probe[i].x, Probe[i].y);
    Logo = CountLogoPixels(Dc, Cell, Plain[0], CLR_INVALID, &LogoPlain);
    ReleaseDC(Start, Dc);
    GetCursorPos(&Cursor);
    Center.x = Cell / 2;
    Center.y = Cell / 2;
    ClientToScreen(Start, &Center);
    ok(WindowFromPoint(Center) == Start, "The Start button is not the window under the centre of its cell\n");
    if (WindowFromPoint(Center) != Start)
        return;
    /* Only the hardware move makes the button the tracked window: a sent WM_MOUSEMOVE would post a WM_MOUSELEAVE */
    SetCursorPos(Center.x + 1, Center.y);
    SetCursorPos(Center.x, Center.y);
    while (!(SendMessageW(Start, BM_GETSTATE, 0, 0) & BST_HOT))
        ;
    RedrawWindow(Start, NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_UPDATENOW);
    Dc = GetDC(Start);
    for (i = 0; i < _countof(Probe); i++)
        Hover[i] = GetPixel(Dc, Probe[i].x, Probe[i].y);
    CountLogoPixels(Dc, Cell, Plain[0], Logo, &LogoHover);
    ReleaseDC(Start, Dc);
    SetCursorPos(Cursor.x, Cursor.y);
    SendMessageW(Start, WM_MOUSELEAVE, 0, 0);
    ok(Hover[0] == RGB(0, 255, 0) && Hover[1] == RGB(0, 255, 0) && Hover[2] == RGB(0, 255, 0) &&
           Hover[3] == RGB(0, 255, 0),
       "The hovered Start button shows 0x%06lx 0x%06lx 0x%06lx inside its cell edges and 0x%06lx at its corner (was "
       "0x%06lx) instead of the style's task hover frame over its whole %ld pixel cell\n", Hover[0], Hover[1], Hover[2],
       Hover[3], Plain[0], Cell);
    ok(LogoPlain > 0 && LogoHover == LogoPlain,
       "The hovered Start button shows %ld of the logo's %ld 0x%06lx pixels instead of keeping its icon\n", LogoHover,
       LogoPlain, Logo);

    SystemParametersInfoW(SPI_GETWORKAREA, 0, &Work, 0);
    AllowSetForegroundWindow(ASFW_ANY);
    SendMessageW(Tray, WM_USER + 260, 0, 0);
    Menu = FindWindowW(L"StartMenu2", NULL);
    ok(Menu && IsWindowVisible(Menu), "The Start button of the dock did not open the Start menu\n");
    if (!Menu || !IsWindowVisible(Menu))
        return;
    RedrawWindow(Start, NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_UPDATENOW);
    Dc = GetDC(Start);
    for (i = 0; i < _countof(Probe); i++)
        Open[i] = GetPixel(Dc, Probe[i].x, Probe[i].y);
    CountLogoPixels(Dc, Cell, Plain[0], Logo, &LogoOpen);
    ReleaseDC(Start, Dc);
    ok(Open[0] == RGB(255, 128, 0) && Open[1] == RGB(255, 128, 0) && Open[2] == RGB(255, 128, 0) &&
           Open[3] == RGB(255, 128, 0),
       "The Start button with its menu open shows 0x%06lx 0x%06lx 0x%06lx inside its cell edges and 0x%06lx at its "
       "corner (was 0x%06lx) instead of the style's task focus frame over its whole %ld pixel cell\n", Open[0], Open[1],
       Open[2], Open[3], Plain[0], Cell);
    ok(LogoPlain > 0 && LogoOpen == LogoPlain,
       "The Start button with its menu open shows %ld of the logo's %ld 0x%06lx pixels instead of keeping its icon\n",
       LogoOpen, LogoPlain, Logo);
    GetWindowRect(Menu, &Rect);
    Width = Rect.right - Rect.left;
    Height = min(MulDiv(724, Dpi, 96), Work.bottom - Monitor->rcMonitor.top - MulDiv(24, Dpi, 96));
    ok(Width == MulDiv(660, Dpi, 96) && Rect.bottom - Rect.top == Height,
       "The Start menu of the dock is %ldx%ld instead of the spec's %dx%ld\n", Width, Rect.bottom - Rect.top,
       MulDiv(660, Dpi, 96), Height);
    ok(abs((Rect.left - Monitor->rcMonitor.left) - (Monitor->rcMonitor.right - Rect.right)) <= 1,
       "The Start menu of the dock is not centred: %ld left and %ld right\n", Rect.left - Monitor->rcMonitor.left,
       Monitor->rcMonitor.right - Rect.right);
    ok(Work.bottom - Rect.bottom == MulDiv(4, Dpi, 96),
       "The Start menu ends %ld pixels above the dock band instead of the spec's 4 pixel flyout gap\n",
       Work.bottom - Rect.bottom);
    Search = FindWindowExW(Menu, NULL, L"EDIT", NULL);
    ok(Search != NULL, "The Start menu of the dock has no search field\n");
    if (Search)
    {
        GetWindowRect(Search, &Edit);
        MapWindowPoints(NULL, Menu, (LPPOINT)&Edit, 2);
        Field = MulDiv(8, Dpi, 96) + MulDiv(40, Dpi, 96) / 2;
        ok(Edit.left == MulDiv(8, Dpi, 96) + MulDiv(13, Dpi, 96) + MulDiv(20, Dpi, 96) + MulDiv(8, Dpi, 96) &&
               Edit.right == Width - MulDiv(8, Dpi, 96) - MulDiv(13, Dpi, 96) &&
               abs((Edit.top + Edit.bottom) / 2 - Field) <= 1,
           "The search text spans %ld-%ld around %ld instead of the spec's 40 pixel pill 8 pixels in, after its 20 "
           "pixel icon\n", Edit.left, Edit.right, (Edit.top + Edit.bottom) / 2);
    }
    SendMessageW(Menu, WM_ACTIVATE, WA_INACTIVE, 0);
}

static COLORREF g_BackdropFill;

static LRESULT CALLBACK
BackdropFillProc(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam)
{
    if (Message == WM_ERASEBKGND)
    {
        HBRUSH Brush = CreateSolidBrush(g_BackdropFill);
        RECT Rect;

        GetClientRect(Window, &Rect);
        FillRect((HDC)wParam, &Rect, Brush);
        DeleteObject(Brush);
        return 1;
    }
    return DefWindowProcW(Window, Message, wParam, lParam);
}

static HWND
CreateBackdropFill(const RECT *Rect)
{
    WNDCLASSW Class = { 0 };
    HWND Window;

    Class.lpfnWndProc = BackdropFillProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = L"LntBackdropFill";
    RegisterClassW(&Class);
    g_BackdropFill = RGB(0, 0, 0);
    Window = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, Class.lpszClassName, L"", WS_POPUP, Rect->left,
                             Rect->top, Rect->right - Rect->left, Rect->bottom - Rect->top, NULL, NULL,
                             Class.hInstance, NULL);
    if (Window)
        ShowWindow(Window, SW_SHOWNOACTIVATE);
    return Window;
}

static LONG
ColorMove(COLORREF First, COLORREF Second)
{
    LONG Red = labs((LONG)GetRValue(First) - (LONG)GetRValue(Second));
    LONG Green = labs((LONG)GetGValue(First) - (LONG)GetGValue(Second));
    LONG Blue = labs((LONG)GetBValue(First) - (LONG)GetBValue(Second));

    return max(Red, max(Green, Blue));
}

static VOID
ReadOverBackdrop(HWND Backdrop, COLORREF Fill, HWND Surface, const POINT *Points, COLORREF *Colors, UINT Count)
{
    HDC Screen;
    UINT i;

    g_BackdropFill = Fill;
    RedrawWindow(Backdrop, NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_UPDATENOW);
    DwmFlush();
    Screen = GetDC(NULL);
    for (i = 0; i < Count; i++)
    {
        POINT Point = Points[i];

        ClientToScreen(Surface, &Point);
        Colors[i] = GetPixel(Screen, Point.x, Point.y);
    }
    ReleaseDC(NULL, Screen);
}

static VOID
CheckTileTranslucency(HWND Backdrop, HWND Surface, POINT Glass, POINT Tile, PCSTR Name)
{
    POINT Points[2] = { Glass, Tile };
    COLORREF Black[2], White[2];
    LONG GlassMove, TileMove;

    ReadOverBackdrop(Backdrop, RGB(0, 0, 0), Surface, Points, Black, 2);
    ReadOverBackdrop(Backdrop, RGB(255, 255, 255), Surface, Points, White, 2);
    GlassMove = ColorMove(Black[0], White[0]);
    TileMove = ColorMove(Black[1], White[1]);
    ok(GlassMove > 20, "The glass of the %s does not show the backdrop: 0x%06lx over black, 0x%06lx over white\n", Name,
       Black[0], White[0]);
    ok(GlassMove > 20 && TileMove * 10 >= GlassMove * 9,
       "The %s tile moves %ld levels with the backdrop where its glass moves %ld, instead of the spec's translucent "
       "--fill-tile (0x%06lx over black, 0x%06lx over white)\n", Name, TileMove, GlassMove, Black[1], White[1]);
}

#define CONTROL_CENTER_MEDIA_TIMER 0x59

static ULONG *
PrintControlCenterMediaButton(HWND Flyout, UINT Dpi, LONG *pSize)
{
    RECT Client;
    HBITMAP Bitmap = NULL;
    ULONG *Bits, *Button;
    LONG Left, Top, Size = MulDiv(32, Dpi, 96);

    *pSize = 0;
    UpdateWindow(Flyout);
    if (!GetClientRect(Flyout, &Client))
        return NULL;
    Left = Client.right - MulDiv(12 + 12 + 34 + 32, Dpi, 96);
    Top = Client.bottom - MulDiv(12 + 32 + 8 + 76 - 22, Dpi, 96);
    if (Left < 0 || Top < 0 || Left + Size > Client.right || Top + Size > Client.bottom)
        return NULL;
    Bits = PrintLauncher(Flyout, &Client, &Bitmap);
    Button = Bits ? (ULONG *)HeapAlloc(GetProcessHeap(), 0, Size * Size * sizeof(ULONG)) : NULL;
    for (LONG Y = 0; Button && Y < Size; Y++)
    {
        for (LONG X = 0; X < Size; X++)
            Button[Y * Size + X] = Bits[(Top + Y) * Client.right + Left + X] & 0xFFFFFF;
    }
    if (Bitmap)
        DeleteObject(Bitmap);
    if (Button)
        *pSize = Size;
    return Button;
}

static VOID
TestDockControlCenterMediaState(HWND Flyout, HWND Session, UINT Dpi)
{
    ULONG *Playing, *Paused;
    LONG PlayingSize, PausedSize, Changed = 0;

    SendMessageW(Flyout, WM_TIMER, CONTROL_CENTER_MEDIA_TIMER, 0);
    Playing = PrintControlCenterMediaButton(Flyout, Dpi, &PlayingSize);
    SetPropW(Session, L"LiberNTMediaStatus", (HANDLE)(ULONG_PTR)5);
    SendMessageW(Flyout, WM_TIMER, CONTROL_CENTER_MEDIA_TIMER, 0);
    Paused = PrintControlCenterMediaButton(Flyout, Dpi, &PausedSize);
    ok(Playing && Paused, "The control centre could not be printed\n");
    ok(PlayingSize == PausedSize, "The play button of the control centre was %ld pixels wide while playing and %ld "
       "once paused\n", PlayingSize, PausedSize);
    for (LONG i = 0; Playing && Paused && PlayingSize == PausedSize && i < PausedSize * PausedSize; i++)
        Changed += Playing[i] != Paused[i];
    ok(Changed > 0, "The play button of the control centre's media card still shows pause after the session paused\n");
    SetPropW(Session, L"LiberNTMediaStatus", (HANDLE)(ULONG_PTR)4);
    if (Playing)
        HeapFree(GetProcessHeap(), 0, Playing);
    if (Paused)
        HeapFree(GetProcessHeap(), 0, Paused);
}

static HWND
CreateDockMediaSession(VOID)
{
    HWND Session = CreateWindowExW(0, L"LiberNTMediaSession", L"Blue Hour\nLiber Ensemble", 0, 0, 0, 0, 0, HWND_MESSAGE,
                                   NULL, GetModuleHandleW(NULL), NULL);

    if (Session)
    {
        SetPropW(Session, L"LiberNTMediaStatus", (HANDLE)(ULONG_PTR)4);
        SetPropW(Session, L"LiberNTMediaTick", (HANDLE)(ULONG_PTR)GetTickCount());
    }
    return Session;
}

static VOID
TestDockControlCenterMediaRelayout(HWND Flyout, HWND *pSession, UINT Dpi)
{
    RECT Open, Gone, Back;
    LONG Card = MulDiv(76 + 8, Dpi, 96);

    SendMessageW(Flyout, WM_TIMER, CONTROL_CENTER_MEDIA_TIMER, 0);
    GetWindowRect(Flyout, &Open);
    DestroyWindow(*pSession);
    *pSession = NULL;
    SendMessageW(Flyout, WM_TIMER, CONTROL_CENTER_MEDIA_TIMER, 0);
    GetWindowRect(Flyout, &Gone);
    ok(Gone.bottom - Gone.top == Open.bottom - Open.top - Card,
       "Once its media session ended the control centre is %ld pixels high instead of %ld without the media card\n",
       Gone.bottom - Gone.top, Open.bottom - Open.top - Card);
    ok(Gone.bottom == Open.bottom, "The bottom of the control centre moved from %ld to %ld when its media card went "
       "away\n", Open.bottom, Gone.bottom);
    *pSession = CreateDockMediaSession();
    ok(*pSession != NULL, "The media session could not be created again\n");
    SendMessageW(Flyout, WM_TIMER, CONTROL_CENTER_MEDIA_TIMER, 0);
    GetWindowRect(Flyout, &Back);
    ok(Back.bottom - Back.top == Open.bottom - Open.top,
       "Once a media session started again the control centre is %ld pixels high instead of %ld with the media card\n",
       Back.bottom - Back.top, Open.bottom - Open.top);
    ok(Back.bottom == Open.bottom, "The bottom of the control centre moved from %ld to %ld when its media card came "
       "back\n", Open.bottom, Back.bottom);
}

#define CONTROL_CENTER_OUTPUT_KEY L"Software\\Wine\\Drivers\\wdmaud.drv"
#define CONTROL_CENTER_AUDIO_TIMER 6
#define CONTROL_CENTER_OUTPUT_ROWS 16

typedef struct _SAVED_DEFAULT_OUTPUT
{
    LONG Error;
    WCHAR Value[256];
} SAVED_DEFAULT_OUTPUT;

static LONG
ReadDefaultOutput(PWSTR Buffer, DWORD Count)
{
    DWORD Size = Count * sizeof(WCHAR);
    LONG Error = RegGetValueW(HKEY_CURRENT_USER, CONTROL_CENTER_OUTPUT_KEY, L"DefaultOutput", RRF_RT_REG_SZ, NULL,
                              Buffer, &Size);

    if (Error != ERROR_SUCCESS)
        Buffer[0] = UNICODE_NULL;
    return Error;
}

static BOOL
WriteDefaultOutput(PCWSTR Value)
{
    HKEY Key;
    LONG Error;

    if (RegCreateKeyExW(HKEY_CURRENT_USER, CONTROL_CENTER_OUTPUT_KEY, 0, NULL, 0, KEY_SET_VALUE, NULL, &Key, NULL) !=
        ERROR_SUCCESS)
        return FALSE;
    if (Value)
        Error = RegSetValueExW(Key, L"DefaultOutput", 0, REG_SZ, (const BYTE *)Value,
                               (lstrlenW(Value) + 1) * sizeof(WCHAR));
    else
        Error = RegDeleteValueW(Key, L"DefaultOutput");
    RegCloseKey(Key);
    return Error == ERROR_SUCCESS || (!Value && Error == ERROR_FILE_NOT_FOUND);
}

static BOOL
SaveDefaultOutput(SAVED_DEFAULT_OUTPUT *Saved)
{
    Saved->Error = ReadDefaultOutput(Saved->Value, _countof(Saved->Value));
    return Saved->Error == ERROR_SUCCESS || Saved->Error == ERROR_FILE_NOT_FOUND;
}

static BOOL
IsDefaultOutput(const SAVED_DEFAULT_OUTPUT *Saved)
{
    WCHAR Value[256];

    return ReadDefaultOutput(Value, _countof(Value)) == Saved->Error && !wcscmp(Value, Saved->Value);
}

static VOID
RestoreDefaultOutput(const SAVED_DEFAULT_OUTPUT *Saved)
{
    ok(WriteDefaultOutput(Saved->Error == ERROR_SUCCESS ? Saved->Value : NULL),
       "The default output setting could not be restored\n");
    ok(IsDefaultOutput(Saved), "The default output setting is not back to \"%ls\" (error %ld) after the test\n",
       Saved->Value, Saved->Error);
}

static BOOL
GetDefaultOutputId(IMMDeviceEnumerator *Enumerator, PWSTR Buffer, DWORD Count)
{
    IMMDevice *Device = NULL;
    PWSTR Id = NULL;
    BOOL Found = FALSE;

    Buffer[0] = UNICODE_NULL;
    if (SUCCEEDED(IMMDeviceEnumerator_GetDefaultAudioEndpoint(Enumerator, eRender, eMultimedia, &Device)) &&
        SUCCEEDED(IMMDevice_GetId(Device, &Id)))
        Found = (DWORD)lstrlenW(Id) < Count && lstrcpynW(Buffer, Id, Count) != NULL;
    if (Id)
        CoTaskMemFree(Id);
    if (Device)
        IMMDevice_Release(Device);
    return Found;
}

static BOOL
GetOutputId(IMMDeviceCollection *Outputs, UINT Index, PWSTR Buffer, DWORD Count)
{
    IMMDevice *Device = NULL;
    PWSTR Id = NULL;
    BOOL Found = FALSE;

    Buffer[0] = UNICODE_NULL;
    if (SUCCEEDED(IMMDeviceCollection_Item(Outputs, Index, &Device)) && SUCCEEDED(IMMDevice_GetId(Device, &Id)))
        Found = (DWORD)lstrlenW(Id) < Count && lstrcpynW(Buffer, Id, Count) != NULL;
    if (Id)
        CoTaskMemFree(Id);
    if (Device)
        IMMDevice_Release(Device);
    return Found;
}

static IPropertyStore *
OpenOutputStore(IMMDeviceEnumerator *Enumerator, PCWSTR Id)
{
    IMMDevice *Device = NULL;
    IPropertyStore *Store = NULL;

    if (SUCCEEDED(IMMDeviceEnumerator_GetDevice(Enumerator, Id, &Device)) &&
        FAILED(IMMDevice_OpenPropertyStore(Device, STGM_READWRITE, &Store)))
        Store = NULL;
    if (Device)
        IMMDevice_Release(Device);
    return Store;
}

static PSECURITY_DESCRIPTOR
DenyDefaultOutputWrites(VOID)
{
    SID_IDENTIFIER_AUTHORITY World = { SECURITY_WORLD_SID_AUTHORITY };
    SECURITY_DESCRIPTOR Descriptor;
    ULONG Acl[32];
    PSECURITY_DESCRIPTOR Saved = NULL;
    PSID Everyone = NULL;
    DWORD Size = 0;
    BOOL Denied = FALSE;
    HKEY Key;

    if (RegCreateKeyExW(HKEY_CURRENT_USER, CONTROL_CENTER_OUTPUT_KEY, 0, NULL, 0, READ_CONTROL | WRITE_DAC, NULL, &Key,
                        NULL) != ERROR_SUCCESS)
        return NULL;
    if (RegGetKeySecurity(Key, DACL_SECURITY_INFORMATION, NULL, &Size) == ERROR_INSUFFICIENT_BUFFER)
        Saved = HeapAlloc(GetProcessHeap(), 0, Size);
    if (Saved && RegGetKeySecurity(Key, DACL_SECURITY_INFORMATION, Saved, &Size) == ERROR_SUCCESS &&
        AllocateAndInitializeSid(&World, 1, SECURITY_WORLD_RID, 0, 0, 0, 0, 0, 0, 0, &Everyone) &&
        InitializeAcl((PACL)Acl, sizeof(Acl), ACL_REVISION) &&
        AddAccessAllowedAce((PACL)Acl, ACL_REVISION, KEY_READ | WRITE_DAC, Everyone) &&
        InitializeSecurityDescriptor(&Descriptor, SECURITY_DESCRIPTOR_REVISION) &&
        SetSecurityDescriptorDacl(&Descriptor, TRUE, (PACL)Acl, FALSE))
        Denied = RegSetKeySecurity(Key, DACL_SECURITY_INFORMATION, &Descriptor) == ERROR_SUCCESS;
    if (Everyone)
        FreeSid(Everyone);
    RegCloseKey(Key);
    if (!Denied && Saved)
    {
        HeapFree(GetProcessHeap(), 0, Saved);
        Saved = NULL;
    }
    return Saved;
}

static BOOL
AllowDefaultOutputWrites(PSECURITY_DESCRIPTOR Saved)
{
    HKEY Key;
    BOOL Allowed = FALSE;

    if (RegOpenKeyExW(HKEY_CURRENT_USER, CONTROL_CENTER_OUTPUT_KEY, 0, WRITE_DAC, &Key) == ERROR_SUCCESS)
    {
        Allowed = RegSetKeySecurity(Key, DACL_SECURITY_INFORMATION, Saved) == ERROR_SUCCESS;
        RegCloseKey(Key);
    }
    HeapFree(GetProcessHeap(), 0, Saved);
    return Allowed;
}

static ULONG *
PrintFlyoutStrip(HWND Flyout, LONG Left, LONG Top, LONG Cx, LONG Cy)
{
    RECT Client;
    HBITMAP Bitmap = NULL;
    ULONG *Bits, *Strip;

    UpdateWindow(Flyout);
    if (Left < 0 || Top < 0 || Cx <= 0 || Cy <= 0 || !GetClientRect(Flyout, &Client) || Left + Cx > Client.right ||
        Top + Cy > Client.bottom)
        return NULL;
    Bits = PrintLauncher(Flyout, &Client, &Bitmap);
    Strip = Bits ? (ULONG *)HeapAlloc(GetProcessHeap(), 0, (SIZE_T)Cx * (SIZE_T)Cy * sizeof(ULONG)) : NULL;
    for (LONG Y = 0; Strip && Y < Cy; Y++)
    {
        for (LONG X = 0; X < Cx; X++)
            Strip[Y * Cx + X] = Bits[(Top + Y) * Client.right + Left + X] & 0xFFFFFF;
    }
    if (Bitmap)
        DeleteObject(Bitmap);
    return Strip;
}

static LONG
FlyoutHeight(HWND Flyout)
{
    RECT Rect = { 0 };

    GetWindowRect(Flyout, &Rect);
    return Rect.bottom - Rect.top;
}

static VOID
OpenControlCenterOutputs(HWND Flyout, LONG Width, LONG SoundTop, UINT Dpi)
{
    ClickClient(Flyout, Width - MulDiv(12 + 12 + 8, Dpi, 96), SoundTop + MulDiv(10 + 9, Dpi, 96));
}

static POINT
ControlCenterOutputRow(LONG Width, LONG SoundTop, UINT Row, UINT Dpi)
{
    POINT Point = { Width / 2, SoundTop + MulDiv(74 + 18, Dpi, 96) + (LONG)Row * MulDiv(36, Dpi, 96) };

    return Point;
}

static UINT
ControlCenterOutputRows(const RECT *Work, LONG Height, UINT Count, UINT Dpi)
{
    LONG Row = MulDiv(36, Dpi, 96), Free = Work->bottom - Work->top - MulDiv(4 + 12, Dpi, 96) - Height;
    UINT Rows = Free >= Row ? (UINT)(Free / Row) : 0;

    return min(Rows, min(Count, CONTROL_CENTER_OUTPUT_ROWS));
}

static VOID
TestDockControlCenterOutputRefused(HWND Flyout, LONG Width, LONG Height, LONG SoundTop, IMMDeviceEnumerator *Enumerator,
                                   PCWSTR Default, PCWSTR Chosen, UINT Row, UINT Dpi)
{
    static WCHAR Marker[] = L"Refused Output";
    IPropertyStore *Store = OpenOutputStore(Enumerator, Chosen);
    PROPVARIANT Saved, Value;
    SAVED_DEFAULT_OUTPUT Setting;
    PSECURITY_DESCRIPTOR Allowed;
    WCHAR Now[256];
    LONG Left = MulDiv(12 + 12 + 60, Dpi, 96), Top = SoundTop + MulDiv(10, Dpi, 96);
    LONG Cx = Width - MulDiv(12 + 12 + 20 + 4, Dpi, 96) - Left, Cy = MulDiv(18, Dpi, 96), Changed = 0;
    ULONG *Before = NULL, *After = NULL;
    POINT Point = ControlCenterOutputRow(Width, SoundTop, Row, Dpi);

    PropVariantInit(&Saved);
    if (!Store || FAILED(Store->lpVtbl->GetValue(Store, &PKEY_Device_DeviceDesc, &Saved)) || Saved.vt != VT_LPWSTR ||
        !SaveDefaultOutput(&Setting))
    {
        skip("No writable output description, a refused output choice is not checked\n");
        PropVariantClear(&Saved);
        if (Store)
            Store->lpVtbl->Release(Store);
        return;
    }
    Before = PrintFlyoutStrip(Flyout, Left, Top, Cx, Cy);
    PropVariantInit(&Value);
    Value.vt = VT_LPWSTR;
    Value.pwszVal = Marker;
    ok(SUCCEEDED(Store->lpVtbl->SetValue(Store, &PKEY_Device_DeviceDesc, &Value)),
       "The description of output %ls could not be changed\n", Chosen);
    Allowed = DenyDefaultOutputWrites();
    ok(Allowed != NULL, "Writes to the default output setting could not be refused\n");
    if (Allowed)
    {
        OpenControlCenterOutputs(Flyout, Width, SoundTop, Dpi);
        ClickClient(Flyout, Point.x, Point.y);
        ok(AllowDefaultOutputWrites(Allowed), "Writes to the default output setting could not be allowed again\n");
        After = PrintFlyoutStrip(Flyout, Left, Top, Cx, Cy);
        ok(Before && After, "The control centre could not be printed\n");
        for (LONG i = 0; Before && After && i < Cx * Cy; i++)
            Changed += Before[i] != After[i];
        ok(Changed == 0, "The control centre names an output it could not make the default, %ld pixels of the output "
           "name changed\n", Changed);
        ok(IsDefaultOutput(&Setting), "A refused write changed the default output setting\n");
        ok(GetDefaultOutputId(Enumerator, Now, _countof(Now)) && !wcscmp(Now, Default),
           "The default output is %ls after a refused choice instead of %ls\n", Now, Default);
        ok(FlyoutHeight(Flyout) == Height, "The output list of the control centre stayed open after a refused choice "
           "(%ld pixels high instead of %ld)\n", FlyoutHeight(Flyout), Height);
    }
    ok(SUCCEEDED(Store->lpVtbl->SetValue(Store, &PKEY_Device_DeviceDesc, &Saved)),
       "The description of output %ls could not be restored\n", Chosen);
    if (Before)
        HeapFree(GetProcessHeap(), 0, Before);
    if (After)
        HeapFree(GetProcessHeap(), 0, After);
    PropVariantClear(&Saved);
    Store->lpVtbl->Release(Store);
}

static VOID
TestDockControlCenterOutputScroll(HWND Flyout, LONG Width, LONG Height, LONG SoundTop, IMMDeviceCollection *Outputs,
                                  UINT Rows, UINT Dpi)
{
    WCHAR First[256], Last[256], Written[256];
    RECT Work, Small, Rect;
    LONG Row = MulDiv(36, Dpi, 96);
    POINT Point = ControlCenterOutputRow(Width, SoundTop, 0, Dpi), Screen = Point;

    if (Rows < 2 || !GetOutputId(Outputs, 0, First, _countof(First)) ||
        !GetOutputId(Outputs, Rows - 1, Last, _countof(Last)) || !SystemParametersInfoW(SPI_GETWORKAREA, 0, &Work, 0))
    {
        skip("Fewer than two audio outputs, the scrolling of the control centre's output list is not checked\n");
        return;
    }
    Small = Work;
    Small.top = Work.bottom - Height - MulDiv(4 + 12, Dpi, 96) - Row / 2;
    if (!SystemParametersInfoW(SPI_SETWORKAREA, 0, &Small, 0))
    {
        ok(0, "The work area could not be reduced below one output row\n");
        return;
    }
    OpenControlCenterOutputs(Flyout, Width, SoundTop, Dpi);
    if (GetWindowRect(Flyout, &Rect))
    {
        ok(Rect.bottom - Rect.top == Height, "With no room for an output row the control centre grew from %ld to %ld\n",
           Height, Rect.bottom - Rect.top);
        ok(Rect.top >= Small.top, "The control centre starts at %ld, above the work area at %ld\n", Rect.top, Small.top);
        if (Rect.bottom - Rect.top > Height)
            OpenControlCenterOutputs(Flyout, Width, SoundTop, Dpi);
    }
    else
        ok(0, "Could not read the control centre bounds\n");

    Small.top -= Row;
    if (!SystemParametersInfoW(SPI_SETWORKAREA, 0, &Small, 0))
    {
        ok(0, "The work area could not be set to fit one output row\n");
        goto Restore;
    }
    OpenControlCenterOutputs(Flyout, Width, SoundTop, Dpi);
    GetWindowRect(Flyout, &Rect);
    ok(Rect.bottom - Rect.top == Height + Row, "In a work area with room for one output row, the output list of the "
       "control centre made it %ld pixels high instead of %ld\n", Rect.bottom - Rect.top, Height + Row);
    ok(Rect.top >= Small.top, "The control centre starts at %ld, above the work area at %ld\n", Rect.top, Small.top);
    ClickClient(Flyout, Point.x, Point.y);
    ok(ReadDefaultOutput(Written, _countof(Written)) == ERROR_SUCCESS && !wcscmp(Written, First),
       "The first row of the control centre's output list chose %ls instead of the first output %ls\n", Written, First);
    OpenControlCenterOutputs(Flyout, Width, SoundTop, Dpi);
    ClientToScreen(Flyout, &Screen);
    for (UINT i = 1; i < Rows; i++)
        SendMessageW(Flyout, WM_MOUSEWHEEL, MAKEWPARAM(0, (WORD)-WHEEL_DELTA), MAKELPARAM(Screen.x, Screen.y));
    ClickClient(Flyout, Point.x, Point.y);
    ok(ReadDefaultOutput(Written, _countof(Written)) == ERROR_SUCCESS && !wcscmp(Written, Last),
       "Scrolled to its end, the first row of the control centre's output list chose %ls instead of output %u, %ls\n",
       Written, Rows - 1, Last);
    ok(FlyoutHeight(Flyout) == Height, "The output list of the control centre stayed open after an output was chosen "
       "(%ld pixels high instead of %ld)\n", FlyoutHeight(Flyout), Height);

Restore:
    ok(SystemParametersInfoW(SPI_SETWORKAREA, 0, &Work, 0), "The work area could not be restored\n");
}

static VOID
TestDockControlCenterOutputs(HWND Flyout, LONG Width, LONG Height, LONG SoundTop, UINT Dpi)
{
    IMMDeviceEnumerator *Enumerator = NULL;
    IMMDeviceCollection *Outputs = NULL;
    SAVED_DEFAULT_OUTPUT Saved;
    WCHAR Default[256], Chosen[256], Id[256], Written[256];
    UINT Count = 0, Rows = 0, Target = 0;
    LONG Row = MulDiv(36, Dpi, 96);
    BOOL bCom = SUCCEEDED(CoInitializeEx(NULL, COINIT_APARTMENTTHREADED));
    RECT Rect = { 0 }, Work;
    POINT Point;

    if (FAILED(CoCreateInstance(&CLSID_MMDeviceEnumerator, NULL, CLSCTX_INPROC_SERVER, &IID_IMMDeviceEnumerator,
                                (void **)&Enumerator)) ||
        FAILED(IMMDeviceEnumerator_EnumAudioEndpoints(Enumerator, eRender, DEVICE_STATE_ACTIVE, &Outputs)) ||
        FAILED(IMMDeviceCollection_GetCount(Outputs, &Count)) || Count == 0 ||
        !GetDefaultOutputId(Enumerator, Default, _countof(Default)) ||
        !SystemParametersInfoW(SPI_GETWORKAREA, 0, &Work, 0))
    {
        skip("No active audio output, the control centre's output list is not checked\n");
        Count = 0;
    }
    else if (!SaveDefaultOutput(&Saved))
    {
        skip("The default output setting cannot be read (error %ld), the control centre's output list is not "
             "checked\n", Saved.Error);
        Count = 0;
    }
    Rows = Count ? ControlCenterOutputRows(&Work, Height, Count, Dpi) : 0;
    Chosen[0] = UNICODE_NULL;
    for (UINT i = 0; i < Rows && !Chosen[0]; i++)
    {
        if (GetOutputId(Outputs, i, Id, _countof(Id)) && (Count == 1 || wcscmp(Id, Default) != 0))
        {
            Target = i;
            lstrcpynW(Chosen, Id, _countof(Chosen));
        }
    }
    if (Count)
    {
        SendMessageW(Flyout, WM_TIMER, CONTROL_CENTER_AUDIO_TIMER, 0);
        ok(FlyoutHeight(Flyout) == Height, "The control centre is %ld pixels high once its sound state is read, "
           "instead of %ld\n", FlyoutHeight(Flyout), Height);
    }
    if (Count > 1 && Chosen[0])
        TestDockControlCenterOutputRefused(Flyout, Width, Height, SoundTop, Enumerator, Default, Chosen, Target, Dpi);
    if (Count && Chosen[0])
    {
        OpenControlCenterOutputs(Flyout, Width, SoundTop, Dpi);
        GetWindowRect(Flyout, &Rect);
        ok(Rect.bottom - Rect.top == Height + (LONG)Rows * Row,
           "Clicking the sound output of the control centre left it %ld pixels high instead of %ld with a row for %u of "
           "its %u outputs\n", Rect.bottom - Rect.top, Height + (LONG)Rows * Row, Rows, Count);
        ok(Rect.top >= Work.top, "The output list moved the control centre to %ld, above the work area at %ld\n",
           Rect.top, Work.top);
    }
    if (Count && Chosen[0] && Rect.bottom - Rect.top == Height + (LONG)Rows * Row)
    {
        Point = ControlCenterOutputRow(Width, SoundTop, Target, Dpi);
        ClickClient(Flyout, Point.x, Point.y);
        ok(FlyoutHeight(Flyout) == Height, "The output list of the control centre stayed open after an output was "
           "chosen (%ld pixels high instead of %ld)\n", FlyoutHeight(Flyout), Height);
        ok(ReadDefaultOutput(Written, _countof(Written)) == ERROR_SUCCESS && !wcscmp(Written, Chosen),
           "Choosing output %u of the control centre made %ls the default output instead of %ls\n", Target,
           Written[0] ? Written : L"no device", Chosen);
        ok(GetDefaultOutputId(Enumerator, Default, _countof(Default)) && !wcscmp(Default, Chosen),
           "The default audio output is %ls after output %u (%ls) was chosen in the control centre\n", Default, Target,
           Chosen);
    }
    if (Count)
    {
        TestDockControlCenterOutputScroll(Flyout, Width, Height, SoundTop, Outputs, min(Count, CONTROL_CENTER_OUTPUT_ROWS),
                                          Dpi);
        RestoreDefaultOutput(&Saved);
    }
    if (Outputs)
        IMMDeviceCollection_Release(Outputs);
    if (Enumerator)
        IMMDeviceEnumerator_Release(Enumerator);
    if (bCom)
        CoUninitialize();
}

static VOID
ChooseControlCenterOutput(HWND Flyout, LONG Width, LONG SoundTop, UINT Index, UINT Dpi)
{
    POINT Point = ControlCenterOutputRow(Width, SoundTop, Index, Dpi);

    OpenControlCenterOutputs(Flyout, Width, SoundTop, Dpi);
    ClickClient(Flyout, Point.x, Point.y);
}

static BOOL
OutputNameContains(IMMDeviceEnumerator *Enumerator, PCWSTR Id, PCWSTR Text)
{
    IMMDevice *Device = NULL;
    IPropertyStore *Store = NULL;
    PROPVARIANT Name;
    BOOL Found = FALSE;

    PropVariantInit(&Name);
    if (SUCCEEDED(IMMDeviceEnumerator_GetDevice(Enumerator, Id, &Device)) &&
        SUCCEEDED(IMMDevice_OpenPropertyStore(Device, STGM_READ, &Store)) &&
        SUCCEEDED(Store->lpVtbl->GetValue(Store, &PKEY_Device_FriendlyName, &Name)) && Name.vt == VT_LPWSTR)
        Found = wcsstr(Name.pwszVal, Text) != NULL;
    PropVariantClear(&Name);
    if (Store)
        Store->lpVtbl->Release(Store);
    if (Device)
        IMMDevice_Release(Device);
    return Found;
}

static LONG
CountChangedPixels(const ULONG *Before, const ULONG *After, LONG Count)
{
    LONG Changed = 0;

    for (LONG i = 0; Before && After && i < Count; i++)
        Changed += Before[i] != After[i];
    return Changed;
}

static VOID
TestDockControlCenterLongOutputName(HWND Flyout, LONG Width, LONG SoundTop, UINT Dpi)
{
    static WCHAR LongName[] = L"Digital Audio Output With A Deliberately Long Endpoint Description";
    IMMDeviceEnumerator *Enumerator = NULL;
    IMMDeviceCollection *Outputs = NULL;
    IPropertyStore *Store = NULL;
    SAVED_DEFAULT_OUTPUT Setting;
    PROPVARIANT Saved, Value, Restored;
    WCHAR Default[256], Id[256], Written[256];
    UINT Count = 0, Index;
    LONG Left = MulDiv(12 + 12, Dpi, 96), Top = SoundTop + MulDiv(10, Dpi, 96);
    LONG Cx = MulDiv(40, Dpi, 96), Cy = MulDiv(18, Dpi, 96);
    LONG NameLeft = MulDiv(12 + 12 + 60, Dpi, 96), NameCx = Width - MulDiv(12 + 12 + 20 + 4, Dpi, 96) - NameLeft;
    ULONG *Title, *Name, *LongTitle, *LongNameStrip;
    BOOL bCom = SUCCEEDED(CoInitializeEx(NULL, COINIT_APARTMENTTHREADED));

    PropVariantInit(&Saved);
    PropVariantInit(&Restored);
    if (SUCCEEDED(CoCreateInstance(&CLSID_MMDeviceEnumerator, NULL, CLSCTX_INPROC_SERVER, &IID_IMMDeviceEnumerator,
                                   (void **)&Enumerator)) &&
        GetDefaultOutputId(Enumerator, Default, _countof(Default)) &&
        SUCCEEDED(IMMDeviceEnumerator_EnumAudioEndpoints(Enumerator, eRender, DEVICE_STATE_ACTIVE, &Outputs)) &&
        SUCCEEDED(IMMDeviceCollection_GetCount(Outputs, &Count)))
        Store = OpenOutputStore(Enumerator, Default);
    if (!Store || FAILED(Store->lpVtbl->GetValue(Store, &PKEY_Device_DeviceDesc, &Saved)) || Saved.vt != VT_LPWSTR ||
        !SaveDefaultOutput(&Setting))
    {
        skip("No writable audio output description, the output name of the control centre is not checked\n");
        Count = 0;
    }
    for (Index = 0; Index < Count && Index < CONTROL_CENTER_OUTPUT_ROWS; Index++)
    {
        if (GetOutputId(Outputs, Index, Id, _countof(Id)) && !wcscmp(Id, Default))
            break;
    }
    if (Index < Count && Index < CONTROL_CENTER_OUTPUT_ROWS)
    {
        ChooseControlCenterOutput(Flyout, Width, SoundTop, Index, Dpi);
        Title = PrintFlyoutStrip(Flyout, Left, Top, Cx, Cy);
        Name = PrintFlyoutStrip(Flyout, NameLeft, Top, NameCx, Cy);
        PropVariantInit(&Value);
        Value.vt = VT_LPWSTR;
        Value.pwszVal = LongName;
        ok(SUCCEEDED(Store->lpVtbl->SetValue(Store, &PKEY_Device_DeviceDesc, &Value)),
           "The description of the default output could not be changed\n");
        ok(OutputNameContains(Enumerator, Default, LongName), "The name of the default output does not carry the "
           "description \"%ls\"\n", LongName);
        ChooseControlCenterOutput(Flyout, Width, SoundTop, Index, Dpi);
        LongTitle = PrintFlyoutStrip(Flyout, Left, Top, Cx, Cy);
        LongNameStrip = PrintFlyoutStrip(Flyout, NameLeft, Top, NameCx, Cy);
        ok(ReadDefaultOutput(Written, _countof(Written)) == ERROR_SUCCESS && !wcscmp(Written, Default),
           "Choosing output %u of the control centre made %ls the default output instead of %ls\n", Index,
           Written[0] ? Written : L"no device", Default);
        ok(Title && Name && LongTitle && LongNameStrip, "The control centre could not be printed\n");
        ok(CountChangedPixels(Name, LongNameStrip, NameCx * Cy) > 0,
           "The control centre still shows the previous output name after the description became \"%ls\"\n", LongName);
        ok(CountChangedPixels(Title, LongTitle, Cx * Cy) == 0,
           "The output name \"%ls\" is drawn over the title of the control centre's sound card, %ld of its pixels "
           "changed\n", LongName, CountChangedPixels(Title, LongTitle, Cx * Cy));
        ok(SUCCEEDED(Store->lpVtbl->SetValue(Store, &PKEY_Device_DeviceDesc, &Saved)),
           "The description of the default output could not be restored\n");
        ok(SUCCEEDED(Store->lpVtbl->GetValue(Store, &PKEY_Device_DeviceDesc, &Restored)) && Restored.vt == VT_LPWSTR &&
               !wcscmp(Restored.pwszVal, Saved.pwszVal),
           "The description of the default output is not back to \"%ls\"\n", Saved.pwszVal);
        ChooseControlCenterOutput(Flyout, Width, SoundTop, Index, Dpi);
        RestoreDefaultOutput(&Setting);
        if (Title)
            HeapFree(GetProcessHeap(), 0, Title);
        if (Name)
            HeapFree(GetProcessHeap(), 0, Name);
        if (LongTitle)
            HeapFree(GetProcessHeap(), 0, LongTitle);
        if (LongNameStrip)
            HeapFree(GetProcessHeap(), 0, LongNameStrip);
    }
    PropVariantClear(&Restored);
    PropVariantClear(&Saved);
    if (Store)
        Store->lpVtbl->Release(Store);
    if (Outputs)
        IMMDeviceCollection_Release(Outputs);
    if (Enumerator)
        IMMDeviceEnumerator_Release(Enumerator);
    if (bCom)
        CoUninitialize();
}

static VOID
TestTaskbarDockControlCenter(HWND Tray, const MONITORINFO *Monitor, UINT Dpi)
{
    WNDCLASSW Class = { 0 };
    HWND Flyout, Popup, Session;
    RECT Rect, Work;
    LONG Width, Height, Tiles, Display;

    Class.lpfnWndProc = MediaSessionProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = L"LiberNTMediaSession";
    RegisterClassW(&Class);
    Session = CreateWindowExW(0, Class.lpszClassName, L"Blue Hour\nLiber Ensemble", 0, 0, 0, 0, 0, HWND_MESSAGE, NULL,
                              Class.hInstance, NULL);
    ok(Session != NULL, "The media session could not be created\n");
    if (Session)
    {
        SetPropW(Session, L"LiberNTMediaStatus", (HANDLE)(ULONG_PTR)4);
        SetPropW(Session, L"LiberNTMediaTick", (HANDLE)(ULONG_PTR)GetTickCount());
    }
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &Work, 0);
    AllowSetForegroundWindow(ASFW_ANY);
    SendMessageW(Tray, WM_HOTKEY, 0x20a, MAKELPARAM(MOD_WIN, 'A'));
    Flyout = FindWindowW(L"TrayQuickSettingsFlyout", NULL);
    Popup = FindWindowW(L"PlasmaSystemTray", NULL);
    ok(!Popup || !IsWindowVisible(Popup), "Win+A over the dock opened the Plasma system tray\n");
    ok(Flyout && IsWindowVisible(Flyout), "Win+A over the dock did not open the control centre\n");
    if (Flyout && IsWindowVisible(Flyout))
    {
        GetWindowRect(Flyout, &Rect);
        Width = Rect.right - Rect.left;
        Height = Rect.bottom - Rect.top;
        Tiles = MulDiv(12 + 150 + 8 + 80 + 8 + 76 + 8 + 32 + 12, Dpi, 96);
        Display = MulDiv(80 + 8, Dpi, 96);
        ok(Width == MulDiv(384, Dpi, 96), "The control centre is %ld pixels wide instead of the spec's 384\n", Width);
        ok(Monitor->rcMonitor.right - Rect.right == MulDiv(12, Dpi, 96) &&
               Work.bottom - Rect.bottom == MulDiv(4, Dpi, 96),
           "The control centre ends %ld from the right and %ld above the dock band instead of the spec's 12 and 4\n",
           Monitor->rcMonitor.right - Rect.right, Work.bottom - Rect.bottom);
        ok(Height == Tiles || Height == Tiles + Display,
           "The control centre is %ld pixels high instead of the spec's tiles, sound and media cards and footer, %ld, "
           "or %ld with the display card\n", Height, Tiles, Tiles + Display);
        if (Session)
        {
            g_cMediaCommands = 0;
            ClickClient(Flyout, Width - MulDiv(12 + 12 + 34 + 16, Dpi, 96),
                        Height - MulDiv(12 + 32 + 8 + 76 - 22 - 16, Dpi, 96));
            PumpMediaSession(Session);
            ok(g_cMediaCommands == 1 && g_MediaCommands[0] == APPCOMMAND_MEDIA_PLAY_PAUSE,
               "The play button of the control centre's media card sent %u commands, the first %u\n", g_cMediaCommands,
               g_cMediaCommands ? g_MediaCommands[0] : 0);
            TestDockControlCenterMediaState(Flyout, Session, Dpi);
            TestDockControlCenterMediaRelayout(Flyout, &Session, Dpi);
        }
        TestDockControlCenterOutputs(Flyout, Width, Height,
                                     MulDiv(12 + 150 + 8, Dpi, 96) + (Height == Tiles + Display ? Display : 0), Dpi);
        TestDockControlCenterLongOutputName(Flyout, Width,
                                            MulDiv(12 + 150 + 8, Dpi, 96) + (Height == Tiles + Display ? Display : 0),
                                            Dpi);
    }
    SendMessageW(Tray, WM_HOTKEY, 0x20a, MAKELPARAM(MOD_WIN, 'A'));
    if (Session)
        DestroyWindow(Session);
}

static VOID
SetSelectionValue(PCWSTR Name, PCWSTR Value)
{
    HKEY Key;

    if (RegCreateKeyExW(HKEY_CURRENT_USER, LNT_THEME_KEY, 0, NULL, 0, KEY_SET_VALUE, NULL, &Key, NULL) != ERROR_SUCCESS)
        return;
    if (Value)
        RegSetValueExW(Key, Name, 0, REG_SZ, (const BYTE *)Value, (lstrlenW(Value) + 1) * sizeof(WCHAR));
    else
        RegDeleteValueW(Key, Name);
    RegCloseKey(Key);
}

static VOID CALLBACK
SettingsShownProc(HWINEVENTHOOK Hook, DWORD Event, HWND Window, LONG Object, LONG Child, DWORD Thread, DWORD Time)
{
}

static BOOL
WaitShown(BOOL (*Shown)(PVOID), PVOID Context)
{
    HWINEVENTHOOK Hook;
    DWORD Start = GetTickCount();
    BOOL Found;
    MSG Message;

    if (Shown(Context))
        return TRUE;
    Hook = SetWinEventHook(EVENT_OBJECT_SHOW, EVENT_OBJECT_HIDE, NULL, SettingsShownProc, 0, 0, WINEVENT_OUTOFCONTEXT);
    while (!(Found = Shown(Context)))
    {
        DWORD Elapsed = GetTickCount() - Start;

        if (Elapsed >= 20000 ||
            MsgWaitForMultipleObjects(0, NULL, FALSE, 20000 - Elapsed, QS_ALLINPUT) != WAIT_OBJECT_0)
            break;
        while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
            DispatchMessageW(&Message);
    }
    if (Hook)
        UnhookWinEvent(Hook);
    return Found;
}

static BOOL
WindowHidden(PVOID Context)
{
    return !IsWindowVisible((HWND)Context);
}

static VOID
CheckAdaptiveGlass(HWND Window, PCSTR Name)
{
    typedef HRESULT(WINAPI * PFN_OPEN_ACTIVE)(DWORD, HLNTSTYLE *);
    typedef HRESULT(WINAPI * PFN_LUMA)(HLNTSTYLE, const RECT *, HWND, PULONG);
    typedef HRESULT(WINAPI * PFN_ADAPTIVE)(HLNTSTYLE, PCWSTR, ULONG, COLORREF *, PULONG);
    typedef VOID(WINAPI * PFN_CLOSE)(HLNTSTYLE);
    HMODULE Engine = LoadLibraryW(L"lnttheme.dll");
    PFN_OPEN_ACTIVE pOpen = Engine ? (PFN_OPEN_ACTIVE)GetProcAddress(Engine, "LntThemeOpenActiveStyle") : NULL;
    PFN_LUMA pLuma = Engine ? (PFN_LUMA)GetProcAddress(Engine, "LntThemeGetBackdropLuma") : NULL;
    PFN_ADAPTIVE pAdaptive = Engine ? (PFN_ADAPTIVE)GetProcAddress(Engine, "LntThemeGetAdaptiveGlass") : NULL;
    PFN_CLOSE pClose = Engine ? (PFN_CLOSE)GetProcAddress(Engine, "LntThemeCloseStyle") : NULL;
    HLNTSTYLE Style = NULL;
    COLORREF Tint = 0;
    ULONG Luma = 0, Alpha = 0;
    ULONG_PTR Colorization = (ULONG_PTR)GetPropW(Window, DWM_PROP_BACKDROP_COLORIZATION) - 1;
    ULONG_PTR Opacity = (ULONG_PTR)GetPropW(Window, DWM_PROP_BACKDROP_OPACITY) - 1;
    RECT Rect;

    ok(pOpen && pLuma && pAdaptive && pClose, "lnttheme.dll misses the adaptive glass exports\n");
    if (pOpen && pLuma && pAdaptive && pClose && pOpen(LNT_STYLE_TRANSLUCENT, &Style) == S_OK && Style)
    {
        GetWindowRect(Window, &Rect);
        ok(pLuma(Style, &Rect, NULL, &Luma) == S_OK && pAdaptive(Style, L"dialogs/background", Luma, &Tint, &Alpha) == S_OK,
           "The Earzu style gives no adaptive glass for the %s\n", Name);
        ok(Colorization == Tint && Opacity == Alpha,
           "The %s glass tints 0x%06Ix at opacity %Iu instead of the spec's adaptive 0x%06lx at %lu for luma %lu\n", Name,
           (size_t)Colorization, (size_t)Opacity, (ULONG)Tint, Alpha, Luma);
        pClose(Style);
    }
    if (Engine)
        FreeLibrary(Engine);
}

static VOID
CheckEarzuOpenMotion(HWND Window, PCSTR Name, UINT Dpi)
{
    ULONG_PTR Request = (ULONG_PTR)GetPropW(Window, DWM_PROP_TRANSITION);
    ULONG_PTR From = (ULONG_PTR)GetPropW(Window, DWM_PROP_TRANSITION_FROM_LT);
    LONG FromX = (LONG)(From & 0xFFFF) - 0x8000, FromY = (LONG)((From >> 16) & 0xFFFF) - 0x8000;
    RECT Rect;

    GetWindowRect(Window, &Rect);
    ok(((Request >> 16) & 0xFF) * DWM_TRANSITION_UNIT_MS == 300 && (Request & 0xFF) == 0 &&
           ((Request >> 8) & 0xFF) == 255,
       "The %s opens over %lu ms from alpha %lu instead of the spec's flyout-in, 300 ms from transparent\n", Name,
       (ULONG)(((Request >> 16) & 0xFF) * DWM_TRANSITION_UNIT_MS), (ULONG)(Request & 0xFF));
    ok(From && FromX == Rect.left && FromY == Rect.top + MulDiv(32, Dpi, 96),
       "The %s slides in from %ld,%ld instead of 32 px below its place %ld,%ld\n", Name, FromX, FromY, Rect.left,
       Rect.top);
    ok((ULONG_PTR)GetPropW(Window, DWM_PROP_TRANSITION_CURVE) == DWM_TRANSITION_CURVE(26, 230, 51, 255),
       "The %s eases with curve 0x%08Ix instead of the spec's --ease-out cubic-bezier(.1, .9, .2, 1)\n", Name,
       (size_t)GetPropW(Window, DWM_PROP_TRANSITION_CURVE));
}

static VOID
WriteDockEarzuTheme(VOID)
{
    static const char Defaults[] = "[kdeglobals][General]\nColorScheme=Earzu\n\n[plasmarc][Theme]\nname=earzu\n";
    static const char Layout[] =
        "var dock = new Panel\ndock.location = \"bottom\"\ndock.alignment = \"center\"\ndock.lengthMode = \"fit\"\n"
        "dock.height = 60\ndock.addWidget(\"org.libernt.earzu.start\")\ndock.addWidget(\"org.kde.plasma.icontasks\")\n\n"
        "var tray = new Panel\ntray.location = \"bottom\"\ntray.alignment = \"right\"\ntray.lengthMode = \"fit\"\n"
        "tray.height = 52\ntray.addWidget('org.kde.plasma.systemtray')\ntray.addWidget(\"org.kde.plasma.digitalclock\")\n";
    WCHAR Root[MAX_PATH], Path[MAX_PATH];

    ExpandEnvironmentStringsW(L"%LOCALAPPDATA%\\KDE", Root, _countof(Root));
    CreateDirectoryW(Root, NULL);
    wsprintfW(Path, L"%s\\plasma", Root);
    CreateDirectoryW(Path, NULL);
    wsprintfW(Path, L"%s\\plasma\\look-and-feel", Root);
    CreateDirectoryW(Path, NULL);
    wsprintfW(Path, L"%s\\plasma\\look-and-feel\\org.lnttest.dockearzu", Root);
    CreateDirectoryW(Path, NULL);
    wsprintfW(Path, L"%s\\plasma\\look-and-feel\\org.lnttest.dockearzu\\metadata.json", Root);
    WriteFile2(Path, FixtureMetadata, sizeof(FixtureMetadata) - 1);
    wsprintfW(Path, L"%s\\plasma\\look-and-feel\\org.lnttest.dockearzu\\contents", Root);
    CreateDirectoryW(Path, NULL);
    wsprintfW(Path, L"%s\\plasma\\look-and-feel\\org.lnttest.dockearzu\\contents\\defaults", Root);
    WriteFile2(Path, Defaults, sizeof(Defaults) - 1);
    wsprintfW(Path, L"%s\\plasma\\look-and-feel\\org.lnttest.dockearzu\\contents\\layouts", Root);
    CreateDirectoryW(Path, NULL);
    wsprintfW(Path, L"%s\\plasma\\look-and-feel\\org.lnttest.dockearzu\\contents\\layouts\\org.kde.plasma.desktop-layout.js",
              Root);
    WriteFile2(Path, Layout, sizeof(Layout) - 1);
}

/* The notification panel opens above the calendar panel when a card fits there: 389 + 4 of calendar, two gaps of 12 and
 * 126 of panel */
static BOOL
DockNotificationsFit(const RECT *Work, UINT Dpi)
{
    return Work->bottom - Work->top >= MulDiv(389 + 4 + 2 * 12 + 126, Dpi, 96);
}

static VOID
TestTaskbarDockMaterial(HWND Tray, UINT Dpi)
{
    typedef HRESULT(WINAPI * PFN_APPLY)(PCWSTR);
    typedef HRESULT(WINAPI * PFN_CLEAR)(VOID);
    static const PCWSTR Names[3] = { LNT_THEME_VALUE_GLOBAL, LNT_THEME_VALUE_STYLE, LNT_THEME_VALUE_COLORS };
    HMODULE Engine = LoadLibraryW(L"lnttheme.dll");
    PFN_APPLY pApply = Engine ? (PFN_APPLY)GetProcAddress(Engine, "LntThemeApplyGlobalTheme") : NULL;
    PFN_CLEAR pClear = Engine ? (PFN_CLEAR)GetProcAddress(Engine, "LntThemeClearSelection") : NULL;
    ANIMATIONINFO Animation = { sizeof(Animation) }, Still = { sizeof(Still), 0 };
    NOTIFYICONDATAW Data = { sizeof(Data) };
    WCHAR Saved[3][MAX_PATH];
    BOOL Had[3];
    HWND Backdrop, Flyout, Notify = NULL, Clock = NULL, Center, Owner, Start;
    RECT Work, Behind;
    BOOL Fits;
    UINT i;

    for (i = 0; i < 3; i++)
        Had[i] = ReadSelectionValue(Names[i], Saved[i], sizeof(Saved[i]));
    if (Had[0] && pClear)
        pClear();
    SystemParametersInfoW(SPI_GETANIMATION, sizeof(Animation), &Animation, 0);
    ok(SystemParametersInfoW(SPI_SETANIMATION, sizeof(Still), &Still, 0), "The window animations could not be turned off\n");
    WriteDockEarzuTheme();
    SetSelectionValue(LNT_THEME_VALUE_GLOBAL, L"org.lnttest.dockearzu");
    SetSelectionValue(LNT_THEME_VALUE_STYLE, L"earzu");
    SetSelectionValue(LNT_THEME_VALUE_COLORS, L"Earzu");
    SendMessageW(Tray, WM_THEMECHANGED, 0, 0);
    SendMessageW(Tray, WM_APP + 0x101, 0, 0);

    SystemParametersInfoW(SPI_GETWORKAREA, 0, &Work, 0);
    Fits = DockNotificationsFit(&Work, Dpi);
    SetRect(&Behind, (Work.left + Work.right) / 2, Work.top, Work.right, Work.bottom);
    Backdrop = CreateBackdropFill(&Behind);
    ok(Backdrop != NULL, "The backdrop window could not be created\n");
    AllowSetForegroundWindow(ASFW_ANY);
    SendMessageW(Tray, WM_HOTKEY, 0x20a, MAKELPARAM(MOD_WIN, 'A'));
    Flyout = FindWindowW(L"TrayQuickSettingsFlyout", NULL);
    ok(Flyout && IsWindowVisible(Flyout), "Win+A under Earzu did not open the control centre\n");
    if (Backdrop && Flyout && IsWindowVisible(Flyout))
    {
        POINT Glass = { MulDiv(12 + 176 + 4, Dpi, 96), MulDiv(12 + 60, Dpi, 96) };
        POINT Tile = { MulDiv(12 + 176 + 8 + 100, Dpi, 96), MulDiv(12 + 6, Dpi, 96) };

        CheckTileTranslucency(Backdrop, Flyout, Glass, Tile, "control centre");
        CheckEarzuOpenMotion(Flyout, "control centre", Dpi);
        CheckAdaptiveGlass(Flyout, "control centre");
    }
    SendMessageW(Tray, WM_HOTKEY, 0x20a, MAKELPARAM(MOD_WIN, 'A'));

    Owner = CreateWindowExW(0, L"STATIC", L"lnttheme", 0, 0, 0, 0, 0, NULL, NULL, NULL, NULL);
    Data.hWnd = Owner;
    Data.uID = 32;
    Data.uFlags = NIF_ICON | NIF_TIP | NIF_INFO;
    Data.hIcon = LoadIconW(NULL, (LPCWSTR)IDI_APPLICATION);
    lstrcpyW(Data.szTip, L"lnttheme");
    lstrcpyW(Data.szInfoTitle, L"Backup finished");
    lstrcpyW(Data.szInfo, L"All files were copied.");
    if (Fits)
        ok(Owner && Shell_NotifyIconW(NIM_ADD, &Data), "The notification could not be sent\n");
    for (i = 0; Fits && i < 8; i++)
        ok(Shell_NotifyIconW(NIM_MODIFY, &Data), "Notification %u could not be sent\n", i);
    EnumWindows(FindTrayNotify, (LPARAM)&Notify);
    if (Notify)
        Clock = FindWindowExW(Notify, NULL, L"TrayClockWClass", NULL);
    ok(Clock != NULL, "The Earzu tray has no clock\n");
    if (Clock)
    {
        AllowSetForegroundWindow(ASFW_ANY);
        SendMessageW(Clock, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(2, 2));
        SendMessageW(Clock, WM_LBUTTONUP, 0, MAKELPARAM(2, 2));
        Center = FindWindowW(L"TrayNotificationCenter", NULL);
        ok((Center && IsWindowVisible(Center)) == Fits, "The Earzu clock %s\n",
           Fits ? "opened no notification panel" : "opened a notification panel that does not fit above the calendar");
        if (Fits && Center && GetWindowRect(Center, &Behind))
        {
            ok(Behind.top >= Work.top, "The notification panel starts at %ld, above the work area that starts at %ld\n",
               Behind.top, Work.top);
        }
        if (Backdrop && Center && IsWindowVisible(Center))
        {
            POINT Glass = { MulDiv(200, Dpi, 96), MulDiv(12 + 26 + 4, Dpi, 96) };
            POINT Tile = { MulDiv(348 - 12 - 40, Dpi, 96), MulDiv(12 + 26 + 6 + 2 + 4, Dpi, 96) };

            CheckTileTranslucency(Backdrop, Center, Glass, Tile, "notification panel");
            CheckEarzuOpenMotion(Center, "notification panel", Dpi);
            CheckAdaptiveGlass(Center, "notification panel");
        }
        if (FindWindowW(L"TrayCalendar", NULL))
        {
            CheckEarzuOpenMotion(FindWindowW(L"TrayCalendar", NULL), "calendar panel", Dpi);
            CheckAdaptiveGlass(FindWindowW(L"TrayCalendar", NULL), "calendar panel");
        }
        if (Fits && Center && GetWindowRect(Center, &Behind))
        {
            RECT Tall = { 0 };

            for (i = 0; i + 2 < ARRAYSIZE(Data.szInfo); i += 2)
                lstrcpyW(Data.szInfo + i, L"x\n");
            ok(Shell_NotifyIconW(NIM_MODIFY, &Data), "The tall notification could not be sent\n");
            ok(GetWindowRect(Center, &Tall) && Tall.top >= Work.top && Tall.bottom - Tall.top >= Behind.bottom - Behind.top,
               "A notification taller than the screen leaves a panel %ld pixels high at %ld instead of filling the %ld of "
               "several short ones\n", Tall.bottom - Tall.top, Tall.top, Behind.bottom - Behind.top);
        }
        SendMessageW(Clock, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(2, 2));
        SendMessageW(Clock, WM_LBUTTONUP, 0, MAKELPARAM(2, 2));
    }
    if (Owner)
    {
        Shell_NotifyIconW(NIM_DELETE, &Data);
        DestroyWindow(Owner);
    }
    AllowSetForegroundWindow(ASFW_ANY);
    SendMessageW(Tray, WM_USER + 260, 0, 0);
    Start = FindWindowW(L"StartMenu2", NULL);
    ok(Start && IsWindowVisible(Start), "The Earzu Start button opened no Start menu\n");
    if (Start && IsWindowVisible(Start))
    {
        CheckEarzuOpenMotion(Start, "Start menu", Dpi);
        CheckAdaptiveGlass(Start, "Start menu");
        SendMessageW(Start, WM_ACTIVATE, WA_INACTIVE, 0);
        ok(WaitShown(WindowHidden, Start), "The Earzu Start menu did not close when it lost activation\n");
    }
    if (Backdrop)
        DestroyWindow(Backdrop);
    for (i = 0; i < 3; i++)
        SetSelectionValue(Names[i], Had[i] ? Saved[i] : NULL);
    if (Had[0] && pApply)
        pApply(Saved[0]);
    SendMessageW(Tray, WM_THEMECHANGED, 0, 0);
    SendMessageW(Tray, WM_APP + 0x101, 0, 0);
    SystemParametersInfoW(SPI_SETANIMATION, sizeof(Animation), &Animation, 0);
}

static BOOL
SettingsWindowShown(PVOID Context)
{
    *(HWND *)Context = FindWindowW(L"LiberNTSettingsWindow", NULL);
    return *(HWND *)Context != NULL;
}

static HWND
WaitSettingsWindow(VOID)
{
    HWND Window = NULL;

    WaitShown(SettingsWindowShown, &Window);
    return Window;
}

static VOID
CloseSettingsWindow(HWND Window)
{
    DWORD ProcessId = 0;
    HANDLE Process;

    GetWindowThreadProcessId(Window, &ProcessId);
    Process = OpenProcess(SYNCHRONIZE, FALSE, ProcessId);
    PostMessageW(Window, WM_CLOSE, 0, 0);
    if (Process)
    {
        ok(WaitForSingleObject(Process, 20000) == WAIT_OBJECT_0, "The Settings app did not close\n");
        CloseHandle(Process);
    }
}

static VOID
ApplyTrayTheme(HWND Tray)
{
    SendMessageW(Tray, WM_THEMECHANGED, 0, 0);
    SendMessageW(Tray, WM_APP + 0x101, 0, 0);
}

static VOID
CheckLauncherSettings(HWND Tray, PCWSTR Class, PCSTR Layout)
{
    UINT Message = RegisterWindowMessageW(L"LiberNT.Launcher.SettingsPoint");
    DWORD_PTR Point = 0;
    HWND Menu, Settings;

    AllowSetForegroundWindow(ASFW_ANY);
    SendMessageW(Tray, WM_USER + 260, 0, 0);
    Menu = FindWindowW(Class, NULL);
    ok(Menu && IsWindowVisible(Menu), "The Start button of the %s layout opened no %ls launcher\n", Layout, Class);
    if (!Menu || !IsWindowVisible(Menu))
        return;
    SendMessageTimeoutW(Menu, Message, 0, 0, SMTO_ABORTIFHUNG, 5000, &Point);
    ok(Point != 0, "The %s launcher shows no Settings entry\n", Layout);
    if (!Point)
    {
        SendMessageW(Menu, WM_KEYDOWN, VK_ESCAPE, 0);
        return;
    }
    ClickClient(Menu, (SHORT)LOWORD(Point), (SHORT)HIWORD(Point));
    Settings = WaitSettingsWindow();
    ok(Settings != NULL, "The Settings entry of the %s launcher did not open the Settings app\n", Layout);
    if (Settings)
        CloseSettingsWindow(Settings);
}

static VOID
CheckClassicSettings(HWND Tray)
{
    WCHAR Path[MAX_PATH];
    HMODULE Explorer;
    HMENU Menu = NULL, Submenu = NULL;
    MENUITEMINFOW Item = { sizeof(Item), MIIM_SUBMENU };
    HWND Settings;
    BOOL Present = FALSE;

    ExpandEnvironmentStringsW(L"%SystemRoot%\\explorer.exe", Path, _countof(Path));
    Explorer = LoadLibraryExW(Path, NULL, LOAD_LIBRARY_AS_DATAFILE);
    ok(Explorer != NULL, "explorer.exe could not be loaded as data: %lu\n", GetLastError());
    if (Explorer)
        Menu = LoadMenuW(Explorer, MAKEINTRESOURCEW(204));
    if (Menu && GetMenuItemInfoW(GetSubMenu(Menu, 0), 508, FALSE, &Item))
        Submenu = Item.hSubMenu;
    ok(Submenu != NULL, "The classic Start menu has no Settings submenu\n");
    if (Submenu)
    {
        Present = GetMenuItemID(Submenu, 0) == 5002;
        ok(Present && GetMenuDefaultItem(Submenu, FALSE, 0) == 5002,
           "The classic Settings submenu starts with item %u and defaults to %u instead of the Settings app\n",
           GetMenuItemID(Submenu, 0), GetMenuDefaultItem(Submenu, FALSE, 0));
    }
    if (Menu)
        DestroyMenu(Menu);
    if (Explorer)
        FreeLibrary(Explorer);
    if (!Present)
        return;

    AllowSetForegroundWindow(ASFW_ANY);
    PostMessageW(Tray, WM_COMMAND, 5002, 0);
    Settings = WaitSettingsWindow();
    ok(Settings != NULL, "The classic Start menu's Settings command did not open the Settings app\n");
    if (Settings)
        CloseSettingsWindow(Settings);
}

static VOID
CheckReopenAfterDismiss(HWND Tray)
{
    HWND Button = GetDlgItem(Tray, 1140), Menu;

    ok(Button != NULL, "The default layout has no Start button\n");
    if (!Button)
        return;
    AllowSetForegroundWindow(ASFW_ANY);
    SendMessageW(Tray, WM_USER + 260, 0, 0);
    Menu = FindWindowW(L"StartMenu2", NULL);
    ok(Menu && (SendMessageW(Button, BM_GETSTATE, 0, 0) & BST_PUSHED), "The Start menu did not open\n");
    if (!Menu)
        return;
    SendMessageW(Menu, WM_ACTIVATE, WA_INACTIVE, 0);
    ok(!(SendMessageW(Button, BM_GETSTATE, 0, 0) & BST_PUSHED), "Losing activation did not dismiss the Start menu\n");
    SendMessageW(Tray, WM_USER + 260, 0, 0);
    ok(SendMessageW(Button, BM_GETSTATE, 0, 0) & BST_PUSHED,
       "A keyboard request right after the Start menu lost activation did not open it again\n");
    SendMessageW(Menu, WM_ACTIVATE, WA_INACTIVE, 0);
}

static VOID
TestLauncherSettings(VOID)
{
    static const PCWSTR Names[4] = { LNT_THEME_VALUE_GLOBAL, LNT_THEME_VALUE_STYLE, LNT_THEME_VALUE_COLORS,
                                     LNT_THEME_VALUE_LAYOUT };
    HWND Tray = FindWindowW(L"Shell_TrayWnd", NULL), Old;
    WCHAR Saved[4][MAX_PATH];
    BOOL Had[4];
    HKEY Key = NULL;
    UINT i;

    ok(Tray != NULL, "Explorer shows no taskbar\n");
    if (!Tray)
        return;
    Old = FindWindowW(L"LiberNTSettingsWindow", NULL);
    if (Old)
        CloseSettingsWindow(Old);
    for (i = 0; i < 4; i++)
        Had[i] = ReadSelectionValue(Names[i], Saved[i], sizeof(Saved[i]));
    WriteLayoutThemes();
    WriteDockEarzuTheme();
    if (RegOpenKeyExW(HKEY_CURRENT_USER, L"Software\\LiberNT\\Kickoff", 0, KEY_SET_VALUE, &Key) == ERROR_SUCCESS)
    {
        RegDeleteValueW(Key, L"Favorites");
        RegCloseKey(Key);
    }

    SetSelectionValue(LNT_THEME_VALUE_GLOBAL, L"org.lnttest.plain");
    SetSelectionValue(LNT_THEME_VALUE_LAYOUT, NULL);
    ApplyTrayTheme(Tray);
    CheckReopenAfterDismiss(Tray);
    CheckLauncherSettings(Tray, L"StartMenu2", "default");

    SetSelectionValue(LNT_THEME_VALUE_GLOBAL, L"org.lnttest.kickoff");
    SetSelectionValue(LNT_THEME_VALUE_STYLE, L"default");
    ApplyTrayTheme(Tray);
    CheckLauncherSettings(Tray, L"PlasmaKickoff", "KDE panel");

    SetSelectionValue(LNT_THEME_VALUE_GLOBAL, L"org.lnttest.dockearzu");
    SetSelectionValue(LNT_THEME_VALUE_STYLE, L"earzu");
    SetSelectionValue(LNT_THEME_VALUE_COLORS, L"Earzu");
    ApplyTrayTheme(Tray);
    CheckLauncherSettings(Tray, L"StartMenu2", "Earzu dock");

    SetSelectionValue(LNT_THEME_VALUE_LAYOUT, LNT_LAYOUT_CLASSIC);
    ApplyTrayTheme(Tray);
    CheckClassicSettings(Tray);

    for (i = 0; i < 4; i++)
        SetSelectionValue(Names[i], Had[i] ? Saved[i] : NULL);
    ApplyTrayTheme(Tray);
}

static VOID
TestTaskbarDockCalendar(HWND Tray, const MONITORINFO *Monitor, UINT Dpi)
{
    NOTIFYICONDATAW Data = { sizeof(Data) };
    WNDCLASSW Class = { 0 };
    HWND Notify = NULL, Clock = NULL, Calendar, Center, Owner = NULL;
    RECT Work, Cal, Notes;
    BOOL Fits;

    SetGlobalThemeValue(L"org.lnttest.docktray");
    SendMessageW(Tray, WM_THEMECHANGED, 0, 0);
    SendMessageW(Tray, WM_APP + 0x101, 0, 0);
    Class.lpfnWndProc = ToastOwnerProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = L"LntToastOwner";
    RegisterClassW(&Class);
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &Work, 0);
    Fits = DockNotificationsFit(&Work, Dpi);
    if (Fits)
        Owner = CreateWindowExW(0, L"LntToastOwner", L"lnttheme", 0, 0, 0, 0, 0, NULL, NULL, NULL, NULL);
    ok(Owner != NULL || !Fits, "The notification owner could not be created\n");
    if (Owner)
    {
        g_cToastEvents = 0;
        Data.hWnd = Owner;
        Data.uID = 31;
        Data.uFlags = NIF_ICON | NIF_TIP | NIF_INFO | NIF_MESSAGE;
        Data.uCallbackMessage = WM_APP + 7;
        Data.hIcon = LoadIconW(NULL, (LPCWSTR)IDI_APPLICATION);
        lstrcpyW(Data.szTip, L"lnttheme");
        lstrcpyW(Data.szInfoTitle, L"Backup finished");
        lstrcpyW(Data.szInfo, L"All files were copied.");
        ok(Shell_NotifyIconW(NIM_ADD, &Data), "The notification could not be sent\n");
    }
    EnumWindows(FindTrayNotify, (LPARAM)&Notify);
    if (Notify)
        Clock = FindWindowExW(Notify, NULL, L"TrayClockWClass", NULL);
    ok(Clock != NULL, "The tray of the dock layout has no clock\n");
    if (Clock)
    {
        AllowSetForegroundWindow(ASFW_ANY);
        SendMessageW(Clock, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(2, 2));
        SendMessageW(Clock, WM_LBUTTONUP, 0, MAKELPARAM(2, 2));
        Calendar = FindWindowW(L"TrayCalendar", NULL);
        Center = FindWindowW(L"TrayNotificationCenter", NULL);
        ok(!IsWindowVisible(FindWindowW(L"PlasmaDigitalClock", NULL)),
           "The clock of the dock layout opened the Plasma calendar\n");
        ok(Calendar && IsWindowVisible(Calendar), "The clock of the dock layout opened no calendar panel\n");
        ok((Center && IsWindowVisible(Center)) == Fits,
           "The clock of the dock layout %s\n", Fits ? "opened no notification panel" :
                                                       "opened a notification panel that does not fit above the calendar");
        if (Calendar && IsWindowVisible(Calendar))
        {
            GetWindowRect(Calendar, &Cal);
            ok(Cal.right - Cal.left == MulDiv(348, Dpi, 96) && Cal.bottom - Cal.top == MulDiv(389, Dpi, 96),
               "The calendar panel is %ldx%ld instead of the spec's 348x389\n", Cal.right - Cal.left,
               Cal.bottom - Cal.top);
            ok(Monitor->rcMonitor.right - Cal.right == MulDiv(12, Dpi, 96) &&
                   Work.bottom - Cal.bottom == MulDiv(4, Dpi, 96),
               "The calendar panel ends %ld from the right and %ld above the dock band instead of the spec's 12 "
               "and 4\n",
               Monitor->rcMonitor.right - Cal.right, Work.bottom - Cal.bottom);
            if (Center && IsWindowVisible(Center))
            {
                GetWindowRect(Center, &Notes);
                ok(Notes.right - Notes.left == MulDiv(348, Dpi, 96) && Notes.right == Cal.right &&
                       Cal.top - Notes.bottom == MulDiv(12, Dpi, 96) &&
                       Notes.bottom - Notes.top >= MulDiv(12 + 26 + 6 + 2 + 58 + 12, Dpi, 96),
                   "The notification panel spans %ld,%ld-%ld,%ld instead of 348 wide, 12 above the calendar panel and "
                   "at least the spec's empty panel high\n", Notes.left, Notes.top, Notes.right, Notes.bottom);
                if (Owner)
                {
                    ClickClient(Center, MulDiv(12 + 20, Dpi, 96), MulDiv(12 + 26 + 6 + 2 + 20, Dpi, 96));
                    ok(ToastSaw(31, NIN_BALLOONUSERCLICK),
                       "A click on the notification card of the split tray's panel is not reported to its owner\n");
                }
            }
        }
        SendMessageW(Clock, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(2, 2));
        SendMessageW(Clock, WM_LBUTTONUP, 0, MAKELPARAM(2, 2));
    }
    if (Owner)
    {
        Shell_NotifyIconW(NIM_DELETE, &Data);
        DestroyWindow(Owner);
    }
    SetGlobalThemeValue(L"org.lnttest.kickoff");
    SendMessageW(Tray, WM_THEMECHANGED, 0, 0);
    SendMessageW(Tray, WM_APP + 0x101, 0, 0);
}

static VOID
TestTaskbarDock(VOID)
{
    WCHAR Root[MAX_PATH], Previous[MAX_PATH], PreviousGlobal[MAX_PATH];
    HWND Tray = FindWindowW(L"Shell_TrayWnd", NULL);
    MONITORINFO Monitor = { sizeof(Monitor) };
    BOOL HadPrevious, HadPreviousGlobal;
    BAND_CLEAR Clear = { NULL, 0, { NULL }, 0 };
    RECT Rect, Work;
    UINT Dpi;
    HKEY Key;

    if (!Tray)
    {
        skip("No taskbar\n");
        return;
    }
    GetMonitorInfoW(MonitorFromWindow(Tray, MONITOR_DEFAULTTOPRIMARY), &Monitor);
    Clear.Tray = Tray;
    Clear.Threshold = Monitor.rcMonitor.bottom - MulDiv(76, GetDpiForWindow(Tray), 96);
    EnumWindows(ClearBandProc, (LPARAM)&Clear);
    HadPrevious = ReadSelectionValue(LNT_THEME_VALUE_STYLE, Previous, sizeof(Previous));
    HadPreviousGlobal = ReadSelectionValue(LNT_THEME_VALUE_GLOBAL, PreviousGlobal, sizeof(PreviousGlobal));
    WriteTaskbarStyle();
    WriteLayoutThemes();
    ExpandEnvironmentStringsW(L"%LOCALAPPDATA%\\KDE", Root, _countof(Root));
    WriteLayoutTheme(Root, L"org.lnttest.dock",
                     "var dock = new Panel\ndock.location = \"bottom\"\ndock.alignment = \"center\"\n"
                     "dock.lengthMode = \"fit\"\ndock.height = 60\n");
    if (RegCreateKeyExW(HKEY_CURRENT_USER, LNT_THEME_KEY, 0, NULL, 0, KEY_SET_VALUE, NULL, &Key, NULL) != ERROR_SUCCESS)
        return;
    RegSetValueExW(Key, LNT_THEME_VALUE_STYLE, 0, REG_SZ, (const BYTE *)L"lnttest", sizeof(L"lnttest"));
    SetGlobalThemeValue(L"org.lnttest.dock");
    SendMessageW(Tray, WM_THEMECHANGED, 0, 0);
    {
        HWND TaskSwitch = NULL;

        EnumChildWindows(Tray, FindTaskSwitch, (LPARAM)&TaskSwitch);
        if (TaskSwitch)
            SendMessageW(TaskSwitch, WM_THEMECHANGED, 0, 0);
    }
    SendMessageW(Tray, WM_APP + 0x101, 0, 0);
    GetWindowRect(Tray, &Rect);
    GetMonitorInfoW(MonitorFromWindow(Tray, MONITOR_DEFAULTTOPRIMARY), &Monitor);
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &Work, 0);
    Dpi = GetDpiForWindow(Tray);
    ok(Rect.right - Rect.left < Monitor.rcMonitor.right - Monitor.rcMonitor.left,
       "The dock spans %ld of %ld pixels\n", Rect.right - Rect.left, Monitor.rcMonitor.right - Monitor.rcMonitor.left);
    ok(abs((Rect.left - Monitor.rcMonitor.left) - (Monitor.rcMonitor.right - Rect.right)) <= 1,
       "The dock is not centred: %ld left and %ld right\n", Rect.left - Monitor.rcMonitor.left,
       Monitor.rcMonitor.right - Rect.right);
    ok(Rect.bottom - Rect.top == MulDiv(60, Dpi, 96), "The dock is %ld pixels high\n", Rect.bottom - Rect.top);
    ok(Monitor.rcMonitor.bottom - Rect.bottom == MulDiv(8, Dpi, 96), "The dock floats %ld pixels above the edge\n",
       Monitor.rcMonitor.bottom - Rect.bottom);
    ok(Monitor.rcMonitor.bottom - Work.bottom == MulDiv(76, Dpi, 96), "The dock reserves %ld pixels\n",
       Monitor.rcMonitor.bottom - Work.bottom);
    {
        HRGN Region = CreateRectRgn(0, 0, 0, 0);
        int Type = GetWindowRgn(Tray, Region);
        LONG Radius = (Rect.bottom - Rect.top) / 2;
        BOOL Composited = FALSE;

        if (SUCCEEDED(DwmIsCompositionEnabled(&Composited)) && Composited && Radius <= DWM_CORNER_RADIUS_MAX)
        {
            ok((ULONG_PTR)GetPropW(Tray, DWM_PROP_CORNER_RADIUS) == (ULONG_PTR)Radius,
               "The composed dock corner radius is %Iu instead of %ld\n",
               (size_t)GetPropW(Tray, DWM_PROP_CORNER_RADIUS), Radius);
            ok(Type == ERROR, "The composed dock keeps a window region of type %d over its rounded corners\n", Type);
            {
                ULONG_PTR Tint = (ULONG_PTR)GetPropW(Tray, DWM_PROP_BACKDROP_COLORIZATION) - 1;
                ULONG_PTR Opacity = (ULONG_PTR)GetPropW(Tray, DWM_PROP_BACKDROP_OPACITY) - 1;

                ok((ULONG_PTR)GetPropW(Tray, DWM_PROP_SYSTEM_BACKDROP_TYPE) == DWM_BACKDROP_TRANSIENT &&
                   (ULONG_PTR)GetPropW(Tray, DWM_PROP_BACKDROP_REGION) == DWM_BACKDROP_REGION_WINDOW,
                   "The composed dock has backdrop %Iu over region %Iu instead of a whole-window glass\n",
                   (size_t)GetPropW(Tray, DWM_PROP_SYSTEM_BACKDROP_TYPE),
                   (size_t)GetPropW(Tray, DWM_PROP_BACKDROP_REGION));
                ok((ULONG_PTR)GetPropW(Tray, DWM_PROP_BACKDROP_GLASS) == DWM_BACKDROP_GLASS(40, 170),
                   "The composed dock glass is 0x%Ix instead of the style's blur 40 and saturation 1.7\n",
                   (size_t)GetPropW(Tray, DWM_PROP_BACKDROP_GLASS));
                ok(abs((INT)GetRValue(Tint) - 0x33) <= 1 && abs((INT)GetGValue(Tint) - 0x66) <= 1 &&
                   abs((INT)GetBValue(Tint) - 0x99) <= 1 && abs((INT)Opacity - 128) <= 1,
                   "The composed dock tint is 0x%06Ix at opacity %Iu instead of the panel's #336699 at 0.5\n", (size_t)Tint,
                   (size_t)Opacity);
            }
        }
        else
        {
            ok(Type == COMPLEXREGION, "The dock window region is type %d instead of a rounded shape\n", Type);
            ok(!PtInRegion(Region, 0, 0) && PtInRegion(Region, (Rect.right - Rect.left) / 2, 0),
               "The dock region keeps its corner pixel (%d) or drops its top centre (%d)\n", PtInRegion(Region, 0, 0),
               PtInRegion(Region, (Rect.right - Rect.left) / 2, 0));
        }
        DeleteObject(Region);
    }
    {
        HWND TaskSwitch = NULL;
        UINT ShellHook = RegisterWindowMessageW(L"SHELLHOOK");
        PROCESS_INFORMATION Process;
        HWND Window;
        RECT Grown, Shrunk;
        BOOL Composited = FALSE;

        EnumChildWindows(Tray, FindTaskSwitch, (LPARAM)&TaskSwitch);
        ok(TaskSwitch != NULL, "The task band window is missing\n");
        {
            STARTUPINFOW Startup = { sizeof(Startup) };
            WCHAR Command[] = L"notepad.exe";

            Window = NULL;
            if (CreateProcessW(NULL, Command, NULL, NULL, FALSE, 0, NULL, NULL, &Startup, &Process))
            {
                WaitForInputIdle(Process.hProcess, INFINITE);
                FindProcessWindow.Pid = Process.dwProcessId;
                FindProcessWindow.Window = NULL;
                EnumWindows(FindWindowOfProcess, 0);
                Window = FindProcessWindow.Window;
            }
        }
        ok(Window != NULL, "Notepad opened no window\n");
        SetWindowPos(Window, NULL, 20, 20, 300, 200, SWP_NOZORDER | SWP_NOACTIVATE);
        SendMessageW(Tray, WM_APP + 0x104, 0, 0);
        SendMessageW(TaskSwitch, ShellHook, HSHELL_WINDOWCREATED, (LPARAM)Window);
        GetWindowRect(Tray, &Grown);
        ok(Grown.right - Grown.left > Rect.right - Rect.left, "A new task left the dock %ld pixels wide (was %ld)\n",
           Grown.right - Grown.left, Rect.right - Rect.left);
        if (SUCCEEDED(DwmIsCompositionEnabled(&Composited)) && Composited)
            ok(DockShadowAround(&Grown, MulDiv(4, Dpi, 96)), "The grown dock has no panel shadow around it\n");
        {
            HWND Toolbar = TaskSwitch ? GetWindow(TaskSwitch, GW_CHILD) : NULL;
            LONG Cell = MulDiv(48, Dpi, 96), Count = Toolbar ? (LONG)SendMessageW(Toolbar, TB_BUTTONCOUNT, 0, 0) : 0;
            DWORD Size = Toolbar ? (DWORD)SendMessageW(Toolbar, TB_GETBUTTONSIZE, 0, 0) : 0;
            LONG Ideal = (LONG)SendMessageW(TaskSwitch, WM_USER + 9, 0, 0);
            RECT Bar, Button;

            ok(Toolbar != NULL && Count > 0, "The dock has no task buttons\n");
            ok(LOWORD(Size) == Cell && HIWORD(Size) == Cell, "Dock cells are %ux%u instead of %ld\n", LOWORD(Size),
               HIWORD(Size), Cell);
            ok(Ideal == Count * Cell + (Count - 1) * MulDiv(2, Dpi, 96) + MulDiv(4, Dpi, 96),
               "%ld dock cells ask for %ld pixels instead of cells of %ld with gaps of 2 and the 4 pixel stack\n", Count,
               Ideal, Cell);
            SetRect(&Button, 0, 0, Cell, Cell);
            if (Toolbar && Count > 0)
            {
                HDC Dc;
                COLORREF Dot;

                GetWindowRect(Toolbar, &Bar);
                ok(Bar.top - Grown.top == (Grown.bottom - Grown.top - Cell) / 2,
                   "Dock cells start %ld pixels below the dock top instead of being centred\n", Bar.top - Grown.top);
                RedrawWindow(Toolbar, NULL, NULL, RDW_INVALIDATE | RDW_UPDATENOW);
                Dc = GetDC(Toolbar);
                Dot = GetPixel(Dc, (Button.left + Button.right) / 2, Button.bottom - MulDiv(2, Dpi, 96) - MulDiv(3, Dpi, 96));
                ReleaseDC(Toolbar, Dc);
                ok(Dot == RGB(255, 0, 255), "The running mark under the first cell is 0x%06lx instead of the style's dot\n",
                   Dot);
            }
            if (Toolbar && Count > 0)
            {
                HWND Own = CreateWindowExW(0, L"STATIC", L"Dock group", WS_OVERLAPPEDWINDOW, 0, 0, 200, 100, NULL, NULL,
                                           NULL, NULL);
                HWND Own2 = CreateWindowExW(0, L"STATIC", L"Dock group 2", WS_OVERLAPPEDWINDOW, 0, 0, 200, 100, NULL, NULL,
                                            NULL, NULL);
                LONG Groups;
                HDC Dc;
                COLORREF Stack;

                SendMessageW(TaskSwitch, ShellHook, HSHELL_WINDOWCREATED, (LPARAM)Own);
                SendMessageW(TaskSwitch, ShellHook, HSHELL_WINDOWCREATED, (LPARAM)Own2);
                SendMessageW(TaskSwitch, ShellHook, HSHELL_WINDOWACTIVATED, (LPARAM)Own);
                Groups = (LONG)SendMessageW(Toolbar, TB_BUTTONCOUNT, 0, 0);
                ok(Groups == Count + 1, "Two windows of one process take %ld dock cells instead of one group\n",
                   Groups - Count);
                RedrawWindow(Toolbar, NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_UPDATENOW);
                Dc = GetDC(Toolbar);
                Stack = GetPixel(Dc, (Groups - 1) * (Cell + MulDiv(2, Dpi, 96)) + Cell + MulDiv(1, Dpi, 96), Cell / 2);
                ReleaseDC(Toolbar, Dc);
                ok(Stack == RGB(0, 0, 255), "Beside the active two-window group the dock shows 0x%06lx instead of the "
                   "style's stack plate\n", Stack);
                DestroyWindow(Own);
                DestroyWindow(Own2);
                SendMessageW(TaskSwitch, ShellHook, HSHELL_WINDOWDESTROYED, (LPARAM)Own);
                SendMessageW(TaskSwitch, ShellHook, HSHELL_WINDOWDESTROYED, (LPARAM)Own2);
            }
        }
        if (Window)
        {
            TerminateProcess(Process.hProcess, 0);
            WaitForSingleObject(Process.hProcess, INFINITE);
            CloseHandle(Process.hThread);
            CloseHandle(Process.hProcess);
        }
        SendMessageW(TaskSwitch, ShellHook, HSHELL_WINDOWDESTROYED, (LPARAM)Window);
        GetWindowRect(Tray, &Shrunk);
        if (SUCCEEDED(DwmIsCompositionEnabled(&Composited)) && Composited)
        {
            ok(DockShadowAround(&Shrunk, MulDiv(4, Dpi, 96)), "The panel shadow does not follow the shrunk dock\n");
        }
        ok(Shrunk.right - Shrunk.left == Rect.right - Rect.left,
           "Closing the task left the dock %ld pixels wide instead of %ld\n", Shrunk.right - Shrunk.left,
           Rect.right - Rect.left);
    }
    TestTaskbarDockStart(Tray, &Monitor, Dpi);
    TestTaskbarDockControlCenter(Tray, &Monitor, Dpi);
    TestTaskbarDockTray(Tray, Root, &Monitor, Dpi);
    TestTaskbarDockCalendar(Tray, &Monitor, Dpi);
    TestTaskbarLayoutChoice(Tray, &Monitor);
    TestTaskbarDockSolid(Tray, &Monitor, Dpi);
    TestTaskbarDockScrim(Tray, &Monitor, Dpi);
    TestTaskbarDockAnyAppearance(Tray, Key, &Monitor, Dpi);
    TestTaskbarDockLayoutLight(Tray, Key, &Monitor, Dpi);

    SetGlobalThemeValue(L"org.lnttest.kickoff");
    SendMessageW(Tray, WM_THEMECHANGED, 0, 0);
    SendMessageW(Tray, WM_APP + 0x101, 0, 0);
    GetWindowRect(Tray, &Rect);
    ok(Rect.right - Rect.left >= Monitor.rcMonitor.right - Monitor.rcMonitor.left,
       "A filling panel spans %ld of %ld pixels\n", Rect.right - Rect.left,
       Monitor.rcMonitor.right - Monitor.rcMonitor.left);
    if (HadPrevious)
        RegSetValueExW(Key, LNT_THEME_VALUE_STYLE, 0, REG_SZ, (const BYTE *)Previous,
                       (lstrlenW(Previous) + 1) * sizeof(WCHAR));
    else
        RegDeleteValueW(Key, LNT_THEME_VALUE_STYLE);
    RegCloseKey(Key);
    SetGlobalThemeValue(HadPreviousGlobal ? PreviousGlobal : NULL);
    SendMessageW(Tray, WM_THEMECHANGED, 0, 0);
    SendMessageW(Tray, WM_APP + 0x101, 0, 0);
    while (Clear.Count)
        ShowWindow(Clear.Minimized[--Clear.Count], SW_RESTORE);
}

static VOID
TestThemeSelection(VOID)
{
    static const char Defaults[] = "[kdeglobals][General]\nColorScheme=LntTest\n\n[plasmarc][Theme]\nname=lnttest\n";
    static const char KvantumDefaults[] = "[kdeglobals][General]\nColorScheme=LntTest\n\n[kdeglobals][KDE]\n"
                                          "widgetStyle=kvantum\n\n[Kvantum/kvantum.kvconfig][General]\ntheme=lnttest\n";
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
    wsprintfW(Path, L"%s\\Kvantum\\lnttest\\lnttest.svg", Root);
    WriteFile2(Path, WidgetImage, sizeof(WidgetImage) - 1);
    wsprintfW(Path, L"%s\\plasma\\look-and-feel\\org.lnttest.kvantum", Root);
    CreateDirectoryW(Path, NULL);
    wsprintfW(Path, L"%s\\plasma\\look-and-feel\\org.lnttest.kvantum\\contents", Root);
    CreateDirectoryW(Path, NULL);
    wsprintfW(Path, L"%s\\plasma\\look-and-feel\\org.lnttest.kvantum\\contents\\defaults", Root);
    WriteFile2(Path, KvantumDefaults, sizeof(KvantumDefaults) - 1);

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
    {
        INT Width = GetSystemMetrics(SM_CXVSCROLL), Height = GetSystemMetrics(SM_CYHSCROLL);
        HDC Screen = GetDC(NULL);
        INT Dpi = GetDeviceCaps(Screen, LOGPIXELSY);

        ReleaseDC(NULL, Screen);
        ok(pApply(L"org.lnttest.kvantum") == S_OK, "Applying the Kvantum global theme failed\n");
        ok(ReadSelectionValue(LNT_THEME_VALUE_WIDGETS, Value, sizeof(Value)) && !lstrcmpW(Value, L"lnttest"),
           "A global theme with the Kvantum widget style did not select its Kvantum theme\n");
        ok(GetSystemMetrics(SM_CXVSCROLL) == MulDiv(14, Dpi, 96) && GetSystemMetrics(SM_CYHSCROLL) == MulDiv(14, Dpi, 96),
           "The Kvantum scroll_width of 14 gave scrollbars %d and %d pixels thick\n", GetSystemMetrics(SM_CXVSCROLL),
           GetSystemMetrics(SM_CYHSCROLL));
        ok(pApply(L"org.lnttest") == S_OK, "Applying the global theme failed\n");
        ok(!ReadSelectionValue(LNT_THEME_VALUE_WIDGETS, Value, sizeof(Value)),
           "A global theme without the Kvantum widget style kept the Kvantum theme '%ls'\n", Value);
        ok(GetSystemMetrics(SM_CXVSCROLL) == Width && GetSystemMetrics(SM_CYHSCROLL) == Height,
           "Leaving the Kvantum theme left scrollbars %d and %d pixels thick instead of %d and %d\n",
           GetSystemMetrics(SM_CXVSCROLL), GetSystemMetrics(SM_CYHSCROLL), Width, Height);
    }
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
                   (size_t)i % BreezeReferences[Case].Width, (size_t)i / BreezeReferences[Case].Width, Bits[Offset + i], Expected);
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
       "A running process kept drawing the old caption button (0x%08lx) after Breeze was selected and WM_THEMECHANGED "
       "arrived (0x%08lx)\n",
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
        ok(strstr(Text, "EXPLORERBAR 1 id 210 hr 00000000 h -11 w 700 ") != NULL,
           "%s: the bold explorer bar header font is read as regular\n", Modes[Mode].Name);
        CompareWithReference(Text, Modes[Mode].Reference, "properties", Modes[Mode].Name);
        HeapFree(GetProcessHeap(), 0, Text);
    }
    DeleteFileW(Path);
}

static VOID
CheckColorTablesKept(const COLOR_TABLES *Before, PCSTR Step)
{
    COLOR_TABLES After;
    UINT Index;

    ok(ReadColorTables(&After), "%s: the system color tables could not be read\n", Step);
    for (Index = 0; Index <= COLOR_MENUBAR; Index++)
    {
        ok(After.Live[Index] == Before->Live[Index] && After.Defaults[Index] == Before->Defaults[Index],
           "%s left system color %u at %06lx/%06lx instead of %06lx/%06lx\n", Step, Index, After.Live[Index],
           After.Defaults[Index], Before->Live[Index], Before->Defaults[Index]);
    }
}

static VOID
CompareDefaultStyleMetrics(BOOL Switch)
{
    PCSTR Name = Switch ? "switch" : "reapply";
    COLOR_TABLES Tables;
    WCHAR Path[MAX_PATH];
    char *Text, *Values;

    GetTempPathW(_countof(Path), Path);
    lstrcatW(Path, L"lntmetric.txt");
    SetEnvironmentVariableW(L"LNTTHEME_SWITCH", Switch ? L"1" : NULL);
    ok(ReadColorTables(&Tables), "%s: the system color tables could not be read\n", Name);
    ok(RunChild(L"LNTTHEME_METRICS", Path), "%s: the metric run failed\n", Name);
    if (Switch)
        CheckColorTablesKept(&Tables, "The style switch run");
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

static BOOL
DrawMsstylesProbe(HLNTMSSTYLES Theme, const LNT_MSSTYLES_PART *Part, ULONG *Pixels, LONG Width, LONG Height)
{
    typedef HRESULT(WINAPI * PFN_DRAW)(HLNTMSSTYLES, HDC, const LNT_MSSTYLES_PART *, const RECT *, const RECT *, DWORD);
    PFN_DRAW pDraw = (PFN_DRAW)GetProcAddress(GetModuleHandleW(L"lnttheme.dll"), "LntThemeDrawMsstylesBackground");
    BITMAPINFO Info = { { sizeof(BITMAPINFOHEADER), Width, -Height, 1, 32, BI_RGB } };
    RECT Rect = { 0, 0, Width, Height };
    HDC Dc = CreateCompatibleDC(NULL);
    void *Bits = NULL;
    HBITMAP Bitmap = CreateDIBSection(Dc, &Info, DIB_RGB_COLORS, &Bits, NULL, 0);
    HGDIOBJ Old;
    HRESULT Result = E_FAIL;

    if (Dc && Bitmap && Bits && pDraw)
    {
        Old = SelectObject(Dc, Bitmap);
        ZeroMemory(Bits, Width * Height * sizeof(ULONG));
        Result = pDraw(Theme, Dc, Part, &Rect, NULL, 0);
        GdiFlush();
        CopyMemory(Pixels, Bits, Width * Height * sizeof(ULONG));
        SelectObject(Dc, Old);
    }
    if (Bitmap)
        DeleteObject(Bitmap);
    if (Dc)
        DeleteDC(Dc);
    return Result == S_OK;
}

static VOID
TestMsstylesValueCache(VOID)
{
    typedef HRESULT(WINAPI * PFN_OPEN)(PCWSTR, PCWSTR, PCWSTR, HLNTMSSTYLES *);
    typedef VOID(WINAPI * PFN_CLOSE)(HLNTMSSTYLES);
    typedef ULONG(WINAPI * PFN_COUNT)(VOID);
    typedef HRESULT(WINAPI * PFN_VALUE)(HLNTMSSTYLES, const LNT_MSSTYLES_PART *, PCWSTR, PWSTR, UINT, INT *);
    enum { Width = 200, Height = 31 };
    HMODULE Engine = LoadLibraryW(L"lnttheme.dll");
    PFN_OPEN pOpen = Engine ? (PFN_OPEN)GetProcAddress(Engine, "LntThemeOpenMsstyles") : NULL;
    PFN_CLOSE pClose = Engine ? (PFN_CLOSE)GetProcAddress(Engine, "LntThemeCloseMsstyles") : NULL;
    PFN_COUNT pLookups = Engine ? (PFN_COUNT)GetProcAddress(Engine, "LntThemeGetMsstylesLookupCount") : NULL;
    PFN_VALUE pValue = Engine ? (PFN_VALUE)GetProcAddress(Engine, "LntThemeGetMsstylesValue") : NULL;
    LNT_MSSTYLES_PART Active = { NULL, L"WINDOW", L"CAPTION", L"ACTIVE", WP_CAPTION, CS_ACTIVE, 96 };
    LNT_MSSTYLES_PART Inactive = { NULL, L"WINDOW", L"CAPTION", L"INACTIVE", WP_CAPTION, CS_INACTIVE, 96 };
    static ULONG First[Width * Height], Again[Width * Height], Other[Width * Height];
    WCHAR Path[MAX_PATH], Value[MAX_PATH], Repeat[MAX_PATH];
    HLNTMSSTYLES Theme = NULL;
    ULONG Before, AfterFirst, AfterAgain, AfterOther, AfterValue;
    INT Origin = -1, RepeatOrigin = -2;

    ok(pOpen && pClose && pLookups && pValue, "The theme engine exports are missing\n");
    if (!pOpen || !pClose || !pLookups || !pValue)
        return;
    ExpandEnvironmentStringsW(L"%SystemRoot%\\Resources\\Themes\\Aero\\aero.msstyles", Path, _countof(Path));
    ok(pOpen(Path, NULL, NULL, &Theme) == S_OK && Theme, "The default visual style did not open\n");
    if (!Theme)
        return;
    Before = pLookups();
    ok(DrawMsstylesProbe(Theme, &Active, First, Width, Height), "The active caption was not drawn\n");
    AfterFirst = pLookups();
    ok(DrawMsstylesProbe(Theme, &Active, Again, Width, Height), "The active caption was not drawn again\n");
    AfterAgain = pLookups();
    ok(AfterFirst > Before, "The first caption draw resolved no property\n");
    ok(AfterAgain == AfterFirst, "Drawing the same caption again resolved %lu properties again\n",
       AfterAgain - AfterFirst);
    ok(!memcmp(First, Again, sizeof(First)), "The caption drawn again differs from the first draw\n");
    ok(DrawMsstylesProbe(Theme, &Inactive, Other, Width, Height), "The inactive caption was not drawn\n");
    AfterOther = pLookups();
    ok(AfterOther > AfterAgain, "The inactive caption reused the properties of the active one\n");
    ok(memcmp(First, Other, sizeof(First)) != 0, "The inactive caption looks like the active one\n");
    ok(pValue(Theme, &Active, L"ImageFile", Value, _countof(Value), &Origin) == S_OK,
       "The caption image file was not found\n");
    AfterValue = pLookups();
    ok(pValue(Theme, &Active, L"imagefile", Repeat, _countof(Repeat), &RepeatOrigin) == S_OK,
       "The caption image file was not found again\n");
    ok(pLookups() == AfterValue, "Asking for the same property again resolved it again\n");
    ok(!lstrcmpW(Value, Repeat) && Origin == RepeatOrigin, "The property was %ls (origin %d), then %ls (origin %d)\n",
       Value, Origin, Repeat, RepeatOrigin);
    pClose(Theme);
}

static BOOL
DrawMsstylesOver(HLNTMSSTYLES Theme, const LNT_MSSTYLES_PART *Part, LONG Width, LONG Height, BOOL Advanced,
                 ULONG *Pixels)
{
    typedef HRESULT(WINAPI * PFN_DRAW)(HLNTMSSTYLES, HDC, const LNT_MSSTYLES_PART *, const RECT *, const RECT *, DWORD);
    PFN_DRAW pDraw = (PFN_DRAW)GetProcAddress(GetModuleHandleW(L"lnttheme.dll"), "LntThemeDrawMsstylesBackground");
    LONG FullWidth = Width + 16, FullHeight = Height + 16;
    BITMAPINFO Info = { { sizeof(BITMAPINFOHEADER), FullWidth, -FullHeight, 1, 32, BI_RGB } };
    RECT Rect = { 8, 8, 8 + Width, 8 + Height };
    HDC Dc = CreateCompatibleDC(NULL);
    ULONG *Bits = NULL;
    HBITMAP Bitmap = CreateDIBSection(Dc, &Info, DIB_RGB_COLORS, (void **)&Bits, NULL, 0);
    HGDIOBJ Old;
    HRESULT Result = E_FAIL;
    LONG X, Y;

    if (Dc && Bitmap && Bits && pDraw)
    {
        Old = SelectObject(Dc, Bitmap);
        for (Y = 0; Y < FullHeight; Y++)
        {
            for (X = 0; X < FullWidth; X++)
                Bits[Y * FullWidth + X] = 0xFF000000 | ((X * 37) & 0xFF) << 16 | ((Y * 53) & 0xFF) << 8 | ((X ^ Y) & 0xFF);
        }
        if (Advanced)
            SetGraphicsMode(Dc, GM_ADVANCED);
        Result = pDraw(Theme, Dc, Part, &Rect, NULL, 0);
        GdiFlush();
        CopyMemory(Pixels, Bits, FullWidth * FullHeight * sizeof(ULONG));
        SelectObject(Dc, Old);
    }
    if (Bitmap)
        DeleteObject(Bitmap);
    if (Dc)
        DeleteDC(Dc);
    return Result == S_OK;
}

static VOID
TestMsstylesImageCache(VOID)
{
    typedef HRESULT(WINAPI * PFN_OPEN)(PCWSTR, PCWSTR, PCWSTR, HLNTMSSTYLES *);
    typedef VOID(WINAPI * PFN_CLOSE)(HLNTMSSTYLES);
    typedef ULONG(WINAPI * PFN_COUNT)(VOID);
    static const struct
    {
        LNT_MSSTYLES_PART Part;
        LONG Width, Height, OtherWidth;
        BOOL Overflows;
    } Probes[] = {
        { { NULL, L"WINDOW", L"CAPTION", L"ACTIVE", WP_CAPTION, CS_ACTIVE, 96 }, 400, 31, 160, FALSE },
        { { NULL, L"WINDOW", L"CLOSEBUTTON", L"NORMAL", WP_CLOSEBUTTON, CBS_NORMAL, 96 }, 46, 31, 58, FALSE },
        { { NULL, L"BUTTON", L"PUSHBUTTON", L"NORMAL", BP_PUSHBUTTON, PBS_NORMAL, 96 }, 88, 26, 120, FALSE },
        { { NULL, L"SCROLLBAR", L"THUMBBTNVERT", L"NORMAL", SBP_THUMBBTNVERT, SCRBS_NORMAL, 96 }, 17, 120, 17, FALSE },
        { { NULL, L"WINDOW", L"MDIMINBUTTON", NULL, WP_MDIMINBUTTON, 0, 96 }, 41, 23, 7, TRUE },
    };
    enum { MaxPixels = (400 + 16) * (120 + 16) };
    HMODULE Engine = LoadLibraryW(L"lnttheme.dll");
    PFN_OPEN pOpen = Engine ? (PFN_OPEN)GetProcAddress(Engine, "LntThemeOpenMsstyles") : NULL;
    PFN_CLOSE pClose = Engine ? (PFN_CLOSE)GetProcAddress(Engine, "LntThemeCloseMsstyles") : NULL;
    PFN_COUNT pComposed = Engine ? (PFN_COUNT)GetProcAddress(Engine, "LntThemeGetMsstylesComposeCount") : NULL;
    static ULONG First[MaxPixels], Again[MaxPixels], Third[MaxPixels], Direct[MaxPixels];
    WCHAR Path[MAX_PATH];
    HLNTMSSTYLES Theme = NULL;
    ULONG Before, AfterFirst, AfterAgain, AfterThird;
    UINT i;

    ok(pOpen && pClose && pComposed, "The theme engine exports are missing\n");
    if (!pOpen || !pClose || !pComposed)
        return;
    ExpandEnvironmentStringsW(L"%SystemRoot%\\Resources\\Themes\\Aero\\aero.msstyles", Path, _countof(Path));
    ok(pOpen(Path, NULL, NULL, &Theme) == S_OK && Theme, "The default visual style did not open\n");
    if (!Theme)
        return;
    for (i = 0; i < _countof(Probes); i++)
    {
        const LNT_MSSTYLES_PART *Part = &Probes[i].Part;
        LONG Width = Probes[i].Width, Height = Probes[i].Height, Other = Probes[i].OtherWidth;
        SIZE_T Size = (Width + 16) * (Height + 16) * sizeof(ULONG);

        Before = pComposed();
        ok(DrawMsstylesOver(Theme, Part, Width, Height, FALSE, First), "%ls was not drawn\n", Part->PartName);
        AfterFirst = pComposed();
        ok(DrawMsstylesOver(Theme, Part, Width, Height, FALSE, Again), "%ls was not drawn again\n", Part->PartName);
        AfterAgain = pComposed();
        ok(DrawMsstylesOver(Theme, Part, Width, Height, FALSE, Third), "%ls was not drawn a third time\n",
           Part->PartName);
        AfterThird = pComposed();
        ok(DrawMsstylesOver(Theme, Part, Width, Height, TRUE, Direct), "%ls was not drawn directly\n",
           Part->PartName);
        ok(AfterFirst == Before + 1, "Drawing %ls once composed %lu images\n", Part->PartName, AfterFirst - Before);
        ok(AfterAgain > AfterFirst, "Drawing %ls again composed no image\n", Part->PartName);
        ok(Probes[i].Overflows || AfterThird == AfterAgain, "Drawing %ls a third time composed it again\n",
           Part->PartName);
        ok(!memcmp(First, Again, Size), "%ls drawn again differs from the first draw\n", Part->PartName);
        ok(!memcmp(First, Third, Size), "%ls drawn a third time differs from the first draw\n", Part->PartName);
        ok(!memcmp(First, Direct, Size), "%ls from the composed image differs from the piece by piece draw\n",
           Part->PartName);
        Before = pComposed();
        ok(DrawMsstylesOver(Theme, Part, Other, Height, FALSE, First), "%ls was not drawn at %ld\n", Part->PartName,
           Other);
        AfterFirst = pComposed();
        ok(DrawMsstylesOver(Theme, Part, Other, Height, TRUE, Direct), "%ls was not drawn directly at %ld\n",
           Part->PartName, Other);
        ok(Probes[i].Overflows || AfterFirst == Before + (Other != Width),
           "Drawing %ls at %ld composed %lu images\n", Part->PartName, Other, AfterFirst - Before);
        ok(!memcmp(First, Direct, (Other + 16) * (Height + 16) * sizeof(ULONG)),
           "%ls at %ld from the composed image differs from the piece by piece draw\n", Part->PartName, Other);
    }
    pClose(Theme);
}

static VOID
TestUnnamedPartsUseEngine(VOID)
{
    typedef ULONG(WINAPI * PFN_COUNT)(VOID);
    PFN_COUNT pDrawn = (PFN_COUNT)GetProcAddress(LoadLibraryW(L"lnttheme.dll"), "LntThemeGetMsstylesDrawCount");
    BITMAPINFO Info = { { sizeof(BITMAPINFOHEADER), 40, -24, 1, 32, BI_RGB } };
    RECT Rect = { 0, 0, 40, 24 };
    WCHAR Path[MAX_PATH] = L"";
    HDC Dc = CreateCompatibleDC(NULL);
    void *Bits = NULL;
    HBITMAP Bitmap = CreateDIBSection(Dc, &Info, DIB_RGB_COLORS, &Bits, NULL, 0);
    HGDIOBJ Old = SelectObject(Dc, Bitmap);
    HTHEME Theme;
    ULONG Before;
    int Type = -1;

    if (FAILED(GetCurrentThemeName(Path, _countof(Path), NULL, 0, NULL, 0)) || lstrlenW(Path) < 13 ||
        lstrcmpiW(Path + lstrlenW(Path) - 13, L"aero.msstyles"))
    {
        skip("The default visual style is not active: %ls\n", Path);
    }
    else if (!(Theme = OpenThemeData(NULL, L"LISTBOX")))
    {
        ok(0, "The list box theme data did not open\n");
    }
    else
    {
        ok(SUCCEEDED(GetThemeEnumValue(Theme, LBCP_BORDER_NOSCROLL, LBPSN_NORMAL, TMT_BGTYPE, &Type)) &&
           Type == BT_BORDERFILL, "The list box border has background type %d\n", Type);
        Before = pDrawn ? pDrawn() : 0;
        ok(DrawThemeBackground(Theme, Dc, LBCP_BORDER_NOSCROLL, LBPSN_NORMAL, &Rect, NULL) == S_OK,
           "The list box border was not drawn\n");
        ok(pDrawn && pDrawn() == Before + 1, "The list box border was not drawn by the theme engine\n");
        CloseThemeData(Theme);
    }
    SelectObject(Dc, Old);
    DeleteObject(Bitmap);
    DeleteDC(Dc);
}

static BOOL CALLBACK
FirstResourceLanguage(HMODULE Module, LPCWSTR Type, LPCWSTR Name, WORD Language, LONG_PTR Param)
{
    *(WORD *)Param = Language;
    return FALSE;
}

static BOOL
WriteGradientStyle(PCWSTR Path)
{
    static const WCHAR Extra[] = L"\r\n[LntProbe.Vertical]\r\nBgType = BorderFill\r\nBorderSize = 0\r\n"
                                 L"FillType = VertGradient\r\nGradientColor1 = 255 0 0\r\nGradientColor2 = 0 0 255\r\n"
                                 L"\r\n[LntProbe.Horizontal]\r\nBgType = BorderFill\r\nBorderSize = 0\r\n"
                                 L"FillType = HorzGradient\r\nGradientColor1 = 0 255 0\r\nGradientColor2 = 255 255 0\r\n"
                                 L"\r\n[LntProbe.Radial]\r\nBgType = BorderFill\r\nBorderSize = 1\r\n"
                                 L"BorderColor = 0 128 255\r\nFillType = RadialGradient\r\n";
    WCHAR Source[MAX_PATH], Name[MAX_PATH];
    HMODULE Module;
    HRSRC Resource;
    const WCHAR *Names, *Text;
    DWORD Length;
    WORD Language = MAKELANGID(LANG_NEUTRAL, SUBLANG_NEUTRAL);
    WCHAR *Copy;
    HANDLE Update;
    BOOL Done = FALSE;

    ExpandEnvironmentStringsW(L"%SystemRoot%\\Resources\\Themes\\Aero\\aero.msstyles", Source, _countof(Source));
    if (!CopyFileW(Source, Path, FALSE))
        return FALSE;
    Module = LoadLibraryExW(Source, NULL, LOAD_LIBRARY_AS_DATAFILE);
    if (!Module)
        return FALSE;
    Resource = FindResourceW(Module, MAKEINTRESOURCEW(1), L"FILERESNAMES");
    Names = Resource ? LockResource(LoadResource(Module, Resource)) : NULL;
    if (Names && *Names)
    {
        lstrcpynW(Name, Names, _countof(Name));
        EnumResourceLanguagesW(Module, L"TEXTFILE", Name, FirstResourceLanguage, (LONG_PTR)&Language);
        Resource = FindResourceW(Module, Name, L"TEXTFILE");
        Text = Resource ? LockResource(LoadResource(Module, Resource)) : NULL;
        Length = Resource ? SizeofResource(Module, Resource) / sizeof(WCHAR) : 0;
        while (Length && !Text[Length - 1])
            Length--;
        Copy = Text ? HeapAlloc(GetProcessHeap(), 0, (Length + _countof(Extra)) * sizeof(WCHAR)) : NULL;
        if (Copy)
        {
            CopyMemory(Copy, Text, Length * sizeof(WCHAR));
            CopyMemory(Copy + Length, Extra, sizeof(Extra));
            Update = BeginUpdateResourceW(Path, FALSE);
            Done = Update && UpdateResourceW(Update, L"TEXTFILE", Name, Language, Copy,
                                             (Length + _countof(Extra)) * sizeof(WCHAR)) &&
                   EndUpdateResourceW(Update, FALSE);
            HeapFree(GetProcessHeap(), 0, Copy);
        }
    }
    FreeLibrary(Module);
    return Done;
}

static HRESULT
DrawProbePart(HLNTMSSTYLES Theme, const LNT_MSSTYLES_PART *Part, ULONG *Pixels, BOOL Reference, ULONG Mode,
              COLORREF First, COLORREF Second)
{
    typedef HRESULT(WINAPI * PFN_DRAW)(HLNTMSSTYLES, HDC, const LNT_MSSTYLES_PART *, const RECT *, const RECT *, DWORD);
    PFN_DRAW pDraw = (PFN_DRAW)GetProcAddress(GetModuleHandleW(L"lnttheme.dll"), "LntThemeDrawMsstylesBackground");
    BITMAPINFO Info = { { sizeof(BITMAPINFOHEADER), 40, -24, 1, 32, BI_RGB } };
    RECT Rect = { 0, 0, 40, 24 };
    HDC Dc = CreateCompatibleDC(NULL);
    ULONG *Bits = NULL;
    HBITMAP Bitmap = CreateDIBSection(Dc, &Info, DIB_RGB_COLORS, (void **)&Bits, NULL, 0);
    HGDIOBJ Old = SelectObject(Dc, Bitmap);
    HRESULT Result = E_FAIL;
    UINT i;

    for (i = 0; Bits && i < 40 * 24; i++)
        Bits[i] = 0x00123456;
    if (Reference)
    {
        TRIVERTEX Vertex[2] = { { 0, 0, GetRValue(First) << 8, GetGValue(First) << 8, GetBValue(First) << 8, 0xff00 },
                                { 40, 24, GetRValue(Second) << 8, GetGValue(Second) << 8, GetBValue(Second) << 8,
                                  0xff00 } };
        GRADIENT_RECT Mesh = { 0, 1 };

        Result = GdiGradientFill(Dc, Vertex, 2, &Mesh, 1, Mode) ? S_OK : E_FAIL;
    }
    else if (pDraw)
    {
        Result = pDraw(Theme, Dc, Part, &Rect, NULL, 0);
    }
    GdiFlush();
    if (Bits)
        CopyMemory(Pixels, Bits, 40 * 24 * sizeof(ULONG));
    SelectObject(Dc, Old);
    DeleteObject(Bitmap);
    DeleteDC(Dc);
    return Result;
}

static VOID
TestMsstylesFills(VOID)
{
    typedef HRESULT(WINAPI * PFN_OPEN)(PCWSTR, PCWSTR, PCWSTR, HLNTMSSTYLES *);
    typedef VOID(WINAPI * PFN_CLOSE)(HLNTMSSTYLES);
    HMODULE Engine = LoadLibraryW(L"lnttheme.dll");
    PFN_OPEN pOpen = Engine ? (PFN_OPEN)GetProcAddress(Engine, "LntThemeOpenMsstyles") : NULL;
    PFN_CLOSE pClose = Engine ? (PFN_CLOSE)GetProcAddress(Engine, "LntThemeCloseMsstyles") : NULL;
    LNT_MSSTYLES_PART Vertical = { NULL, L"LntProbe", L"Vertical", NULL, 1, 0, 96 };
    LNT_MSSTYLES_PART Horizontal = { NULL, L"LntProbe", L"Horizontal", NULL, 2, 0, 96 };
    LNT_MSSTYLES_PART Radial = { NULL, L"LntProbe", L"Radial", NULL, 3, 0, 96 };
    LNT_MSSTYLES_PART NoImage = { NULL, L"WINDOW", L"SYSBUTTON", NULL, WP_SYSBUTTON, 0, 96 };
    static ULONG Drawn[40 * 24], Expected[40 * 24];
    WCHAR Path[MAX_PATH];
    HLNTMSSTYLES Theme = NULL;
    HRESULT Result;

    ok(pOpen && pClose, "The theme engine exports are missing\n");
    if (!pOpen || !pClose)
        return;
    GetTempPathW(_countof(Path), Path);
    lstrcatW(Path, L"lntfills.msstyles");
    ok(WriteGradientStyle(Path), "The probe visual style could not be written: %lu\n", GetLastError());
    ok(pOpen(Path, NULL, NULL, &Theme) == S_OK && Theme, "The probe visual style did not open\n");
    if (Theme)
    {
        Result = DrawProbePart(Theme, &Vertical, Drawn, FALSE, 0, 0, 0);
        ok(Result == S_OK, "The vertical gradient returned 0x%08lx\n", Result);
        DrawProbePart(NULL, NULL, Expected, TRUE, GRADIENT_FILL_RECT_V, RGB(255, 0, 0), RGB(0, 0, 255));
        ok(!memcmp(Drawn, Expected, sizeof(Drawn)), "The vertical gradient differs from GradientFill\n");
        Result = DrawProbePart(Theme, &Horizontal, Drawn, FALSE, 0, 0, 0);
        ok(Result == S_OK, "The horizontal gradient returned 0x%08lx\n", Result);
        DrawProbePart(NULL, NULL, Expected, TRUE, GRADIENT_FILL_RECT_H, RGB(0, 255, 0), RGB(255, 255, 0));
        ok(!memcmp(Drawn, Expected, sizeof(Drawn)), "The horizontal gradient differs from GradientFill\n");
        Result = DrawProbePart(Theme, &Radial, Drawn, FALSE, 0, 0, 0);
        ok(Result == S_OK, "The radial fill returned 0x%08lx\n", Result);
        ok((Drawn[12 * 40] & 0x00ffffff) == 0x000080ff, "The radial fill border is 0x%08lx\n", Drawn[12 * 40]);
        ok(Drawn[12 * 40 + 20] == 0x00123456, "The radial fill drew 0x%08lx inside its border\n",
           Drawn[12 * 40 + 20]);
        pClose(Theme);
    }
    DeleteFileW(Path);
    ExpandEnvironmentStringsW(L"%SystemRoot%\\Resources\\Themes\\Aero\\aero.msstyles", Path, _countof(Path));
    Theme = NULL;
    ok(pOpen(Path, NULL, NULL, &Theme) == S_OK && Theme, "The default visual style did not open\n");
    if (Theme)
    {
        Result = DrawProbePart(Theme, &NoImage, Drawn, FALSE, 0, 0, 0);
        ok(Result == HRESULT_FROM_WIN32(ERROR_NOT_FOUND), "Drawing a part without an image returned 0x%08lx\n", Result);
        pClose(Theme);
    }
}

static VOID
TestClassicStyle(VOID)
{
    COLOR_TABLES Tables;
    WCHAR Path[MAX_PATH];
    char *Text;

    GetTempPathW(_countof(Path), Path);
    lstrcatW(Path, L"lntclassic.txt");
    ok(ReadColorTables(&Tables), "The system color tables could not be read\n");
    ok(RunChild(L"LNTTHEME_CLASSIC", Path), "The classic theme run failed\n");
    CheckColorTablesKept(&Tables, "The classic theme run");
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
    COLOR_TABLES Saved, Classic;
    BITMAPINFO Info = { { sizeof(BITMAPINFOHEADER), 200, -120, 1, 32, BI_RGB } };
    ULONG *Bits = NULL, Hash;
    HDC Memory = CreateCompatibleDC(NULL);
    HBITMAP Bitmap = CreateDIBSection(Memory, &Info, DIB_RGB_COLORS, (PVOID *)&Bits, NULL, 0);
    HGDIOBJ Old = SelectObject(Memory, Bitmap);
    HTHEME Theme = OpenThemeData(NULL, L"BUTTON");
    char Line[128];
    BOOL Smoothing = FALSE;
    HWND Window;
    RECT Rect;

    if (File == INVALID_HANDLE_VALUE || !pSetStyle || !Bits)
        ExitProcess(1);
    if (Theme)
        CloseThemeData(Theme);
    if (!IsAppThemed() || FAILED(GetCurrentThemeName(Path, _countof(Path), ColorName, _countof(ColorName), SizeName,
                                                     _countof(SizeName))))
        ExitProcess(2);
    if (!ReadColorTables(&Saved))
        ExitProcess(3);
    pSetStyle(NULL, NULL, NULL, 0);
    if (!ReadColorTables(&Classic))
    {
        WriteColorTables(&Saved);
        ExitProcess(4);
    }
    CopyMemory(Classic.Defaults, Classic.Live, sizeof(Classic.Defaults));
    WriteColorTables(&Classic);
    wsprintfA(Line, "active %d\n", IsThemeActive());
    WriteLine(File, Line);
    for (INT Index = 0; Index <= COLOR_MENUBAR; Index++)
    {
        wsprintfA(Line, "color %d %06lx\n", Index, Classic.Live[Index]);
        WriteLine(File, Line);
    }
    SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(Metrics), &Metrics, 0);
    wsprintfA(Line, "metrics %d %d %d %d %d %d %d %ls\n", Metrics.iBorderWidth, Metrics.iScrollWidth,
              Metrics.iCaptionWidth, Metrics.iCaptionHeight, Metrics.iMenuHeight, Metrics.lfCaptionFont.lfHeight,
              Metrics.lfCaptionFont.lfWeight, Metrics.lfCaptionFont.lfFaceName);
    WriteLine(File, Line);
    /* The button glyphs are text, and the recorded ones were drawn without smoothing */
    SystemParametersInfoW(SPI_GETFONTSMOOTHING, 0, &Smoothing, 0);
    SystemParametersInfoW(SPI_SETFONTSMOOTHING, FALSE, NULL, 0);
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
    SystemParametersInfoW(SPI_SETFONTSMOOTHING, Smoothing, NULL, 0);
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
        PrintWindow(Window, Memory, PW_RENDERFULLCONTENT);
        wsprintfA(Line, "window %08lx\n", HashDib(Memory, Bitmap, Bits, 200 * 120));
        WriteLine(File, Line);
        DestroyWindow(Window);
    }
    pSetStyle(Path, ColorName, SizeName, 0);
    WriteColorTables(&Saved);
    wsprintfA(Line, "restored %d\n", IsThemeActive());
    WriteLine(File, Line);
    SelectObject(Memory, Old);
    DeleteObject(Bitmap);
    DeleteDC(Memory);
    CloseHandle(File);
}

static VOID
TestChromeBarMetrics(VOID)
{
    static const PCWSTR Names[3] = { LNT_THEME_VALUE_DECORATION, LNT_THEME_VALUE_WIDGETSTYLE, LNT_THEME_VALUE_WIDGETS };
    static const struct
    {
        PCWSTR Value[3];
        UINT Dpi;
        HRESULT Result;
        INT Bar;
        INT Button;
        const char *Name;
    } Cases[] = {
        { { L"earzu", NULL, NULL }, 96, S_OK, 48, 32, "Earzu at 96 DPI" },
        { { L"earzu", NULL, NULL }, 144, S_OK, 72, 48, "Earzu at 144 DPI" },
        { { L"earzu-dark", NULL, NULL }, 120, S_OK, 60, 40, "Earzu Dark at 120 DPI" },
        { { L"lntchrome", NULL, NULL }, 96, S_FALSE, -1, -1, "An Aurorae theme without a chrome bar" },
        { { NULL, L"Breeze", NULL }, 96, S_FALSE, -1, -1, "Breeze" },
        { { NULL, L"kvantum", L"Earzu" }, 96, S_FALSE, -1, -1, "Kvantum" },
    };
    typedef HRESULT(WINAPI * PFN_OPEN)(HLNTWIDGETSTYLE *);
    typedef VOID(WINAPI * PFN_CLOSE)(HLNTWIDGETSTYLE);
    typedef HRESULT(WINAPI * PFN_CHROME)(HLNTWIDGETSTYLE, UINT, PINT, PINT);
    HMODULE Engine = GetModuleHandleW(L"lnttheme.dll");
    PFN_OPEN pOpen = (PFN_OPEN)GetProcAddress(Engine, "LntThemeOpenActiveWidgetStyle");
    PFN_CLOSE pClose = (PFN_CLOSE)GetProcAddress(Engine, "LntThemeCloseWidgetStyle");
    PFN_CHROME pChrome = (PFN_CHROME)GetProcAddress(Engine, "LntThemeGetWidgetChromeBarMetrics");
    WCHAR Root[MAX_PATH], Path[MAX_PATH], Saved[3][MAX_PATH];
    BOOL Had[3];
    INT Bar, Button;
    HKEY Key;

    ok(pOpen && pClose && pChrome, "lnttheme.dll misses LntThemeGetWidgetChromeBarMetrics\n");
    if (!pOpen || !pClose || !pChrome)
        return;
    ok(pChrome(NULL, 96, &Bar, &Button) == E_INVALIDARG, "A missing widget style was not refused\n");
    if (RegCreateKeyExW(HKEY_CURRENT_USER, LNT_THEME_KEY, 0, NULL, 0, KEY_ALL_ACCESS, NULL, &Key, NULL) != ERROR_SUCCESS)
    {
        ok(0, "The theme key could not be created\n");
        return;
    }
    for (UINT i = 0; i < 3; i++)
        Had[i] = ReadSelectionValue(Names[i], Saved[i], sizeof(Saved[i]));
    ExpandEnvironmentStringsW(L"%LOCALAPPDATA%\\KDE", Root, _countof(Root));
    CreateDirectoryW(Root, NULL);
    wsprintfW(Path, L"%s\\aurorae", Root);
    CreateDirectoryW(Path, NULL);
    wsprintfW(Path, L"%s\\aurorae\\themes", Root);
    CreateDirectoryW(Path, NULL);
    wsprintfW(Path, L"%s\\aurorae\\themes\\lntchrome", Root);
    CreateDirectoryW(Path, NULL);
    wsprintfW(Path, L"%s\\aurorae\\themes\\lntchrome\\decoration.svg", Root);
    WriteFile2(Path, AuroraeDecoration, sizeof(AuroraeDecoration) - 1);
    wsprintfW(Path, L"%s\\aurorae\\themes\\lntchrome\\lntchromerc", Root);
    WriteFile2(Path, AuroraeConfig, sizeof(AuroraeConfig) - 1);
    for (UINT c = 0; c < _countof(Cases); c++)
    {
        HLNTWIDGETSTYLE Style = NULL;
        HRESULT Result;

        for (UINT i = 0; i < 3; i++)
        {
            if (Cases[c].Value[i])
                RegSetValueExW(Key, Names[i], 0, REG_SZ, (const BYTE *)Cases[c].Value[i],
                               (lstrlenW(Cases[c].Value[i]) + 1) * sizeof(WCHAR));
            else
                RegDeleteValueW(Key, Names[i]);
        }
        ok(pOpen(&Style) == S_OK && Style, "%s: no widget style opened\n", Cases[c].Name);
        if (!Style)
            continue;
        if (c == 0)
        {
            typedef HRESULT(WINAPI * PFN_METRICS)(HLNTWIDGETSTYLE, const LOGFONTW *, UINT, PLNT_CAPTION_METRICS);
            PFN_METRICS pMetrics = (PFN_METRICS)GetProcAddress(Engine, "LntThemeGetWidgetCaptionMetrics");
            LNT_CAPTION_METRICS Metrics = { 0 };
            LOGFONTW Font = { -12 };

            ok(pMetrics && pMetrics(Style, &Font, 96, &Metrics) == S_OK && Metrics.IconLeft == 14 &&
                   Metrics.IconWidth == 16 && Metrics.IconGap == 10 && Metrics.TitleMargin == 24,
               "The Earzu title bar puts the icon at %d, %d wide, the title %d after it and %d without an icon instead "
               "of the spec's 14, 16, 10 and 24\n",
               Metrics.IconLeft, Metrics.IconWidth, Metrics.IconGap, Metrics.TitleMargin);
        }
        Bar = Button = -1;
        Result = pChrome(Style, Cases[c].Dpi, &Bar, &Button);
        ok(Result == Cases[c].Result && Bar == Cases[c].Bar && Button == Cases[c].Button,
           "%s: the chrome bar is 0x%lx, bar %d, button %d instead of 0x%lx, %d, %d\n", Cases[c].Name, Result, Bar,
           Button, Cases[c].Result, Cases[c].Bar, Cases[c].Button);
        pClose(Style);
    }
    for (UINT i = 0; i < 3; i++)
    {
        if (Had[i])
            RegSetValueExW(Key, Names[i], 0, REG_SZ, (const BYTE *)Saved[i], (lstrlenW(Saved[i]) + 1) * sizeof(WCHAR));
        else
            RegDeleteValueW(Key, Names[i]);
    }
    RegCloseKey(Key);
}

static VOID
TestDesktopEffects(VOID)
{
    typedef HRESULT(WINAPI *PFN_PUBLISH)(VOID);
    PFN_PUBLISH pPublish = (PFN_PUBLISH)GetProcAddress(GetModuleHandleW(L"lnttheme.dll"), "LntThemePublishDesktopEffects");
    HWND Desktop = GetDesktopWindow();
    WCHAR Saved[MAX_PATH];
    BOOL Had = ReadSelectionValue(LNT_THEME_VALUE_STYLE, Saved, sizeof(Saved));

    ok(pPublish != NULL, "lnttheme.dll misses LntThemePublishDesktopEffects\n");
    if (!pPublish)
        return;
    SetSelectionValue(LNT_THEME_VALUE_STYLE, L"earzu");
    ok(pPublish() == S_OK, "The Earzu window animations could not be published\n");
    ok((ULONG_PTR)GetPropW(Desktop, DWM_PROP_OPEN_TRANSITION) == DWM_OPEN_TRANSITION_PACK(940, 280) &&
           (ULONG_PTR)GetPropW(Desktop, DWM_PROP_OPEN_TRANSITION_CURVE) == DWM_TRANSITION_CURVE(26, 230, 51, 255),
       "Earzu publishes the window-open transition 0x%Ix with curve 0x%Ix instead of the spec's win-in (scale 0.94, "
       "280 ms, cubic-bezier(.1,.9,.2,1))\n", (size_t)GetPropW(Desktop, DWM_PROP_OPEN_TRANSITION),
       (size_t)GetPropW(Desktop, DWM_PROP_OPEN_TRANSITION_CURVE));
    ok((ULONG_PTR)GetPropW(Desktop, DWM_PROP_CLOSE_TRANSITION) == DWM_OPEN_TRANSITION_PACK(950, 160) &&
           (ULONG_PTR)GetPropW(Desktop, DWM_PROP_CLOSE_TRANSITION_CURVE) == DWM_TRANSITION_CURVE(179, 0, 255, 128),
       "Earzu publishes the window-close transition 0x%Ix with curve 0x%Ix instead of the spec's win-out (scale 0.95, "
       "160 ms, cubic-bezier(.7,0,1,.5))\n", (size_t)GetPropW(Desktop, DWM_PROP_CLOSE_TRANSITION),
       (size_t)GetPropW(Desktop, DWM_PROP_CLOSE_TRANSITION_CURVE));
    ok(!GetPropW(Desktop, DWM_PROP_WALLPAPER_DIM), "The light Earzu style asks the desktop to dim the wallpaper\n");
    SetSelectionValue(LNT_THEME_VALUE_STYLE, L"earzu-dark");
    ok(pPublish() == S_OK, "The dark Earzu desktop effects could not be published\n");
    ok(GetPropW(Desktop, DWM_PROP_WALLPAPER_DIM) != NULL,
       "The dark Earzu style does not ask the desktop to dim a bright wallpaper (wallpaper-dim=true)\n");
    SetSelectionValue(LNT_THEME_VALUE_STYLE, L"default");
    ok(pPublish() == S_OK, "The default window animations could not be published\n");
    ok(!GetPropW(Desktop, DWM_PROP_OPEN_TRANSITION) && !GetPropW(Desktop, DWM_PROP_OPEN_TRANSITION_CURVE),
       "A style without window animations left the open transition 0x%Ix published\n",
       (size_t)GetPropW(Desktop, DWM_PROP_OPEN_TRANSITION));
    ok(!GetPropW(Desktop, DWM_PROP_CLOSE_TRANSITION) && !GetPropW(Desktop, DWM_PROP_CLOSE_TRANSITION_CURVE),
       "A style without window animations left the close transition 0x%Ix published\n",
       (size_t)GetPropW(Desktop, DWM_PROP_CLOSE_TRANSITION));
    ok(!GetPropW(Desktop, DWM_PROP_WALLPAPER_DIM), "A style without wallpaper-dim left the wallpaper dim published\n");
    SetSelectionValue(LNT_THEME_VALUE_STYLE, Had ? Saved : NULL);
    pPublish();
}

static VOID
BeginBuiltinTheme(PWSTR Global, DWORD Size)
{
    typedef HRESULT(WINAPI * PFN_CLEAR)(VOID);
    PFN_CLEAR pClear = (PFN_CLEAR)GetProcAddress(GetModuleHandleW(L"lnttheme.dll"), "LntThemeClearSelection");

    if (ReadSelectionValue(LNT_THEME_VALUE_GLOBAL, Global, Size))
        ok(pClear && pClear() == S_OK, "The global theme '%ls' could not be cleared for the built-in theme\n", Global);
    else
        Global[0] = 0;
}

static VOID
EndBuiltinTheme(PCWSTR Global)
{
    typedef HRESULT(WINAPI * PFN_APPLY)(PCWSTR);
    PFN_APPLY pApply = (PFN_APPLY)GetProcAddress(GetModuleHandleW(L"lnttheme.dll"), "LntThemeApplyGlobalTheme");

    if (Global[0])
        ok(pApply && pApply(Global) == S_OK, "The global theme '%ls' could not be applied again\n", Global);
}

START_TEST(lnttheme)
{
    WCHAR RenderOutput[MAX_PATH], Global[MAX_PATH];

    if (GetEnvironmentVariableW(L"LNTTHEME_RENDER", RenderOutput, _countof(RenderOutput)))
    {
        RenderThemeParts(RenderOutput);
        return;
    }
    if (GetEnvironmentVariableW(L"LNTTHEME_TOAST", RenderOutput, _countof(RenderOutput)))
    {
        RunForeignToast();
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
    BeginBuiltinTheme(Global, sizeof(Global));
    TestColorScheme();
    TestStyleBlurBehind();
    TestAdaptiveGlass();
    TestBackdropLuma();
    TestDesktopEffects();
    TestDefaultStyleProperties();
    TestDefaultStyleMetrics();
    TestGlobalThemeFont();
    TestThemeSelection();
    TestGlobalThemeLauncher();
    TestShellColors();
    TestGlobalThemePanel();
    TestLayoutChoice();
    TestSelectionChangeInRunningProcess();
    TestBreezeCaptionLayout();
    TestChromeBarMetrics();
    EndBuiltinTheme(Global);
}

START_TEST(lnttaskbar)
{
    if (!LoadEngine())
        return;
    if (!CreateFixture())
    {
        ok(0, "The fixture theme could not be written, error %lu\n", GetLastError());
        return;
    }
    TestTaskbar();
}

START_TEST(lntpacked)
{
    if (!LoadEngine())
        return;
    if (!CreateFixture())
    {
        ok(0, "The fixture theme could not be written, error %lu\n", GetLastError());
        return;
    }
    TestPackedSize();
}

START_TEST(lntrender)
{
    WCHAR Global[MAX_PATH];

    if (!LoadEngine())
        return;
    if (!CreateFixture())
    {
        ok(0, "The fixture theme could not be written, error %lu\n", GetLastError());
        return;
    }
    BeginBuiltinTheme(Global, sizeof(Global));
    TestFrames();
    TestElements();
    TestWidgets();
    TestUxthemeButton();
    TestDefaultStyleFidelity();
    TestMsstylesPngImage();
    TestMsstylesValueCache();
    TestMsstylesImageCache();
    TestUnnamedPartsUseEngine();
    TestMsstylesFills();
    TestClassicStyle();
    TestBreezeTitleBar();
    TestShippedBreeze();
    TestShippedEarzu();
    TestAuroraeDecoration();
    TestAuroraeGlyphSizes();
    TestBreezeControls();
    EndBuiltinTheme(Global);
}

START_TEST(lntdock)
{
    TestTaskbarDock();
}

START_TEST(lntdockmotion)
{
    WCHAR Root[MAX_PATH], Previous[MAX_PATH], PreviousGlobal[MAX_PATH];
    HWND Tray = FindWindowW(L"Shell_TrayWnd", NULL);
    MONITORINFO Monitor = { sizeof(Monitor) };
    BOOL HadPrevious, HadPreviousGlobal;
    BAND_CLEAR Clear = { NULL, 0, { NULL }, 0 };
    HKEY Key;

    if (!Tray)
    {
        skip("No taskbar\n");
        return;
    }
    GetMonitorInfoW(MonitorFromWindow(Tray, MONITOR_DEFAULTTOPRIMARY), &Monitor);
    Clear.Tray = Tray;
    Clear.Threshold = Monitor.rcMonitor.bottom - MulDiv(76, GetDpiForWindow(Tray), 96);
    EnumWindows(ClearBandProc, (LPARAM)&Clear);
    HadPrevious = ReadSelectionValue(LNT_THEME_VALUE_STYLE, Previous, sizeof(Previous));
    HadPreviousGlobal = ReadSelectionValue(LNT_THEME_VALUE_GLOBAL, PreviousGlobal, sizeof(PreviousGlobal));
    WriteTaskbarStyle();
    WriteLayoutThemes();
    ExpandEnvironmentStringsW(L"%LOCALAPPDATA%\\KDE", Root, _countof(Root));
    WriteLayoutTheme(Root, L"org.lnttest.docktray", DockTrayLayout);
    if (RegCreateKeyExW(HKEY_CURRENT_USER, LNT_THEME_KEY, 0, NULL, 0, KEY_SET_VALUE, NULL, &Key, NULL) != ERROR_SUCCESS)
        return;
    RegSetValueExW(Key, LNT_THEME_VALUE_STYLE, 0, REG_SZ, (const BYTE *)L"lnttest", sizeof(L"lnttest"));
    SetGlobalThemeValue(L"org.lnttest.docktray");
    SendMessageW(Tray, WM_THEMECHANGED, 0, 0);
    SendMessageW(Tray, WM_APP + 0x101, 0, 0);

    TestTaskbarDockMotion(Tray, &Monitor, GetDpiForWindow(Tray));
    TestTaskbarDockAdaptive(Tray);

    if (HadPrevious)
        RegSetValueExW(Key, LNT_THEME_VALUE_STYLE, 0, REG_SZ, (const BYTE *)Previous,
                       (lstrlenW(Previous) + 1) * sizeof(WCHAR));
    else
        RegDeleteValueW(Key, LNT_THEME_VALUE_STYLE);
    RegCloseKey(Key);
    SetGlobalThemeValue(HadPreviousGlobal ? PreviousGlobal : NULL);
    SendMessageW(Tray, WM_THEMECHANGED, 0, 0);
    SendMessageW(Tray, WM_APP + 0x101, 0, 0);
    while (Clear.Count)
        ShowWindow(Clear.Minimized[--Clear.Count], SW_RESTORE);
}

START_TEST(lntsettings)
{
    TestLauncherSettings();
}

static BOOL
CloseLevel(BYTE Actual, INT Expected)
{
    return abs((INT)Actual - Expected) <= 2;
}

static INT
OverLevel(INT Top, INT Alpha, INT Back)
{
    return (Top * Alpha + Back * (255 - Alpha) + 127) / 255;
}

static VOID
CheckEarzuButtons(PCSTR Mode, COLORREF Accent, COLORREF OnAccent, INT Back, INT FillTop, INT FillAlpha, INT EdgeTop,
                  INT EdgeAlpha, INT BottomTop, INT BottomAlpha)
{
    BITMAPINFO Info = { { sizeof(Info.bmiHeader), 64, -32, 1, 32 } };
    RECT Rect = { 0, 0, 64, 32 };
    ULONG *Bits = NULL;
    HDC Memory = CreateCompatibleDC(NULL);
    HBITMAP Bitmap = CreateDIBSection(Memory, &Info, DIB_RGB_COLORS, (PVOID *)&Bits, NULL, 0), Old;
    HBRUSH Brush = CreateSolidBrush(RGB(Back, Back, Back));
    HTHEME Theme;
    COLORREF Text = 0, Pixel;

    Old = SelectObject(Memory, Bitmap);
    Theme = OpenThemeData(NULL, L"BUTTON");
    ok(Theme && Bits, "%s: no BUTTON theme data\n", Mode);
    if (Theme && Bits)
    {
        FillRect(Memory, &Rect, Brush);
        DrawThemeBackground(Theme, Memory, BP_PUSHBUTTON, PBS_DEFAULTED, &Rect, NULL);
        GdiFlush();
        Pixel = Bits[16 * 64 + 32] & 0xFFFFFF;
        ok(Pixel == RGB(GetBValue(Accent), GetGValue(Accent), GetRValue(Accent)),
           "%s: the default push button face is 0x%06lx instead of the spec's .btn-accent 0x%06lx\n", Mode, Pixel,
           (ULONG)Accent);
        Pixel = Bits[31 * 64 + 32];
        ok(CloseLevel((BYTE)(Pixel >> 16), OverLevel(EdgeTop, EdgeAlpha, GetRValue(Accent))) &&
               CloseLevel((BYTE)(Pixel >> 8), OverLevel(EdgeTop, EdgeAlpha, GetGValue(Accent))) &&
               CloseLevel((BYTE)Pixel, OverLevel(EdgeTop, EdgeAlpha, GetBValue(Accent))),
           "%s: the default push button bottom border is 0x%06lx instead of --stroke-on-accent-edge over the accent, "
           "which runs under the border\n", Mode, Pixel & 0xFFFFFF);
        ok(GetThemeColor(Theme, BP_PUSHBUTTON, PBS_DEFAULTED, TMT_TEXTCOLOR, &Text) == S_OK && Text == OnAccent,
           "%s: the default push button label is 0x%06lx instead of --on-accent 0x%06lx\n", Mode, Text,
           (ULONG)OnAccent);

        FillRect(Memory, &Rect, Brush);
        DrawThemeBackground(Theme, Memory, BP_PUSHBUTTON, PBS_NORMAL, &Rect, NULL);
        GdiFlush();
        Pixel = Bits[16 * 64 + 32];
        ok(CloseLevel(GetBValue(Pixel), OverLevel(FillTop, FillAlpha, Back)) &&
               CloseLevel(GetRValue(Pixel), OverLevel(FillTop, FillAlpha, Back)),
           "%s: the push button face is 0x%06lx instead of --fill-control over the dialog (%d)\n", Mode,
           Pixel & 0xFFFFFF, OverLevel(FillTop, FillAlpha, Back));
        Pixel = Bits[31 * 64 + 32];
        ok(CloseLevel(GetBValue(Pixel), OverLevel(BottomTop, BottomAlpha, Back)),
           "%s: the push button bottom border is 0x%06lx instead of --stroke-control-bottom over the dialog (%d)\n",
           Mode, Pixel & 0xFFFFFF, OverLevel(BottomTop, BottomAlpha, Back));
        ok(GetThemeColor(Theme, BP_PUSHBUTTON, PBS_NORMAL, TMT_TEXTCOLOR, &Text) == S_OK && Text != OnAccent,
           "%s: the push button label 0x%06lx is the accent label\n", Mode, Text);
        CloseThemeData(Theme);
    }
    SelectObject(Memory, Old);
    DeleteObject(Bitmap);
    DeleteObject(Brush);
    DeleteDC(Memory);
}

static VOID
TestEarzuButtons(VOID)
{
    typedef HRESULT(WINAPI * PFN_APPLY)(PCWSTR);
    typedef HRESULT(WINAPI * PFN_CLEAR)(VOID);
    HMODULE Engine = LoadLibraryW(L"lnttheme.dll");
    PFN_APPLY pApply = Engine ? (PFN_APPLY)GetProcAddress(Engine, "LntThemeApplyGlobalTheme") : NULL;
    PFN_CLEAR pClear = Engine ? (PFN_CLEAR)GetProcAddress(Engine, "LntThemeClearSelection") : NULL;

    ok(pApply && pClear, "The theme engine exports are missing\n");
    if (!pApply || !pClear)
        return;
    ok(pApply(L"org.libernt.earzu") == S_OK, "The Earzu global theme was not applied\n");
    ThemeSelectionChanged();
    CheckEarzuButtons("Earzu", RGB(0, 113, 224), RGB(255, 255, 255), 240, 255, 0xB8, 0, 0x4D, 0, 0x2B);
    ok(pApply(L"org.libernt.earzudark") == S_OK, "The Earzu Dark global theme was not applied\n");
    ThemeSelectionChanged();
    CheckEarzuButtons("Earzu Dark", RGB(121, 186, 255), RGB(6, 16, 28), 32, 255, 0x11, 0, 0x29, 255, 0x13);
    pClear();
    ThemeSelectionChanged();
}

static COLORREF
ShellFrameBlend(BYTE Alpha, COLORREF Fore, COLORREF Back)
{
    return RGB((GetRValue(Fore) * Alpha + GetRValue(Back) * (255 - Alpha) + 127) / 255,
               (GetGValue(Fore) * Alpha + GetGValue(Back) * (255 - Alpha) + 127) / 255,
               (GetBValue(Fore) * Alpha + GetBValue(Back) * (255 - Alpha) + 127) / 255);
}

static VOID
CheckSelectionValue(PCWSTR Value, PCWSTR Expected)
{
    WCHAR Text[MAX_PATH];

    ok(ReadSelectionValue(Value, Text, sizeof(Text)) && !lstrcmpW(Text, Expected), "%ls is '%ls' instead of '%ls'\n",
       Value, Text, Expected);
}

static ULONG
HashScrollBarParts(VOID)
{
    static const struct
    {
        int Part;
        int State;
    } Parts[] = { { SBP_ARROWBTN, ABS_DOWNNORMAL }, { SBP_THUMBBTNVERT, SCRBS_NORMAL }, { SBP_LOWERTRACKVERT, SCRBS_NORMAL } };
    BITMAPINFO Info = { { sizeof(Info.bmiHeader), 17, -60, 1, 32 } };
    RECT Rect = { 0, 0, 17, 60 };
    ULONG *Bits = NULL, Hash = 2166136261u;
    HDC Memory = CreateCompatibleDC(NULL);
    HBITMAP Bitmap = CreateDIBSection(Memory, &Info, DIB_RGB_COLORS, (PVOID *)&Bits, NULL, 0), Old;
    HTHEME Theme = OpenThemeData(NULL, L"SCROLLBAR");
    UINT Index;

    Old = SelectObject(Memory, Bitmap);
    for (Index = 0; Theme && Bits && Index < _countof(Parts); Index++)
    {
        FillRect(Memory, &Rect, (HBRUSH)GetStockObject(BLACK_BRUSH));
        DrawThemeBackground(Theme, Memory, Parts[Index].Part, Parts[Index].State, &Rect, NULL);
        GdiFlush();
        Hash = HashBytes(Hash, Bits, 17 * 60 * sizeof(ULONG));
    }
    if (Theme)
        CloseThemeData(Theme);
    SelectObject(Memory, Old);
    DeleteObject(Bitmap);
    DeleteDC(Memory);
    return Hash;
}

static VOID
TestDefaultPackage(VOID)
{
    typedef HRESULT(WINAPI * PFN_APPLY)(PCWSTR);
    typedef HRESULT(WINAPI * PFN_CLEAR)(VOID);
    typedef HRESULT(WINAPI * PFN_SHELL)(PLNT_SHELL_COLORS);
    typedef HRESULT(WINAPI * PFN_LAYOUT)(LNT_LAYOUT *);
    typedef HRESULT(WINAPI * PFN_WIDGET_PANEL)(PCWSTR, PLNT_PANEL_LAYOUT, PUINT);
    typedef HRESULT(WINAPI * PFN_OPEN_ACTIVE)(DWORD, HLNTSTYLE *);
    typedef HRESULT(WINAPI * PFN_GLASS)(HLNTSTYLE, PCWSTR, PULONG, PULONG);
    typedef HRESULT(WINAPI * PFN_ADAPTIVE)(HLNTSTYLE, PCWSTR, ULONG, COLORREF *, PULONG);
    typedef VOID(WINAPI * PFN_CLOSE)(HLNTSTYLE);
    typedef HRESULT(WINAPI * PFN_OPEN_WIDGET)(HLNTWIDGETSTYLE *);
    typedef HRESULT(WINAPI * PFN_FRAME_GLASS)(HLNTWIDGETSTYLE, BOOL, PLNT_FRAME_GLASS);
    typedef VOID(WINAPI * PFN_CLOSE_WIDGET)(HLNTWIDGETSTYLE);
    static const WCHAR AccentKey[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\Accent";
    static const PCWSTR Images[] = { L"widgets/panel-background", L"dialogs/background", L"widgets/tooltip" };
    const COLORREF White = RGB(255, 255, 255), Black = RGB(0, 0, 0), Window = RGB(32, 32, 32);
    HMODULE Engine = LoadLibraryW(L"lnttheme.dll");
    PFN_APPLY pApply = Engine ? (PFN_APPLY)GetProcAddress(Engine, "LntThemeApplyGlobalTheme") : NULL;
    PFN_CLEAR pClear = Engine ? (PFN_CLEAR)GetProcAddress(Engine, "LntThemeClearSelection") : NULL;
    PFN_SHELL pShell = Engine ? (PFN_SHELL)GetProcAddress(Engine, "LntThemeGetShellColors") : NULL;
    PFN_LAYOUT pLayout = Engine ? (PFN_LAYOUT)GetProcAddress(Engine, "LntThemeGetActiveLayout") : NULL;
    PFN_WIDGET_PANEL pWidget = Engine ? (PFN_WIDGET_PANEL)GetProcAddress(Engine, "LntThemeGetActiveWidgetPanel") : NULL;
    PFN_OPEN_ACTIVE pOpen = Engine ? (PFN_OPEN_ACTIVE)GetProcAddress(Engine, "LntThemeOpenActiveStyle") : NULL;
    PFN_GLASS pGlass = Engine ? (PFN_GLASS)GetProcAddress(Engine, "LntThemeGetStyleGlass") : NULL;
    PFN_ADAPTIVE pAdaptive = Engine ? (PFN_ADAPTIVE)GetProcAddress(Engine, "LntThemeGetAdaptiveGlass") : NULL;
    PFN_CLOSE pClose = Engine ? (PFN_CLOSE)GetProcAddress(Engine, "LntThemeCloseStyle") : NULL;
    PFN_OPEN_WIDGET pOpenWidget = Engine ? (PFN_OPEN_WIDGET)GetProcAddress(Engine, "LntThemeOpenActiveWidgetStyle") : NULL;
    PFN_FRAME_GLASS pFrameGlass = Engine ? (PFN_FRAME_GLASS)GetProcAddress(Engine, "LntThemeGetWidgetFrameGlass") : NULL;
    PFN_CLOSE_WIDGET pCloseWidget = Engine ? (PFN_CLOSE_WIDGET)GetProcAddress(Engine, "LntThemeCloseWidgetStyle") : NULL;
    BYTE Before[32], After[32];
    DWORD BeforeSize = sizeof(Before), AfterSize = sizeof(After);
    NONCLIENTMETRICSW Metrics = { sizeof(Metrics) };
    ULONG ScrollBars;
    BOOL HadAccent, HasAccent;
    LNT_SHELL_COLORS Colors;
    LNT_LAYOUT Layout = LntLayoutDefault;
    LNT_PANEL_LAYOUT Panel;
    LNT_FRAME_GLASS Frame;
    HLNTSTYLE Style = NULL;
    HLNTWIDGETSTYLE Widgets = NULL;
    ULONG Blur, Saturation, Alpha, Luma;
    COLORREF Tint;
    UINT Index;

    ok(pApply && pClear && pShell && pLayout && pWidget && pOpen && pGlass && pAdaptive && pClose && pOpenWidget &&
           pFrameGlass && pCloseWidget,
       "The theme engine exports are missing\n");
    if (!pApply || !pClear || !pShell || !pLayout || !pWidget || !pOpen || !pGlass || !pAdaptive || !pClose ||
        !pOpenWidget || !pFrameGlass || !pCloseWidget)
        return;
    HadAccent = RegGetValueW(HKEY_CURRENT_USER, AccentKey, L"AccentPalette", RRF_RT_REG_BINARY, NULL, Before,
                             &BeforeSize) == ERROR_SUCCESS;
    SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(Metrics), &Metrics, 0);
    ScrollBars = HashScrollBarParts();
    ok(pApply(L"org.libernt.default") == S_OK, "The LiberNT default global theme was not applied\n");
    ThemeSelectionChanged();
    ok(HashScrollBarParts() == ScrollBars, "The default package draws its scroll bars unlike the default visual style\n");
    {
        LNTSCROLLMETRICS Scroll = { sizeof(Scroll), TRUE, -1 };
        NONCLIENTMETRICSW Applied = { sizeof(Applied) };

        ok(SystemParametersInfoW(SPI_GETLNTSCROLLMETRICS, sizeof(Scroll), &Scroll, 0) && !Scroll.bNoArrows &&
               Scroll.iMinThumb == 0,
           "The default package publishes scroll bars without arrows %d and a minimum thumb of %d instead of the "
           "system scroll bar\n", Scroll.bNoArrows, Scroll.iMinThumb);
        SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(Applied), &Applied, 0);
        ok(Applied.iScrollWidth == Metrics.iScrollWidth && Applied.iScrollHeight == Metrics.iScrollHeight,
           "The default package changed the scroll bar size from %dx%d to %dx%d\n", Metrics.iScrollWidth,
           Metrics.iScrollHeight, Applied.iScrollWidth, Applied.iScrollHeight);
    }
    CheckSelectionValue(LNT_THEME_VALUE_COLORS, L"LiberNT");
    CheckSelectionValue(LNT_THEME_VALUE_STYLE, L"libernt");
    CheckSelectionValue(LNT_THEME_VALUE_WIDGETSTYLE, L"kvantum");
    CheckSelectionValue(LNT_THEME_VALUE_WIDGETS, L"LiberNT");
    CheckSelectionValue(LNT_THEME_VALUE_DECORATION, L"libernt");
    HasAccent = RegGetValueW(HKEY_CURRENT_USER, AccentKey, L"AccentPalette", RRF_RT_REG_BINARY, NULL, After,
                             &AfterSize) == ERROR_SUCCESS;
    ok(HasAccent == HadAccent && (!HadAccent || (AfterSize == BeforeSize && !memcmp(Before, After, BeforeSize))),
       "The default package changed the accent palette (before %d, after %d)\n", HadAccent, HasAccent);
    ZeroMemory(&Colors, sizeof(Colors));
    ok(pShell(&Colors) == S_OK, "The default package gave no shell colours\n");
    {
        const struct
        {
            const char *Name;
            COLORREF Actual;
            COLORREF Expected;
        } Palette[] = {
            { "Window", Colors.Window, Window },
            { "Text", Colors.Text, White },
            { "TextSecondary", Colors.TextSecondary, ShellFrameBlend(0xC5, White, Window) },
            { "TextTertiary", Colors.TextTertiary, ShellFrameBlend(0x8B, White, Window) },
            { "TextDisabled", Colors.TextDisabled, ShellFrameBlend(0x5D, White, Window) },
            { "SubtleHover", Colors.SubtleHover, ShellFrameBlend(0x0F, White, Window) },
            { "SubtlePressed", Colors.SubtlePressed, ShellFrameBlend(0x0A, White, Window) },
            { "Selected", Colors.Selected, ShellFrameBlend(0x0F, White, Window) },
            { "Card", Colors.Card, ShellFrameBlend(0x0D, White, Window) },
            { "CardHover", Colors.CardHover, ShellFrameBlend(0x15, White, Window) },
            { "CardBorder", Colors.CardBorder, ShellFrameBlend(0x19, Black, Window) },
            { "Divider", Colors.Divider, ShellFrameBlend(0x15, White, Window) },
            { "ControlFill", Colors.ControlFill, ShellFrameBlend(0x0F, White, Window) },
            { "ControlFillFocus", Colors.ControlFillFocus, RGB(0x1F, 0x1F, 0x1F) },
            { "ControlStroke", Colors.ControlStroke, ShellFrameBlend(0x12, White, Window) },
            { "ControlStrongStroke", Colors.ControlStrongStroke, ShellFrameBlend(0x8B, White, Window) },
            { "Accent", Colors.Accent, HadAccent ? RGB(Before[4], Before[5], Before[6]) : RGB(121, 186, 255) },
            { "AccentText", Colors.AccentText, Black },
            { "Glyph", Colors.Glyph, White },
            { "CloseHover", Colors.CloseHover, RGB(0xC4, 0x2B, 0x1C) },
            { "CloseText", Colors.CloseText, White },
            { "TabStrip", Colors.TabStrip, RGB(32, 32, 32) },
            { "TabSelected", Colors.TabSelected, RGB(43, 43, 43) },
            { "ToolbarBand", Colors.ToolbarBand, RGB(43, 43, 43) },
            { "Content", Colors.Content, Window },
            { "Link", Colors.Link, HadAccent ? RGB(Before[0], Before[1], Before[2]) : RGB(179, 212, 246) },
        };

        for (Index = 0; Index < _countof(Palette); Index++)
            ok(Palette[Index].Actual == Palette[Index].Expected,
               "The default package's %s is 0x%06lx instead of the shell frame's dark 0x%06lx\n", Palette[Index].Name,
               Palette[Index].Actual, Palette[Index].Expected);
        ok(Colors.Dark, "The default package's shell colours are not dark\n");
        ok(Colors.AccentFromSystem, "The default package does not take the accent from the system\n");
    }
    {
        BYTE Palette[32];

        for (Index = 0; Index < sizeof(Palette); Index++)
            Palette[Index] = (BYTE)(0x10 + Index * 7);
        RegSetKeyValueW(HKEY_CURRENT_USER, AccentKey, L"AccentPalette", REG_BINARY, Palette, sizeof(Palette));
        ZeroMemory(&Colors, sizeof(Colors));
        ok(pShell(&Colors) == S_OK && Colors.Accent == RGB(Palette[4], Palette[5], Palette[6]) &&
               Colors.Link == RGB(Palette[0], Palette[1], Palette[2]),
           "With a new accent palette the default package's accent is 0x%06lx and link 0x%06lx instead of 0x%06lx "
           "and 0x%06lx\n", Colors.Accent, Colors.Link, RGB(Palette[4], Palette[5], Palette[6]),
           RGB(Palette[0], Palette[1], Palette[2]));
        if (HadAccent)
            RegSetKeyValueW(HKEY_CURRENT_USER, AccentKey, L"AccentPalette", REG_BINARY, Before, BeforeSize);
        else
            RegDeleteKeyValueW(HKEY_CURRENT_USER, AccentKey, L"AccentPalette");
    }
    ok(pLayout(&Layout) == S_OK && Layout == LntLayoutScript, "The default package's layout is %d instead of its script\n",
       Layout);
    ZeroMemory(&Panel, sizeof(Panel));
    ok(pWidget(L"org.libernt.earzu.start", &Panel, &Index) == S_OK && Panel.Location == LntPanelBottom &&
           Panel.Alignment == LntPanelAlignCenter && Panel.LengthMode == LntPanelLengthFit && Panel.Height == 60,
       "The Earzu launcher is not on a centred 60 px dock: location %d alignment %d length %d height %d\n",
       Panel.Location, Panel.Alignment, Panel.LengthMode, Panel.Height);
    ZeroMemory(&Panel, sizeof(Panel));
    ok(pWidget(L"org.kde.plasma.systemtray", &Panel, &Index) == S_OK && Panel.Location == LntPanelBottom &&
           Panel.Alignment == LntPanelAlignRight && Panel.LengthMode == LntPanelLengthFit && Panel.Height == 60,
       "The tray is not on its own right 60 px panel: location %d alignment %d length %d height %d\n",
       Panel.Location, Panel.Alignment, Panel.LengthMode, Panel.Height);
    if (pOpen(LNT_STYLE_TRANSLUCENT, &Style) == S_OK && Style)
    {
        for (Index = 0; Index < _countof(Images); Index++)
        {
            Blur = Saturation = 0;
            ok(pGlass(Style, Images[Index], &Blur, &Saturation) == S_OK && Blur == 20 && Saturation == 125,
               "%ls glass blurs %lu at %lu %% instead of the DWM material's 20 at 125 %%\n", Images[Index], Blur,
               Saturation);
            for (Luma = 0; Luma <= 1000; Luma += 500)
            {
                Tint = 0;
                Alpha = 0;
                ok(pAdaptive(Style, Images[Index], Luma, &Tint, &Alpha) == S_OK && Tint == RGB(20, 20, 22) &&
                       Alpha == 158,
                   "%ls at luma %lu tints 0x%06lx at %lu instead of the DWM material's 0x161414 at 158\n",
                   Images[Index], Luma, Tint, Alpha);
            }
        }
        pClose(Style);
    }
    else
        ok(FALSE, "The default package's Plasma style did not open\n");
    if (pOpenWidget(&Widgets) == S_OK && Widgets)
    {
        ZeroMemory(&Frame, sizeof(Frame));
        ok(pFrameGlass(Widgets, TRUE, &Frame) == S_OK && Frame.Blur96 == 20 && Frame.Saturation == 125 &&
               Frame.Tint == RGB(20, 20, 22) && Frame.Alpha == 158,
           "The default frame glass blurs %lu at %lu %% with tint 0x%06lx at %u instead of the DWM material\n",
           Frame.Blur96, Frame.Saturation, Frame.Tint, Frame.Alpha);
        pCloseWidget(Widgets);
    }
    else
        ok(FALSE, "The default package's widget style did not open\n");
    ok(pApply(L"org.libernt.earzudark") == S_OK, "The Earzu Dark global theme was not applied\n");
    ZeroMemory(&Colors, sizeof(Colors));
    ok(pShell(&Colors) == S_OK && Colors.AccentFromSystem, "Earzu Dark does not follow the user's accent\n");
    pClear();
    ThemeSelectionChanged();
}

static VOID
CheckEarzuMenuGlass(HMODULE Engine)
{
    typedef HRESULT(WINAPI * PFN_OPEN_ACTIVE)(DWORD, HLNTSTYLE *);
    typedef HRESULT(WINAPI * PFN_LUMA)(HLNTSTYLE, const RECT *, PULONG);
    typedef HRESULT(WINAPI * PFN_ADAPTIVE)(HLNTSTYLE, PCWSTR, ULONG, COLORREF *, PULONG);
    typedef HRESULT(WINAPI * PFN_GLASS)(HLNTSTYLE, PCWSTR, PULONG, PULONG);
    typedef VOID(WINAPI * PFN_CLOSE)(HLNTSTYLE);
    typedef HRESULT(WINAPI * PFN_PUBLISH)(VOID);
    typedef ULONG(WINAPI * PFN_READS)(VOID);
    PFN_OPEN_ACTIVE pOpen = (PFN_OPEN_ACTIVE)GetProcAddress(Engine, "LntThemeOpenActiveStyle");
    PFN_LUMA pLuma = (PFN_LUMA)GetProcAddress(Engine, "LntThemeGetWallpaperLuma");
    PFN_ADAPTIVE pAdaptive = (PFN_ADAPTIVE)GetProcAddress(Engine, "LntThemeGetAdaptiveGlass");
    PFN_GLASS pGlass = (PFN_GLASS)GetProcAddress(Engine, "LntThemeGetStyleGlass");
    PFN_CLOSE pClose = (PFN_CLOSE)GetProcAddress(Engine, "LntThemeCloseStyle");
    PFN_PUBLISH pPublish = (PFN_PUBLISH)GetProcAddress(Engine, "LntThemePublishDesktopEffects");
    PFN_READS pReads = (PFN_READS)GetProcAddress(Engine, "LntThemeGetBackdropReadCount");
    LNTMENUGLASS *Glass = (LNTMENUGLASS *)calloc(1, sizeof(LNTMENUGLASS));
    HLNTSTYLE Style = NULL;
    ULONG Blur = 0, Saturation = 0, Alpha = 0, Luma = 0, Level, Reads, Mismatch = 0;
    COLORREF Tint = 0;
    RECT Cell;

    ok(pOpen && pLuma && pAdaptive && pGlass && pClose && pPublish && pReads && Glass, "The adaptive glass exports are missing\n");
    if (!pOpen || !pLuma || !pAdaptive || !pGlass || !pClose || !pPublish || !pReads || !Glass)
    {
        free(Glass);
        return;
    }
    Reads = pReads();
    ok(pPublish() == S_OK, "The desktop effects were not published\n");
    Reads = pReads() - Reads;
    ok(Reads == 1, "Publishing the menu glass read the wallpaper settings %lu times\n", Reads);
    Glass->cbSize = sizeof(*Glass);
    ok(SystemParametersInfoW(SPI_GETLNTMENUGLASS, 0, Glass, 0), "SPI_GETLNTMENUGLASS failed, error %lu\n",
       GetLastError());
    if (pOpen(LNT_STYLE_TRANSLUCENT, &Style) == S_OK && Style)
    {
        ok(pGlass(Style, L"dialogs/background", &Blur, &Saturation) == S_OK &&
               Glass->ulGlass == DWM_BACKDROP_GLASS(Blur, Saturation) && Glass->crKey != 0 &&
               Glass->ulWindowLuma == 950,
           "Earzu publishes menu glass 0x%08lx over key 0x%06lx with window luma %lu instead of the thick material "
           "0x%08lx and the spec's .95 for windows\n", Glass->ulGlass, (ULONG)Glass->crKey, Glass->ulWindowLuma,
           DWM_BACKDROP_GLASS(Blur, Saturation));
        for (Level = 0; Level < LNT_GLASS_LEVELS; Level++)
        {
            if (pAdaptive(Style, L"dialogs/background", Level * 20, &Tint, &Alpha) != S_OK ||
                Glass->crTint[Level] != Tint || Glass->bAlpha[Level] != Alpha)
                Mismatch++;
        }
        ok(Mismatch == 0, "%lu of the published glass levels differ from the spec's adaptive tint\n", Mismatch);
        Cell.left = Glass->rcGrid.left + MulDiv(Glass->rcGrid.right - Glass->rcGrid.left, 32, LNT_GLASS_GRID_COLUMNS);
        Cell.right = Glass->rcGrid.left + MulDiv(Glass->rcGrid.right - Glass->rcGrid.left, 33, LNT_GLASS_GRID_COLUMNS);
        Cell.top = Glass->rcGrid.top + MulDiv(Glass->rcGrid.bottom - Glass->rcGrid.top, 18, LNT_GLASS_GRID_ROWS);
        Cell.bottom = Glass->rcGrid.top + MulDiv(Glass->rcGrid.bottom - Glass->rcGrid.top, 19, LNT_GLASS_GRID_ROWS);
        ok(pLuma(Style, &Cell, &Luma) == S_OK && Glass->bLuma[18][32] == Luma / 4,
           "The published wallpaper luma at the screen centre is %u instead of %lu\n", Glass->bLuma[18][32] * 4, Luma);
        Cell.left = Glass->rcGrid.left + MulDiv(Glass->rcGrid.right - Glass->rcGrid.left, 63, LNT_GLASS_GRID_COLUMNS);
        Cell.right = Glass->rcGrid.right;
        Cell.top = Glass->rcGrid.top + MulDiv(Glass->rcGrid.bottom - Glass->rcGrid.top, 35, LNT_GLASS_GRID_ROWS);
        Cell.bottom = Glass->rcGrid.bottom;
        ok(pLuma(Style, &Cell, &Luma) == S_OK && Glass->bLuma[35][63] == Luma / 4,
           "The published wallpaper luma in the last corner is %u instead of %lu\n", Glass->bLuma[35][63] * 4, Luma);
        pClose(Style);
    }
    free(Glass);
}

static BOOL
WriteUnevenWallpaper(PCWSTR Path)
{
    BYTE File[sizeof(BITMAPFILEHEADER) + sizeof(BITMAPINFOHEADER) + 64 * 64 * 4];
    BITMAPFILEHEADER Header = { 0 };
    BITMAPINFOHEADER Info = { sizeof(Info), 64, 64, 1, 32 };
    BYTE *Pixel = File + sizeof(Header) + sizeof(Info);

    ZeroMemory(File, sizeof(File));
    Header.bfType = 0x4D42;
    Header.bfSize = sizeof(File);
    Header.bfOffBits = sizeof(Header) + sizeof(Info);
    CopyMemory(File, &Header, sizeof(Header));
    /* The second header starts at offset 14, where a pointer to it would not be aligned */
    CopyMemory(File + sizeof(Header), &Info, sizeof(Info));
    for (UINT Y = 0; Y < 64; Y++)
    {
        for (UINT X = 0; X < 64; X++, Pixel += 4)
            Pixel[0] = Pixel[1] = Pixel[2] = (BYTE)(X * 3 + Y);
    }
    return WriteFile2(Path, File, sizeof(File));
}

static VOID
CheckPublishedLumaGrid(HMODULE Engine)
{
    typedef HRESULT(WINAPI * PFN_OPEN_ACTIVE)(DWORD, HLNTSTYLE *);
    typedef HRESULT(WINAPI * PFN_LUMA)(HLNTSTYLE, const RECT *, PULONG);
    typedef VOID(WINAPI * PFN_CLOSE)(HLNTSTYLE);
    typedef HRESULT(WINAPI * PFN_PUBLISH)(VOID);
    static const struct
    {
        PCWSTR Style;
        PCSTR Name;
    } Modes[] = { { L"10", "fill" }, { L"22", "span" } };
    static const PCWSTR Names[] = { L"WallpaperStyle", L"TileWallpaper" };
    PFN_OPEN_ACTIVE pOpen = (PFN_OPEN_ACTIVE)GetProcAddress(Engine, "LntThemeOpenActiveStyle");
    PFN_LUMA pLuma = (PFN_LUMA)GetProcAddress(Engine, "LntThemeGetWallpaperLuma");
    PFN_CLOSE pClose = (PFN_CLOSE)GetProcAddress(Engine, "LntThemeCloseStyle");
    PFN_PUBLISH pPublish = (PFN_PUBLISH)GetProcAddress(Engine, "LntThemePublishDesktopEffects");
    LNTMENUGLASS *Glass = (LNTMENUGLASS *)calloc(1, sizeof(LNTMENUGLASS));
    WCHAR Wallpaper[MAX_PATH] = L"", Folder[MAX_PATH], Path[MAX_PATH] = L"";
    BYTE Saved[2][64];
    DWORD Size[2], Type[2], Length;
    BOOL Had[2], WallpaperChanged = FALSE, Changed[2] = { FALSE, FALSE };
    HLNTSTYLE Style = NULL;
    ULONG Luma, Mismatch, Failed, Lowest, Highest;
    LONG Error;
    RECT Cell;
    HKEY Key;

    if (!pOpen || !pLuma || !pClose || !pPublish || !Glass)
    {
        ok(0, "The published grid can't be read\n");
        free(Glass);
        return;
    }
    Error = RegOpenKeyExW(HKEY_CURRENT_USER, L"Control Panel\\Desktop", 0, KEY_QUERY_VALUE | KEY_SET_VALUE, &Key);
    ok(Error == ERROR_SUCCESS, "The desktop settings could not be opened: %ld\n", Error);
    if (Error != ERROR_SUCCESS)
    {
        free(Glass);
        return;
    }
    for (UINT i = 0; i < _countof(Names); i++)
    {
        Size[i] = sizeof(Saved[i]);
        Error = RegQueryValueExW(Key, Names[i], NULL, &Type[i], Saved[i], &Size[i]);
        Had[i] = Error == ERROR_SUCCESS;
        ok(Had[i] || Error == ERROR_FILE_NOT_FOUND, "%ls could not be read: %ld\n", Names[i], Error);
        if (!Had[i] && Error != ERROR_FILE_NOT_FOUND)
        {
            RegCloseKey(Key);
            free(Glass);
            return;
        }
    }
    if (!SystemParametersInfoW(SPI_GETDESKWALLPAPER, _countof(Wallpaper), Wallpaper, 0))
    {
        ok(0, "The wallpaper could not be read: %lu\n", GetLastError());
        goto Done;
    }
    Length = GetTempPathW(_countof(Folder), Folder);
    if (!Length || Length >= _countof(Folder) || !GetTempFileNameW(Folder, L"lnt", 0, Path))
    {
        ok(0, "The file of the uneven wallpaper could not be reserved: %lu\n", GetLastError());
        Path[0] = 0;
        goto Done;
    }
    if (!WriteUnevenWallpaper(Path))
    {
        ok(0, "The uneven wallpaper could not be written: %lu\n", GetLastError());
        goto Done;
    }
    WallpaperChanged = TRUE;
    if (!SystemParametersInfoW(SPI_SETDESKWALLPAPER, 0, Path, SPIF_UPDATEINIFILE))
    {
        ok(0, "The uneven wallpaper could not be set: %lu\n", GetLastError());
        goto Done;
    }
    Error = RegSetValueExW(Key, L"TileWallpaper", 0, REG_SZ, (const BYTE *)L"0", sizeof(L"0"));
    ok(Error == ERROR_SUCCESS, "The tiling could not be turned off: %ld\n", Error);
    if (Error != ERROR_SUCCESS)
        goto Done;
    Changed[1] = TRUE;
    for (UINT Mode = 0; Mode < _countof(Modes); Mode++)
    {
        Error = RegSetValueExW(Key, L"WallpaperStyle", 0, REG_SZ, (const BYTE *)Modes[Mode].Style,
                               (lstrlenW(Modes[Mode].Style) + 1) * sizeof(WCHAR));
        ok(Error == ERROR_SUCCESS, "%s: the mode could not be set: %ld\n", Modes[Mode].Name, Error);
        if (Error != ERROR_SUCCESS)
            break;
        Changed[0] = TRUE;
        if (pPublish() != S_OK)
        {
            ok(0, "%s: the desktop effects were not published\n", Modes[Mode].Name);
            break;
        }
        ZeroMemory(Glass, sizeof(*Glass));
        Glass->cbSize = sizeof(*Glass);
        if (!SystemParametersInfoW(SPI_GETLNTMENUGLASS, 0, Glass, 0) ||
            pOpen(LNT_STYLE_TRANSLUCENT, &Style) != S_OK || !Style)
        {
            ok(0, "%s: the published grid or the style could not be read\n", Modes[Mode].Name);
            break;
        }
        Mismatch = Failed = Highest = 0;
        Lowest = MAXDWORD;
        for (LONG Row = 0; Row < LNT_GLASS_GRID_ROWS; Row++)
        {
            for (LONG Column = 0; Column < LNT_GLASS_GRID_COLUMNS; Column++)
            {
                Cell.left = Glass->rcGrid.left + MulDiv(Glass->rcGrid.right - Glass->rcGrid.left, Column,
                                                        LNT_GLASS_GRID_COLUMNS);
                Cell.right = Glass->rcGrid.left + MulDiv(Glass->rcGrid.right - Glass->rcGrid.left, Column + 1,
                                                         LNT_GLASS_GRID_COLUMNS);
                Cell.top = Glass->rcGrid.top + MulDiv(Glass->rcGrid.bottom - Glass->rcGrid.top, Row,
                                                      LNT_GLASS_GRID_ROWS);
                Cell.bottom = Glass->rcGrid.top + MulDiv(Glass->rcGrid.bottom - Glass->rcGrid.top, Row + 1,
                                                         LNT_GLASS_GRID_ROWS);
                if (pLuma(Style, &Cell, &Luma) != S_OK)
                {
                    Failed++;
                    continue;
                }
                if (Glass->bLuma[Row][Column] != Luma / 4)
                    Mismatch++;
                Lowest = min(Lowest, Luma);
                Highest = max(Highest, Luma);
            }
        }
        pClose(Style);
        Style = NULL;
        ok(Failed == 0, "%s: %lu cells could not be read one by one\n", Modes[Mode].Name, Failed);
        ok(Mismatch == 0, "%s: %lu published cells differ from the cells read one by one\n", Modes[Mode].Name, Mismatch);
        ok(Lowest < Highest, "%s: the uneven wallpaper gives %lu everywhere\n", Modes[Mode].Name, Lowest);
    }

Done:
    for (UINT i = 0; i < _countof(Names); i++)
    {
        if (!Changed[i])
            continue;
        Error = Had[i] ? RegSetValueExW(Key, Names[i], 0, Type[i], Saved[i], Size[i]) : RegDeleteValueW(Key, Names[i]);
        ok(Error == ERROR_SUCCESS, "%ls could not be restored: %ld\n", Names[i], Error);
    }
    RegCloseKey(Key);
    if (WallpaperChanged)
    {
        ok(SystemParametersInfoW(SPI_SETDESKWALLPAPER, 0, Wallpaper, SPIF_UPDATEINIFILE),
           "The wallpaper could not be restored: %lu\n", GetLastError());
        ok(pPublish() == S_OK, "The desktop effects were not published again\n");
    }
    if (Path[0])
        ok(DeleteFileW(Path), "The file of the uneven wallpaper could not be deleted: %lu\n", GetLastError());
    free(Glass);
}

/* The spec's --shadow-64 for the active window and --shadow-window-inactive, as "0 y blur alpha" CSS layers */
static VOID
CheckWindowShadow(PCSTR Theme, const LNTSHADOWLAYER Expected[2 * LNT_SHADOW_LAYERS])
{
    LNTWINDOWSHADOW Shadow;
    const LNTSHADOWLAYER *Layer = Shadow.Active;
    UINT Index, Mismatch = 0;

    ZeroMemory(&Shadow, sizeof(Shadow));
    Shadow.cbSize = sizeof(Shadow);
    ok(SystemParametersInfoW(SPI_GETLNTWINDOWSHADOW, 0, &Shadow, 0), "SPI_GETLNTWINDOWSHADOW failed, error %lu\n",
       GetLastError());
    for (Index = 0; Index < 2 * LNT_SHADOW_LAYERS; Index++)
    {
        if (Layer[Index].iOffsetY != Expected[Index].iOffsetY || Layer[Index].uBlur != Expected[Index].uBlur ||
            Layer[Index].uAlpha != Expected[Index].uAlpha)
        {
            ok(FALSE, "%s publishes window shadow layer %u as 0 %dpx %upx alpha %u instead of 0 %dpx %upx alpha %u\n",
               Theme, Index, Layer[Index].iOffsetY, Layer[Index].uBlur, Layer[Index].uAlpha, Expected[Index].iOffsetY,
               Expected[Index].uBlur, Expected[Index].uAlpha);
            Mismatch++;
        }
    }
    ok(Mismatch == 0, "%s publishes %u window shadow layers that differ from the spec\n", Theme, Mismatch);
}

static VOID
TestEarzuMenuMetrics(VOID)
{
    typedef HRESULT(WINAPI * PFN_APPLY)(PCWSTR);
    typedef HRESULT(WINAPI * PFN_CLEAR)(VOID);
    HMODULE Engine = LoadLibraryW(L"lnttheme.dll");
    PFN_APPLY pApply = Engine ? (PFN_APPLY)GetProcAddress(Engine, "LntThemeApplyGlobalTheme") : NULL;
    PFN_CLEAR pClear = Engine ? (PFN_CLEAR)GetProcAddress(Engine, "LntThemeClearSelection") : NULL;
    static const LNTSHADOWLAYER LightShadow[] = { { 36, 90, 0x4d }, { 10, 26, 0x24 }, { 14, 36, 0x29 }, { 3, 8, 0x14 } };
    static const LNTSHADOWLAYER DarkShadow[] = { { 36, 90, 0x99 }, { 10, 26, 0x52 }, { 14, 36, 0x57 }, { 3, 8, 0x33 } };
    static const LNTSHADOWLAYER SystemShadow[2 * LNT_SHADOW_LAYERS] = { { 0 } };
    LNTMENUMETRICS Metrics = { sizeof(Metrics) };
    LNTMENUGLASS *Glass;

    ok(pApply && pClear, "The theme engine exports are missing\n");
    if (!pApply || !pClear)
        return;
    ok(pApply(L"org.libernt.earzu") == S_OK, "The Earzu global theme was not applied\n");
    ok(SystemParametersInfoW(SPI_GETLNTMENUMETRICS, 0, &Metrics, 0), "SPI_GETLNTMENUMETRICS failed, error %lu\n",
       GetLastError());
    ok(Metrics.iItemHeight == 32 && Metrics.iItemPadding == 10 && Metrics.iIconGap == 12 && Metrics.iPadding == 4 &&
           Metrics.iSeparatorHeight == 9 && Metrics.iMinWidth == 192 && Metrics.iRadius == 8 &&
           Metrics.iItemRadius == 4,
       "Earzu publishes menu metrics %d/%d/%d/%d/%d/%d/%d/%d instead of the spec's 32 px items, 10 px padding, "
       "12 px icon gap, 4 px menu padding, 9 px separators, 200 px menus, 8 px corners and 4 px item corners\n",
       Metrics.iItemHeight, Metrics.iItemPadding, Metrics.iIconGap, Metrics.iPadding, Metrics.iSeparatorHeight,
       Metrics.iMinWidth, Metrics.iRadius, Metrics.iItemRadius);
    ok((ULONG_PTR)GetPropW(GetDesktopWindow(), DWM_PROP_MENU_TRANSITION) == DWM_MENU_TRANSITION_PACK(940, 220, -4) &&
           (ULONG_PTR)GetPropW(GetDesktopWindow(), DWM_PROP_MENU_TRANSITION_CURVE) ==
               DWM_TRANSITION_CURVE(26, 230, 51, 255),
       "Earzu publishes menu transition 0x%08Ix on curve 0x%08Ix instead of the spec's menu-in: 94%% scale, 220 ms, "
       "4 px up, on its ease-out\n", (size_t)GetPropW(GetDesktopWindow(), DWM_PROP_MENU_TRANSITION),
       (size_t)GetPropW(GetDesktopWindow(), DWM_PROP_MENU_TRANSITION_CURVE));
    CheckEarzuMenuGlass(Engine);
    CheckPublishedLumaGrid(Engine);
    {
        LNTMENUARROW *Arrow = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*Arrow));
        INT Size = MulDiv(16, GetDpiForSystem(), 96), Tip, Mid;

        ok(Arrow != NULL, "No memory for the menu arrow\n");
        if (Arrow)
        {
            Arrow->cbSize = sizeof(*Arrow);
            ok(SystemParametersInfoW(SPI_GETLNTMENUARROW, 0, Arrow, 0) && Arrow->iSize == Size,
               "Earzu publishes a %d px submenu arrow instead of its Kvantum indicator.size 16 at %d px\n",
               Arrow->iSize, Size);
            if (Arrow->iSize == Size)
            {
                Tip = MulDiv(10, Size, 16);
                Mid = Size / 2;
                ok((Arrow->ulNormal[Mid * Size + Tip] >> 24) != 0 && (Arrow->ulNormal[Mid * Size + Size / 8] >> 24) == 0,
                   "Earzu's published submenu arrow is not the chevron: alpha 0x%02lx at its tip and 0x%02lx at its "
                   "left\n", Arrow->ulNormal[Mid * Size + Tip] >> 24, Arrow->ulNormal[Mid * Size + Size / 8] >> 24);
                ok(Arrow->ulDisabled[Mid * Size + Tip] != Arrow->ulNormal[Mid * Size + Tip],
                   "Earzu's disabled submenu arrow is drawn like its normal one\n");
            }
            HeapFree(GetProcessHeap(), 0, Arrow);
        }
    }
    CheckWindowShadow("Earzu", LightShadow);
    ok(GetPropW(GetDesktopWindow(), DWM_PROP_GLASS_CLIP) != NULL,
       "Earzu does not ask for glass that blurs only the backdrop under it, as CSS backdrop-filter does\n");
    ok(pApply(L"org.libernt.earzudark") == S_OK, "The Earzu Dark global theme was not applied\n");
    CheckWindowShadow("Earzu Dark", DarkShadow);
    ok(GetPropW(GetDesktopWindow(), DWM_PROP_GLASS_CLIP) != NULL, "Earzu Dark does not ask for the CSS glass blur\n");
    ok(pClear() == S_OK, "The selection was not cleared\n");
    CheckWindowShadow("A selection without a KDE theme", SystemShadow);
    ok(!GetPropW(GetDesktopWindow(), DWM_PROP_GLASS_CLIP), "Without a KDE theme the CSS glass blur stays requested\n");
    Glass = (LNTMENUGLASS *)calloc(1, sizeof(LNTMENUGLASS));
    if (Glass)
    {
        Glass->cbSize = sizeof(*Glass);
        ok(SystemParametersInfoW(SPI_GETLNTMENUGLASS, 0, Glass, 0) && Glass->ulGlass == 0 && Glass->crKey == 0,
           "Without a KDE theme the menu glass stays 0x%08lx over key 0x%06lx\n", Glass->ulGlass, (ULONG)Glass->crKey);
        free(Glass);
    }
    ok(!GetPropW(GetDesktopWindow(), DWM_PROP_MENU_TRANSITION) &&
           !GetPropW(GetDesktopWindow(), DWM_PROP_MENU_TRANSITION_CURVE),
       "Without a KDE theme the menu transition stays published\n");
    ZeroMemory(&Metrics, sizeof(Metrics));
    Metrics.cbSize = sizeof(Metrics);
    ok(SystemParametersInfoW(SPI_GETLNTMENUMETRICS, 0, &Metrics, 0) && Metrics.iItemHeight == 0 &&
           Metrics.iPadding == 0 && Metrics.iMinWidth == 0,
       "Without a KDE theme the menu metrics stay %d/%d/%d\n", Metrics.iItemHeight, Metrics.iPadding,
       Metrics.iMinWidth);
    {
        LNTMENUARROW *Arrow = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*Arrow));

        if (Arrow)
        {
            Arrow->cbSize = sizeof(*Arrow);
            ok(SystemParametersInfoW(SPI_GETLNTMENUARROW, 0, Arrow, 0) && Arrow->iSize == 0,
               "Clearing the theme leaves a %d px submenu arrow published\n", Arrow->iSize);
            HeapFree(GetProcessHeap(), 0, Arrow);
        }
    }
}

static BOOL
FilesShown(PVOID Context)
{
    HWND Files = FindWindowW(L"CabinetWClass", NULL);

    return Files && IsWindowVisible(Files);
}

static BOOL
ChooseThemeInSettings(PCWSTR Theme)
{
    WCHAR Command[MAX_PATH * 2], Path[MAX_PATH];
    STARTUPINFOW Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Process;
    DWORD Exit = 1;

    ExpandEnvironmentStringsW(L"%SystemRoot%\\ImmersiveControlPanel\\SystemSettings.exe", Path, ARRAYSIZE(Path));
    wsprintfW(Command, L"\"%s\" /selftest settings-choose personalization Theme \"%s\"", Path, Theme);
    if (!CreateProcessW(Path, Command, NULL, NULL, FALSE, 0, NULL, NULL, &Startup, &Process))
        return FALSE;
    WaitForSingleObject(Process.hProcess, INFINITE);
    GetExitCodeProcess(Process.hProcess, &Exit);
    CloseHandle(Process.hThread);
    CloseHandle(Process.hProcess);
    return Exit == 0;
}

static BOOL CALLBACK
TraceExplorerWindowProc(HWND Window, LPARAM Param)
{
    WCHAR Class[64] = L"", Title[96] = L"";
    DWORD Pid = 0;

    GetWindowThreadProcessId(Window, &Pid);
    if (Pid != (DWORD)Param || !IsWindowVisible(Window))
        return TRUE;
    GetClassNameW(Window, Class, ARRAYSIZE(Class));
    InternalGetWindowText(Window, Title, ARRAYSIZE(Title));
    trace("Explorer window %p '%ls' '%ls'\n", Window, Class, Title);
    return TRUE;
}

static HWND
SyncExplorer(HWND Tray, HWND Files)
{
    DWORD_PTR Result = 0;

    SendMessageTimeoutW(Tray, WM_NULL, 0, 0, SMTO_ABORTIFHUNG, 5000, &Result);
    if (Files)
        SendMessageTimeoutW(Files, WM_NULL, 0, 0, SMTO_ABORTIFHUNG, 5000, &Result);
    return FindWindowW(L"#32770", L"Assertion Failed");
}

static VOID
TestScrimTeardown(HWND Tray)
{
    static const PCWSTR Steps[] = { L"Earzu", L"Classic", L"Earzu", L"Classic" };
    DWORD_PTR Result = 0;
    HWND Files, Assert = NULL;
    UINT i;

    ok(ChooseThemeInSettings(L"LiberNT"), "Settings did not apply LiberNT\n");
    ShellExecuteW(NULL, L"open", L"explorer.exe", L"::{450D8FBA-AD25-11D0-98A8-0800361B1103}", NULL, SW_SHOWNORMAL);
    ok(WaitShown(FilesShown, NULL), "File Explorer did not open\n");
    Files = FindWindowW(L"CabinetWClass", NULL);

    for (i = 0; i < ARRAYSIZE(Steps) && !Assert; i++)
    {
        ok(ChooseThemeInSettings(Steps[i]), "Settings did not apply %ls\n", Steps[i]);
        SendMessageTimeoutW(HWND_BROADCAST, WM_SETTINGCHANGE, 0, (LPARAM)L"ImmersiveColorSet", SMTO_ABORTIFHUNG, 10000,
                            &Result);
        Assert = SyncExplorer(Tray, Files);
        ok(Assert == NULL, "Explorer raised an assertion after Settings applied %ls (step %u)\n", Steps[i], i);
        ok(IsWindow(Tray), "Explorer's taskbar was destroyed after Settings applied %ls (step %u)\n", Steps[i], i);
        ok((FindWindowW(L"PlasmaTaskbarScrim", NULL) != NULL) == !lstrcmpW(Steps[i], L"Earzu"),
           "After %ls the taskbar scrim is %s\n", Steps[i], FindWindowW(L"PlasmaTaskbarScrim", NULL) ? "there" : "gone");
    }
    ok(IsWindow(Tray), "Explorer's taskbar was destroyed during the theme switches\n");
    if (IsWindow(Tray) && !SendMessageTimeoutW(Tray, WM_NULL, 0, 0, SMTO_ABORTIFHUNG, 5000, &Result))
    {
        DWORD Pid = 0;

        GetWindowThreadProcessId(Tray, &Pid);
        EnumWindows(TraceExplorerWindowProc, Pid);
        ok(0, "Explorer stopped responding after the theme switches\n");
    }

    if (Assert)
        PostMessageW(Assert, WM_COMMAND, IDIGNORE, 0);
    if (Files)
        PostMessageW(Files, WM_CLOSE, 0, 0);
    ChooseThemeInSettings(L"LiberNT");
}

START_TEST(lntscrim)
{
    HWND Tray = FindWindowW(L"Shell_TrayWnd", NULL);

    ok(Tray != NULL, "Explorer shows no taskbar\n");
    if (Tray)
        TestScrimTeardown(Tray);
}

START_TEST(lntmaterial)
{
    HWND Tray = FindWindowW(L"Shell_TrayWnd", NULL);
    HDC Screen = GetDC(NULL);
    UINT Dpi = GetDeviceCaps(Screen, LOGPIXELSY);

    ReleaseDC(NULL, Screen);
    TestEarzuMenuMetrics();
    TestEarzuButtons();
    TestDefaultPackage();
    ok(Tray != NULL, "Explorer shows no taskbar\n");
    if (Tray)
        TestTaskbarDockMaterial(Tray, Dpi);
}
