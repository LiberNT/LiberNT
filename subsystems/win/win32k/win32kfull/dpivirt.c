/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     The scaled view that DPI unaware threads have of the screen
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 *              Copyright 2026 LiberNT
 */

#include "gdi/gdip.h"
#include "dpivirt.h"

/* The kernel keeps every rectangle in the pixels of the displays. The services convert what an unaware thread gives them
 * and gets back, and a message is converted when it reaches an unaware window. */

#define W32K_IS_UNAWARE(Context) (((Context) & 0x0F) == DPI_AWARENESS_UNAWARE)

/* The system DPI when the calling thread sees the logical pixels of 96 DPI, otherwise 0 */
ULONG
NTAPI
W32kCallerVirtualDpi(VOID)
{
    PW32K_THREAD W32Thread;
    ULONG Dpi = W32kGetVirtualDpi();

    ASSERT(W32kIsUserLocked());

    if (Dpi == 0)
        return 0;
    W32Thread = W32kGetCurrentThread();
    if (W32Thread == NULL || !W32K_IS_UNAWARE(W32kThreadDpiContext(W32Thread)))
        return 0;
    return Dpi;
}

/* The menus are drawn in the pixels of the display for every program */
ULONG
W32kWindowVirtualDpi(
    _In_opt_ PW32K_WINDOW Window)
{
    ULONG Dpi = W32kGetVirtualDpi();

    ASSERT(W32kIsUserLocked());

    if (Dpi == 0 || Window == NULL || Window->ServerProc != NULL || Window->Thread == NULL ||
        (Window->Flags & (W32K_WINDOW_DESKTOP | W32K_WINDOW_MESSAGE)) || W32kIsPopupMenuWindow(Window) ||
        !W32K_IS_UNAWARE(W32kWindowDpiContext(Window)))
    {
        return 0;
    }
    return Dpi;
}

/* The frame of a scaled window is the one of 96 DPI, scaled with it */
LONG
W32kWindowMetric(
    _In_opt_ PW32K_WINDOW Window,
    _In_ INT Index)
{
    ULONG Dpi = W32kWindowVirtualDpi(Window);

    if (Dpi == 0)
        return W32kGetSystemMetric(Index);
    return W32kDpiToPhysical(W32kGetLogicalSystemMetric(Index), Dpi);
}

static
LONG
W32kDpiConvert(
    _In_ LONG Value,
    _In_ ULONG Dpi,
    _In_ BOOLEAN ToLogical)
{
    return ToLogical ? W32kDpiToLogical(Value, Dpi) : W32kDpiToPhysical(Value, Dpi);
}

/* An edge relative to an origin is converted where it lies on the screen, so that neighbours keep touching */
static
LONG
W32kDpiConvertEdge(
    _In_ LONG Value,
    _In_ LONG PhysicalOrigin,
    _In_ ULONG Dpi,
    _In_ BOOLEAN ToLogical)
{
    LONG LogicalOrigin = W32kDpiToLogical(PhysicalOrigin, Dpi);

    if (ToLogical)
        return (LONG)((ULONG)W32kDpiToLogical((LONG)((ULONG)PhysicalOrigin + (ULONG)Value), Dpi) - (ULONG)LogicalOrigin);
    return (LONG)((ULONG)W32kDpiToPhysical((LONG)((ULONG)LogicalOrigin + (ULONG)Value), Dpi) - (ULONG)PhysicalOrigin);
}

static
VOID
W32kDpiConvertRelativeRect(
    _Inout_ PRECT Rect,
    _In_ POINT Origin,
    _In_ ULONG Dpi,
    _In_ BOOLEAN ToLogical)
{
    Rect->left = W32kDpiConvertEdge(Rect->left, Origin.x, Dpi, ToLogical);
    Rect->top = W32kDpiConvertEdge(Rect->top, Origin.y, Dpi, ToLogical);
    Rect->right = W32kDpiConvertEdge(Rect->right, Origin.x, Dpi, ToLogical);
    Rect->bottom = W32kDpiConvertEdge(Rect->bottom, Origin.y, Dpi, ToLogical);
}

static
POINT
W32kDpiClientOrigin(
    _In_opt_ PW32K_WINDOW Window)
{
    POINT Origin = { 0, 0 };

    if (Window != NULL && !(Window->Flags & (W32K_WINDOW_DESKTOP | W32K_WINDOW_MESSAGE)))
    {
        Origin.x = (Window->ExStyle & WS_EX_LAYOUTRTL) ? 0 : Window->ClientRect.left;
        Origin.y = Window->ClientRect.top;
    }
    return Origin;
}

static
POINT
W32kDpiParentOrigin(
    _In_ PW32K_WINDOW Window)
{
    return W32kDpiClientOrigin((Window->Style & WS_CHILD) ? Window->Parent : NULL);
}

VOID
W32kDpiConvertClientRect(
    _In_ PW32K_WINDOW Window,
    _Inout_ PRECT Rect,
    _In_ ULONG Dpi,
    _In_ BOOLEAN ToLogical)
{
    ASSERT(W32kIsUserLocked());
    ASSERT(Dpi != 0);

    W32kDpiConvertRelativeRect(Rect, W32kDpiClientOrigin(Window), Dpi, ToLogical);
}

VOID
W32kDpiConvertClientPoint(
    _In_ PW32K_WINDOW Window,
    _Inout_ PPOINT Point,
    _In_ ULONG Dpi,
    _In_ BOOLEAN ToLogical)
{
    POINT Origin = W32kDpiClientOrigin(Window);

    ASSERT(W32kIsUserLocked());
    ASSERT(Dpi != 0);

    Point->x = W32kDpiConvertEdge(Point->x, Origin.x, Dpi, ToLogical);
    Point->y = W32kDpiConvertEdge(Point->y, Origin.y, Dpi, ToLogical);
}

/* Origin is the point of the screen that the region's coordinates start at */
BOOLEAN
W32kDpiConvertRegion(
    _Inout_ PW32K_RGN Region,
    _In_ POINT Origin,
    _In_ ULONG Dpi,
    _In_ BOOLEAN ToLogical)
{
    W32K_RGN Source;
    const RECT *Rects;
    RECT Rect;
    ULONG Index;
    BOOLEAN Result = TRUE;

    PAGED_CODE();
    ASSERT(Dpi != 0);

    W32kRgnInitialize(&Source);
    if (!W32kRgnCopy(&Source, Region))
    {
        W32kRgnFree(&Source);
        return FALSE;
    }
    Rects = W32kRgnRects(&Source);
    W32kRgnSetRect(Region, 0, 0, 0, 0);
    for (Index = 0; Index < Source.Count && Result; Index++)
    {
        Rect = Rects[Index];
        W32kDpiConvertRelativeRect(&Rect, Origin, Dpi, ToLogical);
        if (Rect.left < Rect.right && Rect.top < Rect.bottom)
            Result = W32kRgnCombineRect(Region, Region, &Rect, RGN_OR);
    }
    W32kRgnFree(&Source);
    return Result;
}

BOOLEAN
W32kDpiConvertClientRegion(
    _In_ PW32K_WINDOW Window,
    _Inout_ PW32K_RGN Region,
    _In_ ULONG Dpi,
    _In_ BOOLEAN ToLogical)
{
    ASSERT(W32kIsUserLocked());
    return W32kDpiConvertRegion(Region, W32kDpiClientOrigin(Window), Dpi, ToLogical);
}

/* What an unaware thread asks for a window: a place relative to its parent and a size */
VOID
W32kDpiWindowPosToPhysical(
    _In_ PW32K_WINDOW Window,
    _Inout_ PLONG X,
    _Inout_ PLONG Y,
    _Inout_ PLONG Width,
    _Inout_ PLONG Height,
    _In_ UINT Flags,
    _In_ ULONG Dpi)
{
    POINT Origin = W32kDpiParentOrigin(Window);
    RECT Rect;

    ASSERT(W32kIsUserLocked());
    ASSERT(Dpi != 0);

    if (Flags & SWP_NOMOVE)
    {
        if (Flags & SWP_NOSIZE)
            return;
        *Width = W32kDpiConvertEdge(*Width, Window->WindowRect.left, Dpi, FALSE);
        *Height = W32kDpiConvertEdge(*Height, Window->WindowRect.top, Dpi, FALSE);
        return;
    }
    Rect.left = *X;
    Rect.top = *Y;
    Rect.right = (LONG)((ULONG)*X + (ULONG)*Width);
    Rect.bottom = (LONG)((ULONG)*Y + (ULONG)*Height);
    W32kDpiConvertRelativeRect(&Rect, Origin, Dpi, FALSE);
    *X = Rect.left;
    *Y = Rect.top;
    if (!(Flags & SWP_NOSIZE))
    {
        *Width = Rect.right - Rect.left;
        *Height = Rect.bottom - Rect.top;
    }
}

static
VOID
W32kDpiConvertCreate(
    _In_opt_ PW32K_WINDOW Parent,
    _Inout_ CREATESTRUCTW *Create,
    _In_ ULONG Dpi,
    _In_ BOOLEAN ToLogical)
{
    POINT Origin = W32kDpiClientOrigin((Create->style & WS_CHILD) ? Parent : NULL);
    RECT Rect;

    Rect.left = Create->x;
    Rect.top = Create->y;
    Rect.right = (LONG)((ULONG)Create->x + (ULONG)Create->cx);
    Rect.bottom = (LONG)((ULONG)Create->y + (ULONG)Create->cy);
    W32kDpiConvertRelativeRect(&Rect, Origin, Dpi, ToLogical);
    Create->x = Rect.left;
    Create->y = Rect.top;
    Create->cx = Rect.right - Rect.left;
    Create->cy = Rect.bottom - Rect.top;
}

VOID
W32kDpiCreateToPhysical(
    _In_opt_ PW32K_WINDOW Parent,
    _Inout_ CREATESTRUCTW *Create,
    _In_ ULONG Dpi)
{
    ASSERT(W32kIsUserLocked());
    ASSERT(Dpi != 0);

    W32kDpiConvertCreate(Parent, Create, Dpi, FALSE);
}

VOID
W32kDpiCreateToLogical(
    _In_opt_ PW32K_WINDOW Parent,
    _Inout_ CREATESTRUCTW *Create,
    _In_ ULONG Dpi)
{
    ASSERT(W32kIsUserLocked());
    ASSERT(Dpi != 0);

    W32kDpiConvertCreate(Parent, Create, Dpi, TRUE);
}

static
BOOLEAN
W32kIsMouseSysCommand(
    _In_ WPARAM WParam)
{
    switch (WParam & 0xFFF0)
    {
        case SC_SIZE:
        case SC_MOVE:
        case SC_MINIMIZE:
        case SC_MAXIMIZE:
        case SC_CLOSE:
        case SC_RESTORE:
        case SC_MOUSEMENU:
        case SC_CONTEXTHELP:
        case SC_DEFAULT:
        case SC_HSCROLL:
        case SC_VSCROLL:
            return TRUE;
        default:
            return FALSE;
    }
}

static
LPARAM
W32kDpiConvertPointParam(
    _In_ LPARAM LParam,
    _In_ POINT Origin,
    _In_ ULONG Dpi,
    _In_ BOOLEAN ToLogical)
{
    LONG X = W32kDpiConvertEdge((SHORT)LOWORD(LParam), Origin.x, Dpi, ToLogical);
    LONG Y = W32kDpiConvertEdge((SHORT)HIWORD(LParam), Origin.y, Dpi, ToLogical);

    return MAKELPARAM((WORD)X, (WORD)Y);
}

/* The messages whose parameters themselves are coordinates */
VOID
W32kDpiConvertMessageValue(
    _In_ PW32K_WINDOW Window,
    _In_ UINT Message,
    _Inout_ WPARAM *WParam,
    _Inout_ LPARAM *LParam,
    _In_ ULONG Dpi,
    _In_ BOOLEAN ToLogical)
{
    POINT Screen = { 0, 0 };
    RECT Client;

    ASSERT(W32kIsUserLocked());
    ASSERT(Dpi != 0);

    switch (Message)
    {
        case WM_MOUSEMOVE:
        case WM_LBUTTONDOWN:
        case WM_LBUTTONUP:
        case WM_LBUTTONDBLCLK:
        case WM_RBUTTONDOWN:
        case WM_RBUTTONUP:
        case WM_RBUTTONDBLCLK:
        case WM_MBUTTONDOWN:
        case WM_MBUTTONUP:
        case WM_MBUTTONDBLCLK:
        case WM_XBUTTONDOWN:
        case WM_XBUTTONUP:
        case WM_XBUTTONDBLCLK:
        case WM_MOUSEHOVER:
            *LParam = W32kDpiConvertPointParam(*LParam, W32kDpiClientOrigin(Window), Dpi, ToLogical);
            break;
        case WM_SYSCOMMAND:
            if (W32kIsMouseSysCommand(*WParam))
                *LParam = W32kDpiConvertPointParam(*LParam, Screen, Dpi, ToLogical);
            break;
        case WM_CONTEXTMENU:
            if (*LParam == -1)
                break;
        /* fall through */
        case WM_MOUSEWHEEL:
        case WM_MOUSEHWHEEL:
        case WM_NCHITTEST:
        case WM_NCMOUSEMOVE:
        case WM_NCLBUTTONDOWN:
        case WM_NCLBUTTONUP:
        case WM_NCLBUTTONDBLCLK:
        case WM_NCRBUTTONDOWN:
        case WM_NCRBUTTONUP:
        case WM_NCRBUTTONDBLCLK:
        case WM_NCMBUTTONDOWN:
        case WM_NCMBUTTONUP:
        case WM_NCMBUTTONDBLCLK:
        case WM_NCXBUTTONDOWN:
        case WM_NCXBUTTONUP:
        case WM_NCXBUTTONDBLCLK:
        case WM_NCMOUSEHOVER:
            *LParam = W32kDpiConvertPointParam(*LParam, Screen, Dpi, ToLogical);
            break;
        case WM_NCPAINT:
            /* TODO: the region in logical pixels; the whole frame is painted instead */
            if (ToLogical && *WParam > 1)
                *WParam = 1;
            break;
        case WM_MOVE:
            if (ToLogical)
                *LParam = W32kDpiConvertPointParam(*LParam, W32kDpiParentOrigin(Window), Dpi, TRUE);
            break;
        case WM_SIZE:
            if (!ToLogical || *WParam == SIZE_MINIMIZED)
                break;
            Client = Window->ClientRect;
            if (LOWORD(*LParam) == (WORD)(Client.right - Client.left) &&
                HIWORD(*LParam) == (WORD)(Client.bottom - Client.top))
            {
                W32kDpiRectToLogical(&Client, Dpi);
                *LParam = MAKELPARAM((WORD)(Client.right - Client.left), (WORD)(Client.bottom - Client.top));
            }
            else
            {
                *LParam = MAKELPARAM((WORD)W32kDpiToLogical(LOWORD(*LParam), Dpi),
                                     (WORD)W32kDpiToLogical(HIWORD(*LParam), Dpi));
            }
            break;
        default:
            break;
    }
}

BOOLEAN
W32kDpiMessageHasRects(
    _In_ UINT Message)
{
    switch (Message)
    {
        case WM_WINDOWPOSCHANGING:
        case WM_WINDOWPOSCHANGED:
        case WM_GETMINMAXINFO:
        case WM_SIZING:
        case WM_MOVING:
        case WM_NCCALCSIZE:
        case WM_NCCREATE:
        case WM_CREATE:
        case WM_GETTITLEBARINFOEX:
            return TRUE;
        default:
            return FALSE;
    }
}

static
VOID
W32kPositionToRect(
    _In_ const WINDOWPOS *Position,
    _Out_ PRECT Rect)
{
    Rect->left = Position->x;
    Rect->top = Position->y;
    Rect->right = (LONG)((ULONG)Position->x + (ULONG)Position->cx);
    Rect->bottom = (LONG)((ULONG)Position->y + (ULONG)Position->cy);
}

static
VOID
W32kRectToPosition(
    _In_ const RECT *Rect,
    _Inout_ WINDOWPOS *Position)
{
    Position->x = Rect->left;
    Position->y = Rect->top;
    Position->cx = Rect->right - Rect->left;
    Position->cy = Rect->bottom - Rect->top;
}

static
VOID
W32kDpiConvertPosition(
    _In_ const W32K_DPI_MESSAGE *Convert,
    _Inout_ WINDOWPOS *Position)
{
    RECT Rect;

    W32kPositionToRect(Position, &Rect);
    W32kDpiConvertRelativeRect(&Rect, Convert->Origin, Convert->Dpi, Convert->ToLogical);
    W32kRectToPosition(&Rect, Position);
}

/* An edge that nobody changed keeps its exact value: the way there and back can lose a pixel */
static
VOID
W32kDpiReturnRect(
    _In_ const W32K_DPI_MESSAGE *Convert,
    _In_ const RECT *Value,
    _In_ const RECT *Given,
    _Inout_ PRECT Original)
{
    BOOLEAN Back = !Convert->ToLogical;

    if (Value->left != Given->left)
        Original->left = W32kDpiConvertEdge(Value->left, Convert->Origin.x, Convert->Dpi, Back);
    if (Value->top != Given->top)
        Original->top = W32kDpiConvertEdge(Value->top, Convert->Origin.y, Convert->Dpi, Back);
    if (Value->right != Given->right)
        Original->right = W32kDpiConvertEdge(Value->right, Convert->Origin.x, Convert->Dpi, Back);
    if (Value->bottom != Given->bottom)
        Original->bottom = W32kDpiConvertEdge(Value->bottom, Convert->Origin.y, Convert->Dpi, Back);
}

static
VOID
W32kDpiReturnPosition(
    _In_ const W32K_DPI_MESSAGE *Convert,
    _In_ const WINDOWPOS *Value,
    _In_ const WINDOWPOS *Given,
    _Inout_ WINDOWPOS *Original)
{
    RECT ValueRect, GivenRect, Rect;

    W32kPositionToRect(Value, &ValueRect);
    W32kPositionToRect(Given, &GivenRect);
    W32kPositionToRect(Original, &Rect);
    W32kDpiReturnRect(Convert, &ValueRect, &GivenRect, &Rect);
    W32kRectToPosition(&Rect, Original);
    Original->flags = Value->flags;
    Original->hwndInsertAfter = Value->hwndInsertAfter;
}

static
VOID
W32kDpiConvertPair(
    _In_ const W32K_DPI_MESSAGE *Convert,
    _Inout_ PPOINT Point)
{
    Point->x = W32kDpiConvert(Point->x, Convert->Dpi, Convert->ToLogical);
    Point->y = W32kDpiConvert(Point->y, Convert->Dpi, Convert->ToLogical);
}

static
VOID
W32kDpiReturnPair(
    _In_ const W32K_DPI_MESSAGE *Convert,
    _In_ const POINT *Value,
    _In_ const POINT *Given,
    _Inout_ PPOINT Original)
{
    if (Value->x != Given->x)
        Original->x = W32kDpiConvert(Value->x, Convert->Dpi, !Convert->ToLogical);
    if (Value->y != Given->y)
        Original->y = W32kDpiConvert(Value->y, Convert->Dpi, !Convert->ToLogical);
}

/* Data is the kernel's copy of what the message points to. Returns the copy to give on; W32kDpiEndMessage brings back
 * what the receiver changed. */
LPARAM
W32kDpiBeginMessage(
    _In_ PW32K_WINDOW Window,
    _In_ UINT Message,
    _In_ WPARAM WParam,
    _In_ PVOID Data,
    _Out_ PW32K_DPI_MESSAGE Convert,
    _In_ ULONG Dpi,
    _In_ BOOLEAN ToLogical)
{
    NCCALCSIZE_PARAMS *Params;
    POINT Screen = { 0, 0 };
    ULONG Index;

    ASSERT(W32kIsUserLocked());
    ASSERT(Data != NULL);
    ASSERT(Dpi != 0);
    ASSERT(W32kDpiMessageHasRects(Message));

    RtlZeroMemory(Convert, sizeof(*Convert));
    Convert->Message = Message;
    Convert->WParam = WParam;
    Convert->Source = Data;
    Convert->Dpi = Dpi;
    Convert->ToLogical = ToLogical;
    Convert->Origin = W32kDpiParentOrigin(Window);

    switch (Message)
    {
        case WM_WINDOWPOSCHANGING:
        case WM_WINDOWPOSCHANGED:
            Convert->Data.Position = *(const WINDOWPOS *)Data;
            W32kDpiConvertPosition(Convert, &Convert->Data.Position);
            break;
        case WM_GETMINMAXINFO:
            Convert->Data.MinMax = *(const MINMAXINFO *)Data;
            W32kDpiConvertPair(Convert, &Convert->Data.MinMax.ptMaxSize);
            W32kDpiConvertPair(Convert, &Convert->Data.MinMax.ptMaxPosition);
            W32kDpiConvertPair(Convert, &Convert->Data.MinMax.ptMinTrackSize);
            W32kDpiConvertPair(Convert, &Convert->Data.MinMax.ptMaxTrackSize);
            break;
        case WM_SIZING:
        case WM_MOVING:
            Convert->Origin = Screen;
            Convert->Data.Rect = *(const RECT *)Data;
            W32kDpiConvertRelativeRect(&Convert->Data.Rect, Convert->Origin, Dpi, ToLogical);
            break;
        case WM_NCCALCSIZE:
            if (!WParam)
            {
                Convert->Data.Rect = *(const RECT *)Data;
                W32kDpiConvertRelativeRect(&Convert->Data.Rect, Convert->Origin, Dpi, ToLogical);
                break;
            }
            Params = &Convert->Data.Calc.Params;
            *Params = *(const NCCALCSIZE_PARAMS *)Data;
            ASSERT(Params->lppos != NULL);
            for (Index = 0; Index < RTL_NUMBER_OF(Params->rgrc); Index++)
                W32kDpiConvertRelativeRect(&Params->rgrc[Index], Convert->Origin, Dpi, ToLogical);
            Convert->Data.Calc.Position = *Params->lppos;
            W32kDpiConvertPosition(Convert, &Convert->Data.Calc.Position);
            Params->lppos = &Convert->Data.Calc.Position;
            break;
        case WM_NCCREATE:
        case WM_CREATE:
            Convert->Data.Create = *(const CREATESTRUCTW *)Data;
            W32kDpiConvertCreate(Window->Parent, &Convert->Data.Create, Dpi, ToLogical);
            break;
        case WM_GETTITLEBARINFOEX:
            Convert->Data.TitleBar = *(const TITLEBARINFOEX *)Data;
            break;
        default:
            ASSERT(FALSE);
            break;
    }
    Convert->Given = Convert->Data;
    return (LPARAM)&Convert->Data;
}

VOID
W32kDpiEndMessage(
    _In_ const W32K_DPI_MESSAGE *Convert)
{
    NCCALCSIZE_PARAMS *Params;
    TITLEBARINFOEX *TitleBar;
    CREATESTRUCTW *Create;
    CREATESTRUCTW Changed;
    MINMAXINFO *MinMax;
    ULONG Index;

    ASSERT(W32kIsUserLocked());
    ASSERT(Convert->Source != NULL);

    switch (Convert->Message)
    {
        case WM_WINDOWPOSCHANGING:
            W32kDpiReturnPosition(Convert, &Convert->Data.Position, &Convert->Given.Position, Convert->Source);
            break;
        case WM_GETMINMAXINFO:
            MinMax = Convert->Source;
            W32kDpiReturnPair(Convert, &Convert->Data.MinMax.ptMaxSize, &Convert->Given.MinMax.ptMaxSize,
                              &MinMax->ptMaxSize);
            W32kDpiReturnPair(Convert, &Convert->Data.MinMax.ptMaxPosition, &Convert->Given.MinMax.ptMaxPosition,
                              &MinMax->ptMaxPosition);
            W32kDpiReturnPair(Convert, &Convert->Data.MinMax.ptMinTrackSize, &Convert->Given.MinMax.ptMinTrackSize,
                              &MinMax->ptMinTrackSize);
            W32kDpiReturnPair(Convert, &Convert->Data.MinMax.ptMaxTrackSize, &Convert->Given.MinMax.ptMaxTrackSize,
                              &MinMax->ptMaxTrackSize);
            break;
        case WM_SIZING:
        case WM_MOVING:
            W32kDpiReturnRect(Convert, &Convert->Data.Rect, &Convert->Given.Rect, Convert->Source);
            break;
        case WM_NCCALCSIZE:
            if (!Convert->WParam)
            {
                W32kDpiReturnRect(Convert, &Convert->Data.Rect, &Convert->Given.Rect, Convert->Source);
                break;
            }
            Params = Convert->Source;
            for (Index = 0; Index < RTL_NUMBER_OF(Params->rgrc); Index++)
                W32kDpiReturnRect(Convert, &Convert->Data.Calc.Params.rgrc[Index], &Convert->Given.Calc.Params.rgrc[Index],
                                  &Params->rgrc[Index]);
            break;
        case WM_NCCREATE:
        case WM_CREATE:
            /* The place and the size a window was created with stay what they were */
            Create = Convert->Source;
            Changed = Convert->Data.Create;
            Changed.x = Create->x;
            Changed.y = Create->y;
            Changed.cx = Create->cx;
            Changed.cy = Create->cy;
            *Create = Changed;
            break;
        case WM_GETTITLEBARINFOEX:
            TitleBar = Convert->Source;
            *TitleBar = Convert->Data.TitleBar;
            ASSERT(Convert->ToLogical);
            W32kDpiRectToPhysical(&TitleBar->rcTitleBar, Convert->Dpi);
            for (Index = 0; Index < RTL_NUMBER_OF(TitleBar->rgrect); Index++)
                W32kDpiRectToPhysical(&TitleBar->rgrect[Index], Convert->Dpi);
            break;
        default:
            break;
    }
}

VOID
W32kDpiConvertTitleBar(
    _Inout_ TITLEBARINFOEX *TitleBar,
    _In_ ULONG Dpi)
{
    ULONG Index;

    ASSERT(Dpi != 0);

    W32kDpiRectToLogical(&TitleBar->rcTitleBar, Dpi);
    for (Index = 0; Index < RTL_NUMBER_OF(TitleBar->rgrect); Index++)
        W32kDpiRectToLogical(&TitleBar->rgrect[Index], Dpi);
}

VOID
W32kDpiConvertUserTitleBar(
    _Inout_ TITLEBARINFOEX *UserTitleBar,
    _In_ ULONG Dpi)
{
    TITLEBARINFOEX TitleBar;

    _SEH2_TRY
    {
        ProbeForWrite(UserTitleBar, sizeof(*UserTitleBar), sizeof(ULONG));
        TitleBar = *UserTitleBar;
        W32kDpiConvertTitleBar(&TitleBar, Dpi);
        *UserTitleBar = TitleBar;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        NOTHING;
    }
    _SEH2_END;
}

/* A message the calling thread reads from its queue */
VOID
W32kDpiConvertRetrievedMessage(
    _Inout_ PMSG Message)
{
    ULONG Dpi = W32kCallerVirtualDpi();
    PW32K_WINDOW Window;

    ASSERT(W32kIsUserLocked());

    if (Dpi == 0)
        return;
    W32kDpiPointToLogical(&Message->pt, Dpi);
    Window = Message->hwnd != NULL ? W32kValidateWindow(Message->hwnd) : NULL;
    if (Window != NULL && W32kWindowVirtualDpi(Window) != 0)
        W32kDpiConvertMessageValue(Window, Message->message, &Message->wParam, &Message->lParam, Dpi, TRUE);
}

/* What a hook changed of the message it saw goes into the message of the queue */
VOID
W32kDpiReturnRetrievedMessage(
    _Inout_ PMSG Message,
    _In_ const MSG *Given,
    _In_ const MSG *Seen)
{
    ULONG Dpi = W32kCallerVirtualDpi();
    PW32K_WINDOW Window;
    MSG Changed = *Seen;

    ASSERT(W32kIsUserLocked());

    if (Dpi == 0)
    {
        *Message = Changed;
        return;
    }
    if (Seen->pt.x == Given->pt.x && Seen->pt.y == Given->pt.y)
        Changed.pt = Message->pt;
    else
        W32kDpiPointToPhysical(&Changed.pt, Dpi);
    if (Seen->hwnd == Given->hwnd && Seen->message == Given->message && Seen->wParam == Given->wParam &&
        Seen->lParam == Given->lParam)
    {
        Changed.wParam = Message->wParam;
        Changed.lParam = Message->lParam;
    }
    else
    {
        Window = Changed.hwnd != NULL ? W32kValidateWindow(Changed.hwnd) : NULL;
        if (Window != NULL && W32kWindowVirtualDpi(Window) != 0)
            W32kDpiConvertMessageValue(Window, Changed.message, &Changed.wParam, &Changed.lParam, Dpi, FALSE);
    }
    *Message = Changed;
}

VOID
W32kDpiConvertPlacement(
    _In_ PW32K_WINDOW Window,
    _Inout_ WINDOWPLACEMENT *Placement,
    _In_ ULONG Dpi,
    _In_ BOOLEAN ToLogical)
{
    POINT Origin = W32kDpiParentOrigin(Window);
    POINT *Points[] = { &Placement->ptMinPosition, &Placement->ptMaxPosition };
    ULONG Index;

    ASSERT(W32kIsUserLocked());
    ASSERT(Dpi != 0);

    for (Index = 0; Index < RTL_NUMBER_OF(Points); Index++)
    {
        /* This position stands for none */
        if (Points[Index]->x == -1 && Points[Index]->y == -1)
            continue;
        Points[Index]->x = W32kDpiConvertEdge(Points[Index]->x, Origin.x, Dpi, ToLogical);
        Points[Index]->y = W32kDpiConvertEdge(Points[Index]->y, Origin.y, Dpi, ToLogical);
    }
    W32kDpiConvertRelativeRect(&Placement->rcNormalPosition, Origin, Dpi, ToLogical);
}

/* The part of a top-level window whose picture is kept at 96 DPI and stretched by the compositor: its size there, and the
 * system DPI, or 0 when the picture has the pixels of the display. UpdateLayeredWindow gives the picture of a whole window. */
ULONG
W32kDpiContentArea(
    _In_ PW32K_WINDOW TopLevel,
    _In_ const RECT *WindowRect,
    _In_ const RECT *ClientRect,
    _Out_ PRECT Area,
    _Out_ PSIZE Size)
{
    ULONG Dpi = W32kWindowVirtualDpi(TopLevel);

    *Area = (TopLevel->Flags & W32K_WINDOW_LAYERED_DRAWN) ? *WindowRect : *ClientRect;
    Size->cx = Area->right - Area->left;
    Size->cy = Area->bottom - Area->top;
    if (Dpi != 0)
    {
        Size->cx = W32kDpiToLogical(Area->right, Dpi) - W32kDpiToLogical(Area->left, Dpi);
        Size->cy = W32kDpiToLogical(Area->bottom, Dpi) - W32kDpiToLogical(Area->top, Dpi);
    }
    return Dpi;
}

/* What a change of the picture, relative to its window, covers on the display */
VOID
W32kDpiExpandDirty(
    _In_ PW32K_WINDOW TopLevel,
    _In_ const RECT *WindowRect,
    _In_ const RECT *ClientRect,
    _Inout_ PRECTL Dirty)
{
    RECT Area;
    RECTL Part;
    SIZE Size;

    if (W32kDpiContentArea(TopLevel, WindowRect, ClientRect, &Area, &Size) == 0 || Size.cx <= 0 || Size.cy <= 0)
        return;
    W32kOffsetRect(&Area, -WindowRect->left, -WindowRect->top);
    Part.left = max(Dirty->left, Area.left) - Area.left;
    Part.top = max(Dirty->top, Area.top) - Area.top;
    Part.right = min(Dirty->right, Area.left + Size.cx) - Area.left;
    Part.bottom = min(Dirty->bottom, Area.top + Size.cy) - Area.top;
    if (Part.left >= Part.right || Part.top >= Part.bottom)
        return;
    /* The filter of the compositor reaches one pixel further */
    Part.left = max(W32kDpiMulDiv(Part.left, Area.right - Area.left, Size.cx) - 2, 0);
    Part.top = max(W32kDpiMulDiv(Part.top, Area.bottom - Area.top, Size.cy) - 2, 0);
    Part.right = min(W32kDpiMulDiv(Part.right, Area.right - Area.left, Size.cx) + 2, Area.right - Area.left);
    Part.bottom = min(W32kDpiMulDiv(Part.bottom, Area.bottom - Area.top, Size.cy) + 2, Area.bottom - Area.top);
    Dirty->left = min(Dirty->left, Area.left + Part.left);
    Dirty->top = min(Dirty->top, Area.top + Part.top);
    Dirty->right = max(Dirty->right, Area.left + Part.right);
    Dirty->bottom = max(Dirty->bottom, Area.top + Part.bottom);
}

/* A DC in the units of 96 DPI that covers display pixels, or in display pixels that covers those units. Returns the
 * level to restore, 0 when the DC stays as it is. */
INT
W32kDpiBeginScale(
    _In_ HDC Dc,
    _In_ ULONG FromDpi,
    _In_ ULONG ToDpi)
{
    INT Level;

    ASSERT(FromDpi != 0);
    ASSERT(ToDpi != 0);

    Level = NtGdiSaveDC(Dc);
    if (Level > 0 && !W32kScaleDc(Dc, FromDpi, ToDpi))
    {
        NtGdiRestoreDC(Dc, Level);
        Level = 0;
    }
    return max(Level, 0);
}

VOID
W32kDpiEndScale(
    _In_ HDC Dc,
    _In_ INT Level)
{
    if (Level > 0)
        NtGdiRestoreDC(Dc, Level);
}
