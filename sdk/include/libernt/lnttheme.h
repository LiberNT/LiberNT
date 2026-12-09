/*
 * PROJECT:     LiberNT theme engine
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Public interface of the theme engine that renders KDE colour schemes and Plasma styles
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#pragma once

#include <windef.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct _LNT_COLOR_SCHEME *HLNTCOLORS;
typedef struct _LNT_STYLE *HLNTSTYLE;
typedef struct _LNT_WIDGETS *HLNTWIDGETS;
typedef struct _LNT_MSSTYLES *HLNTMSSTYLES;

typedef struct _LNT_MSSTYLES_PART
{
    PCWSTR AppName;
    PCWSTR ClassName;
    PCWSTR PartName;
    PCWSTR StateName;
    INT PartId;
    INT StateId;
    UINT Dpi;
} LNT_MSSTYLES_PART, *PLNT_MSSTYLES_PART;

typedef enum _LNT_COLOR_SET
{
    LntColorSetView,
    LntColorSetWindow,
    LntColorSetButton,
    LntColorSetSelection,
    LntColorSetTooltip,
    LntColorSetComplementary,
    LntColorSetHeader,
    LntColorSetCount
} LNT_COLOR_SET;

typedef enum _LNT_COLOR_STATE
{
    LntColorStateActive,
    LntColorStateInactive,
    LntColorStateDisabled,
    LntColorStateCount
} LNT_COLOR_STATE;

typedef enum _LNT_COLOR_ROLE
{
    LntBackgroundNormal,
    LntBackgroundAlternate,
    LntBackgroundActive,
    LntBackgroundLink,
    LntBackgroundVisited,
    LntBackgroundNegative,
    LntBackgroundNeutral,
    LntBackgroundPositive,
    LntForegroundNormal,
    LntForegroundInactive,
    LntForegroundActive,
    LntForegroundLink,
    LntForegroundVisited,
    LntForegroundNegative,
    LntForegroundNeutral,
    LntForegroundPositive,
    LntDecorationFocus,
    LntDecorationHover,
    LntColorRoleCount
} LNT_COLOR_ROLE;

typedef enum _LNT_SHADE_ROLE
{
    LntShadeLight,
    LntShadeMidlight,
    LntShadeMid,
    LntShadeDark,
    LntShadeShadow,
    LntShadeRoleCount
} LNT_SHADE_ROLE;

typedef enum _LNT_WM_COLOR
{
    LntWmActiveBackground,
    LntWmActiveForeground,
    LntWmActiveBlend,
    LntWmInactiveBackground,
    LntWmInactiveForeground,
    LntWmInactiveBlend,
    LntWmColorCount
} LNT_WM_COLOR;

typedef enum _LNT_SVG_STATUS
{
    LntSvgStatusNormal,
    LntSvgStatusSelected,
    LntSvgStatusInactive
} LNT_SVG_STATUS;

#define LNT_FRAME_BORDER_TOP    0x1
#define LNT_FRAME_BORDER_BOTTOM 0x2
#define LNT_FRAME_BORDER_LEFT   0x4
#define LNT_FRAME_BORDER_RIGHT  0x8
#define LNT_FRAME_BORDER_ALL    0xF

#define LNT_STYLE_TRANSLUCENT   0x1

typedef struct _LNT_FRAME_MARGINS
{
    INT Left;
    INT Top;
    INT Right;
    INT Bottom;
} LNT_FRAME_MARGINS, *PLNT_FRAME_MARGINS;

#define LNT_THEME_KEY L"Software\\LiberNT\\Theme"
#define LNT_THEME_VALUE_STYLE L"PlasmaStyle"
#define LNT_THEME_VALUE_COLORS L"ColorScheme"
#define LNT_THEME_VALUE_WIDGETS L"WidgetTheme"
#define LNT_THEME_VALUE_GLOBAL L"GlobalTheme"
#define LNT_THEME_VALUE_WIDGETSTYLE L"WidgetStyle"
#define LNT_THEME_VALUE_SAVEDCOLORS L"SavedSystemColors"
#define LNT_THEME_VALUE_SAVEDMODE L"SavedColorMode"
#define LNT_THEME_VALUE_FONT L"Font"
#define LNT_THEME_VALUE_SAVEDFONTS L"SavedFonts"

HRESULT WINAPI LntThemeLoadColorScheme(PCWSTR Path, HLNTCOLORS *Colors);
HRESULT WINAPI LntThemeLoadActiveColorScheme(HLNTCOLORS *Colors);
VOID WINAPI LntThemeCloseColorScheme(HLNTCOLORS Colors);
HRESULT WINAPI LntThemeGetSchemeColor(HLNTCOLORS Colors, LNT_COLOR_SET Set, LNT_COLOR_STATE State, LNT_COLOR_ROLE Role,
                                      COLORREF *Color);
HRESULT WINAPI LntThemeGetShadeColor(HLNTCOLORS Colors, LNT_COLOR_SET Set, LNT_SHADE_ROLE Role, COLORREF *Color);
HRESULT WINAPI LntThemeGetWmColor(HLNTCOLORS Colors, LNT_WM_COLOR Which, COLORREF *Color);
HRESULT WINAPI LntThemeGetSysColors(HLNTCOLORS Colors, COLORREF *SysColors, UINT Count);
HRESULT WINAPI LntThemeGetSchemeName(HLNTCOLORS Colors, PWSTR Name, UINT Length);

HRESULT WINAPI LntThemeOpenStyle(PCWSTR Path, HLNTCOLORS Colors, DWORD Flags, HLNTSTYLE *Style);
HRESULT WINAPI LntThemeOpenActiveStyle(DWORD Flags, HLNTSTYLE *Style);
HRESULT WINAPI LntThemeGetActiveStyleColor(LNT_COLOR_SET Set, LNT_COLOR_ROLE Role, COLORREF *Color);
VOID WINAPI LntThemeCloseStyle(HLNTSTYLE Style);
HLNTCOLORS WINAPI LntThemeGetStyleColors(HLNTSTYLE Style);
HRESULT WINAPI LntThemeGetStyleBlurBehind(HLNTSTYLE Style);
HRESULT WINAPI LntThemeHasFrame(HLNTSTYLE Style, PCWSTR Image, PCWSTR Prefix);
HRESULT WINAPI LntThemeGetFrameMargins(HLNTSTYLE Style, PCWSTR Image, PCWSTR Prefix, DWORD Borders, UINT Dpi,
                                       PLNT_FRAME_MARGINS Margins);
HRESULT WINAPI LntThemeRenderFrame(HLNTSTYLE Style, PCWSTR Image, PCWSTR Prefix, DWORD Borders, INT Width, INT Height,
                                   UINT Dpi, LNT_COLOR_SET Set, LNT_SVG_STATUS Status, HBITMAP *Bitmap);
HRESULT WINAPI LntThemeDrawFrame(HLNTSTYLE Style, HDC Dc, const RECT *Rect, PCWSTR Image, PCWSTR Prefix, DWORD Borders,
                                 UINT Dpi, LNT_COLOR_SET Set, LNT_SVG_STATUS Status);
HRESULT WINAPI LntThemeGetFrameInsets(HLNTSTYLE Style, PCWSTR Image, PCWSTR Prefix, UINT Dpi, PLNT_FRAME_MARGINS Insets);
HRESULT WINAPI LntThemeGetElementSize(HLNTSTYLE Style, PCWSTR Image, PCWSTR Element, UINT Dpi, SIZE *Size);
HRESULT WINAPI LntThemeDrawElement(HLNTSTYLE Style, HDC Dc, const RECT *Rect, PCWSTR Image, PCWSTR Element,
                                   LNT_COLOR_SET Set, LNT_SVG_STATUS Status);

#define LNT_WIDGET_INACTIVE     0x1

HRESULT WINAPI LntThemeOpenWidgets(PCWSTR Directory, HLNTWIDGETS *Widgets);
HRESULT WINAPI LntThemeOpenActiveWidgets(HLNTWIDGETS *Widgets);
VOID WINAPI LntThemeCloseWidgets(HLNTWIDGETS Widgets);
HRESULT WINAPI LntThemeGetWidgetTextColor(HLNTWIDGETS Widgets, PCWSTR Section, PCWSTR State, DWORD Flags,
                                          COLORREF *Color);
HRESULT WINAPI LntThemeGetWidgetMargins(HLNTWIDGETS Widgets, PCWSTR Section, UINT Dpi, PLNT_FRAME_MARGINS Margins);
HRESULT WINAPI LntThemeRenderWidget(HLNTWIDGETS Widgets, PCWSTR Section, PCWSTR State, DWORD Flags, INT Width,
                                    INT Height, UINT Dpi, HBITMAP *Bitmap);
HRESULT WINAPI LntThemeDrawWidget(HLNTWIDGETS Widgets, HDC Dc, const RECT *Rect, PCWSTR Section, PCWSTR State,
                                  DWORD Flags, UINT Dpi);

typedef enum _LNT_THEME_KIND
{
    LntThemeKindGlobal,
    LntThemeKindPlasmaStyle,
    LntThemeKindColorScheme,
    LntThemeKindWidgets
} LNT_THEME_KIND;

typedef BOOL(CALLBACK *LNT_ENUM_THEME_PROC)(LNT_THEME_KIND Kind, PCWSTR Id, PCWSTR Name, PVOID Context);

HRESULT WINAPI LntThemeEnumThemes(LNT_ENUM_THEME_PROC Proc, PVOID Context);
HRESULT WINAPI LntThemeApplyGlobalTheme(PCWSTR Id);
HRESULT WINAPI LntThemeClearSelection(VOID);

typedef struct _LNT_WIDGET_STYLE *HLNTWIDGETSTYLE;

HRESULT WINAPI LntThemeOpenActiveWidgetStyle(HLNTWIDGETSTYLE *Style);
VOID WINAPI LntThemeCloseWidgetStyle(HLNTWIDGETSTYLE Style);
HRESULT WINAPI LntThemeDrawWidgetPart(HLNTWIDGETSTYLE Style, HDC Dc, const LNT_MSSTYLES_PART *Part, const RECT *Rect,
                                      const RECT *Clip);
HRESULT WINAPI LntThemeGetWidgetPartColor(HLNTWIDGETSTYLE Style, const LNT_MSSTYLES_PART *Part, INT PropertyId,
                                          COLORREF *Color);
HRESULT WINAPI LntThemeGetWidgetPartSize(HLNTWIDGETSTYLE Style, const LNT_MSSTYLES_PART *Part, INT ThemeSize,
                                         SIZE *Size);
HRESULT WINAPI LntThemeIsWidgetPartTransparent(HLNTWIDGETSTYLE Style, const LNT_MSSTYLES_PART *Part);

typedef struct _LNT_CAPTION_METRICS
{
    INT ButtonSize;
    INT ButtonSpacing;
    INT SideMargin;
    INT TopMargin;
    INT BottomMargin;
    INT Border;
} LNT_CAPTION_METRICS, *PLNT_CAPTION_METRICS;

HRESULT WINAPI LntThemeGetWidgetCaptionMetrics(HLNTWIDGETSTYLE Style, const LOGFONTW *TitleFont, UINT Dpi,
                                               PLNT_CAPTION_METRICS Metrics);

HRESULT WINAPI LntThemeOpenMsstyles(PCWSTR Path, PCWSTR ColorName, PCWSTR SizeName, HLNTMSSTYLES *Theme);
VOID WINAPI LntThemeCloseMsstyles(HLNTMSSTYLES Theme);
ULONG WINAPI LntThemeGetMsstylesDrawCount(VOID);
ULONG WINAPI LntThemeGetMsstylesValueCount(VOID);
HBITMAP WINAPI LntThemeGetMsstylesBitmap(HLNTMSSTYLES Theme, PCWSTR File, BOOL *HasAlpha, BOOL *HasDefaultTransparent);
ULONG WINAPI LntThemeGetMsstylesBitmapCount(VOID);
HRESULT WINAPI LntThemeIsMsstylesPartDefined(HLNTMSSTYLES Theme, const LNT_MSSTYLES_PART *Part);
HRESULT WINAPI LntThemeIsMsstylesClassDefined(HLNTMSSTYLES Theme, PCWSTR AppName, PCWSTR ClassName);
typedef BOOL(CALLBACK *LNT_ENUM_METRIC_PROC)(PCWSTR Name, PCWSTR Value, PVOID Context);
HRESULT WINAPI LntThemeEnumMsstylesMetrics(HLNTMSSTYLES Theme, LNT_ENUM_METRIC_PROC Proc, PVOID Context);
HRESULT WINAPI LntThemeGetMsstylesMetric(HLNTMSSTYLES Theme, PCWSTR Property, PWSTR Value, UINT Length);
HRESULT WINAPI LntThemeGetMsstylesValue(HLNTMSSTYLES Theme, const LNT_MSSTYLES_PART *Part, PCWSTR Property,
                                        PWSTR Value, UINT Length, INT *Origin);
HRESULT WINAPI LntThemeDrawMsstylesBackground(HLNTMSSTYLES Theme, HDC Dc, const LNT_MSSTYLES_PART *Part,
                                              const RECT *Rect, const RECT *Clip, DWORD Flags);

#ifdef __cplusplus
}
#endif
