/*
 * COPYRIGHT:       See COPYING in the top level directory
 * PROJECT:         ReactOS uxtheme.dll
 * FILE:            dll/win32/uxtheme/nonclient.c
 * PURPOSE:         uxtheme non client area management
 * PROGRAMMER:      Giannis Adamopoulos
 */

#include "uxthemep.h"
#include "desktopstyle.h"
#include "captioninput.h"
#include <libernt/dwmframe.h>
#include <libernt/colorscheme.h>
#include <math.h>

#define NC_PREVIEW_MSGBOX_HALF_WIDTH 75
#define NC_PREVIEW_MSGBOX_OFFSET_X -29
#define NC_PREVIEW_MSGBOX_OFFSET_Y 71

/* Shared with DwmSetWindowAttribute in dwmapi.dll. */
static const WCHAR immersive_dark_mode_propW[] = L"ReactOS.Dwm.ImmersiveDarkMode";

#define CAPTION_BUTTON_WIDTH_UNITS  46
#define CAPTION_BUTTON_HEIGHT_UNITS 32
#define CAPTION_BUTTON_HOT_LIFT     24
#define CAPTION_BUTTON_PRESSED_LIFT 14
#define CAPTION_BUTTON_EDGE_UNITS   4

#define CAPTION_GLOW_RADIUS 5
#define CAPTION_GLOW_PASSES 3
#define CAPTION_GLOW_GAIN   3

static void
ThemeGlowBlur(BYTE *pMask, BYTE *pTemp, INT cx, INT cy, INT nRadius)
{
    INT x, y, i, nSum, nWindow = nRadius * 2 + 1;

    for (y = 0; y < cy; y++)
    {
        const BYTE *pSrc = pMask + y * cx;
        BYTE *pDst = pTemp + y * cx;

        nSum = 0;
        for (i = 0; i <= nRadius && i < cx; i++)
            nSum += pSrc[i];
        for (x = 0; x < cx; x++)
        {
            pDst[x] = (BYTE)(nSum / nWindow);
            if (x + nRadius + 1 < cx)
                nSum += pSrc[x + nRadius + 1];
            if (x - nRadius >= 0)
                nSum -= pSrc[x - nRadius];
        }
    }
    for (x = 0; x < cx; x++)
    {
        nSum = 0;
        for (i = 0; i <= nRadius && i < cy; i++)
            nSum += pTemp[i * cx + x];
        for (y = 0; y < cy; y++)
        {
            pMask[y * cx + x] = (BYTE)(nSum / nWindow);
            if (y + nRadius + 1 < cy)
                nSum += pTemp[(y + nRadius + 1) * cx + x];
            if (y - nRadius >= 0)
                nSum -= pTemp[(y - nRadius) * cx + x];
        }
    }
}

static void
ThemeGlowGain(BYTE *pMask, INT nCount, INT nGain)
{
    INT i;

    for (i = 0; i < nCount; i++)
    {
        INT v = pMask[i] * nGain;

        pMask[i] = (BYTE)(v > 255 ? 255 : v);
    }
}

static BOOL
ThemeDrawGlowText(HDC hDC, const RECT *prcText, const RECT *prcClip,
                  COLORREF crText, LPCWSTR pszText, INT cch, DWORD dwFlags, INT glowIntensity)
{
    BITMAPINFO bmi;
    RECT rc, rcText;
    HDC hdcMem;
    HBITMAP hbmMem, hbmOld;
    DWORD *pBits;
    BYTE *pMask, *pTemp;
    INT cx, cy, i, nRadius, nCount;

    nRadius = MulDiv(CAPTION_GLOW_RADIUS, GetDeviceCaps(hDC, LOGPIXELSY), 96);
    if (nRadius < 1)
        nRadius = 1;
    rc = *prcText;
    InflateRect(&rc, nRadius * (CAPTION_GLOW_PASSES + 1),
                nRadius * (CAPTION_GLOW_PASSES + 1));
    if (!IntersectRect(&rc, &rc, prcClip))
        return FALSE;
    cx = rc.right - rc.left;
    cy = rc.bottom - rc.top;
    if (cx <= 0 || cy <= 0 || cx > MAXLONG / 4 / cy)
        return FALSE;

    hdcMem = CreateCompatibleDC(hDC);
    if (!hdcMem)
        return FALSE;

    ZeroMemory(&bmi, sizeof(bmi));
    bmi.bmiHeader.biSize = sizeof(bmi.bmiHeader);
    bmi.bmiHeader.biWidth = cx;
    bmi.bmiHeader.biHeight = -cy;
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;
    hbmMem = CreateDIBSection(hdcMem, &bmi, DIB_RGB_COLORS, (void **)&pBits, NULL, 0);
    nCount = cx * cy;
    pMask = hbmMem ? HeapAlloc(GetProcessHeap(), 0, nCount * 2) : NULL;
    if (!pMask)
    {
        if (hbmMem)
            DeleteObject(hbmMem);
        DeleteDC(hdcMem);
        return FALSE;
    }
    pTemp = pMask + nCount;

    hbmOld = SelectObject(hdcMem, hbmMem);
    SelectObject(hdcMem, GetCurrentObject(hDC, OBJ_FONT));
    SetBkMode(hdcMem, TRANSPARENT);

    rcText = *prcText;
    OffsetRect(&rcText, -rc.left, -rc.top);

    for (i = 0; i < nCount; i++)
        pBits[i] = 0;
    SetTextColor(hdcMem, RGB(255, 255, 255));
    DrawTextW(hdcMem, pszText, cch, &rcText, dwFlags);
    GdiFlush();
    for (i = 0; i < nCount; i++)
        pMask[i] = (BYTE)(pBits[i] & 0xff);

    for (i = 0; i < CAPTION_GLOW_PASSES; i++)
    {
        ThemeGlowBlur(pMask, pTemp, cx, cy, nRadius);
        if (i + 1 < CAPTION_GLOW_PASSES)
            ThemeGlowGain(pMask, nCount, CAPTION_GLOW_GAIN);
    }

    BitBlt(hdcMem, 0, 0, cx, cy, hDC, rc.left, rc.top, SRCCOPY);
    GdiFlush();
    for (i = 0; i < nCount; i++)
    {
        INT alpha = pMask[i] * glowIntensity / 255;
        INT r = (pBits[i] >> 16) & 0xff;
        INT g = (pBits[i] >> 8) & 0xff;
        INT b = pBits[i] & 0xff;
        r += (255 - r) * alpha / 255;
        g += (255 - g) * alpha / 255;
        b += (255 - b) * alpha / 255;
        pBits[i] = (r << 16) | (g << 8) | b;
    }

    SetTextColor(hdcMem, crText);
    rcText = *prcText;
    OffsetRect(&rcText, -rc.left, -rc.top);
    DrawTextW(hdcMem, pszText, cch, &rcText, dwFlags);
    BitBlt(hDC, rc.left, rc.top, cx, cy, hdcMem, 0, 0, SRCCOPY);

    SelectObject(hdcMem, hbmOld);
    DeleteObject(hbmMem);
    DeleteDC(hdcMem);
    HeapFree(GetProcessHeap(), 0, pMask);
    return TRUE;
}

static BOOL
ThemeHasCompositedFrame(void)
{
    PTHEME_CLASS liquid;
    BOOL composited = FALSE;

    liquid = MSSTYLES_OpenThemeClass(L"NonClient", L"Liquid", 96);
    if (!liquid)
        return FALSE;
    if (FAILED(GetThemeBool(liquid, 0, 0, TMT_COMPOSITED, &composited)))
        composited = FALSE;
    MSSTYLES_CloseThemeClass(liquid);
    return composited;
}

static POINT
ThemeWindowPoint(const WINDOWINFO *wi, POINT Point)
{
    POINT pt;

    pt.x = (wi->dwExStyle & WS_EX_LAYOUTRTL) ? wi->rcWindow.right - 1 - Point.x : Point.x - wi->rcWindow.left;
    pt.y = Point.y - wi->rcWindow.top;
    return pt;
}

static LRESULT
ThemeHitTestCaptionButtons(HWND hWnd, const WINDOWINFO *wi, POINT Point)
{
    PWND_DATA pwndData;
    POINT pt;

    if ((wi->dwStyle & (WS_CAPTION | WS_SYSMENU)) != (WS_CAPTION | WS_SYSMENU))
        return HTNOWHERE;
    pwndData = ThemeGetWndData(hWnd);
    if (!pwndData)
        return HTNOWHERE;
    pt = ThemeWindowPoint(wi, Point);
    if (PtInRect(&pwndData->rcCaptionButtons[CLOSEBUTTON], pt))
        return HTCLOSE;
    if (PtInRect(&pwndData->rcCaptionButtons[MAXBUTTON], pt))
        return HTMAXBUTTON;
    if (PtInRect(&pwndData->rcCaptionButtons[MINBUTTON], pt))
        return HTMINBUTTON;
    if (PtInRect(&pwndData->rcCaptionButtons[HELPBUTTON], pt))
        return HTHELP;
    return HTNOWHERE;
}

static BOOL
IsWindowActive(HWND hWnd, DWORD ExStyle)
{
    BOOL ret;

    if (ExStyle & WS_EX_MDICHILD)
    {
        ret = IsChild(GetForegroundWindow(), hWnd);
        if (ret)
            ret = (hWnd == (HWND)SendMessageW(GetParent(hWnd), WM_MDIGETACTIVE, 0, 0));
    }
    else
    {
        ret = (GetForegroundWindow() == hWnd);
    }

    return ret;
}

BOOL
IsScrollBarVisible(HWND hWnd, INT hBar)
{
  SCROLLBARINFO sbi = {sizeof(SCROLLBARINFO)};

  if (!GetScrollBarInfo(hWnd, hBar, &sbi))
    return FALSE;

  return !(sbi.rgstate[0] & STATE_SYSTEM_OFFSCREEN);
}

static BOOL
UserHasWindowEdge(DWORD Style, DWORD ExStyle)
{
    if (Style & WS_MINIMIZE)
        return TRUE;
    if (ExStyle & WS_EX_DLGMODALFRAME)
        return TRUE;
    if (ExStyle & WS_EX_STATICEDGE)
        return FALSE;
    if (Style & WS_THICKFRAME)
        return TRUE;
    Style &= WS_CAPTION;
    if (Style == WS_DLGFRAME || Style == WS_CAPTION)
        return TRUE;
   return FALSE;
}

static HICON
UserGetWindowIcon(PDRAW_CONTEXT pcontext)
{
    HICON hIcon = NULL;

    SendMessageTimeout(pcontext->hWnd, WM_GETICON, ICON_SMALL2, 0, SMTO_ABORTIFHUNG, 1000, (PDWORD_PTR)&hIcon);

    if (!hIcon)
        SendMessageTimeout(pcontext->hWnd, WM_GETICON, ICON_SMALL, 0, SMTO_ABORTIFHUNG, 1000, (PDWORD_PTR)&hIcon);

    if (!hIcon)
        SendMessageTimeout(pcontext->hWnd, WM_GETICON, ICON_BIG, 0, SMTO_ABORTIFHUNG, 1000, (PDWORD_PTR)&hIcon);

    if (!hIcon)
        hIcon = (HICON)GetClassLongPtr(pcontext->hWnd, GCLP_HICONSM);

    if (!hIcon)
        hIcon = (HICON)GetClassLongPtr(pcontext->hWnd, GCLP_HICON);

    // See also win32ss/user/ntuser/nonclient.c!NC_IconForWindow
    if (!hIcon && !(pcontext->wi.dwExStyle & WS_EX_DLGMODALFRAME))
        hIcon = LoadIconW(NULL, (LPCWSTR)IDI_WINLOGO);

    return hIcon;
}

HRESULT WINAPI ThemeDrawCaptionText(PDRAW_CONTEXT pcontext, RECT* pRect, int iPartId, int iStateId)
{
    HRESULT hr;
    DTTOPTS options = { sizeof(options) };
    HFONT hFont = NULL;
    HGDIOBJ oldFont = NULL;
    LOGFONTW logfont;
    COLORREF textColor;
    COLORREF oldTextColor;
    RECT rcText;
    int align = CA_LEFT;
    int drawStyles = DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS;

    WCHAR buffer[50];
    WCHAR *pszText = buffer;
    INT len;

    len = InternalGetWindowText(pcontext->hWnd, NULL, 0);
    if (!len)
        return S_OK;

    len++; /* From now on this is the size of the buffer so include the null */

    if (len > ARRAYSIZE(buffer))
    {
        pszText = HeapAlloc(GetProcessHeap(), 0, len  * sizeof(WCHAR));
        if (!pszText)
            return E_OUTOFMEMORY;
    }

    InternalGetWindowText(pcontext->hWnd, pszText, len);

    hr = GetThemeSysFont(pcontext->theme, TMT_CAPTIONFONT, &logfont);
    if (SUCCEEDED(hr))
        hFont = CreateFontIndirectW(&logfont);

    if (hFont)
        oldFont = SelectObject(pcontext->hDC, hFont);

    if (pcontext->DarkMode)
        textColor = pcontext->Active ? RGB(255, 255, 255) : RGB(160, 160, 160);
    else if (FAILED(GetThemeColor(pcontext->theme, iPartId, iStateId,
                                  TMT_TEXTCOLOR, &textColor)))
        textColor = GetThemeSysColor(pcontext->theme, pcontext->Active ? COLOR_CAPTIONTEXT : COLOR_INACTIVECAPTIONTEXT);

    GetThemeEnumValue(pcontext->theme, iPartId, iStateId, TMT_CONTENTALIGNMENT, &align);
    rcText = *pRect;
    if (align == CA_CENTER)
    {
        RECT rcCalc = rcText;
        int width;

        DrawTextW(pcontext->hDC, pszText, len - 1, &rcCalc,
                  (drawStyles & ~DT_END_ELLIPSIS) | DT_CALCRECT);
        width = rcCalc.right - rcCalc.left;
        if (width < rcText.right - rcText.left)
        {
            int left = (pcontext->wi.rcWindow.right -
                        pcontext->wi.rcWindow.left - width) / 2;

            if (left < rcText.left)
                left = rcText.left;
            if (left + width > rcText.right)
                left = rcText.right - width;
            rcText.left = left;
            rcText.right = left + width;
        }
    }
    else if (align == CA_RIGHT)
        drawStyles |= DT_RIGHT;

    oldTextColor = SetTextColor(pcontext->hDC, textColor);
    BOOL drawn = FALSE;
    INT glowIntensity;
    if (GetPropW(pcontext->hWnd, DWM_PROP_AERO_GLASS) &&
        SUCCEEDED(GetThemeInt(pcontext->theme, iPartId, iStateId, TMT_GLOWINTENSITY, &glowIntensity)) &&
        glowIntensity > 0)
    {
        RECT rcClip;

        rcClip.left = 0;
        rcClip.top = 0;
        rcClip.right = pRect->right;
        rcClip.bottom = pcontext->CaptionHeight;
        drawn = ThemeDrawGlowText(pcontext->hDC, &rcText, &rcClip, textColor,
                                  pszText, len - 1, drawStyles, min(max(glowIntensity, 0), 255));
    }
    if (!drawn && pcontext->DarkMode)
    {
        options.dwFlags = DTT_TEXTCOLOR;
        options.crText = textColor;
        DrawThemeTextEx(pcontext->theme, pcontext->hDC, iPartId, iStateId,
                        pszText, len - 1, drawStyles, &rcText, &options);
    }
    else if (!drawn)
    {
        DrawThemeText(pcontext->theme, pcontext->hDC, iPartId, iStateId,
                      pszText, len - 1, drawStyles, 0, &rcText);
    }
    SetTextColor(pcontext->hDC, oldTextColor);

    if (hFont)
    {
        SelectObject(pcontext->hDC, oldFont);
        DeleteObject(hFont);
    }
    if (pszText != buffer)
    {
        HeapFree(GetProcessHeap(), 0, pszText);
    }
    return S_OK;
}

static BOOL
ThemeCaptionIsLight(HTHEME hTheme)
{
    COLORREF fill;

    return !hTheme ||
           FAILED(GetThemeColor(hTheme, WP_CAPTION, FS_ACTIVE, TMT_FILLCOLORHINT, &fill)) ||
           (GetRValue(fill) * 299 + GetGValue(fill) * 587 + GetBValue(fill) * 114) / 1000 >= 128;
}

void
ThemeInitDrawContext(PDRAW_CONTEXT pcontext,
                     HWND hWnd,
                     HRGN hRgn)
{
    RECT ClientRect;

    pcontext->wi.cbSize = sizeof(pcontext->wi);
    GetWindowInfo(hWnd, &pcontext->wi);
    pcontext->hWnd = hWnd;
    pcontext->CompositorButtons = FALSE;
    pcontext->Active = IsWindowActive(hWnd, pcontext->wi.dwExStyle);
    pcontext->theme = GetNCCaptionTheme(hWnd, pcontext->wi.dwStyle);
    pcontext->DarkMode = GetPropW(hWnd, immersive_dark_mode_propW) != NULL &&
                         ThemeCaptionIsLight(pcontext->theme);
    pcontext->scrolltheme = GetNCScrollbarTheme(hWnd, pcontext->wi.dwStyle);

    pcontext->CaptionHeight = pcontext->wi.cyWindowBorders;
    pcontext->CaptionHeight += GetSystemMetrics(pcontext->wi.dwExStyle & WS_EX_TOOLWINDOW ? SM_CYSMCAPTION : SM_CYCAPTION);

    if (pcontext->wi.dwExStyle & WS_EX_NOREDIRECTIONBITMAP)
    {
        pcontext->hRgn = NULL;
        pcontext->hDC = NULL;
        return;
    }

    if (hRgn <= (HRGN)1)
    {
        hRgn = CreateRectRgnIndirect(&pcontext->wi.rcWindow);
        pcontext->hRgn = hRgn;
    }
    else
    {
        pcontext->hRgn = NULL;
    }

    pcontext->hDC = GetDCEx(hWnd, hRgn, DCX_WINDOW | DCX_INTERSECTRGN | DCX_USESTYLE | DCX_KEEPCLIPRGN);
    ClientRect = pcontext->wi.rcClient;
    OffsetRect(&ClientRect, -pcontext->wi.rcWindow.left, -pcontext->wi.rcWindow.top);
    ExcludeClipRect(pcontext->hDC, ClientRect.left, ClientRect.top, ClientRect.right, ClientRect.bottom);
}

void
ThemeCleanupDrawContext(PDRAW_CONTEXT pcontext)
{
    if (pcontext->hDC != NULL)
        ReleaseDC(pcontext->hWnd, pcontext->hDC);

    if (pcontext->hRgn != NULL)
    {
        DeleteObject(pcontext->hRgn);
    }
}

static void
ThemeStartBufferedPaint(PDRAW_CONTEXT pcontext, int cx, int cy)
{
    HBITMAP hbmp;

    pcontext->hDCScreen = pcontext->hDC;
    pcontext->hDC = CreateCompatibleDC(pcontext->hDCScreen);
    hbmp = CreateCompatibleBitmap(pcontext->hDCScreen, cx, cy);
    pcontext->hbmpOld = (HBITMAP)SelectObject(pcontext->hDC, hbmp);
}

static void
ThemeEndBufferedPaint(PDRAW_CONTEXT pcontext, int x, int y, int cx, int cy)
{
    HBITMAP hbmp;
    BitBlt(pcontext->hDCScreen, 0, 0, cx, cy, pcontext->hDC, x, y, SRCCOPY);
    hbmp = (HBITMAP) SelectObject(pcontext->hDC, pcontext->hbmpOld);
    DeleteObject(pcontext->hDC);
    DeleteObject(hbmp);

    pcontext->hDC = pcontext->hDCScreen;
}

static BOOL
ThemeGetCaptionButtonPlacement(HTHEME hTheme, INT iPartId, POINT *Offset, INT *OffsetType)
{
    return SUCCEEDED(GetThemePosition(hTheme, iPartId, 0, TMT_OFFSET, Offset)) &&
           SUCCEEDED(GetThemeEnumValue(hTheme, iPartId, 0, TMT_OFFSETTYPE, OffsetType));
}

static BOOL
ThemePlaceCaptionButton(RECT *ButtonRect, const RECT *WindowRect, const RECT *CaptionRect,
                        const RECT *LastButtonRect, BOOL HasLastButton,
                        INT Width, INT Height, const POINT *Offset, INT OffsetType)
{
    INT x, y;

    switch (OffsetType)
    {
        case OT_TOPLEFT:
            x = WindowRect->left + Offset->x;
            y = WindowRect->top + Offset->y;
            break;
        case OT_TOPRIGHT:
            x = WindowRect->right - Offset->x;
            y = WindowRect->top + Offset->y;
            break;
        case OT_TOPMIDDLE:
            x = (WindowRect->left + WindowRect->right) / 2 + Offset->x;
            y = WindowRect->top + Offset->y;
            break;
        case OT_BOTTOMLEFT:
            x = WindowRect->left + Offset->x;
            y = WindowRect->bottom - Offset->y;
            break;
        case OT_BOTTOMRIGHT:
            x = WindowRect->right - Offset->x;
            y = WindowRect->bottom - Offset->y;
            break;
        case OT_BOTTOMMIDDLE:
            x = (WindowRect->left + WindowRect->right) / 2 + Offset->x;
            y = WindowRect->bottom - Offset->y;
            break;
        case OT_MIDDLELEFT:
            x = WindowRect->left + Offset->x;
            y = (WindowRect->top + WindowRect->bottom) / 2 + Offset->y;
            break;
        case OT_MIDDLERIGHT:
            x = WindowRect->right - Offset->x;
            y = (WindowRect->top + WindowRect->bottom) / 2 + Offset->y;
            break;
        case OT_LEFTOFCAPTION:
            x = CaptionRect->left - Offset->x - Width;
            y = CaptionRect->top + Offset->y;
            break;
        case OT_RIGHTOFCAPTION:
            x = CaptionRect->right + Offset->x;
            y = CaptionRect->top + Offset->y;
            break;
        case OT_LEFTOFLASTBUTTON:
            if (!HasLastButton)
                return FALSE;
            x = LastButtonRect->left - Offset->x - Width;
            y = LastButtonRect->top + Offset->y;
            break;
        case OT_RIGHTOFLASTBUTTON:
            if (!HasLastButton)
                return FALSE;
            x = LastButtonRect->right + Offset->x;
            y = LastButtonRect->top + Offset->y;
            break;
        case OT_ABOVELASTBUTTON:
            if (!HasLastButton)
                return FALSE;
            x = LastButtonRect->left + Offset->x;
            y = LastButtonRect->top - Offset->y - Height;
            break;
        case OT_BELOWLASTBUTTON:
            if (!HasLastButton)
                return FALSE;
            x = LastButtonRect->left + Offset->x;
            y = LastButtonRect->bottom + Offset->y;
            break;
        default:
            return FALSE;
    }

    SetRect(ButtonRect, x, y, x + Width, y + Height);
    return ButtonRect->left >= WindowRect->left && ButtonRect->top >= WindowRect->top &&
           ButtonRect->right <= WindowRect->right && ButtonRect->bottom <= WindowRect->bottom;
}

static INT
ThemeGetMaximizedTopOverhang(const WINDOWINFO *wi)
{
    MONITORINFO mi = { sizeof(mi) };
    HMONITOR hMonitor;
    INT overhang;

    if (!(wi->dwStyle & WS_MAXIMIZE) || (wi->dwStyle & WS_CHILD))
        return 0;

    hMonitor = MonitorFromRect(&wi->rcWindow, MONITOR_DEFAULTTONEAREST);
    if (!hMonitor || !GetMonitorInfoW(hMonitor, &mi))
        return 0;

    overhang = mi.rcWork.top - wi->rcWindow.top;
    return max(0, min(overhang, (INT)wi->cyWindowBorders));
}

static BOOL
ThemeCaptionButtonIsLeft(INT OffsetType, const RECT *ButtonRect, const RECT *WindowRect, BOOL LastButtonLeft)
{
    switch (OffsetType)
    {
        case OT_TOPLEFT:
        case OT_BOTTOMLEFT:
        case OT_MIDDLELEFT:
        case OT_LEFTOFCAPTION:
            return TRUE;
        case OT_TOPRIGHT:
        case OT_BOTTOMRIGHT:
        case OT_MIDDLERIGHT:
        case OT_RIGHTOFCAPTION:
            return FALSE;
        case OT_LEFTOFLASTBUTTON:
        case OT_RIGHTOFLASTBUTTON:
        case OT_ABOVELASTBUTTON:
        case OT_BELOWLASTBUTTON:
            return LastButtonLeft;
        default:
            return (ButtonRect->left + ButtonRect->right) / 2 < (WindowRect->left + WindowRect->right) / 2;
    }
}

static void ThemeCalculateCaptionButtonsPosEx(WINDOWINFO* wi, HWND hWnd, HTHEME htheme, INT buttonHeight)
{
    PWND_DATA pwndData;
    DWORD style;
    INT captionBtnWidth, captionBtnHeight, iPartId, i, topOverhang;
    RECT rcCurrent, rcWindow, rcLastButton;
    SIZE ButtonSize;
    BOOL hasLastButton = FALSE;
    BOOL lastButtonLeft = FALSE;
    BOOL composited;
    BOOL hasMinMax, hasHelp;
    UINT dpi;

    /* First of all check if we have something to do here */
    style = GetWindowLongW(hWnd, GWL_STYLE);
    if ((style & (WS_CAPTION | WS_SYSMENU)) != (WS_CAPTION | WS_SYSMENU))
        return;

    /* Get theme data for this window */
    pwndData = ThemeGetWndData(hWnd);
    if (pwndData == NULL)
        return;

    if (!htheme)
    {
        htheme = GetNCCaptionTheme(hWnd, style);
        if (!htheme)
            return;
    }

    /* Calculate the area of the caption */
    rcCurrent.top = wi->cyWindowBorders;
    rcCurrent.right = wi->rcWindow.right - wi->rcWindow.left - wi->cxWindowBorders - 1;
    rcCurrent.bottom = wi->rcWindow.bottom - wi->rcWindow.top;
    rcCurrent.left = wi->cxWindowBorders;
    SetRect(&rcWindow, 0, 0,
            wi->rcWindow.right - wi->rcWindow.left,
            wi->rcWindow.bottom - wi->rcWindow.top);

    composited = ThemeHasCompositedFrame();
    if (composited)
    {
        rcCurrent.top = 0;
        rcCurrent.right = wi->rcWindow.right - wi->rcWindow.left - wi->cxWindowBorders;
        captionBtnHeight = buttonHeight + wi->cyWindowBorders;
    }
    else
        captionBtnHeight = buttonHeight - 4;
    dpi = MSSTYLES_GetThemeDPI((PTHEME_CLASS)htheme);
    if (!dpi)
        dpi = 96;
    topOverhang = ThemeGetMaximizedTopOverhang(wi);
    hasMinMax = (style & (WS_MINIMIZEBOX | WS_MAXIMIZEBOX)) && !(wi->dwExStyle & WS_EX_TOOLWINDOW);
    hasHelp = (wi->dwExStyle & WS_EX_CONTEXTHELP) && !hasMinMax && !(wi->dwExStyle & WS_EX_TOOLWINDOW);

    for (i = CLOSEBUTTON; i <= HELPBUTTON; i++)
    {
        static const int rgPart[] = { WP_CLOSEBUTTON, WP_MAXBUTTON, WP_MINBUTTON, WP_HELPBUTTON };
        POINT offset;
        INT offsetType;
        BOOL hasPlacement;
        BOOL buttonLeft = FALSE;

        if (((i == MAXBUTTON || i == MINBUTTON) && !hasMinMax) || (i == HELPBUTTON && !hasHelp))
        {
            SetRectEmpty(&pwndData->rcCaptionButtons[i]);
            pwndData->CaptionButtonLeft[i] = FALSE;
            continue;
        }

        iPartId = rgPart[i - CLOSEBUTTON];
        if (i == CLOSEBUTTON && (wi->dwExStyle & WS_EX_TOOLWINDOW))
            iPartId = WP_SMALLCLOSEBUTTON;
        else if (i == MAXBUTTON && (style & WS_MAXIMIZE))
            iPartId = WP_RESTOREBUTTON;
        else if (i == MINBUTTON && (style & WS_MINIMIZE))
            iPartId = WP_RESTOREBUTTON;

        if (FAILED(GetThemePartSize(htheme, NULL, iPartId, 0, NULL, TS_MIN, &ButtonSize)) ||
            ButtonSize.cy <= 0)
            ButtonSize.cx = ButtonSize.cy = captionBtnHeight;

        captionBtnWidth = MulDiv(ButtonSize.cx, captionBtnHeight, ButtonSize.cy);

        hasPlacement = ThemeGetCaptionButtonPlacement(htheme, iPartId, &offset, &offsetType);
        if (composited && !hasPlacement)
            captionBtnWidth = MulDiv(captionBtnHeight, CAPTION_BUTTON_WIDTH_UNITS,
                                     CAPTION_BUTTON_HEIGHT_UNITS);
        if (hasPlacement)
        {
            offset.x = MulDiv(offset.x, dpi, 96);
            offset.y = MulDiv(offset.y, dpi, 96);
            if (composited)
            {
                captionBtnHeight = MulDiv(ButtonSize.cy, dpi, 96);
                captionBtnWidth = MulDiv(ButtonSize.cx, dpi, 96);
            }
        }

        if (!hasPlacement ||
            !ThemePlaceCaptionButton(&pwndData->rcCaptionButtons[i], &rcWindow, &rcCurrent,
                                     &rcLastButton, hasLastButton, captionBtnWidth,
                                     captionBtnHeight, &offset, offsetType))
        {
            SetRect(&pwndData->rcCaptionButtons[i],
                    rcCurrent.right - captionBtnWidth,
                    rcCurrent.top,
                    rcCurrent.right,
                    rcCurrent.top + captionBtnHeight);
        }
        else
        {
            buttonLeft = ThemeCaptionButtonIsLeft(offsetType, &pwndData->rcCaptionButtons[i],
                                                  &rcWindow, lastButtonLeft);
        }
        if (pwndData->rcCaptionButtons[i].top < topOverhang)
        {
            OffsetRect(&pwndData->rcCaptionButtons[i], 0,
                       topOverhang - pwndData->rcCaptionButtons[i].top);
        }

        pwndData->CaptionButtonLeft[i] = buttonLeft;
        rcLastButton = pwndData->rcCaptionButtons[i];
        hasLastButton = TRUE;
        lastButtonLeft = buttonLeft;
        if (buttonLeft)
            rcCurrent.left = max(rcCurrent.left, rcLastButton.right);
        else
            rcCurrent.right = min(rcCurrent.right, rcLastButton.left);
    }
}

void ThemeCalculateCaptionButtonsPos(HWND hWnd, HTHEME htheme)
{
    INT btnHeight;
    WINDOWINFO wi = {sizeof(wi)};

    if (!GetWindowInfo(hWnd, &wi))
        return;
    btnHeight = GetSystemMetrics(wi.dwExStyle & WS_EX_TOOLWINDOW ? SM_CYSMCAPTION : SM_CYCAPTION);

    ThemeCalculateCaptionButtonsPosEx(&wi, hWnd, htheme, btnHeight);
}

static COLORREF
ThemeDarkCaptionColor(BOOL active)
{
    return active ? RGB(28, 32, 40) : RGB(39, 43, 51);
}

static COLORREF
ThemeLiftColor(COLORREF color, INT lift)
{
    return RGB(min(255, GetRValue(color) + lift),
               min(255, GetGValue(color) + lift),
               min(255, GetBValue(color) + lift));
}

static void
ThemeFillSolidRect(HDC hDC, const RECT *rect, COLORREF color)
{
    HBRUSH brush = CreateSolidBrush(color);

    if (brush)
    {
        FillRect(hDC, rect, brush);
        DeleteObject(brush);
    }
}

static BOOL
ThemeDrawCaptionGlyph(HWND hwnd, HDC hDC, const RECT *rect, UINT baseId, INT shade, UINT dpi)
{
    static const struct
    {
        UINT MinDpi;
        INT Size;
    } glyphFrames[] = { { 192, 28 }, { 144, 24 }, { 120, 20 }, { 0, 16 }, { 0, 12 } };
    INT height = rect->bottom - rect->top;
    INT size, i;
    HICON icon;

    for (i = 0; i < ARRAYSIZE(glyphFrames) - 1; i++)
    {
        if (dpi >= glyphFrames[i].MinDpi && glyphFrames[i].Size <= height)
            break;
    }
    size = glyphFrames[i].Size;

    icon = LoadImageW(hDllInst, MAKEINTRESOURCEW(baseId + shade), IMAGE_ICON, size, size, LR_SHARED);
    if (!icon)
        return FALSE;

    return DrawIconEx(hDC, (rect->left + rect->right - size) / 2, (rect->top + rect->bottom - size) / 2,
                      icon, size, size, 0, NULL, DI_NORMAL |
                      (baseId == IDI_CAPTION_HELP && hwnd && (UXTHEME_NonClientAttributes(hwnd) & WTNCA_NOMIRRORHELP)
                           ? DI_NOMIRROR : 0));
}

static void
ThemeDrawCaptionGlyphButton(PDRAW_CONTEXT pcontext,
                            CAPTIONBUTTON buttonId,
                            INT iStateId,
                            const RECT *rect,
                            COLORREF background,
                            BOOL fillNormal,
                            UINT dpi)
{
    static const COLORREF foregrounds[] = { RGB(255, 255, 255), RGB(160, 160, 160), RGB(105, 105, 105),
                                            RGB(0, 0, 0), RGB(146, 146, 146), RGB(224, 224, 224) };
    UINT glyphId = 0;
    INT shade = 0;
    COLORREF foreground;
    HPEN pen, oldPen;
    HBRUSH oldBrush;
    INT centerX, centerY, radius;
    BOOL fill = fillNormal;
    BOOL light = (GetRValue(background) * 299 + GetGValue(background) * 587 +
                  GetBValue(background) * 114) / 1000 >= 128;
    BOOL closeHighlight = FALSE;

    if (iStateId == BUTTON_HOT || iStateId == BUTTON_INACTIVE_HOT)
    {
        background = buttonId == CLOSEBUTTON ? RGB(196, 43, 28)
                     : light ? RGB(233, 233, 233) : ThemeLiftColor(background, CAPTION_BUTTON_HOT_LIFT);
        closeHighlight = buttonId == CLOSEBUTTON;
        fill = TRUE;
    }
    else if (iStateId == BUTTON_PRESSED || iStateId == BUTTON_INACTIVE_PRESSED)
    {
        background = buttonId == CLOSEBUTTON ? (light ? RGB(200, 64, 49) : RGB(176, 39, 25))
                     : light ? RGB(237, 237, 237) : ThemeLiftColor(background, CAPTION_BUTTON_PRESSED_LIFT);
        closeHighlight = buttonId == CLOSEBUTTON;
        fill = TRUE;
    }

    if (fill)
        ThemeFillSolidRect(pcontext->hDC, rect, background);

    if (iStateId == BUTTON_DISABLED || iStateId == BUTTON_INACTIVE_DISABLED)
        shade = 2;
    else if (!pcontext->Active && iStateId != BUTTON_INACTIVE_HOT &&
             iStateId != BUTTON_INACTIVE_PRESSED)
        shade = 1;
    if (light && !closeHighlight)
        shade += IDI_CAPTION_CLOSE_LIGHT - IDI_CAPTION_CLOSE;
    foreground = foregrounds[shade];

    switch (buttonId)
    {
    case CLOSEBUTTON:
        glyphId = IDI_CAPTION_CLOSE;
        break;
    case MAXBUTTON:
        glyphId = (pcontext->wi.dwStyle & WS_MAXIMIZE) ? IDI_CAPTION_RESTORE : IDI_CAPTION_MAX;
        break;
    case MINBUTTON:
        glyphId = (pcontext->wi.dwStyle & WS_MINIMIZE) ? IDI_CAPTION_RESTORE : IDI_CAPTION_MIN;
        break;
    case HELPBUTTON:
        glyphId = IDI_CAPTION_HELP;
        break;
    default:
        break;
    }
    if (glyphId && ThemeDrawCaptionGlyph(pcontext->hWnd, pcontext->hDC, rect, glyphId, shade, dpi))
        return;

    centerX = (rect->left + rect->right) / 2;
    centerY = (rect->top + rect->bottom) / 2;
    radius = min(rect->right - rect->left, rect->bottom - rect->top) / 5;
    if (radius < 3)
        radius = 3;

    pen = CreatePen(PS_SOLID, 1, foreground);
    if (!pen)
        return;
    oldPen = SelectObject(pcontext->hDC, pen);
    oldBrush = SelectObject(pcontext->hDC, GetStockObject(NULL_BRUSH));

    switch (buttonId)
    {
    case CLOSEBUTTON:
        MoveToEx(pcontext->hDC, centerX - radius, centerY - radius, NULL);
        LineTo(pcontext->hDC, centerX + radius + 1, centerY + radius + 1);
        MoveToEx(pcontext->hDC, centerX + radius, centerY - radius, NULL);
        LineTo(pcontext->hDC, centerX - radius - 1, centerY + radius + 1);
        break;

    case MAXBUTTON:
        if (pcontext->wi.dwStyle & WS_MAXIMIZE)
        {
            Rectangle(pcontext->hDC, centerX - radius + 2, centerY - radius - 1,
                       centerX + radius + 2, centerY + radius - 1);
            Rectangle(pcontext->hDC, centerX - radius - 2, centerY - radius + 2,
                       centerX + radius - 2, centerY + radius + 2);
        }
        else
        {
            Rectangle(pcontext->hDC, centerX - radius, centerY - radius,
                       centerX + radius + 1, centerY + radius + 1);
        }
        break;

    case MINBUTTON:
        MoveToEx(pcontext->hDC, centerX - radius, centerY + radius / 2, NULL);
        LineTo(pcontext->hDC, centerX + radius + 1, centerY + radius / 2);
        break;

    default:
        break;
    }

    SelectObject(pcontext->hDC, oldBrush);
    SelectObject(pcontext->hDC, oldPen);
    DeleteObject(pen);
}

static UINT
ThemeCaptionDpi(PDRAW_CONTEXT pcontext)
{
    UINT dpi = pcontext->theme ? MSSTYLES_GetThemeDPI((PTHEME_CLASS)pcontext->theme) : 0;

    return dpi ? dpi : 96;
}

static BOOL
ThemeUseCaptionGlyphs(HTHEME hTheme, INT iPartId, INT iStateId, COLORREF *background)
{
    static const INT minDpiIds[] = { TMT_MINDPI1, TMT_MINDPI2, TMT_MINDPI3, TMT_MINDPI4,
                                     TMT_MINDPI5, TMT_MINDPI6, TMT_MINDPI7 };
    UINT dpi = MSSTYLES_GetThemeDPI((PTHEME_CLASS)hTheme);
    INT selectType = IST_NONE, minDpi, i;
    COLORREF fill;

    BOOL composited = FALSE;
    if (ThemeRetainCaptionArtwork(dpi, GetThemeBool(hTheme, iPartId, iStateId, TMT_COMPOSITED, &composited)))
        return FALSE;
    if (SUCCEEDED(GetThemeEnumValue(hTheme, iPartId, iStateId, TMT_IMAGESELECTTYPE, &selectType)) &&
        selectType == IST_DPI)
    {
        for (i = 0; i < ARRAYSIZE(minDpiIds); i++)
        {
            if (SUCCEEDED(GetThemeInt(hTheme, iPartId, iStateId, minDpiIds[i], &minDpi)) &&
                minDpi > 96 && (UINT)minDpi <= dpi)
                return FALSE;
        }
    }
    if (FAILED(GetThemeColor(hTheme, WP_CAPTION, FS_ACTIVE, TMT_FILLCOLORHINT, &fill)))
        return FALSE;
    *background = fill;
    return TRUE;
}

static VOID
ThemeDrawCaptionGroupStart(PDRAW_CONTEXT pcontext, INT iPartId, INT iStateId, const RECT *prc)
{
    INT cx = prc->right - prc->left, cy = prc->bottom - prc->top, edge, i;
    RECT rc = { 0, 0, cx, cy };
    HBITMAP hbmp;
    HGDIOBJ old;
    HDC hdcMem;
    SIZE size;
    BOOL composited;

    /* Opaque caption buttons already have complete left and right edges. */
    if (SUCCEEDED(GetThemeBool(pcontext->theme, iPartId, iStateId, TMT_COMPOSITED, &composited)) &&
        !composited)
        goto plain;
    if (FAILED(GetThemePartSize(pcontext->theme, NULL, iPartId, 0, NULL, TS_MIN, &size)) || size.cx <= 0)
        goto plain;
    edge = MulDiv(CAPTION_BUTTON_EDGE_UNITS, cx, size.cx);
    if (edge <= 0 || edge * 2 > cx)
        goto plain;

    hdcMem = CreateCompatibleDC(pcontext->hDC);
    hbmp = hdcMem ? CreateCompatibleBitmap(pcontext->hDC, cx, cy) : NULL;
    if (!hbmp)
    {
        if (hdcMem)
            DeleteDC(hdcMem);
        goto plain;
    }
    old = SelectObject(hdcMem, hbmp);
    for (i = 0; i < cx; i++)
        BitBlt(hdcMem, cx - 1 - i, 0, 1, cy, pcontext->hDC, prc->left + i, prc->top, SRCCOPY);
    DrawThemeBackground(pcontext->theme, pcontext->hDC, iPartId, iStateId, prc, NULL);
    DrawThemeBackground(pcontext->theme, hdcMem, iPartId, iStateId, &rc, NULL);
    for (i = 0; i < edge; i++)
        BitBlt(pcontext->hDC, prc->left + i, prc->top, 1, cy, hdcMem, cx - 1 - i, 0, SRCCOPY);
    SelectObject(hdcMem, old);
    DeleteObject(hbmp);
    DeleteDC(hdcMem);
    return;

plain:
    DrawThemeBackground(pcontext->theme, pcontext->hDC, iPartId, iStateId, prc, NULL);
}

static void
ThemeDrawCaptionButton(PDRAW_CONTEXT pcontext,
                       RECT* prcCurrent,
                       CAPTIONBUTTON buttonId,
                       INT iStateId)
{
    INT iPartId;
    HMENU SysMenu;
    UINT MenuState;
    COLORREF background;
    PWND_DATA pwndData = ThemeGetWndData(pcontext->hWnd);
    if (!pwndData)
        return;
    if (buttonId > HELPBUTTON || IsRectEmpty(&pwndData->rcCaptionButtons[buttonId]))
        return;

    switch(buttonId)
    {
    case CLOSEBUTTON:
        SysMenu = GetSystemMenu(pcontext->hWnd, FALSE);
        MenuState = GetMenuState(SysMenu, SC_CLOSE, MF_BYCOMMAND);
        if (!(pcontext->wi.dwStyle & WS_SYSMENU) || (MenuState & (MF_GRAYED | MF_DISABLED)) || (GetClassLongPtrW(pcontext->hWnd, GCL_STYLE) & CS_NOCLOSE))
        {
            iStateId = (pcontext->Active ? BUTTON_DISABLED : BUTTON_INACTIVE_DISABLED);
        }

        iPartId = pcontext->wi.dwExStyle & WS_EX_TOOLWINDOW ? WP_SMALLCLOSEBUTTON : WP_CLOSEBUTTON;
        break;

    case MAXBUTTON:
        if (!(pcontext->wi.dwStyle & WS_MAXIMIZEBOX))
        {
            if (!(pcontext->wi.dwStyle & WS_MINIMIZEBOX))
                return;
            else
                iStateId = (pcontext->Active ? BUTTON_DISABLED : BUTTON_INACTIVE_DISABLED);
        }

        iPartId = pcontext->wi.dwStyle & WS_MAXIMIZE ? WP_RESTOREBUTTON : WP_MAXBUTTON;
        break;

    case MINBUTTON:
        if (!(pcontext->wi.dwStyle & WS_MINIMIZEBOX))
        {
            if (!(pcontext->wi.dwStyle & WS_MAXIMIZEBOX))
                return;
            else
                iStateId = (pcontext->Active ? BUTTON_DISABLED : BUTTON_INACTIVE_DISABLED);
        }

        iPartId = pcontext->wi.dwStyle & WS_MINIMIZE ? WP_RESTOREBUTTON : WP_MINBUTTON;
        break;

    case HELPBUTTON:
        iPartId = WP_HELPBUTTON;
        break;

    default:
        return;
    }

    if (prcCurrent)
    {
        const RECT *ButtonRect = &pwndData->rcCaptionButtons[buttonId];

        if (pwndData->CaptionButtonLeft[buttonId])
            prcCurrent->left = max(prcCurrent->left, ButtonRect->right);
        else
            prcCurrent->right = min(prcCurrent->right, ButtonRect->left);
    }

    if (pcontext->CompositorButtons && buttonId != HELPBUTTON)
        return;

    if (pcontext->DarkMode)
        ThemeDrawCaptionGlyphButton(pcontext, buttonId, iStateId,
                                    &pwndData->rcCaptionButtons[buttonId],
                                    ThemeDarkCaptionColor(pcontext->Active ||
                                                          UXTHEME_HasStableDarkFrame(pcontext->hWnd)),
                                    TRUE, ThemeCaptionDpi(pcontext));
    else if (ThemeUseCaptionGlyphs(pcontext->theme, iPartId, iStateId, &background) ||
             (iPartId == WP_CLOSEBUTTON &&
              !IsRectEmpty(&pwndData->rcCaptionButtons[HELPBUTTON]) &&
              ThemeHasCompositedFrame() &&
              !ThemeCaptionIsLight(pcontext->theme) &&
              SUCCEEDED(GetThemeColor(pcontext->theme, WP_CAPTION, FS_ACTIVE, TMT_FILLCOLORHINT, &background))))
        ThemeDrawCaptionGlyphButton(pcontext, buttonId, iStateId,
                                    &pwndData->rcCaptionButtons[buttonId], background, FALSE,
                                    ThemeCaptionDpi(pcontext));
    else if (iPartId == WP_CLOSEBUTTON && !(pcontext->wi.dwStyle & (WS_MINIMIZEBOX | WS_MAXIMIZEBOX)))
        ThemeDrawCaptionGroupStart(pcontext, iPartId, iStateId, &pwndData->rcCaptionButtons[buttonId]);
    else
        DrawThemeBackground(pcontext->theme, pcontext->hDC, iPartId, iStateId,
                            &pwndData->rcCaptionButtons[buttonId], NULL);
}

static DWORD
ThemeGetButtonState(DWORD htCurrect, DWORD htHot, DWORD htDown, BOOL Active)
{
    if (htHot == htCurrect)
        return (Active ? BUTTON_HOT : BUTTON_INACTIVE_HOT);
    if (htDown == htCurrect)
        return (Active ? BUTTON_PRESSED : BUTTON_INACTIVE_PRESSED);

    return (Active ? BUTTON_NORMAL : BUTTON_INACTIVE);
}

static BOOL
ThemeDwmHasCaptionButtons(HWND hWnd, const WINDOWINFO *wi)
{
    PWND_DATA pwndData;
    ULONG_PTR ExtendTop = 0;
    LONG ClientTop;

    if (!g_bThemeHooksActive)
        return FALSE;
    if ((wi->dwStyle & (WS_CAPTION | WS_SYSMENU)) != (WS_CAPTION | WS_SYSMENU))
        return FALSE;
    if (!(wi->dwExStyle & WS_EX_NOREDIRECTIONBITMAP))
    {
        ExtendTop = (ULONG_PTR)GetPropW(hWnd, DWM_PROP_BACKDROP_NC_EXTEND);
        if (ExtendTop <= 1 || !GetPropW(hWnd, DWM_PROP_FRAME_ALPHA))
            return FALSE;
    }
    pwndData = ThemeGetWndData(hWnd);
    if (!pwndData)
        return FALSE;
    if (IsRectEmpty(&pwndData->rcCaptionButtons[CLOSEBUTTON]))
        ThemeCalculateCaptionButtonsPos(hWnd, NULL);
    if (wi->dwExStyle & WS_EX_NOREDIRECTIONBITMAP)
        return TRUE;
    ClientTop = wi->rcClient.top - wi->rcWindow.top;
    if (ClientTop >= pwndData->rcCaptionButtons[CLOSEBUTTON].bottom)
        return FALSE;
    return (LONGLONG)ClientTop + (LONGLONG)(ExtendTop - 1) >=
           (LONGLONG)pwndData->rcCaptionButtons[CLOSEBUTTON].bottom;
}

static BOOL
ThemeDwmNativeButtons(HWND window, const WINDOWINFO *wi)
{
    return (wi->dwStyle & (WS_CHILD | WS_MINIMIZE | WS_CAPTION | WS_SYSMENU)) == (WS_CAPTION | WS_SYSMENU) &&
           wi->rcClient.top - wi->rcWindow.top > (LONG)wi->cyWindowBorders &&
           (!(wi->dwExStyle & WS_EX_STATICEDGE) || (wi->dwExStyle & WS_EX_DLGMODALFRAME)) &&
           GetPropW(window, DWM_PROP_AERO_GLASS) != NULL && !GetPropW(window, DWM_PROP_FRAME_ALPHA);
}

static BOOL
ThemeHasCustomCaptionInset(HWND hWnd, const WINDOWINFO *wi)
{
    return !(wi->dwStyle & WS_MINIMIZE) &&
           wi->rcClient.top - wi->rcWindow.top <= (LONG)wi->cyWindowBorders &&
           !ThemeDwmHasCaptionButtons(hWnd, wi);
}

static BOOL
ThemeDwmPublishCaptionButtons(HWND hWnd, const WINDOWINFO *wi, DWORD htHot, DWORD htDown)
{
    static const CAPTIONBUTTON Buttons[DWM_CAPTION_BUTTONS] = { CLOSEBUTTON, MAXBUTTON, MINBUTTON };
    static const DWORD HitTest[DWM_CAPTION_BUTTONS] = { HTCLOSE, HTMAXBUTTON, HTMINBUTTON };
    static const LPCWSTR Names[DWM_CAPTION_BUTTONS] =
    {
        DWM_PROP_CAPTION_CLOSE, DWM_PROP_CAPTION_MAXIMIZE, DWM_PROP_CAPTION_MINIMIZE
    };
    ULONG Spans[DWM_CAPTION_BUTTONS] = { 0 };
    ULONG Row = 0, State = 0;
    PWND_DATA pwndData;
    ULONG *Cache;
    const RECT *Rect;
    HMENU SysMenu;
    UINT i;

    pwndData = ThemeGetWndData(hWnd);
    if (!pwndData)
        return FALSE;
    Cache = pwndData->DwmCaption;
    if (ThemeDwmHasCaptionButtons(hWnd, wi) || ThemeDwmNativeButtons(hWnd, wi))
    {
        if (IsRectEmpty(&pwndData->rcCaptionButtons[CLOSEBUTTON]))
            ThemeCalculateCaptionButtonsPos(hWnd, NULL);
        Rect = &pwndData->rcCaptionButtons[CLOSEBUTTON];
        Row = DWM_CAPTION_PACK(Rect->top, Rect->bottom);
        State = DWM_CAPTION_STATE_VALID;
        if (GetPropW(hWnd, DWM_PROP_AERO_GLASS))
            State |= DWM_CAPTION_STATE_SPRITE;
        if (!(wi->dwStyle & (WS_MINIMIZEBOX | WS_MAXIMIZEBOX)) && !(wi->dwExStyle & WS_EX_CONTEXTHELP))
            State |= DWM_CAPTION_STATE_SINGLE;
        if (wi->dwStyle & WS_MAXIMIZE)
            State |= DWM_CAPTION_STATE_RESTORE;
        if (wi->dwExStyle & WS_EX_TOOLWINDOW)
            State |= DWM_CAPTION_STATE_TOOLWINDOW;
        for (i = 0; i < DWM_CAPTION_BUTTONS; i++)
        {
            Rect = &pwndData->rcCaptionButtons[Buttons[i]];
            if (IsRectEmpty(Rect))
                continue;
            if (Buttons[i] != CLOSEBUTTON &&
                ((wi->dwExStyle & WS_EX_TOOLWINDOW) || !(wi->dwStyle & (WS_MINIMIZEBOX | WS_MAXIMIZEBOX))))
                continue;
            if (pwndData->CaptionButtonLeft[Buttons[i]])
            {
                Spans[i] = DWM_CAPTION_PACK(Rect->left, Rect->right);
            }
            else
            {
                LONG Width = wi->rcWindow.right - wi->rcWindow.left;

                Spans[i] = DWM_CAPTION_PACK(Width - Rect->right, Width - Rect->left);
            }
            if (!pwndData->CaptionButtonLeft[Buttons[i]] != !!(wi->dwExStyle & WS_EX_LAYOUTRTL))
                State |= DWM_CAPTION_STATE_RIGHT(i);
            if (htHot == HitTest[i])
                State |= DWM_CAPTION_STATE_HOT(i);
            if (htDown == HitTest[i])
                State |= DWM_CAPTION_STATE_PRESSED(i);
        }
        SysMenu = GetSystemMenu(hWnd, FALSE);
        if ((GetMenuState(SysMenu, SC_CLOSE, MF_BYCOMMAND) & (MF_GRAYED | MF_DISABLED)) ||
            (GetClassLongPtrW(hWnd, GCL_STYLE) & CS_NOCLOSE))
            State |= DWM_CAPTION_STATE_DISABLED(DWM_CAPTION_BUTTON_CLOSE);
        if (!(wi->dwStyle & WS_MAXIMIZEBOX))
            State |= DWM_CAPTION_STATE_DISABLED(DWM_CAPTION_BUTTON_MAXIMIZE);
        if (!(wi->dwStyle & WS_MINIMIZEBOX))
            State |= DWM_CAPTION_STATE_DISABLED(DWM_CAPTION_BUTTON_MINIMIZE);
    }

    if (!Row || !Spans[DWM_CAPTION_BUTTON_CLOSE])
        State = 0;
    if (Cache[DWM_CAPTION_BUTTONS + 1] &&
        (!State || Cache[DWM_CAPTION_BUTTONS] != Row || memcmp(Cache, Spans, sizeof(Spans))) &&
        !ThemeCaptionCommitProperty(hWnd, &Cache[DWM_CAPTION_BUTTONS + 1], DWM_PROP_CAPTION_STATE, 0))
        return FALSE;
    for (i = 0; i < DWM_CAPTION_BUTTONS; i++)
    {
        if (!ThemeCaptionCommitProperty(hWnd, &Cache[i], Names[i], Spans[i]))
            return FALSE;
    }
    if (!ThemeCaptionCommitProperty(hWnd, &Cache[DWM_CAPTION_BUTTONS], DWM_PROP_CAPTION_ROW, Row))
        return FALSE;
    if (!ThemeCaptionCommitProperty(hWnd, &Cache[DWM_CAPTION_BUTTONS + 1], DWM_PROP_CAPTION_STATE, State))
    {
        ThemeCaptionCommitProperty(hWnd, &Cache[DWM_CAPTION_BUTTONS + 1], DWM_PROP_CAPTION_STATE, 0);
        return FALSE;
    }
    return State != 0;
}

static THEME_CAPTION_INPUT
ThemeCurrentCaptionInput(HWND Window)
{
    PWND_DATA Data = ThemeGetWndData(Window);

    if (!Data)
        return ThemeCaptionInput(HTNOWHERE, HTNOWHERE, FALSE);
    return ThemeCaptionInput(Data->lastHitTest, Data->TrackingButton,
                             Data->TrackingButton && GetCapture() == Window);
}

void
ThemeDwmUpdateCaptionButtons(HWND hWnd)
{
    WINDOWINFO wi = { sizeof(wi) };
    THEME_CAPTION_INPUT Input;

    if (!GetWindowInfo(hWnd, &wi))
        return;
    Input = ThemeCurrentCaptionInput(hWnd);
    ThemeDwmPublishCaptionButtons(hWnd, &wi, Input.Hot, Input.Down);
}

void
ThemeDwmRepaintCaptionButtons(HWND hWnd)
{
    if (GetAncestor(hWnd, GA_ROOT) != hWnd ||
        (!(GetWindowLongW(hWnd, GWL_EXSTYLE) & WS_EX_NOREDIRECTIONBITMAP) &&
         (ULONG_PTR)GetPropW(hWnd, DWM_PROP_BACKDROP_NC_EXTEND) <= 1 &&
         !GetPropW(hWnd, DWM_PROP_CAPTION_STATE)))
        return;
    ThemeDwmUpdateCaptionButtons(hWnd);
}

BOOL WINAPI
ThemeDwmDrawCaptionButton(HDC hDC, const RECT *prc, UINT Button, ULONG State, BOOL Active, BOOL Dark)
{
    static const CAPTIONBUTTON Buttons[DWM_CAPTION_BUTTONS] = { CLOSEBUTTON, MAXBUTTON, MINBUTTON };
    DRAW_CONTEXT context;
    HTHEME hTheme;
    INT iPart, iState;
    COLORREF Background;
    DPI_AWARENESS_CONTEXT OldContext;
    UINT Dpi;

    if (!hDC || !prc || Button >= DWM_CAPTION_BUTTONS)
        return FALSE;

    if (State & DWM_CAPTION_STATE_DISABLED(Button))
        iState = Active ? BUTTON_DISABLED : BUTTON_INACTIVE_DISABLED;
    else if (State & DWM_CAPTION_STATE_PRESSED(Button))
        iState = Active ? BUTTON_PRESSED : BUTTON_INACTIVE_PRESSED;
    else if (State & DWM_CAPTION_STATE_HOT(Button))
        iState = Active ? BUTTON_HOT : BUTTON_INACTIVE_HOT;
    else
        iState = Active ? BUTTON_NORMAL : BUTTON_INACTIVE;

    UXTHEME_LoadThemeIfChanged();
    OldContext = SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_SYSTEM_AWARE);
    hTheme = UXTHEME_OpenNcThemeData(NULL, L"WINDOW", OTD_NONCLIENT);
    if (OldContext)
        SetThreadDpiAwarenessContext(OldContext);
    if (Dark && ThemeCaptionIsLight(hTheme))
    {
        if (hTheme)
            CloseThemeData(hTheme);
        ZeroMemory(&context, sizeof(context));
        context.hDC = hDC;
        context.Active = Active;
        context.DarkMode = TRUE;
        context.wi.dwStyle = WS_CAPTION | WS_SYSMENU | ((State & DWM_CAPTION_STATE_RESTORE) ? WS_MAXIMIZE : 0);
        context.wi.dwExStyle = (State & DWM_CAPTION_STATE_TOOLWINDOW) ? WS_EX_TOOLWINDOW : 0;
        OldContext = SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_SYSTEM_AWARE);
        Dpi = GetDpiForSystem();
        if (OldContext)
            SetThreadDpiAwarenessContext(OldContext);
        ThemeDrawCaptionGlyphButton(&context, Buttons[Button], iState, prc,
                                    ThemeDarkCaptionColor(context.Active), TRUE, Dpi);
        return TRUE;
    }

    switch (Buttons[Button])
    {
    case CLOSEBUTTON:
        iPart = ((State & DWM_CAPTION_STATE_TOOLWINDOW) ||
                 (State & DWM_CAPTION_STATE_SPRITE && State & DWM_CAPTION_STATE_SINGLE)) ? WP_SMALLCLOSEBUTTON : WP_CLOSEBUTTON;
        break;
    case MAXBUTTON:
        iPart = (State & DWM_CAPTION_STATE_RESTORE) ? WP_RESTOREBUTTON : WP_MAXBUTTON;
        break;
    default:
        iPart = WP_MINBUTTON;
        break;
    }

    if (!hTheme)
        return FALSE;
    if (ThemeUseCaptionGlyphs(hTheme, iPart, iState, &Background))
    {
        ZeroMemory(&context, sizeof(context));
        context.hDC = hDC;
        context.Active = Active;
        context.wi.dwStyle = WS_CAPTION | WS_SYSMENU | ((State & DWM_CAPTION_STATE_RESTORE) ? WS_MAXIMIZE : 0);
        context.wi.dwExStyle = (State & DWM_CAPTION_STATE_TOOLWINDOW) ? WS_EX_TOOLWINDOW : 0;
        ThemeDrawCaptionGlyphButton(&context, Buttons[Button], iState, prc, Background, FALSE,
                                    MSSTYLES_GetThemeDPI((PTHEME_CLASS)hTheme));
    }
    else if (iPart == WP_CLOSEBUTTON &&
        (State & DWM_CAPTION_STATE_DISABLED(DWM_CAPTION_BUTTON_MAXIMIZE)) &&
        (State & DWM_CAPTION_STATE_DISABLED(DWM_CAPTION_BUTTON_MINIMIZE)))
    {
        ZeroMemory(&context, sizeof(context));
        context.hDC = hDC;
        context.theme = hTheme;
        ThemeDrawCaptionGroupStart(&context, iPart, iState, prc);
    }
    else
    {
        DrawThemeBackground(hTheme, hDC, iPart, iState, prc, NULL);
    }
    CloseThemeData(hTheme);
    return TRUE;
}

BOOL WINAPI
ThemeDwmDefWindowProc(HWND hWnd, UINT Msg, WPARAM wParam, LPARAM lParam, LRESULT *plResult)
{
    TRACKMOUSEEVENT tme;
    PWND_DATA pwndData;
    WINDOWINFO wi;
    POINT Point;
    LRESULT Button;

    if (!plResult || (Msg != WM_NCHITTEST && Msg != WM_NCMOUSEMOVE && Msg != WM_NCMOUSELEAVE))
        return FALSE;
    wi.cbSize = sizeof(wi);
    if (!GetWindowInfo(hWnd, &wi) || !ThemeDwmHasCaptionButtons(hWnd, &wi))
        return FALSE;

    if (Msg == WM_NCHITTEST)
    {
        Point.x = GET_X_LPARAM(lParam);
        Point.y = GET_Y_LPARAM(lParam);
        Button = ThemeHitTestCaptionButtons(hWnd, &wi, Point);
        if (Button == HTNOWHERE)
            return FALSE;
        *plResult = Button;
        return TRUE;
    }

    pwndData = ThemeGetWndData(hWnd);
    Button = (Msg == WM_NCMOUSEMOVE && HT_ISBUTTON(wParam)) ? (LRESULT)wParam : HTNOWHERE;
    if (!pwndData || (DWORD)Button == pwndData->lastHitTest)
        return FALSE;

    if (Button != HTNOWHERE)
    {
        tme.cbSize = sizeof(tme);
        tme.dwFlags = TME_LEAVE | TME_NONCLIENT;
        tme.hwndTrack = hWnd;
        tme.dwHoverTime = 0;
        TrackMouseEvent(&tme);
    }

    if (HT_ISBUTTON(Button) || HT_ISBUTTON(pwndData->lastHitTest))
        ThemeDwmPublishCaptionButtons(hWnd, &wi, (DWORD)Button, 0);
    pwndData->lastHitTest = (DWORD)Button;
    return FALSE;
}

static void
ThemeDrawCaption(PDRAW_CONTEXT pcontext, RECT* prcCurrent, DWORD htHot, DWORD htDown);

static BOOL
ThemeHasCustomTopCaption(const WINDOWINFO *wi)
{
    return !(wi->dwStyle & WS_MINIMIZE) &&
           wi->rcClient.top - wi->rcWindow.top <= (LONG)wi->cyWindowBorders;
}

static BOOL
ThemeHasGlassFrame(PDRAW_CONTEXT pcontext)
{
    return GetPropW(pcontext->hWnd, DWM_PROP_FRAME_ALPHA) != NULL &&
           ThemeHasCustomTopCaption(&pcontext->wi);
}

/* Used only from mouse event handlers */
static void
ThemeDrawCaptionButtons(PDRAW_CONTEXT pcontext, DWORD htHot, DWORD htDown)
{
    RECT rcCurrent = pcontext->wi.rcWindow;

    if ((ThemeDwmHasCaptionButtons(pcontext->hWnd, &pcontext->wi) ||
         ThemeDwmNativeButtons(pcontext->hWnd, &pcontext->wi)) &&
        ThemeDwmPublishCaptionButtons(pcontext->hWnd, &pcontext->wi, htHot, htDown))
    {
        if (!(pcontext->wi.dwExStyle & WS_EX_CONTEXTHELP))
            return;
        pcontext->CompositorButtons = TRUE;
    }

    if (!pcontext->hDC)
        return;
    OffsetRect(&rcCurrent, -pcontext->wi.rcWindow.left, -pcontext->wi.rcWindow.top);
    ThemeStartBufferedPaint(pcontext, rcCurrent.right, pcontext->CaptionHeight);
    ThemeDrawCaption(pcontext, &rcCurrent, htHot, htDown);
    ThemeEndBufferedPaint(pcontext, 0, 0, rcCurrent.right, pcontext->CaptionHeight);
}

/* Used from WM_NCPAINT and WM_NCACTIVATE handlers */
static void
ThemeDrawCaption(PDRAW_CONTEXT pcontext, RECT* prcCurrent, DWORD htHot, DWORD htDown)
{
    RECT rcPart, rcContent;
    int iPart, iState;
    HICON hIcon;
    DWORD attributes = UXTHEME_NonClientAttributes(pcontext->hWnd);
    BOOL frameActive = pcontext->Active || UXTHEME_HasStableDarkFrame(pcontext->hWnd);
    POINT offset;

    // See also win32ss/user/ntuser/nonclient.c!UserDrawCaptionBar
    // and win32ss/user/ntuser/nonclient.c!UserDrawCaption
    if ((pcontext->wi.dwStyle & WS_SYSMENU) && !(pcontext->wi.dwExStyle & WS_EX_TOOLWINDOW) &&
        !(attributes & WTNCA_NODRAWICON))
        hIcon = UserGetWindowIcon(pcontext);
    else
        hIcon = NULL;

    /* Get the caption part and state id */
    if (pcontext->wi.dwStyle & WS_MINIMIZE)
        iPart = WP_MINCAPTION;
    else if (pcontext->wi.dwExStyle & WS_EX_TOOLWINDOW)
        iPart = WP_SMALLCAPTION;
    else if (pcontext->wi.dwStyle & WS_MAXIMIZE)
        iPart = WP_MAXCAPTION;
    else
        iPart = WP_CAPTION;

    iState = pcontext->Active ? FS_ACTIVE : FS_INACTIVE;

    /* Draw the caption background */
    {
        BOOL customTopCaption = ThemeHasCustomTopCaption(&pcontext->wi);

        rcPart = *prcCurrent;
        rcPart.bottom = rcPart.top + pcontext->CaptionHeight;
        prcCurrent->top = rcPart.bottom;
        if (ThemeHasGlassFrame(pcontext))
            FillRect(pcontext->hDC, &rcPart, GetStockObject(BLACK_BRUSH));
        else if (pcontext->DarkMode)
            ThemeFillSolidRect(pcontext->hDC, &rcPart, ThemeDarkCaptionColor(frameActive));
        else
        {
            BOOL transparent;
            COLORREF fill;
            if (SUCCEEDED(GetThemeBool(pcontext->theme, iPart, iState, TMT_TRANSPARENT, &transparent)) && transparent &&
                SUCCEEDED(GetThemeColor(pcontext->theme, iPart, iState, TMT_FILLCOLORHINT, &fill)))
                ThemeFillSolidRect(pcontext->hDC, &rcPart, fill);
            DrawThemeBackground(pcontext->theme, pcontext->hDC, iPart,
                                frameActive ? FS_ACTIVE : FS_INACTIVE, &rcPart, NULL);
            if ((attributes & WTNCA_NODRAWCAPTION) && GetPropW(pcontext->hWnd, DWM_PROP_AERO_GLASS))
            {
                RECT join;
                INT inset = max(0, pcontext->wi.rcClient.left - pcontext->wi.rcWindow.left);
                if (ThemeCaptionJoin(&rcPart, &join, inset, ThemeCaptionDpi(pcontext),
                                     (ULONG_PTR)GetPropW(pcontext->hWnd, DWM_PROP_BACKDROP_NC_EXTEND),
                                     GetPropW(pcontext->hWnd, DWM_PROP_FRAME_ALPHA) != NULL) &&
                    SUCCEEDED(GetThemeColor(pcontext->theme, iPart, iState, TMT_FILLCOLORHINT, &fill)))
                    ThemeFillSolidRect(pcontext->hDC, &join, fill);
            }
        }

        if (ThemeHasCustomCaptionInset(pcontext->hWnd, &pcontext->wi) || customTopCaption)
            return;
    }

    rcContent = rcPart;
    rcContent.top += ThemeGetMaximizedTopOverhang(&pcontext->wi);

    /* Add a padding around the objects of the caption */
    InflateRect(&rcPart, -(int)pcontext->wi.cyWindowBorders-BUTTON_GAP_SIZE,
                         -(int)pcontext->wi.cyWindowBorders-BUTTON_GAP_SIZE);

    /* Draw the caption buttons */
    if (pcontext->wi.dwStyle & WS_SYSMENU)
    {
        ThemeDrawCaptionButton(pcontext, &rcPart, CLOSEBUTTON,
                               ThemeGetButtonState(HTCLOSE, htHot, htDown, pcontext->Active));
        ThemeDrawCaptionButton(pcontext, &rcPart, MAXBUTTON,
                               ThemeGetButtonState(HTMAXBUTTON, htHot, htDown, pcontext->Active));
        ThemeDrawCaptionButton(pcontext, &rcPart, MINBUTTON,
                               ThemeGetButtonState(HTMINBUTTON, htHot, htDown, pcontext->Active));
        ThemeDrawCaptionButton(pcontext, &rcPart, HELPBUTTON,
                               ThemeGetButtonState(HTHELP, htHot, htDown, pcontext->Active));
    }

    rcContent.left = rcPart.left;
    rcContent.right = rcPart.right;

    if (SUCCEEDED(GetThemePosition(pcontext->theme, iPart, iState, TMT_OFFSET, &offset)))
    {
        UINT dpi = ThemeCaptionDpi(pcontext);
        rcContent.left += MulDiv(offset.x, dpi, 96);
        OffsetRect(&rcContent, 0, MulDiv(offset.y, dpi, 96));
    }

    /* Draw the icon */
    if (hIcon)
    {
        int IconHeight = GetSystemMetrics(SM_CYSMICON);
        int IconWidth = GetSystemMetrics(SM_CXSMICON);
        int IconTop = rcContent.top + (rcContent.bottom - rcContent.top - IconHeight) / 2;
        DrawIconEx(pcontext->hDC, rcContent.left, IconTop, hIcon, IconWidth, IconHeight, 0, NULL, DI_NORMAL);
        rcContent.left += IconWidth + 4;
    }

    rcContent.right -= 4;

    /* Draw the caption */
    if (!(attributes & WTNCA_NODRAWCAPTION))
        ThemeDrawCaptionText(pcontext, &rcContent, iPart, iState);
}

static void
ThemeDrawBorders(PDRAW_CONTEXT pcontext, RECT* prcCurrent)
{
    RECT rcPart;
    BOOL active = pcontext->Active ||
                  (GetPropW(pcontext->hWnd, immersive_dark_mode_propW) &&
                   GetPropW(pcontext->hWnd, DWM_PROP_CONTENT_BACKDROP)) ||
                  UXTHEME_HasStableDarkFrame(pcontext->hWnd);
    int iState = active ? FS_ACTIVE : FS_INACTIVE;
    COLORREF darkFrameColor = pcontext->DarkMode ? ThemeDarkCaptionColor(active) : 0;
    BOOL transparentBorder = ThemeHasGlassFrame(pcontext);

    /* Draw the bottom border */
    rcPart = *prcCurrent;
    rcPart.top = rcPart.bottom - pcontext->wi.cyWindowBorders;
    prcCurrent->bottom = rcPart.top;
    if (transparentBorder)
        FillRect(pcontext->hDC, &rcPart, GetStockObject(BLACK_BRUSH));
    else if (pcontext->DarkMode)
        ThemeFillSolidRect(pcontext->hDC, &rcPart, darkFrameColor);
    else
        DrawThemeBackground(pcontext->theme, pcontext->hDC, WP_FRAMEBOTTOM, iState, &rcPart, NULL);

    /* Draw the left border */
    rcPart = *prcCurrent;
    rcPart.right = rcPart.left + pcontext->wi.cxWindowBorders ;
    prcCurrent->left = rcPart.right;
    if (transparentBorder)
        FillRect(pcontext->hDC, &rcPart, GetStockObject(BLACK_BRUSH));
    else if (pcontext->DarkMode)
        ThemeFillSolidRect(pcontext->hDC, &rcPart, darkFrameColor);
    else
        DrawThemeBackground(pcontext->theme, pcontext->hDC, WP_FRAMELEFT, iState, &rcPart, NULL);

    /* Draw the right border */
    rcPart = *prcCurrent;
    rcPart.left = rcPart.right - pcontext->wi.cxWindowBorders;
    prcCurrent->right = rcPart.left;
    if (transparentBorder)
        FillRect(pcontext->hDC, &rcPart, GetStockObject(BLACK_BRUSH));
    else if (pcontext->DarkMode)
        ThemeFillSolidRect(pcontext->hDC, &rcPart, darkFrameColor);
    else
        DrawThemeBackground(pcontext->theme, pcontext->hDC, WP_FRAMERIGHT, iState, &rcPart, NULL);
}

static void
DrawClassicFrame(PDRAW_CONTEXT context, RECT* prcCurrent)
{
    if (GetPropW(context->hWnd, DWM_PROP_FRAME_ALPHA) != NULL)
    {
        RECT rcClient = context->wi.rcClient;

        FillRect(context->hDC, prcCurrent, GetStockObject(BLACK_BRUSH));
        OffsetRect(&rcClient, -context->wi.rcWindow.left, -context->wi.rcWindow.top);
        *prcCurrent = rcClient;
        return;
    }

    /* Draw outer edge */
    if (UserHasWindowEdge(context->wi.dwStyle, context->wi.dwExStyle))
    {
        DrawEdge(context->hDC, prcCurrent, EDGE_RAISED, BF_RECT | BF_ADJUST);
    }
    else if (context->wi.dwExStyle & WS_EX_STATICEDGE)
    {
        DrawEdge(context->hDC, prcCurrent, BDR_SUNKENINNER, BF_RECT | BF_ADJUST | BF_FLAT);
    }

    /* Firstly the "thick" frame */
    if (((context->wi.dwStyle & WS_THICKFRAME) ||
         ((context->wi.dwStyle & WS_CAPTION) == WS_CAPTION && GetSystemMetrics(SM_CXPADDEDBORDER))) &&
        !(context->wi.dwStyle & WS_MINIMIZE))
    {
        INT Width =
            (GetSystemMetrics(SM_CXFRAME) - GetSystemMetrics(SM_CXDLGFRAME)) *
            GetSystemMetrics(SM_CXBORDER) + GetSystemMetrics(SM_CXPADDEDBORDER);
        INT Height =
            (GetSystemMetrics(SM_CYFRAME) - GetSystemMetrics(SM_CYDLGFRAME)) *
            GetSystemMetrics(SM_CYBORDER) + GetSystemMetrics(SM_CXPADDEDBORDER);

        SelectObject(context->hDC, GetSysColorBrush(
                     context->Active ? COLOR_ACTIVEBORDER : COLOR_INACTIVEBORDER));

        /* Draw frame */
        PatBlt(context->hDC, prcCurrent->left, prcCurrent->top,
               prcCurrent->right - prcCurrent->left, Height, PATCOPY);
        PatBlt(context->hDC, prcCurrent->left, prcCurrent->top,
               Width, prcCurrent->bottom - prcCurrent->top, PATCOPY);
        PatBlt(context->hDC, prcCurrent->left, prcCurrent->bottom,
               prcCurrent->right - prcCurrent->left, -Height, PATCOPY);
        PatBlt(context->hDC, prcCurrent->right, prcCurrent->top,
               -Width, prcCurrent->bottom - prcCurrent->top, PATCOPY);

        InflateRect(prcCurrent, -Width, -Height);
    }

    /* Now the other bit of the frame */
    if (context->wi.dwStyle & (WS_DLGFRAME | WS_BORDER) || (context->wi.dwExStyle & WS_EX_DLGMODALFRAME))
    {
        INT Width = GetSystemMetrics(SM_CXBORDER);
        INT Height = GetSystemMetrics(SM_CYBORDER);

        SelectObject(context->hDC, GetSysColorBrush(
            (context->wi.dwExStyle & (WS_EX_DLGMODALFRAME | WS_EX_CLIENTEDGE)) ? COLOR_3DFACE :
            (context->wi.dwExStyle & WS_EX_STATICEDGE) ? COLOR_WINDOWFRAME :
            (context->wi.dwStyle & (WS_DLGFRAME | WS_THICKFRAME)) ? COLOR_3DFACE :
            COLOR_WINDOWFRAME));

        /* Draw frame */
        PatBlt(context->hDC, prcCurrent->left, prcCurrent->top,
               prcCurrent->right - prcCurrent->left, Height, PATCOPY);
        PatBlt(context->hDC, prcCurrent->left, prcCurrent->top,
               Width, prcCurrent->bottom - prcCurrent->top, PATCOPY);
        PatBlt(context->hDC, prcCurrent->left, prcCurrent->bottom,
               prcCurrent->right - prcCurrent->left, -Height, PATCOPY);
        PatBlt(context->hDC, prcCurrent->right, prcCurrent->top,
              -Width, prcCurrent->bottom - prcCurrent->top, PATCOPY);

        InflateRect(prcCurrent, -Width, -Height);
    }
}

static void ThemeDrawMenuBar(PDRAW_CONTEXT pcontext, RECT* prcCurrent)
{
    /* Let the window manager paint the menu */
    prcCurrent->top += PaintMenuBar(pcontext->hWnd,
                                    pcontext->hDC,
                                    pcontext->wi.cxWindowBorders,
                                    pcontext->wi.cxWindowBorders,
                                    prcCurrent->top,
                                    pcontext->Active);
}

static void ThemeRecordScrollBarPainted(PDRAW_CONTEXT pcontext, INT nBar, LONG idObject, DWORD dwStyle)
{
    PWND_DATA pwndData = ThemeGetWndData(pcontext->hWnd);
    SCROLLBARINFO sbi;
    RECT rc;

    if (!pwndData)
        return;

    pwndData->ScrollBarPainted[nBar] = FALSE;
    if (!(pcontext->wi.dwStyle & dwStyle))
        return;

    sbi.cbSize = sizeof(sbi);
    if (!GetScrollBarInfo(pcontext->hWnd, idObject, &sbi))
        return;

    rc = sbi.rcScrollBar;
    OffsetRect(&rc, -pcontext->wi.rcWindow.left, -pcontext->wi.rcWindow.top);
    pwndData->ScrollBarPainted[nBar] = RectVisible(pcontext->hDC, &rc);
}

static void ThemeDrawScrollBarsGrip(PDRAW_CONTEXT pcontext, RECT* prcCurrent)
{
    RECT rcPart;
    HWND hwndParent;
    RECT ParentClientRect;
    DWORD ParentStyle;

    rcPart = *prcCurrent;

    if (pcontext->wi.dwExStyle & WS_EX_LEFTSCROLLBAR)
       rcPart.right = rcPart.left + GetSystemMetrics(SM_CXVSCROLL);
    else
       rcPart.left = rcPart.right - GetSystemMetrics(SM_CXVSCROLL);

    rcPart.top = rcPart.bottom - GetSystemMetrics(SM_CYHSCROLL);

    FillRect(pcontext->hDC, &rcPart, GetSysColorBrush(COLOR_BTNFACE));

    hwndParent = GetParent(pcontext->hWnd);
    GetClientRect(hwndParent, &ParentClientRect);
    ParentStyle = GetWindowLongW(hwndParent, GWL_STYLE);

    if (HASSIZEGRIP(pcontext->wi.dwStyle, pcontext->wi.dwExStyle, ParentStyle, pcontext->wi.rcWindow, ParentClientRect))
    {
        int iState;
        if (pcontext->wi.dwExStyle & WS_EX_LEFTSCROLLBAR)
            iState = pcontext->wi.dwExStyle & WS_EX_LEFTSCROLLBAR;
        else
            iState = SZB_RIGHTALIGN;
        DrawThemeBackground(pcontext->scrolltheme, pcontext->hDC, SBP_SIZEBOX, iState, &rcPart, NULL);
    }
}

static void
ThemePaintWindow(PDRAW_CONTEXT pcontext, RECT* prcCurrent, BOOL bDoDoubleBuffering)
{
    if (!(pcontext->wi.dwStyle & WS_VISIBLE))
        return;

    if ((pcontext->wi.dwStyle & WS_CAPTION)==WS_CAPTION)
    {
        THEME_CAPTION_INPUT Input = { HTNOWHERE, HTNOWHERE };

        if (bDoDoubleBuffering)
        {
            Input = ThemeCurrentCaptionInput(pcontext->hWnd);
            if (ThemeDwmNativeButtons(pcontext->hWnd, &pcontext->wi) ||
                (GetPropW(pcontext->hWnd, DWM_PROP_AERO_GLASS) &&
                 ThemeDwmHasCaptionButtons(pcontext->hWnd, &pcontext->wi)))
            {
                pcontext->CompositorButtons = ThemeDwmPublishCaptionButtons(
                    pcontext->hWnd, &pcontext->wi, Input.Hot, Input.Down);
            }
            ThemeStartBufferedPaint(pcontext, prcCurrent->right, pcontext->CaptionHeight);
        }
        ThemeDrawCaption(pcontext, prcCurrent, Input.Hot, Input.Down);
        if (bDoDoubleBuffering)
            ThemeEndBufferedPaint(pcontext, 0, 0, prcCurrent->right, pcontext->CaptionHeight);
        ThemeDrawBorders(pcontext, prcCurrent);
    }
    else
    {
        DrawClassicFrame(pcontext, prcCurrent);
    }

    if (pcontext->wi.dwStyle & WS_MINIMIZE)
        return;

    if (HAS_MENU(pcontext->hWnd, pcontext->wi.dwStyle))
        ThemeDrawMenuBar(pcontext, prcCurrent);

    if (pcontext->wi.dwExStyle & WS_EX_CLIENTEDGE)
        DrawEdge(pcontext->hDC, prcCurrent, EDGE_SUNKEN, BF_RECT | BF_ADJUST);

    ThemeRecordScrollBarPainted(pcontext, SB_HORZ, OBJID_HSCROLL, WS_HSCROLL);
    ThemeRecordScrollBarPainted(pcontext, SB_VERT, OBJID_VSCROLL, WS_VSCROLL);

    if ((pcontext->wi.dwStyle & WS_HSCROLL) && IsScrollBarVisible(pcontext->hWnd, OBJID_HSCROLL))
        ThemeDrawScrollBar(pcontext, SB_HORZ , NULL);

    if ((pcontext->wi.dwStyle & WS_VSCROLL) && IsScrollBarVisible(pcontext->hWnd, OBJID_VSCROLL))
        ThemeDrawScrollBar(pcontext, SB_VERT, NULL);

    if ((pcontext->wi.dwStyle & (WS_HSCROLL|WS_VSCROLL)) == (WS_HSCROLL|WS_VSCROLL) &&
        IsScrollBarVisible(pcontext->hWnd, OBJID_HSCROLL) &&
        IsScrollBarVisible(pcontext->hWnd, OBJID_VSCROLL))
    {
        ThemeDrawScrollBarsGrip(pcontext, prcCurrent);
    }
}

/*
 * Message handlers
 */

static LRESULT
ThemeHandleNCPaint(HWND hWnd, HRGN hRgn, const BOOL *pActive)
{
    DRAW_CONTEXT context;
    RECT rcCurrent;

    ThemeInitDrawContext(&context, hWnd, hRgn);
    if (pActive)
        context.Active = *pActive;
    if (UXTHEME_HasStableDarkFrame(hWnd))
    {
        HANDLE brush = GetPropW(hWnd, DWM_PROP_BACKDROP_COLOR);

        if (brush != NULL && GetPropW(hWnd, DWM_PROP_BACKDROP_COLORIZATION) != brush)
            SetPropW(hWnd, DWM_PROP_BACKDROP_COLORIZATION, brush);
    }

    ThemeCalculateCaptionButtonsPosEx(&context.wi, hWnd, context.theme,
                                      context.CaptionHeight - context.wi.cyWindowBorders);
    if (context.hDC != NULL)
    {
        rcCurrent = context.wi.rcWindow;
        OffsetRect( &rcCurrent, -context.wi.rcWindow.left, -context.wi.rcWindow.top);

        ThemePaintWindow(&context, &rcCurrent, TRUE);
    }
    ThemeCleanupDrawContext(&context);

    return 0;
}

static LRESULT
ThemeHandleNcMouseMove(HWND hWnd, DWORD ht, POINT* pt)
{
    DRAW_CONTEXT context;
    TRACKMOUSEEVENT tme;
    DWORD style;
    PWND_DATA pwndData;

    /* First of all check if we have something to do here */
    style = GetWindowLongW(hWnd, GWL_STYLE);
    if ((style & (WS_CAPTION|WS_HSCROLL|WS_VSCROLL))==0)
        return 0;

    /* Get theme data for this window */
    pwndData = ThemeGetWndData(hWnd);
    if (pwndData == NULL)
        return 0;

    /* Begin tracking in the non client area if we are not tracking yet */
    tme.cbSize = sizeof(TRACKMOUSEEVENT);
    tme.dwFlags = TME_QUERY;
    tme.hwndTrack  = hWnd;
    TrackMouseEvent(&tme);
    if (tme.dwFlags != (TME_LEAVE | TME_NONCLIENT))
    {
        tme.hwndTrack  = hWnd;
        tme.dwFlags = TME_LEAVE | TME_NONCLIENT;
        TrackMouseEvent(&tme);
    }

    ThemeInitDrawContext(&context, hWnd, 0);
    if (context.wi.dwStyle & WS_SYSMENU)
    {
        if (HT_ISBUTTON(ht) || HT_ISBUTTON(pwndData->lastHitTest))
            ThemeDrawCaptionButtons(&context, ht, 0);
    }

   if (context.hDC != NULL && (context.wi.dwStyle & WS_HSCROLL) && pwndData->ScrollBarPainted[SB_HORZ])
   {
       if (ht == HTHSCROLL || pwndData->lastHitTest == HTHSCROLL)
           ThemeDrawScrollBar(&context, SB_HORZ , ht == HTHSCROLL ? pt : NULL);
   }

    if (context.hDC != NULL && (context.wi.dwStyle & WS_VSCROLL) && pwndData->ScrollBarPainted[SB_VERT])
    {
        if (ht == HTVSCROLL || pwndData->lastHitTest == HTVSCROLL)
            ThemeDrawScrollBar(&context, SB_VERT, ht == HTVSCROLL ? pt : NULL);
    }
    ThemeCleanupDrawContext(&context);

    pwndData->lastHitTest = ht;

    return 0;
}

static LRESULT
ThemeHandleNcMouseLeave(HWND hWnd)
{
    DRAW_CONTEXT context;
    DWORD style;
    PWND_DATA pwndData;

    /* First of all check if we have something to do here */
    style = GetWindowLongW(hWnd, GWL_STYLE);
    if ((style & (WS_CAPTION|WS_HSCROLL|WS_VSCROLL))==0)
        return 0;

    /* Get theme data for this window */
    pwndData = ThemeGetWndData(hWnd);
    if (pwndData == NULL)
        return 0;

    ThemeInitDrawContext(&context, hWnd, 0);
    if (context.wi.dwStyle & WS_SYSMENU && HT_ISBUTTON(pwndData->lastHitTest))
        ThemeDrawCaptionButtons(&context, 0, 0);

   if (context.hDC != NULL && (context.wi.dwStyle & WS_HSCROLL) && pwndData->lastHitTest == HTHSCROLL && pwndData->ScrollBarPainted[SB_HORZ])
        ThemeDrawScrollBar(&context, SB_HORZ,  NULL);

    if (context.hDC != NULL && (context.wi.dwStyle & WS_VSCROLL) && pwndData->lastHitTest == HTVSCROLL && pwndData->ScrollBarPainted[SB_VERT])
        ThemeDrawScrollBar(&context, SB_VERT, NULL);

    ThemeCleanupDrawContext(&context);

    pwndData->lastHitTest = HTNOWHERE;

    return 0;
}

static VOID
ThemeRedrawTrackedButton(HWND Window, UINT Hit, UINT Tracking)
{
    DRAW_CONTEXT Context;
    PWND_DATA Data;
    THEME_CAPTION_INPUT Input;

    if (!IsWindow(Window) || !(Data = ThemeGetWndData(Window)))
        return;
    Data->lastHitTest = Hit;
    Data->TrackingButton = Tracking;
    Input = ThemeCaptionInput(Hit, Tracking, GetCapture() == Window);
    ThemeInitDrawContext(&Context, Window, 0);
    ThemeDrawCaptionButtons(&Context, Input.Hot, Input.Down);
    ThemeCleanupDrawContext(&Context);
}

static VOID
ThemeHandleButton(HWND hWnd, WPARAM wParam)
{
    MSG Msg;
    BOOL Activate = FALSE;
    WPARAM SCMsg;
    ULONG Style;
    UINT Hit = (UINT)wParam;

    Style = GetWindowLongW(hWnd, GWL_STYLE);
    if (!((Style & WS_CAPTION) && (Style & WS_SYSMENU)))
        return ;

    switch (wParam)
    {
        case HTCLOSE:
            SCMsg = SC_CLOSE;
            break;
        case HTMINBUTTON:
            if (!(Style & WS_MINIMIZEBOX))
                return;
            SCMsg = ((Style & WS_MINIMIZE) ? SC_RESTORE : SC_MINIMIZE);
            break;
        case HTMAXBUTTON:
            if (!(Style & WS_MAXIMIZEBOX))
                return;
            SCMsg = ((Style & WS_MAXIMIZE) ? SC_RESTORE : SC_MAXIMIZE);
            break;
        case HTHELP:
            SCMsg = SC_CONTEXTHELP;
            break;
        default :
            return;
    }

    SetCapture(hWnd);
    if (GetCapture() != hWnd)
        return;

    ThemeRedrawTrackedButton(hWnd, Hit, (UINT)wParam);
    while (GetCapture() == hWnd)
    {
        UINT Next;

        if (PeekMessageW(&Msg, NULL, WM_QUIT, WM_QUIT, PM_NOREMOVE) || GetCapture() != hWnd)
            break;
        if (!PeekMessageW(&Msg, hWnd, WM_CANCELMODE, WM_CANCELMODE, PM_REMOVE) &&
            !PeekMessageW(&Msg, hWnd, WM_MOUSEFIRST, WM_MOUSELAST, PM_REMOVE))
        {
            if (GetCapture() != hWnd || !WaitMessage())
                break;
            continue;
        }
        if (Msg.message == WM_QUIT)
        {
            PostQuitMessage((int)Msg.wParam);
            break;
        }
        if (GetCapture() != hWnd || Msg.message == WM_CANCELMODE)
            break;
        if (Msg.message != WM_MOUSEMOVE && Msg.message != WM_LBUTTONUP)
            continue;

        Next = (UINT)SendMessageW(hWnd, WM_NCHITTEST, 0, MAKELPARAM(Msg.pt.x, Msg.pt.y));
        if (GetCapture() != hWnd)
            break;
        if (Msg.message == WM_LBUTTONUP)
        {
            Activate = Next == wParam;
            Hit = Next;
            break;
        }

        if (Hit != Next)
        {
            Hit = Next;
            ThemeRedrawTrackedButton(hWnd, Hit, (UINT)wParam);
        }
    }

    ThemeRedrawTrackedButton(hWnd, Activate ? Hit : HTNOWHERE, HTNOWHERE);
    if (GetCapture() == hWnd && ReleaseCapture() && Activate && IsWindow(hWnd))
        SendMessageW(hWnd, WM_SYSCOMMAND, SCMsg, 0);
}

static LRESULT
DefWndNCHitTest(HWND hWnd, POINT Point)
{
    RECT WindowRect;
    POINT ClientPoint;
    WINDOWINFO wi;
    BOOL CustomCaption;

    wi.cbSize = sizeof(wi);
    GetWindowInfo(hWnd, &wi);
    CustomCaption = ThemeHasCustomCaptionInset(hWnd, &wi);

    if (!PtInRect(&wi.rcWindow, Point))
    {
        return HTNOWHERE;
    }
    if (!(wi.dwStyle & WS_MINIMIZE) && PtInRect(&wi.rcClient, Point))
        return HTCLIENT;
    WindowRect = wi.rcWindow;

    if (UserHasWindowEdge(wi.dwStyle, wi.dwExStyle))
    {
        LONG XSize, YSize;

        InflateRect(&WindowRect, -(int)wi.cxWindowBorders, -(int)wi.cyWindowBorders);
        XSize = GetSystemMetrics(SM_CXSIZE) * GetSystemMetrics(SM_CXBORDER);
        YSize = GetSystemMetrics(SM_CYSIZE) * GetSystemMetrics(SM_CYBORDER);
        if (!PtInRect(&WindowRect, Point))
        {
            BOOL ThickFrame;
            LRESULT Button;

            if (!CustomCaption && ThemeHasCompositedFrame() &&
                (Button = ThemeHitTestCaptionButtons(hWnd, &wi, Point)) != HTNOWHERE)
                return Button;
            ThickFrame = (wi.dwStyle & WS_THICKFRAME);
            if (Point.y < WindowRect.top &&
                !(!CustomCaption && ThickFrame && (wi.dwStyle & WS_CAPTION) == WS_CAPTION &&
                  Point.y >= WindowRect.top - GetSystemMetrics(SM_CXPADDEDBORDER)))
            {
                if (wi.dwStyle & WS_MINIMIZE)
                    return HTCAPTION;
                if (!ThickFrame)
                    return HTBORDER;
                if (Point.x < (WindowRect.left + XSize))
                    return HTTOPLEFT;
                if (Point.x >= (WindowRect.right - XSize))
                    return HTTOPRIGHT;
                return HTTOP;
            }
            if (Point.y >= WindowRect.bottom)
            {
                if (wi.dwStyle & WS_MINIMIZE)
                    return HTCAPTION;
                if (!ThickFrame)
                    return HTBORDER;
                if (Point.x < (WindowRect.left + XSize))
                    return HTBOTTOMLEFT;
                if (Point.x >= (WindowRect.right - XSize))
                    return HTBOTTOMRIGHT;
                return HTBOTTOM;
            }
            if (Point.x < WindowRect.left)
            {
                if (wi.dwStyle & WS_MINIMIZE)
                    return HTCAPTION;
                if (!ThickFrame)
                    return HTBORDER;
                if (Point.y < (WindowRect.top + YSize))
                    return HTTOPLEFT;
                if (Point.y >= (WindowRect.bottom - YSize))
                    return HTBOTTOMLEFT;
                return HTLEFT;
            }
            if (Point.x >= WindowRect.right)
            {
                if (wi.dwStyle & WS_MINIMIZE)
                    return HTCAPTION;
                if (!ThickFrame)
                    return HTBORDER;
                if (Point.y < (WindowRect.top + YSize))
                    return HTTOPRIGHT;
                if (Point.y >= (WindowRect.bottom - YSize))
                    return HTBOTTOMRIGHT;
                return HTRIGHT;
            }
        }
    }
    else
    {
        if (wi.dwExStyle & WS_EX_STATICEDGE)
            InflateRect(&WindowRect, -GetSystemMetrics(SM_CXBORDER),
                                     -GetSystemMetrics(SM_CYBORDER));
        if (!PtInRect(&WindowRect, Point))
            return HTBORDER;
    }

    if ((wi.dwStyle & WS_CAPTION) == WS_CAPTION && !CustomCaption)
    {
        if (wi.dwExStyle & WS_EX_TOOLWINDOW)
            WindowRect.top += GetSystemMetrics(SM_CYSMCAPTION);
        else
            WindowRect.top += GetSystemMetrics(SM_CYCAPTION);

        if (!PtInRect(&WindowRect, Point))
        {
            if (wi.dwStyle & WS_SYSMENU)
            {
                PWND_DATA pwndData = ThemeGetWndData(hWnd);

                if (!(wi.dwExStyle & WS_EX_TOOLWINDOW))
                {
                    // if (!(wi.dwExStyle & WS_EX_DLGMODALFRAME))
                    // FIXME: The real test should check whether there is
                    // an icon for the system window, and if so, do the
                    // rect.left increase.
                    // See win32ss/user/user32/windows/nonclient.c!DefWndNCHitTest
                    // and win32ss/user/ntuser/nonclient.c!GetNCHitEx which does
                    // the test better.
                        WindowRect.left += GetSystemMetrics(SM_CXSMICON);
                }

                if (pwndData)
                {
                    POINT pt = ThemeWindowPoint(&wi, Point);
                    if (PtInRect(&pwndData->rcCaptionButtons[CLOSEBUTTON], pt))
                        return HTCLOSE;
                    if (PtInRect(&pwndData->rcCaptionButtons[MAXBUTTON], pt))
                        return HTMAXBUTTON;
                    if (PtInRect(&pwndData->rcCaptionButtons[MINBUTTON], pt))
                        return HTMINBUTTON;
                    if (PtInRect(&pwndData->rcCaptionButtons[HELPBUTTON], pt))
                        return HTHELP;
                }
            }
            if (ThemeWindowPoint(&wi, Point).x < WindowRect.left - wi.rcWindow.left &&
                !(UXTHEME_NonClientAttributes(hWnd) & WTNCA_NOSYSMENU))
                return HTSYSMENU;
            return HTCAPTION;
        }
    }

    if (!(wi.dwStyle & WS_MINIMIZE))
    {
        HMENU menu;

        ClientPoint = Point;
        ScreenToClient(hWnd, &ClientPoint);
        GetClientRect(hWnd, &wi.rcClient);

        if (PtInRect(&wi.rcClient, ClientPoint))
        {
            return HTCLIENT;
        }

        if ((menu = GetMenu(hWnd)) && !(wi.dwStyle & WS_CHILD))
        {
            if (Point.x > 0 && Point.x < WindowRect.right && ClientPoint.y < 0)
                return HTMENU;
        }

        if (wi.dwExStyle & WS_EX_CLIENTEDGE)
        {
            InflateRect(&WindowRect, -2 * GetSystemMetrics(SM_CXBORDER),
                        -2 * GetSystemMetrics(SM_CYBORDER));
        }

        if ((wi.dwStyle & WS_VSCROLL) && (wi.dwStyle & WS_HSCROLL) &&
            (WindowRect.bottom - WindowRect.top) > GetSystemMetrics(SM_CYHSCROLL))
        {
            RECT ParentRect, TempRect = WindowRect, TempRect2 = WindowRect;
            HWND Parent = GetParent(hWnd);

            TempRect.bottom -= GetSystemMetrics(SM_CYHSCROLL);
            if ((wi.dwExStyle & WS_EX_LEFTSCROLLBAR) != 0)
                TempRect.right = TempRect.left + GetSystemMetrics(SM_CXVSCROLL);
            else
                TempRect.left = TempRect.right - GetSystemMetrics(SM_CXVSCROLL);
            if (PtInRect(&TempRect, Point))
                return HTVSCROLL;

            TempRect2.top = TempRect2.bottom - GetSystemMetrics(SM_CYHSCROLL);
            if ((wi.dwExStyle & WS_EX_LEFTSCROLLBAR) != 0)
                TempRect2.left += GetSystemMetrics(SM_CXVSCROLL);
            else
                TempRect2.right -= GetSystemMetrics(SM_CXVSCROLL);
            if (PtInRect(&TempRect2, Point))
                return HTHSCROLL;

            TempRect.top = TempRect2.top;
            TempRect.bottom = TempRect2.bottom;
            if (Parent)
                GetClientRect(Parent, &ParentRect);
            if (PtInRect(&TempRect, Point) && HASSIZEGRIP(wi.dwStyle, wi.dwExStyle,
                      GetWindowLongW(Parent, GWL_STYLE), wi.rcWindow, ParentRect))
            {
                if ((wi.dwExStyle & WS_EX_LEFTSCROLLBAR) != 0)
                    return HTBOTTOMLEFT;
                else
                    return HTBOTTOMRIGHT;
            }
        }
        else
        {
            if (wi.dwStyle & WS_VSCROLL)
            {
                RECT TempRect = WindowRect;

                if ((wi.dwExStyle & WS_EX_LEFTSCROLLBAR) != 0)
                    TempRect.right = TempRect.left + GetSystemMetrics(SM_CXVSCROLL);
                else
                    TempRect.left = TempRect.right - GetSystemMetrics(SM_CXVSCROLL);
                if (PtInRect(&TempRect, Point))
                    return HTVSCROLL;
            }
            else if (wi.dwStyle & WS_HSCROLL)
            {
                RECT TempRect = WindowRect;
                TempRect.top = TempRect.bottom - GetSystemMetrics(SM_CYHSCROLL);
                if (PtInRect(&TempRect, Point))
                    return HTHSCROLL;
            }
        }
    }

    return HTNOWHERE;
}

LRESULT CALLBACK
ThemeWndProc(HWND hWnd, UINT Msg, WPARAM wParam, LPARAM lParam, WNDPROC DefWndProc)
{
    switch(Msg)
    {
    case WM_NCPAINT:
    {
        DWORD dwLastError = GetLastError();
        LRESULT Result = ThemeHandleNCPaint(hWnd, (HRGN)wParam, NULL);
        ThemeDwmRepaintCaptionButtons(hWnd);
        SetLastError(dwLastError);
        return Result;
    }
    //
    // WM_NCUAHDRAWCAPTION : wParam are DC_* flags.
    //
    case WM_NCUAHDRAWCAPTION:
    //
    // WM_NCUAHDRAWFRAME : wParam is HDC, lParam are DC_ACTIVE and or DC_REDRAWHUNGWND.
    //
    case WM_NCUAHDRAWFRAME:
    case WM_NCACTIVATE:

        if (Msg == WM_NCACTIVATE && lParam == -1)
            return DefWndProc(hWnd, Msg, wParam, lParam);

        if ((GetWindowLongW(hWnd, GWL_STYLE) & WS_CAPTION) != WS_CAPTION)
            return TRUE;

    {
        DWORD dwLastError = GetLastError();
        BOOL Active = (wParam & DC_ACTIVE) != 0;
        ThemeHandleNCPaint(hWnd, (HRGN)1, Msg == WM_NCACTIVATE ? &Active : NULL);
        ThemeDwmRepaintCaptionButtons(hWnd);
        SetLastError(dwLastError);
        return TRUE;
    }
    case WM_NCMOUSEMOVE:
    {
        POINT Point;
        Point.x = GET_X_LPARAM(lParam);
        Point.y = GET_Y_LPARAM(lParam);
        return ThemeHandleNcMouseMove(hWnd, wParam, &Point);
    }
    case WM_NCMOUSELEAVE:
        return ThemeHandleNcMouseLeave(hWnd);
    case WM_NCLBUTTONDOWN:
        switch (wParam)
        {
            case HTMINBUTTON:
            case HTMAXBUTTON:
            case HTCLOSE:
            case HTHELP:
            {
                ThemeHandleButton(hWnd, wParam);
                return 0;
            }
            default:
                return DefWndProc(hWnd, Msg, wParam, lParam);
        }
    case WM_NCHITTEST:
    {
        POINT Point;
        Point.x = GET_X_LPARAM(lParam);
        Point.y = GET_Y_LPARAM(lParam);
        return DefWndNCHitTest(hWnd, Point);
    }
    case WM_GETTITLEBARINFOEX:
    {
        static const INT Child[] = { 5, 3, 2, 4 };
        PTITLEBARINFOEX Info = (PTITLEBARINFOEX)lParam;
        LRESULT Result = DefWndProc(hWnd, Msg, wParam, lParam);
        PWND_DATA pwndData;
        RECT rcWindow;
        INT i;

        if (!Result || !Info || (GetWindowLongW(hWnd, GWL_STYLE) & WS_CAPTION) != WS_CAPTION)
            return Result;
        pwndData = ThemeGetWndData(hWnd);
        if (!pwndData || !GetWindowRect(hWnd, &rcWindow))
            return Result;
        if (IsRectEmpty(&pwndData->rcCaptionButtons[CLOSEBUTTON]))
            ThemeCalculateCaptionButtonsPos(hWnd, NULL);
        for (i = CLOSEBUTTON; i <= HELPBUTTON; i++)
        {
            if (IsRectEmpty(&Info->rgrect[Child[i - CLOSEBUTTON]]) ||
                IsRectEmpty(&pwndData->rcCaptionButtons[i]))
                continue;
            Info->rgrect[Child[i - CLOSEBUTTON]] = pwndData->rcCaptionButtons[i];
            OffsetRect(&Info->rgrect[Child[i - CLOSEBUTTON]], rcWindow.left, rcWindow.top);
        }
        return Result;
    }
    case WM_SYSCOMMAND:
    {
        if ((wParam & 0xfff0) == SC_VSCROLL ||
            (wParam & 0xfff0) == SC_HSCROLL)
        {
            POINT Pt;
            Pt.x = (short)LOWORD(lParam);
            Pt.y = (short)HIWORD(lParam);
            NC_TrackScrollBar(hWnd, wParam, Pt);
            return 0;
        }
        else
        {
            return DefWndProc(hWnd, Msg, wParam, lParam);
        }
    }
    default:
        return DefWndProc(hWnd, Msg, wParam, lParam);
    }
}

static HDC
NCPreviewCapture(HDC hDC, const RECT *prc, ULONG **Bits)
{
    BITMAPINFO bmi;
    HBITMAP hbmp;
    HDC hdcCapture;

    ZeroMemory(&bmi, sizeof(bmi));
    bmi.bmiHeader.biSize = sizeof(bmi.bmiHeader);
    bmi.bmiHeader.biWidth = prc->right - prc->left;
    bmi.bmiHeader.biHeight = -(prc->bottom - prc->top);
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;
    if (bmi.bmiHeader.biWidth <= 0 || bmi.bmiHeader.biHeight >= 0)
        return NULL;

    hdcCapture = CreateCompatibleDC(hDC);
    if (!hdcCapture)
        return NULL;
    hbmp = CreateDIBSection(hDC, &bmi, DIB_RGB_COLORS, (PVOID *)Bits, NULL, 0);
    if (!hbmp)
    {
        DeleteDC(hdcCapture);
        return NULL;
    }
    SelectObject(hdcCapture, hbmp);
    BitBlt(hdcCapture, 0, 0, prc->right - prc->left, prc->bottom - prc->top, hDC, prc->left, prc->top, SRCCOPY);
    GdiFlush();
    return hdcCapture;
}

static VOID
NCPreviewRelease(HDC hdcCapture)
{
    HBITMAP hbmp;

    if (!hdcCapture)
        return;
    hbmp = (HBITMAP)GetCurrentObject(hdcCapture, OBJ_BITMAP);
    DeleteDC(hdcCapture);
    DeleteObject(hbmp);
}

static ULONG
NCPreviewCornerAlpha(LONG x, LONG y, LONG cx, LONG cy, LONG r)
{
    double dx, dy, Cover;

    dx = x < r ? (double)r - ((double)x + 0.5) : ((double)x + 0.5) - (double)(cx - r);
    dy = y < r ? (double)r - ((double)y + 0.5) : ((double)y + 0.5) - (double)(cy - r);
    Cover = (double)r - sqrt(dx * dx + dy * dy) + 0.5;
    if (Cover <= 0.0)
        return 0;
    if (Cover >= 1.0)
        return 255;
    return (ULONG)(Cover * 255.0);
}

static ULONG
NCPreviewCornerEdge(const ULONG *Bits, LONG cx, LONG cy, const RECT *prcClient, LONG r, LONG x, LONG y)
{
    BOOL Left = x < r, Top = y < r;
    LONG Width = Left ? prcClient->left : cx - prcClient->right, Lines, Index, Column, Next;
    ULONG Source = Bits[y * cx + x], Outer, Inner, Fill, Result = 0, Shift;
    double dx, dy, Depth, Fraction;
    const ULONG *Line;

    if (Width > r)
        Width = r;
    if (Width <= 0)
        return Source;
    dx = Left ? (double)r - ((double)x + 0.5) : ((double)x + 0.5) - (double)(cx - r);
    dy = Top ? (double)r - ((double)y + 0.5) : ((double)y + 0.5) - (double)(cy - r);
    Depth = (double)r - sqrt(dx * dx + dy * dy);
    if (Depth >= (double)Width + 0.5)
        return Source;
    Line = Bits + (Top ? r : cy - 1 - r) * cx;
    Fill = Line[Left ? Width - 1 : cx - Width] & 0x00FFFFFFu;
    for (Lines = Width; Lines > 0; --Lines)
    {
        if ((Line[Left ? Lines - 1 : cx - Lines] & 0x00FFFFFFu) != Fill)
            break;
    }
    if (Lines == 0 || Depth >= (double)Lines + 0.5)
        return Source;
    Depth -= 0.5;
    if (Depth < 0.0)
        Depth = 0.0;
    Index = (LONG)Depth;
    Fraction = Depth - (double)Index;
    Column = Left ? Index : cx - 1 - Index;
    Next = Left ? Index + 1 : cx - 2 - Index;
    Outer = Line[Column];
    Inner = Index + 1 < Lines ? Line[Next] : Source;
    for (Shift = 0; Shift < 32; Shift += 8)
    {
        double Channel = (double)((Outer >> Shift) & 0xFFu) * (1.0 - Fraction) +
                         (double)((Inner >> Shift) & 0xFFu) * Fraction;

        Result |= (ULONG)(Channel + 0.5) << Shift;
    }
    return Result;
}

static VOID
NCPreviewRoundCorners(HTHEME theme, HDC hDC, const RECT *prcWindow, const RECT *prcClient, HDC hdcUnder, ULONG *Under)
{
    LONG cx = prcWindow->right - prcWindow->left, cy = prcWindow->bottom - prcWindow->top;
    INT width;
    LONG r = DWM_CORNER_RADIUS_96, x, y, Corner;
    ULONG *Bits, Cover, s, d, Shift, Out;
    HDC hdcWindow;

    if (SUCCEEDED(GetThemeInt(theme, WP_CAPTION, FS_ACTIVE, TMT_ROUNDCORNERWIDTH, &width)))
        r = max(0, min(32, width / 2));
    r = MulDiv(r, GetDpiForSystem(), 96);
    if (r * 2 > cx)
        r = cx / 2;
    if (r * 2 > cy)
        r = cy / 2;
    if (r <= 0)
        return;

    hdcWindow = NCPreviewCapture(hDC, prcWindow, &Bits);
    if (!hdcWindow)
        return;

    for (Corner = 0; Corner < 4; Corner++)
    {
        LONG x0 = (Corner & 1) ? cx - r : 0, y0 = (Corner & 2) ? cy - r : 0;

        for (y = y0; y < y0 + r; y++)
        {
            for (x = x0; x < x0 + r; x++)
            {
                Cover = NCPreviewCornerAlpha(x, y, cx, cy, r);
                if (Cover == 0)
                    continue;
                s = NCPreviewCornerEdge(Bits, cx, cy, prcClient, r, x, y);
                d = Under[y * cx + x];
                Out = 0;
                for (Shift = 0; Shift < 24; Shift += 8)
                {
                    Out |= ((((s >> Shift) & 0xFFu) * Cover +
                             ((d >> Shift) & 0xFFu) * (255u - Cover)) / 255u) << Shift;
                }
                Under[y * cx + x] = Out;
            }
        }
        BitBlt(hDC, prcWindow->left + x0, prcWindow->top + y0, r, r, hdcUnder, x0, y0, SRCCOPY);
    }

    NCPreviewRelease(hdcWindow);
}

static
void
DrawWindowForNCPreview(
    _In_ HDC hDC,
    _In_ PDRAW_CONTEXT pcontext,
    _In_ INT left,
    _In_ INT top,
    _In_ INT right,
    _In_ INT bottom,
    _In_ INT clientAreaColor,
    _Out_opt_ LPRECT prcClient)
{
    if (!hDC)
        return;

    if (!pcontext)
        return;

    DWORD dwStyle = pcontext->wi.dwStyle;
    DWORD dwExStyle = pcontext->wi.dwExStyle;
    pcontext->CaptionHeight = pcontext->wi.cyWindowBorders + GetThemeSysSize(pcontext->theme, dwExStyle & WS_EX_TOOLWINDOW ? SM_CYSMSIZE : SM_CYSIZE);
    /* FIXME: still need to use ncmetrics from parameters for window border width */

    RECT rcWindowPrev = { pcontext->wi.rcWindow.left, pcontext->wi.rcWindow.top, pcontext->wi.rcWindow.right, pcontext->wi.rcWindow.bottom };
    RECT rcClientPrev = { pcontext->wi.rcClient.left, pcontext->wi.rcClient.top, pcontext->wi.rcClient.right, pcontext->wi.rcClient.bottom };
    RECT rcPreviewWindow = { left, top, right, bottom };
    ULONG *Under = NULL;
    HDC hdcUnder = IsCompositionActive() ? NCPreviewCapture(hDC, &rcPreviewWindow, &Under) : NULL;
    SetWindowPos(pcontext->hWnd, NULL, left, top, right - left, bottom - top, SWP_NOZORDER | SWP_NOACTIVATE | SWP_DRAWFRAME | SWP_NOCOPYBITS);
    RECT rcWindowNew = { left, top, right, bottom };
    pcontext->wi.rcWindow = rcWindowNew;

    BOOL hasVScrollBar = dwStyle & WS_VSCROLL;
    if (hasVScrollBar)
    {
        SCROLLINFO dummyScrollInfo;
        EnableScrollBar(pcontext->hWnd, SB_VERT, ESB_ENABLE_BOTH);

        dummyScrollInfo.cbSize = sizeof(dummyScrollInfo);
        dummyScrollInfo.fMask = SIF_DISABLENOSCROLL | SIF_POS | SIF_RANGE;
        dummyScrollInfo.nMin = 0;
        dummyScrollInfo.nMax = rcWindowNew.bottom - rcWindowNew.top;
        dummyScrollInfo.nPos = 0;
        SetScrollInfo(pcontext->hWnd, SB_VERT, &dummyScrollInfo, TRUE);
    }

    INT savedDC = SaveDC(hDC);
    OffsetViewportOrgEx(hDC, rcWindowNew.left, rcWindowNew.top, NULL);
    IntersectClipRect(hDC, 0, 0, right - left, bottom - top);

    INT offsetX = -rcWindowNew.left;
    INT offsetY = -rcWindowNew.top;
    OffsetRect(&rcWindowNew, offsetX, offsetY);
    ThemeCalculateCaptionButtonsPosEx(&pcontext->wi, pcontext->hWnd, pcontext->theme, pcontext->CaptionHeight - pcontext->wi.cyWindowBorders);

    INT leftBorderInset = pcontext->wi.cxWindowBorders;
    INT titleBarInset = pcontext->CaptionHeight; // + pcontext->wi.cyWindowBorders;
    INT rightBorderInset = pcontext->wi.cxWindowBorders;
    INT bottomBorderInset = pcontext->wi.cyWindowBorders;

    RECT rcClientNew = rcPreviewWindow;
    rcClientNew.left = min(right, left + leftBorderInset);
    rcClientNew.top = min(bottom, top + titleBarInset);
    rcClientNew.right = max(rcClientNew.left, right - rightBorderInset);
    rcClientNew.bottom = max(rcClientNew.top, bottom - bottomBorderInset);
    pcontext->wi.rcClient = rcClientNew;

    pcontext->wi.dwStyle &= ~(WS_HSCROLL | WS_VSCROLL);
    ThemePaintWindow(pcontext, &rcWindowNew, FALSE);
    pcontext->wi.dwStyle = dwStyle;

    if (hasVScrollBar && IsScrollBarVisible(pcontext->hWnd, OBJID_VSCROLL))
    {
        SCROLLBARINFO sbi;
        sbi.cbSize = sizeof(sbi);
        GetScrollBarInfo(pcontext->hWnd, OBJID_VSCROLL, &sbi);
        INT scWidth = sbi.rcScrollBar.right - sbi.rcScrollBar.left;

        sbi.rcScrollBar.right = rcClientNew.right;
        rcClientNew.right -= scWidth;
        sbi.rcScrollBar.left = rcClientNew.right;

        sbi.rcScrollBar.top = rcClientNew.top;
        sbi.rcScrollBar.bottom = rcClientNew.bottom;

        ThemeDrawScrollBarEx(pcontext, SB_VERT, &sbi, NULL);
    }
    pcontext->wi.rcClient = rcClientNew;

    OffsetRect(&rcClientNew, -pcontext->wi.rcWindow.left, -pcontext->wi.rcWindow.top);

    HBRUSH hbrWindow = GetThemeSysColorBrush(pcontext->theme, clientAreaColor);
    FillRect(hDC, &rcClientNew, hbrWindow);
    DeleteObject(hbrWindow);

    pcontext->wi.rcWindow = rcWindowPrev;
    pcontext->wi.rcClient = rcClientPrev;

    RestoreDC(hDC, savedDC);
    if (hdcUnder)
    {
        NCPreviewRoundCorners(pcontext->theme, hDC, &rcPreviewWindow, &rcClientNew, hdcUnder, Under);
        NCPreviewRelease(hdcUnder);
    }
    if (prcClient != NULL)
    {
        prcClient->left = rcClientNew.left;
        prcClient->top = rcClientNew.top;
        prcClient->right = rcClientNew.right;
        prcClient->bottom = rcClientNew.bottom;
        OffsetRect(prcClient, -offsetX, -offsetY);
    }
}

VOID
SetWindowResourceText(
    _In_ HWND hwnd,
    _In_ UINT uID)
{
    LPWSTR lpszDestBuf = NULL, lpszResourceString = NULL;
    size_t iStrSize = 0;

    /* When passing a zero-length buffer size, LoadString() returns
     * a read-only pointer buffer to the program's resource string. */
    iStrSize = LoadStringW(hDllInst, uID, (LPWSTR)&lpszResourceString, 0);

    if (lpszResourceString && ((lpszDestBuf = HeapAlloc(GetProcessHeap(), 0, (iStrSize + 1) * sizeof(WCHAR))) != NULL))
    {
        wcsncpy(lpszDestBuf, lpszResourceString, iStrSize);
        lpszDestBuf[iStrSize] = UNICODE_NULL; // NULL-terminate the string

        SetWindowTextW(hwnd, lpszDestBuf);
        HeapFree(GetProcessHeap(), 0, lpszDestBuf);
    }
}

HRESULT WINAPI DrawNCPreview(HDC hDC,
                             DWORD DNCP_Flag,
                             LPRECT prcPreview,
                             LPCWSTR pszThemeFileName,
                             LPCWSTR pszColorName,
                             LPCWSTR pszSizeName,
                             PNONCLIENTMETRICSW pncMetrics,
                             COLORREF* lpaRgbValues)
{
    WNDCLASSEXW DummyPreviewWindowClass;
    HWND hwndDummy = NULL;
    HRESULT hres;
    HTHEMEFILE hThemeFile = NULL;
    DRAW_CONTEXT context;
    LPWSTR szText;
    int len;
    HFONT textFont = NULL;
    HGDIOBJ oldFont = NULL;
    HTHEME hBtnTheme = NULL;

    ZeroMemory(&context, sizeof(context));

    /* Create a dummy window that will be used to trick the paint funtions */
    memset(&DummyPreviewWindowClass, 0, sizeof(DummyPreviewWindowClass));
    DummyPreviewWindowClass.cbSize = sizeof(DummyPreviewWindowClass);
    DummyPreviewWindowClass.lpszClassName = L"DummyPreviewWindowClass";
    DummyPreviewWindowClass.hbrBackground = (HBRUSH)(COLOR_WINDOW+1);
    DummyPreviewWindowClass.hInstance = hDllInst;
    DummyPreviewWindowClass.lpfnWndProc = DefWindowProcW;
    if (!RegisterClassExW(&DummyPreviewWindowClass))
    {
        ERR("NCPREVIEW: RegisterClassExW failed %lu\n", GetLastError());
        return E_FAIL;
    }

    hwndDummy = CreateWindowExW(WS_EX_DLGMODALFRAME, L"DummyPreviewWindowClass", NULL, WS_OVERLAPPEDWINDOW | WS_VSCROLL, 30, 30, 300, 150, 0, 0, hDllInst, NULL);
    if (!hwndDummy)
    {
        ERR("NCPREVIEW: CreateWindowExW failed %lu\n", GetLastError());
        hres = E_FAIL;
        goto cleanup;
    }

    hres = OpenThemeFile(pszThemeFileName, pszColorName, pszSizeName, &hThemeFile,0);
    if (FAILED(hres))
    {
        ERR("NCPREVIEW: OpenThemeFile %s %s %s failed %#lx\n", debugstr_w(pszThemeFileName), debugstr_w(pszColorName), debugstr_w(pszSizeName), hres);
        goto cleanup;
    }

    /* Initialize the special draw context for the preview */
    context.hDC = hDC;
    context.hWnd = hwndDummy;
    context.theme = OpenThemeDataFromFile(hThemeFile, hwndDummy, L"WINDOW", 0);
    if (!context.theme)
    {
        ERR("NCPREVIEW: OpenThemeDataFromFile WINDOW failed\n");
        hres = E_FAIL;
        goto cleanup;
    }
    context.scrolltheme = OpenThemeDataFromFile(hThemeFile, hwndDummy, L"SCROLLBAR", 0);
    if (!context.scrolltheme)
    {
        ERR("NCPREVIEW: OpenThemeDataFromFile SCROLLBAR failed\n");
        hres = E_FAIL;
        goto cleanup;
    }
    context.wi.cbSize = sizeof(context.wi);
    if (!GetWindowInfo(hwndDummy, &context.wi))
    {
        ERR("NCPREVIEW: GetWindowInfo failed %lu\n", GetLastError());
        hres = E_FAIL;
        goto cleanup;
    }
    context.wi.dwStyle |= WS_VISIBLE;

    context.hRgn = CreateRectRgnIndirect(&context.wi.rcWindow);
    RECT rcAdjPreview = { prcPreview->left, prcPreview->top, prcPreview->right, prcPreview->bottom };
    INT previewWidth = rcAdjPreview.right - rcAdjPreview.left;
    INT previewHeight = rcAdjPreview.bottom - rcAdjPreview.top;

    /* Draw inactive preview window */
    context.Active = FALSE;
    SetWindowResourceText(hwndDummy, IDS_INACTIVEWIN);
    DrawWindowForNCPreview(hDC, &context, rcAdjPreview.left, rcAdjPreview.top, rcAdjPreview.right - 17, rcAdjPreview.bottom - 20, COLOR_WINDOW, NULL);

    /* Draw active preview window */
    context.Active = TRUE;
    SetWindowResourceText(hwndDummy, IDS_ACTIVEWIN);

    DWORD textDrawFlags = DT_NOPREFIX | DT_SINGLELINE | DT_WORDBREAK;
    RECT rcWindowClient;
    DrawWindowForNCPreview(hDC, &context, rcAdjPreview.left + 10, rcAdjPreview.top + 22, rcAdjPreview.right, rcAdjPreview.bottom, COLOR_WINDOW, &rcWindowClient);
    LOGFONTW lfText;
    if (SUCCEEDED(GetThemeSysFont(context.theme, TMT_MSGBOXFONT, &lfText)))
        textFont = CreateFontIndirectW(&lfText);

    if (textFont)
        oldFont = SelectFont(hDC, textFont);

    hBtnTheme = OpenThemeDataFromFile(hThemeFile, hwndDummy, L"BUTTON", OTD_NONCLIENT);
    len = LoadStringW(hDllInst, IDS_WINTEXT, (LPWSTR)&szText, 0);
    if (len > 0)
    {
        DTTOPTS dttOpts = { sizeof(dttOpts) };
        dttOpts.dwFlags = DTT_TEXTCOLOR;
        dttOpts.crText = GetThemeSysColor(context.theme, COLOR_WINDOWTEXT);

        DrawThemeTextEx(hBtnTheme, hDC, BP_PUSHBUTTON, PBS_DEFAULTED, szText, len, DT_LEFT | DT_TOP | textDrawFlags, &rcWindowClient, &dttOpts);
    }

    /* Draw preview dialog window */
    SetWindowResourceText(hwndDummy, IDS_MESSAGEBOX);
    DWORD dwStyleNew = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_DLGFRAME;
    SetWindowLongPtr(hwndDummy, GWL_STYLE, dwStyleNew);

    if (!GetWindowInfo(hwndDummy, &context.wi))
    {
        ERR("NCPREVIEW: GetWindowInfo msgbox failed %lu\n", GetLastError());
        hres = E_FAIL;
        goto cleanup;
    }

    context.wi.dwStyle = WS_VISIBLE | dwStyleNew;

    INT msgBoxHCenter = rcAdjPreview.left + (previewWidth / 2);
    INT msgBoxVCenter = rcAdjPreview.top + (previewHeight / 2);

    DrawWindowForNCPreview(hDC, &context,
                           max(rcAdjPreview.left, msgBoxHCenter - NC_PREVIEW_MSGBOX_HALF_WIDTH),
                           max(rcAdjPreview.top, msgBoxVCenter + NC_PREVIEW_MSGBOX_OFFSET_X),
                           min(rcAdjPreview.right, msgBoxHCenter + NC_PREVIEW_MSGBOX_HALF_WIDTH),
                           min(rcAdjPreview.bottom, msgBoxVCenter + NC_PREVIEW_MSGBOX_OFFSET_Y),
                           COLOR_BTNFACE, &rcWindowClient);

    /* Draw preview dialog button */
    if (hBtnTheme && !IsRectEmpty(&rcWindowClient))
    {
        INT btnCenterH = rcWindowClient.left + ((rcWindowClient.right - rcWindowClient.left) / 2);
        INT btnCenterV = rcWindowClient.top + ((rcWindowClient.bottom - rcWindowClient.top) / 2);
        INT halfWidth = min(40, (rcWindowClient.right - rcWindowClient.left) / 2);
        INT halfHeight = min(15, (rcWindowClient.bottom - rcWindowClient.top) / 2);
        RECT rcBtn = {btnCenterH - halfWidth, btnCenterV - halfHeight,
                      btnCenterH + halfWidth, btnCenterV + halfHeight};
        int btnPart = BP_PUSHBUTTON;
        int btnState = PBS_DEFAULTED;
        DrawThemeBackground(hBtnTheme, hDC, btnPart, btnState, &rcBtn, NULL);
        MARGINS btnContentMargins;
        if (GetThemeMargins(hBtnTheme, hDC, btnPart, btnState, TMT_CONTENTMARGINS, NULL, &btnContentMargins) == S_OK)
        {
            rcBtn.left += btnContentMargins.cxLeftWidth;
            rcBtn.top += btnContentMargins.cyTopHeight;
            rcBtn.right -= btnContentMargins.cxRightWidth;
            rcBtn.bottom -= btnContentMargins.cyBottomHeight;
        }

        LOGFONTW lfBtn;
        if ((GetThemeFont(hBtnTheme, hDC, btnPart, btnState, TMT_FONT, &lfBtn) != S_OK) && textFont)
            SelectFont(hDC, textFont);

        len = LoadStringW(hDllInst, IDS_OK, (LPWSTR)&szText, 0);
        if (len > 0)
            DrawThemeText(hBtnTheme, hDC, btnPart, btnState, szText, len, DT_CENTER | DT_VCENTER | textDrawFlags, 0, &rcBtn);
    }

    hres = S_OK;

cleanup:
    if (hBtnTheme)
        CloseThemeData(hBtnTheme);
    if (oldFont)
        SelectFont(hDC, oldFont);
    if (textFont)
        DeleteObject(textFont);
    if (context.theme)
        CloseThemeData(context.theme);
    if (context.scrolltheme)
        CloseThemeData(context.scrolltheme);
    if (context.hRgn)
        DeleteObject(context.hRgn);
    if (hThemeFile)
        CloseThemeFile(hThemeFile);
    if (hwndDummy)
        DestroyWindow(hwndDummy);
    UnregisterClassW(L"DummyPreviewWindowClass", hDllInst);

    return hres;
}
