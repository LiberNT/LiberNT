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

/* WM_THEMECHANGED: wParam with this bit names the change, so that a process loads it once */
#define LNT_THEME_CHANGE_NAMED 0x80000000u

#define LNT_THEME_KEY L"Software\\LiberNT\\Theme"
#define LNT_THEME_VALUE_STYLE L"PlasmaStyle"
#define LNT_THEME_VALUE_COLORS L"ColorScheme"
#define LNT_THEME_VALUE_WIDGETS L"WidgetTheme"
#define LNT_THEME_VALUE_GLOBAL L"GlobalTheme"
#define LNT_THEME_VALUE_WIDGETSTYLE L"WidgetStyle"
#define LNT_THEME_VALUE_DECORATION L"Decoration"
#define LNT_THEME_VALUE_SAVEDCOLORS L"SavedSystemColors"
#define LNT_THEME_VALUE_SAVEDDEFAULTCOLORS L"SavedDefaultSystemColors"
#define LNT_THEME_VALUE_SAVEDMODE L"SavedColorMode"
#define LNT_THEME_VALUE_FONT L"Font"
#define LNT_THEME_VALUE_SAVEDFONTS L"SavedFonts"
#define LNT_THEME_VALUE_LAYOUT L"Layout"
#define LNT_THEME_VALUE_THEMEACCENT L"ThemeAccentPalette"
#define LNT_THEME_VALUE_THEMEACCENTPREVIOUS L"ThemeAccentPrevious"
#define LNT_DEFAULT_ACCENT_PALETTE                                                                                     \
    { 179, 212, 246, 0, 121, 186, 255, 0, 51, 141, 230, 0, 0, 113, 224, 0,                                              \
      0, 96, 190, 0, 0, 62, 123, 0, 0, 34, 67, 0, 0, 113, 224, 0 }

#define LNT_LAYOUT_DEFAULT L"default"
#define LNT_LAYOUT_CLASSIC L"classic"
#define LNT_THEME_VALUE_DEFAULTLIGHT L"DefaultLightLookAndFeel"
#define LNT_THEME_VALUE_DEFAULTDARK L"DefaultDarkLookAndFeel"
#define LNT_THEME_DEFAULT_LIGHT L"org.kde.breeze.desktop"
#define LNT_THEME_DEFAULT_DARK L"org.kde.breezedark.desktop"

HRESULT WINAPI LntThemeLoadColorScheme(PCWSTR Path, HLNTCOLORS *Colors);
HRESULT WINAPI LntThemeLoadActiveColorScheme(HLNTCOLORS *Colors);
/* The colour scheme a global theme would apply, for a preview of it. Id: as LntThemeEnumThemes reports it. */
HRESULT WINAPI LntThemeLoadGlobalColorScheme(PCWSTR Id, HLNTCOLORS *Colors);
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
HRESULT WINAPI LntThemeGetStyleGlass(HLNTSTYLE Style, PCWSTR Image, PULONG Blur96, PULONG Saturation);
HRESULT WINAPI LntThemeGetStyleRunningDots(HLNTSTYLE Style, PULONG Count);
HRESULT WINAPI LntThemeGetWallpaperLuma(HLNTSTYLE Style, const RECT *Screen, PULONG Luma);
ULONG WINAPI LntThemeGetBackdropReadCount(VOID);
HRESULT WINAPI LntThemeGetBackdropLuma(HLNTSTYLE Style, const RECT *Screen, HWND Surface, PULONG Luma);
HRESULT WINAPI LntThemeGetAdaptiveGlass(HLNTSTYLE Style, PCWSTR Image, ULONG Luma, COLORREF *Tint, PULONG Alpha);
HRESULT WINAPI LntThemePublishDesktopEffects(VOID);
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
#define LNT_WIDGET_VERTICAL     0x2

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
    LntThemeKindWidgets,
    LntThemeKindDecoration,
    LntThemeKindWidgetStyle,
    LntThemeKindLayout,
    LntThemeKindDefaultLight,
    LntThemeKindDefaultDark
} LNT_THEME_KIND;

typedef BOOL(CALLBACK *LNT_ENUM_THEME_PROC)(LNT_THEME_KIND Kind, PCWSTR Id, PCWSTR Name, PVOID Context);

HRESULT WINAPI LntThemeEnumThemes(LNT_ENUM_THEME_PROC Proc, PVOID Context);
HRESULT WINAPI LntThemeApplyGlobalTheme(PCWSTR Id);
HRESULT WINAPI LntThemeClearSelection(VOID);
HRESULT WINAPI LntThemeSetPart(LNT_THEME_KIND Kind, PCWSTR Id);

typedef enum _LNT_LAUNCHER
{
    LntLauncherDefault,
    LntLauncherKickoff,
    LntLauncherKicker,
    LntLauncherDashboard
} LNT_LAUNCHER;

HRESULT WINAPI LntThemeGetActiveLauncher(LNT_LAUNCHER *Launcher);

typedef enum _LNT_LAYOUT
{
    LntLayoutDefault,
    LntLayoutClassic,
    LntLayoutScript
} LNT_LAYOUT;

HRESULT WINAPI LntThemeGetActiveLayout(LNT_LAYOUT *Layout);
HRESULT WINAPI LntThemeOpenLayoutStyle(DWORD Flags, HLNTSTYLE *Style);

typedef struct _LNT_WIDGET_STYLE *HLNTWIDGETSTYLE;
typedef struct _LNT_DECORATION *HLNTDECORATION;
HRESULT WINAPI LntThemeOpenDecoration(PCWSTR Name, HLNTDECORATION *Decoration);
VOID WINAPI LntThemeCloseDecoration(HLNTDECORATION Decoration);
HRESULT WINAPI LntThemeDrawDecorationPart(HLNTDECORATION Decoration, HDC Dc, const LNT_MSSTYLES_PART *Part, const RECT *Rect,
                                          const RECT *Clip);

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
    INT ButtonWidth;
    INT TitleMargin;
    INT TitleAlignment;
    INT IconLeft;
    INT IconWidth;
    INT IconGap;
} LNT_CAPTION_METRICS, *PLNT_CAPTION_METRICS;

/* The window decoration's glass: its fill colour and alpha over the backdrop blurred by Blur96 at 96 DPI and saturated
 * by Saturation percent; S_FALSE when the decoration is opaque or declares no glass */
typedef struct _LNT_FRAME_GLASS
{
    ULONG Blur96;
    ULONG Saturation;
    COLORREF Tint;
    BYTE Alpha;
} LNT_FRAME_GLASS, *PLNT_FRAME_GLASS;

HRESULT WINAPI LntThemeGetWidgetFrameGlass(HLNTWIDGETSTYLE Style, BOOL Active, PLNT_FRAME_GLASS Glass);
HRESULT WINAPI LntThemeGetWidgetCaptionMetrics(HLNTWIDGETSTYLE Style, const LOGFONTW *TitleFont, UINT Dpi,
                                               PLNT_CAPTION_METRICS Metrics);
HRESULT WINAPI LntThemeGetWidgetChromeBarMetrics(HLNTWIDGETSTYLE Style, UINT Dpi, PINT BarHeight, PINT ButtonSize);

typedef struct _LNT_SHELL_COLORS
{
    COLORREF Window;
    COLORREF Text;
    COLORREF TextSecondary;
    COLORREF TextTertiary;
    COLORREF TextDisabled;
    COLORREF SubtleHover;
    COLORREF SubtlePressed;
    COLORREF Selected;
    COLORREF Card;
    COLORREF CardHover;
    COLORREF CardBorder;
    COLORREF Divider;
    COLORREF ControlFill;
    COLORREF ControlFillFocus;
    COLORREF ControlStroke;
    COLORREF ControlStrongStroke;
    COLORREF Accent;
    COLORREF AccentText;
    COLORREF Glyph;
    COLORREF CloseHover;
    COLORREF CloseText;
    COLORREF TabStrip;
    COLORREF TabSelected;
    COLORREF ToolbarBand;
    COLORREF Content;
    COLORREF Link;
    BOOL Dark;
    BOOL AccentFromSystem;
    BOOL SpecSelection;
    BOOL SchemeSelection;
    LONG SidebarWidth;
    LONG CaptionHeight;
    LONG PaneRadius;
    BOOL CaptionGlass;
    LONG GlassTextContrast;
    COLORREF InputGlassFill;
    LONG InputGlassFillOpacity;
    COLORREF InputGlassStroke;
    LONG InputGlassStrokeOpacity;
} LNT_SHELL_COLORS, *PLNT_SHELL_COLORS;

HRESULT WINAPI LntThemeGetShellColors(PLNT_SHELL_COLORS Colors);
/* [LiberNT:Shell] PanelBackground, PanelTile, PanelLine and PanelHover: the surface, cards, lines and highlights in the pop-ups of the taskbar.
   S_FALSE when the scheme does not set all four. */
typedef struct _LNT_PANEL_COLORS
{
    COLORREF Back;
    COLORREF Tile;
    COLORREF Line;
    COLORREF Hover;
} LNT_PANEL_COLORS, *PLNT_PANEL_COLORS;

HRESULT WINAPI LntThemeGetPanelColors(PLNT_PANEL_COLORS Colors);
/* [LiberNT:Shell] SidebarInset: pixels at 96 DPI from a File Explorer sidebar row to its icon, 0 for the standard rows */
LONG WINAPI LntThemeGetSidebarInset(VOID);
/* icons\<Name>.svg of the selected Plasma style at Size x Size pixels, NULL when the style has no such icon;
   from 28 pixels on icons\large\<Name>.svg is preferred */
HICON WINAPI LntThemeLoadIcon(PCWSTR Name, INT Size);

typedef enum _LNT_PANEL_LOCATION
{
    LntPanelBottom,
    LntPanelTop,
    LntPanelLeft,
    LntPanelRight,
    LntPanelFloating
} LNT_PANEL_LOCATION;

typedef enum _LNT_PANEL_LENGTH
{
    LntPanelLengthFill,
    LntPanelLengthFit,
    LntPanelLengthCustom
} LNT_PANEL_LENGTH;

typedef enum _LNT_PANEL_ALIGNMENT
{
    LntPanelAlignLeft,
    LntPanelAlignCenter,
    LntPanelAlignRight
} LNT_PANEL_ALIGNMENT;

typedef struct _LNT_PANEL_LAYOUT
{
    LNT_PANEL_LOCATION Location;
    LNT_PANEL_LENGTH LengthMode;
    LNT_PANEL_ALIGNMENT Alignment;
    INT Height;
    DWORD Flags;
} LNT_PANEL_LAYOUT, *PLNT_PANEL_LAYOUT;

#define LNT_PANEL_THEME_DOCK 0x1
#define LNT_PANEL_CUSTOMIZED 0x2

static inline BOOL
LntPanelIsDock(const LNT_PANEL_LAYOUT *Layout)
{
    /* A full-width bottom panel with its own height is a dock too: the taskbar is that height, not the Start button's */
    return Layout->Location == LntPanelBottom && Layout->Height > 0 &&
           (Layout->LengthMode == LntPanelLengthFit || Layout->LengthMode == LntPanelLengthFill ||
            (Layout->Flags & LNT_PANEL_CUSTOMIZED));
}

typedef enum _LNT_TRAY_PLACEMENT
{
    LntTrayJoined,
    LntTrayRightCorner,
    LntTrayLeftCorner
} LNT_TRAY_PLACEMENT;

typedef enum _LNT_SURFACE_TINT
{
    LntSurfaceTintOff,
    LntSurfaceTintAzure,
    LntSurfaceTintIndigo,
    LntSurfaceTintViolet,
    LntSurfaceTintPink,
    LntSurfaceTintRed,
    LntSurfaceTintOrange,
    LntSurfaceTintAmber,
    LntSurfaceTintGreen,
    LntSurfaceTintTeal,
    LntSurfaceTintCount
} LNT_SURFACE_TINT;

typedef enum _LNT_THEME_OPTION
{
    LntOptionPanelAlignment,
    LntOptionPanelLength,
    LntOptionPanelHeight,
    LntOptionTrayPlacement,
    LntOptionSurfaceTint,
    LntOptionBlurStrength,
    LntOptionStartColumns,
    LntOptionStartRows,
    LntOptionAnimationDuration,
    LntOptionCount
} LNT_THEME_OPTION;

#define LNT_PANEL_HEIGHT_DEFAULT 60
#define LNT_PANEL_HEIGHT_MIN 48
#define LNT_PANEL_HEIGHT_MAX 96
#define LNT_BLUR_STRENGTH_MAX 200
#define LNT_START_COLUMNS_MIN 3
#define LNT_START_COLUMNS_MAX 7
#define LNT_START_ROWS_MIN 1
#define LNT_START_ROWS_MAX 4
#define LNT_THEME_OPTIONS_KEY LNT_THEME_KEY L"\\Options"
#define LNT_THEME_OPTIONS_NONE L"(none)"

HRESULT WINAPI LntThemeGetOption(LNT_THEME_OPTION Option, PULONG Value);
HRESULT WINAPI LntThemeSetOption(LNT_THEME_OPTION Option, ULONG Value);
HRESULT WINAPI LntThemeClearOption(LNT_THEME_OPTION Option);
HRESULT WINAPI LntThemeResetOptions(VOID);

/* A theme may name its light and dark versions in [LiberNT:Mode] of its defaults; the two share their options */
HRESULT WINAPI LntThemeGetModeTheme(BOOL Dark, PWSTR Id, UINT Length);

HRESULT WINAPI LntThemeGetActivePanelLayout(PLNT_PANEL_LAYOUT Layout);
HRESULT WINAPI LntThemeGetActiveWidgetPanel(PCWSTR Widget, PLNT_PANEL_LAYOUT Layout, PUINT Index);

typedef enum _LNT_CAPTION_STYLE
{
    LntCaptionPlain,
    LntCaptionBreeze,
    LntCaptionOxygen
} LNT_CAPTION_STYLE;

/* What a small drawing of a theme needs to know; the theme does not have to be in use */
typedef struct _LNT_THEME_PREVIEW
{
    LNT_PANEL_LAYOUT Panel;
    LNT_CAPTION_STYLE Caption;
    LONG CornerRadius; /* at 96 DPI, 0 when the theme does not set it */
    LONG RunningDots;
    BOOL Shadow;
    BOOL Glass;
    BOOL HasShellColors; /* Window and Selected are set */
    COLORREF Window;
    COLORREF Selected;
} LNT_THEME_PREVIEW, *PLNT_THEME_PREVIEW;

HRESULT WINAPI LntThemeGetGlobalPreview(PCWSTR Id, PLNT_THEME_PREVIEW Preview);

HRESULT WINAPI LntThemeOpenMsstyles(PCWSTR Path, PCWSTR ColorName, PCWSTR SizeName, HLNTMSSTYLES *Theme);
VOID WINAPI LntThemeCloseMsstyles(HLNTMSSTYLES Theme);
ULONG WINAPI LntThemeGetMsstylesDrawCount(VOID);
ULONG WINAPI LntThemeGetMsstylesValueCount(VOID);
ULONG WINAPI LntThemeGetMsstylesLookupCount(VOID);
ULONG WINAPI LntThemeGetMsstylesComposeCount(VOID);
HBITMAP WINAPI LntThemeGetMsstylesBitmap(HLNTMSSTYLES Theme, PCWSTR File, BOOL *HasAlpha, BOOL *HasDefaultTransparent);
ULONG WINAPI LntThemeGetMsstylesBitmapCount(VOID);
HRESULT WINAPI LntThemeGetMsstylesPartImage(HLNTMSSTYLES Theme, const LNT_MSSTYLES_PART *Part, const RECT *Rect, BOOL Glyph,
                                            HBITMAP *Bitmap, RECT *Source, BOOL *HasAlpha, BOOL *HasDefaultTransparent,
                                            INT *ImageDpi);
HRESULT WINAPI LntThemeIsMsstylesPartDefined(HLNTMSSTYLES Theme, const LNT_MSSTYLES_PART *Part);
HRESULT WINAPI LntThemeIsMsstylesClassDefined(HLNTMSSTYLES Theme, PCWSTR AppName, PCWSTR ClassName);
typedef BOOL(CALLBACK *LNT_ENUM_METRIC_PROC)(PCWSTR Name, PCWSTR Value, PVOID Context);
HRESULT WINAPI LntThemeEnumMsstylesMetrics(HLNTMSSTYLES Theme, LNT_ENUM_METRIC_PROC Proc, PVOID Context);
HRESULT WINAPI LntThemeGetMsstylesMetric(HLNTMSSTYLES Theme, PCWSTR Property, PWSTR Value, UINT Length);
HRESULT WINAPI LntThemeGetMsstylesValue(HLNTMSSTYLES Theme, const LNT_MSSTYLES_PART *Part, PCWSTR Property,
                                        PWSTR Value, UINT Length, INT *Origin);
HRESULT WINAPI LntThemeDrawMsstylesBackground(HLNTMSSTYLES Theme, HDC Dc, const LNT_MSSTYLES_PART *Part,
                                              const RECT *Rect, const RECT *Clip, DWORD Flags);

HRESULT WINAPI LntThemeApplySystemTheme(PCWSTR Id);

#ifdef __cplusplus
}
#endif
