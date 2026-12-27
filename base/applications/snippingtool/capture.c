/*
 * PROJECT:     LiberNT Snipping Tool
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Screen capture engine and translucent selection overlay
 * COPYRIGHT:   Copyright 2026 LiberNT Contributors
 *
 * CREDITS / REFERENCES:
 *   - snip4win (https://github.com/maussoft/snip4win): Win32 overlay capture
 *     modes (rectangular, free-form, window) and delay capture workflow.
 *   - WSnip (https://github.com/hjc4869/WSnip): GDI/GDI+ virtual screen
 *     capture using a 32bpp DIB section and CAPTUREBLT.
 */

#include "app.h"

#define SNIP_OVERLAY_CLASS L"SnipTool11Overlay"

#ifndef CAPTUREBLT
#define CAPTUREBLT 0x40000000
#endif

typedef struct _WinCandidate
{
    RECT  rc;          /* overlay-local coordinates */
    WCHAR title[96];
} WinCandidate;

typedef struct _CaptureState
{
    HWND          hwnd;
    SnipMode      mode;

    int           vx;
    int           vy;
    int           vw;
    int           vh;

    HDC           memDc;
    HBITMAP       dib;
    HBITMAP       oldBmp;
    GpBitmap     *fullBmp;

    BOOL          dragging;
    BOOL          done;
    BOOL          accepted;

    /* Rect mode */
    POINT         ptStart;
    POINT         ptCur;

    /* Freeform mode */
    POINT        *lasso;
    int           lassoCount;
    int           lassoCap;

    /* Window mode */
    WinCandidate *wins;
    int           winCount;
    int           winCap;
    int           hoverWin;

    RECT          selRect;
} CaptureState;

static BOOL NormalizeRect(POINT a, POINT b, RECT *out, int maxW, int maxH)
{
    out->left = a.x < b.x ? a.x : b.x;
    out->top = a.y < b.y ? a.y : b.y;
    out->right = a.x > b.x ? a.x : b.x;
    out->bottom = a.y > b.y ? a.y : b.y;
    if (out->left < 0) out->left = 0;
    if (out->top < 0) out->top = 0;
    if (out->right > maxW) out->right = maxW;
    if (out->bottom > maxH) out->bottom = maxH;
    return (out->right - out->left >= 2) && (out->bottom - out->top >= 2);
}

static BOOL Lasso_Push(CaptureState *cs, POINT pt)
{
    if (cs->lassoCount > 0)
    {
        POINT last = cs->lasso[cs->lassoCount - 1];
        int dx = pt.x - last.x;
        int dy = pt.y - last.y;
        if (dx * dx + dy * dy < 4)
            return TRUE;
    }

    if (cs->lassoCount >= cs->lassoCap)
    {
        int newCap = cs->lassoCap ? cs->lassoCap * 2 : 256;
        POINT *np = cs->lasso
            ? (POINT *)HeapReAlloc(GetProcessHeap(), 0, cs->lasso, (SIZE_T)newCap * sizeof(POINT))
            : (POINT *)HeapAlloc(GetProcessHeap(), 0, (SIZE_T)newCap * sizeof(POINT));
        if (!np)
            return FALSE;
        cs->lasso = np;
        cs->lassoCap = newCap;
    }

    cs->lasso[cs->lassoCount++] = pt;
    return TRUE;
}

static BOOL CALLBACK EnumWinProc(HWND hwnd, LPARAM lp)
{
    CaptureState *cs = (CaptureState *)lp;
    DWORD pid = 0;
    DWORD cloaked = 0;
    LONG_PTR exStyle;
    RECT wr, clamped;
    WinCandidate *c;

    if (!IsWindowVisible(hwnd) || IsIconic(hwnd))
        return TRUE;

    GetWindowThreadProcessId(hwnd, &pid);
    if (pid == GetCurrentProcessId())
        return TRUE;

    exStyle = GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
    if ((exStyle & WS_EX_TOOLWINDOW) && hwnd != GetShellWindow() && hwnd != GetDesktopWindow())
        return TRUE;

    if (SUCCEEDED(DwmGetWindowAttribute(hwnd, DWMWA_CLOAKED, &cloaked, sizeof(cloaked))) && cloaked)
        return TRUE;

    if (FAILED(DwmGetWindowAttribute(hwnd, DWMWA_EXTENDED_FRAME_BOUNDS, &wr, sizeof(wr))))
    {
        if (!GetWindowRect(hwnd, &wr))
            return TRUE;
    }

    clamped.left = wr.left - cs->vx;
    clamped.top = wr.top - cs->vy;
    clamped.right = wr.right - cs->vx;
    clamped.bottom = wr.bottom - cs->vy;

    if (clamped.left < 0) clamped.left = 0;
    if (clamped.top < 0) clamped.top = 0;
    if (clamped.right > cs->vw) clamped.right = cs->vw;
    if (clamped.bottom > cs->vh) clamped.bottom = cs->vh;

    if (clamped.right - clamped.left < 16 || clamped.bottom - clamped.top < 16)
        return TRUE;

    if (cs->winCount >= cs->winCap)
    {
        int newCap = cs->winCap ? cs->winCap * 2 : 64;
        WinCandidate *nw = cs->wins
            ? (WinCandidate *)HeapReAlloc(GetProcessHeap(), 0, cs->wins,
                                          (SIZE_T)newCap * sizeof(WinCandidate))
            : (WinCandidate *)HeapAlloc(GetProcessHeap(), 0,
                                        (SIZE_T)newCap * sizeof(WinCandidate));
        if (!nw)
            return FALSE;
        cs->wins = nw;
        cs->winCap = newCap;
    }

    c = &cs->wins[cs->winCount++];
    c->rc = clamped;
    c->title[0] = 0;
    GetWindowTextW(hwnd, c->title, ARRAYSIZE(c->title));
    return TRUE;
}

static int HitTestWindow(const CaptureState *cs, POINT pt)
{
    int i;
    for (i = 0; i < cs->winCount; i++)
    {
        if (PtInRect(&cs->wins[i].rc, pt))
            return i;
    }
    return -1;
}

static void DrawBadge(HDC dc, int x, int y, const WCHAR *text, int maxW, int maxH)
{
    HDC tmpDc = dc;
    HGDIOBJ old = SelectObject(tmpDc, g_theme.fSmallSemi);
    SIZE sz = { 0, 0 };
    RECT r;
    int bw, bh;

    GetTextExtentPoint32W(tmpDc, text, lstrlenW(text), &sz);
    SelectObject(tmpDc, old);

    bw = sz.cx + DpiScale(16);
    bh = DpiScale(24);
    if (x + bw > maxW - DpiScale(6)) x = maxW - bw - DpiScale(6);
    if (x < DpiScale(6)) x = DpiScale(6);
    if (y - bh - DpiScale(6) >= DpiScale(6))
        y = y - bh - DpiScale(6);
    else
        y = y + DpiScale(8);
    if (y + bh > maxH - DpiScale(6)) y = maxH - bh - DpiScale(6);

    r.left = x;
    r.top = y;
    r.right = x + bw;
    r.bottom = y + bh;
    FillRoundRect(dc, &r, RGB(0x1E, 0x1E, 0x1E), RGB(0x55, 0x55, 0x55), DpiScale(5));
    DrawTextClip(dc, text, &r, g_theme.fSmallSemi, RGB(0xFF, 0xFF, 0xFF),
                 DT_CENTER | DT_SINGLELINE | DT_VCENTER);
}

static void PaintOverlay(CaptureState *cs, HDC dc, const RECT *rcPaint)
{
    GpGraphics *g = NULL;
    GpSolidFill *dimBr = NULL;
    GpPen *accentPen = NULL;
    WCHAR badge[128];
    const WCHAR *hint = L"";
    RECT pill;
    int pw, ph;

    /* Base frozen desktop image */
    BitBlt(dc, rcPaint->left, rcPaint->top,
           rcPaint->right - rcPaint->left, rcPaint->bottom - rcPaint->top,
           cs->memDc, rcPaint->left, rcPaint->top, SRCCOPY);

    if (GdipCreateFromHDC(dc, &g) != Ok || !g)
        return;

    GdipSetSmoothingMode(g, SmoothingModeAntiAlias);
    GdipCreateSolidFill(0x73000000u, &dimBr);
    GdipCreatePen1(GP_ARGB(g_theme.accent, 255),
                   (REAL)(cs->mode == SNIP_MODE_WINDOW ? 3 : 2),
                   UnitPixel, &accentPen);

    if (cs->mode == SNIP_MODE_RECT && cs->dragging)
    {
        RECT sr;
        if (NormalizeRect(cs->ptStart, cs->ptCur, &sr, cs->vw, cs->vh))
        {
            GdipSetClipRectI(g, sr.left, sr.top,
                             sr.right - sr.left, sr.bottom - sr.top,
                             CombineModeExclude);
            if (dimBr)
                GdipFillRectangleI(g, (GpBrush *)dimBr, 0, 0, cs->vw, cs->vh);
            GdipResetClip(g);

            if (accentPen)
                GdipDrawRectangleI(g, accentPen, sr.left, sr.top,
                                   sr.right - sr.left - 1, sr.bottom - sr.top - 1);

            GdipDeletePen(accentPen); accentPen = NULL;
            GdipDeleteBrush((GpBrush *)dimBr); dimBr = NULL;
            GdipDeleteGraphics(g); g = NULL;

            StringCchPrintfW(badge, ARRAYSIZE(badge), L"%d x %d",
                             sr.right - sr.left, sr.bottom - sr.top);
            DrawBadge(dc, sr.left, sr.top, badge, cs->vw, cs->vh);
        }
        else if (dimBr)
        {
            GdipFillRectangleI(g, (GpBrush *)dimBr, 0, 0, cs->vw, cs->vh);
        }
    }
    else if (cs->mode == SNIP_MODE_FREEFORM && cs->dragging && cs->lassoCount >= 3)
    {
        GpPath *path = NULL;
        GpRect bounds = { 0, 0, 0, 0 };

        if (GdipCreatePath(FillModeAlternate, &path) == Ok && path)
        {
            GdipAddPathPolygonI(path, (const GpPoint *)cs->lasso, cs->lassoCount);
            GdipSetClipPath(g, path, CombineModeExclude);
            if (dimBr)
                GdipFillRectangleI(g, (GpBrush *)dimBr, 0, 0, cs->vw, cs->vh);
            GdipResetClip(g);

            if (accentPen)
                GdipDrawPath(g, accentPen, path);

            GdipGetPathWorldBoundsI(path, &bounds, NULL, NULL);
            GdipDeletePath(path);
        }
        else if (dimBr)
        {
            GdipFillRectangleI(g, (GpBrush *)dimBr, 0, 0, cs->vw, cs->vh);
        }

        if (accentPen) { GdipDeletePen(accentPen); accentPen = NULL; }
        if (dimBr) { GdipDeleteBrush((GpBrush *)dimBr); dimBr = NULL; }
        GdipDeleteGraphics(g); g = NULL;

        if (bounds.Width > 0 && bounds.Height > 0)
        {
            StringCchPrintfW(badge, ARRAYSIZE(badge), L"%d x %d",
                             bounds.Width, bounds.Height);
            DrawBadge(dc, bounds.X, bounds.Y, badge, cs->vw, cs->vh);
        }
    }
    else if (cs->mode == SNIP_MODE_FREEFORM && cs->dragging && cs->lassoCount >= 2)
    {
        if (dimBr)
            GdipFillRectangleI(g, (GpBrush *)dimBr, 0, 0, cs->vw, cs->vh);
        if (accentPen)
            GdipDrawLinesI(g, accentPen, (const GpPoint *)cs->lasso, cs->lassoCount);
    }
    else if (cs->mode == SNIP_MODE_WINDOW && cs->hoverWin >= 0 && cs->hoverWin < cs->winCount)
    {
        const WinCandidate *wc = &cs->wins[cs->hoverWin];
        GdipSetClipRectI(g, wc->rc.left, wc->rc.top,
                         wc->rc.right - wc->rc.left, wc->rc.bottom - wc->rc.top,
                         CombineModeExclude);
        if (dimBr)
            GdipFillRectangleI(g, (GpBrush *)dimBr, 0, 0, cs->vw, cs->vh);
        GdipResetClip(g);

        if (accentPen)
            GdipDrawRectangleI(g, accentPen, wc->rc.left + 1, wc->rc.top + 1,
                               wc->rc.right - wc->rc.left - 3, wc->rc.bottom - wc->rc.top - 3);

        GdipDeletePen(accentPen); accentPen = NULL;
        GdipDeleteBrush((GpBrush *)dimBr); dimBr = NULL;
        GdipDeleteGraphics(g); g = NULL;

        if (wc->title[0])
            StringCchPrintfW(badge, ARRAYSIZE(badge), L"%s  (%d x %d)",
                             wc->title, wc->rc.right - wc->rc.left, wc->rc.bottom - wc->rc.top);
        else
            StringCchPrintfW(badge, ARRAYSIZE(badge), L"%d x %d",
                             wc->rc.right - wc->rc.left, wc->rc.bottom - wc->rc.top);
        DrawBadge(dc, wc->rc.left + DpiScale(4), wc->rc.top + DpiScale(32), badge, cs->vw, cs->vh);
    }
    else
    {
        if (dimBr)
            GdipFillRectangleI(g, (GpBrush *)dimBr, 0, 0, cs->vw, cs->vh);
    }

    if (accentPen) GdipDeletePen(accentPen);
    if (dimBr) GdipDeleteBrush((GpBrush *)dimBr);
    if (g) GdipDeleteGraphics(g);

    /* Top center instruction pill */
    switch (cs->mode)
    {
    case SNIP_MODE_RECT:     hint = L"Drag to select a rectangular region  \x2022  Esc to cancel"; break;
    case SNIP_MODE_FREEFORM: hint = L"Draw a free-form shape  \x2022  Esc to cancel"; break;
    case SNIP_MODE_WINDOW:   hint = L"Click a window to capture  \x2022  Esc to cancel"; break;
    default: break;
    }

    pw = DpiScale(340);
    ph = DpiScale(36);
    pill.left = (cs->vw - pw) / 2;
    pill.top = DpiScale(18);
    pill.right = pill.left + pw;
    pill.bottom = pill.top + ph;
    FillRoundRect(dc, &pill, RGB(0x20, 0x20, 0x20), RGB(0x50, 0x50, 0x50), DpiScale(8));
    DrawTextClip(dc, hint, &pill, g_theme.fBody, RGB(0xFF, 0xFF, 0xFF),
                 DT_CENTER | DT_SINGLELINE | DT_VCENTER);
}

static LRESULT CALLBACK OverlayProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    CaptureState *cs = (CaptureState *)GetWindowLongPtrW(hwnd, GWLP_USERDATA);

    switch (msg)
    {
    case WM_NCCREATE:
    {
        CREATESTRUCTW *csCreate = (CREATESTRUCTW *)lp;
        cs = (CaptureState *)csCreate->lpCreateParams;
        cs->hwnd = hwnd;
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, (LONG_PTR)cs);
        return TRUE;
    }

    case WM_ERASEBKGND:
        return 1;

    case WM_PAINT:
    {
        PAINTSTRUCT ps;
        HDC hdc = BeginPaint(hwnd, &ps);
        BufPaint bp;
        HDC dc = BufPaint_Begin(&bp, hdc, &ps.rcPaint);
        PaintOverlay(cs, dc, &ps.rcPaint);
        BufPaint_End(&bp);
        EndPaint(hwnd, &ps);
        return 0;
    }

    case WM_SETCURSOR:
        SetCursor(LoadCursorW(NULL, cs->mode == SNIP_MODE_WINDOW ? IDC_HAND : IDC_CROSS));
        return TRUE;

    case WM_LBUTTONDOWN:
    {
        POINT pt = { GET_X_LPARAM(lp), GET_Y_LPARAM(lp) };
        if (cs->mode == SNIP_MODE_WINDOW)
        {
            int idx = HitTestWindow(cs, pt);
            if (idx >= 0)
            {
                cs->selRect = cs->wins[idx].rc;
                cs->accepted = TRUE;
                cs->done = TRUE;
            }
            return 0;
        }

        cs->dragging = TRUE;
        cs->ptStart = pt;
        cs->ptCur = pt;
        SetCapture(hwnd);

        if (cs->mode == SNIP_MODE_FREEFORM)
        {
            cs->lassoCount = 0;
            Lasso_Push(cs, pt);
        }
        InvalidateRect(hwnd, NULL, FALSE);
        return 0;
    }

    case WM_MOUSEMOVE:
    {
        POINT pt = { GET_X_LPARAM(lp), GET_Y_LPARAM(lp) };
        if (cs->mode == SNIP_MODE_WINDOW)
        {
            int idx = HitTestWindow(cs, pt);
            if (idx != cs->hoverWin)
            {
                cs->hoverWin = idx;
                InvalidateRect(hwnd, NULL, FALSE);
            }
            return 0;
        }

        if (cs->dragging)
        {
            cs->ptCur = pt;
            if (cs->mode == SNIP_MODE_FREEFORM)
                Lasso_Push(cs, pt);
            InvalidateRect(hwnd, NULL, FALSE);
        }
        return 0;
    }

    case WM_LBUTTONUP:
    {
        POINT pt = { GET_X_LPARAM(lp), GET_Y_LPARAM(lp) };
        if (!cs->dragging)
            return 0;

        cs->dragging = FALSE;
        cs->ptCur = pt;
        if (GetCapture() == hwnd)
            ReleaseCapture();

        if (cs->mode == SNIP_MODE_RECT)
        {
            if (NormalizeRect(cs->ptStart, cs->ptCur, &cs->selRect, cs->vw, cs->vh))
                cs->accepted = TRUE;
            cs->done = TRUE;
        }
        else if (cs->mode == SNIP_MODE_FREEFORM)
        {
            Lasso_Push(cs, pt);
            if (cs->lassoCount >= 3)
                cs->accepted = TRUE;
            cs->done = TRUE;
        }
        return 0;
    }

    case WM_RBUTTONDOWN:
        cs->accepted = FALSE;
        cs->done = TRUE;
        return 0;

    case WM_KEYDOWN:
        if (wp == VK_ESCAPE)
        {
            cs->accepted = FALSE;
            cs->done = TRUE;
            return 0;
        }
        break;

    case WM_CAPTURECHANGED:
        cs->dragging = FALSE;
        break;
    }

    return DefWindowProcW(hwnd, msg, wp, lp);
}

static void RegisterOverlayClass(void)
{
    static BOOL s_reg = FALSE;
    WNDCLASSW wc;

    if (s_reg)
        return;

    ZeroMemory(&wc, sizeof(wc));
    wc.lpfnWndProc = OverlayProc;
    wc.hInstance = g_app.hInst;
    wc.hCursor = LoadCursorW(NULL, IDC_CROSS);
    wc.lpszClassName = SNIP_OVERLAY_CLASS;
    RegisterClassW(&wc);
    s_reg = TRUE;
}

static GpBitmap *CropRectBitmap(GpBitmap *src, const RECT *r)
{
    int w = r->right - r->left;
    int h = r->bottom - r->top;
    GpBitmap *out = NULL;
    GpGraphics *g = NULL;

    if (w < 2 || h < 2 || !src)
        return NULL;

    if (GdipCreateBitmapFromScan0(w, h, 0, PixelFormat32bppARGB, NULL, &out) != Ok || !out)
        return NULL;

    if (GdipGetImageGraphicsContext((GpImage *)out, &g) == Ok && g)
    {
        GdipSetCompositingMode(g, CompositingModeSourceCopy);
        GdipDrawImageRectRectI(g, (GpImage *)src, 0, 0, w, h,
                               r->left, r->top, w, h, UnitPixel,
                               NULL, NULL, NULL);
        GdipDeleteGraphics(g);
    }

    return out;
}

static GpBitmap *CropFreeformBitmap(CaptureState *cs)
{
    int minX = cs->vw, minY = cs->vh, maxX = 0, maxY = 0;
    int i, w, h;
    GpBitmap *out = NULL;
    GpGraphics *g = NULL;
    GpPath *path = NULL;
    GpMatrix *m = NULL;

    if (cs->lassoCount < 3 || !cs->fullBmp)
        return NULL;

    for (i = 0; i < cs->lassoCount; i++)
    {
        if (cs->lasso[i].x < minX) minX = cs->lasso[i].x;
        if (cs->lasso[i].y < minY) minY = cs->lasso[i].y;
        if (cs->lasso[i].x > maxX) maxX = cs->lasso[i].x;
        if (cs->lasso[i].y > maxY) maxY = cs->lasso[i].y;
    }

    if (minX < 0) minX = 0;
    if (minY < 0) minY = 0;
    if (maxX > cs->vw) maxX = cs->vw;
    if (maxY > cs->vh) maxY = cs->vh;

    w = maxX - minX;
    h = maxY - minY;
    if (w < 2 || h < 2)
        return NULL;

    if (GdipCreateBitmapFromScan0(w, h, 0, PixelFormat32bppARGB, NULL, &out) != Ok || !out)
        return NULL;

    if (GdipGetImageGraphicsContext((GpImage *)out, &g) == Ok && g)
    {
        GdipGraphicsClear(g, 0x00000000u);
        GdipSetSmoothingMode(g, SmoothingModeAntiAlias);

        if (GdipCreatePath(FillModeAlternate, &path) == Ok && path)
        {
            GdipAddPathPolygonI(path, (const GpPoint *)cs->lasso, cs->lassoCount);
            if (GdipCreateMatrix(&m) == Ok && m)
            {
                GdipTranslateMatrix(m, (REAL)(-minX), (REAL)(-minY), MatrixOrderPrepend);
                GdipTransformPath(path, m);
                GdipDeleteMatrix(m);
            }
            GdipSetClipPath(g, path, CombineModeReplace);
            GdipDrawImageRectRectI(g, (GpImage *)cs->fullBmp, 0, 0, w, h,
                                   minX, minY, w, h, UnitPixel,
                                   NULL, NULL, NULL);
            GdipResetClip(g);
            GdipDeletePath(path);
        }

        GdipDeleteGraphics(g);
    }

    return out;
}

GpBitmap *Capture_Begin(HWND hOwner, SnipMode mode)
{
    CaptureState cs;
    HDC screenDc = NULL;
    BITMAPINFO bi;
    void *bits = NULL;
    GpBitmap *result = NULL;
    MSG msg;

    (void)hOwner;

    RegisterOverlayClass();
    ZeroMemory(&cs, sizeof(cs));
    cs.mode = mode;
    cs.hoverWin = -1;

    cs.vx = GetSystemMetrics(SM_XVIRTUALSCREEN);
    cs.vy = GetSystemMetrics(SM_YVIRTUALSCREEN);
    cs.vw = GetSystemMetrics(SM_CXVIRTUALSCREEN);
    cs.vh = GetSystemMetrics(SM_CYVIRTUALSCREEN);
    if (cs.vw <= 0 || cs.vh <= 0)
    {
        cs.vx = 0;
        cs.vy = 0;
        cs.vw = GetSystemMetrics(SM_CXSCREEN);
        cs.vh = GetSystemMetrics(SM_CYSCREEN);
    }
    if (cs.vw <= 0 || cs.vh <= 0)
        return NULL;

    if (mode == SNIP_MODE_WINDOW)
        EnumWindows(EnumWinProc, (LPARAM)&cs);

    screenDc = GetDC(NULL);
    if (!screenDc)
        goto cleanup;

    cs.memDc = CreateCompatibleDC(screenDc);
    ZeroMemory(&bi, sizeof(bi));
    bi.bmiHeader.biSize = sizeof(bi.bmiHeader);
    bi.bmiHeader.biWidth = cs.vw;
    bi.bmiHeader.biHeight = -cs.vh;
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    bi.bmiHeader.biCompression = BI_RGB;

    cs.dib = CreateDIBSection(screenDc, &bi, DIB_RGB_COLORS, &bits, NULL, 0);
    if (!cs.memDc || !cs.dib)
    {
        ReleaseDC(NULL, screenDc);
        goto cleanup;
    }

    cs.oldBmp = (HBITMAP)SelectObject(cs.memDc, cs.dib);
    BitBlt(cs.memDc, 0, 0, cs.vw, cs.vh, screenDc, cs.vx, cs.vy, SRCCOPY | CAPTUREBLT);
    ReleaseDC(NULL, screenDc);
    screenDc = NULL;

    if (GdipCreateBitmapFromScan0(cs.vw, cs.vh, cs.vw * 4, PixelFormat32bppRGB,
                                  (BYTE *)bits, &cs.fullBmp) != Ok || !cs.fullBmp)
        goto cleanup;

    cs.hwnd = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW,
                              SNIP_OVERLAY_CLASS, L"Snipping Overlay",
                              WS_POPUP | WS_VISIBLE,
                              cs.vx, cs.vy, cs.vw, cs.vh,
                              NULL, NULL, g_app.hInst, &cs);
    if (!cs.hwnd)
        goto cleanup;

    SetForegroundWindow(cs.hwnd);
    SetFocus(cs.hwnd);

    while (!cs.done && GetMessageW(&msg, NULL, 0, 0))
    {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    if (cs.hwnd)
    {
        DestroyWindow(cs.hwnd);
        cs.hwnd = NULL;
    }

    if (cs.accepted)
    {
        if (cs.mode == SNIP_MODE_FREEFORM)
            result = CropFreeformBitmap(&cs);
        else
            result = CropRectBitmap(cs.fullBmp, &cs.selRect);
    }

cleanup:
    if (screenDc) ReleaseDC(NULL, screenDc);
    if (cs.fullBmp) GdipDisposeImage((GpImage *)cs.fullBmp);
    if (cs.memDc && cs.oldBmp) SelectObject(cs.memDc, cs.oldBmp);
    if (cs.dib) DeleteObject(cs.dib);
    if (cs.memDc) DeleteDC(cs.memDc);
    if (cs.lasso) HeapFree(GetProcessHeap(), 0, cs.lasso);
    if (cs.wins) HeapFree(GetProcessHeap(), 0, cs.wins);
    return result;
}

/*
 * Capture the entire virtual desktop (all monitors) immediately with no
 * selection overlay. Used by the Print Screen (PrtSc) shortcut.
 * Returns an independent 32bpp ARGB GpBitmap owned by the caller, or NULL.
 */
GpBitmap *Capture_FullScreen(void)
{
    int vx, vy, vw, vh;
    HDC screenDc = NULL;
    HDC memDc = NULL;
    HBITMAP dib = NULL;
    HBITMAP oldBmp = NULL;
    BITMAPINFO bi;
    void *bits = NULL;
    GpBitmap *wrapBmp = NULL;
    GpBitmap *outBmp = NULL;
    GpGraphics *g = NULL;

    vx = GetSystemMetrics(SM_XVIRTUALSCREEN);
    vy = GetSystemMetrics(SM_YVIRTUALSCREEN);
    vw = GetSystemMetrics(SM_CXVIRTUALSCREEN);
    vh = GetSystemMetrics(SM_CYVIRTUALSCREEN);
    if (vw <= 0 || vh <= 0)
    {
        vx = 0;
        vy = 0;
        vw = GetSystemMetrics(SM_CXSCREEN);
        vh = GetSystemMetrics(SM_CYSCREEN);
    }
    if (vw <= 0 || vh <= 0)
        return NULL;

    screenDc = GetDC(NULL);
    if (!screenDc)
        return NULL;

    memDc = CreateCompatibleDC(screenDc);
    ZeroMemory(&bi, sizeof(bi));
    bi.bmiHeader.biSize = sizeof(bi.bmiHeader);
    bi.bmiHeader.biWidth = vw;
    bi.bmiHeader.biHeight = -vh; /* top-down DIB to match GDI+ scanline order */
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    bi.bmiHeader.biCompression = BI_RGB;

    dib = CreateDIBSection(screenDc, &bi, DIB_RGB_COLORS, &bits, NULL, 0);
    if (!memDc || !dib || !bits)
        goto cleanup;

    oldBmp = (HBITMAP)SelectObject(memDc, dib);
    BitBlt(memDc, 0, 0, vw, vh, screenDc, vx, vy, SRCCOPY | CAPTUREBLT);

    /* Wrap the DIB bits temporarily, then copy into an owned ARGB GpBitmap. */
    if (GdipCreateBitmapFromScan0(vw, vh, vw * 4, PixelFormat32bppRGB,
                                  (BYTE *)bits, &wrapBmp) != Ok || !wrapBmp)
        goto cleanup;

    if (GdipCreateBitmapFromScan0(vw, vh, 0, PixelFormat32bppARGB,
                                  NULL, &outBmp) != Ok || !outBmp)
        goto cleanup;

    if (GdipGetImageGraphicsContext((GpImage *)outBmp, &g) == Ok && g)
    {
        GdipSetCompositingMode(g, CompositingModeSourceCopy);
        GdipDrawImageRectI(g, (GpImage *)wrapBmp, 0, 0, vw, vh);
        GdipDeleteGraphics(g);
    }
    else
    {
        GdipDisposeImage((GpImage *)outBmp);
        outBmp = NULL;
    }

cleanup:
    if (wrapBmp) GdipDisposeImage((GpImage *)wrapBmp);
    if (memDc && oldBmp) SelectObject(memDc, oldBmp);
    if (dib) DeleteObject(dib);
    if (memDc) DeleteDC(memDc);
    if (screenDc) ReleaseDC(NULL, screenDc);
    return outBmp;
}
