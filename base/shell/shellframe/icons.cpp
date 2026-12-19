/*
 * PROJECT:     LiberNT Shell Frame
 * LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:     Fluent UI System Icons rendered from their SVG path data
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "shellframe.h"
#include <libernt/lntspi.h>
#include <stdlib.h>
#include <string.h>

namespace ShellFrame
{

struct ICON_SOURCE
{
    LPCWSTR Name;
    const char *Svg;
};

extern const ICON_SOURCE IconSources[];
extern const unsigned IconSourceCount;

struct ICON_CACHE
{
    Gdiplus::GraphicsPath *Path;
    float ViewBox;
};

static ICON_CACHE *Cache;
static SRWLOCK CacheLock = SRWLOCK_INIT;
static LONG StartupCount;
static ULONG_PTR GdiplusToken;

static const char *
SkipSeparators(const char *p)
{
    while (*p == ' ' || *p == ',' || *p == '\t' || *p == '\r' || *p == '\n')
        p++;
    return p;
}

static BOOL
ReadNumber(const char **cursor, float *value)
{
    const char *p = SkipSeparators(*cursor);
    char buffer[32];
    int length = 0;
    BOOL dot = FALSE, exponent = FALSE;

    if (*p == '-' || *p == '+')
        buffer[length++] = *p++;
    while (length < (int)sizeof(buffer) - 1)
    {
        if (*p >= '0' && *p <= '9')
            buffer[length++] = *p++;
        else if (*p == '.' && !dot && !exponent)
        {
            dot = TRUE;
            buffer[length++] = *p++;
        }
        else if ((*p == 'e' || *p == 'E') && !exponent && length)
        {
            exponent = TRUE;
            buffer[length++] = *p++;
            if (*p == '-' || *p == '+')
                buffer[length++] = *p++;
        }
        else
            break;
    }
    if (!length || (length == 1 && (buffer[0] == '-' || buffer[0] == '+')))
        return FALSE;
    buffer[length] = 0;
    *value = (float)atof(buffer);
    *cursor = p;
    return TRUE;
}

static void
ParsePathData(const char *p, Gdiplus::GraphicsPath *path)
{
    float x = 0.0f, y = 0.0f, startX = 0.0f, startY = 0.0f;
    char command = 0;

    for (;;)
    {
        float a[6];

        p = SkipSeparators(p);
        if (!*p || *p == '"')
            break;
        if ((*p >= 'A' && *p <= 'Z') || (*p >= 'a' && *p <= 'z'))
            command = *p++;
        switch (command)
        {
            case 'M':
            case 'm':
                if (!ReadNumber(&p, &a[0]) || !ReadNumber(&p, &a[1]))
                    return;
                if (command == 'm')
                {
                    a[0] += x;
                    a[1] += y;
                }
                path->StartFigure();
                x = startX = a[0];
                y = startY = a[1];
                command = command == 'm' ? 'l' : 'L';
                break;
            case 'L':
            case 'l':
                if (!ReadNumber(&p, &a[0]) || !ReadNumber(&p, &a[1]))
                    return;
                if (command == 'l')
                {
                    a[0] += x;
                    a[1] += y;
                }
                path->AddLine(x, y, a[0], a[1]);
                x = a[0];
                y = a[1];
                break;
            case 'H':
            case 'h':
                if (!ReadNumber(&p, &a[0]))
                    return;
                if (command == 'h')
                    a[0] += x;
                path->AddLine(x, y, a[0], y);
                x = a[0];
                break;
            case 'V':
            case 'v':
                if (!ReadNumber(&p, &a[0]))
                    return;
                if (command == 'v')
                    a[0] += y;
                path->AddLine(x, y, x, a[0]);
                y = a[0];
                break;
            case 'C':
            case 'c':
                for (int i = 0; i < 6; i++)
                {
                    if (!ReadNumber(&p, &a[i]))
                        return;
                    if (command == 'c')
                        a[i] += (i & 1) ? y : x;
                }
                path->AddBezier(x, y, a[0], a[1], a[2], a[3], a[4], a[5]);
                x = a[4];
                y = a[5];
                break;
            case 'Z':
            case 'z':
                path->CloseFigure();
                x = startX;
                y = startY;
                command = 0;
                break;
            default:
                return;
        }
    }
}

static float
ParseViewBox(const char *svg)
{
    const char *p = strstr(svg, "viewBox=\"");
    float value[4];

    if (!p)
        return 0.0f;
    p += 9;
    for (int i = 0; i < 4; i++)
    {
        if (!ReadNumber(&p, &value[i]))
            return 0.0f;
    }
    return max(value[2], value[3]);
}

static Gdiplus::GraphicsPath *
BuildPath(const char *svg)
{
    Gdiplus::GraphicsPath *path = new Gdiplus::GraphicsPath(Gdiplus::FillModeWinding);
    const char *p = svg;

    while ((p = strstr(p, " d=\"")) != NULL)
    {
        p += 4;
        ParsePathData(p, path);
    }
    return path;
}

static Gdiplus::GraphicsPath *
LookupIcon(LPCWSTR name, float *viewBox)
{
    for (unsigned i = 0; i < IconSourceCount; i++)
    {
        if (lstrcmpW(IconSources[i].Name, name))
            continue;
        if (!Cache)
            Cache = (ICON_CACHE *)calloc(IconSourceCount, sizeof(*Cache));
        if (!Cache)
            return NULL;
        if (!Cache[i].Path)
        {
            Cache[i].ViewBox = ParseViewBox(IconSources[i].Svg);
            Cache[i].Path = BuildPath(IconSources[i].Svg);
        }
        *viewBox = Cache[i].ViewBox;
        return Cache[i].Path;
    }
    return NULL;
}

Gdiplus::GraphicsPath *
IconPath(LPCWSTR name, float *viewBox)
{
    Gdiplus::GraphicsPath *path;

    AcquireSRWLockExclusive(&CacheLock);
    path = LookupIcon(name, viewBox);
    ReleaseSRWLockExclusive(&CacheLock);
    return path;
}

void
FillIcon(Gdiplus::Graphics &graphics, LPCWSTR name, const Gdiplus::RectF &rc, COLORREF color)
{
    float viewBox = 0.0f;
    Gdiplus::GraphicsPath *path;
    Gdiplus::SolidBrush brush(Gdiplus::Color(255, GetRValue(color), GetGValue(color), GetBValue(color)));
    Gdiplus::GraphicsState state;
    float scale;

    AcquireSRWLockExclusive(&CacheLock);
    path = LookupIcon(name, &viewBox);
    if (path && viewBox > 0.0f)
    {
        scale = min(rc.Width, rc.Height) / viewBox;
        state = graphics.Save();
        graphics.TranslateTransform(rc.X + (rc.Width - viewBox * scale) / 2.0f,
                                    rc.Y + (rc.Height - viewBox * scale) / 2.0f);
        graphics.ScaleTransform(scale, scale);
        graphics.FillPath(&brush, path);
        graphics.Restore(state);
    }
    ReleaseSRWLockExclusive(&CacheLock);
}

static void
FillIconTones(Gdiplus::Graphics &graphics, LPCWSTR name, const Gdiplus::RectF &rc, COLORREF color, COLORREF accent,
              const GlyphTone &tone)
{
    float viewBox = 0.0f;
    Gdiplus::GraphicsPath *path;
    Gdiplus::SolidBrush brush(Gdiplus::Color(255, GetRValue(color), GetGValue(color), GetBValue(color)));
    Gdiplus::SolidBrush accentBrush(Gdiplus::Color(255, GetRValue(accent), GetGValue(accent), GetBValue(accent)));
    Gdiplus::GraphicsState state;
    float scale;

    AcquireSRWLockExclusive(&CacheLock);
    path = LookupIcon(name, &viewBox);
    if (path && viewBox > 0.0f)
    {
        Gdiplus::GraphicsPath plain(Gdiplus::FillModeWinding), tinted(Gdiplus::FillModeWinding);
        Gdiplus::GraphicsPath figure(Gdiplus::FillModeWinding), area(Gdiplus::FillModeWinding);
        Gdiplus::GraphicsPathIterator iterator(path);
        BOOL closed;

        for (UINT index = 0; index < 32 && iterator.NextSubpath(&figure, &closed) > 0; index++)
            ((tone.Figures & (1u << index)) ? tinted : plain).AddPath(&figure, FALSE);
        for (UINT i = 0; i < _countof(tone.Area); i++)
        {
            Gdiplus::RectF part(tone.Area[i][0], tone.Area[i][1], tone.Area[i][2], tone.Area[i][3]);

            if (part.Width <= 0.0f || part.Height <= 0.0f)
                continue;
            if (tone.Round)
                area.AddEllipse(part);
            else
                area.AddRectangle(part);
        }
        scale = min(rc.Width, rc.Height) / viewBox;
        state = graphics.Save();
        graphics.TranslateTransform(rc.X + (rc.Width - viewBox * scale) / 2.0f,
                                    rc.Y + (rc.Height - viewBox * scale) / 2.0f);
        graphics.ScaleTransform(scale, scale);
        if (tone.Figures)
        {
            graphics.FillPath(&brush, &plain);
            graphics.FillPath(&accentBrush, &tinted);
        }
        else
        {
            graphics.SetClip(&area, Gdiplus::CombineModeExclude);
            graphics.FillPath(&brush, path);
            graphics.SetClip(&area, Gdiplus::CombineModeReplace);
            graphics.FillPath(&accentBrush, path);
        }
        graphics.Restore(state);
    }
    ReleaseSRWLockExclusive(&CacheLock);
}

HICON
CreateGlyphIcon(LPCWSTR name, int size, COLORREF color)
{
    return CreateGlyphIcon(name, size, color, color, NULL);
}

HICON
CreateGlyphIcon(LPCWSTR name, int size, COLORREF color, COLORREF accent, const GlyphTone *tone)
{
    Gdiplus::Bitmap bitmap(size, size, PixelFormat32bppARGB);
    Gdiplus::BitmapData data;
    Gdiplus::Rect rect(0, 0, size, size);
    BITMAPINFO info = {};
    ICONINFO icon = {};
    PBYTE colors = NULL, mask;
    HICON result = NULL;

    {
        Gdiplus::Graphics graphics(&bitmap);
        graphics.Clear(Gdiplus::Color(0, 0, 0, 0));
        graphics.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
        graphics.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHalf);
        if (tone)
            FillIconTones(graphics, name, Gdiplus::RectF(0.0f, 0.0f, (float)size, (float)size), color, accent, *tone);
        else
            FillIcon(graphics, name, Gdiplus::RectF(0.0f, 0.0f, (float)size, (float)size), color);
    }

    info.bmiHeader.biSize = sizeof(info.bmiHeader);
    info.bmiHeader.biWidth = size;
    info.bmiHeader.biHeight = -size;
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    info.bmiHeader.biCompression = BI_RGB;
    mask = (PBYTE)calloc(size, ((size + 15) / 16) * 2);
    icon.fIcon = TRUE;
    icon.hbmColor = CreateDIBSection(NULL, &info, DIB_RGB_COLORS, (void **)&colors, NULL, 0);
    icon.hbmMask = mask ? CreateBitmap(size, size, 1, 1, mask) : NULL;
    if (icon.hbmColor && icon.hbmMask &&
        bitmap.LockBits(&rect, Gdiplus::ImageLockModeRead, PixelFormat32bppARGB, &data) == Gdiplus::Ok)
    {
        for (int y = 0; y < size; y++)
            CopyMemory(colors + y * size * 4, (PBYTE)data.Scan0 + y * data.Stride, size * 4);
        bitmap.UnlockBits(&data);
        result = CreateIconIndirect(&icon);
    }
    if (icon.hbmColor)
        DeleteObject(icon.hbmColor);
    if (icon.hbmMask)
        DeleteObject(icon.hbmMask);
    free(mask);
    return result;
}

struct MENU_GLYPH
{
    LPCWSTR Name;
    int Size;
    COLORREF Color;
    BOOL Themed;
    BOOL Disabled;
    HBITMAP Bitmap;
};

static MENU_GLYPH *MenuGlyphs;
static unsigned MenuGlyphCount;
static SRWLOCK MenuGlyphLock = SRWLOCK_INIT;

static HBITMAP
CreateGlyphBitmap(LPCWSTR name, int size, COLORREF color)
{
    Gdiplus::Bitmap bitmap(size, size, PixelFormat32bppPARGB);
    Gdiplus::BitmapData data;
    Gdiplus::Rect rect(0, 0, size, size);
    BITMAPINFO info = {};
    PBYTE colors = NULL;
    HBITMAP result;

    {
        Gdiplus::Graphics graphics(&bitmap);
        graphics.Clear(Gdiplus::Color(0, 0, 0, 0));
        graphics.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
        graphics.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHalf);
        FillIcon(graphics, name, Gdiplus::RectF(0.0f, 0.0f, (float)size, (float)size), color);
    }

    info.bmiHeader.biSize = sizeof(info.bmiHeader);
    info.bmiHeader.biWidth = size;
    info.bmiHeader.biHeight = -size;
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    info.bmiHeader.biCompression = BI_RGB;
    result = CreateDIBSection(NULL, &info, DIB_RGB_COLORS, (void **)&colors, NULL, 0);
    if (!result)
        return NULL;
    if (bitmap.LockBits(&rect, Gdiplus::ImageLockModeRead, PixelFormat32bppPARGB, &data) != Gdiplus::Ok)
    {
        DeleteObject(result);
        return NULL;
    }
    for (int y = 0; y < size; y++)
        CopyMemory(colors + y * size * 4, (PBYTE)data.Scan0 + y * data.Stride, size * 4);
    bitmap.UnlockBits(&data);
    return result;
}

HBITMAP
IconColors(HICON icon, int size, void **bits)
{
    BITMAPINFO info = {};
    ICONINFO parts = {};
    HBITMAP result;
    HDC screen;

    if (!GetIconInfo(icon, &parts))
        return NULL;
    info.bmiHeader.biSize = sizeof(info.bmiHeader);
    info.bmiHeader.biWidth = size;
    info.bmiHeader.biHeight = -size;
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    info.bmiHeader.biCompression = BI_RGB;
    result = CreateDIBSection(NULL, &info, DIB_RGB_COLORS, bits, NULL, 0);
    screen = GetDC(NULL);
    if (result && (!parts.hbmColor || GetDIBits(screen, parts.hbmColor, 0, size, *bits, &info, DIB_RGB_COLORS) != size))
    {
        DeleteObject(result);
        result = NULL;
    }
    ReleaseDC(NULL, screen);
    if (parts.hbmColor)
        DeleteObject(parts.hbmColor);
    DeleteObject(parts.hbmMask);
    return result;
}

/* The selected theme's own drawing, icons\menu-cut.svg for cut_16_regular; NULL when it has none */
static HBITMAP
CreateThemeGlyphBitmap(LPCWSTR name, int size, BOOL disabled)
{
    typedef HICON (WINAPI *LOAD_ICON)(PCWSTR, INT);
    /* uxtheme links this library too, so the engine cannot be imported */
    HMODULE module = LoadLibraryW(L"lnttheme.dll");
    LOAD_ICON loadIcon = module ? (LOAD_ICON)GetProcAddress(module, "LntThemeLoadIcon") : NULL;
    WCHAR file[80] = L"menu-";
    int length = lstrlenW(name), digits;
    HBITMAP result = NULL;
    void *bits = NULL;
    HICON icon = NULL;

    if (length > 8 && !lstrcmpW(name + length - 8, L"_regular"))
    {
        length -= 8;
        for (digits = length; digits > 0 && name[digits - 1] >= L'0' && name[digits - 1] <= L'9'; digits--)
            ;
        if (digits > 1 && digits < length && name[digits - 1] == L'_')
            length = digits - 1;
    }
    if (loadIcon && length + 5 < (int)_countof(file))
    {
        CopyMemory(file + 5, name, length * sizeof(WCHAR));
        file[5 + length] = 0;
        icon = loadIcon(file, size);
    }
    if (icon)
    {
        result = IconColors(icon, size, &bits);
        DestroyIcon(icon);
    }
    /* Icons keep the colour apart from the alpha, menu bitmaps are premultiplied */
    for (int i = 0; result && i < size * size; i++)
    {
        PBYTE pixel = (PBYTE)bits + i * 4;

        if (disabled)
            pixel[3] = (BYTE)(pixel[3] * 115 / 255);
        for (int channel = 0; channel < 3; channel++)
            pixel[channel] = (BYTE)((pixel[channel] * pixel[3] + 127) / 255);
    }
    if (module)
        FreeLibrary(module);
    return result;
}

/* themed: the theme has its own menu icons, and color is its colour for the ones it does not draw */
static HBITMAP
MenuGlyphBitmap(LPCWSTR name, int size, COLORREF color, BOOL themed, BOOL disabled)
{
    HBITMAP bitmap = NULL;
    MENU_GLYPH *glyphs;
    float viewBox;

    AcquireSRWLockExclusive(&MenuGlyphLock);
    for (unsigned i = 0; i < MenuGlyphCount; i++)
    {
        if (MenuGlyphs[i].Size == size && MenuGlyphs[i].Color == color &&
            MenuGlyphs[i].Themed == themed && MenuGlyphs[i].Disabled == disabled && !lstrcmpW(MenuGlyphs[i].Name, name))
        {
            bitmap = MenuGlyphs[i].Bitmap;
            break;
        }
    }
    if (!bitmap && Startup())
    {
        for (unsigned i = 0; i < IconSourceCount; i++)
        {
            if (lstrcmpW(IconSources[i].Name, name))
                continue;
            glyphs = IconPath(name, &viewBox) ?
                     (MENU_GLYPH *)realloc(MenuGlyphs, (MenuGlyphCount + 1) * sizeof(*MenuGlyphs)) : NULL;
            if (!glyphs)
                break;
            MenuGlyphs = glyphs;
            bitmap = themed ? CreateThemeGlyphBitmap(name, size, disabled) : NULL;
            if (!bitmap)
                bitmap = CreateGlyphBitmap(name, size, color);
            if (bitmap)
            {
                glyphs[MenuGlyphCount].Name = IconSources[i].Name;
                glyphs[MenuGlyphCount].Size = size;
                glyphs[MenuGlyphCount].Color = color;
                glyphs[MenuGlyphCount].Themed = themed;
                glyphs[MenuGlyphCount].Disabled = disabled;
                glyphs[MenuGlyphCount].Bitmap = bitmap;
                MenuGlyphCount++;
            }
            break;
        }
        Shutdown();
    }
    ReleaseSRWLockExclusive(&MenuGlyphLock);
    return bitmap;
}

static BOOL
IsMenuGlyphBitmap(HBITMAP bitmap)
{
    BOOL found = FALSE;

    AcquireSRWLockShared(&MenuGlyphLock);
    for (unsigned i = 0; i < MenuGlyphCount && !found; i++)
        found = MenuGlyphs[i].Bitmap == bitmap;
    ReleaseSRWLockShared(&MenuGlyphLock);
    return found;
}

/* uxtheme links this library too, so the function cannot be imported from it */
static BOOL
HasVisualStyle()
{
    typedef BOOL (WINAPI *IS_APP_THEMED)(VOID);
    HMODULE module = GetModuleHandleW(L"uxtheme.dll");
    IS_APP_THEMED isAppThemed = module ? (IS_APP_THEMED)GetProcAddress(module, "IsAppThemed") : NULL;

    return isAppThemed && isAppThemed();
}

BOOL
SetMenuGlyph(HMENU menu, UINT item, BOOL byPosition, LPCWSTR name)
{
    MENUITEMINFOW info = { sizeof(info) };
    LNTMENUMETRICS metrics = { sizeof(metrics) };
    BOOL disabled, themed;
    COLORREF color;

    info.fMask = MIIM_FTYPE | MIIM_STATE | MIIM_BITMAP;
    if (!name || !GetMenuItemInfoW(menu, item, byPosition, &info) || (info.fType & MFT_SEPARATOR) ||
        (info.hbmpItem && !IsMenuGlyphBitmap(info.hbmpItem)))
        return FALSE;
    info.fMask = MIIM_BITMAP;
    if (!HasVisualStyle())
    {
        if (info.hbmpItem)
        {
            info.hbmpItem = NULL;
            SetMenuItemInfoW(menu, item, byPosition, &info);
        }
        return FALSE;
    }
    disabled = (info.fState & MFS_GRAYED) != 0;
    themed = SystemParametersInfoW(SPI_GETLNTMENUMETRICS, 0, &metrics, 0) && metrics.ulIcon != 0;
    color = disabled ? GetSysColor(COLOR_GRAYTEXT) : themed ? (metrics.ulIcon & 0x00FFFFFF) : GetSysColor(COLOR_MENUTEXT);
    info.hbmpItem = MenuGlyphBitmap(name, GetSystemMetrics(SM_CXSMICON), color, themed, disabled);
    return info.hbmpItem && SetMenuItemInfoW(menu, item, byPosition, &info);
}

BOOL
SetMenuVerbGlyph(HMENU menu, UINT item, BOOL byPosition, LPCWSTR verb)
{
    static const struct { LPCWSTR Verb; LPCWSTR Glyph; } Verbs[] =
    {
        { L"open", L"open_16_regular" },
        { L"opennewwindow", L"window_new_16_regular" },
        { L"explore", L"folder_open_16_regular" },
        { L"edit", L"edit_16_regular" },
        { L"print", L"print_16_regular" },
        { L"runas", L"shield_16_regular" },
        { L"openas", L"apps_16_regular" },
        { L"find", L"search_16_regular" },
        { L"search", L"search_16_regular" },
        { L"cut", L"cut_16_regular" },
        { L"copy", L"copy_16_regular" },
        { L"paste", L"clipboard_paste_16_regular" },
        { L"pastelink", L"link_16_regular" },
        { L"link", L"link_16_regular" },
        { L"delete", L"delete_16_regular" },
        { L"rename", L"rename_16_regular" },
        { L"properties", L"wrench_16_regular" },
        { L"refresh", L"arrow_clockwise_16_regular" },
        { L"undo", L"arrow_undo_16_regular" },
        { L"sendto", L"send_16_regular" },
        { L"format", L"hard_drive_16_regular" },
        { L"opencontaining", L"folder_open_16_regular" },
        { L"open2", L"open_16_regular" },
        { L"cplopen", L"open_16_regular" },
        { L"copyaspath", L"clipboard_link_16_regular" },
        { L"copyto", L"copy_arrow_right_16_regular" },
        { L"moveto", L"folder_arrow_right_16_regular" },
        { L"mount", L"cd_16_regular" },
        { L"eject", L"arrow_eject_20_regular" },
        { L"disconnect", L"plug_disconnected_16_regular" },
        { L"empty", L"bin_recycle_20_regular" },
        { L"cmd", L"window_console_20_regular" },
        { L"install", L"arrow_download_16_regular" },
        { L"config", L"settings_16_regular" },
        { L"display", L"desktop_16_regular" },
        { L"personalize", L"paint_brush_16_regular" },
    };

    for (size_t i = 0; verb && i < _countof(Verbs); i++)
    {
        if (!lstrcmpiW(Verbs[i].Verb, verb))
            return SetMenuGlyph(menu, item, byPosition, Verbs[i].Glyph);
    }
    return FALSE;
}

BOOL
Startup()
{
    BOOL started = TRUE;

    AcquireSRWLockExclusive(&CacheLock);
    if (!StartupCount)
    {
        Gdiplus::GdiplusStartupInput input;
        started = Gdiplus::GdiplusStartup(&GdiplusToken, &input, NULL) == Gdiplus::Ok;
    }
    if (started)
        StartupCount++;
    ReleaseSRWLockExclusive(&CacheLock);
    return started;
}

void
Shutdown()
{
    AcquireSRWLockExclusive(&CacheLock);
    if (StartupCount && !--StartupCount)
    {
        if (Cache)
        {
            for (unsigned i = 0; i < IconSourceCount; i++)
                delete Cache[i].Path;
            free(Cache);
            Cache = NULL;
        }
        Gdiplus::GdiplusShutdown(GdiplusToken);
        GdiplusToken = 0;
    }
    ReleaseSRWLockExclusive(&CacheLock);
}

}

static VOID
SetResourceMenuGlyphs(HMODULE module, HMENU menu)
{
    HRSRC resource = FindResourceW(module, L"MENUGLYPHS", (LPCWSTR)RT_RCDATA);
    HGLOBAL handle = resource ? LoadResource(module, resource) : NULL;
    const BYTE *data = handle ? (const BYTE *)LockResource(handle) : NULL;
    DWORD size = data ? SizeofResource(module, resource) : 0;
    int count = GetMenuItemCount(menu);

    while (size > sizeof(WORD))
    {
        UINT item = data[0] | (data[1] << 8);
        WCHAR name[64];
        DWORD length = 0;

        data += sizeof(WORD);
        size -= sizeof(WORD);
        while (length < size && data[length])
            length++;
        if (!length || length == size || length >= _countof(name))
            break;
        for (DWORD i = 0; i <= length; i++)
            name[i] = data[i];
        if (name[0] != L'>')
            ShellFrame::SetMenuGlyph(menu, item, FALSE, name);
        for (int i = 0; name[0] == L'>' && i < count; i++)
        {
            HMENU popup = GetSubMenu(menu, i);

            if (popup && GetMenuItemID(popup, 0) == item)
                ShellFrame::SetMenuGlyph(menu, i, TRUE, name + 1);
        }
        data += length + 1;
        size -= length + 1;
    }
}

extern "C" VOID WINAPI
ShellFrameSetWindowMenuGlyphs(HWND window, HMENU menu, BOOL windowMenu)
{
    HMODULE module = (HMODULE)GetWindowLongPtrW(window, GWLP_HINSTANCE);
    HMODULE owner = NULL;
    WCHAR className[8];

    if (windowMenu)
    {
        ShellFrame::SetMenuGlyph(menu, SC_MOVE, FALSE, L"arrow_move_20_regular");
        ShellFrame::SetMenuGlyph(menu, SC_SIZE, FALSE, L"resize_20_regular");
    }
    else if (GetClassNameW(window, className, _countof(className)) && !lstrcmpiW(className, L"Edit"))
    {
        ShellFrame::SetMenuGlyph(menu, EM_UNDO, FALSE, L"arrow_undo_16_regular");
        ShellFrame::SetMenuGlyph(menu, WM_CUT, FALSE, L"cut_16_regular");
        ShellFrame::SetMenuGlyph(menu, WM_COPY, FALSE, L"copy_16_regular");
        ShellFrame::SetMenuGlyph(menu, WM_PASTE, FALSE, L"clipboard_paste_16_regular");
        ShellFrame::SetMenuGlyph(menu, WM_CLEAR, FALSE, L"delete_16_regular");
        ShellFrame::SetMenuGlyph(menu, EM_SETSEL, FALSE, L"select_all_on_16_regular");
    }
    if (!module ||
        !GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                            (LPCWSTR)module, &owner) ||
        owner != module)
    {
        module = GetModuleHandleW(NULL);
    }
    SetResourceMenuGlyphs(module, menu);
}
