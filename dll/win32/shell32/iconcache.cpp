/*
 * PROJECT:     ReactOS shell32
 * LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:     Shell Icon Cache (SIC)
 * COPYRIGHT:   Copyright 1998, 1999 Juergen Schmied
 *              Copyright 2025 Katayama Hirofumi MZ (katayama.hirofumi.mz@gmail.com)
 */

#include "precomp.h"

WINE_DEFAULT_DEBUG_CHANNEL(shell);

EXTERN_C BOOL PathIsExeW(LPCWSTR lpszPath);

/********************** THE ICON CACHE ********************************/

#define INVALID_INDEX -1

typedef struct
{
    LPWSTR sSourceFile;    /* file (not path!) containing the icon */
    DWORD dwSourceIndex;    /* index within the file, if it is a resoure ID it will be negated */
    DWORD dwListIndex;    /* index within the iconlist */
    DWORD dwFlags;        /* GIL_* flags */
    FILETIME lastWrite;
    HICON hSource;        /* what new sizes are made from where the file is slow, or NULL */
} SIC_ENTRY, * LPSIC_ENTRY;

enum { SicEmpty, SicInitializing, SicReady, SicStopping };
static LONG s_IconCacheState;
static INT CALLBACK sic_free(LPVOID ptr, LPVOID lparam);

static HDPA        sic_hdpa = 0;

static HIMAGELIST ShellSmallIconList;
static HIMAGELIST ShellBigIconList;
static HIMAGELIST ShellExtraLargeIconList;
static HIMAGELIST ShellJumboIconList;
static DWORD ShellIconListFlags;

struct ViewIconList
{
    INT size;
    HIMAGELIST icons;
    UINT users;
    ViewIconList *next;
    INT width, height, x, y;
    HIMAGELIST base;
};

static ViewIconList *s_ViewIconLists;
INT ShellSmallIconSize = 0;
INT ShellLargeIconSize = 0;
INT ShellIconBPP = 0; // Bits Per Pixel

namespace
{
extern CRITICAL_SECTION SHELL32_SicCS;
CRITICAL_SECTION_DEBUG critsect_debug =
{
    0, 0, &SHELL32_SicCS,
    { &critsect_debug.ProcessLocksList, &critsect_debug.ProcessLocksList },
      0, 0, { (DWORD_PTR)(__FILE__ ": SHELL32_SicCS") }
};
CRITICAL_SECTION SHELL32_SicCS = { &critsect_debug, -1, 0, 0, 0, 0 };
}

// Load metric value from registry
static INT
SIC_GetMetricsValue(
    _In_ PCWSTR pszValueName,
    _In_ INT nDefaultValue)
{
    WCHAR szValue[64];
    DWORD cbValue = sizeof(szValue);
    DWORD error = SHGetValueW(HKEY_CURRENT_USER, L"Control Panel\\Desktop\\WindowMetrics",
                              pszValueName, NULL, szValue, &cbValue);
    if (error)
        return nDefaultValue;
    szValue[_countof(szValue) - 1] = UNICODE_NULL; // Avoid buffer overrun
    return _wtoi(szValue);
}

static INT
SIC_GetIconSizeMetric(
    _In_ PCWSTR pszValueName,
    _In_ INT nDefaultSize)
{
    INT nIconSize = SIC_GetMetricsValue(pszValueName, 0);
    INT nDpi = USER_DEFAULT_SCREEN_DPI;
    HDC hDC;

    if (nIconSize <= 0)
        return nDefaultSize;

    hDC = GetDC(NULL);
    if (hDC)
    {
        nDpi = GetDeviceCaps(hDC, LOGPIXELSY);
        ReleaseDC(NULL, hDC);
    }
    return MulDiv(nIconSize, nDpi, USER_DEFAULT_SCREEN_DPI);
}

static INT
SIC_GetLargeIconSize(VOID)
{
    // NOTE: Shell icon size is always square
    return SIC_GetIconSizeMetric(L"Shell Icon Size", GetSystemMetrics(SM_CXICON));
}

static INT
SIC_GetSmallIconSize(VOID)
{
    // NOTE: Shell icon size is always square
    return SIC_GetIconSizeMetric(L"Shell Small Icon Size", GetSystemMetrics(SM_CXSMICON));
}

static INT
SIC_GetIconBPP(VOID) // Bits Per Pixel
{
    INT nDefaultBPP = SHGetCurColorRes();
    INT nIconBPP = SIC_GetMetricsValue(L"Shell Icon BPP", nDefaultBPP);
    return (nIconBPP > 0) ? nIconBPP : nDefaultBPP;
}

/*****************************************************************************
 * SIC_CompareEntries
 *
 * NOTES
 *  Callback for DPA_Search
 */
static INT CALLBACK SIC_CompareEntries( LPVOID p1, LPVOID p2, LPARAM lparam)
{    LPSIC_ENTRY e1 = (LPSIC_ENTRY)p1, e2 = (LPSIC_ENTRY)p2;

    TRACE("%p %p %8lx\n", p1, p2, lparam);

    /* Icons in the cache are keyed by the name of the file they are
     * loaded from, their resource index and the fact if they have a shortcut
     * icon overlay or not.
     */
    /* first the faster one */
    if (e1->dwSourceIndex != e2->dwSourceIndex)
      return (e1->dwSourceIndex < e2->dwSourceIndex) ? -1 : 1;

    if ((e1->dwFlags & GIL_FORSHORTCUT) != (e2->dwFlags & GIL_FORSHORTCUT))
      return ((e1->dwFlags & GIL_FORSHORTCUT) < (e2->dwFlags & GIL_FORSHORTCUT)) ? -1 : 1;

    return _wcsicmp(e1->sSourceFile,e2->sSourceFile);
}

/* declare SIC_LoadOverlayIcon() */
static int SIC_LoadOverlayIcon(int icon_idx);

/*****************************************************************************
 * SIC_OverlayShortcutImage            [internal]
 *
 * NOTES
 *  Creates a new icon as a copy of the passed-in icon, overlayed with a
 *  shortcut image.
 * FIXME: This should go to the ImageList implementation!
 */
static HICON SIC_OverlayShortcutImage(HICON SourceIcon, HIMAGELIST hList)
{
    ICONINFO ShortcutIconInfo, TargetIconInfo;
    HICON ShortcutIcon = NULL, TargetIcon;
    BITMAP TargetBitmapInfo, ShortcutBitmapInfo;
    HDC ShortcutDC = NULL,
      TargetDC = NULL;
    HBITMAP OldShortcutBitmap = NULL,
      OldTargetBitmap = NULL;

    static int s_imgListIdx = -1;
    ZeroMemory(&ShortcutIconInfo, sizeof(ShortcutIconInfo));
    ZeroMemory(&TargetIconInfo, sizeof(TargetIconInfo));

    /* Get information about the source icon and shortcut overlay.
     * We will write over the source bitmaps to get the final ones */
    if (! GetIconInfo(SourceIcon, &TargetIconInfo))
        return NULL;

    /* Is it possible with the ImageList implementation? */
    if(!TargetIconInfo.hbmColor)
    {
        /* Maybe we'll support this at some point */
        FIXME("1bpp icon wants its overlay!\n");
        goto fail;
    }

    if(!GetObjectW(TargetIconInfo.hbmColor, sizeof(BITMAP), &TargetBitmapInfo))
    {
        goto fail;
    }

    /* search for the shortcut icon only once */
    if (s_imgListIdx == -1)
        s_imgListIdx = SIC_LoadOverlayIcon(IDI_SHELL_SHORTCUT - 1);

    if (s_imgListIdx != -1)
        ShortcutIcon = ImageList_GetIcon(hList, s_imgListIdx, ILD_TRANSPARENT);
    else
        ShortcutIcon = NULL;

    if (!ShortcutIcon || !GetIconInfo(ShortcutIcon, &ShortcutIconInfo))
    {
        goto fail;
    }

    /* Is it possible with the ImageLists ? */
    if(!ShortcutIconInfo.hbmColor)
    {
        /* Maybe we'll support this at some point */
        FIXME("Should draw 1bpp overlay!\n");
        goto fail;
    }

    if(!GetObjectW(ShortcutIconInfo.hbmColor, sizeof(BITMAP), &ShortcutBitmapInfo))
    {
        goto fail;
    }

    /* Setup the masks */
    ShortcutDC = CreateCompatibleDC(NULL);
    if (NULL == ShortcutDC) goto fail;
    OldShortcutBitmap = (HBITMAP)SelectObject(ShortcutDC, ShortcutIconInfo.hbmMask);
    if (NULL == OldShortcutBitmap) goto fail;

    TargetDC = CreateCompatibleDC(NULL);
    if (NULL == TargetDC) goto fail;
    OldTargetBitmap = (HBITMAP)SelectObject(TargetDC, TargetIconInfo.hbmMask);
    if (NULL == OldTargetBitmap) goto fail;

    /* Create the complete mask by ANDing the source and shortcut masks.
     * NOTE: in an ImageList, all icons have the same dimensions */
    if (!BitBlt(TargetDC, 0, 0, ShortcutBitmapInfo.bmWidth, ShortcutBitmapInfo.bmHeight,
                ShortcutDC, 0, 0, SRCAND))
    {
      goto fail;
    }

    /*
     * We must remove or add the alpha component to the shortcut overlay:
     * If we don't, SRCCOPY will copy it to our resulting icon, resulting in a
     * partially transparent icons where it shouldn't be, and to an invisible icon
     * if the underlying icon don't have any alpha channel information. (16bpp only icon for instance).
     * But if the underlying icon has alpha channel information, then we must mark the overlay information
     * as opaque.
     * NOTE: This code sucks(tm) and should belong to the ImageList implementation.
     * NOTE2: there are better ways to do this.
     */
    if(ShortcutBitmapInfo.bmBitsPixel == 32)
    {
        BOOL add_alpha = FALSE;
        BYTE buffer[sizeof(BITMAPINFO) + 256 * sizeof(RGBQUAD)];
        BITMAPINFO* lpbmi = (BITMAPINFO*)buffer;
        PVOID bits;
        PULONG pixel;
        INT i, j;

        /* Find if the source bitmap has an alpha channel */
        if(TargetBitmapInfo.bmBitsPixel != 32) add_alpha = FALSE;
        else
        {
            ZeroMemory(buffer, sizeof(buffer));
            lpbmi->bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
            lpbmi->bmiHeader.biWidth = TargetBitmapInfo.bmWidth;
            lpbmi->bmiHeader.biHeight = TargetBitmapInfo.bmHeight;
            lpbmi->bmiHeader.biPlanes = 1;
            lpbmi->bmiHeader.biBitCount = 32;

            bits = HeapAlloc(GetProcessHeap(), 0, TargetBitmapInfo.bmHeight * TargetBitmapInfo.bmWidthBytes);

            if(!bits) goto fail;

            if(!GetDIBits(TargetDC, TargetIconInfo.hbmColor, 0, TargetBitmapInfo.bmHeight, bits, lpbmi, DIB_RGB_COLORS))
            {
                ERR("GetBIBits failed!\n");
                HeapFree(GetProcessHeap(), 0, bits);
                goto fail;
            }

            i = j = 0;
            pixel = (PULONG)bits;

            for(i=0; i<TargetBitmapInfo.bmHeight; i++)
            {
                for(j=0; j<TargetBitmapInfo.bmWidth; j++)
                {
                    add_alpha = (*pixel++ & 0xFF000000) != 0;
                    if(add_alpha) break;
                }
                if(add_alpha) break;
            }
            HeapFree(GetProcessHeap(), 0, bits);
        }

        /* Allocate the bits */
        bits = HeapAlloc(GetProcessHeap(), 0, ShortcutBitmapInfo.bmHeight*ShortcutBitmapInfo.bmWidthBytes);
        if(!bits) goto fail;

        ZeroMemory(buffer, sizeof(buffer));
        lpbmi->bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        lpbmi->bmiHeader.biWidth = ShortcutBitmapInfo.bmWidth;
        lpbmi->bmiHeader.biHeight = ShortcutBitmapInfo.bmHeight;
        lpbmi->bmiHeader.biPlanes = 1;
        lpbmi->bmiHeader.biBitCount = 32;

        if(!GetDIBits(TargetDC, ShortcutIconInfo.hbmColor, 0, ShortcutBitmapInfo.bmHeight, bits, lpbmi, DIB_RGB_COLORS))
        {
            ERR("GetBIBits failed!\n");
            HeapFree(GetProcessHeap(), 0, bits);
            goto fail;
        }

        pixel = (PULONG)bits;
        /* Remove alpha channel component or make it totally opaque */
        for(i=0; i<ShortcutBitmapInfo.bmHeight; i++)
        {
            for(j=0; j<ShortcutBitmapInfo.bmWidth; j++)
            {
                if(add_alpha) *pixel++ |= 0xFF000000;
                else *pixel++ &= 0x00FFFFFF;
            }
        }

        /* GetDIBits return BI_BITFIELDS with masks set to 0, and SetDIBits fails when masks are 0. The irony... */
        lpbmi->bmiHeader.biCompression = BI_RGB;

        /* Set the bits again */
        if(!SetDIBits(TargetDC, ShortcutIconInfo.hbmColor, 0, ShortcutBitmapInfo.bmHeight, bits, lpbmi, DIB_RGB_COLORS))
        {
            ERR("SetBIBits failed!, %lu\n", GetLastError());
            HeapFree(GetProcessHeap(), 0, bits);
            goto fail;
        }
        HeapFree(GetProcessHeap(), 0, bits);
    }

    /* Now do the copy. We overwrite the original icon data */
    if (NULL == SelectObject(ShortcutDC, ShortcutIconInfo.hbmColor) ||
        NULL == SelectObject(TargetDC, TargetIconInfo.hbmColor))
        goto fail;
    if (!MaskBlt(TargetDC, 0, 0, ShortcutBitmapInfo.bmWidth, ShortcutBitmapInfo.bmHeight,
                 ShortcutDC, 0, 0, ShortcutIconInfo.hbmMask, 0, 0,
                 MAKEROP4(0xAA0000, SRCCOPY)))
    {
        goto fail;
    }

    /* Clean up, we're not goto'ing to 'fail' after this so we can be lazy and not set
       handles to NULL */
    SelectObject(TargetDC, OldTargetBitmap);
    DeleteDC(TargetDC);
    SelectObject(ShortcutDC, OldShortcutBitmap);
    DeleteDC(ShortcutDC);

    /* Create the icon using the bitmaps prepared earlier */
    TargetIcon = CreateIconIndirect(&TargetIconInfo);

    /* CreateIconIndirect copies the bitmaps, so we can release our bitmaps now */
    DeleteObject(TargetIconInfo.hbmColor);
    DeleteObject(TargetIconInfo.hbmMask);
    /* Delete what GetIconInfo gave us */
    DeleteObject(ShortcutIconInfo.hbmColor);
    DeleteObject(ShortcutIconInfo.hbmMask);
    DestroyIcon(ShortcutIcon);

    return TargetIcon;

fail:
    /* Clean up scratch resources we created */
    if (NULL != OldTargetBitmap) SelectObject(TargetDC, OldTargetBitmap);
    if (NULL != TargetDC) DeleteDC(TargetDC);
    if (NULL != OldShortcutBitmap) SelectObject(ShortcutDC, OldShortcutBitmap);
    if (NULL != ShortcutDC) DeleteDC(ShortcutDC);
    if (NULL != TargetIconInfo.hbmColor) DeleteObject(TargetIconInfo.hbmColor);
    if (NULL != TargetIconInfo.hbmMask) DeleteObject(TargetIconInfo.hbmMask);
    if (NULL != ShortcutIconInfo.hbmColor) DeleteObject(ShortcutIconInfo.hbmColor);
    if (NULL != ShortcutIconInfo.hbmMask) DeleteObject(ShortcutIconInfo.hbmMask);
    if (NULL != ShortcutIcon) DestroyIcon(ShortcutIcon);

    return NULL;
}

#define SIC_SOURCE_SIZE 256

static BOOL s_ClassicIcons;

/* The sizes of an icon that a new entry needs, read from its file while nobody waits for SHELL32_SicCS */
class CIconSizes
{
public:
    CIconSizes(LPCWSTR file, INT index) : m_File(file), m_Index(index), m_Classic(FALSE), m_Failed(FALSE) {}
    ~CIconSizes() { Clear(); }
    BOOL Need();
    void Load();
    BOOL LoadHandler(IExtractIconW *handler, LPCWSTR location);
    BOOL Copy(LPCWSTR file, INT index, INT size, HICON *icon) const;

private:
    struct SIZED
    {
        INT size;
        BOOL loaded;
        HICON icon;
    };
    void Clear();
    BOOL Add(INT size);

    LPCWSTR m_File;
    INT m_Index;
    BOOL m_Classic;
    BOOL m_Failed;
    CSimpleArray<SIZED> m_Sizes;
};

static const CIconSizes *s_NewIcon;

static UINT
SIC_ReadIcon(LPCWSTR file, INT index, INT cx, INT cy, HICON *icon)
{
    INT classic = s_ClassicIcons ? SHELL32_ClassicIconIndex(file, index) : 0;

    if (classic)
        return PrivateExtractIconsW(swShell32Name, classic, cx, cy, icon, NULL, 1, LR_COPYFROMRESOURCE);
    return PrivateExtractIconsW(file, index, cx, cy, icon, NULL, 1, LR_COPYFROMRESOURCE);
}

void CIconSizes::Clear()
{
    for (INT i = 0; i < m_Sizes.GetSize(); i++)
    {
        if (m_Sizes[i].icon)
            DestroyIcon(m_Sizes[i].icon);
    }
    m_Sizes.RemoveAll();
    m_Failed = FALSE;
}

BOOL CIconSizes::Add(INT size)
{
    SIZED sized = { size, FALSE, NULL };

    for (INT i = 0; i < m_Sizes.GetSize(); i++)
    {
        if (m_Sizes[i].size == size)
            return FALSE;
    }
    return m_Sizes.Add(sized);
}

/* under SHELL32_SicCS: whether sizes are missing, which Load then reads without it */
BOOL CIconSizes::Need()
{
    const HIMAGELIST lists[] = { ShellSmallIconList, ShellBigIconList, ShellExtraLargeIconList, ShellJumboIconList };
    BOOL missing = FALSE;
    INT cx, cy;

    if (m_Classic != s_ClassicIcons)
        Clear();
    m_Classic = s_ClassicIcons;
    missing |= Add(ShellSmallIconSize);
    missing |= Add(ShellLargeIconSize);
    for (HIMAGELIST list : lists)
    {
        if (list && ImageList_GetIconSize(list, &cx, &cy))
            missing |= Add(cx);
    }
    for (ViewIconList *list = s_ViewIconLists; list; list = list->next)
    {
        if (!list->base && ImageList_GetIconSize(list->icons, &cx, &cy))
            missing |= Add(cx);
    }
    if (PathIsNetworkPathW(m_File))
        missing |= Add(SIC_SOURCE_SIZE);
    return missing && !m_Failed;
}

void CIconSizes::Load()
{
    for (INT i = 0; i < m_Sizes.GetSize() && !m_Failed; i++)
    {
        SIZED &sized = m_Sizes[i];

        if (sized.loaded)
            continue;
        sized.loaded = TRUE;
        SIC_ReadIcon(m_File, m_Index, sized.size, sized.size, &sized.icon);
        m_Failed = !sized.icon;
    }
}

BOOL CIconSizes::Copy(LPCWSTR file, INT index, INT size, HICON *icon) const
{
    if (index != m_Index || wcscmp(file, m_File))
        return FALSE;
    for (INT i = 0; i < m_Sizes.GetSize(); i++)
    {
        if (m_Sizes[i].size == size)
        {
            *icon = m_Sizes[i].icon ? CopyIcon(m_Sizes[i].icon) : NULL;
            return TRUE;
        }
    }
    return m_Failed;
}

static UINT
SIC_ExtractIcon(LPCWSTR file, INT index, INT cx, INT cy, HICON *icon)
{
    *icon = NULL;
    if (s_NewIcon && s_NewIcon->Copy(file, index, cx, icon))
        return *icon != NULL;
    if (sic_hdpa && PathIsNetworkPathW(file))
    {
        for (INT i = 0; i < DPA_GetPtrCount(sic_hdpa); i++)
        {
            const SIC_ENTRY *entry = (const SIC_ENTRY *)DPA_FastGetPtr(sic_hdpa, i);

            if (entry->hSource && (INT)entry->dwSourceIndex == index && !lstrcmpiW(entry->sSourceFile, file))
            {
                *icon = (HICON)CopyImage(entry->hSource, IMAGE_ICON, cx, cy, 0);
                return *icon != NULL;
            }
        }
        return 0;
    }
    return SIC_ReadIcon(file, index, cx, cy, icon);
}

static HICON
SIC_LoadSizedIcon(
    _In_ LPCWSTR sSourceFile,
    _In_ INT dwSourceIndex,
    _In_ DWORD dwFlags,
    _In_ HIMAGELIST hList)
{
    HICON hIcon = NULL, hShortcut;
    INT cx, cy;

    if (!ImageList_GetIconSize(hList, &cx, &cy))
        return NULL;
    if (!wcscmp(sSourceFile, L"*"))
        hIcon = ImageList_GetIcon(hList, dwSourceIndex, ILD_NORMAL);
    else
        SIC_ExtractIcon(sSourceFile, dwSourceIndex, cx, cy, &hIcon);
    if (hIcon && (dwFlags & GIL_FORSHORTCUT))
    {
        hShortcut = SIC_OverlayShortcutImage(hIcon, hList);
        if (hShortcut)
        {
            DestroyIcon(hIcon);
            hIcon = hShortcut;
        }
    }
    return hIcon;
}

static INT
SIC_AppendSizedIcon(
    _In_ HIMAGELIST hList,
    _In_ LPCWSTR sSourceFile,
    _In_ INT dwSourceIndex,
    _In_ DWORD dwFlags,
    _In_ HICON hFallback)
{
    HICON hIcon = SIC_LoadSizedIcon(sSourceFile, dwSourceIndex, dwFlags, hList);
    INT index = ImageList_AddIcon(hList, hIcon ? hIcon : hFallback);

    if (hIcon)
        DestroyIcon(hIcon);
    return index;
}

static VOID
SIC_ReplaceSizedIcon(HIMAGELIST hList, const SIC_ENTRY *entry)
{
    HICON hIcon = hList ? SIC_LoadSizedIcon(entry->sSourceFile, (INT)entry->dwSourceIndex, entry->dwFlags, hList) : NULL;

    if (!hIcon)
        return;
    ImageList_ReplaceIcon(hList, entry->dwListIndex, hIcon);
    DestroyIcon(hIcon);
}

static INT
SIC_PutPaddedIcon(const ViewIconList *list, INT index, BOOL replace)
{
    BITMAPINFO info = { { sizeof(BITMAPINFOHEADER), list->width, -list->height, 1, 32, BI_RGB } };
    BITMAPINFO square = { { sizeof(BITMAPINFOHEADER), list->size, -list->size, 1, 32, BI_RGB } };
    HICON icon = ImageList_GetIcon(list->base, index, ILD_TRANSPARENT);
    ICONINFO parts = {};
    DWORD *pixels = NULL, *color, *mask;
    HBITMAP bitmap;
    HDC dc;
    INT result = -1;

    if (!icon)
        return -1;
    color = (DWORD *)HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, list->size * list->size * sizeof(DWORD));
    mask = (DWORD *)HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, list->size * list->size * sizeof(DWORD));
    dc = CreateCompatibleDC(NULL);
    bitmap = CreateDIBSection(dc, &info, DIB_RGB_COLORS, (void **)&pixels, NULL, 0);
    if (color && mask && dc && bitmap && GetIconInfo(icon, &parts) && parts.hbmColor &&
        GetDIBits(dc, parts.hbmColor, 0, list->size, color, &square, DIB_RGB_COLORS) &&
        GetDIBits(dc, parts.hbmMask, 0, list->size, mask, &square, DIB_RGB_COLORS))
    {
        BOOL alpha = FALSE;

        for (INT i = 0; i < list->size * list->size && !alpha; i++)
            alpha = (color[i] >> 24) != 0;
        for (INT row = 0; row < list->size && row + list->y < list->height; row++)
        {
            for (INT column = 0; column < list->size && column + list->x < list->width; column++)
            {
                DWORD value = color[row * list->size + column];

                if (!alpha)
                    value = (mask[row * list->size + column] & 0xFFFFFF) ? 0 : (value | 0xFF000000);
                pixels[(row + list->y) * list->width + column + list->x] = value;
            }
        }
        result = replace ? (ImageList_Replace(list->icons, index, bitmap, NULL) ? index : -1)
                         : ImageList_Add(list->icons, bitmap, NULL);
    }
    if (parts.hbmColor)
        DeleteObject(parts.hbmColor);
    if (parts.hbmMask)
        DeleteObject(parts.hbmMask);
    if (bitmap)
        DeleteObject(bitmap);
    if (dc)
        DeleteDC(dc);
    if (color)
        HeapFree(GetProcessHeap(), 0, color);
    if (mask)
        HeapFree(GetProcessHeap(), 0, mask);
    DestroyIcon(icon);
    return result;
}

static VOID
SIC_ReplaceEntryIcons(const SIC_ENTRY *entry)
{
    SIC_ReplaceSizedIcon(ShellSmallIconList, entry);
    SIC_ReplaceSizedIcon(ShellBigIconList, entry);
    SIC_ReplaceSizedIcon(ShellExtraLargeIconList, entry);
    SIC_ReplaceSizedIcon(ShellJumboIconList, entry);
    for (ViewIconList *list = s_ViewIconLists; list; list = list->next)
    {
        if (!list->base)
            SIC_ReplaceSizedIcon(list->icons, entry);
    }
    for (ViewIconList *list = s_ViewIconLists; list; list = list->next)
    {
        if (list->base)
            SIC_PutPaddedIcon(list, (INT)entry->dwListIndex, TRUE);
    }
}

static VOID
SIC_ReplaceIcons(BOOL derived)
{
    for (INT i = 0; i < DPA_GetPtrCount(sic_hdpa); i++)
    {
        const SIC_ENTRY *entry = (const SIC_ENTRY *)DPA_FastGetPtr(sic_hdpa, i);

        if (derived != !wcscmp(entry->sSourceFile, L"*") ||
            (!derived && !SHELL32_ClassicIconIndex(entry->sSourceFile, (INT)entry->dwSourceIndex)))
        {
            continue;
        }
        SIC_ReplaceEntryIcons(entry);
    }
}

static VOID
SIC_SyncTheme(VOID)
{
    BOOL classic = SHELL32_UsesClassicIcons();

    if (classic == s_ClassicIcons || !sic_hdpa)
        return;
    s_ClassicIcons = classic;
    SIC_ReplaceIcons(FALSE);
    SIC_ReplaceIcons(TRUE);
}

static BOOL
SIC_AppendViewIcons(INT index, LPCWSTR file, INT source, DWORD flags, HICON fallback)
{
    for (INT pass = 0; pass < 2; pass++)
    {
        for (ViewIconList *list = s_ViewIconLists; list; list = list->next)
        {
            INT added;

            if (!list->base != !pass)
                continue;
            added = pass ? SIC_PutPaddedIcon(list, index, FALSE)
                         : SIC_AppendSizedIcon(list->icons, file, source, flags, fallback);
            if (added == index)
                continue;

            if (added >= 0)
                ImageList_Remove(list->icons, added);
            for (INT undo = 0; undo <= pass; undo++)
            {
                for (ViewIconList *previous = s_ViewIconLists; previous; previous = previous->next)
                {
                    if (previous != list && !previous->base == !undo &&
                        ImageList_GetImageCount(previous->icons) > index)
                        ImageList_Remove(previous->icons, index);
                }
            }
            return FALSE;
        }
    }
    return TRUE;
}

/*****************************************************************************
 * SIC_IconAppend            [internal]
 *
 * NOTES
 *  appends an icon pair to the end of the cache
 */
static INT SIC_IconAppend (LPCWSTR sSourceFile, INT dwSourceIndex, HICON hSmallIcon, HICON hBigIcon, DWORD dwFlags)
{
    LPSIC_ENTRY lpsice;
    INT ret, index, index1, index2, index3, indexDPA;
    WCHAR path[MAX_PATH];
    TRACE("%s %i %p %p\n", debugstr_w(sSourceFile), dwSourceIndex, hSmallIcon ,hBigIcon);

    lpsice = (LPSIC_ENTRY) SHAlloc (sizeof (SIC_ENTRY));

    if (!wcscmp(sSourceFile, L"*"))
        lstrcpynW(path, sSourceFile, MAX_PATH);
    else
        GetFullPathNameW(sSourceFile, MAX_PATH, path, NULL);
    lpsice->sSourceFile = (LPWSTR)HeapAlloc( GetProcessHeap(), 0, (wcslen(path)+1)*sizeof(WCHAR) );
    wcscpy( lpsice->sSourceFile, path );

    lpsice->dwSourceIndex = dwSourceIndex;
    lpsice->dwFlags = dwFlags;
    lpsice->lastWrite = {};
    lpsice->hSource = NULL;

    EnterCriticalSection(&SHELL32_SicCS);

    indexDPA = DPA_Search (sic_hdpa, lpsice, 0, SIC_CompareEntries, 0, DPAS_SORTED|DPAS_INSERTAFTER);
    indexDPA = DPA_InsertPtr(sic_hdpa, indexDPA, lpsice);
    if ( -1 == indexDPA )
    {
        ret = INVALID_INDEX;
        goto leave;
    }

    index = ImageList_AddIcon (ShellSmallIconList, hSmallIcon);
    index1= ImageList_AddIcon (ShellBigIconList, hBigIcon);
    index2 = ShellExtraLargeIconList ?
             SIC_AppendSizedIcon(ShellExtraLargeIconList, sSourceFile, dwSourceIndex, dwFlags, hBigIcon) : index;
    index3 = ShellJumboIconList ?
             SIC_AppendSizedIcon(ShellJumboIconList, sSourceFile, dwSourceIndex, dwFlags, hBigIcon) : index;

    /* Something went wrong when allocating a new image in the list. Abort. */
    if (index == -1 || index1 == -1 || index2 == -1 || index3 == -1 ||
        !SIC_AppendViewIcons(index, sSourceFile, dwSourceIndex, dwFlags, hBigIcon))
    {
        WARN("Something went wrong when adding the icon to the list: small - 0x%x, big - 0x%x.\n",
            index, index1);
        if(index != -1) ImageList_Remove(ShellSmallIconList, index);
        if(index1 != -1) ImageList_Remove(ShellBigIconList, index1);
        if(ShellExtraLargeIconList && index2 != -1) ImageList_Remove(ShellExtraLargeIconList, index2);
        if(ShellJumboIconList && index3 != -1) ImageList_Remove(ShellJumboIconList, index3);
        ret = INVALID_INDEX;
        goto leave;
    }

    if (index != index1 || index != index2 || index != index3)
    {
        FIXME("iconlists out of sync 0x%x 0x%x 0x%x 0x%x\n", index, index1, index2, index3);
        /* What to do ???? */
    }
    lpsice->dwListIndex = index;
    if (s_NewIcon && PathIsNetworkPathW(path))
        s_NewIcon->Copy(sSourceFile, dwSourceIndex, SIC_SOURCE_SIZE, &lpsice->hSource);
    ret = lpsice->dwListIndex;

leave:
    if(ret == INVALID_INDEX)
    {
        if(indexDPA != -1) DPA_DeletePtr(sic_hdpa, indexDPA);
        HeapFree(GetProcessHeap(), 0, lpsice->sSourceFile);
        SHFree(lpsice);
    }
    LeaveCriticalSection(&SHELL32_SicCS);
    return ret;
}
/****************************************************************************
 * SIC_LoadIcon                [internal]
 *
 * NOTES
 *  gets small/big icon by number from a file
 */
static INT SIC_LoadIcon (LPCWSTR sSourceFile, INT dwSourceIndex, DWORD dwFlags)
{
    HICON hiconLarge = NULL, hiconSmall = NULL;
    UINT ret;

    if (!wcscmp(sSourceFile, L"*"))
    {
        hiconLarge = ImageList_GetIcon(ShellBigIconList, dwSourceIndex, ILD_NORMAL);
        hiconSmall = ImageList_GetIcon(ShellSmallIconList, dwSourceIndex, ILD_NORMAL);
    }
    else
    {
        SIC_ExtractIcon(sSourceFile, dwSourceIndex, ShellLargeIconSize, ShellLargeIconSize, &hiconLarge);
        SIC_ExtractIcon(sSourceFile, dwSourceIndex, ShellSmallIconSize, ShellSmallIconSize, &hiconSmall);
    }

    if (!hiconLarge || !hiconSmall)
    {
        WARN("failure loading icon %i from %s (%p %p)\n", dwSourceIndex, debugstr_w(sSourceFile), hiconLarge, hiconSmall);
        if(hiconLarge) DestroyIcon(hiconLarge);
        if(hiconSmall) DestroyIcon(hiconSmall);
        return INVALID_INDEX;
    }

    if (0 != (dwFlags & GIL_FORSHORTCUT))
    {
        HICON hiconLargeShortcut = SIC_OverlayShortcutImage(hiconLarge, ShellBigIconList);
        HICON hiconSmallShortcut = SIC_OverlayShortcutImage(hiconSmall, ShellSmallIconList);
        if (NULL != hiconLargeShortcut && NULL != hiconSmallShortcut)
        {
            DestroyIcon(hiconLarge);
            DestroyIcon(hiconSmall);
            hiconLarge = hiconLargeShortcut;
            hiconSmall = hiconSmallShortcut;
        }
        else
        {
            WARN("Failed to create shortcut overlayed icons\n");
            if (NULL != hiconLargeShortcut) DestroyIcon(hiconLargeShortcut);
            if (NULL != hiconSmallShortcut) DestroyIcon(hiconSmallShortcut);
            dwFlags &= ~ GIL_FORSHORTCUT;
        }
    }

    ret = SIC_IconAppend (sSourceFile, dwSourceIndex, hiconSmall, hiconLarge, dwFlags);
    DestroyIcon(hiconLarge);
    DestroyIcon(hiconSmall);
    return ret;
}
static INT SIC_FindEntry(SIC_ENTRY *entry)
{
    return DPA_GetPtr(sic_hdpa, 0) ? DPA_Search(sic_hdpa, entry, 0, SIC_CompareEntries, 0, DPAS_SORTED) : INVALID_INDEX;
}

/*****************************************************************************
 * SIC_GetIconIndex            [internal]
 *
 * Parameters
 *    sSourceFile    [IN]    filename of file containing the icon
 *    index        [IN]    index/resID (negated) in this file
 *
 * NOTES
 *  look in the cache for a proper icon. if not available the icon is taken
 *  from the file and cached
 */
INT SIC_GetIconIndex (LPCWSTR sSourceFile, INT dwSourceIndex, DWORD dwFlags )
{
    SIC_ENTRY sice;
    INT ret, index = INVALID_INDEX;
    WCHAR path[MAX_PATH];
    CIconSizes sizes(sSourceFile, dwSourceIndex);

    TRACE("%s %i\n", debugstr_w(sSourceFile), dwSourceIndex);

    if (!wcscmp(sSourceFile, L"*"))
    {
        if (!(dwFlags & GIL_FORSHORTCUT))
            return dwSourceIndex;
        lstrcpynW(path, sSourceFile, MAX_PATH);
    }
    else
    {
        GetFullPathNameW(sSourceFile, MAX_PATH, path, NULL);
    }
    sice.sSourceFile = path;
    sice.dwSourceIndex = dwSourceIndex;
    sice.dwFlags = dwFlags;

    if (!SIC_Initialize())
        return INVALID_INDEX;

    EnterCriticalSection(&SHELL32_SicCS);
    SIC_SyncTheme();

    index = SIC_FindEntry(&sice);
    while (INVALID_INDEX == index && wcscmp(sSourceFile, L"*") && sizes.Need())
    {
        LeaveCriticalSection(&SHELL32_SicCS);
        sizes.Load();
        EnterCriticalSection(&SHELL32_SicCS);
        SIC_SyncTheme();
        index = SIC_FindEntry(&sice);
    }

    if ( INVALID_INDEX == index )
    {
          s_NewIcon = &sizes;
          ret = SIC_LoadIcon (sSourceFile, dwSourceIndex, dwFlags);
          s_NewIcon = NULL;
    }
    else
    {
      TRACE("-- found\n");
      ret = ((LPSIC_ENTRY)DPA_GetPtr(sic_hdpa, index))->dwListIndex;
    }

    LeaveCriticalSection(&SHELL32_SicCS);
    return ret;
}

/*****************************************************************************
 * SIC_Initialize            [internal]
 */
BOOL SIC_Initialize(void)
{
    HICON hSm = NULL, hLg = NULL;
    INT bpp;
    DWORD ilMask;
    BOOL result = FALSE;

    TRACE("Entered SIC_Initialize\n");

    LONG state = ReadAcquire(&s_IconCacheState);
    if (state == SicEmpty)
        state = InterlockedCompareExchange(&s_IconCacheState, SicInitializing, SicEmpty);
    if (state != SicEmpty)
        return state == SicReady;

    sic_hdpa = DPA_Create(16);
    if (!sic_hdpa)
        goto end;

    ShellSmallIconSize = SIC_GetSmallIconSize();
    ShellLargeIconSize = SIC_GetLargeIconSize();

    bpp = ShellIconBPP = SIC_GetIconBPP(); // Bits Per Pixel
    if (bpp <= 4)
        ilMask = ILC_COLOR4;
    else if (bpp <= 8)
        ilMask = ILC_COLOR8;
    else if (bpp <= 16)
        ilMask = ILC_COLOR16;
    else if (bpp <= 24)
        ilMask = ILC_COLOR24;
    else if (bpp <= 32)
        ilMask = ILC_COLOR32;
    else
        ilMask = ILC_COLOR;

    ilMask |= ILC_MASK;
    ShellIconListFlags = ilMask;

    ShellSmallIconList = ImageList_Create(ShellSmallIconSize, ShellSmallIconSize, ilMask, 100, 100);
    if (!ShellSmallIconList)
    {
        ERR("Failed to create the small icon list.\n");
        goto end;
    }

    ShellBigIconList = ImageList_Create(ShellLargeIconSize, ShellLargeIconSize, ilMask, 100, 100);
    if (!ShellBigIconList)
    {
        ERR("Failed to create the big icon list.\n");
        goto end;
    }

    /* Load the document icon, which is used as the default if an icon isn't found. */
    hSm = (HICON)LoadImageW(shell32_hInstance, MAKEINTRESOURCEW(IDI_SHELL_DOCUMENT),
                            IMAGE_ICON, ShellSmallIconSize, ShellSmallIconSize,
                            LR_SHARED | LR_DEFAULTCOLOR);
    if (!hSm)
    {
        ERR("Failed to load small IDI_SHELL_DOCUMENT icon!\n");
        goto end;
    }

    hLg = (HICON)LoadImageW(shell32_hInstance, MAKEINTRESOURCEW(IDI_SHELL_DOCUMENT),
                            IMAGE_ICON, ShellLargeIconSize, ShellLargeIconSize,
                            LR_SHARED | LR_DEFAULTCOLOR);
    if (!hLg)
    {
        ERR("Failed to load large IDI_SHELL_DOCUMENT icon!\n");
        goto end;
    }

    if(SIC_IconAppend(swShell32Name, IDI_SHELL_DOCUMENT-1, hSm, hLg, 0) == INVALID_INDEX)
    {
        ERR("Failed to add IDI_SHELL_DOCUMENT icon to cache.\n");
        goto end;
    }
    if(SIC_IconAppend(swShell32Name, -IDI_SHELL_DOCUMENT, hSm, hLg, 0) == INVALID_INDEX)
    {
        ERR("Failed to add IDI_SHELL_DOCUMENT icon to cache.\n");
        goto end;
    }

    /* Everything went fine */
    result = TRUE;

end:
    /* The image list keeps a copy of the icons, we must destroy them */
    if(hSm) DestroyIcon(hSm);
    if(hLg) DestroyIcon(hLg);

    /* Clean everything if something went wrong */
    if(!result)
    {
        if(sic_hdpa) DPA_DestroyCallback(sic_hdpa, sic_free, NULL);
        if(ShellSmallIconList) ImageList_Destroy(ShellSmallIconList);
        if(ShellBigIconList) ImageList_Destroy(ShellBigIconList);
        sic_hdpa = NULL;
        ShellSmallIconList = NULL;
        ShellBigIconList = NULL;
    }

    TRACE("hIconSmall=%p hIconBig=%p\n",ShellSmallIconList, ShellBigIconList);

    state = InterlockedCompareExchange(&s_IconCacheState, result ? SicReady : SicEmpty, SicInitializing);
    return state == SicInitializing && result;
}

VOID SIC_ThemeChanged(VOID)
{
    if (ReadAcquire(&s_IconCacheState) != SicReady)
        return;
    EnterCriticalSection(&SHELL32_SicCS);
    SIC_SyncTheme();
    LeaveCriticalSection(&SHELL32_SicCS);
}

/*************************************************************************
 * SIC_Destroy
 *
 * frees the cache
 */
static INT CALLBACK sic_free( LPVOID ptr, LPVOID lparam )
{
    if (((LPSIC_ENTRY)ptr)->hSource)
        DestroyIcon(((LPSIC_ENTRY)ptr)->hSource);
    HeapFree(GetProcessHeap(), 0, ((LPSIC_ENTRY)ptr)->sSourceFile);
    SHFree(ptr);
    return TRUE;
}

void SIC_Destroy(void)
{
    TRACE("\n");

    InterlockedExchange(&s_IconCacheState, SicStopping);
    EnterCriticalSection(&SHELL32_SicCS);

    if (sic_hdpa) DPA_DestroyCallback(sic_hdpa, sic_free, NULL );

    sic_hdpa = NULL;
    ImageList_Destroy(ShellSmallIconList);
    ShellSmallIconList = 0;
    ImageList_Destroy(ShellBigIconList);
    ShellBigIconList = 0;
    if (ShellExtraLargeIconList)
        ImageList_Destroy(ShellExtraLargeIconList);
    ShellExtraLargeIconList = NULL;
    if (ShellJumboIconList)
        ImageList_Destroy(ShellJumboIconList);
    ShellJumboIconList = NULL;
    while (s_ViewIconLists)
    {
        ViewIconList *list = s_ViewIconLists;
        s_ViewIconLists = list->next;
        ImageList_Destroy(list->icons);
        HeapFree(GetProcessHeap(), 0, list);
    }

    LeaveCriticalSection(&SHELL32_SicCS);
    //DeleteCriticalSection(&SHELL32_SicCS); //static
}

/*****************************************************************************
 * SIC_LoadOverlayIcon            [internal]
 *
 * Load a shell overlay icon and return its icon cache index.
 */
static int SIC_LoadOverlayIcon(int icon_idx)
{
    WCHAR buffer[1024];
    LPWSTR iconPath;
    int iconIdx;

    iconPath = swShell32Name;    /* default: load icon from shell32.dll */
    iconIdx = icon_idx;

    if (HLM_GetIconW(icon_idx, buffer, _countof(buffer), &iconIdx))
    {
        iconPath = buffer;
    }
    else
    {
        WARN("Failed to load icon with index %d, using default one\n", icon_idx);
    }

    if (!SIC_Initialize())
        return INVALID_INDEX;

    return SIC_LoadIcon(iconPath, iconIdx, 0);
}

/*************************************************************************
 * Shell_GetImageLists            [SHELL32.71]
 *
 * PARAMETERS
 *  imglist[1|2] [OUT] pointer which receives imagelist handles
 *
 */
BOOL WINAPI Shell_GetImageLists(HIMAGELIST * lpBigList, HIMAGELIST * lpSmallList)
{
    TRACE("(%p,%p)\n",lpBigList,lpSmallList);

    BOOL ready = SIC_Initialize();

    if (lpBigList)
        *lpBigList = ready ? ShellBigIconList : NULL;

    if (lpSmallList)
        *lpSmallList = ready ? ShellSmallIconList : NULL;

    return ready;
}

#include "handlericons.h"

/*************************************************************************
 * PidlToSicIndex            [INTERNAL]
 *
 * PARAMETERS
 *    sh    [IN]    IShellFolder
 *    pidl    [IN]
 *    bBigIcon [IN]
 *    uFlags    [IN]    GIL_*
 *    pIndex    [OUT]    index within the SIC
 *
 */
BOOL PidlToSicIndex (
    IShellFolder * sh,
    LPCITEMIDLIST pidl,
    BOOL bBigIcon,
    UINT uFlags,
    int * pIndex)
{
    CComPtr<IExtractIconW>        ei;
    WCHAR        szIconFile[MAX_PATH];    /* file containing the icon */
    INT        iSourceIndex;        /* index or resID(negated) in this file */
    BOOL        ret = FALSE;
    UINT        dwFlags = 0;
    int        iShortcutDefaultIndex = INVALID_INDEX;

    TRACE("sf=%p pidl=%p %s\n", sh, pidl, bBigIcon?"Big":"Small");

    *pIndex = INVALID_INDEX;

    if (!SIC_Initialize())
        return FALSE;

    if (SUCCEEDED (sh->GetUIObjectOf(0, 1, &pidl, IID_NULL_PPV_ARG(IExtractIconW, &ei))))
    {
      if (ei->GetIconLocation(uFlags &~ GIL_FORSHORTCUT, szIconFile, MAX_PATH, &iSourceIndex, &dwFlags) == S_OK)
      {
        *pIndex = SIC_GetHandlerIconIndex(ei, szIconFile, iSourceIndex, dwFlags, uFlags);
        if (INVALID_INDEX == *pIndex && (dwFlags & GIL_NOTFILENAME) && (dwFlags & GIL_PERINSTANCE) &&
            PathIsExeW(szIconFile))
        {
          *pIndex = SIC_GetIconIndex(swShell32Name, -IDI_SHELL_EXE, uFlags);
        }
        ret = TRUE;
      }
    }

    if (INVALID_INDEX == *pIndex)    /* default icon when failed */
    {
      if (0 == (uFlags & GIL_FORSHORTCUT))
      {
        *pIndex = 0;
      }
      else
      {
        if (INVALID_INDEX == iShortcutDefaultIndex)
        {
          iShortcutDefaultIndex = SIC_GetIconIndex(swShell32Name, 0, GIL_FORSHORTCUT);
        }
        *pIndex = (INVALID_INDEX != iShortcutDefaultIndex ? iShortcutDefaultIndex : 0);
      }
    }

    return ret;

}

/*************************************************************************
 * SHMapPIDLToSystemImageListIndex    [SHELL32.77]
 *
 * PARAMETERS
 *    sh    [IN]        pointer to an instance of IShellFolder
 *    pidl    [IN]
 *    pIndex    [OUT][OPTIONAL]    SIC index for big icon
 *
 */
int WINAPI SHMapPIDLToSystemImageListIndex(
    IShellFolder *sh,
    LPCITEMIDLIST pidl,
    int *pIndex)
{
    int Index;
    UINT uGilFlags = 0;

    TRACE("(SF=%p,pidl=%p,%p)\n",sh,pidl,pIndex);
    pdump(pidl);

    if (SHELL_IsShortcut(pidl))
        uGilFlags |= GIL_FORSHORTCUT;

    if (pIndex)
        if (!PidlToSicIndex ( sh, pidl, 1, uGilFlags, pIndex))
            *pIndex = -1;

    if (!PidlToSicIndex ( sh, pidl, 0, uGilFlags, &Index))
        return -1;

    return Index;
}

/*************************************************************************
 * SHMapIDListToImageListIndexAsync  [SHELL32.148]
 */
EXTERN_C HRESULT WINAPI SHMapIDListToImageListIndexAsync(IShellTaskScheduler *pts, IShellFolder *psf,
                                                LPCITEMIDLIST pidl, UINT flags,
                                                PFNASYNCICONTASKBALLBACK pfn, void *pvData, void *pvHint,
                                                int *piIndex, int *piIndexSel)
{
    FIXME("(%p, %p, %p, 0x%08x, %p, %p, %p, %p, %p)\n",
            pts, psf, pidl, flags, pfn, pvData, pvHint, piIndex, piIndexSel);
    return E_FAIL;
}

/*************************************************************************
 * Shell_GetCachedImageIndex        [SHELL32.72]
 *
 */
INT WINAPI Shell_GetCachedImageIndexA(LPCSTR szPath, INT nIndex, UINT bSimulateDoc)
{
    INT ret, len;
    LPWSTR szTemp;

    WARN("(%s,%08x,%08x) semi-stub.\n",debugstr_a(szPath), nIndex, bSimulateDoc);

    len = MultiByteToWideChar( CP_ACP, 0, szPath, -1, NULL, 0 );
    szTemp = (LPWSTR)HeapAlloc( GetProcessHeap(), 0, len * sizeof(WCHAR) );
    MultiByteToWideChar( CP_ACP, 0, szPath, -1, szTemp, len );

    ret = SIC_GetIconIndex( szTemp, nIndex, 0 );

    HeapFree( GetProcessHeap(), 0, szTemp );

    return ret;
}

EXTERN_C INT WINAPI Shell_GetCachedImageIndexW(LPCWSTR szPath, INT nIndex, UINT bSimulateDoc)
{
    WARN("(%s,%08x,%08x) semi-stub.\n",debugstr_w(szPath), nIndex, bSimulateDoc);

    return SIC_GetIconIndex(szPath, nIndex, 0);
}

EXTERN_C INT WINAPI Shell_GetCachedImageIndexAW(LPCVOID szPath, INT nIndex, BOOL bSimulateDoc)
{    if( SHELL_OsIsUnicode())
      return Shell_GetCachedImageIndexW((LPCWSTR)szPath, nIndex, bSimulateDoc);
    return Shell_GetCachedImageIndexA((LPCSTR)szPath, nIndex, bSimulateDoc);
}

EXTERN_C INT WINAPI Shell_GetCachedImageIndex(LPCWSTR szPath, INT nIndex, UINT bSimulateDoc)
{
    return Shell_GetCachedImageIndexAW(szPath, nIndex, bSimulateDoc);
}

/*************************************************************************
 * ExtractIconExW            [SHELL32.@]
 * RETURNS
 *  0 no icon found (or the file is not valid)
 *  or number of icons extracted
 */
UINT WINAPI ExtractIconExW(LPCWSTR lpszFile, INT nIconIndex, HICON * phiconLarge, HICON * phiconSmall, UINT nIcons)
{
    UINT ret = 0;

    /* get entry point of undocumented function PrivateExtractIconExW() in user32 */
#if defined(__CYGWIN__) || defined (__MINGW32__) || defined(_MSC_VER)
    static UINT (WINAPI*PrivateExtractIconExW)(LPCWSTR,int,HICON*,HICON*,UINT) = NULL;

    if (!PrivateExtractIconExW) {
        HMODULE hUser32 = GetModuleHandleA("user32");
        PrivateExtractIconExW = (UINT(WINAPI*)(LPCWSTR,int,HICON*,HICON*,UINT)) GetProcAddress(hUser32, "PrivateExtractIconExW");

        if (!PrivateExtractIconExW)
        return ret;
    }
#endif

    TRACE("%s %i %p %p %i\n", debugstr_w(lpszFile), nIconIndex, phiconLarge, phiconSmall, nIcons);
    ret = PrivateExtractIconExW(lpszFile, nIconIndex, phiconLarge, phiconSmall, nIcons);

    /* PrivateExtractIconExW() may return -1 if the provided file is not a valid PE image file or the said
     * file couldn't be found. The behaviour is correct although ExtractIconExW() only returns the successfully
     * extracted icons from a file. In such scenario, simply return 0.
    */
    if (ret == 0xFFFFFFFF)
    {
        WARN("Invalid file or couldn't be found - %s\n", debugstr_w(lpszFile));
        ret = 0;
    }

    return ret;
}

/*************************************************************************
 * ExtractIconExA            [SHELL32.@]
 */
UINT WINAPI ExtractIconExA(LPCSTR lpszFile, INT nIconIndex, HICON * phiconLarge, HICON * phiconSmall, UINT nIcons)
{
    UINT ret = 0;
    INT len = MultiByteToWideChar(CP_ACP, 0, lpszFile, -1, NULL, 0);
    LPWSTR lpwstrFile = (LPWSTR)HeapAlloc(GetProcessHeap(), 0, len * sizeof(WCHAR));

    TRACE("%s %i %p %p %i\n", lpszFile, nIconIndex, phiconLarge, phiconSmall, nIcons);

    if (lpwstrFile)
    {
        MultiByteToWideChar(CP_ACP, 0, lpszFile, -1, lpwstrFile, len);
        ret = ExtractIconExW(lpwstrFile, nIconIndex, phiconLarge, phiconSmall, nIcons);
        HeapFree(GetProcessHeap(), 0, lpwstrFile);
    }
    return ret;
}

/*************************************************************************
 *                ExtractAssociatedIconA (SHELL32.@)
 *
 * Return icon for given file (either from file itself or from associated
 * executable) and patch parameters if needed.
 */
HICON WINAPI ExtractAssociatedIconA(HINSTANCE hInst, LPSTR lpIconPath, LPWORD lpiIcon)
{
    HICON hIcon = NULL;
    INT len = MultiByteToWideChar(CP_ACP, 0, lpIconPath, -1, NULL, 0);
    /* Note that we need to allocate MAX_PATH, since we are supposed to fill
     * the correct executable if there is no icon in lpIconPath directly.
     * lpIconPath itself is supposed to be large enough, so make sure lpIconPathW
     * is large enough too. Yes, I am puking too.
     */
    LPWSTR lpIconPathW = (LPWSTR)HeapAlloc(GetProcessHeap(), 0, MAX_PATH * sizeof(WCHAR));

    TRACE("%p %s %p\n", hInst, debugstr_a(lpIconPath), lpiIcon);

    if (lpIconPathW)
    {
        MultiByteToWideChar(CP_ACP, 0, lpIconPath, -1, lpIconPathW, len);
        hIcon = ExtractAssociatedIconW(hInst, lpIconPathW, lpiIcon);
        WideCharToMultiByte(CP_ACP, 0, lpIconPathW, -1, lpIconPath, MAX_PATH , NULL, NULL);
        HeapFree(GetProcessHeap(), 0, lpIconPathW);
    }
    return hIcon;
}

/*************************************************************************
 *                ExtractAssociatedIconW (SHELL32.@)
 *
 * Return icon for given file (either from file itself or from associated
 * executable) and patch parameters if needed.
 */
HICON WINAPI ExtractAssociatedIconW(HINSTANCE hInst, LPWSTR lpIconPath, LPWORD lpiIcon)
{
    HICON hIcon = NULL;
    WORD wDummyIcon = 0;

    TRACE("%p %s %p\n", hInst, debugstr_w(lpIconPath), lpiIcon);

    if(lpiIcon == NULL)
        lpiIcon = &wDummyIcon;

    if (!*lpIconPath)
        return LoadIconW(shell32_hInstance, MAKEINTRESOURCEW(IDI_SHELL_DOCUMENT));

    hIcon = ExtractIconW(hInst, lpIconPath, *lpiIcon);

    if( hIcon < (HICON)2 )
    { if( hIcon == (HICON)1 ) /* no icons found in given file */
      { WCHAR tempPath[MAX_PATH];
        HINSTANCE uRet = FindExecutableW(lpIconPath,NULL,tempPath);

        if( uRet > (HINSTANCE)32 && tempPath[0] )
        { wcscpy(lpIconPath,tempPath);
          hIcon = ExtractIconW(hInst, lpIconPath, *lpiIcon);
          if( hIcon > (HICON)2 )
            return hIcon;
        }
      }

      if( hIcon == (HICON)1 )
        *lpiIcon = IDI_SHELL_EXE;   /* MSDOS icon - we found .exe but no icons in it */
      else
        *lpiIcon = IDI_SHELL_DOCUMENT;   /* generic icon - found nothing */

      if (GetModuleFileNameW(shell32_hInstance, lpIconPath, MAX_PATH))
        hIcon = LoadIconW(shell32_hInstance, MAKEINTRESOURCEW(*lpiIcon));
    }
    return hIcon;
}

/*************************************************************************
 *                ExtractAssociatedIconExW (SHELL32.@)
 *
 * Return icon for given file (either from file itself or from associated
 * executable) and patch parameters if needed.
 */
EXTERN_C HICON WINAPI ExtractAssociatedIconExW(HINSTANCE hInst, LPWSTR lpIconPath, LPWORD lpiIconIdx, LPWORD lpiIconId)
{
  FIXME("%p %s %p %p): stub\n", hInst, debugstr_w(lpIconPath), lpiIconIdx, lpiIconId);
  return 0;
}

/*************************************************************************
 *                ExtractAssociatedIconExA (SHELL32.@)
 *
 * Return icon for given file (either from file itself or from associated
 * executable) and patch parameters if needed.
 */
EXTERN_C HICON WINAPI ExtractAssociatedIconExA(HINSTANCE hInst, LPSTR lpIconPath, LPWORD lpiIconIdx, LPWORD lpiIconId)
{
  HICON ret;
  INT len = MultiByteToWideChar( CP_ACP, 0, lpIconPath, -1, NULL, 0 );
  LPWSTR lpwstrFile = (LPWSTR)HeapAlloc( GetProcessHeap(), 0, len * sizeof(WCHAR) );

  TRACE("%p %s %p %p)\n", hInst, lpIconPath, lpiIconIdx, lpiIconId);

  MultiByteToWideChar( CP_ACP, 0, lpIconPath, -1, lpwstrFile, len );
  ret = ExtractAssociatedIconExW(hInst, lpwstrFile, lpiIconIdx, lpiIconId);
  HeapFree(GetProcessHeap(), 0, lpwstrFile);
  return ret;
}


static BOOL SIC_GetIconPixels(HICON hIcon, INT cx, PULONG pPixels)
{
    ICONINFO info;
    BITMAP bm;
    BITMAPINFO bmi;
    HDC hdc;
    BOOL bOk = FALSE;
    INT i, cPixels = cx * cx;

    if (!GetIconInfo(hIcon, &info))
        return FALSE;

    ZeroMemory(&bmi, sizeof(bmi));
    bmi.bmiHeader.biSize = sizeof(bmi.bmiHeader);
    bmi.bmiHeader.biWidth = cx;
    bmi.bmiHeader.biHeight = -cx;
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;

    hdc = CreateCompatibleDC(NULL);
    /* FIXME: monochrome icons (no color bitmap) cannot be composed */
    if (hdc && info.hbmColor && GetObjectW(info.hbmColor, sizeof(bm), &bm) &&
        bm.bmWidth == cx && bm.bmHeight == cx &&
        GetDIBits(hdc, info.hbmColor, 0, cx, pPixels, &bmi, DIB_RGB_COLORS) == cx)
    {
        bOk = TRUE;
        for (i = 0; i < cPixels && !(pPixels[i] & 0xFF000000); ++i)
            ;
        if (i == cPixels)
        {
            PULONG pMask = (PULONG)HeapAlloc(GetProcessHeap(), 0, cPixels * sizeof(ULONG));

            bOk = pMask && GetDIBits(hdc, info.hbmMask, 0, cx, pMask, &bmi, DIB_RGB_COLORS) == cx;
            for (i = 0; bOk && i < cPixels; ++i)
            {
                if (!(pMask[i] & 0x00FFFFFF))
                    pPixels[i] |= 0xFF000000;
            }
            if (pMask)
                HeapFree(GetProcessHeap(), 0, pMask);
        }
    }

    if (hdc)
        DeleteDC(hdc);
    if (info.hbmColor)
        DeleteObject(info.hbmColor);
    DeleteObject(info.hbmMask);
    return bOk;
}

static HICON SIC_CreateIconFromPixels(INT cx, const ULONG *pPixels)
{
    ICONINFO info = { TRUE, 0, 0, NULL, NULL };
    BITMAPINFO bmi;
    PVOID pBits = NULL;
    PBYTE pMaskBits;
    HICON hIcon = NULL;
    INT x, y, cbMaskRow = ((cx + 15) / 16) * 2;

    ZeroMemory(&bmi, sizeof(bmi));
    bmi.bmiHeader.biSize = sizeof(bmi.bmiHeader);
    bmi.bmiHeader.biWidth = cx;
    bmi.bmiHeader.biHeight = -cx;
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;

    pMaskBits = (PBYTE)HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, cbMaskRow * cx);
    if (!pMaskBits)
        return NULL;
    for (y = 0; y < cx; ++y)
    {
        for (x = 0; x < cx; ++x)
        {
            if (!(pPixels[y * cx + x] & 0xFF000000))
                pMaskBits[y * cbMaskRow + x / 8] |= 0x80 >> (x % 8);
        }
    }

    info.hbmColor = CreateDIBSection(NULL, &bmi, DIB_RGB_COLORS, &pBits, NULL, 0);
    info.hbmMask = CreateBitmap(cx, cx, 1, 1, pMaskBits);
    if (info.hbmColor && info.hbmMask && pBits)
    {
        CopyMemory(pBits, pPixels, cx * cx * sizeof(ULONG));
        hIcon = CreateIconIndirect(&info);
    }

    if (info.hbmColor)
        DeleteObject(info.hbmColor);
    if (info.hbmMask)
        DeleteObject(info.hbmMask);
    HeapFree(GetProcessHeap(), 0, pMaskBits);
    return hIcon;
}

static VOID SIC_BlendPixels(PULONG pDest, INT cxDest, const ULONG *pSrc, INT cxSrc, INT x0, INT y0)
{
    INT x, y, c;

    for (y = 0; y < cxSrc; ++y)
    {
        for (x = 0; x < cxSrc; ++x)
        {
            ULONG src = pSrc[y * cxSrc + x], dst = pDest[(y0 + y) * cxDest + x0 + x], out = 0;
            ULONG sa = src >> 24, da = dst >> 24, oa = sa + da * (255 - sa) / 255;

            if (!sa)
                continue;
            for (c = 0; oa && c < 24; c += 8)
            {
                ULONG sc = (src >> c) & 0xFF, dc = (dst >> c) & 0xFF;
                out |= ((sc * sa + dc * da * (255 - sa) / 255) / oa) << c;
            }
            pDest[(y0 + y) * cxDest + x0 + x] = out | (oa << 24);
        }
    }
}

static HICON SIC_GetDocumentIcon(INT cx)
{
    BOOL ready = SIC_Initialize();
    if (ready && cx == ShellLargeIconSize && ShellBigIconList)
        return ImageList_GetIcon(ShellBigIconList, 0, ILD_TRANSPARENT);
    if (ready && cx == ShellSmallIconSize && ShellSmallIconList)
        return ImageList_GetIcon(ShellSmallIconList, 0, ILD_TRANSPARENT);
    return (HICON)LoadImageW(shell32_hInstance, MAKEINTRESOURCEW(IDI_SHELL_DOCUMENT), IMAGE_ICON, cx, cx, 0);
}

/* GIL_SIMULATEDOC draws the half-size icon centered on the document icon of the system image list */
static HRESULT SIC_SimulateDocIcon(LPCWSTR pszIconFile, INT iIndex, INT cx, HICON *phIcon)
{
    HICON hOverlay = NULL, hDocument;
    PULONG pDocument, pOverlay;
    INT cxOverlay = cx / 2;
    UINT ret;
    HRESULT hr = E_FAIL;

    *phIcon = NULL;
    if (cxOverlay <= 0)
        return E_FAIL;

    ret = PrivateExtractIconsW(pszIconFile, iIndex, cxOverlay, cxOverlay, &hOverlay, NULL, 1, LR_DEFAULTCOLOR);
    if (ret == 0xFFFFFFFF)
        return E_FAIL;
    if (!ret || !hOverlay)
        return S_FALSE;

    hDocument = SIC_GetDocumentIcon(cx);
    pDocument = (PULONG)HeapAlloc(GetProcessHeap(), 0, cx * cx * sizeof(ULONG));
    pOverlay = (PULONG)HeapAlloc(GetProcessHeap(), 0, cxOverlay * cxOverlay * sizeof(ULONG));
    if (hDocument && pDocument && pOverlay &&
        SIC_GetIconPixels(hDocument, cx, pDocument) &&
        SIC_GetIconPixels(hOverlay, cxOverlay, pOverlay))
    {
        SIC_BlendPixels(pDocument, cx, pOverlay, cxOverlay, (cx - cxOverlay) / 2, (cx - cxOverlay) / 2);
        *phIcon = SIC_CreateIconFromPixels(cx, pDocument);
        if (*phIcon)
            hr = S_OK;
    }

    if (pOverlay)
        HeapFree(GetProcessHeap(), 0, pOverlay);
    if (pDocument)
        HeapFree(GetProcessHeap(), 0, pDocument);
    if (hDocument)
        DestroyIcon(hDocument);
    DestroyIcon(hOverlay);
    return hr;
}

static HRESULT SIC_ExtractSimulatedDocIcons(LPCWSTR pszIconFile, INT iIndex, HICON *phiconLarge,
                                            HICON *phiconSmall, UINT nIconSize)
{
    HICON hLarge = NULL, hSmall = NULL;
    HRESULT hr = S_OK;

    if (phiconLarge)
        hr = SIC_SimulateDocIcon(pszIconFile, iIndex, LOWORD(nIconSize), &hLarge);
    if (hr == S_OK && phiconSmall)
        hr = SIC_SimulateDocIcon(pszIconFile, iIndex, HIWORD(nIconSize), &hSmall);
    if (hr != S_OK)
    {
        if (hLarge)
            DestroyIcon(hLarge);
        return hr;
    }

    if (phiconLarge)
        *phiconLarge = hLarge;
    if (phiconSmall)
        *phiconSmall = hSmall;
    return S_OK;
}

/****************************************************************************
 * SHDefExtractIconW        [SHELL32.@]
 */
HRESULT WINAPI SHDefExtractIconW(LPCWSTR pszIconFile, int iIndex, UINT uFlags,
                                 HICON* phiconLarge, HICON* phiconSmall, UINT nIconSize)
{
    UINT ret;
    HICON hIcons[2];
    WARN("%s %d 0x%08x %p %p %d, semi-stub\n", debugstr_w(pszIconFile), iIndex, uFlags, phiconLarge, phiconSmall, nIconSize);

    if (!nIconSize)
        nIconSize = MAKELONG(GetSystemMetrics(SM_CXICON), GetSystemMetrics(SM_CXSMICON));

    if (uFlags & GIL_SIMULATEDOC)
        return SIC_ExtractSimulatedDocIcons(pszIconFile, iIndex, phiconLarge, phiconSmall, nIconSize);

    ret = PrivateExtractIconsW(pszIconFile, iIndex, nIconSize, nIconSize, hIcons, NULL, 2, LR_DEFAULTCOLOR);
    /* FIXME: deal with uFlags parameter which contains GIL_ flags */
    if (ret == 0xFFFFFFFF)
      return E_FAIL;
    if (ret > 0) {
      if (phiconLarge)
        *phiconLarge = hIcons[0];
      else
        DestroyIcon(hIcons[0]);
      if (phiconSmall)
        *phiconSmall = hIcons[1];
      else
        DestroyIcon(hIcons[1]);
      return S_OK;
    }
    return S_FALSE;
}

/****************************************************************************
 * SHDefExtractIconA        [SHELL32.@]
 */
HRESULT WINAPI SHDefExtractIconA(LPCSTR pszIconFile, int iIndex, UINT uFlags,
                                 HICON* phiconLarge, HICON* phiconSmall, UINT nIconSize)
{
  HRESULT ret;
  INT len = MultiByteToWideChar(CP_ACP, 0, pszIconFile, -1, NULL, 0);
  LPWSTR lpwstrFile = (LPWSTR)HeapAlloc(GetProcessHeap(), 0, len * sizeof(WCHAR));

  TRACE("%s %d 0x%08x %p %p %d\n", pszIconFile, iIndex, uFlags, phiconLarge, phiconSmall, nIconSize);

  MultiByteToWideChar(CP_ACP, 0, pszIconFile, -1, lpwstrFile, len);
  ret = SHDefExtractIconW(lpwstrFile, iIndex, uFlags, phiconLarge, phiconSmall, nIconSize);
  HeapFree(GetProcessHeap(), 0, lpwstrFile);
  return ret;
}

/****************************************************************************
 * SHGetIconOverlayIndexA    [SHELL32.@]
 *
 * Returns the index of the overlay icon in the system image list.
 */
EXTERN_C INT WINAPI SHGetIconOverlayIndexA(LPCSTR pszIconPath, INT iIconIndex)
{
  WCHAR szPath[MAX_PATH];

  if (!pszIconPath)
    return SHGetIconOverlayIndexW(NULL, iIconIndex);
  if (!MultiByteToWideChar(CP_ACP, 0, pszIconPath, -1, szPath, _countof(szPath)))
    return -1;
  return SHGetIconOverlayIndexW(szPath, iIconIndex);
}

/****************************************************************************
 * SHGetIconOverlayIndexW    [SHELL32.@]
 *
 * Returns the index of the overlay icon in the system image list.
 */
#define SIC_MAX_OVERLAYS 15
#define SIC_FIRST_FILE_OVERLAY 5

/* Slot - 1 of each overlay; Windows 11 keeps the shell's own overlays in slots 1 to 4 */
static INT s_OverlayImages[SIC_MAX_OVERLAYS];
static INT s_OverlayIcons[SIC_MAX_OVERLAYS];
static WCHAR s_OverlayFiles[SIC_MAX_OVERLAYS][MAX_PATH];
static BOOL s_OverlayUsed[SIC_MAX_OVERLAYS];

static INT SIC_FindOverlay(LPCWSTR pszIconPath, INT iIconIndex)
{
    for (UINT i = SIC_FIRST_FILE_OVERLAY - 1; i < SIC_MAX_OVERLAYS; i++)
    {
        if (s_OverlayUsed[i] && s_OverlayIcons[i] == iIconIndex && !_wcsicmp(s_OverlayFiles[i], pszIconPath))
            return i + 1;
    }
    return -1;
}

static BOOL SIC_SetOverlayImage(INT iImage, UINT slot)
{
    ASSERT(slot >= 1 && slot <= SIC_MAX_OVERLAYS);
    if (!ImageList_SetOverlayImage(ShellSmallIconList, iImage, slot) ||
        !ImageList_SetOverlayImage(ShellBigIconList, iImage, slot) ||
        (ShellExtraLargeIconList && !ImageList_SetOverlayImage(ShellExtraLargeIconList, iImage, slot)) ||
        (ShellJumboIconList && !ImageList_SetOverlayImage(ShellJumboIconList, iImage, slot)))
    {
        return FALSE;
    }
    for (ViewIconList *list = s_ViewIconLists; list; list = list->next)
    {
        if (!ImageList_SetOverlayImage(list->icons, iImage, slot))
            return FALSE;
    }
    return TRUE;
}

INT SIC_GetOverlayImage(INT iSlot)
{
    INT image = -1;

    EnterCriticalSection(&SHELL32_SicCS);
    if (iSlot >= 1 && iSlot <= SIC_MAX_OVERLAYS && s_OverlayUsed[iSlot - 1])
        image = s_OverlayImages[iSlot - 1];
    LeaveCriticalSection(&SHELL32_SicCS);
    return image;
}

EXTERN_C INT WINAPI SHGetIconOverlayIndexW(LPCWSTR pszIconPath, INT iIconIndex)
{
    INT iShellIcon = -1, iImage, slot = -1;
    UINT i;

    TRACE("%s, %d\n", debugstr_w(pszIconPath), iIconIndex);

    if (!pszIconPath)
    {
        switch (iIconIndex)
        {
            case (INT)IDO_SHGIOI_SHARE:
                slot = 1;
                iShellIcon = IDI_SHELL_SHARE - 1;
                break;
            case (INT)IDO_SHGIOI_LINK:
                slot = 2;
                iShellIcon = IDI_SHELL_SHORTCUT - 1;
                break;
            /* TODO: shell32 has no overlay image for IDO_SHGIOI_DEFAULT and IDO_SHGIOI_SLOWFILE */
            case (INT)IDO_SHGIOI_DEFAULT:
                return 3;
            case (INT)IDO_SHGIOI_SLOWFILE:
                return 4;
            default:
                return -1;
        }
    }

    if (!SIC_Initialize())
        return -1;

    EnterCriticalSection(&SHELL32_SicCS);
    if (pszIconPath)
        slot = SIC_FindOverlay(pszIconPath, iIconIndex);
    else if (!s_OverlayUsed[slot - 1])
        slot = -slot;
    LeaveCriticalSection(&SHELL32_SicCS);
    if (slot > 0)
        return slot;

    iImage = pszIconPath ? SIC_GetIconIndex(pszIconPath, iIconIndex, 0) : SIC_LoadOverlayIcon(iShellIcon);
    if (iImage < 0)
        return -1;

    EnterCriticalSection(&SHELL32_SicCS);
    if (pszIconPath && (slot = SIC_FindOverlay(pszIconPath, iIconIndex)) < 0)
    {
        for (i = SIC_FIRST_FILE_OVERLAY - 1; i < SIC_MAX_OVERLAYS && s_OverlayUsed[i]; i++)
            ;
        if (i < SIC_MAX_OVERLAYS && SIC_SetOverlayImage(iImage, i + 1))
        {
            s_OverlayImages[i] = iImage;
            s_OverlayIcons[i] = iIconIndex;
            StringCchCopyW(s_OverlayFiles[i], MAX_PATH, pszIconPath);
            s_OverlayUsed[i] = TRUE;
            slot = i + 1;
        }
    }
    else if (!pszIconPath)
    {
        slot = -slot;
        if (!s_OverlayUsed[slot - 1])
        {
            if (SIC_SetOverlayImage(iImage, slot))
            {
                s_OverlayImages[slot - 1] = iImage;
                s_OverlayUsed[slot - 1] = TRUE;
            }
            else
            {
                slot = -1;
            }
        }
    }
    LeaveCriticalSection(&SHELL32_SicCS);
    return slot;
}

static HIMAGELIST
SIC_CreateSizedList(
    _In_ INT cx)
{
    INT Count = ImageList_GetImageCount(ShellSmallIconList);
    LPSIC_ENTRY *Entries;
    HIMAGELIST hList;
    INT i;

    hList = ImageList_Create(cx, cx, ShellIconListFlags, max(Count, 1), 0x20);
    if (!hList)
        return NULL;
    Entries = (LPSIC_ENTRY *)HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, max(Count, 1) * sizeof(*Entries));
    if (!Entries)
    {
        ImageList_Destroy(hList);
        return NULL;
    }
    for (i = 0; i < DPA_GetPtrCount(sic_hdpa); i++)
    {
        LPSIC_ENTRY Entry = (LPSIC_ENTRY)DPA_FastGetPtr(sic_hdpa, i);

        if ((INT)Entry->dwListIndex < Count)
            Entries[Entry->dwListIndex] = Entry;
    }
    for (i = 0; i < Count; i++)
    {
        HICON hIcon = NULL;
        INT index;

        if (Entries[i])
            hIcon = SIC_LoadSizedIcon(Entries[i]->sSourceFile, (INT)Entries[i]->dwSourceIndex, Entries[i]->dwFlags, hList);
        if (!hIcon)
            hIcon = ImageList_GetIcon(ShellBigIconList, i, ILD_TRANSPARENT);
        index = hIcon ? ImageList_AddIcon(hList, hIcon) : -1;
        if (hIcon)
            DestroyIcon(hIcon);
        if (index != i)
        {
            ERR("Failed to build the %dx%d system image list at index %d\n", cx, cx, i);
            ImageList_Destroy(hList);
            hList = NULL;
            break;
        }
    }
    HeapFree(GetProcessHeap(), 0, Entries);
    for (i = 0; hList && i < SIC_MAX_OVERLAYS; i++)
    {
        if (s_OverlayUsed[i])
            ImageList_SetOverlayImage(hList, s_OverlayImages[i], i + 1);
    }
    return hList;
}

EXTERN_C HIMAGELIST
SIC_AcquireViewImageList(INT size)
{
    if (!SIC_Initialize())
        return NULL;

    EnterCriticalSection(&SHELL32_SicCS);
    HIMAGELIST icons = NULL;
    ViewIconList *list = s_ViewIconLists;
    while (list && (list->size != size || list->base))
        list = list->next;
    if (list)
    {
        ++list->users;
        icons = list->icons;
    }
    else if (ShellSmallIconList && ShellBigIconList)
    {
        list = static_cast<ViewIconList *>(HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*list)));
        if (list)
        {
            icons = SIC_CreateSizedList(size);
            if (icons)
            {
                list->size = size;
                list->icons = icons;
                list->users = 1;
                list->next = s_ViewIconLists;
                s_ViewIconLists = list;
            }
            else
            {
                HeapFree(GetProcessHeap(), 0, list);
            }
        }
    }
    LeaveCriticalSection(&SHELL32_SicCS);
    return icons;
}

EXTERN_C HIMAGELIST
SIC_AcquirePaddedViewImageList(INT width, INT height, INT x, INT y, INT size)
{
    HIMAGELIST icons = NULL, base;
    ViewIconList *list;

    if (width < size + x || height < size + y || !(base = SIC_AcquireViewImageList(size)))
        return NULL;
    EnterCriticalSection(&SHELL32_SicCS);
    for (list = s_ViewIconLists; list; list = list->next)
    {
        if (list->base == base && list->width == width && list->height == height && list->x == x && list->y == y)
            break;
    }
    if (list)
    {
        ++list->users;
        icons = list->icons;
    }
    else if ((list = static_cast<ViewIconList *>(HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*list)))))
    {
        INT count = ImageList_GetImageCount(base);

        list->size = size;
        list->width = width;
        list->height = height;
        list->x = x;
        list->y = y;
        list->base = base;
        list->users = 1;
        list->icons = ImageList_Create(width, height, ILC_COLOR32, max(count, 1), 0x20);
        for (INT i = 0; list->icons && i < count; i++)
        {
            if (SIC_PutPaddedIcon(list, i, FALSE) != i)
            {
                ImageList_Destroy(list->icons);
                list->icons = NULL;
            }
        }
        for (INT i = 0; list->icons && i < SIC_MAX_OVERLAYS; i++)
        {
            if (s_OverlayUsed[i])
                ImageList_SetOverlayImage(list->icons, s_OverlayImages[i], i + 1);
        }
        if (list->icons)
        {
            icons = list->icons;
            list->next = s_ViewIconLists;
            s_ViewIconLists = list;
        }
        else
        {
            HeapFree(GetProcessHeap(), 0, list);
        }
    }
    LeaveCriticalSection(&SHELL32_SicCS);
    if (!icons)
        SIC_ReleaseViewImageList(base);
    else if (list && list->users > 1)
        SIC_ReleaseViewImageList(base);
    return icons;
}

EXTERN_C void
SIC_ReleaseViewImageList(HIMAGELIST icons)
{
    HIMAGELIST base = NULL;

    EnterCriticalSection(&SHELL32_SicCS);
    ViewIconList **link = &s_ViewIconLists;
    while (*link && (*link)->icons != icons)
        link = &(*link)->next;
    if (*link && !--(*link)->users)
    {
        ViewIconList *list = *link;
        *link = list->next;
        base = list->base;
        ImageList_Destroy(list->icons);
        HeapFree(GetProcessHeap(), 0, list);
    }
    LeaveCriticalSection(&SHELL32_SicCS);
    if (base)
        SIC_ReleaseViewImageList(base);
}

EXTERN_C HIMAGELIST
SIC_GetImageList(
    _In_ INT iImageList)
{
    HIMAGELIST *phList, hList;

    if (!SIC_Initialize())
        return NULL;

    switch (iImageList)
    {
        case SHIL_LARGE:
            return ShellBigIconList;
        case SHIL_SMALL:
        case SHIL_SYSSMALL:
            return ShellSmallIconList;
        case SHIL_EXTRALARGE:
            phList = &ShellExtraLargeIconList;
            break;
        case SHIL_JUMBO:
            phList = &ShellJumboIconList;
            break;
        default:
            return NULL;
    }

    EnterCriticalSection(&SHELL32_SicCS);
    if (!*phList && sic_hdpa && ShellSmallIconList && ShellBigIconList)
        *phList = SIC_CreateSizedList(iImageList == SHIL_JUMBO ? 256 : GetSystemMetrics(SM_CXICON) * 3 / 2);
    hList = *phList;
    LeaveCriticalSection(&SHELL32_SicCS);
    return hList;
}
