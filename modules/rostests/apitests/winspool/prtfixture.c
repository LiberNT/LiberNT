/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Shared asymmetric two-page print fixture rendering
 * COPYRIGHT:   Copyright 2026 LiberNT printing campaign
 */

#include "prtfixture.h"

/* Non-ASCII probe text: A/a/O/o/U/u with diaeresis, sharp-s, Greek capitals,
 * Cyrillic. Kept free of CJK because neither side guarantees a CJK font. */
static const WCHAR wszUnicodeText[] =
    L"\x00C4\x00E4\x00D6\x00F6\x00DC\x00FC\x00DF "
    L"\x0393\x0394\x03A9\x03BC\x03C0 "
    L"\x0416\x0436\x042F\x044F\x0410\x0430";

static int
PrtFixture_PmOf(int iValue, int iPerMille)
{
    return (int)(((long long)iValue * iPerMille) / 1000);
}

void
PrtFixture_QueryPageInfo(HDC hdc, PRTF_PAGE_INFO* pInfo)
{
    pInfo->cxWidth = GetDeviceCaps(hdc, HORZRES);
    pInfo->cyHeight = GetDeviceCaps(hdc, VERTRES);
    pInfo->xDpi = GetDeviceCaps(hdc, LOGPIXELSX);
    pInfo->yDpi = GetDeviceCaps(hdc, LOGPIXELSY);
}

static BOOL
PrtFixture_DrawBorder(HDC hdc, int cx, int cy)
{
    int iMin = min(cx, cy);
    int iInset = PrtFixture_PmOf(iMin, PRTF_BORDER_INSET_PM);
    int iMark = PrtFixture_PmOf(iMin, PRTF_CORNER_MARK_PM);
    HBRUSH hBlack = CreateSolidBrush(RGB(0, 0, 0));
    HGDIOBJ hOldBrush = SelectObject(hdc, hBlack);
    HGDIOBJ hOldPen = SelectObject(hdc, GetStockObject(BLACK_PEN));
    BOOL bRet = TRUE;

    /* Frame border: draw as four filled rectangles so the line width is exact */
    {
        int iW = max(iInset / 4, 2);
        RECT rcl[4] =
        {
            { iInset, iInset, cx - iInset, iInset + iW },
            { iInset, cy - iInset - iW, cx - iInset, cy - iInset },
            { iInset, iInset, iInset + iW, cy - iInset },
            { cx - iInset - iW, iInset, cx - iInset, cy - iInset },
        };
        int i;

        for (i = 0; i < 4; i++)
            if (!FillRect(hdc, &rcl[i], hBlack))
                bRet = FALSE;
    }

    /* Corner marks: filled squares just inside the border at all four corners */
    {
        int iOff = iInset + PrtFixture_PmOf(iMin, PRTF_CORNER_MARK_PM) / 2;
        RECT rcl[4] =
        {
            { iOff, iOff, iOff + iMark, iOff + iMark },
            { cx - iOff - iMark, iOff, cx - iOff, iOff + iMark },
            { iOff, cy - iOff - iMark, iOff + iMark, cy - iOff },
            { cx - iOff - iMark, cy - iOff - iMark, cx - iOff, cy - iOff },
        };
        int i;

        for (i = 0; i < 4; i++)
            if (!FillRect(hdc, &rcl[i], hBlack))
                bRet = FALSE;
    }

    SelectObject(hdc, hOldPen);
    SelectObject(hdc, hOldBrush);
    DeleteObject(hBlack);
    return bRet;
}

static BOOL
PrtFixture_DrawArrow(HDC hdc, int cx, int cy)
{
    /* Upward-pointing arrow (toward negative y, the logical top of the page).
     * Asymmetric pennant on the right side of the shaft, so rotation,
     * mirroring and flipping are all distinguishable. */
    int cxCenter = PrtFixture_PmOf(cx, PRTF_ARROW_CX_PM);
    int cyCenter = PrtFixture_PmOf(cy, PRTF_ARROW_CY_PM);
    int iW = PrtFixture_PmOf(cx, PRTF_ARROW_W_PM);
    int iH = PrtFixture_PmOf(cy, PRTF_ARROW_H_PM);
    int x0 = cxCenter - iW / 2;
    int y0 = cyCenter - iH / 2;
    POINT apt[7] =
    {
        { x0 + iW / 2, y0 },                      /* tip, top center */
        { x0 + iW, y0 + iH / 2 },                 /* right head corner */
        { x0 + (iW * 3) / 4, y0 + iH / 2 },       /* right head inner */
        { x0 + (iW * 3) / 4, y0 + iH },           /* right shaft bottom */
        { x0 + (iW * 3) / 8, y0 + iH },           /* left shaft bottom, offset = asymmetry */
        { x0 + (iW * 3) / 8, y0 + iH / 2 },       /* left head inner */
        { x0, y0 + iH / 2 },                      /* left head corner */
    };
    HBRUSH hBrush = CreateSolidBrush(RGB(0, 0, 0));
    HGDIOBJ hOldBrush = SelectObject(hdc, hBrush);
    HGDIOBJ hOldPen = SelectObject(hdc, GetStockObject(BLACK_PEN));
    BOOL bRet = Polygon(hdc, apt, 7);

    SelectObject(hdc, hOldPen);
    SelectObject(hdc, hOldBrush);
    DeleteObject(hBrush);
    return bRet;
}

static BOOL
PrtFixture_DrawNonce(HDC hdc, PCWSTR pwszNonce, int x, int y, int iHeight, BOOL bPage2)
{
    WCHAR wszText[128];
    HFONT hFont;
    HGDIOBJ hOldFont;
    int iOldBkMode = SetBkMode(hdc, TRANSPARENT);
    COLORREF crOld = SetTextColor(hdc, RGB(0, 0, 0));
    BOOL bRet;
    int i;

    hFont = CreateFontW(iHeight, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                        ANSI_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                        DEFAULT_QUALITY, FIXED_PITCH | FF_MODERN, PRTF_FONT_FACE);
    if (!hFont)
        return FALSE;

    hOldFont = SelectObject(hdc, hFont);

    if (bPage2)
        bRet = TextOutW(hdc, x, y, pwszNonce, lstrlenW(pwszNonce));
    else
        bRet = TextOutW(hdc, x, y, pwszNonce, lstrlenW(pwszNonce));

    /* Record the font the mapper actually chose for the metadata dump */
    wszText[0] = UNICODE_NULL;
    i = GetTextFaceW(hdc, (int)(sizeof(wszText) / sizeof(wszText[0])), wszText);
    (void)i;

    SelectObject(hdc, hOldFont);
    DeleteObject(hFont);
    SetBkMode(hdc, iOldBkMode);
    SetTextColor(hdc, crOld);
    return bRet;
}

BOOL
PrtFixture_RenderPage1(HDC hdc, PCWSTR pwszNonce)
{
    PRTF_PAGE_INFO info;
    BOOL bRet = TRUE;
    int yPatch, hPatch, wPatch;
    static const struct
    {
        int xPm;
        COLORREF cr;
    } Patches[3] =
    {
        { PRTF_PATCH_R_X_PM, RGB(255, 0, 0) },
        { PRTF_PATCH_G_X_PM, RGB(0, 255, 0) },
        { PRTF_PATCH_B_X_PM, RGB(0, 0, 255) },
    };
    int i;

    PrtFixture_QueryPageInfo(hdc, &info);
    if (info.cxWidth <= 0 || info.cyHeight <= 0)
        return FALSE;

    if (!PrtFixture_DrawBorder(hdc, info.cxWidth, info.cyHeight))
        bRet = FALSE;

    /* Nonce text in pinned font */
    {
        int x = PrtFixture_PmOf(info.cxWidth, PRTF_NONCE_X_PM);
        int y = PrtFixture_PmOf(info.cyHeight, PRTF_NONCE_Y_PM);
        int iHeight = max(PrtFixture_PmOf(info.cyHeight, PRTF_NONCE_HEIGHT_PM), 8);

        if (!PrtFixture_DrawNonce(hdc, pwszNonce, x, y, iHeight, FALSE))
            bRet = FALSE;
    }

    if (!PrtFixture_DrawArrow(hdc, info.cxWidth, info.cyHeight))
        bRet = FALSE;

    /* RGB patches */
    yPatch = PrtFixture_PmOf(info.cyHeight, PRTF_PATCH_Y_PM);
    hPatch = PrtFixture_PmOf(info.cyHeight, PRTF_PATCH_H_PM);
    wPatch = PrtFixture_PmOf(info.cxWidth, PRTF_PATCH_W_PM);

    for (i = 0; i < 3; i++)
    {
        int x = PrtFixture_PmOf(info.cxWidth, Patches[i].xPm);
        HBRUSH hBrush = CreateSolidBrush(Patches[i].cr);
        RECT rcl = { x, yPatch, x + wPatch, yPatch + hPatch };
        BOOL bOk;

        if (!hBrush)
        {
            bRet = FALSE;
            continue;
        }

        bOk = FillRect(hdc, &rcl, hBrush);
        DeleteObject(hBrush);
        if (!bOk)
            bRet = FALSE;
    }

    return bRet;
}

BOOL
PrtFixture_RenderPage2(HDC hdc, PCWSTR pwszNonce)
{
    PRTF_PAGE_INFO info;
    BOOL bRet = TRUE;
    int iMin, iInset;

    PrtFixture_QueryPageInfo(hdc, &info);
    if (info.cxWidth <= 0 || info.cyHeight <= 0)
        return FALSE;

    iMin = min(info.cxWidth, info.cyHeight);
    iInset = PrtFixture_PmOf(iMin, PRTF_DIAG_INSET_PM);

    /* Different nonce, same position as page 1 so a duplicated page 1
     * (same nonce) or a missing page is detectable */
    {
        int x = PrtFixture_PmOf(info.cxWidth, PRTF_NONCE_X_PM);
        int y = PrtFixture_PmOf(info.cyHeight, PRTF_NONCE_Y_PM);
        int iHeight = max(PrtFixture_PmOf(info.cyHeight, PRTF_NONCE_HEIGHT_PM), 8);

        if (!PrtFixture_DrawNonce(hdc, pwszNonce, x, y, iHeight, TRUE))
            bRet = FALSE;
    }

    /* Diagonal from top-left to bottom-right of the inset frame */
    {
        HGDIOBJ hOldPen = SelectObject(hdc, GetStockObject(BLACK_PEN));
        POINT pt;

        if (!MoveToEx(hdc, iInset, iInset, &pt))
            bRet = FALSE;
        if (!LineTo(hdc, info.cxWidth - iInset, info.cyHeight - iInset))
            bRet = FALSE;
        SelectObject(hdc, hOldPen);
    }

    /* Generated checkerboard bitmap, stretched to a known rectangle.
     * Cells cycle black/white/yellow/magenta so scaling or color-channel
     * swaps are detectable. */
    {
        BYTE abBits[PRTF_BITMAP_CELLS * PRTF_BITMAP_CELLS * 4];
        BITMAPINFO bmi;
        int x, y, i;
        int xOut = PrtFixture_PmOf(info.cxWidth, PRTF_BITMAP_X_PM);
        int yOut = PrtFixture_PmOf(info.cyHeight, PRTF_BITMAP_Y_PM);
        int wOut = PrtFixture_PmOf(info.cxWidth, PRTF_BITMAP_W_PM);
        int hOut = PrtFixture_PmOf(info.cyHeight, PRTF_BITMAP_H_PM);

        for (y = 0; y < PRTF_BITMAP_CELLS; y++)
        {
            for (x = 0; x < PRTF_BITMAP_CELLS; x++)
            {
                static const BYTE abColors[4][3] =
                {
                    { 0, 0, 0 },        /* black */
                    { 255, 255, 255 },  /* white */
                    { 0, 255, 255 },    /* yellow in BGR memory order */
                    { 255, 0, 255 },    /* magenta in BGR memory order */
                };
                int iColor = ((x + y) & 1) | (((x / 2) & 1) << 1);
                BYTE* pb = &abBits[(y * PRTF_BITMAP_CELLS + x) * 4];

                pb[0] = abColors[iColor][0];
                pb[1] = abColors[iColor][1];
                pb[2] = abColors[iColor][2];
                pb[3] = 0;
            }
        }

        ZeroMemory(&bmi, sizeof(bmi));
        bmi.bmiHeader.biSize = sizeof(bmi.bmiHeader);
        bmi.bmiHeader.biWidth = PRTF_BITMAP_CELLS;
        bmi.bmiHeader.biHeight = -PRTF_BITMAP_CELLS;
        bmi.bmiHeader.biPlanes = 1;
        bmi.bmiHeader.biBitCount = 32;
        bmi.bmiHeader.biCompression = BI_RGB;

        i = StretchDIBits(hdc, xOut, yOut, wOut, hOut,
                          0, 0, PRTF_BITMAP_CELLS, PRTF_BITMAP_CELLS,
                          abBits, &bmi, DIB_RGB_COLORS, SRCCOPY);
        if (i != PRTF_BITMAP_CELLS)
            bRet = FALSE;
    }

    /* Non-ASCII text in the pinned font */
    {
        int x = PrtFixture_PmOf(info.cxWidth, PRTF_UNI_X_PM);
        int y = PrtFixture_PmOf(info.cyHeight, PRTF_UNI_Y_PM);
        int iHeight = max(PrtFixture_PmOf(info.cyHeight, PRTF_UNI_HEIGHT_PM), 8);

        if (!PrtFixture_DrawNonce(hdc, wszUnicodeText, x, y, iHeight, TRUE))
            bRet = FALSE;
    }

    return bRet;
}

void
PrtFixture_SetupDevmode(PDEVMODEW pdm, WORD wPaperSize, SHORT sOrientation)
{
    ZeroMemory(pdm, sizeof(*pdm));
    pdm->dmSize = sizeof(*pdm);
    pdm->dmSpecVersion = DM_SPECVERSION;

    if (wPaperSize)
    {
        pdm->dmPaperSize = wPaperSize;
        pdm->dmFields |= DM_PAPERSIZE;
    }

    if (sOrientation)
    {
        pdm->dmOrientation = sOrientation;
        pdm->dmFields |= DM_ORIENTATION;
    }
}
