/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Tests the Frutiger Aero global theme package
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <winreg.h>
#include <wingdi.h>
#include <winuser.h>
#include <uxtheme.h>
#include <vssym32.h>
#include <libernt/lnttheme.h>

#define THEME_ID L"org.libernt.frutigeraero"
#define THEME_STYLE L"frutiger-aero"

typedef struct _SURFACE
{
    HDC Dc;
    HBITMAP Bitmap;
    HGDIOBJ Old;
    ULONG *Bits;
    INT Width;
    INT Height;
} SURFACE;

static BOOL CALLBACK
FindTheme(LNT_THEME_KIND Kind, PCWSTR Id, PCWSTR Name, PVOID Context)
{
    if (Kind != LntThemeKindGlobal || lstrcmpW(Id, THEME_ID))
        return TRUE;
    ok(!lstrcmpW(Name, L"Frutiger Aero"), "The theme is named '%ls'\n", Name);
    *(BOOL *)Context = TRUE;
    return FALSE;
}

static BOOL
CreateSurface(SURFACE *Surface, INT Width, INT Height)
{
    BITMAPINFO Info = { { sizeof(Info.bmiHeader), Width, -Height, 1, 32 } };

    ZeroMemory(Surface, sizeof(*Surface));
    Surface->Dc = CreateCompatibleDC(NULL);
    Surface->Bitmap = CreateDIBSection(Surface->Dc, &Info, DIB_RGB_COLORS, (PVOID *)&Surface->Bits, NULL, 0);
    Surface->Width = Width;
    Surface->Height = Height;
    if (!Surface->Bitmap)
        return FALSE;
    Surface->Old = SelectObject(Surface->Dc, Surface->Bitmap);
    return TRUE;
}

static VOID
DeleteSurface(SURFACE *Surface)
{
    if (Surface->Bitmap)
    {
        SelectObject(Surface->Dc, Surface->Old);
        DeleteObject(Surface->Bitmap);
    }
    DeleteDC(Surface->Dc);
}

static ULONG
HashSurface(const SURFACE *Surface)
{
    ULONG Hash = 2166136261u;
    INT i;

    for (i = 0; i < Surface->Width * Surface->Height; i++)
        Hash = (Hash ^ (Surface->Bits[i] & 0xFFFFFF)) * 16777619u;
    return Hash;
}

static ULONG
DrawPart(HLNTWIDGETSTYLE Style, SURFACE *Surface, PCWSTR Class, INT Part, INT State)
{
    LNT_MSSTYLES_PART Entry = { 0 };
    RECT Rect = { 0, 0, Surface->Width, Surface->Height };
    HRESULT (WINAPI *pDraw)(HLNTWIDGETSTYLE, HDC, const LNT_MSSTYLES_PART *, const RECT *, const RECT *) =
        (PVOID)GetProcAddress(GetModuleHandleW(L"lnttheme.dll"), "LntThemeDrawWidgetPart");
    HRESULT Result;

    Entry.ClassName = Class;
    Entry.PartId = Part;
    Entry.StateId = State;
    Entry.Dpi = 96;
    FillRect(Surface->Dc, &Rect, (HBRUSH)GetStockObject(WHITE_BRUSH));
    Result = pDraw(Style, Surface->Dc, &Entry, &Rect, NULL);
    GdiFlush();
    ok(Result == S_OK, "%ls part %d state %d returned 0x%08lx\n", Class, Part, State, Result);
    return HashSurface(Surface);
}

static VOID
CheckPixel(const SURFACE *Surface, INT X, INT Y, ULONG Expected, PCSTR What)
{
    ULONG Pixel = Surface->Bits[Y * Surface->Width + X] & 0xFFFFFF;

    ok(abs((INT)(Pixel >> 16) - (INT)(Expected >> 16)) <= 2 &&
           abs((INT)(Pixel >> 8 & 0xFF) - (INT)(Expected >> 8 & 0xFF)) <= 2 &&
           abs((INT)(Pixel & 0xFF) - (INT)(Expected & 0xFF)) <= 2,
       "%s is 0x%06lx instead of 0x%06lx\n", What, Pixel, Expected);
}

static VOID
TestStyle(HMODULE Engine)
{
    static const struct
    {
        PCWSTR Image;
        PCWSTR Prefixes[7];
    } Frames[] = { { L"dialogs/background", { L"", L"mask", L"shadow" } },
                   { L"widgets/panel-background", { L"", L"mask", L"shadow" } },
                   { L"widgets/tooltip", { L"", L"mask", L"shadow" } },
                   { L"widgets/background", { L"" } },
                   { L"widgets/frame", { L"" } },
                   { L"widgets/button", { L"normal", L"hover", L"pressed", L"focus", L"toolbutton-hover", L"toolbutton-pressed" } },
                   { L"widgets/lineedit", { L"base", L"focus" } },
                   { L"widgets/listitem", { L"normal", L"hover", L"pressed" } },
                   { L"widgets/viewitem", { L"hover", L"selected", L"selected+hover", L"pressed" } },
                   { L"widgets/tasks", { L"normal", L"minimized", L"hover", L"focus", L"stack", L"attention" } },
                   { L"widgets/tabbar", { L"north-active-tab", L"south-active-tab" } },
                   { L"widgets/scrollbar", { L"background-vertical", L"background-horizontal", L"slider", L"mouseover-slider" } },
                   { L"widgets/slider", { L"groove", L"groove-highlight" } },
                   { L"widgets/bar_meter_horizontal", { L"bar-inactive", L"bar-active" } },
                   { L"widgets/plasmoidheading", { L"header", L"footer" } } };
    HRESULT (WINAPI *pOpen)(DWORD, HLNTSTYLE *) = (PVOID)GetProcAddress(Engine, "LntThemeOpenActiveStyle");
    HRESULT (WINAPI *pHas)(HLNTSTYLE, PCWSTR, PCWSTR) = (PVOID)GetProcAddress(Engine, "LntThemeHasFrame");
    HRESULT (WINAPI *pLauncher)(LNT_LAUNCHER *) = (PVOID)GetProcAddress(Engine, "LntThemeGetActiveLauncher");
    LNT_LAUNCHER Launcher = LntLauncherDefault;
    HRESULT (WINAPI *pBlur)(HLNTSTYLE) = (PVOID)GetProcAddress(Engine, "LntThemeGetStyleBlurBehind");
    VOID (WINAPI *pClose)(HLNTSTYLE) = (PVOID)GetProcAddress(Engine, "LntThemeCloseStyle");
    HLNTSTYLE Style = NULL;
    HRESULT Result;
    UINT i, j;

    ok(pLauncher && pLauncher(&Launcher) == S_OK && Launcher == LntLauncherAero, "The launcher is %d\n", Launcher);
    Result = pOpen(0, &Style);
    ok(Result == S_OK, "The Plasma style could not be opened: 0x%08lx\n", Result);
    if (Result != S_OK)
        return;
    ok(pBlur(Style) == S_OK, "The style does not ask for blur\n");
    for (i = 0; i < ARRAYSIZE(Frames); i++)
    {
        for (j = 0; j < ARRAYSIZE(Frames[i].Prefixes) && Frames[i].Prefixes[j]; j++)
        {
            ok(pHas(Style, Frames[i].Image, Frames[i].Prefixes[j]) == S_OK, "%ls has no '%ls' frame\n", Frames[i].Image,
               Frames[i].Prefixes[j]);
        }
    }
    pClose(Style);
}

static VOID
TestControls(HMODULE Engine)
{
    static const struct
    {
        INT Part;
        UINT Dpi;
        INT Width;
    } Widths[] = { { WP_MINBUTTON, 96, 29 }, { WP_MAXBUTTON, 96, 27 }, { WP_RESTOREBUTTON, 96, 27 },
                   { WP_CLOSEBUTTON, 96, 49 }, { WP_CLOSEBUTTON, 192, 98 } };
    static const INT Buttons[] = { WP_MINBUTTON, WP_MAXBUTTON, WP_RESTOREBUTTON, WP_CLOSEBUTTON, WP_HELPBUTTON };
    HRESULT (WINAPI *pOpen)(HLNTWIDGETSTYLE *) = (PVOID)GetProcAddress(Engine, "LntThemeOpenActiveWidgetStyle");
    VOID (WINAPI *pClose)(HLNTWIDGETSTYLE) = (PVOID)GetProcAddress(Engine, "LntThemeCloseWidgetStyle");
    HRESULT (WINAPI *pMetrics)(HLNTWIDGETSTYLE, const LOGFONTW *, UINT, PLNT_CAPTION_METRICS) =
        (PVOID)GetProcAddress(Engine, "LntThemeGetWidgetCaptionMetrics");
    HRESULT (WINAPI *pWidth)(HLNTWIDGETSTYLE, INT, UINT, PINT) =
        (PVOID)GetProcAddress(Engine, "LntThemeGetWidgetCaptionButtonWidth");
    HRESULT (WINAPI *pGlass)(HLNTWIDGETSTYLE, BOOL, PLNT_FRAME_GLASS) =
        (PVOID)GetProcAddress(Engine, "LntThemeGetWidgetFrameGlass");
    HRESULT (WINAPI *pShell)(PLNT_SHELL_COLORS) = (PVOID)GetProcAddress(Engine, "LntThemeGetShellColors");
    LNT_SHELL_COLORS Shell = { 0 };
    NONCLIENTMETRICSW Fonts = { sizeof(Fonts) };
    LNT_CAPTION_METRICS Metrics = { 0 };
    LNT_FRAME_GLASS Glass = { 0 };
    HLNTWIDGETSTYLE Style = NULL;
    ULONG Hash[8];
    SURFACE Surface;
    HRESULT Result;
    UINT i, j;

    Result = pOpen(&Style);
    ok(Result == S_OK, "The widget style could not be opened: 0x%08lx\n", Result);
    if (Result != S_OK)
        return;
    ok(pShell && pShell(&Shell) == S_OK, "The shell colours could not be read\n");
    ok(!Shell.SchemeSelection, "The shell fields use the Edit part, which this theme does not draw\n");
    ok(!Shell.Dark && Shell.Window == RGB(238, 246, 251) && Shell.Content == RGB(255, 255, 255),
       "The shell window is 0x%06lx, its content 0x%06lx\n", Shell.Window, Shell.Content);
    SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(Fonts), &Fonts, 0);
    ok(pMetrics(Style, &Fonts.lfCaptionFont, 96, &Metrics) == S_OK, "The caption metrics could not be read\n");
    ok(Metrics.ButtonWidth == 27 && Metrics.ButtonSize == 20 && Metrics.ButtonSpacing == 0 && Metrics.TopMargin == 1,
       "The caption buttons are %dx%d, %d apart and %d from the top\n", (INT)Metrics.ButtonWidth, (INT)Metrics.ButtonSize,
       (INT)Metrics.ButtonSpacing, (INT)Metrics.TopMargin);
    ok(pWidth != NULL, "LntThemeGetWidgetCaptionButtonWidth is missing\n");
    for (i = 0; pWidth && i < ARRAYSIZE(Widths); i++)
    {
        INT Width = 0;

        Result = pWidth(Style, Widths[i].Part, Widths[i].Dpi, &Width);
        ok(Result == S_OK && Width == Widths[i].Width, "Caption button %d at %u DPI is %d wide instead of %d (0x%08lx)\n",
           Widths[i].Part, Widths[i].Dpi, Width, Widths[i].Width, Result);
    }

    ok(pGlass(Style, TRUE, &Glass) == S_OK, "The active frame has no glass\n");
    ok(abs(GetRValue(Glass.Tint) - 43) <= 1 && abs(GetGValue(Glass.Tint) - 22) <= 1 &&
           abs(GetBValue(Glass.Tint) - 15) <= 1 && abs(Glass.Alpha - 0x36) <= 1 && Glass.Blur96 == 12 && Glass.Saturation == 49,
       "The active glass is 0x%06lx at %u\n", Glass.Tint, Glass.Alpha);
    ok(Glass.Glow == RGB(43, 82, 117), "The glass glows in 0x%06lx\n", Glass.Glow);
    ok(pGlass(Style, FALSE, &Glass) == S_OK, "The inactive frame has no glass\n");
    ok(abs(GetRValue(Glass.Tint) - 43) <= 1 && abs(GetGValue(Glass.Tint) - 22) <= 1 &&
           abs(GetBValue(Glass.Tint) - 15) <= 1 && abs(Glass.Alpha - 0x36) <= 1,
       "The inactive glass is 0x%06lx at %u\n", Glass.Tint, Glass.Alpha);
    ok(Glass.Blur96 == 9 && Glass.Saturation == 71 && Glass.Glow == RGB(41, 68, 97), "The inactive glass keeps %lu percent and glows in 0x%06lx\n",
       Glass.Saturation, Glass.Glow);

    if (CreateSurface(&Surface, 49, 20))
    {
        for (i = 0; i < ARRAYSIZE(Buttons); i++)
        {
            for (j = 0; j < 8; j++)
                Hash[j] = DrawPart(Style, &Surface, L"WINDOW", Buttons[i], j + 1);
            ok(Hash[0] != Hash[1] && Hash[1] != Hash[2] && Hash[0] != Hash[2],
               "Caption button %d looks the same at rest, under the pointer and pressed\n", Buttons[i]);
            ok((Hash[0] != Hash[4]) == (Buttons[i] == WP_CLOSEBUTTON || Buttons[i] == WP_HELPBUTTON),
               "Caption button %d looks %s in an inactive window\n", Buttons[i], Hash[0] == Hash[4] ? "the same" : "different");
        }
        DrawPart(Style, &Surface, L"WINDOW", WP_CLOSEBUTTON, CBS_NORMAL);
        CheckPixel(&Surface, 24, 15, 0xC9715C, "The lower half of the close button");
        CheckPixel(&Surface, 24, 4, 0xE29A93, "The upper half of the close button");
    }
    DeleteSurface(&Surface);

    if (CreateSurface(&Surface, 75, 23))
    {
        DrawPart(Style, &Surface, L"BUTTON", BP_PUSHBUTTON, PBS_NORMAL);
        CheckPixel(&Surface, 37, 0, 0x8E8F8F, "The border of a push button");
        CheckPixel(&Surface, 37, 6, 0xF2F2F2, "The upper half of a push button");
        DrawPart(Style, &Surface, L"BUTTON", BP_PUSHBUTTON, PBS_HOT);
        CheckPixel(&Surface, 37, 0, 0x3C7FB1, "The border of a hot push button");
        CheckPixel(&Surface, 37, 6, 0xEAF6FD, "The upper half of a hot push button");
        DrawPart(Style, &Surface, L"BUTTON", BP_PUSHBUTTON, PBS_DISABLED);
        CheckPixel(&Surface, 37, 11, 0xF4F4F4, "A disabled push button");
    }
    DeleteSurface(&Surface);
    pClose(Style);
}

START_TEST(lntfrutigeraero)
{
    HMODULE Engine = LoadLibraryW(L"lnttheme.dll");
    HRESULT (WINAPI *pEnum)(LNT_ENUM_THEME_PROC, PVOID) = Engine ? (PVOID)GetProcAddress(Engine, "LntThemeEnumThemes") : NULL;
    HRESULT (WINAPI *pApply)(PCWSTR) = Engine ? (PVOID)GetProcAddress(Engine, "LntThemeApplyGlobalTheme") : NULL;
    HRESULT (WINAPI *pClear)(VOID) = Engine ? (PVOID)GetProcAddress(Engine, "LntThemeClearSelection") : NULL;
    static const struct
    {
        PCWSTR Value;
        PCWSTR Expected;
    } Selections[] = { { LNT_THEME_VALUE_GLOBAL, THEME_ID },
                       { LNT_THEME_VALUE_WIDGETS, L"FrutigerAero" },
                       { LNT_THEME_VALUE_DECORATION, THEME_STYLE } };
    WCHAR Previous[MAX_PATH] = L"", Text[MAX_PATH];
    DWORD Size = sizeof(Previous);
    BOOL Found = FALSE;
    HRESULT Result;
    UINT i;

    if (!pEnum || !pApply || !pClear)
    {
        skip("The theme engine is not available\n");
        return;
    }
    if (RegGetValueW(HKEY_CURRENT_USER, LNT_THEME_KEY, LNT_THEME_VALUE_GLOBAL, RRF_RT_REG_SZ, NULL, Previous, &Size) !=
        ERROR_SUCCESS)
    {
        Previous[0] = 0;
    }
    pEnum(FindTheme, &Found);
    ok(Found, "The Frutiger Aero theme is not installed\n");
    Result = pApply(THEME_ID);
    ok(Result == S_OK, "The Frutiger Aero theme could not be applied: 0x%08lx\n", Result);
    if (Result == S_OK)
    {
        for (i = 0; i < ARRAYSIZE(Selections); i++)
        {
            Size = sizeof(Text);
            Text[0] = 0;
            RegGetValueW(HKEY_CURRENT_USER, LNT_THEME_KEY, Selections[i].Value, RRF_RT_REG_SZ, NULL, Text, &Size);
            ok(!lstrcmpW(Text, Selections[i].Expected), "%ls is '%ls'\n", Selections[i].Value, Text);
        }
        TestStyle(Engine);
        TestControls(Engine);
    }
    if (Previous[0])
        pApply(Previous);
    else
        pClear();
}
