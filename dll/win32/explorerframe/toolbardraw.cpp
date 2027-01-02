/*
 * PROJECT:     LiberNT file explorer frame
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The views button and the texts under the pointer of the internet toolbar
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include <vsstyle.h>

#define DROPDOWN_WIDTH 11

/* The size of the button's picture, and the list it is in */
static HIMAGELIST GetButtonImages(HWND Tools, BOOL Hot, int *Width, int *Height)
{
    HIMAGELIST Images = Hot ? (HIMAGELIST)SendMessageW(Tools, TB_GETHOTIMAGELIST, 0, 0) : NULL;

    if (!Images)
        Images = (HIMAGELIST)SendMessageW(Tools, TB_GETIMAGELIST, 0, 0);
    return ImageList_GetIconSize(Images, Width, Height) ? Images : NULL;
}

static void DrawButtonBackground(HWND Tools, HDC Dc, RECT *Rect, UINT State, BOOL Disabled, BOOL Hot, BOOL Pressed)
{
    HTHEME Theme = GetWindowTheme(Tools);
    int ThemeState = Hot ? TS_HOT : TS_NORMAL;

    if (!Theme)
    {
        if (Pressed || Hot)
            DrawEdge(Dc, Rect, Pressed ? BDR_SUNKENOUTER : BDR_RAISEDINNER, BF_RECT);
        return;
    }
    if (Disabled)
        ThemeState = TS_DISABLED;
    else if (State & CDIS_SELECTED)
        ThemeState = TS_PRESSED;
    else if (State & CDIS_CHECKED)
        ThemeState = Hot ? TS_HOTCHECKED : TS_CHECKED;
    DrawThemeBackground(Theme, Dc, TP_BUTTON, ThemeState, Rect, NULL);
}

/* The views button is one drop-down with the triangle of the supplied pictures: drawn here as a whole,
   the control does not add its own arrow */
static BOOL DrawViewsButton(HWND Tools, const NMCUSTOMDRAW *Draw, HICON Triangle)
{
    WCHAR Text[128] = {};
    TBBUTTONINFOW Button = { sizeof(Button), TBIF_IMAGE | TBIF_STYLE | TBIF_TEXT };
    BOOL Disabled = !!(Draw->uItemState & (CDIS_DISABLED | CDIS_INDETERMINATE));
    BOOL Pressed = !Disabled && (Draw->uItemState & (CDIS_SELECTED | CDIS_CHECKED));
    BOOL Hot = !Disabled && (Draw->uItemState & CDIS_HOT);
    RECT Rect = Draw->rc;
    HIMAGELIST Images;
    int Width, Height, Offset, X, Saved;
    BOOL ShowText;

    Button.pszText = Text;
    Button.cchText = _countof(Text);
    if (SendMessageW(Tools, TB_GETBUTTONINFOW, gViewsCommandID, (LPARAM)&Button) < 0)
        return FALSE;
    Images = GetButtonImages(Tools, Hot, &Width, &Height);
    if (!Images)
        return FALSE;
    Saved = SaveDC(Draw->hdc);
    if (!Saved)
        return FALSE;

    IntersectClipRect(Draw->hdc, Rect.left, Rect.top, Rect.right, Rect.bottom);
    DrawButtonBackground(Tools, Draw->hdc, &Rect, Draw->uItemState, Disabled, Hot, Pressed);

    ShowText = (Button.fsStyle & BTNS_SHOWTEXT) && Text[0];
    Offset = Pressed && !GetWindowTheme(Tools) ? 1 : 0;
    X = Rect.left + Offset + (ShowText ? 4 : (Rect.right - Rect.left - DROPDOWN_WIDTH - Width) / 2);
    ImageList_Draw(Images, Button.iImage, Draw->hdc, X, Rect.top + Offset + (Rect.bottom - Rect.top - Height) / 2,
                   ILD_TRANSPARENT | (Disabled ? ILD_BLEND50 : 0));
    if (ShowText)
    {
        RECT Label = { X + Width + 2, Rect.top + Offset, Rect.right - DROPDOWN_WIDTH, Rect.bottom + Offset };

        SetBkMode(Draw->hdc, TRANSPARENT);
        SetTextColor(Draw->hdc, GetSysColor(Disabled ? COLOR_GRAYTEXT : COLOR_BTNTEXT));
        DrawTextW(Draw->hdc, Text, -1, &Label, DT_SINGLELINE | DT_VCENTER);
    }
    DrawIconEx(Draw->hdc, Rect.right - DROPDOWN_WIDTH + Offset,
               Rect.top + Offset + (Rect.bottom - Rect.top - DROPDOWN_WIDTH) / 2, Triangle, DROPDOWN_WIDTH, DROPDOWN_WIDTH,
               0, NULL, DI_NORMAL);
    RestoreDC(Draw->hdc, Saved);
    return TRUE;
}

LRESULT CInternetToolbar::OnToolbarCustomDraw(UINT Id, NMHDR *Header, BOOL &Handled)
{
    const NMCUSTOMDRAW *Draw = &reinterpret_cast<NMTBCUSTOMDRAW *>(Header)->nmcd;
    HWND Tools = GetBandWindow(ITBBID_TOOLSBAND);
    HICON Triangle;
    BOOL Drawn;

    if (!Tools || Header->hwndFrom != Tools)
    {
        Handled = FALSE;
        return CDRF_DODEFAULT;
    }
    if (Draw->dwDrawStage == CDDS_PREPAINT)
        return CDRF_NOTIFYITEMDRAW;
    if (Draw->dwDrawStage != CDDS_ITEMPREPAINT || Draw->dwItemSpec != gViewsCommandID)
        return CDRF_DODEFAULT;

    Triangle = (HICON)LoadImageW(_AtlBaseModule.GetResourceInstance(), MAKEINTRESOURCEW(IDI_TOOLBAR_IMAGE_11), IMAGE_ICON,
                                 DROPDOWN_WIDTH, DROPDOWN_WIDTH, 0);
    if (!Triangle)
        return CDRF_DODEFAULT;
    Drawn = DrawViewsButton(Tools, Draw, Triangle);
    DestroyIcon(Triangle);
    return Drawn ? CDRF_SKIPDEFAULT : CDRF_DODEFAULT;
}

/* The back and forward buttons tell where they lead, the others show no text of their own */
LRESULT CInternetToolbar::OnTipText(UINT Id, NMHDR *Header, BOOL &Handled)
{
    TOOLTIPTEXTW *Tip = reinterpret_cast<TOOLTIPTEXTW *>(Header);
    UINT_PTR Button = Tip->uFlags & TTF_IDISHWND ? ::GetDlgCtrlID((HWND)Header->idFrom) : Header->idFrom;
    CComPtr<IBrowserService> Browser;
    CComPtr<ITravelLog> Log;
    WCHAR Text[MAX_PATH] = {};

    if (!Button)
        return 0;
    if (Button == IDM_GOTO_BACK || Button == IDM_GOTO_FORWARD)
    {
        if (FAILED(IUnknown_QueryService(m_Site, SID_SShellBrowser, IID_PPV_ARG(IBrowserService, &Browser))) ||
            FAILED(Browser->GetTravelLog(&Log)) ||
            FAILED(Log->GetToolTipText(Browser, Button == IDM_GOTO_BACK ? TLOG_BACK : TLOG_FORE, 0, Text, _countof(Text) - 1)))
        {
            Handled = FALSE;
            return 0;
        }
    }
    lstrcpynW(Tip->szText, Text, _countof(Tip->szText));
    return 0;
}
