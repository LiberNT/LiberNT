/*
 * PROJECT:     LiberNT Snipping Tool
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Theme engine: Win11 light/dark palettes, fonts, and DPI scaling
 * COPYRIGHT:   Copyright 2026 LiberNT Contributors
 *
 * HOW THIS FILE WORKS:
 *   1. DpiScale(px) converts a layout measurement written for a 96 DPI screen
 *      (100% display scaling) into actual pixels for the current monitor DPI.
 *   2. Blend(a, b, pctB) linearly mixes two RGB colors so dark-mode surfaces
 *      (cards, borders, hover states) derive naturally from the DWM backdrop.
 *   3. Theme_Apply(dark, dpi) queries LiberNT's shell material color via
 *      DwmSettingsLoadShellMaterial(), fills every role in g_theme, and creates
 *      the UI fonts using the first installed face in PickFace().
 */

#include "app.h"
#include <libernt/colorscheme.h>
#include <libernt/dwmsettings.h>

/* Global theme palette and font bundle read by all UI paint routines. */
Theme g_theme;

#define PERSONALIZE_REG_PATH L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize"

/*
 * Read a REG_DWORD value from HKCU\...\Themes\Personalize.
 * Returns TRUE if the value exists and is a valid 32-bit DWORD.
 */
static BOOL ReadPersonalizeDword(const WCHAR *valueName, DWORD *outValue)
{
    HKEY key = NULL;
    DWORD type = 0;
    DWORD size = sizeof(*outValue);
    LONG err;

    err = RegOpenKeyExW(HKEY_CURRENT_USER, PERSONALIZE_REG_PATH, 0, KEY_QUERY_VALUE, &key);
    if (err != ERROR_SUCCESS)
        return FALSE;

    err = RegQueryValueExW(key, valueName, NULL, &type, (LPBYTE)outValue, &size);
    RegCloseKey(key);
    return (err == ERROR_SUCCESS && type == REG_DWORD && size == sizeof(*outValue));
}

/*
 * Query the current Light/Dark mode at runtime using the Windows 11 / LiberNT
 * Personalize registry keys:
 *   1. AppsUseLightTheme   (0 = Dark mode, 1 = Light mode)
 *   2. SystemUsesLightTheme (0 = Dark mode, 1 = Light mode)
 *   3. DwmSettingsReadColorScheme() fallback if neither key exists.
 */
BOOL Theme_IsDarkMode(void)
{
    DWORD value = 0;

    if (ReadPersonalizeDword(L"AppsUseLightTheme", &value))
        return value == 0;

    if (ReadPersonalizeDword(L"SystemUsesLightTheme", &value))
        return value == 0;

    return DwmSettingsReadColorScheme() == DWM_COLOR_SCHEME_DARK;
}

/* Fallback colors when running without an active DWM shell material. */
#define LIGHT_WINDOW_BG        RGB(0xF3, 0xF3, 0xF3)
#define LIGHT_CARD_BG          RGB(0xFB, 0xFB, 0xFB)
#define LIGHT_LIST_BG          RGB(0xFC, 0xFC, 0xFC)
#define LIGHT_BORDER           RGB(0xE5, 0xE5, 0xE5)
#define LIGHT_HOVER_BG         RGB(0xEA, 0xEA, 0xEA)
#define LIGHT_SEL_BG           RGB(0xD5, 0xE4, 0xF2)
#define LIGHT_TEXT_MAIN        RGB(0x1B, 0x1B, 0x1B)
#define LIGHT_TEXT_SECONDARY   RGB(0x5D, 0x5D, 0x5D)
#define LIGHT_TEXT_DISABLED    RGB(0xA0, 0xA0, 0xA0)
#define LIGHT_ACCENT           RGB(0x00, 0x67, 0xC0)
#define LIGHT_ACCENT_HOVER     RGB(0x19, 0x75, 0xC5)
#define LIGHT_ACCENT_PRESSED   RGB(0x31, 0x83, 0xCA)
#define LIGHT_INPUT_BORDER     RGB(0xD1, 0xD1, 0xD1)
#define LIGHT_SCROLL_THUMB     RGB(0xC5, 0xC5, 0xC5)
#define LIGHT_SCROLL_THUMB_HOT RGB(0xA6, 0xA6, 0xA6)

#define DARK_FALLBACK_BASE     RGB(0x20, 0x20, 0x20)
#define DARK_TEXT_SECONDARY    RGB(0xC5, 0xC5, 0xC5)
#define DARK_TEXT_DISABLED     RGB(0x71, 0x71, 0x71)
#define DARK_DANGER_TEXT       RGB(0xFF, 0x99, 0xA4)

#define COLOR_WHITE            RGB(0xFF, 0xFF, 0xFF)
#define COLOR_BLACK            RGB(0x00, 0x00, 0x00)
#define COLOR_CLOSE_RED        RGB(0xC4, 0x2B, 0x1C)

/* Font point sizes (scaled to pixels by MakeFont using g_app.dpi / 72). */
#define FONT_PT_SMALL          8
#define FONT_PT_CAPTION        9
#define FONT_PT_BODY           10
#define FONT_PT_MEDIUM         12
#define FONT_PT_TITLE          15
#define FONT_PT_BIG            20

/*
 * Scale a 96-DPI pixel value to the current monitor DPI.
 * MulDiv(px, dpi, 96) performs exact rounded integer scaling without overflow.
 */
int DpiScale(int px)
{
    int dpi = g_app.dpi > 0 ? g_app.dpi : DEFAULT_DPI;
    return MulDiv(px, dpi, DEFAULT_DPI);
}

/*
 * Linearly blend color 'a' toward color 'b' by 'pctB' percent (0..100).
 *   pctB == 0   -> returns 'a'
 *   pctB == 100 -> returns 'b'
 */
COLORREF Blend(COLORREF a, COLORREF b, int pctB)
{
    int pctA = 100 - pctB;
    return RGB((GetRValue(a) * pctA + GetRValue(b) * pctB) / 100,
               (GetGValue(a) * pctA + GetGValue(b) * pctB) / 100,
               (GetBValue(a) * pctA + GetBValue(b) * pctB) / 100);
}

/* Create a ClearType TrueType font sized in typographic points (72 pt/inch). */
static HFONT MakeFont(int pointSize, int weight, const WCHAR *face)
{
    LOGFONTW lf;
    int dpi = g_app.dpi > 0 ? g_app.dpi : DEFAULT_DPI;

    ZeroMemory(&lf, sizeof(lf));
    /* Negative lfHeight tells GDI to match character em-height in pixels. */
    lf.lfHeight = -MulDiv(pointSize, dpi, 72);
    lf.lfWeight = weight;
    lf.lfCharSet = DEFAULT_CHARSET;
    lf.lfQuality = CLEARTYPE_QUALITY;
    lf.lfOutPrecision = OUT_TT_PRECIS;
    StringCchCopyW(lf.lfFaceName, ARRAYSIZE(lf.lfFaceName), face);
    return CreateFontIndirectW(&lf);
}

/*
 * Pick the best installed UI typeface: try Windows 11's Segoe UI Variable Text
 * first, then classic Segoe UI, then Tahoma, falling back to MS Shell Dlg 2.
 * The result is cached for the lifetime of the process.
 */
static const WCHAR *PickFace(void)
{
    static WCHAR s_face[LF_FACESIZE];
    static BOOL s_done = FALSE;
    const WCHAR *candidates[] = { L"Segoe UI Variable Text", L"Segoe UI", L"Tahoma" };
    HDC dc;
    int i;

    if (s_done)
        return s_face;

    dc = GetDC(NULL);
    StringCchCopyW(s_face, ARRAYSIZE(s_face), L"MS Shell Dlg 2");
    if (dc)
    {
        for (i = 0; i < (int)ARRAYSIZE(candidates); i++)
        {
            HFONT font = MakeFont(FONT_PT_BODY, FW_NORMAL, candidates[i]);
            HGDIOBJ old;
            WCHAR resolved[LF_FACESIZE] = L"";
            if (!font)
                continue;
            old = SelectObject(dc, font);
            GetTextFaceW(dc, ARRAYSIZE(resolved), resolved);
            SelectObject(dc, old);
            DeleteObject(font);
            if (resolved[0])
            {
                StringCchCopyW(s_face, ARRAYSIZE(s_face), candidates[i]);
                if (lstrcmpiW(resolved, candidates[i]) == 0)
                    break;
            }
        }
        ReleaseDC(NULL, dc);
    }
    s_done = TRUE;
    return s_face;
}

void Theme_Free(void)
{
    HFONT *fonts[] = { &g_theme.fCaption, &g_theme.fTitle, &g_theme.fBody,
                       &g_theme.fBodySemi, &g_theme.fSmall, &g_theme.fSmallSemi,
                       &g_theme.fMed, &g_theme.fMedSemi, &g_theme.fBig };
    int i;

    for (i = 0; i < (int)ARRAYSIZE(fonts); i++)
    {
        if (*fonts[i])
        {
            DeleteObject(*fonts[i]);
            *fonts[i] = NULL;
        }
    }
}

void Theme_Apply(BOOL dark, int dpi)
{
    const WCHAR *face;
    (void)dpi;

    Theme_Free();
    ZeroMemory(&g_theme, sizeof(g_theme));
    g_theme.dark = dark;

    /* Ask LiberNT's DWM theme for the shared light/dark shell backdrop material. */
    if (!DwmSettingsLoadShellMaterial(dark ? DWM_COLOR_SCHEME_DARK : DWM_COLOR_SCHEME_LIGHT,
                                      &g_theme.material, &g_theme.materialOpacity))
    {
        g_theme.materialOpacity = -1;
    }

    if (!dark)
    {
        /* Light mode palette (matches LiberNT Task Manager). */
        g_theme.winBg          = LIGHT_WINDOW_BG;
        g_theme.captionText    = LIGHT_TEXT_MAIN;
        g_theme.cardBg         = LIGHT_CARD_BG;
        g_theme.cardBorder     = LIGHT_BORDER;
        g_theme.listBg         = LIGHT_LIST_BG;
        g_theme.headerBg       = LIGHT_WINDOW_BG;
        g_theme.hoverBg        = LIGHT_HOVER_BG;
        g_theme.selBg          = LIGHT_SEL_BG;
        g_theme.textMain       = LIGHT_TEXT_MAIN;
        g_theme.textSec        = LIGHT_TEXT_SECONDARY;
        g_theme.textDis        = LIGHT_TEXT_DISABLED;
        g_theme.accent         = LIGHT_ACCENT;
        g_theme.accentHover    = LIGHT_ACCENT_HOVER;
        g_theme.accentPressed  = LIGHT_ACCENT_PRESSED;
        g_theme.accentText     = COLOR_WHITE;
        g_theme.divider        = LIGHT_BORDER;
        g_theme.inputBg        = COLOR_WHITE;
        g_theme.inputBorder    = LIGHT_INPUT_BORDER;
        g_theme.scrollThumb    = LIGHT_SCROLL_THUMB;
        g_theme.scrollThumbHot = LIGHT_SCROLL_THUMB_HOT;
        g_theme.closeHover     = COLOR_CLOSE_RED;
        g_theme.dangerText     = COLOR_CLOSE_RED;
    }
    else
    {
        /* Dark mode palette derived from the DWM shell material and system accent. */
        COLORREF base = (g_theme.materialOpacity >= 0) ? g_theme.material : DARK_FALLBACK_BASE;
        COLORREF highlight = GetSysColor(COLOR_HIGHLIGHT);

        g_theme.winBg          = base;
        g_theme.captionText    = COLOR_WHITE;
        g_theme.cardBg         = Blend(base, COLOR_WHITE, 6);
        g_theme.cardBorder     = Blend(base, COLOR_WHITE, 11);
        g_theme.listBg         = Blend(base, COLOR_WHITE, 3);
        g_theme.headerBg       = base;
        g_theme.hoverBg        = Blend(base, highlight, 22);
        g_theme.selBg          = Blend(base, highlight, 38);
        g_theme.textMain       = COLOR_WHITE;
        g_theme.textSec        = DARK_TEXT_SECONDARY;
        g_theme.textDis        = DARK_TEXT_DISABLED;
        g_theme.accent         = Blend(highlight, COLOR_WHITE, 43);
        g_theme.accentHover    = Blend(g_theme.accent, base, 8);
        g_theme.accentPressed  = Blend(g_theme.accent, base, 16);
        g_theme.accentText     = COLOR_BLACK;
        g_theme.divider        = Blend(base, COLOR_WHITE, 11);
        g_theme.inputBg        = Blend(base, COLOR_WHITE, 6);
        g_theme.inputBorder    = Blend(base, COLOR_WHITE, 15);
        g_theme.scrollThumb    = Blend(base, COLOR_WHITE, 19);
        g_theme.scrollThumbHot = Blend(base, COLOR_WHITE, 31);
        g_theme.closeHover     = COLOR_CLOSE_RED;
        g_theme.dangerText     = DARK_DANGER_TEXT;
    }

    face = PickFace();
    g_theme.fCaption   = MakeFont(FONT_PT_CAPTION, FW_NORMAL,   face);
    g_theme.fTitle     = MakeFont(FONT_PT_TITLE,   FW_SEMIBOLD, face);
    g_theme.fBody      = MakeFont(FONT_PT_BODY,    FW_NORMAL,   face);
    g_theme.fBodySemi  = MakeFont(FONT_PT_BODY,    FW_SEMIBOLD, face);
    g_theme.fSmall     = MakeFont(FONT_PT_SMALL,   FW_NORMAL,   face);
    g_theme.fSmallSemi = MakeFont(FONT_PT_SMALL,   FW_SEMIBOLD, face);
    g_theme.fMed       = MakeFont(FONT_PT_MEDIUM,  FW_NORMAL,   face);
    g_theme.fMedSemi   = MakeFont(FONT_PT_MEDIUM,  FW_SEMIBOLD, face);
    g_theme.fBig       = MakeFont(FONT_PT_BIG,     FW_LIGHT,    face);
}
