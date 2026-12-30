/*
 * PROJECT:     LiberNT uxtheme
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Themed scroll bars of window frames and scroll bar controls: drawing and mouse tracking
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "uxthemep.h"
#include <libernt/dwmframe.h>

typedef struct _SB_BAR
{
    SCROLLINFO Values;
    SCROLLBARINFO Info;
    BOOL Vertical;
} SB_BAR, *PSB_BAR;

typedef struct _SB_TRACK
{
    HWND Window;
    HWND Owner;
    HWND Control;
    INT Bar;
    enum SCROLL_HITTEST Part;
    POINT Point;
    INT StartThumb;
    INT ClickOffset;
    INT MouseOffset;
    UINT_PTR Timer;
} SB_TRACK, *PSB_TRACK;

LONG SCROLL_getObjectId(INT nBar)
{
    switch (nBar)
    {
        case SB_HORZ:
            return OBJID_HSCROLL;
        case SB_VERT:
            return OBJID_VSCROLL;
        case SB_CTL:
            return OBJID_CLIENT;
        default:
            return 0;
    }
}

static BOOL SbIsVertical(HWND Window, INT Bar)
{
    if (Bar == SB_CTL)
        return (GetWindowLongPtrW(Window, GWL_STYLE) & SBS_VERT) != 0;
    return Bar == SB_VERT;
}

static VOID SbScreenToWindow(HWND Window, POINT *Point)
{
    RECT Frame;

    if (!GetWindowRect(Window, &Frame))
        return;
    Point->x = (GetWindowLongW(Window, GWL_EXSTYLE) & WS_EX_LAYOUTRTL) ? Frame.right - 1 - Point->x : Point->x - Frame.left;
    Point->y -= Frame.top;
}

static BOOL SbQuery(HWND Window, INT Bar, const WINDOWINFO *Info, PSB_BAR Result)
{
    ZeroMemory(Result, sizeof(*Result));
    Result->Values.cbSize = sizeof(Result->Values);
    Result->Values.fMask = SIF_ALL;
    Result->Info.cbSize = sizeof(Result->Info);
    if (!GetScrollBarInfo(Window, SCROLL_getObjectId(Bar), &Result->Info))
        return FALSE;
    GetScrollInfo(Window, Bar, &Result->Values);
    Result->Vertical = SbIsVertical(Window, Bar);
    ThemeScreenRectToWindow(Info, &Result->Info.rcScrollBar);
    return TRUE;
}

static BOOL SbArrowsDisabled(const SCROLLBARINFO *Info)
{
    return (Info->rgstate[SCROLL_TOP_ARROW] & STATE_SYSTEM_UNAVAILABLE) &&
           (Info->rgstate[SCROLL_BOTTOM_ARROW] & STATE_SYSTEM_UNAVAILABLE);
}

static INT SbLength(const SCROLLBARINFO *Info, BOOL Vertical)
{
    return Vertical ? Info->rcScrollBar.bottom - Info->rcScrollBar.top : Info->rcScrollBar.right - Info->rcScrollBar.left;
}

static INT SbOffset(const SCROLLBARINFO *Info, BOOL Vertical, POINT Point)
{
    return Vertical ? Point.y - Info->rcScrollBar.top : Point.x - Info->rcScrollBar.left;
}

static VOID SbSetSpan(RECT *Rect, BOOL Vertical, LONG Start, LONG End)
{
    if (Vertical)
    {
        Rect->top = Start;
        Rect->bottom = End;
    }
    else
    {
        Rect->left = Start;
        Rect->right = End;
    }
}

static enum SCROLL_HITTEST SbHitTest(const SCROLLBARINFO *Info, BOOL Vertical, POINT Point)
{
    INT Offset, Length;

    if (!PtInRect(&Info->rcScrollBar, Point))
        return SCROLL_NOWHERE;

    Offset = SbOffset(Info, Vertical, Point);
    Length = SbLength(Info, Vertical);
    if (Offset < Info->dxyLineButton)
        return SCROLL_TOP_ARROW;
    if (Offset >= Length - Info->dxyLineButton)
        return SCROLL_BOTTOM_ARROW;
    if (Info->xyThumbBottom <= Info->xyThumbTop || Offset < Info->xyThumbTop)
        return SCROLL_TOP_RECT;
    if (Offset >= Info->xyThumbBottom)
        return SCROLL_BOTTOM_RECT;
    return SCROLL_THUMB;
}

static BOOL SbNearBar(const RECT *Bar, POINT Point, BOOL Vertical)
{
    RECT Area = *Bar;
    LONG Thickness = Vertical ? Bar->right - Bar->left : Bar->bottom - Bar->top;

    if (Vertical)
        InflateRect(&Area, Thickness * 8, Thickness * 2);
    else
        InflateRect(&Area, Thickness * 2, Thickness * 8);
    return PtInRect(&Area, Point);
}

static POINT SbClipPoint(const RECT *Bar, POINT Point)
{
    Point.x = max(Bar->left, min(Point.x, Bar->right));
    Point.y = max(Bar->top, min(Point.y, Bar->bottom));
    return Point;
}

static BOOL SbThemeHasState(HTHEME Theme, INT Part, INT State)
{
    INT Images = 0;

    if (MSSTYLES_FindPartState((PTHEME_CLASS)Theme, Part, State, NULL))
        return TRUE;
    return SUCCEEDED(GetThemeInt(Theme, Part, 0, TMT_IMAGECOUNT, &Images)) && Images >= State;
}

static BOOL SbInGlassBand(PDRAW_CONTEXT Context, const RECT *Rect)
{
    HWND Root = GetAncestor(Context->hWnd, GA_ROOT);
    ULONG_PTR Top, Left, Right, Bottom;
    RECT Client, Bar = *Rect, Bands[4], Overlap;
    POINT Origin = { 0, 0 };
    UINT Index;

    if (!Root || !GetPropW(Root, DWM_PROP_FRAME_ALPHA) || !GetClientRect(Root, &Client) || !ClientToScreen(Root, &Origin))
        return FALSE;
    OffsetRect(&Bar, Context->wi.rcWindow.left - Origin.x, Context->wi.rcWindow.top - Origin.y);
    Top = (ULONG_PTR)GetPropW(Root, DWM_PROP_BACKDROP_NC_EXTEND);
    Left = (ULONG_PTR)GetPropW(Root, DWM_PROP_BACKDROP_NC_EXTEND_LEFT);
    Right = (ULONG_PTR)GetPropW(Root, DWM_PROP_BACKDROP_NC_EXTEND_RIGHT);
    Bottom = (ULONG_PTR)GetPropW(Root, DWM_PROP_BACKDROP_NC_EXTEND_BOTTOM);
    SetRect(&Bands[0], 0, 0, Client.right, Top > 1 ? (LONG)(Top - 1) : 0);
    SetRect(&Bands[1], 0, 0, Left > 1 ? (LONG)(Left - 1) : 0, Client.bottom);
    SetRect(&Bands[2], Right > 1 ? Client.right - (LONG)(Right - 1) : Client.right, 0, Client.right, Client.bottom);
    SetRect(&Bands[3], 0, Bottom > 1 ? Client.bottom - (LONG)(Bottom - 1) : Client.bottom, Client.right, Client.bottom);
    for (Index = 0; Index < ARRAYSIZE(Bands); Index++)
    {
        if (IntersectRect(&Overlap, &Bar, &Bands[Index]) && EqualRect(&Overlap, &Bar))
            return TRUE;
    }
    return FALSE;
}

static VOID SbDrawBeneath(PDRAW_CONTEXT Context, INT Part, INT State, const RECT *Rect)
{
    BOOL Transparent;

    BOOL Transparent;

    /* On the window's glass the transparent parts show the material: the part blends onto transparent black */
    if (SbInGlassBand(Context, Rect))
    {
        PatBlt(Context->hDC, Rect->left, Rect->top, Rect->right - Rect->left, Rect->bottom - Rect->top, BLACKNESS);
    }
    else if (Context->wi.dwStyle & WS_CHILD)
    {
        FillRect(Context->hDC, Rect, GetSysColorBrush(COLOR_WINDOW));
        if (UXTHEME_IsWidgetPartTransparent((PTHEME_CLASS)Context->scrolltheme, Part, State, &Transparent))
        {
            LONG Dx = Context->wi.rcClient.left - Context->wi.rcWindow.left;
            LONG Dy = Context->wi.rcClient.top - Context->wi.rcWindow.top;
            RECT Client = *Rect;
            POINT Origin;

            OffsetRect(&Client, -Dx, -Dy);
            OffsetViewportOrgEx(Context->hDC, Dx, Dy, &Origin);
            DrawThemeParentBackground(Context->hWnd, Context->hDC, &Client);
            SetViewportOrgEx(Context->hDC, Origin.x, Origin.y, NULL);
        }
    }
    else
    {
        FillRect(Context->hDC, Rect, GetSysColorBrush(COLOR_BTNFACE));
    }
}

/* The corner between two see-through tracks shows what they show */
void ThemeDrawScrollBarCorner(PDRAW_CONTEXT pcontext, const RECT *r)
{
    if (IsThemeBackgroundPartiallyTransparent(pcontext->scrolltheme, SBP_UPPERTRACKVERT, SCRBS_NORMAL))
        SbDrawBeneath(pcontext, SBP_UPPERTRACKVERT, SCRBS_NORMAL, r);
    else
        FillRect(pcontext->hDC, r, GetSysColorBrush(COLOR_BTNFACE));
}

static VOID SbDrawPart(PDRAW_CONTEXT Context, INT Part, INT State, const SCROLLBARINFO *Info,
                       enum SCROLL_HITTEST Element, enum SCROLL_HITTEST Pressed, enum SCROLL_HITTEST Hot, const RECT *Rect)
{
    INT Hover;

    if (Rect->right <= Rect->left || Rect->bottom <= Rect->top)
        return;

    if (Info->rgstate[Element] & STATE_SYSTEM_UNAVAILABLE)
    {
        State += SCRBS_DISABLED - SCRBS_NORMAL;
    }
    else if (Hot == Element)
    {
        State += SCRBS_HOT - SCRBS_NORMAL;
    }
    else if (Pressed == Element)
    {
        State += SCRBS_PRESSED - SCRBS_NORMAL;
    }
    else if (Hot != SCROLL_NOWHERE || Pressed != SCROLL_NOWHERE)
    {
        Hover = (Part == SBP_ARROWBTN) ? ABS_UPHOVER + (State - ABS_UPNORMAL) / 4 : SCRBS_HOVER;
        if (SbThemeHasState(Context->scrolltheme, Part, Hover))
            State = Hover;
    }

    /* A bar shows its parent through its transparent parts, not under its gripper */
    if (Part != SBP_GRIPPERHORZ && Part != SBP_GRIPPERVERT &&
        IsThemeBackgroundPartiallyTransparent(Context->scrolltheme, Part, State))
        SbDrawBeneath(Context, Part, State, Rect);
    DrawThemeBackground(Context->scrolltheme, Context->hDC, Part, State, Rect, NULL);
}

static VOID SbDrawArrows(PDRAW_CONTEXT Context, const SCROLLBARINFO *Info, BOOL Vertical,
                         enum SCROLL_HITTEST Pressed, enum SCROLL_HITTEST Hot)
{
    const RECT *Bar = &Info->rcScrollBar;
    RECT Rect;

    if (Info->dxyLineButton == 0)
        return;

    Rect = *Bar;
    if (Vertical)
        SbSetSpan(&Rect, TRUE, Bar->top, Bar->top + Info->dxyLineButton);
    else
        SbSetSpan(&Rect, FALSE, Bar->left, Bar->left + Info->dxyLineButton);
    SbDrawPart(Context, SBP_ARROWBTN, Vertical ? ABS_UPNORMAL : ABS_LEFTNORMAL, Info, SCROLL_TOP_ARROW, Pressed, Hot, &Rect);

    Rect = *Bar;
    if (Vertical)
        SbSetSpan(&Rect, TRUE, Bar->bottom - Info->dxyLineButton, Bar->bottom);
    else
        SbSetSpan(&Rect, FALSE, Bar->right - Info->dxyLineButton, Bar->right);
    SbDrawPart(Context, SBP_ARROWBTN, Vertical ? ABS_DOWNNORMAL : ABS_RIGHTNORMAL, Info, SCROLL_BOTTOM_ARROW, Pressed, Hot, &Rect);
}

static VOID SbDrawInterior(PDRAW_CONTEXT Context, const SCROLLBARINFO *Info, BOOL Vertical, INT ThumbOffset,
                           enum SCROLL_HITTEST Pressed, enum SCROLL_HITTEST Hot)
{
    INT ThumbSize = Info->xyThumbBottom - Info->xyThumbTop;
    LONG Start = Vertical ? Info->rcScrollBar.top : Info->rcScrollBar.left;
    LONG End = Vertical ? Info->rcScrollBar.bottom : Info->rcScrollBar.right;
    LONG ThumbStart = Start + ThumbOffset;
    RECT Track = Info->rcScrollBar, Part;

    SbSetSpan(&Track, Vertical, Start + Info->dxyLineButton, End - Info->dxyLineButton);
    if (Track.right <= Track.left || Track.bottom <= Track.top)
        return;

    if (ThumbSize <= 0)
    {
        SbDrawPart(Context, Vertical ? SBP_UPPERTRACKVERT : SBP_UPPERTRACKHORZ, SCRBS_NORMAL, Info,
                   SCROLL_THUMB, SCROLL_NOWHERE, SCROLL_NOWHERE, &Track);
        return;
    }

    /* The lower track holds the lower values: before the thumb */
    Part = Track;
    SbSetSpan(&Part, Vertical, Vertical ? Track.top : Track.left, ThumbStart);
    SbDrawPart(Context, Vertical ? SBP_LOWERTRACKVERT : SBP_LOWERTRACKHORZ, SCRBS_NORMAL, Info, SCROLL_TOP_RECT, Pressed, Hot, &Part);

    Part = Track;
    SbSetSpan(&Part, Vertical, ThumbStart + ThumbSize, Vertical ? Track.bottom : Track.right);
    SbDrawPart(Context, Vertical ? SBP_UPPERTRACKVERT : SBP_UPPERTRACKHORZ, SCRBS_NORMAL, Info, SCROLL_BOTTOM_RECT, Pressed, Hot, &Part);

    Part = Track;
    SbSetSpan(&Part, Vertical, ThumbStart, ThumbStart + ThumbSize);
    SbDrawPart(Context, Vertical ? SBP_THUMBBTNVERT : SBP_THUMBBTNHORZ, SCRBS_NORMAL, Info, SCROLL_THUMB, Pressed, Hot, &Part);
    SbDrawPart(Context, Vertical ? SBP_GRIPPERVERT : SBP_GRIPPERHORZ, SCRBS_NORMAL, Info, SCROLL_THUMB, Pressed, Hot, &Part);
}

static VOID SbDrawThumbAt(PDRAW_CONTEXT Context, const SB_BAR *Bar, INT Offset)
{
    INT Last = SbLength(&Bar->Info, Bar->Vertical) - (Bar->Info.xyThumbBottom - Bar->Info.xyThumbTop) - Bar->Info.dxyLineButton;

    if (Offset < Bar->Info.dxyLineButton)
        Offset = Bar->Info.dxyLineButton;
    else if (Offset > Last)
        Offset = Last;
    SbDrawInterior(Context, &Bar->Info, Bar->Vertical, Offset, SCROLL_THUMB, SCROLL_NOWHERE);
}

void ThemeDrawScrollBarEx(PDRAW_CONTEXT pcontext, INT nBar, PSCROLLBARINFO psbi, POINT* pt)
{
    PWND_DATA WndData = ThemeGetWndData(pcontext->hWnd);
    enum SCROLL_HITTEST Hot = SCROLL_NOWHERE;
    BOOL Vertical;
    POINT Point;

    if (WndData == NULL || WndData->SCROLL_TrackingWin != NULL)
        return;

    Vertical = SbIsVertical(pcontext->hWnd, nBar);
    if (SbArrowsDisabled(psbi))
        psbi->xyThumbTop = psbi->xyThumbBottom = 0;
    ThemeScreenRectToWindow(&pcontext->wi, &psbi->rcScrollBar);
    if (pt != NULL)
    {
        Point = *pt;
        SbScreenToWindow(pcontext->hWnd, &Point);
        Hot = SbHitTest(psbi, Vertical, Point);
    }

    if (IsRectEmpty(&psbi->rcScrollBar))
        return;
    SbDrawArrows(pcontext, psbi, Vertical, SCROLL_NOWHERE, Hot);
    SbDrawInterior(pcontext, psbi, Vertical, psbi->xyThumbTop, SCROLL_NOWHERE, Hot);
}

void ThemeDrawScrollBar(PDRAW_CONTEXT pcontext, INT nBar, POINT* pt)
{
    SCROLLBARINFO Info;

    if ((nBar == SB_VERT && !(pcontext->wi.dwStyle & WS_VSCROLL)) ||
        (nBar == SB_HORZ && !(pcontext->wi.dwStyle & WS_HSCROLL)))
        return;

    Info.cbSize = sizeof(Info);
    if (!GetScrollBarInfo(pcontext->hWnd, SCROLL_getObjectId(nBar), &Info))
        return;
    ThemeDrawScrollBarEx(pcontext, nBar, &Info, pt);
}

static UINT SbThumbValue(const SB_BAR *Bar, INT Offset)
{
    const SCROLLINFO *Values = &Bar->Values;
    INT Edge = Bar->Info.dxyLineButton - SCROLL_ARROW_THUMB_OVERLAP;
    INT Pixels = SbLength(&Bar->Info, Bar->Vertical) - 2 * Edge - (Bar->Info.xyThumbBottom - Bar->Info.xyThumbTop);
    INT Range;

    if (Pixels <= 0)
        return Values->nMin;

    Offset = max(0, Offset - Edge);
    if (Offset > Pixels)
        Offset = Pixels;
    Range = Values->nMax - Values->nMin;
    if (Values->nPage != 0)
        Range -= Values->nPage - 1;
    return Values->nMin + MulDiv(Offset, Range, Pixels);
}

static VOID SbNotify(PSB_TRACK Track, BOOL Vertical, WORD Code, UINT Position)
{
    SendMessageW(Track->Owner, Vertical ? WM_VSCROLL : WM_HSCROLL, MAKEWPARAM(Code, (WORD)Position), (LPARAM)Track->Control);
}

static VOID SbArmTimer(PSB_TRACK Track, UINT Delay)
{
    Track->Timer = SetTimer(NULL, Track->Timer, Delay, NULL);
}

static VOID SbStopTimer(PSB_TRACK Track)
{
    if (Track->Timer == 0)
        return;
    KillTimer(NULL, Track->Timer);
    Track->Timer = 0;
}

static BOOL SbIsRepeatPart(enum SCROLL_HITTEST Part)
{
    return Part == SCROLL_TOP_ARROW || Part == SCROLL_BOTTOM_ARROW || Part == SCROLL_TOP_RECT || Part == SCROLL_BOTTOM_RECT;
}

static VOID SbDrawRepeatPart(PSB_TRACK Track, enum SCROLL_HITTEST Pressed)
{
    DRAW_CONTEXT Context;
    SB_BAR Bar;

    ThemeInitDrawContext(&Context, Track->Window, 0);
    if (SbQuery(Track->Window, Track->Bar, &Context.wi, &Bar))
    {
        if (Track->Part == SCROLL_TOP_ARROW || Track->Part == SCROLL_BOTTOM_ARROW)
            SbDrawArrows(&Context, &Bar.Info, Bar.Vertical, Pressed, SCROLL_NOWHERE);
        else
            SbDrawInterior(&Context, &Bar.Info, Bar.Vertical, Bar.Info.xyThumbTop, Pressed, SCROLL_NOWHERE);
    }
    ThemeCleanupDrawContext(&Context);
}

static VOID SbRepeat(PSB_TRACK Track, BOOL Vertical, UINT Delay)
{
    WORD Code;

    switch (Track->Part)
    {
        case SCROLL_TOP_ARROW:
            Code = SB_LINEUP;
            break;
        case SCROLL_BOTTOM_ARROW:
            Code = SB_LINEDOWN;
            break;
        case SCROLL_TOP_RECT:
            Code = SB_PAGEUP;
            break;
        default:
            Code = SB_PAGEDOWN;
            break;
    }
    SbNotify(Track, Vertical, Code, 0);
    SbDrawRepeatPart(Track, Track->Part);
    SbArmTimer(Track, Delay);
}

static BOOL SbBeginTrack(PSB_TRACK Track, PWND_DATA WndData, POINT Point)
{
    DRAW_CONTEXT Context;
    SB_BAR Bar;
    BOOL Ready;

    ThemeInitDrawContext(&Context, Track->Window, 0);
    Ready = SbQuery(Track->Window, Track->Bar, &Context.wi, &Bar) && !SbArrowsDisabled(&Bar.Info);
    if (!Ready)
    {
        ThemeCleanupDrawContext(&Context);
        return FALSE;
    }

    Track->Part = SbHitTest(&Bar.Info, Bar.Vertical, Point);
    Track->Point = Point;
    Track->ClickOffset = SbOffset(&Bar.Info, Bar.Vertical, Point);
    Track->MouseOffset = Track->ClickOffset;
    Track->StartThumb = Bar.Info.xyThumbTop;
    HideCaret(Track->Window);
    SetCapture(Track->Window);

    if (Track->Part == SCROLL_THUMB)
    {
        WndData->SCROLL_TrackingWin = Track->Window;
        WndData->SCROLL_TrackingBar = Track->Bar;
        SbDrawThumbAt(&Context, &Bar, Track->StartThumb);
        ThemeCleanupDrawContext(&Context);
        SbNotify(Track, Bar.Vertical, SB_THUMBTRACK, SbThumbValue(&Bar, Track->StartThumb));
        return TRUE;
    }

    ThemeCleanupDrawContext(&Context);
    if (SbIsRepeatPart(Track->Part))
        SbRepeat(Track, Bar.Vertical, SCROLL_FIRST_DELAY);
    return TRUE;
}

static VOID SbTrackMove(PSB_TRACK Track, POINT Point)
{
    DRAW_CONTEXT Context;
    SB_BAR Bar;
    INT Offset, Position;
    BOOL Inside;

    Track->Point = Point;
    ThemeInitDrawContext(&Context, Track->Window, 0);
    if (!SbQuery(Track->Window, Track->Bar, &Context.wi, &Bar))
    {
        ThemeCleanupDrawContext(&Context);
        return;
    }

    if (SbIsRepeatPart(Track->Part))
    {
        Inside = SbHitTest(&Bar.Info, Bar.Vertical, Point) == Track->Part;
        ThemeCleanupDrawContext(&Context);
        if (Inside && Track->Timer == 0)
        {
            SbDrawRepeatPart(Track, Track->Part);
            SbArmTimer(Track, SCROLL_REPEAT_DELAY);
        }
        else if (!Inside && Track->Timer != 0)
        {
            SbStopTimer(Track);
            SbDrawRepeatPart(Track, SCROLL_NOWHERE);
        }
        return;
    }

    if (Track->Part != SCROLL_THUMB)
    {
        ThemeCleanupDrawContext(&Context);
        return;
    }

    /* Dragged far from the bar, the thumb goes back where the drag started */
    if (SbNearBar(&Bar.Info.rcScrollBar, Point, Bar.Vertical))
        Offset = SbOffset(&Bar.Info, Bar.Vertical, SbClipPoint(&Bar.Info.rcScrollBar, Point));
    else
        Offset = Track->ClickOffset;
    if (Offset == Track->MouseOffset)
    {
        ThemeCleanupDrawContext(&Context);
        return;
    }

    Track->MouseOffset = Offset;
    Position = Track->StartThumb + Offset - Track->ClickOffset;
    SbDrawThumbAt(&Context, &Bar, Position);
    ThemeCleanupDrawContext(&Context);
    SbNotify(Track, Bar.Vertical, SB_THUMBTRACK, SbThumbValue(&Bar, Position));
}

static VOID SbTrackTimer(PSB_TRACK Track)
{
    DRAW_CONTEXT Context;
    SB_BAR Bar;
    BOOL Inside;

    if (!SbIsRepeatPart(Track->Part))
        return;

    ThemeInitDrawContext(&Context, Track->Window, 0);
    Inside = SbQuery(Track->Window, Track->Bar, &Context.wi, &Bar) &&
             SbHitTest(&Bar.Info, Bar.Vertical, Track->Point) == Track->Part;
    ThemeCleanupDrawContext(&Context);
    if (Inside)
    {
        SbRepeat(Track, Bar.Vertical, SCROLL_REPEAT_DELAY);
        return;
    }
    SbStopTimer(Track);
    SbDrawRepeatPart(Track, SCROLL_NOWHERE);
}

static VOID SbEndTrack(PSB_TRACK Track, PWND_DATA WndData)
{
    DRAW_CONTEXT Context;
    SB_BAR Bar;
    BOOL Known;

    SbStopTimer(Track);
    if (GetCapture() == Track->Window)
        ReleaseCapture();
    if (Track->Window == GetFocus())
        ShowCaret(Track->Window);
    if (Track->Part == SCROLL_NOWHERE)
        return;

    ThemeInitDrawContext(&Context, Track->Window, 0);
    Known = SbQuery(Track->Window, Track->Bar, &Context.wi, &Bar);
    ThemeCleanupDrawContext(&Context);
    if (!Known)
        Bar.Vertical = SbIsVertical(Track->Window, Track->Bar);

    if (Track->Part == SCROLL_THUMB && Known)
    {
        SbNotify(Track, Bar.Vertical, SB_THUMBPOSITION,
                 SbThumbValue(&Bar, Track->StartThumb + Track->MouseOffset - Track->ClickOffset));
    }
    SbNotify(Track, Bar.Vertical, SB_ENDSCROLL, 0);
    WndData->SCROLL_TrackingWin = NULL;

    /* The owner may have moved the bar while the drag held it; draw what it holds now */
    ThemeInitDrawContext(&Context, Track->Window, 0);
    ThemeDrawScrollBar(&Context, Track->Bar, NULL);
    ThemeCleanupDrawContext(&Context);
}

static VOID SbTrack(HWND Window, INT Bar, POINT ScreenPoint)
{
    PWND_DATA WndData = ThemeGetWndData(Window);
    SB_TRACK Track;
    POINT Point;
    MSG Message;

    if (WndData == NULL)
        return;

    ZeroMemory(&Track, sizeof(Track));
    Track.Window = Window;
    Track.Bar = Bar;
    Track.Owner = (Bar == SB_CTL) ? GetParent(Window) : Window;
    Track.Control = (Bar == SB_CTL) ? Window : NULL;
    Point = ScreenPoint;
    SbScreenToWindow(Window, &Point);
    if (!SbBeginTrack(&Track, WndData, Point))
        return;

    while (GetCapture() == Window)
    {
        if (!GetMessageW(&Message, NULL, 0, 0))
        {
            PostQuitMessage((INT)Message.wParam);
            break;
        }
        if (CallMsgFilterW(&Message, MSGF_SCROLLBAR))
            continue;

        if (Message.message == WM_TIMER && Message.hwnd == NULL && Track.Timer != 0 && Message.wParam == Track.Timer)
        {
            SbTrackTimer(&Track);
        }
        else if (Message.message == WM_MOUSEMOVE || Message.message == WM_LBUTTONUP)
        {
            Point.x = GET_X_LPARAM(Message.lParam);
            Point.y = GET_Y_LPARAM(Message.lParam);
            ClientToScreen(Window, &Point);
            SbScreenToWindow(Window, &Point);
            if (Message.message == WM_LBUTTONUP)
            {
                Track.Point = Point;
                break;
            }
            SbTrackMove(&Track, Point);
        }
        else
        {
            TranslateMessage(&Message);
            DispatchMessageW(&Message);
        }

        if (!IsWindow(Window))
        {
            SbStopTimer(&Track);
            ReleaseCapture();
            return;
        }
    }
    SbEndTrack(&Track, WndData);
}

VOID ThemeTrackScrollBarCtl(HWND Wnd, POINT Pt)
{
    SbTrack(Wnd, SB_CTL, Pt);
}

VOID NC_TrackScrollBar(HWND Wnd, WPARAM wParam, POINT Pt)
{
    INT Bar;

    if ((wParam & 0xfff0) == SC_HSCROLL)
    {
        if ((wParam & 0x0f) != HTHSCROLL)
            return;
        Bar = SB_HORZ;
    }
    else
    {
        if ((wParam & 0x0f) != HTVSCROLL)
            return;
        Bar = SB_VERT;
    }
    SbTrack(Wnd, Bar, Pt);
}
