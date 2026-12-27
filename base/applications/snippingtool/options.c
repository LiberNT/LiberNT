/*
 * PROJECT:     LiberNT Snipping Tool
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Win11 Fluent options page for pen, highlighter, and eraser
 * COPYRIGHT:   Copyright 2026 LiberNT Contributors
 *
 * CREDITS / REFERENCES:
 *   - ksnip (https://github.com/ksnip/ksnip): annotation tool color and
 *     thickness configuration UX.
 */

#include "app.h"

#define SNIP_OPTIONS_CLASS L"SnipTool11Options"

static const COLORREF s_penSwatches[] =
{
    RGB(0x1B, 0x1B, 0x1B),  /* Black     */
    RGB(0x61, 0x61, 0x61),  /* Gray      */
    RGB(0xFF, 0xFF, 0xFF),  /* White     */
    RGB(0xE8, 0x11, 0x23),  /* Red       */
    RGB(0xF7, 0x63, 0x0C),  /* Orange    */
    RGB(0xFF, 0xB9, 0x00),  /* Yellow    */
    RGB(0x10, 0x7C, 0x10),  /* Green     */
    RGB(0x00, 0x99, 0xBC),  /* Teal      */
    RGB(0x00, 0x67, 0xC0),  /* Blue      */
    RGB(0x88, 0x17, 0x98),  /* Purple    */
};

static const COLORREF s_hlSwatches[] =
{
    RGB(0xFF, 0xEA, 0x00),  /* Yellow    */
    RGB(0x76, 0xFF, 0x03),  /* Lime      */
    RGB(0x00, 0xE5, 0xFF),  /* Cyan      */
    RGB(0xFF, 0x40, 0x81),  /* Pink      */
    RGB(0xFF, 0x91, 0x00),  /* Orange    */
    RGB(0xD5, 0x00, 0xF9),  /* Purple    */
    RGB(0xFF, 0x17, 0x44),  /* Red       */
    RGB(0x29, 0x79, 0xFF),  /* Blue      */
};

enum
{
    SLIDER_NONE = 0,
    SLIDER_PEN_THICK = 1,
    SLIDER_HL_THICK = 2,
    SLIDER_ERASER_SIZE = 3
};

typedef struct _OptionsLayout
{
    RECT penColorCard;
    RECT penSw[ARRAYSIZE(s_penSwatches)];
    RECT penCustomBtn;

    RECT penThickCard;
    RECT penSlider;
    RECT penPreview;

    RECT hlColorCard;
    RECT hlSw[ARRAYSIZE(s_hlSwatches)];
    RECT hlCustomBtn;

    RECT hlThickCard;
    RECT hlSlider;
    RECT hlPreview;

    RECT erCard;
    RECT erSlider;
    RECT erPreview;

    RECT backBtn;
    int  contentH;
} OptionsLayout;

typedef struct _OptionsState
{
    HWND          hwnd;
    int           scrollY;
    int           dragSlider;
    COLORREF      customColors[16];
    OptionsLayout lay;
} OptionsState;

static OptionsState s_opt;

static void ComputeLayout(const RECT *rc, OptionsLayout *l)
{
    int maxW = DpiScale(760);
    int w = (rc->right - rc->left) - DpiScale(48);
    int x, y, i;
    int swSize = DpiScale(26);
    int swGap = DpiScale(8);

    ZeroMemory(l, sizeof(*l));
    if (w > maxW) w = maxW;
    if (w < DpiScale(320)) w = DpiScale(320);
    x = rc->left + ((rc->right - rc->left) - w) / 2;
    if (x < rc->left + DpiScale(16)) x = rc->left + DpiScale(16);
    y = rc->top + DpiScale(18) - s_opt.scrollY;

    /* Header row + Back button */
    l->backBtn.left = x + w - DpiScale(130);
    l->backBtn.top = y;
    l->backBtn.right = x + w;
    l->backBtn.bottom = y + DpiScale(32);
    y += DpiScale(48);

    /* Pen section header spacer */
    y += DpiScale(28);

    /* Pen color card */
    l->penColorCard.left = x;
    l->penColorCard.top = y;
    l->penColorCard.right = x + w;
    l->penColorCard.bottom = y + DpiScale(64);
    {
        int sx = x + DpiScale(180);
        int sy = y + (DpiScale(64) - swSize) / 2;
        for (i = 0; i < (int)ARRAYSIZE(s_penSwatches); i++)
        {
            l->penSw[i].left = sx;
            l->penSw[i].top = sy;
            l->penSw[i].right = sx + swSize;
            l->penSw[i].bottom = sy + swSize;
            sx += swSize + swGap;
        }
        l->penCustomBtn.left = l->penColorCard.right - DpiScale(104);
        l->penCustomBtn.top = y + DpiScale(17);
        l->penCustomBtn.right = l->penColorCard.right - DpiScale(16);
        l->penCustomBtn.bottom = y + DpiScale(47);
    }
    y += DpiScale(68);

    /* Pen thickness card */
    l->penThickCard.left = x;
    l->penThickCard.top = y;
    l->penThickCard.right = x + w;
    l->penThickCard.bottom = y + DpiScale(104);
    l->penSlider.left = x + DpiScale(180);
    l->penSlider.top = y + DpiScale(14);
    l->penSlider.right = l->penThickCard.right - DpiScale(72);
    l->penSlider.bottom = y + DpiScale(42);
    l->penPreview.left = x + DpiScale(16);
    l->penPreview.top = y + DpiScale(52);
    l->penPreview.right = l->penThickCard.right - DpiScale(16);
    l->penPreview.bottom = y + DpiScale(92);
    y += DpiScale(124);

    /* Highlighter section header spacer */
    y += DpiScale(28);

    /* Highlighter color card */
    l->hlColorCard.left = x;
    l->hlColorCard.top = y;
    l->hlColorCard.right = x + w;
    l->hlColorCard.bottom = y + DpiScale(64);
    {
        int sx = x + DpiScale(180);
        int sy = y + (DpiScale(64) - swSize) / 2;
        for (i = 0; i < (int)ARRAYSIZE(s_hlSwatches); i++)
        {
            l->hlSw[i].left = sx;
            l->hlSw[i].top = sy;
            l->hlSw[i].right = sx + swSize;
            l->hlSw[i].bottom = sy + swSize;
            sx += swSize + swGap;
        }
        l->hlCustomBtn.left = l->hlColorCard.right - DpiScale(104);
        l->hlCustomBtn.top = y + DpiScale(17);
        l->hlCustomBtn.right = l->hlColorCard.right - DpiScale(16);
        l->hlCustomBtn.bottom = y + DpiScale(47);
    }
    y += DpiScale(68);

    /* Highlighter thickness card */
    l->hlThickCard.left = x;
    l->hlThickCard.top = y;
    l->hlThickCard.right = x + w;
    l->hlThickCard.bottom = y + DpiScale(114);
    l->hlSlider.left = x + DpiScale(180);
    l->hlSlider.top = y + DpiScale(14);
    l->hlSlider.right = l->hlThickCard.right - DpiScale(72);
    l->hlSlider.bottom = y + DpiScale(42);
    l->hlPreview.left = x + DpiScale(16);
    l->hlPreview.top = y + DpiScale(52);
    l->hlPreview.right = l->hlThickCard.right - DpiScale(16);
    l->hlPreview.bottom = y + DpiScale(102);
    y += DpiScale(134);

    /* Eraser section header spacer */
    y += DpiScale(28);

    /* Eraser size card */
    l->erCard.left = x;
    l->erCard.top = y;
    l->erCard.right = x + w;
    l->erCard.bottom = y + DpiScale(92);
    l->erSlider.left = x + DpiScale(180);
    l->erSlider.top = y + DpiScale(14);
    l->erSlider.right = l->erCard.right - DpiScale(72);
    l->erSlider.bottom = y + DpiScale(42);
    l->erPreview.left = x + DpiScale(16);
    l->erPreview.top = y + DpiScale(46);
    l->erPreview.right = l->erCard.right - DpiScale(16);
    l->erPreview.bottom = y + DpiScale(84);
    y += DpiScale(112);

    l->contentH = y + s_opt.scrollY - rc->top;
}

static void DrawFluentSlider(HDC dc, const RECT *r, int minVal, int maxVal, int val)
{
    int cy = (r->top + r->bottom) / 2;
    int thumbR = DpiScale(8);
    int trackL = r->left + thumbR;
    int trackR = r->right - thumbR;
    int trackW = trackR - trackL;
    int tx;
    RECT track, active, knobOuter, knobInner;

    if (trackW < 1) trackW = 1;
    if (val < minVal) val = minVal;
    if (val > maxVal) val = maxVal;
    tx = trackL + MulDiv(val - minVal, trackW, maxVal - minVal);

    track.left = trackL;
    track.top = cy - DpiScale(2);
    track.right = trackR;
    track.bottom = cy + DpiScale(2);
    FillRoundRect(dc, &track, g_theme.divider, CLR_NONE, DpiScale(2));

    active.left = trackL;
    active.top = cy - DpiScale(2);
    active.right = tx;
    active.bottom = cy + DpiScale(2);
    if (active.right > active.left)
        FillRoundRect(dc, &active, g_theme.accent, CLR_NONE, DpiScale(2));

    knobOuter.left = tx - thumbR;
    knobOuter.top = cy - thumbR;
    knobOuter.right = tx + thumbR;
    knobOuter.bottom = cy + thumbR;
    FillRoundRect(dc, &knobOuter, g_theme.cardBg, g_theme.inputBorder, thumbR);

    knobInner.left = tx - DpiScale(4);
    knobInner.top = cy - DpiScale(4);
    knobInner.right = tx + DpiScale(4);
    knobInner.bottom = cy + DpiScale(4);
    FillRoundRect(dc, &knobInner, g_theme.accent, CLR_NONE, DpiScale(4));
}

static int ValueFromSliderX(const RECT *r, int x, int minVal, int maxVal)
{
    int thumbR = DpiScale(8);
    int trackL = r->left + thumbR;
    int trackR = r->right - thumbR;
    int trackW = trackR - trackL;
    int v;

    if (trackW <= 0)
        return minVal;
    if (x < trackL) x = trackL;
    if (x > trackR) x = trackR;
    v = minVal + MulDiv(x - trackL, maxVal - minVal, trackW);
    if (v < minVal) v = minVal;
    if (v > maxVal) v = maxVal;
    return v;
}

static void DrawSwatch(HDC dc, const RECT *r, COLORREF color, BOOL selected)
{
    if (selected)
    {
        RECT ring = { r->left - DpiScale(3), r->top - DpiScale(3), r->right + DpiScale(3), r->bottom + DpiScale(3) };
        FillRoundRect(dc, &ring, CLR_NONE, g_theme.accent, DpiScale(7));
    }
    FillRoundRect(dc, r, color, g_theme.inputBorder, DpiScale(5));
}

static void DrawStrokePreview(HDC dc, const RECT *r, COLORREF color, BYTE alpha, int thickness)
{
    GpGraphics *g = NULL;
    GpPen *pen = NULL;
    int cy = (r->top + r->bottom) / 2;
    int x0 = r->left + DpiScale(24);
    int x1 = r->right - DpiScale(24);
    int mid = (x0 + x1) / 2;

    FillRoundRect(dc, r, g_theme.inputBg, g_theme.cardBorder, DpiScale(5));

    if (alpha < 255)
    {
        DrawTextClip(dc, L"Sample highlighted text preview   0123456789   LiberNT Snipping Tool",
                     r, g_theme.fBody, g_theme.textMain,
                     DT_CENTER | DT_SINGLELINE | DT_VCENTER);
    }

    if (GdipCreateFromHDC(dc, &g) == Ok && g)
    {
        GdipSetSmoothingMode(g, SmoothingModeAntiAlias);
        if (GdipCreatePen1(GP_ARGB(color, alpha), (REAL)thickness, UnitPixel, &pen) == Ok && pen)
        {
            GdipSetPenStartCap(pen, LineCapRound);
            GdipSetPenEndCap(pen, LineCapRound);
            GdipSetPenLineJoin(pen, LineJoinRound);
            if (alpha < 255)
            {
                GdipDrawLine(g, pen, (REAL)x0, (REAL)cy, (REAL)x1, (REAL)cy);
            }
            else
            {
                GdipDrawBezier(g, pen,
                               (REAL)x0, (REAL)cy,
                               (REAL)(x0 + (mid - x0) / 2), (REAL)(cy - DpiScale(10)),
                               (REAL)(mid + (x1 - mid) / 2), (REAL)(cy + DpiScale(10)),
                               (REAL)x1, (REAL)cy);
            }
            GdipDeletePen(pen);
        }
        GdipDeleteGraphics(g);
    }
}

static void DrawEraserPreview(HDC dc, const RECT *r, int size)
{
    GpGraphics *g = NULL;
    GpPen *pen = NULL;
    int cx = (r->left + r->right) / 2;
    int cy = (r->top + r->bottom) / 2;
    int d = size;

    FillRoundRect(dc, r, g_theme.inputBg, g_theme.cardBorder, DpiScale(5));
    if (d > (r->bottom - r->top) - DpiScale(8))
        d = (r->bottom - r->top) - DpiScale(8);
    if (d < 6) d = 6;

    if (GdipCreateFromHDC(dc, &g) == Ok && g)
    {
        GdipSetSmoothingMode(g, SmoothingModeAntiAlias);
        if (GdipCreatePen1(GP_ARGB(g_theme.textSec, 255), 1.5f, UnitPixel, &pen) == Ok && pen)
        {
            GdipDrawEllipse(g, pen,
                            (REAL)cx - (REAL)d * 0.5f,
                            (REAL)cy - (REAL)d * 0.5f,
                            (REAL)d, (REAL)d);
            GdipDeletePen(pen);
        }
        GdipDeleteGraphics(g);
    }
}

static void PaintOptions(HDC dc, const RECT *rcPaint)
{
    RECT rc, hdr, lbl, valR;
    WCHAR buf[32];
    int i;
    OptionsLayout *l = &s_opt.lay;

    GetClientRect(s_opt.hwnd, &rc);
    ComputeLayout(&rc, l);
    FillRect32(dc, rcPaint, g_theme.listBg);

    /* Title */
    hdr.left = l->penColorCard.left;
    hdr.top = l->backBtn.top;
    hdr.right = l->backBtn.left - DpiScale(12);
    hdr.bottom = l->backBtn.bottom;
    DrawTextClip(dc, L"Annotation Options", &hdr, g_theme.fTitle, g_theme.textMain,
                 DT_LEFT | DT_SINGLELINE | DT_VCENTER);

    /* Back button */
    FillRoundRect(dc, &l->backBtn, g_theme.cardBg, g_theme.inputBorder, DpiScale(4));
    {
        RECT ir = { l->backBtn.left + DpiScale(12), l->backBtn.top + DpiScale(8),
                    l->backBtn.left + DpiScale(28), l->backBtn.bottom - DpiScale(8) };
        RECT tr = { ir.right + DpiScale(6), l->backBtn.top, l->backBtn.right - DpiScale(8), l->backBtn.bottom };
        DrawGlyph(dc, &ir, IC_BACK, g_theme.textMain);
        DrawTextClip(dc, L"Back to snip", &tr, g_theme.fBody, g_theme.textMain,
                     DT_LEFT | DT_SINGLELINE | DT_VCENTER);
    }

    /* ---- Pen section ---- */
    hdr.left = l->penColorCard.left;
    hdr.right = l->penColorCard.right;
    hdr.top = l->penColorCard.top - DpiScale(26);
    hdr.bottom = l->penColorCard.top - DpiScale(4);
    DrawTextClip(dc, L"Pen", &hdr, g_theme.fBodySemi, g_theme.textMain,
                 DT_LEFT | DT_SINGLELINE | DT_VCENTER);

    FillRoundRect(dc, &l->penColorCard, g_theme.cardBg, g_theme.cardBorder, DpiScale(6));
    lbl.left = l->penColorCard.left + DpiScale(16);
    lbl.top = l->penColorCard.top;
    lbl.right = l->penColorCard.left + DpiScale(170);
    lbl.bottom = l->penColorCard.bottom;
    DrawTextClip(dc, L"Color", &lbl, g_theme.fBody, g_theme.textMain,
                 DT_LEFT | DT_SINGLELINE | DT_VCENTER);
    for (i = 0; i < (int)ARRAYSIZE(s_penSwatches); i++)
        DrawSwatch(dc, &l->penSw[i], s_penSwatches[i], g_app.st.penColor == s_penSwatches[i]);
    FillRoundRect(dc, &l->penCustomBtn, g_theme.inputBg, g_theme.inputBorder, DpiScale(4));
    DrawTextClip(dc, L"Custom...", &l->penCustomBtn, g_theme.fBody, g_theme.textMain,
                 DT_CENTER | DT_SINGLELINE | DT_VCENTER);

    FillRoundRect(dc, &l->penThickCard, g_theme.cardBg, g_theme.cardBorder, DpiScale(6));
    lbl.left = l->penThickCard.left + DpiScale(16);
    lbl.top = l->penThickCard.top + DpiScale(12);
    lbl.right = l->penThickCard.left + DpiScale(170);
    lbl.bottom = l->penThickCard.top + DpiScale(44);
    DrawTextClip(dc, L"Thickness", &lbl, g_theme.fBody, g_theme.textMain,
                 DT_LEFT | DT_SINGLELINE | DT_VCENTER);
    DrawFluentSlider(dc, &l->penSlider, 1, 24, (int)g_app.st.penThickness);
    StringCchPrintfW(buf, ARRAYSIZE(buf), L"%lu px", (unsigned long)g_app.st.penThickness);
    valR.left = l->penSlider.right + DpiScale(8);
    valR.top = l->penSlider.top;
    valR.right = l->penThickCard.right - DpiScale(16);
    valR.bottom = l->penSlider.bottom;
    DrawTextClip(dc, buf, &valR, g_theme.fBodySemi, g_theme.textSec,
                 DT_RIGHT | DT_SINGLELINE | DT_VCENTER);
    DrawStrokePreview(dc, &l->penPreview, g_app.st.penColor, 255, (int)g_app.st.penThickness);

    /* ---- Highlighter section ---- */
    hdr.left = l->hlColorCard.left;
    hdr.right = l->hlColorCard.right;
    hdr.top = l->hlColorCard.top - DpiScale(26);
    hdr.bottom = l->hlColorCard.top - DpiScale(4);
    DrawTextClip(dc, L"Highlighter", &hdr, g_theme.fBodySemi, g_theme.textMain,
                 DT_LEFT | DT_SINGLELINE | DT_VCENTER);

    FillRoundRect(dc, &l->hlColorCard, g_theme.cardBg, g_theme.cardBorder, DpiScale(6));
    lbl.left = l->hlColorCard.left + DpiScale(16);
    lbl.top = l->hlColorCard.top;
    lbl.right = l->hlColorCard.left + DpiScale(170);
    lbl.bottom = l->hlColorCard.bottom;
    DrawTextClip(dc, L"Color", &lbl, g_theme.fBody, g_theme.textMain,
                 DT_LEFT | DT_SINGLELINE | DT_VCENTER);
    for (i = 0; i < (int)ARRAYSIZE(s_hlSwatches); i++)
        DrawSwatch(dc, &l->hlSw[i], s_hlSwatches[i], g_app.st.hlColor == s_hlSwatches[i]);
    FillRoundRect(dc, &l->hlCustomBtn, g_theme.inputBg, g_theme.inputBorder, DpiScale(4));
    DrawTextClip(dc, L"Custom...", &l->hlCustomBtn, g_theme.fBody, g_theme.textMain,
                 DT_CENTER | DT_SINGLELINE | DT_VCENTER);

    FillRoundRect(dc, &l->hlThickCard, g_theme.cardBg, g_theme.cardBorder, DpiScale(6));
    lbl.left = l->hlThickCard.left + DpiScale(16);
    lbl.top = l->hlThickCard.top + DpiScale(12);
    lbl.right = l->hlThickCard.left + DpiScale(170);
    lbl.bottom = l->hlThickCard.top + DpiScale(44);
    DrawTextClip(dc, L"Thickness", &lbl, g_theme.fBody, g_theme.textMain,
                 DT_LEFT | DT_SINGLELINE | DT_VCENTER);
    DrawFluentSlider(dc, &l->hlSlider, 6, 48, (int)g_app.st.hlThickness);
    StringCchPrintfW(buf, ARRAYSIZE(buf), L"%lu px", (unsigned long)g_app.st.hlThickness);
    valR.left = l->hlSlider.right + DpiScale(8);
    valR.top = l->hlSlider.top;
    valR.right = l->hlThickCard.right - DpiScale(16);
    valR.bottom = l->hlSlider.bottom;
    DrawTextClip(dc, buf, &valR, g_theme.fBodySemi, g_theme.textSec,
                 DT_RIGHT | DT_SINGLELINE | DT_VCENTER);
    DrawStrokePreview(dc, &l->hlPreview, g_app.st.hlColor, 110, (int)g_app.st.hlThickness);

    /* ---- Eraser section ---- */
    hdr.left = l->erCard.left;
    hdr.right = l->erCard.right;
    hdr.top = l->erCard.top - DpiScale(26);
    hdr.bottom = l->erCard.top - DpiScale(4);
    DrawTextClip(dc, L"Eraser", &hdr, g_theme.fBodySemi, g_theme.textMain,
                 DT_LEFT | DT_SINGLELINE | DT_VCENTER);

    FillRoundRect(dc, &l->erCard, g_theme.cardBg, g_theme.cardBorder, DpiScale(6));
    lbl.left = l->erCard.left + DpiScale(16);
    lbl.top = l->erCard.top + DpiScale(12);
    lbl.right = l->erCard.left + DpiScale(170);
    lbl.bottom = l->erCard.top + DpiScale(44);
    DrawTextClip(dc, L"Size", &lbl, g_theme.fBody, g_theme.textMain,
                 DT_LEFT | DT_SINGLELINE | DT_VCENTER);
    DrawFluentSlider(dc, &l->erSlider, 8, 64, (int)g_app.st.eraserSize);
    StringCchPrintfW(buf, ARRAYSIZE(buf), L"%lu px", (unsigned long)g_app.st.eraserSize);
    valR.left = l->erSlider.right + DpiScale(8);
    valR.top = l->erSlider.top;
    valR.right = l->erCard.right - DpiScale(16);
    valR.bottom = l->erSlider.bottom;
    DrawTextClip(dc, buf, &valR, g_theme.fBodySemi, g_theme.textSec,
                 DT_RIGHT | DT_SINGLELINE | DT_VCENTER);
    DrawEraserPreview(dc, &l->erPreview, (int)g_app.st.eraserSize);
}

static void PickCustomColor(COLORREF *target)
{
    CHOOSECOLORW cc;
    ZeroMemory(&cc, sizeof(cc));
    cc.lStructSize = sizeof(cc);
    cc.hwndOwner = g_app.hFrame;
    cc.lpCustColors = s_opt.customColors;
    cc.rgbResult = *target;
    cc.Flags = CC_FULLOPEN | CC_RGBINIT;
    if (ChooseColorW(&cc))
    {
        *target = cc.rgbResult;
        Settings_Save();
        App_UpdateToolbar();
        InvalidateRect(s_opt.hwnd, NULL, FALSE);
    }
}

static void ApplySliderAt(int slider, int x)
{
    OptionsLayout *l = &s_opt.lay;
    switch (slider)
    {
    case SLIDER_PEN_THICK:
        g_app.st.penThickness = (DWORD)ValueFromSliderX(&l->penSlider, x, 1, 24);
        break;
    case SLIDER_HL_THICK:
        g_app.st.hlThickness = (DWORD)ValueFromSliderX(&l->hlSlider, x, 6, 48);
        break;
    case SLIDER_ERASER_SIZE:
        g_app.st.eraserSize = (DWORD)ValueFromSliderX(&l->erSlider, x, 8, 64);
        break;
    default:
        return;
    }
    InvalidateRect(s_opt.hwnd, NULL, FALSE);
}

static void ClampScroll(void)
{
    RECT rc;
    int viewH, maxScroll;
    GetClientRect(s_opt.hwnd, &rc);
    ComputeLayout(&rc, &s_opt.lay);
    viewH = rc.bottom - rc.top;
    maxScroll = s_opt.lay.contentH - viewH + DpiScale(20);
    if (maxScroll < 0) maxScroll = 0;
    if (s_opt.scrollY > maxScroll) s_opt.scrollY = maxScroll;
    if (s_opt.scrollY < 0) s_opt.scrollY = 0;
}

static LRESULT CALLBACK OptionsProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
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
        PaintOptions(dc, &ps.rcPaint);
        BufPaint_End(&bp);
        EndPaint(hwnd, &ps);
        return 0;
    }

    case WM_SIZE:
        ClampScroll();
        InvalidateRect(hwnd, NULL, FALSE);
        return 0;

    case WM_MOUSEWHEEL:
    {
        int delta = GET_WHEEL_DELTA_WPARAM(wp);
        s_opt.scrollY -= (delta / 120) * DpiScale(40);
        ClampScroll();
        InvalidateRect(hwnd, NULL, FALSE);
        return 0;
    }

    case WM_LBUTTONDOWN:
    {
        POINT pt = { GET_X_LPARAM(lp), GET_Y_LPARAM(lp) };
        OptionsLayout *l = &s_opt.lay;
        int i;

        if (PtInRect(&l->backBtn, pt))
        {
            App_ToggleOptions(FALSE);
            return 0;
        }
        for (i = 0; i < (int)ARRAYSIZE(s_penSwatches); i++)
        {
            if (PtInRect(&l->penSw[i], pt))
            {
                g_app.st.penColor = s_penSwatches[i];
                Settings_Save();
                App_UpdateToolbar();
                InvalidateRect(hwnd, NULL, FALSE);
                return 0;
            }
        }
        if (PtInRect(&l->penCustomBtn, pt))
        {
            PickCustomColor(&g_app.st.penColor);
            return 0;
        }
        for (i = 0; i < (int)ARRAYSIZE(s_hlSwatches); i++)
        {
            if (PtInRect(&l->hlSw[i], pt))
            {
                g_app.st.hlColor = s_hlSwatches[i];
                Settings_Save();
                App_UpdateToolbar();
                InvalidateRect(hwnd, NULL, FALSE);
                return 0;
            }
        }
        if (PtInRect(&l->hlCustomBtn, pt))
        {
            PickCustomColor(&g_app.st.hlColor);
            return 0;
        }
        if (PtInRect(&l->penSlider, pt))
        {
            s_opt.dragSlider = SLIDER_PEN_THICK;
            SetCapture(hwnd);
            ApplySliderAt(SLIDER_PEN_THICK, pt.x);
            return 0;
        }
        if (PtInRect(&l->hlSlider, pt))
        {
            s_opt.dragSlider = SLIDER_HL_THICK;
            SetCapture(hwnd);
            ApplySliderAt(SLIDER_HL_THICK, pt.x);
            return 0;
        }
        if (PtInRect(&l->erSlider, pt))
        {
            s_opt.dragSlider = SLIDER_ERASER_SIZE;
            SetCapture(hwnd);
            ApplySliderAt(SLIDER_ERASER_SIZE, pt.x);
            return 0;
        }
        return 0;
    }

    case WM_MOUSEMOVE:
        if (s_opt.dragSlider != SLIDER_NONE)
        {
            ApplySliderAt(s_opt.dragSlider, GET_X_LPARAM(lp));
            return 0;
        }
        return 0;

    case WM_LBUTTONUP:
        if (s_opt.dragSlider != SLIDER_NONE)
        {
            s_opt.dragSlider = SLIDER_NONE;
            if (GetCapture() == hwnd)
                ReleaseCapture();
            Settings_Save();
            App_UpdateToolbar();
            return 0;
        }
        return 0;

    case WM_CAPTURECHANGED:
        if (s_opt.dragSlider != SLIDER_NONE)
        {
            s_opt.dragSlider = SLIDER_NONE;
            Settings_Save();
        }
        return 0;
    }

    return DefWindowProcW(hwnd, msg, wp, lp);
}

BOOL Options_Register(void)
{
    static BOOL s_reg = FALSE;
    WNDCLASSW wc;

    if (s_reg)
        return TRUE;

    ZeroMemory(&wc, sizeof(wc));
    wc.lpfnWndProc = OptionsProc;
    wc.hInstance = g_app.hInst;
    wc.hCursor = LoadCursorW(NULL, IDC_ARROW);
    wc.lpszClassName = SNIP_OPTIONS_CLASS;
    s_reg = RegisterClassW(&wc) != 0;
    return s_reg;
}

HWND Options_Create(HWND parent)
{
    if (!Options_Register())
        return NULL;

    ZeroMemory(&s_opt, sizeof(s_opt));
    s_opt.hwnd = CreateWindowExW(0, SNIP_OPTIONS_CLASS, L"",
                                 WS_CHILD | WS_CLIPCHILDREN,
                                 0, 0, 0, 0, parent, NULL, g_app.hInst, NULL);
    return s_opt.hwnd;
}

void Options_OnThemeChanged(void)
{
    if (s_opt.hwnd)
        InvalidateRect(s_opt.hwnd, NULL, FALSE);
}
