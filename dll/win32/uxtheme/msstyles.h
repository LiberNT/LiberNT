/*
 * Internal msstyles related defines & declarations
 *
 * Copyright (C) 2003 Kevin Koltzau
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Lesser General Public
 * License as published by the Free Software Foundation; either
 * version 2.1 of the License, or (at your option) any later version.
 *
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Lesser General Public License for more details.
 *
 * You should have received a copy of the GNU Lesser General Public
 * License along with this library; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin St, Fifth Floor, Boston, MA 02110-1301, USA
 */

#ifndef __WINE_MSSTYLES_H
#define __WINE_MSSTYLES_H

#define TMT_ENUM 200

#define MAX_THEME_APP_NAME 60
#define MAX_THEME_CLASS_NAME 60
#define MAX_THEME_VALUE_NAME 60

#define DEFAULT_TRANSPARENT_COLOR RGB(255, 0, 255)

typedef struct _THEME_PROPERTY {
    int iPrimitiveType;
    int iPropertyId;
    PROPERTYORIGIN origin;

    LPCWSTR lpValue;
    DWORD dwValueLen;

    struct _THEME_PROPERTY *next;
} THEME_PROPERTY, *PTHEME_PROPERTY;

typedef struct _THEME_PARTSTATE {
    int iPartId;
    int iStateId;
    PTHEME_PROPERTY properties;

    struct _THEME_PARTSTATE *next;
} THEME_PARTSTATE, *PTHEME_PARTSTATE;

struct _THEME_FILE;

typedef struct _THEME_CLASS {
    DWORD signature;
    LONG refcount;
    HMODULE hTheme;
    struct _THEME_FILE* tf;
    WCHAR szAppName[MAX_THEME_APP_NAME];
    WCHAR szClassName[MAX_THEME_CLASS_NAME];
    UINT dpi;
    PTHEME_PARTSTATE partstate;
    struct _THEME_CLASS *overrides;
#ifdef __LIBERNT__
    struct _THEME_VALUE **values;
#endif

    struct _THEME_CLASS *next;
} THEME_CLASS, *PTHEME_CLASS;

typedef struct _THEME_IMAGE {
    WCHAR name[MAX_PATH];
    HBITMAP image;
    unsigned int hasAlpha : 1;
    unsigned int hasDefaultTransparentColour : 1;
    
    struct _THEME_IMAGE *next;
} THEME_IMAGE, *PTHEME_IMAGE;

typedef struct _THEME_FILE {
    LONG refcount;
    HMODULE hTheme;
    WCHAR szThemeFile[MAX_PATH];
    LPWSTR pszAvailColors;
    LPWSTR pszAvailSizes;

    LPWSTR pszSelectedColor;
    LPWSTR pszSelectedSize;

    PTHEME_CLASS classes;
    PTHEME_PROPERTY metrics;
    PTHEME_IMAGE images;
#ifdef __LIBERNT__
    struct _LNT_MSSTYLES *style;
    struct _THEME_VALUE **values;
    BOOL loaded;
    WIN32_FILE_ATTRIBUTE_DATA attributes;
#endif
} THEME_FILE, *PTHEME_FILE;

typedef struct _UXINI_FILE *PUXINI_FILE;

HRESULT MSSTYLES_OpenThemeFile(LPCWSTR lpThemeFile, LPCWSTR pszColorName, LPCWSTR pszSizeName, PTHEME_FILE *tf);
void MSSTYLES_CloseThemeFile(PTHEME_FILE tf);
HRESULT MSSTYLES_SetActiveTheme(PTHEME_FILE tf, BOOL setMetrics);
BOOL MSSTYLES_ReapplyActiveThemeMetrics(void);
BOOL UXTHEME_IsAnimationClass(LPCWSTR ClassName);
PTHEME_CLASS MSSTYLES_OpenThemeClass(LPCWSTR pszAppName, LPCWSTR pszClassList, UINT dpi);
#ifdef __LIBERNT__
BOOL MSSTYLES_IsActiveTheme(LPCWSTR pszThemeFile, LPCWSTR pszColorName, LPCWSTR pszSizeName,
                            LPWSTR pszSelectedColor, int cchColor, LPWSTR pszSelectedSize, int cchSize);
PTHEME_CLASS MSSTYLES_OpenThemeClassForApp(LPCWSTR pszAppName, LPCWSTR pszDefaultAppName,
                                           LPCWSTR pszDarkModeAppName, LPCWSTR pszClassList, UINT dpi);
BOOL UXTHEME_IsDarkModeClass(LPCWSTR App, LPCWSTR ClassName);
PTHEME_CLASS MSSTYLES_OpenThemeClassFromFile(PTHEME_FILE tf, LPCWSTR pszAppName,
                                             LPCWSTR pszClassList, UINT dpi);
#endif
HRESULT MSSTYLES_CloseThemeClass(PTHEME_CLASS tc);
BOOL MSSTYLES_LookupProperty(LPCWSTR pszPropertyName, int *dwPrimitive, int *dwId);
BOOL MSSTYLES_LookupEnum(LPCWSTR pszValueName, int dwEnum, int *dwValue);
BOOL MSSTYLES_LookupPartState(LPCWSTR pszClass, LPCWSTR pszPart, LPCWSTR pszState, int *iPartId, int *iStateId);
PUXINI_FILE MSSTYLES_GetThemeIni(PTHEME_FILE tf);
UINT MSSTYLES_GetThemeDPI(PTHEME_CLASS tc);
#ifdef __LIBERNT__
BOOL MSSTYLES_FindPart(PTHEME_CLASS tc, int iPartId);
#else
PTHEME_PARTSTATE MSSTYLES_FindPart(PTHEME_CLASS tc, int iPartId);
#endif
BOOL MSSTYLES_ValidateHandle(HTHEME hTheme);
#ifdef __LIBERNT__
#include <libernt/lnttheme.h>
VOID UXTHEME_ReloadWidgets(VOID);
BOOL UXTHEME_DrawWidgetBackground(PTHEME_CLASS ThemeClass, HDC Dc, int PartId, int StateId, const RECT *Rect);
BOOL UXTHEME_GetWidgetTextColor(PTHEME_CLASS ThemeClass, int PartId, int StateId, COLORREF *Color);
BOOL UXTHEME_GetWidgetPartSize(PTHEME_CLASS ThemeClass, int PartId, int StateId, THEMESIZE ThemeSize, SIZE *Size);
BOOL UXTHEME_GetWidgetCaptionMetrics(UINT Dpi, PLNT_CAPTION_METRICS Metrics);
BOOL UXTHEME_GetWidgetCaptionButtonWidth(INT PartId, UINT Dpi, PINT Width);
BOOL UXTHEME_GetWidgetChromeBarMetrics(UINT Dpi, PINT BarHeight, PINT ButtonSize);
HMODULE UXTHEME_ThemeEngine(VOID);
VOID UXTHEME_ApplySchemeColors(VOID);
BOOL UXTHEME_IsWidgetPartTransparent(PTHEME_CLASS ThemeClass, int PartId, int StateId, BOOL *Transparent);
BOOL UXTHEME_WidgetStyleDrawsFrames(VOID);
BOOL UXTHEME_WidgetStyleIsDark(VOID);
BOOL UXTHEME_GetWidgetFrameGlass(BOOL Active, PLNT_FRAME_GLASS Glass);
BOOL UXTHEME_EnginePart(PTHEME_CLASS ThemeClass, int PartId, int StateId, LNT_MSSTYLES_PART *Part);
LPCWSTR MSSTYLES_LookupPropertyName(int *dwPrimitive, int dwId);
BOOL MSSTYLES_LookupPartStateNames(LPCWSTR pszClass, int iPartId, int iStateId, LPCWSTR *ppszPart, LPCWSTR *ppszState);
BOOL UXTHEME_OpenFileStyle(PTHEME_FILE ThemeFile);
VOID UXTHEME_CloseFileStyle(PTHEME_FILE ThemeFile);
BOOL UXTHEME_IsClassDefined(PTHEME_FILE ThemeFile, LPCWSTR AppName, LPCWSTR ClassName);
BOOL UXTHEME_IsPartStateDefined(PTHEME_CLASS ThemeClass, int PartId, int StateId, BOOL *Defined);
HRESULT UXTHEME_DrawDefaultBackground(PTHEME_CLASS ThemeClass, HDC Dc, int PartId, int StateId, const RECT *Rect, DWORD Flags);
VOID UXTHEME_ResetDecorations(VOID);
BOOL UXTHEME_DrawCaptionDecoration(LPCWSTR Name, HDC Dc, int PartId, int StateId, const RECT *Rect, UINT Dpi);
BOOL UXTHEME_NamedThemeValue(PTHEME_CLASS ThemeClass, int PartId, int StateId, LPCWSTR Name, LPWSTR Value, UINT Length);
HRESULT UXTHEME_LoadPartImage(PTHEME_CLASS ThemeClass, int PartId, int StateId, const RECT *Rect, BOOL Glyph, HBITMAP *Bitmap,
                              RECT *Source, BOOL *HasAlpha, BOOL *HasDefaultTransparent, int *ImageDpi);
#define UXTHEME_VALUE_LENGTH 512
PTHEME_PROPERTY UXTHEME_FindPropertyValue(HTHEME hTheme, int iPartId, int iStateId, int iPrimitive, int iPropId,
                                          PTHEME_PROPERTY pEngine, LPWSTR pszValue);
BOOL UXTHEME_ApplyDefaultMetrics(PTHEME_FILE ThemeFile);
BOOL UXTHEME_EnumDefaultMetrics(PTHEME_FILE ThemeFile, LNT_ENUM_METRIC_PROC Proc, PVOID Context);
BOOL UXTHEME_IsPartDefined(PTHEME_CLASS ThemeClass, int PartId, BOOL *Defined);
HBITMAP UXTHEME_LoadThemeBitmap(PTHEME_CLASS ThemeClass, LPCWSTR File, BOOL *HasAlpha, BOOL *HasDefaultTransparent);
PTHEME_PROPERTY UXTHEME_FindMetricValue(PTHEME_CLASS ThemeClass, int Primitive, int PropertyId, PTHEME_PROPERTY Property,
                                        PWSTR Value);
BOOL UXTHEME_DefaultPropertyValue(PTHEME_CLASS ThemeClass, int PartId, int StateId, int Primitive, int PropertyId,
                                  PTHEME_PROPERTY Property, PWSTR Value, UINT Length);
#endif
#ifdef __LIBERNT__
BOOL MSSTYLES_FindPartState(PTHEME_CLASS tc, int iPartId, int iStateId, PTHEME_CLASS *tcNext);
#else
PTHEME_PARTSTATE MSSTYLES_FindPartState(PTHEME_CLASS tc, int iPartId, int iStateId, PTHEME_CLASS *tcNext);
#endif
PTHEME_PROPERTY MSSTYLES_FindProperty(PTHEME_CLASS tc, int iPartId, int iStateId, int iPropertyPrimitive, int iPropertyId);
PTHEME_PROPERTY MSSTYLES_FindMetric(PTHEME_CLASS tc, int iPropertyPrimitive, int iPropertyId);
HBITMAP MSSTYLES_LoadBitmap(PTHEME_CLASS tc, LPCWSTR lpFilename, BOOL* hasAlpha, BOOL *hasDefaultTransparentColour);
#ifdef __LIBERNT__
extern CRITICAL_SECTION MSSTYLES_ImageLock;
#endif


HRESULT MSSTYLES_GetPropertyBool(PTHEME_PROPERTY tp, BOOL *pfVal);
HRESULT MSSTYLES_GetPropertyColor(PTHEME_PROPERTY tp, COLORREF *pColor);
HRESULT MSSTYLES_GetPropertyFont(PTHEME_PROPERTY tp, HDC hdc, LOGFONTW *pFont);
HRESULT MSSTYLES_GetPropertyInt(PTHEME_PROPERTY tp, int *piVal);
HRESULT MSSTYLES_GetPropertyIntList(PTHEME_PROPERTY tp, INTLIST *pIntList);
HRESULT MSSTYLES_GetPropertyPosition(PTHEME_PROPERTY tp, POINT *pPoint);
HRESULT MSSTYLES_GetPropertyString(PTHEME_PROPERTY tp, LPWSTR pszBuff, int cchMaxBuffChars);
HRESULT MSSTYLES_GetPropertyRect(PTHEME_PROPERTY tp, RECT *pRect);
HRESULT MSSTYLES_GetPropertyMargins(PTHEME_PROPERTY tp, RECT *prc, MARGINS *pMargins);

void UXINI_CloseINI(PUXINI_FILE uf);
PUXINI_FILE UXINI_LoadINI(HMODULE hTheme, const WCHAR *name) __WINE_DEALLOC(UXINI_CloseINI);
#ifdef __LIBERNT__
PUXINI_FILE UXINI_LoadINIFile(LPCWSTR lpFileName) __WINE_DEALLOC(UXINI_CloseINI);
INT UXINI_GetLine(PUXINI_FILE uf, LPCWSTR lpPos, LPWSTR lpLine, DWORD cchLine);
#endif
LPCWSTR UXINI_GetNextSection(PUXINI_FILE uf, DWORD *dwLen);
BOOL UXINI_FindSection(PUXINI_FILE uf, LPCWSTR lpName);
LPCWSTR UXINI_GetNextValue(PUXINI_FILE uf, DWORD *dwNameLen, LPCWSTR *lpValue, DWORD *dwValueLen);
BOOL UXINI_FindValue(PUXINI_FILE uf, LPCWSTR lpName, LPCWSTR *lpValue, DWORD *dwValueLen);

#endif
