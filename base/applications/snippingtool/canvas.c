/*
 * PROJECT:     LiberNT Snipping Tool
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Two-layer annotation canvas (pen, highlighter, eraser, undo, export)
 * COPYRIGHT:   Copyright 2026 LiberNT Contributors
 *
 * CREDITS / REFERENCES:
 *   - ksnip (https://github.com/ksnip/ksnip): layered annotation workflow
 *     (pen, translucent highlighter, eraser, undo history).
 *   - WSnip (https://github.com/hjc4869/WSnip): clipboard DIB and GDI+
 *     image file export flow.
 */

#include "app.h"

#define SNIP_CANVAS_CLASS L"SnipTool11Canvas"
#define MAX_UNDO_STEPS    20

typedef struct _CanvasState
{
    HWND      hwnd;
    GpBitmap *baseBmp;
    GpBitmap *inkBmp;
    int       imgW;
    int       imgH;

    /* Last computed image display rect in client coords */
    RECT      imgRect;
    REAL      scale;

    /* Active stroke */
    BOOL      drawing;
    GpPointF  lastPt;
    GpPointF *hlPts;
    int       hlCount;
    int       hlCap;

    /* Eraser cursor tracking */
    BOOL      mouseIn;
    POINT     mousePt;

    /* Undo stack of ink layer pixel snapshots */
    BYTE     *undo[MAX_UNDO_STEPS];
    int       undoCount;
    int       undoCap;
} CanvasState;

static CanvasState s_cv;

/* ------------------------------------------------------------------ */
/*  Undo snapshots                                                     */
/* ------------------------------------------------------------------ */

static void ClearUndoStack(void)
{
    int i;
    for (i = 0; i < s_cv.undoCount; i++)
    {
        if (s_cv.undo[i])
        {
            HeapFree(GetProcessHeap(), 0, s_cv.undo[i]);
            s_cv.undo[i] = NULL;
        }
    }
    s_cv.undoCount = 0;
}

static SIZE_T InkByteSize(void)
{
    if (s_cv.imgW <= 0 || s_cv.imgH <= 0)
        return 0;
    return (SIZE_T)s_cv.imgW * (SIZE_T)s_cv.imgH * 4u;
}

static void PushUndoSnapshot(void)
{
    SIZE_T total = InkByteSize();
    BYTE *buf;
    BitmapData bd;
    GpRect rc;
    int y;

    if (!s_cv.inkBmp || total == 0 || s_cv.undoCap <= 0)
        return;

    buf = (BYTE *)HeapAlloc(GetProcessHeap(), 0, total);
    if (!buf)
        return;

    ZeroMemory(&bd, sizeof(bd));
    rc.X = 0;
    rc.Y = 0;
    rc.Width = s_cv.imgW;
    rc.Height = s_cv.imgH;

    if (GdipBitmapLockBits(s_cv.inkBmp, &rc, ImageLockModeRead,
                           PixelFormat32bppPARGB, &bd) != Ok)
    {
        HeapFree(GetProcessHeap(), 0, buf);
        return;
    }

    for (y = 0; y < s_cv.imgH; y++)
    {
        CopyMemory(buf + (SIZE_T)y * (SIZE_T)s_cv.imgW * 4u,
                   (const BYTE *)bd.Scan0 + (SIZE_T)y * (SIZE_T)bd.Stride,
                   (SIZE_T)s_cv.imgW * 4u);
    }
    GdipBitmapUnlockBits(s_cv.inkBmp, &bd);

    if (s_cv.undoCount >= s_cv.undoCap)
    {
        HeapFree(GetProcessHeap(), 0, s_cv.undo[0]);
        MoveMemory(&s_cv.undo[0], &s_cv.undo[1],
                   (SIZE_T)(s_cv.undoCap - 1) * sizeof(BYTE *));
        s_cv.undoCount = s_cv.undoCap - 1;
    }

    s_cv.undo[s_cv.undoCount++] = buf;
}

static BOOL RestoreInkPixels(const BYTE *src)
{
    BitmapData bd;
    GpRect rc;
    int y;

    if (!s_cv.inkBmp || !src)
        return FALSE;

    ZeroMemory(&bd, sizeof(bd));
    rc.X = 0;
    rc.Y = 0;
    rc.Width = s_cv.imgW;
    rc.Height = s_cv.imgH;

    if (GdipBitmapLockBits(s_cv.inkBmp, &rc, ImageLockModeWrite,
                           PixelFormat32bppPARGB, &bd) != Ok)
        return FALSE;

    for (y = 0; y < s_cv.imgH; y++)
    {
        CopyMemory((BYTE *)bd.Scan0 + (SIZE_T)y * (SIZE_T)bd.Stride,
                   src + (SIZE_T)y * (SIZE_T)s_cv.imgW * 4u,
                   (SIZE_T)s_cv.imgW * 4u);
    }
    GdipBitmapUnlockBits(s_cv.inkBmp, &bd);
    return TRUE;
}

/* ------------------------------------------------------------------ */
/*  Coordinate mapping & layout                                        */
/* ------------------------------------------------------------------ */

static void ComputeLayout(const RECT *client)
{
    int pad = DpiScale(24);
    int availW = (client->right - client->left) - pad * 2;
    int availH = (client->bottom - client->top) - pad * 2;
    REAL scale = 1.0f;
    int dw, dh;

    if (!s_cv.baseBmp || s_cv.imgW <= 0 || s_cv.imgH <= 0 || availW <= 0 || availH <= 0)
    {
        SetRectEmpty(&s_cv.imgRect);
        s_cv.scale = 1.0f;
        return;
    }

    if (s_cv.imgW > availW || s_cv.imgH > availH)
    {
        REAL sx = (REAL)availW / (REAL)s_cv.imgW;
        REAL sy = (REAL)availH / (REAL)s_cv.imgH;
        scale = sx < sy ? sx : sy;
    }

    dw = (int)((REAL)s_cv.imgW * scale + 0.5f);
    dh = (int)((REAL)s_cv.imgH * scale + 0.5f);
    if (dw < 1) dw = 1;
    if (dh < 1) dh = 1;

    s_cv.scale = scale;
    s_cv.imgRect.left = client->left + ((client->right - client->left) - dw) / 2;
    s_cv.imgRect.top = client->top + ((client->bottom - client->top) - dh) / 2;
    s_cv.imgRect.right = s_cv.imgRect.left + dw;
    s_cv.imgRect.bottom = s_cv.imgRect.top + dh;
}

static BOOL ClientToImage(POINT pt, GpPointF *out)
{
    if (!s_cv.baseBmp || s_cv.scale <= 0.0f)
        return FALSE;
    out->X = ((REAL)(pt.x - s_cv.imgRect.left)) / s_cv.scale;
    out->Y = ((REAL)(pt.y - s_cv.imgRect.top)) / s_cv.scale;
    return TRUE;
}

/* ------------------------------------------------------------------ */
/*  Drawing strokes onto inkBmp                                        */
/* ------------------------------------------------------------------ */

static void HlPoints_Push(GpPointF pt)
{
    if (s_cv.hlCount > 0)
    {
        REAL dx = pt.X - s_cv.hlPts[s_cv.hlCount - 1].X;
        REAL dy = pt.Y - s_cv.hlPts[s_cv.hlCount - 1].Y;
        if (dx * dx + dy * dy < 0.25f)
            return;
    }

    if (s_cv.hlCount >= s_cv.hlCap)
    {
        int newCap = s_cv.hlCap ? s_cv.hlCap * 2 : 256;
        GpPointF *np = s_cv.hlPts
            ? (GpPointF *)HeapReAlloc(GetProcessHeap(), 0, s_cv.hlPts,
                                      (SIZE_T)newCap * sizeof(GpPointF))
            : (GpPointF *)HeapAlloc(GetProcessHeap(), 0,
                                    (SIZE_T)newCap * sizeof(GpPointF));
        if (!np)
            return;
        s_cv.hlPts = np;
        s_cv.hlCap = newCap;
    }

    s_cv.hlPts[s_cv.hlCount++] = pt;
}

static void DrawStrokeSegment(GpPointF a, GpPointF b, EditTool tool)
{
    GpGraphics *g = NULL;
    GpPen *pen = NULL;
    ARGB color;
    REAL width;
    CompositingMode cm;

    if (!s_cv.inkBmp)
        return;

    if (tool == TOOL_PEN)
    {
        color = GP_ARGB(g_app.st.penColor, 255);
        width = (REAL)g_app.st.penThickness;
        cm = CompositingModeSourceOver;
    }
    else if (tool == TOOL_ERASER)
    {
        color = 0x00000000u;
        width = (REAL)g_app.st.eraserSize;
        cm = CompositingModeSourceCopy;
    }
    else
    {
        return;
    }

    if (GdipGetImageGraphicsContext((GpImage *)s_cv.inkBmp, &g) != Ok || !g)
        return;

    GdipSetSmoothingMode(g, SmoothingModeAntiAlias);
    GdipSetCompositingMode(g, cm);

    if (a.X == b.X && a.Y == b.Y)
    {
        GpSolidFill *br = NULL;
        if (GdipCreateSolidFill(color, &br) == Ok && br)
        {
            GdipFillEllipse(g, (GpBrush *)br,
                            a.X - width * 0.5f, a.Y - width * 0.5f, width, width);
            GdipDeleteBrush((GpBrush *)br);
        }
    }
    else if (GdipCreatePen1(color, width, UnitPixel, &pen) == Ok && pen)
    {
        GdipSetPenStartCap(pen, LineCapRound);
        GdipSetPenEndCap(pen, LineCapRound);
        GdipSetPenLineJoin(pen, LineJoinRound);
        GdipDrawLine(g, pen, a.X, a.Y, b.X, b.Y);
        GdipDeletePen(pen);
    }

    GdipDeleteGraphics(g);
}

static void DrawHighlighterStroke(GpGraphics *g, const GpPointF *pts, int count,
                                  COLORREF colorRef, REAL thickness)
{
    ARGB color = GP_ARGB(colorRef, 110);
    if (!g || !pts || count <= 0)
        return;

    GdipSetSmoothingMode(g, SmoothingModeAntiAlias);
    GdipSetCompositingMode(g, CompositingModeSourceOver);

    if (count == 1)
    {
        GpSolidFill *br = NULL;
        if (GdipCreateSolidFill(color, &br) == Ok && br)
        {
            GdipFillEllipse(g, (GpBrush *)br,
                            pts[0].X - thickness * 0.5f, pts[0].Y - thickness * 0.5f,
                            thickness, thickness);
            GdipDeleteBrush((GpBrush *)br);
        }
    }
    else
    {
        GpPen *pen = NULL;
        if (GdipCreatePen1(color, thickness, UnitPixel, &pen) == Ok && pen)
        {
            GdipSetPenStartCap(pen, LineCapRound);
            GdipSetPenEndCap(pen, LineCapRound);
            GdipSetPenLineJoin(pen, LineJoinRound);
            GdipDrawLines(g, pen, pts, count);
            GdipDeletePen(pen);
        }
    }
}

static void CommitHighlighterStroke(void)
{
    GpGraphics *g = NULL;
    if (!s_cv.inkBmp || s_cv.hlCount <= 0)
    {
        s_cv.hlCount = 0;
        return;
    }

    if (GdipGetImageGraphicsContext((GpImage *)s_cv.inkBmp, &g) == Ok && g)
    {
        DrawHighlighterStroke(g, s_cv.hlPts, s_cv.hlCount,
                              g_app.st.hlColor, (REAL)g_app.st.hlThickness);
        GdipDeleteGraphics(g);
    }
    s_cv.hlCount = 0;
}

/* ------------------------------------------------------------------ */
/*  Painting                                                           */
/* ------------------------------------------------------------------ */

static void PaintCheckerboard(HDC dc, const RECT *r)
{
    int cell = DpiScale(10);
    COLORREF c1 = g_theme.dark ? RGB(0x2E, 0x2E, 0x2E) : RGB(0xF0, 0xF0, 0xF0);
    COLORREF c2 = g_theme.dark ? RGB(0x25, 0x25, 0x25) : RGB(0xFF, 0xFF, 0xFF);
    int y, x;

    for (y = r->top; y < r->bottom; y += cell)
    {
        int row = (y - r->top) / cell;
        for (x = r->left; x < r->right; x += cell)
        {
            int col = (x - r->left) / cell;
            RECT cr = { x, y, x + cell, y + cell };
            if (cr.right > r->right) cr.right = r->right;
            if (cr.bottom > r->bottom) cr.bottom = r->bottom;
            FillRect32(dc, &cr, ((row + col) & 1) ? c1 : c2);
        }
    }
}

static void PaintEmptyState(HDC dc, const RECT *rc)
{
    int cw = DpiScale(420), ch = DpiScale(220);
    RECT card, iconR, titleR, subR, hintR;
    WCHAR sub[128];

    if (cw > rc->right - rc->left - DpiScale(40))
        cw = rc->right - rc->left - DpiScale(40);
    if (ch > rc->bottom - rc->top - DpiScale(40))
        ch = rc->bottom - rc->top - DpiScale(40);
    if (cw < DpiScale(160) || ch < DpiScale(120))
        return;

    card.left = rc->left + ((rc->right - rc->left) - cw) / 2;
    card.top = rc->top + ((rc->bottom - rc->top) - ch) / 2;
    card.right = card.left + cw;
    card.bottom = card.top + ch;

    FillRoundRect(dc, &card, g_theme.cardBg, g_theme.cardBorder, DpiScale(10));

    iconR.left = (card.left + card.right) / 2 - DpiScale(24);
    iconR.top = card.top + DpiScale(32);
    iconR.right = iconR.left + DpiScale(48);
    iconR.bottom = iconR.top + DpiScale(48);
    DrawGlyph(dc, &iconR, IC_SCISSORS, g_theme.accent);

    titleR.left = card.left + DpiScale(20);
    titleR.top = iconR.bottom + DpiScale(16);
    titleR.right = card.right - DpiScale(20);
    titleR.bottom = titleR.top + DpiScale(32);
    DrawTextClip(dc, L"Ready to snip", &titleR, g_theme.fTitle, g_theme.textMain,
                 DT_CENTER | DT_SINGLELINE | DT_VCENTER);

    if (g_app.st.delaySec == 0)
        StringCchPrintfW(sub, ARRAYSIZE(sub), L"Mode: %s  \x2022  No delay",
                         Mode_FullName((SnipMode)g_app.st.mode));
    else
        StringCchPrintfW(sub, ARRAYSIZE(sub), L"Mode: %s  \x2022  %lu s delay",
                         Mode_FullName((SnipMode)g_app.st.mode),
                         (unsigned long)g_app.st.delaySec);

    subR.left = card.left + DpiScale(20);
    subR.top = titleR.bottom + DpiScale(6);
    subR.right = card.right - DpiScale(20);
    subR.bottom = subR.top + DpiScale(24);
    DrawTextClip(dc, sub, &subR, g_theme.fBody, g_theme.textSec,
                 DT_CENTER | DT_SINGLELINE | DT_VCENTER);

    hintR.left = card.left + DpiScale(20);
    hintR.top = subR.bottom + DpiScale(16);
    hintR.right = card.right - DpiScale(20);
    hintR.bottom = hintR.top + DpiScale(24);
    DrawTextClip(dc, L"Alt+N New  \x2022  Alt+M Mode  \x2022  Alt+D Delay  \x2022  PrtSc Full screen",
                 &hintR, g_theme.fSmall, g_theme.textSec,
                 DT_CENTER | DT_SINGLELINE | DT_VCENTER);
}

static void PaintCanvas(HDC dc, const RECT *rcPaint)
{
    RECT rc;
    GpGraphics *g = NULL;

    GetClientRect(s_cv.hwnd, &rc);
    FillRect32(dc, rcPaint, g_theme.listBg);

    if (!s_cv.baseBmp)
    {
        PaintEmptyState(dc, &rc);
        return;
    }

    ComputeLayout(&rc);

    /* Frame border and checkerboard for transparent free-form corners */
    {
        RECT borderR = { s_cv.imgRect.left - 1, s_cv.imgRect.top - 1,
                         s_cv.imgRect.right + 1, s_cv.imgRect.bottom + 1 };
        FillRect32(dc, &borderR, g_theme.cardBorder);
    }
    PaintCheckerboard(dc, &s_cv.imgRect);

    if (GdipCreateFromHDC(dc, &g) == Ok && g)
    {
        int dw = s_cv.imgRect.right - s_cv.imgRect.left;
        int dh = s_cv.imgRect.bottom - s_cv.imgRect.top;

        GdipSetInterpolationMode(g, InterpolationModeHighQualityBicubic);
        GdipSetPixelOffsetMode(g, PixelOffsetModeHalf);

        GdipDrawImageRectI(g, (GpImage *)s_cv.baseBmp,
                           s_cv.imgRect.left, s_cv.imgRect.top, dw, dh);

        if (s_cv.inkBmp)
        {
            GdipDrawImageRectI(g, (GpImage *)s_cv.inkBmp,
                               s_cv.imgRect.left, s_cv.imgRect.top, dw, dh);
        }

        /* Live uniform-alpha highlighter stroke preview during drag */
        if (s_cv.drawing && g_app.tool == TOOL_HIGHLIGHTER && s_cv.hlCount > 0)
        {
            GpMatrix *m = NULL;
            GdipSetClipRectI(g, s_cv.imgRect.left, s_cv.imgRect.top, dw, dh,
                             CombineModeReplace);
            if (GdipCreateMatrix(&m) == Ok && m)
            {
                GdipTranslateMatrix(m, (REAL)s_cv.imgRect.left,
                                    (REAL)s_cv.imgRect.top, MatrixOrderAppend);
                GdipScaleMatrix(m, s_cv.scale, s_cv.scale, MatrixOrderPrepend);
                GdipSetWorldTransform(g, m);
                GdipDeleteMatrix(m);
            }
            DrawHighlighterStroke(g, s_cv.hlPts, s_cv.hlCount,
                                  g_app.st.hlColor, (REAL)g_app.st.hlThickness);
            GdipResetWorldTransform(g);
            GdipResetClip(g);
        }

        /* Eraser cursor ring preview */
        if (g_app.tool == TOOL_ERASER && s_cv.mouseIn &&
            PtInRect(&s_cv.imgRect, s_cv.mousePt))
        {
            REAL diam = (REAL)g_app.st.eraserSize * s_cv.scale;
            GpPen *pDark = NULL, *pLight = NULL;
            if (diam < 6.0f) diam = 6.0f;

            GdipSetSmoothingMode(g, SmoothingModeAntiAlias);
            if (GdipCreatePen1(0xC0000000u, 2.0f, UnitPixel, &pDark) == Ok && pDark)
            {
                GdipDrawEllipse(g, pDark,
                                (REAL)s_cv.mousePt.x - diam * 0.5f,
                                (REAL)s_cv.mousePt.y - diam * 0.5f, diam, diam);
                GdipDeletePen(pDark);
            }
            if (GdipCreatePen1(0xFFFFFFFFu, 1.0f, UnitPixel, &pLight) == Ok && pLight)
            {
                GdipDrawEllipse(g, pLight,
                                (REAL)s_cv.mousePt.x - diam * 0.5f,
                                (REAL)s_cv.mousePt.y - diam * 0.5f, diam, diam);
                GdipDeletePen(pLight);
            }
        }

        GdipDeleteGraphics(g);
    }
}

/* ------------------------------------------------------------------ */
/*  Window procedure                                                   */
/* ------------------------------------------------------------------ */

static LRESULT CALLBACK CanvasProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg)
    {
    case WM_ERASEBKGND:
        return 1;

    case WM_PAINT:
    {
        PAINTSTRUCT ps;
        HDC hdc = BeginPaint(hwnd, &ps);
        BufPaint bp;
        HDC dc = BufPaint_Begin(&bp, hdc, &ps.rcPaint);
        PaintCanvas(dc, &ps.rcPaint);
        BufPaint_End(&bp);
        EndPaint(hwnd, &ps);
        return 0;
    }

    case WM_SIZE:
        InvalidateRect(hwnd, NULL, FALSE);
        return 0;

    case WM_SETCURSOR:
        if (LOWORD(lp) == HTCLIENT && s_cv.baseBmp)
        {
            POINT pt;
            GetCursorPos(&pt);
            ScreenToClient(hwnd, &pt);
            if (PtInRect(&s_cv.imgRect, pt) && g_app.tool != TOOL_NONE)
            {
                SetCursor(LoadCursorW(NULL, g_app.tool == TOOL_ERASER ? IDC_ARROW : IDC_CROSS));
                return TRUE;
            }
        }
        return DefWindowProcW(hwnd, msg, wp, lp);

    case WM_LBUTTONDOWN:
    {
        POINT pt = { GET_X_LPARAM(lp), GET_Y_LPARAM(lp) };
        GpPointF ip;

        if (!s_cv.baseBmp || g_app.tool == TOOL_NONE)
            return 0;
        if (!PtInRect(&s_cv.imgRect, pt))
            return 0;
        if (!ClientToImage(pt, &ip))
            return 0;

        PushUndoSnapshot();
        s_cv.drawing = TRUE;
        s_cv.lastPt = ip;
        SetCapture(hwnd);

        if (g_app.tool == TOOL_HIGHLIGHTER)
        {
            s_cv.hlCount = 0;
            HlPoints_Push(ip);
        }
        else
        {
            DrawStrokeSegment(ip, ip, g_app.tool);
        }

        InvalidateRect(hwnd, &s_cv.imgRect, FALSE);
        App_UpdateToolbar();
        return 0;
    }

    case WM_MOUSEMOVE:
    {
        POINT pt = { GET_X_LPARAM(lp), GET_Y_LPARAM(lp) };
        if (!s_cv.mouseIn)
        {
            TRACKMOUSEEVENT tme = { sizeof(tme), TME_LEAVE, hwnd, 0 };
            TrackMouseEvent(&tme);
            s_cv.mouseIn = TRUE;
        }
        s_cv.mousePt = pt;

        if (s_cv.drawing)
        {
            GpPointF ip;
            if (ClientToImage(pt, &ip))
            {
                if (g_app.tool == TOOL_HIGHLIGHTER)
                {
                    HlPoints_Push(ip);
                }
                else
                {
                    DrawStrokeSegment(s_cv.lastPt, ip, g_app.tool);
                    s_cv.lastPt = ip;
                }
                InvalidateRect(hwnd, &s_cv.imgRect, FALSE);
            }
        }
        else if (g_app.tool == TOOL_ERASER && s_cv.baseBmp)
        {
            InvalidateRect(hwnd, &s_cv.imgRect, FALSE);
        }
        return 0;
    }

    case WM_MOUSELEAVE:
        s_cv.mouseIn = FALSE;
        if (g_app.tool == TOOL_ERASER && s_cv.baseBmp)
            InvalidateRect(hwnd, &s_cv.imgRect, FALSE);
        return 0;

    case WM_LBUTTONUP:
        if (s_cv.drawing)
        {
            if (g_app.tool == TOOL_HIGHLIGHTER)
                CommitHighlighterStroke();
            s_cv.drawing = FALSE;
            if (GetCapture() == hwnd)
                ReleaseCapture();
            InvalidateRect(hwnd, &s_cv.imgRect, FALSE);
            App_UpdateToolbar();
        }
        return 0;

    case WM_CAPTURECHANGED:
        if (s_cv.drawing)
        {
            if (g_app.tool == TOOL_HIGHLIGHTER)
                CommitHighlighterStroke();
            s_cv.drawing = FALSE;
            InvalidateRect(hwnd, &s_cv.imgRect, FALSE);
            App_UpdateToolbar();
        }
        return 0;
    }

    return DefWindowProcW(hwnd, msg, wp, lp);
}

/* ------------------------------------------------------------------ */
/*  Public API                                                         */
/* ------------------------------------------------------------------ */

BOOL Canvas_Register(void)
{
    static BOOL s_reg = FALSE;
    WNDCLASSW wc;

    if (s_reg)
        return TRUE;

    ZeroMemory(&wc, sizeof(wc));
    wc.lpfnWndProc = CanvasProc;
    wc.hInstance = g_app.hInst;
    wc.hCursor = LoadCursorW(NULL, IDC_ARROW);
    wc.lpszClassName = SNIP_CANVAS_CLASS;
    s_reg = RegisterClassW(&wc) != 0;
    return s_reg;
}

HWND Canvas_Create(HWND parent)
{
    if (!Canvas_Register())
        return NULL;

    ZeroMemory(&s_cv, sizeof(s_cv));
    s_cv.hwnd = CreateWindowExW(0, SNIP_CANVAS_CLASS, L"",
                                WS_CHILD | WS_VISIBLE | WS_CLIPCHILDREN,
                                0, 0, 0, 0, parent, NULL, g_app.hInst, NULL);
    return s_cv.hwnd;
}

void Canvas_Shutdown(void)
{
    ClearUndoStack();
    if (s_cv.hlPts)
    {
        HeapFree(GetProcessHeap(), 0, s_cv.hlPts);
        s_cv.hlPts = NULL;
        s_cv.hlCap = 0;
        s_cv.hlCount = 0;
    }
    if (s_cv.inkBmp)
    {
        GdipDisposeImage((GpImage *)s_cv.inkBmp);
        s_cv.inkBmp = NULL;
    }
    if (s_cv.baseBmp)
    {
        GdipDisposeImage((GpImage *)s_cv.baseBmp);
        s_cv.baseBmp = NULL;
    }
    s_cv.imgW = 0;
    s_cv.imgH = 0;
}

void Canvas_SetImage(GpBitmap *bmp)
{
    UINT w = 0, h = 0;
    GpGraphics *g = NULL;

    ClearUndoStack();
    s_cv.drawing = FALSE;
    s_cv.hlCount = 0;

    if (s_cv.inkBmp)
    {
        GdipDisposeImage((GpImage *)s_cv.inkBmp);
        s_cv.inkBmp = NULL;
    }
    if (s_cv.baseBmp)
    {
        GdipDisposeImage((GpImage *)s_cv.baseBmp);
        s_cv.baseBmp = NULL;
    }
    s_cv.imgW = 0;
    s_cv.imgH = 0;

    if (bmp)
    {
        GdipGetImageWidth((GpImage *)bmp, &w);
        GdipGetImageHeight((GpImage *)bmp, &h);
        if (w > 0 && h > 0)
        {
            s_cv.baseBmp = bmp;
            s_cv.imgW = (int)w;
            s_cv.imgH = (int)h;

            /* Cap undo memory at ~64 MB total for large multi-monitor captures */
            {
                SIZE_T bytesPerSnap = InkByteSize();
                int maxByMem = bytesPerSnap > 0 ? (int)((64u * 1024u * 1024u) / bytesPerSnap) : 0;
                if (maxByMem < 1) maxByMem = 1;
                if (maxByMem > MAX_UNDO_STEPS) maxByMem = MAX_UNDO_STEPS;
                s_cv.undoCap = maxByMem;
            }

            if (GdipCreateBitmapFromScan0(s_cv.imgW, s_cv.imgH, 0,
                                          PixelFormat32bppPARGB, NULL, &s_cv.inkBmp) == Ok &&
                s_cv.inkBmp)
            {
                if (GdipGetImageGraphicsContext((GpImage *)s_cv.inkBmp, &g) == Ok && g)
                {
                    GdipGraphicsClear(g, 0x00000000u);
                    GdipDeleteGraphics(g);
                }
            }
        }
        else
        {
            GdipDisposeImage((GpImage *)bmp);
        }
    }

    if (s_cv.hwnd)
        InvalidateRect(s_cv.hwnd, NULL, FALSE);
}

BOOL Canvas_HasImage(void)
{
    return s_cv.baseBmp != NULL;
}

BOOL Canvas_GetImageSize(int *w, int *h)
{
    if (!s_cv.baseBmp)
        return FALSE;
    if (w) *w = s_cv.imgW;
    if (h) *h = s_cv.imgH;
    return TRUE;
}

BOOL Canvas_CanUndo(void)
{
    return s_cv.undoCount > 0;
}

void Canvas_Undo(void)
{
    BYTE *snap;
    if (s_cv.undoCount <= 0)
        return;

    snap = s_cv.undo[--s_cv.undoCount];
    s_cv.undo[s_cv.undoCount] = NULL;
    RestoreInkPixels(snap);
    HeapFree(GetProcessHeap(), 0, snap);

    if (s_cv.hwnd)
        InvalidateRect(s_cv.hwnd, &s_cv.imgRect, FALSE);
    App_UpdateToolbar();
    App_SetStatus(L"Undid last stroke", TRUE);
}

void Canvas_ClearAnnotations(void)
{
    GpGraphics *g = NULL;
    if (!s_cv.inkBmp)
        return;

    PushUndoSnapshot();
    if (GdipGetImageGraphicsContext((GpImage *)s_cv.inkBmp, &g) == Ok && g)
    {
        GdipGraphicsClear(g, 0x00000000u);
        GdipDeleteGraphics(g);
    }
    if (s_cv.hwnd)
        InvalidateRect(s_cv.hwnd, &s_cv.imgRect, FALSE);
    App_UpdateToolbar();
    App_SetStatus(L"Cleared all annotations", TRUE);
}

static GpBitmap *CreateCompositeBitmap(BOOL opaqueWhiteBg)
{
    GpBitmap *out = NULL;
    GpGraphics *g = NULL;

    if (!s_cv.baseBmp || s_cv.imgW <= 0 || s_cv.imgH <= 0)
        return NULL;

    if (GdipCreateBitmapFromScan0(s_cv.imgW, s_cv.imgH, 0,
                                  PixelFormat32bppARGB, NULL, &out) != Ok || !out)
        return NULL;

    if (GdipGetImageGraphicsContext((GpImage *)out, &g) == Ok && g)
    {
        if (opaqueWhiteBg)
            GdipGraphicsClear(g, 0xFFFFFFFFu);
        else
            GdipGraphicsClear(g, 0x00000000u);

        GdipSetCompositingMode(g, CompositingModeSourceOver);
        GdipDrawImageRectI(g, (GpImage *)s_cv.baseBmp, 0, 0, s_cv.imgW, s_cv.imgH);
        if (s_cv.inkBmp)
            GdipDrawImageRectI(g, (GpImage *)s_cv.inkBmp, 0, 0, s_cv.imgW, s_cv.imgH);

        GdipDeleteGraphics(g);
    }

    return out;
}

BOOL Canvas_CopyToClipboard(HWND owner)
{
    GpBitmap *comp;
    BitmapData bd;
    GpRect rc;
    SIZE_T rowBytes, imgBytes, totalBytes;
    HGLOBAL hMem;
    BITMAPINFOHEADER *bih;
    BYTE *dst;
    int y;

    comp = CreateCompositeBitmap(TRUE);
    if (!comp)
        return FALSE;

    rowBytes = (SIZE_T)s_cv.imgW * 4u;
    imgBytes = rowBytes * (SIZE_T)s_cv.imgH;
    totalBytes = sizeof(BITMAPINFOHEADER) + imgBytes;

    ZeroMemory(&bd, sizeof(bd));
    rc.X = 0;
    rc.Y = 0;
    rc.Width = s_cv.imgW;
    rc.Height = s_cv.imgH;

    if (GdipBitmapLockBits(comp, &rc, ImageLockModeRead,
                           PixelFormat32bppARGB, &bd) != Ok)
    {
        GdipDisposeImage((GpImage *)comp);
        return FALSE;
    }

    hMem = GlobalAlloc(GMEM_MOVEABLE, totalBytes);
    if (!hMem)
    {
        GdipBitmapUnlockBits(comp, &bd);
        GdipDisposeImage((GpImage *)comp);
        return FALSE;
    }

    bih = (BITMAPINFOHEADER *)GlobalLock(hMem);
    if (!bih)
    {
        GlobalFree(hMem);
        GdipBitmapUnlockBits(comp, &bd);
        GdipDisposeImage((GpImage *)comp);
        return FALSE;
    }

    ZeroMemory(bih, sizeof(*bih));
    bih->biSize = sizeof(*bih);
    bih->biWidth = s_cv.imgW;
    bih->biHeight = s_cv.imgH; /* bottom-up DIB for maximum compatibility */
    bih->biPlanes = 1;
    bih->biBitCount = 32;
    bih->biCompression = BI_RGB;
    bih->biSizeImage = (DWORD)imgBytes;

    dst = (BYTE *)(bih + 1);
    for (y = 0; y < s_cv.imgH; y++)
    {
        const BYTE *srcRow = (const BYTE *)bd.Scan0 +
                             (SIZE_T)(s_cv.imgH - 1 - y) * (SIZE_T)bd.Stride;
        CopyMemory(dst + (SIZE_T)y * rowBytes, srcRow, rowBytes);
    }

    GlobalUnlock(hMem);
    GdipBitmapUnlockBits(comp, &bd);
    GdipDisposeImage((GpImage *)comp);

    if (!OpenClipboard(owner))
    {
        GlobalFree(hMem);
        return FALSE;
    }

    EmptyClipboard();
    if (!SetClipboardData(CF_DIB, hMem))
    {
        CloseClipboard();
        GlobalFree(hMem);
        return FALSE;
    }

    CloseClipboard();
    App_SetStatus(L"Copied snip to clipboard", TRUE);
    return TRUE;
}

static BOOL FindEncoderClsid(const WCHAR *mime, CLSID *clsid)
{
    UINT num = 0, size = 0, i;
    ImageCodecInfo *info;

    if (GdipGetImageEncodersSize(&num, &size) != Ok || size == 0 || num == 0)
        return FALSE;

    info = (ImageCodecInfo *)HeapAlloc(GetProcessHeap(), 0, size);
    if (!info)
        return FALSE;

    if (GdipGetImageEncoders(num, size, info) != Ok)
    {
        HeapFree(GetProcessHeap(), 0, info);
        return FALSE;
    }

    for (i = 0; i < num; i++)
    {
        if (info[i].MimeType && lstrcmpiW(info[i].MimeType, mime) == 0)
        {
            *clsid = info[i].Clsid;
            HeapFree(GetProcessHeap(), 0, info);
            return TRUE;
        }
    }

    HeapFree(GetProcessHeap(), 0, info);
    return FALSE;
}

BOOL Canvas_SaveToFile(HWND owner)
{
    OPENFILENAMEW ofn;
    WCHAR path[MAX_PATH];
    SYSTEMTIME st;
    const WCHAR *mime = L"image/png";
    const WCHAR *ext;
    CLSID clsid;
    GpBitmap *comp;
    GpStatus status;

    if (!s_cv.baseBmp)
        return FALSE;

    GetLocalTime(&st);
    StringCchPrintfW(path, ARRAYSIZE(path),
                     L"Snip_%04u%02u%02u_%02u%02u%02u.png",
                     st.wYear, st.wMonth, st.wDay,
                     st.wHour, st.wMinute, st.wSecond);

    ZeroMemory(&ofn, sizeof(ofn));
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = owner;
    ofn.lpstrFilter =
        L"PNG Image (*.png)\0*.png\0"
        L"JPEG Image (*.jpg;*.jpeg)\0*.jpg;*.jpeg\0"
        L"Bitmap Image (*.bmp)\0*.bmp\0\0";
    ofn.lpstrFile = path;
    ofn.nMaxFile = ARRAYSIZE(path);
    ofn.nFilterIndex = 1;
    ofn.lpstrDefExt = L"png";
    ofn.Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST;

    if (!GetSaveFileNameW(&ofn))
        return FALSE;

    ext = PathFindExtensionW(path);
    if (lstrcmpiW(ext, L".jpg") == 0 || lstrcmpiW(ext, L".jpeg") == 0)
        mime = L"image/jpeg";
    else if (lstrcmpiW(ext, L".bmp") == 0)
        mime = L"image/bmp";
    else
        mime = L"image/png";

    if (!FindEncoderClsid(mime, &clsid))
    {
        App_SetStatus(L"No image encoder available for this format", TRUE);
        return FALSE;
    }

    comp = CreateCompositeBitmap(lstrcmpiW(mime, L"image/png") != 0);
    if (!comp)
        return FALSE;

    status = GdipSaveImageToFile((GpImage *)comp, path, &clsid, NULL);
    GdipDisposeImage((GpImage *)comp);

    if (status == Ok)
    {
        WCHAR msg[MAX_PATH + 32];
        StringCchPrintfW(msg, ARRAYSIZE(msg), L"Saved %s", PathFindFileNameW(path));
        App_SetStatus(msg, TRUE);
        return TRUE;
    }

    App_SetStatus(L"Failed to save image", TRUE);
    return FALSE;
}

void Canvas_OnThemeChanged(void)
{
    if (s_cv.hwnd)
        InvalidateRect(s_cv.hwnd, NULL, FALSE);
}
