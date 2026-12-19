#include "precomp.h"
#include <shellframe.h>
#include <winver.h>
#include <math.h>

typedef struct _LANGCODEPAGE
{
    WORD wLanguage;
    WORD wCodePage;
} LANGCODEPAGE, *PLANGCODEPAGE;

HRESULT
IsSameObject(IN IUnknown *punk1, IN IUnknown *punk2)
{
    HRESULT hRet;

    hRet = punk1->QueryInterface(IID_PPV_ARG(IUnknown, &punk1));
    if (!SUCCEEDED(hRet))
        return hRet;

    hRet = punk2->QueryInterface(IID_PPV_ARG(IUnknown, &punk2));

    punk1->Release();

    if (!SUCCEEDED(hRet))
        return hRet;

    punk2->Release();

    /* We're dealing with the same object if the IUnknown pointers are equal */
    return (punk1 == punk2) ? S_OK : S_FALSE;
}

HMENU
LoadPopupMenu(IN HINSTANCE hInstance,
              IN LPCWSTR lpMenuName)
{
    HMENU hMenu, hSubMenu = NULL;

    hMenu = LoadMenuW(hInstance, lpMenuName);
    if (hMenu != NULL)
    {
        hSubMenu = GetSubMenu(hMenu, 0);
        if ((hSubMenu != NULL) &&
            !RemoveMenu(hMenu, 0, MF_BYPOSITION))
        {
            hSubMenu = NULL;
        }

        DestroyMenu(hMenu);
    }

    return hSubMenu;
}

HMENU
FindSubMenu(IN HMENU hMenu,
            IN UINT uItem,
            IN BOOL fByPosition)
{
    MENUITEMINFOW mii;

    mii.cbSize = sizeof(mii);
    mii.fMask = MIIM_SUBMENU;

    if (GetMenuItemInfoW(hMenu, uItem, fByPosition, &mii))
    {
        return mii.hSubMenu;
    }

    return NULL;
}

BOOL
GetCurrentLoggedOnUserName(OUT LPWSTR szBuffer,
                           IN DWORD dwBufferSize)
{
    DWORD dwType;
    DWORD dwSize;

    /* Query the user name from the registry */
    dwSize = (dwBufferSize * sizeof(WCHAR)) - 1;
    if (RegQueryValueExW(hkExplorer,
                         L"Logon User Name",
                         0,
                         &dwType,
                         (LPBYTE)szBuffer,
                         &dwSize) == ERROR_SUCCESS &&
        (dwSize / sizeof(WCHAR)) > 1 &&
        szBuffer[0] != L'\0')
    {
        szBuffer[dwSize / sizeof(WCHAR)] = L'\0';
        return TRUE;
    }

    /* Fall back to GetUserName() */
    dwSize = dwBufferSize;
    if (!GetUserNameW(szBuffer, &dwSize))
    {
        szBuffer[0] = L'\0';
        return FALSE;
    }

    return TRUE;
}

BOOL
FormatMenuString(IN HMENU hMenu,
                 IN UINT uPosition,
                 IN UINT uFlags,
                 ...)
{
    va_list vl;
    MENUITEMINFOW mii;
    WCHAR szBuf[128];
    WCHAR szBufFmt[128];

    /* Find the menu item and read the formatting string */
    mii.cbSize = sizeof(mii);
    mii.fMask = MIIM_STRING;
    mii.dwTypeData = szBufFmt;
    mii.cch = _countof(szBufFmt);
    if (GetMenuItemInfoW(hMenu, uPosition, uFlags, &mii))
    {
        /* Format the string */
        va_start(vl, uFlags);
        _vsntprintf(szBuf,
                    _countof(szBuf) - 1,
                    szBufFmt,
                    vl);
        va_end(vl);
        szBuf[_countof(szBuf) - 1] = L'\0';

        /* Update the menu item */
        mii.dwTypeData = szBuf;
        if (SetMenuItemInfo(hMenu, uPosition, uFlags, &mii))
        {
            return TRUE;
        }
    }

    return FALSE;
}

BOOL GetRegBool(IN LPCWSTR pszSubKey, IN LPCWSTR pszValueName, IN BOOL bDefaultValue)
{
    return SHRegGetBoolUSValueW(pszSubKey, pszValueName, FALSE, bDefaultValue);
}

BOOL SetRegDword(IN LPCWSTR pszSubKey, IN LPCWSTR pszValueName, IN DWORD dwValue)
{
    return (SHRegSetUSValueW(pszSubKey, pszValueName, REG_DWORD, &dwValue,
                             sizeof(dwValue), SHREGSET_FORCE_HKCU) == ERROR_SUCCESS);
}

#define REGKEY_ADVANCED L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\Advanced"

BOOL GetAdvancedBool(IN LPCWSTR pszValueName, IN BOOL bDefaultValue)
{
    return GetRegBool(REGKEY_ADVANCED, pszValueName, bDefaultValue);
}

BOOL SetAdvancedDword(IN LPCWSTR pszValueName, IN DWORD dwValue)
{
    return SetRegDword(REGKEY_ADVANCED, pszValueName, dwValue);
}

BOOL
GetVersionInfoString(IN LPCWSTR szFileName,
                     IN LPCWSTR szVersionInfo,
                     OUT LPWSTR szBuffer,
                     IN UINT cbBufLen)
{
    LPVOID lpData = NULL;
    WCHAR szSubBlock[128];
    WCHAR *lpszLocalBuf = NULL;
    LANGID UserLangId;
    PLANGCODEPAGE lpTranslate = NULL;
    DWORD dwLen;
    DWORD dwHandle;
    UINT cbTranslate;
    UINT cbLen;
    BOOL bRet = FALSE;
    UINT i;

    dwLen = GetFileVersionInfoSizeW(szFileName, &dwHandle);

    if (dwLen > 0)
    {
        lpData = HeapAlloc(hProcessHeap, 0, dwLen);

        if (lpData != NULL)
        {
            if (GetFileVersionInfoW(szFileName,
                                    0,
                                    dwLen,
                                    lpData) != 0)
            {
                UserLangId = GetUserDefaultLangID();

                VerQueryValueW(lpData,
                               L"\\VarFileInfo\\Translation",
                               (LPVOID*)&lpTranslate,
                               &cbTranslate);

                for (i = 0; i < cbTranslate / sizeof(LANGCODEPAGE); i++)
                {
                    /* If the bottom eight bits of the language id's
                    match, use this version information (since this
                    means that the version information and the users
                    default language are the same). */
                    if (LOBYTE(lpTranslate[i].wLanguage) == LOBYTE(UserLangId))
                    {
                        wnsprintf(szSubBlock,
                                  _countof(szSubBlock),
                                  L"\\StringFileInfo\\%04X%04X\\%s",
                                  lpTranslate[i].wLanguage,
                                  lpTranslate[i].wCodePage,
                                  szVersionInfo);

                        if (VerQueryValueW(lpData,
                                           szSubBlock,
                                           (LPVOID*)&lpszLocalBuf,
                                           &cbLen) != 0)
                        {
                            wcsncpy(szBuffer, lpszLocalBuf, cbBufLen / sizeof(*szBuffer));

                            bRet = TRUE;
                            break;
                        }
                    }
                }
            }

            HeapFree(hProcessHeap, 0, lpData);
            lpData = NULL;
        }
    }

    return bRet;
}

static INT
TrayPillCoverage(INT x, INT y, INT cx, INT cy, INT r)
{
    FLOAT fx, fy, dx, dy, d;

    if (r <= 0)
        return 256;
    fx = x + 0.5f;
    fy = y + 0.5f;
    if (fx < r)
        dx = r - fx;
    else if (fx > cx - r)
        dx = fx - (cx - r);
    else
        return 256;
    if (fy < r)
        dy = r - fy;
    else if (fy > cy - r)
        dy = fy - (cy - r);
    else
        return 256;
    d = r + 0.5f - sqrtf(dx * dx + dy * dy);
    if (d <= 0.0f)
        return 0;
    if (d >= 1.0f)
        return 256;
    return (INT)(d * 256.0f);
}

VOID
ShellDrawTrayPill(IN HDC hdc, IN const RECT *prc, IN INT iState)
{
    static const BYTE s_DarkFill[] = { 0, 15, 10, 21 };
    static const BYTE s_DarkEdge[] = { 0, 26, 20, 32 };
    static const BYTE s_LightFill[] = { 0, 9, 6, 13 };
    INT cx = prc->right - prc->left, cy = prc->bottom - prc->top;
    INT r = ShellScaleForDpi(4);
    BITMAPINFO bmi;
    PULONG pBits = NULL;
    HBITMAP hbm;
    HDC hdcMem;
    HGDIOBJ hbmOld;
    ULONGLONG Sum = 0;
    BOOL bLight;
    INT x, y, i;

    if (iState <= 0 || iState >= (INT)_countof(s_DarkFill) || cx <= 0 || cy <= 0)
        return;

    hdcMem = CreateCompatibleDC(hdc);
    if (!hdcMem)
        return;
    ZeroMemory(&bmi, sizeof(bmi));
    bmi.bmiHeader.biSize = sizeof(bmi.bmiHeader);
    bmi.bmiHeader.biWidth = cx;
    bmi.bmiHeader.biHeight = -cy;
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;
    hbm = CreateDIBSection(hdc, &bmi, DIB_RGB_COLORS, (PVOID *)&pBits, NULL, 0);
    if (!hbm || !pBits)
    {
        if (hbm)
            DeleteObject(hbm);
        DeleteDC(hdcMem);
        return;
    }
    hbmOld = SelectObject(hdcMem, hbm);
    if (BitBlt(hdcMem, 0, 0, cx, cy, hdc, prc->left, prc->top, SRCCOPY))
    {
        GdiFlush();
        for (i = 0; i < cx * cy; i++)
        {
            ULONG px = pBits[i];
            Sum += ((px >> 16) & 0xFF) * 299 + ((px >> 8) & 0xFF) * 587 + (px & 0xFF) * 114;
        }
        bLight = (Sum / ((ULONGLONG)cx * cy * 1000)) >= 140;

        for (y = 0; y < cy; y++)
        {
            for (x = 0; x < cx; x++)
            {
                INT Coverage = TrayPillCoverage(x, y, cx, cy, r);
                INT Alpha, Target, rr, gg, bb;
                ULONG px;

                if (!Coverage)
                    continue;
                if (bLight)
                    Alpha = s_LightFill[iState];
                else
                    Alpha = (y == 0) ? s_DarkEdge[iState] : s_DarkFill[iState];
                Alpha = Alpha * Coverage / 256;
                Target = bLight ? 0 : 255;
                px = pBits[y * cx + x];
                rr = (px >> 16) & 0xFF;
                gg = (px >> 8) & 0xFF;
                bb = px & 0xFF;
                rr += (Target - rr) * Alpha / 255;
                gg += (Target - gg) * Alpha / 255;
                bb += (Target - bb) * Alpha / 255;
                pBits[y * cx + x] = ((ULONG)rr << 16) | ((ULONG)gg << 8) | (ULONG)bb;
            }
        }
        BitBlt(hdc, prc->left, prc->top, cx, cy, hdcMem, 0, 0, SRCCOPY);
    }
    SelectObject(hdcMem, hbmOld);
    DeleteObject(hbm);
    DeleteDC(hdcMem);
}

VOID
ShellGetTrayPillRect(IN const RECT *prcClient, OUT RECT *prcPill)
{
    INT cyPill = min(ShellScaleForDpi(40), (INT)(prcClient->bottom - prcClient->top));

    *prcPill = *prcClient;
    prcPill->top += ((prcClient->bottom - prcClient->top) - cyPill) / 2;
    prcPill->bottom = prcPill->top + cyPill;
}

VOID
ShellDrawIconTinted(IN HDC hdc, IN INT x, IN INT y, IN HICON hIcon, IN INT cx, IN INT cy, IN COLORREF crInk)
{
    BLENDFUNCTION Blend = { AC_SRC_OVER, 0, 255, AC_SRC_ALPHA };
    ICONINFO Info;
    BITMAP bm;
    BITMAPINFO bmi;
    PULONG pBits = NULL;
    HBITMAP hbm = NULL;
    HDC hdcMem;
    HGDIOBJ hbmOld;
    INT i;

    if (!GetIconInfo(hIcon, &Info))
        return;
    hdcMem = CreateCompatibleDC(hdc);
    if (hdcMem && Info.hbmColor && GetObjectW(Info.hbmColor, sizeof(bm), &bm) && bm.bmWidth > 0 && bm.bmHeight > 0)
    {
        ZeroMemory(&bmi, sizeof(bmi));
        bmi.bmiHeader.biSize = sizeof(bmi.bmiHeader);
        bmi.bmiHeader.biWidth = bm.bmWidth;
        bmi.bmiHeader.biHeight = -bm.bmHeight;
        bmi.bmiHeader.biPlanes = 1;
        bmi.bmiHeader.biBitCount = 32;
        bmi.bmiHeader.biCompression = BI_RGB;
        hbm = CreateDIBSection(hdc, &bmi, DIB_RGB_COLORS, (PVOID *)&pBits, NULL, 0);
    }
    if (hbm && pBits &&
        GetDIBits(hdcMem, Info.hbmColor, 0, bm.bmHeight, pBits, &bmi, DIB_RGB_COLORS) == bm.bmHeight)
    {
        for (i = 0; i < bm.bmWidth * bm.bmHeight; i++)
        {
            ULONG px = pBits[i], a = px >> 24;
            ULONG r = (px >> 16) & 0xFF, g = (px >> 8) & 0xFF, b = px & 0xFF;

            if (max(r, max(g, b)) - min(r, min(g, b)) <= 24)
            {
                r = GetRValue(crInk);
                g = GetGValue(crInk);
                b = GetBValue(crInk);
            }
            pBits[i] = (a << 24) | ((r * a / 255) << 16) | ((g * a / 255) << 8) | (b * a / 255);
        }
        hbmOld = SelectObject(hdcMem, hbm);
        GdiAlphaBlend(hdc, x, y, cx, cy, hdcMem, 0, 0, bm.bmWidth, bm.bmHeight, Blend);
        SelectObject(hdcMem, hbmOld);
    }
    if (hbm)
        DeleteObject(hbm);
    if (hdcMem)
        DeleteDC(hdcMem);
    if (Info.hbmColor)
        DeleteObject(Info.hbmColor);
    if (Info.hbmMask)
        DeleteObject(Info.hbmMask);
}

typedef struct _SHELL_SHADOW
{
    INT OffsetY;
    INT Blur;
    BYTE Alpha;
} SHELL_SHADOW;

static const SHELL_SHADOW s_WallpaperIconShadow[] = { { 1, 4, 0x66 } };
static const SHELL_SHADOW s_WallpaperTextShadow[] = { { 1, 2, 0x42 }, { 2, 24, 0x3D } };

static BOOL
ShellBlurShadow(const float *pAlpha, float *pRow, float *pOut, INT Width, INT Height, float Sigma, INT OffsetY)
{
    INT Radius = (INT)ceilf(3.0f * Sigma), x, y, i;
    float *pKernel, Sum = 0.0f;

    if (Radius < 1)
    {
        for (y = 0; y < Height; y++)
            for (x = 0; x < Width; x++)
                pOut[y * Width + x] = (y - OffsetY >= 0 && y - OffsetY < Height) ? pAlpha[(y - OffsetY) * Width + x] : 0.0f;
        return TRUE;
    }
    pKernel = (float *)HeapAlloc(GetProcessHeap(), 0, (2 * Radius + 1) * sizeof(float));
    if (!pKernel)
        return FALSE;
    for (i = -Radius; i <= Radius; i++)
        Sum += pKernel[i + Radius] = expf(-(float)(i * i) / (2.0f * Sigma * Sigma));
    for (i = 0; i <= 2 * Radius; i++)
        pKernel[i] /= Sum;
    for (y = 0; y < Height; y++)
    {
        for (x = 0; x < Width; x++)
        {
            float Value = 0.0f;

            for (i = max(-Radius, -x); i <= Radius && x + i < Width; i++)
                Value += pAlpha[y * Width + x + i] * pKernel[i + Radius];
            pRow[y * Width + x] = Value;
        }
    }
    for (y = 0; y < Height; y++)
    {
        for (x = 0; x < Width; x++)
        {
            float Value = 0.0f;

            for (i = -Radius; i <= Radius; i++)
            {
                INT Source = y - OffsetY + i;

                if (Source >= 0 && Source < Height)
                    Value += pRow[Source * Width + x] * pKernel[i + Radius];
            }
            pOut[y * Width + x] = Value;
        }
    }
    HeapFree(GetProcessHeap(), 0, pKernel);
    return TRUE;
}

static HBITMAP
ShellRenderLayerShadowed(INT cx, INT cy, const ULONG *pLayer, const SHELL_SHADOW *pShadows, UINT cShadows, BOOL bContent,
                         INT *pPad)
{
    INT Pad = 0, Width, Height, i, px, py;
    float *pAlpha, *pRow, *pBlur, *pClear;
    BITMAPINFO bmi;
    PULONG pBits = NULL;
    HBITMAP hbm;
    UINT s;

    *pPad = 0;
    if (cx <= 0 || cy <= 0 || !pLayer)
        return NULL;
    for (s = 0; s < cShadows; s++)
        Pad = max(Pad, (INT)ceilf(1.5f * ShellScaleForDpi(pShadows[s].Blur)) + abs(ShellScaleForDpi(pShadows[s].OffsetY)));
    Width = cx + 2 * Pad;
    Height = cy + 2 * Pad;
    pAlpha = (float *)HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, 4 * sizeof(float) * Width * Height);
    if (!pAlpha)
        return NULL;
    pRow = pAlpha + Width * Height;
    pBlur = pRow + Width * Height;
    pClear = pBlur + Width * Height;
    for (py = 0; py < cy; py++)
        for (px = 0; px < cx; px++)
            pAlpha[(py + Pad) * Width + px + Pad] = (pLayer[py * cx + px] >> 24) / 255.0f;
    for (i = 0; i < Width * Height; i++)
        pClear[i] = 1.0f;
    for (s = 0; s < cShadows; s++)
    {
        if (!ShellBlurShadow(pAlpha, pRow, pBlur, Width, Height, ShellScaleForDpi(pShadows[s].Blur) / 2.0f,
                             ShellScaleForDpi(pShadows[s].OffsetY)))
            continue;
        for (i = 0; i < Width * Height; i++)
            pClear[i] *= 1.0f - pShadows[s].Alpha / 255.0f * min(1.0f, pBlur[i]);
    }
    ZeroMemory(&bmi, sizeof(bmi));
    bmi.bmiHeader.biSize = sizeof(bmi.bmiHeader);
    bmi.bmiHeader.biWidth = Width;
    bmi.bmiHeader.biHeight = -Height;
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;
    hbm = CreateDIBSection(NULL, &bmi, DIB_RGB_COLORS, (PVOID *)&pBits, NULL, 0);
    if (hbm && pBits)
    {
        for (py = 0; py < Height; py++)
        {
            for (px = 0; px < Width; px++)
            {
                INT lx = px - Pad, ly = py - Pad;
                ULONG Layer = (bContent && lx >= 0 && lx < cx && ly >= 0 && ly < cy) ? pLayer[ly * cx + lx] : 0;
                float Content = (Layer >> 24) / 255.0f, Shade = 1.0f - pClear[py * Width + px];
                ULONG Alpha = (ULONG)((Content + Shade * (1.0f - Content)) * 255.0f + 0.5f);

                pBits[py * Width + px] = (min(Alpha, 255u) << 24) | (Layer & 0x00FFFFFFu);
            }
        }
        *pPad = Pad;
    }
    else if (hbm)
    {
        DeleteObject(hbm);
        hbm = NULL;
    }
    HeapFree(GetProcessHeap(), 0, pAlpha);
    return hbm;
}

VOID
ShellBlendShadow(IN HDC hdc, IN INT x, IN INT y, IN HBITMAP hbm, IN INT Pad)
{
    BLENDFUNCTION Blend = { AC_SRC_OVER, 0, 255, AC_SRC_ALPHA };
    BITMAP bm;
    HDC hdcMem;
    HGDIOBJ hbmOld;

    if (!hbm || GetObjectW(hbm, sizeof(bm), &bm) != sizeof(bm))
        return;
    hdcMem = CreateCompatibleDC(hdc);
    if (!hdcMem)
        return;
    hbmOld = SelectObject(hdcMem, hbm);
    GdiAlphaBlend(hdc, x - Pad, y - Pad, bm.bmWidth, bm.bmHeight, hdcMem, 0, 0, bm.bmWidth, bm.bmHeight, Blend);
    SelectObject(hdcMem, hbmOld);
    DeleteDC(hdcMem);
}

static VOID
ShellDrawLayerShadowed(HDC hdc, INT x, INT y, INT cx, INT cy, const ULONG *pLayer, const SHELL_SHADOW *pShadows,
                       UINT cShadows)
{
    INT Pad;
    HBITMAP hbm = ShellRenderLayerShadowed(cx, cy, pLayer, pShadows, cShadows, TRUE, &Pad);

    ShellBlendShadow(hdc, x, y, hbm, Pad);
    if (hbm)
        DeleteObject(hbm);
}

HBITMAP
ShellRenderTextShadow(IN const ULONG *pLayer, IN INT cx, IN INT cy, OUT INT *pPad)
{
    return ShellRenderLayerShadowed(cx, cy, pLayer, s_WallpaperTextShadow, _countof(s_WallpaperTextShadow), FALSE, pPad);
}

VOID
ShellDrawTextLayer(IN HDC hdc, IN INT x, IN INT y, IN INT cx, IN INT cy, IN const ULONG *pLayer, IN BOOL bShadow)
{
    ShellDrawLayerShadowed(hdc, x, y, cx, cy, pLayer, s_WallpaperTextShadow, bShadow ? _countof(s_WallpaperTextShadow) : 0);
}

VOID
ShellDrawIconShadowed(IN HDC hdc, IN INT x, IN INT y, IN HICON hIcon, IN INT cx, IN INT cy)
{
    ICONINFO Info;
    BITMAP bm;
    BITMAPINFO bmi;
    PULONG pBits;
    HDC hdcMem;
    INT i;
    BOOL bAlpha = FALSE;

    if (!GetIconInfo(hIcon, &Info))
        return;
    hdcMem = CreateCompatibleDC(hdc);
    if (hdcMem && Info.hbmColor && GetObjectW(Info.hbmColor, sizeof(bm), &bm) && bm.bmWidth > 0 && bm.bmHeight > 0 &&
        (pBits = (PULONG)HeapAlloc(GetProcessHeap(), 0, 4 * bm.bmWidth * bm.bmHeight)) != NULL)
    {
        ZeroMemory(&bmi, sizeof(bmi));
        bmi.bmiHeader.biSize = sizeof(bmi.bmiHeader);
        bmi.bmiHeader.biWidth = bm.bmWidth;
        bmi.bmiHeader.biHeight = -bm.bmHeight;
        bmi.bmiHeader.biPlanes = 1;
        bmi.bmiHeader.biBitCount = 32;
        bmi.bmiHeader.biCompression = BI_RGB;
        if (GetDIBits(hdcMem, Info.hbmColor, 0, bm.bmHeight, pBits, &bmi, DIB_RGB_COLORS) == bm.bmHeight)
        {
            for (i = 0; i < bm.bmWidth * bm.bmHeight && !bAlpha; i++)
                bAlpha = (pBits[i] >> 24) != 0;
            for (i = 0; i < bm.bmWidth * bm.bmHeight; i++)
            {
                ULONG px = pBits[i], a = bAlpha ? px >> 24 : 255;

                pBits[i] = (a << 24) | ((((px >> 16) & 0xFF) * a / 255) << 16) | ((((px >> 8) & 0xFF) * a / 255) << 8) |
                           ((px & 0xFF) * a / 255);
            }
            if (bAlpha)
                ShellDrawLayerShadowed(hdc, x + (cx - bm.bmWidth) / 2, y + (cy - bm.bmHeight) / 2, bm.bmWidth, bm.bmHeight,
                                       pBits, s_WallpaperIconShadow, _countof(s_WallpaperIconShadow));
            else
                DrawIconEx(hdc, x, y, hIcon, cx, cy, 0, NULL, DI_NORMAL);
        }
        HeapFree(GetProcessHeap(), 0, pBits);
    }
    if (hdcMem)
        DeleteDC(hdcMem);
    if (Info.hbmColor)
        DeleteObject(Info.hbmColor);
    if (Info.hbmMask)
        DeleteObject(Info.hbmMask);
}

VOID
ShellDrawTrayGlyphEx(IN HDC hdc, IN const RECT *prc, IN UINT nIconId, IN BOOL bLight, IN BOOL bShadow)
{
    INT cx = GetSystemMetrics(SM_CXSMICON), cy = GetSystemMetrics(SM_CYSMICON);
    HICON hIcon = (HICON)LoadImageW(hExplorerInstance, MAKEINTRESOURCEW(nIconId),
                                    IMAGE_ICON, cx, cy, LR_SHARED);
    INT x = prc->left + (prc->right - prc->left - cx) / 2;
    INT y = prc->top + (prc->bottom - prc->top - cy) / 2;

    if (!hIcon)
        return;
    if (bLight)
        ShellDrawIconTinted(hdc, x, y, hIcon, cx, cy, RGB(25, 25, 25));
    else if (bShadow)
        ShellDrawIconShadowed(hdc, x, y, hIcon, cx, cy);
    else
        DrawIconEx(hdc, x, y, hIcon, cx, cy, 0, NULL, DI_NORMAL);
}

/* The taskbar asks for the same few icons on every paint and title change; a NULL icon is one the theme lacks */
static struct
{
    WCHAR szName[64];
    INT Size;
    HICON hIcon;
} s_ThemeIcons[48];
static UINT s_cThemeIcons;
static SRWLOCK s_ThemeIconLock = SRWLOCK_INIT;

HICON
ShellCopyThemeIcon(IN LPCWSTR pszName, IN INT Size)
{
    HICON hIcon;
    UINT i;

    AcquireSRWLockExclusive(&s_ThemeIconLock);
    for (i = 0; i < s_cThemeIcons; i++)
    {
        if (s_ThemeIcons[i].Size == Size && !lstrcmpiW(s_ThemeIcons[i].szName, pszName))
        {
            hIcon = s_ThemeIcons[i].hIcon ? CopyIcon(s_ThemeIcons[i].hIcon) : NULL;
            ReleaseSRWLockExclusive(&s_ThemeIconLock);
            return hIcon;
        }
    }
    hIcon = ShellLoadThemeIcon(pszName, Size);
    if (i < _countof(s_ThemeIcons) && SUCCEEDED(StringCchCopyW(s_ThemeIcons[i].szName, _countof(s_ThemeIcons[i].szName), pszName)))
    {
        s_ThemeIcons[i].Size = Size;
        s_ThemeIcons[i].hIcon = hIcon ? CopyIcon(hIcon) : NULL;
        s_cThemeIcons++;
    }
    ReleaseSRWLockExclusive(&s_ThemeIconLock);
    return hIcon;
}

VOID
ShellResetThemeIcons(VOID)
{
    AcquireSRWLockExclusive(&s_ThemeIconLock);
    while (s_cThemeIcons)
    {
        s_cThemeIcons--;
        if (s_ThemeIcons[s_cThemeIcons].hIcon)
            DestroyIcon(s_ThemeIcons[s_cThemeIcons].hIcon);
        s_ThemeIcons[s_cThemeIcons].hIcon = NULL;
    }
    ReleaseSRWLockExclusive(&s_ThemeIconLock);
}

/* pszIcon is the theme's drawing, pszGlyph the one for a flat theme without it */
VOID
ShellDrawFlatTrayGlyph(IN HDC hdc, IN const RECT *prc, IN LPCWSTR pszIcon, IN LPCWSTR pszGlyph, IN BOOL bLight)
{
    INT Size = ShellScaleForDpi(SHELL_FLAT_TRAY_GLYPH);
    HICON hIcon = ShellCopyThemeIcon(pszIcon, Size);

    if (!hIcon)
        hIcon = ShellFrame::CreateGlyphIcon(pszGlyph, Size, bLight ? RGB(25, 25, 25) : RGB(255, 255, 255));
    if (!hIcon)
        return;
    DrawIconEx(hdc, prc->left + (prc->right - prc->left - Size) / 2, prc->top + (prc->bottom - prc->top - Size) / 2,
               hIcon, Size, Size, 0, NULL, DI_NORMAL);
    DestroyIcon(hIcon);
}

BOOL
ShellThemeIsFlat(VOID)
{
    return ShellFrame::ThemeSidebarInset() > 0;
}

VOID
ShellMarkFlatBar(IN HWND hwndBar, IN HWND hwndStart, IN BOOL bWasFlat, IN BOOL bFlat)
{
    if (bFlat)
        SetPropW(hwndBar, SHELL_FLAT_BAR, (HANDLE)1);
    else
        RemovePropW(hwndBar, SHELL_FLAT_BAR);
    if (bWasFlat != bFlat && hwndStart != NULL)
        SendMessageW(hwndStart, WM_THEMECHANGED, 0, 0);
}

VOID
ShellDrawTrayGlyph(IN HDC hdc, IN const RECT *prc, IN UINT nIconId)
{
    ShellDrawTrayGlyphEx(hdc, prc, nIconId, ShellTaskbarIsLight(), FALSE);
}

static ULONGLONG g_PressTick, g_ReleaseTick;

VOID ShellNotePress(const MSG *Msg)
{
    switch (Msg->message)
    {
        case WM_LBUTTONDOWN: case WM_RBUTTONDOWN: case WM_NCLBUTTONDOWN: case WM_NCRBUTTONDOWN: case WM_LBUTTONDBLCLK:
        case WM_RBUTTONDBLCLK: case WM_NCLBUTTONDBLCLK: case WM_NCRBUTTONDBLCLK:
            g_PressTick = GetTickCount64();
            g_ReleaseTick = 0;
            break;
        case WM_LBUTTONUP: case WM_RBUTTONUP: case WM_NCLBUTTONUP: case WM_NCRBUTTONUP:
            g_ReleaseTick = GetTickCount64();
            break;
    }
}

ULONGLONG ShellPressTick(VOID)
{
    return g_PressTick;
}

BOOL ShellClosedByPress(ULONGLONG Dismissed, UINT Guard)
{
    const ULONGLONG Now = GetTickCount64();

    if (Now - Dismissed < Guard)
        return TRUE;
    /* The button may be held for any time. Other ways to open the pop-up, such as a key, come long after a release. */
    if (!g_PressTick || (g_ReleaseTick && Now - g_ReleaseTick > 100) || (!g_ReleaseTick && Now - g_PressTick > 10000))
        return FALSE;
    return Dismissed + 150 >= g_PressTick;
}
