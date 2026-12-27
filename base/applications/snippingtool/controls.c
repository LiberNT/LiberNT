/*
 * PROJECT:     LiberNT Snipping Tool
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Win11 Fluent toolbar button strip widget
 * COPYRIGHT:   Copyright 2026 LiberNT Contributors
 */

#include "app.h"

void BtnStrip_Init(BtnStrip *s, HWND hwnd)
{
    ZeroMemory(s, sizeof(*s));
    s->hot = -1;
    s->pressed = -1;
    s->hwnd = hwnd;
}

void BtnStrip_Clear(BtnStrip *s)
{
    s->n = 0;
    s->hot = -1;
    s->pressed = -1;
}

UiBtn *BtnStrip_Add(BtnStrip *s, int id, const WCHAR *text, IconId icon, UINT style, BOOL enabled)
{
    UiBtn *btn;

    if (s->n >= MAX_STRIP_BTNS)
        return NULL;

    btn = &s->b[s->n++];
    ZeroMemory(btn, sizeof(*btn));
    btn->id = id;
    StringCchCopyW(btn->text, ARRAYSIZE(btn->text), text ? text : L"");
    btn->icon = icon;
    btn->style = style;
    btn->enabled = enabled;
    return btn;
}

void BtnStrip_AddSeparator(BtnStrip *s)
{
    BtnStrip_Add(s, 0, L"", IC_NONE, BS_SEPARATOR, FALSE);
}

void BtnStrip_SetEnabled(BtnStrip *s, int id, BOOL en)
{
    int i;
    for (i = 0; i < s->n; i++)
    {
        if (s->b[i].id == id && s->b[i].enabled != en)
        {
            s->b[i].enabled = en;
            if (s->hwnd)
                InvalidateRect(s->hwnd, &s->b[i].r, FALSE);
        }
    }
}

void BtnStrip_SetChecked(BtnStrip *s, int id, BOOL checked)
{
    int i;
    for (i = 0; i < s->n; i++)
    {
        if (s->b[i].id == id && s->b[i].checked != checked)
        {
            s->b[i].checked = checked;
            if (s->hwnd)
                InvalidateRect(s->hwnd, &s->b[i].r, FALSE);
        }
    }
}

void BtnStrip_SetText(BtnStrip *s, int id, const WCHAR *text, IconId icon)
{
    int i;
    for (i = 0; i < s->n; i++)
    {
        if (s->b[i].id == id)
        {
            StringCchCopyW(s->b[i].text, ARRAYSIZE(s->b[i].text), text ? text : L"");
            if (icon != IC_COUNT)
                s->b[i].icon = icon;
            if (s->hwnd)
                InvalidateRect(s->hwnd, &s->b[i].r, FALSE);
        }
    }
}

void BtnStrip_SetSwatch(BtnStrip *s, int id, COLORREF color)
{
    int i;
    for (i = 0; i < s->n; i++)
    {
        if (s->b[i].id == id)
        {
            s->b[i].hasSwatch = TRUE;
            s->b[i].swatchColor = color;
            if (s->hwnd)
                InvalidateRect(s->hwnd, &s->b[i].r, FALSE);
        }
    }
}

BOOL BtnStrip_GetRect(const BtnStrip *s, int id, RECT *out)
{
    int i;
    for (i = 0; i < s->n; i++)
    {
        if (s->b[i].id == id)
        {
            if (out)
                *out = s->b[i].r;
            return TRUE;
        }
    }
    return FALSE;
}

void BtnStrip_ClipTo(BtnStrip *s, const RECT *area)
{
    s->clip = *area;
    s->clipped = TRUE;
}

static BOOL VisibleRect(const BtnStrip *s, int index, RECT *visible)
{
    return IntersectRect(visible, &s->b[index].r, s->clipped ? &s->clip : &s->b[index].r);
}

static int BtnMeasure(const UiBtn *btn)
{
    HDC dc;
    HGDIOBJ old;
    SIZE sz = { 0, 0 };
    int w;

    if (btn->style == BS_SEPARATOR)
        return DpiScale(11);
    if (btn->style == BS_ICONONLY)
        return DpiScale(34);

    dc = GetDC(NULL);
    old = SelectObject(dc, g_theme.fBody);
    if (btn->text[0])
        GetTextExtentPoint32W(dc, btn->text, lstrlenW(btn->text), &sz);
    SelectObject(dc, old);
    ReleaseDC(NULL, dc);

    w = sz.cx + DpiScale(20);
    if (btn->icon != IC_NONE)
        w += DpiScale(21);
    if (btn->dropdown)
        w += DpiScale(15);
    if (w < DpiScale(56))
        w = DpiScale(56);
    return w;
}

int BtnStrip_LayoutLeft(BtnStrip *s, const RECT *area, int gap)
{
    int x = area->left;
    int h = DpiScale(32);
    int y = area->top + ((area->bottom - area->top) - h) / 2;
    int i;

    for (i = 0; i < s->n; i++)
    {
        int w = BtnMeasure(&s->b[i]);
        s->b[i].r.left = x;
        s->b[i].r.right = x + w;
        s->b[i].r.top = y;
        s->b[i].r.bottom = y + h;
        x += w + gap;
    }
    return s->n ? (x - gap - area->left) : 0;
}

int BtnStrip_LayoutRight(BtnStrip *s, const RECT *area, int gap)
{
    int x = area->right;
    int h = DpiScale(32);
    int y = area->top + ((area->bottom - area->top) - h) / 2;
    int i;

    for (i = s->n - 1; i >= 0; i--)
    {
        int w = BtnMeasure(&s->b[i]);
        x -= w;
        s->b[i].r.left = x;
        s->b[i].r.right = x + w;
        s->b[i].r.top = y;
        s->b[i].r.bottom = y + h;
        x -= gap;
    }
    return s->n ? (area->right - x - gap) : 0;
}

void BtnStrip_Paint(const BtnStrip *s, HDC dc)
{
    int saved = SaveDC(dc);
    int i;

    if (s->clipped)
        IntersectClipRect(dc, s->clip.left, s->clip.top, s->clip.right, s->clip.bottom);

    for (i = 0; i < s->n; i++)
    {
        const UiBtn *btn = &s->b[i];
        BOOL isHot = (s->hot == i) && btn->enabled;
        BOOL isDown = (s->pressed == i) && btn->enabled;
        COLORREF fill = CLR_NONE;
        COLORREF border = CLR_NONE;
        COLORREF txt = g_theme.textMain;
        int cx, gy;

        if (btn->style == BS_SEPARATOR)
        {
            int sx = (btn->r.left + btn->r.right) / 2;
            DrawVLine(dc, sx, btn->r.top + DpiScale(6), btn->r.bottom - DpiScale(6), g_theme.divider);
            continue;
        }

        switch (btn->style)
        {
        case BS_ACCENT:
            if (!btn->enabled)
            {
                fill = Blend(g_theme.winBg, g_theme.textDis, 40);
                txt = Blend(g_theme.winBg, g_theme.textDis, 10);
            }
            else
            {
                fill = isDown ? g_theme.accentPressed : (isHot ? g_theme.accentHover : g_theme.accent);
                txt = g_theme.accentText;
            }
            break;

        case BS_OUTLINE:
            if (btn->checked)
            {
                fill = g_theme.selBg;
                border = g_theme.accent;
            }
            else
            {
                fill = (isDown || isHot) ? g_theme.hoverBg : g_theme.cardBg;
                border = g_theme.inputBorder;
            }
            if (!btn->enabled)
                txt = g_theme.textDis;
            break;

        case BS_ICONONLY:
        case BS_SUBTLE:
        default:
            if (btn->checked)
            {
                fill = isHot ? Blend(g_theme.selBg, g_theme.hoverBg, 35) : g_theme.selBg;
                border = g_theme.cardBorder;
            }
            else if (isDown || isHot)
            {
                fill = g_theme.hoverBg;
            }
            if (!btn->enabled)
                txt = g_theme.textDis;
            break;
        }

        if (fill != CLR_NONE || border != CLR_NONE)
            FillRoundRect(dc, &btn->r, fill, border, DpiScale(4));

        if (btn->checked && (btn->style == BS_SUBTLE || btn->style == BS_ICONONLY))
        {
            RECT bar = { btn->r.left + DpiScale(10), btn->r.bottom - DpiScale(3),
                         btn->r.right - DpiScale(10), btn->r.bottom - DpiScale(1) };
            FillRoundRect(dc, &bar, g_theme.accent, CLR_NONE, DpiScale(1));
        }

        gy = (btn->r.top + btn->r.bottom) / 2;

        if (btn->style == BS_ICONONLY)
        {
            RECT gr = { (btn->r.left + btn->r.right) / 2 - DpiScale(8), gy - DpiScale(8),
                        (btn->r.left + btn->r.right) / 2 + DpiScale(8), gy + DpiScale(8) };
            DrawGlyph(dc, &gr, btn->icon, txt);
            continue;
        }

        cx = btn->r.left + DpiScale(10);
        if (btn->icon != IC_NONE)
        {
            RECT gr = { cx, gy - DpiScale(8), cx + DpiScale(16), gy + DpiScale(8) };
            DrawGlyph(dc, &gr, btn->icon, txt);
            if (btn->hasSwatch)
            {
                RECT sr = { cx + DpiScale(1), gy + DpiScale(5), cx + DpiScale(15), gy + DpiScale(8) };
                FillRoundRect(dc, &sr, btn->swatchColor, g_theme.cardBorder, DpiScale(1));
            }
            cx += DpiScale(21);
        }

        {
            int rightPad = btn->dropdown ? DpiScale(22) : DpiScale(8);
            RECT tr = { cx, btn->r.top, btn->r.right - rightPad, btn->r.bottom };
            DrawTextClip(dc, btn->text, &tr, g_theme.fBody, txt,
                         DT_LEFT | DT_SINGLELINE | DT_VCENTER);
        }

        if (btn->dropdown)
        {
            RECT ar = { btn->r.right - DpiScale(18), gy - DpiScale(5),
                        btn->r.right - DpiScale(8), gy + DpiScale(5) };
            DrawGlyph(dc, &ar, IC_CHEV_D, btn->enabled ? g_theme.textSec : g_theme.textDis);
        }
    }

    RestoreDC(dc, saved);
}

int BtnStrip_HitTest(const BtnStrip *s, POINT pt)
{
    int i;
    RECT visible;
    for (i = 0; i < s->n; i++)
    {
        if (s->b[i].style == BS_SEPARATOR)
            continue;
        if (VisibleRect(s, i, &visible) && PtInRect(&visible, pt))
            return i;
    }
    return -1;
}

int BtnStrip_OnMouse(BtnStrip *s, UINT msg, POINT pt)
{
    int over = BtnStrip_HitTest(s, pt);

    switch (msg)
    {
    case WM_MOUSEMOVE:
        if (s->hot != over)
        {
            if (s->hwnd)
            {
                if (s->hot >= 0)
                    InvalidateRect(s->hwnd, &s->b[s->hot].r, FALSE);
                if (over >= 0)
                    InvalidateRect(s->hwnd, &s->b[over].r, FALSE);
            }
            s->hot = over;
        }
        break;

    case WM_LBUTTONDOWN:
        if (over >= 0 && s->b[over].enabled)
        {
            s->pressed = over;
            if (s->hwnd)
                InvalidateRect(s->hwnd, &s->b[over].r, FALSE);
        }
        break;

    case WM_LBUTTONUP:
    {
        int wasPressed = s->pressed;
        if (s->pressed >= 0 && s->hwnd)
            InvalidateRect(s->hwnd, &s->b[s->pressed].r, FALSE);
        s->pressed = -1;
        if (wasPressed >= 0 && wasPressed == over && s->b[over].enabled)
            return s->b[over].id;
        break;
    }
    }
    return 0;
}

void BtnStrip_ClearHot(BtnStrip *s)
{
    if (s->hot >= 0 || s->pressed >= 0)
    {
        int oldHot = s->hot;
        int oldPressed = s->pressed;
        s->hot = -1;
        s->pressed = -1;
        if (s->hwnd)
        {
            if (oldHot >= 0)
                InvalidateRect(s->hwnd, &s->b[oldHot].r, FALSE);
            if (oldPressed >= 0 && oldPressed != oldHot)
                InvalidateRect(s->hwnd, &s->b[oldPressed].r, FALSE);
        }
    }
}
