/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     The bitmaps of layered child windows, which the compositor blends with what is beneath them
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "userp.h"
#include "composep.h"
#include "dpivirt.h"

/* Whether the window is a layered child that draws into a bitmap of its own */
BOOLEAN
W32kHasLayer(
    _In_ PW32K_WINDOW Window)
{
    ASSERT(W32kIsUserLocked());

    return Window->Redirection != NULL && Window->Redirection->Child && Window->Redirection->Surface != NULL &&
           W32kIsCompositorAttached();
}

/* The window whose bitmap a window draws into: the nearest layered child that has one, else the top-level window */
PW32K_WINDOW
W32kRedirectionHolder(
    _In_ PW32K_WINDOW Window)
{
    PW32K_WINDOW Current;

    ASSERT(W32kIsUserLocked());

    if (Window->Flags & W32K_WINDOW_DESKTOP)
        return NULL;
    for (Current = Window; Current->Parent != NULL; Current = Current->Parent)
    {
        if ((Current->Parent->Flags & W32K_WINDOW_DESKTOP) || W32kHasLayer(Current))
            return Current;
    }
    return NULL;
}

BOOLEAN
W32kWantsLayer(
    _In_ PW32K_WINDOW Window)
{
    PW32K_WINDOW TopLevel;

    ASSERT(W32kIsUserLocked());

    if (!(Window->ExStyle & WS_EX_LAYERED) || (Window->ExStyle & WS_EX_NOREDIRECTIONBITMAP) ||
        !(Window->Flags & (W32K_WINDOW_LAYERED_INFO | W32K_WINDOW_LAYERED_DRAWN)) ||
        (Window->Flags & W32K_WINDOW_KERNEL_DESTROYED) || Window->Thread == NULL)
    {
        return FALSE;
    }
    TopLevel = W32kRedirectionTopLevel(Window);
    /* TODO: the layered children of a window that the compositor stretches to the DPI of the screen */
    return TopLevel != NULL && TopLevel != Window && W32kIsComposedTopLevel(TopLevel) &&
           W32kWindowVirtualDpi(TopLevel) == 0 &&
           W32kSurfaceHoldsSize(Window->WindowRect.right - Window->WindowRect.left,
                                Window->WindowRect.bottom - Window->WindowRect.top);
}

/* The parent and the other children paint where the window was cut out of them, or is from now on */
static
VOID
W32kRepaintAroundLayer(
    _In_ PW32K_WINDOW Window)
{
    PW32K_WINDOW Parent = Window->Parent;
    PW32K_WINDOW Current;
    PLIST_ENTRY Entry;
    W32K_RGN Region;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Parent != NULL);

    if (!W32kIsWindowShown(Window))
        return;
    W32kRgnInitialize(&Region);
    W32kRgnSetRect(&Region, Window->WindowRect.left, Window->WindowRect.top, Window->WindowRect.right,
                   Window->WindowRect.bottom);
    W32kRgnOffset(&Region, -Parent->ClientRect.left, -Parent->ClientRect.top);
    W32kRedrawWindow(Parent, &Region, RDW_INVALIDATE | RDW_ERASE | RDW_NOCHILDREN);
    W32kRgnOffset(&Region, Parent->ClientRect.left, Parent->ClientRect.top);
    for (Entry = Parent->Children.Flink; Entry != &Parent->Children; Entry = Entry->Flink)
    {
        Current = CONTAINING_RECORD(Entry, W32K_WINDOW, SiblingLink);
        if (Current == Window || !(Current->Style & WS_VISIBLE) || (Current->Flags & W32K_WINDOW_LAYERED_DRAWN) ||
            W32kHasLayer(Current))
        {
            continue;
        }
        W32kRgnOffset(&Region, -Current->ClientRect.left, -Current->ClientRect.top);
        W32kRedrawWindow(Current, &Region, RDW_INVALIDATE | RDW_ERASE | RDW_FRAME | RDW_ALLCHILDREN);
        W32kRgnOffset(&Region, Current->ClientRect.left, Current->ClientRect.top);
    }
    W32kRgnFree(&Region);
}

/* Gives a child window the bitmap its style and attributes ask for, or takes it away; returns whether it has one of its
 * size now. Without one the window draws into the bitmap of its parent and is cut out of the windows beneath it */
BOOLEAN
W32kUpdateLayer(
    _Inout_ PW32K_WINDOW Window)
{
    PW32K_COMPOSE_SESSION State = W32kComposeState();
    PW32K_REDIRECTION Redirection = Window->Redirection;
    BOOLEAN Had = W32kHasLayer(Window);
    BOOLEAN Wanted = W32kWantsLayer(Window);
    PW32K_WINDOW TopLevel;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());

    if (!Had && !Wanted)
        return FALSE;
    if (Wanted)
    {
        TopLevel = W32kRedirectionTopLevel(Window);
        Redirection = W32kGetChildFrameEntry(Window, TopLevel);
        if (Redirection == NULL)
            return FALSE;
        ASSERT(Redirection->Child);
        W32kFitLayerBitmap(State, Redirection);
        if (Redirection->Surface == NULL)
        {
            /* FIXME: a window without the memory for its bitmap draws into the one of its parent, without blending */
            if (!W32kHasDxContent(Redirection))
                W32kDeleteRedirection(State, Redirection);
            return FALSE;
        }
    }
    else
    {
        W32kDropLayerBitmap(State, Redirection);
    }
    if (Had != Wanted)
    {
        ASSERT(W32kHasLayer(Window) == Wanted);
        W32kInvalidateDces();
        W32kRepaintAroundLayer(Window);
        if (!Wanted && !(Window->Flags & W32K_WINDOW_LAYERED_DRAWN))
            W32kRedrawWindow(Window, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_FRAME | RDW_ALLCHILDREN);
    }
    return Wanted && Redirection->Width == Window->WindowRect.right - Window->WindowRect.left &&
           Redirection->Height == Window->WindowRect.bottom - Window->WindowRect.top;
}

/* The layered children below a window get the bitmaps they could not have before, or lose them */
VOID
W32kUpdateLayersBelow(
    _Inout_ PW32K_WINDOW Root)
{
    PW32K_WINDOW Window = Root;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());

    for (;;)
    {
        if (!IsListEmpty(&Window->Children))
        {
            Window = CONTAINING_RECORD(Window->Children.Flink, W32K_WINDOW, SiblingLink);
        }
        else
        {
            while (Window != Root && Window->SiblingLink.Flink == &Window->Parent->Children)
                Window = Window->Parent;
            if (Window == Root)
                return;
            Window = CONTAINING_RECORD(Window->SiblingLink.Flink, W32K_WINDOW, SiblingLink);
        }
        if (Window->ExStyle & WS_EX_LAYERED)
            (VOID)W32kUpdateLayer(Window);
    }
}

/* The window has another parent: its picture stays with it, as a top-level window or as a layered child */
VOID
W32kLayerParentChanged(
    _Inout_ PW32K_WINDOW Window)
{
    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());

    if (Window->Redirection != NULL && Window->Redirection->Surface != NULL)
        W32kUpdateRedirectionParent(W32kComposeState(), Window->Redirection);
    (VOID)W32kUpdateLayer(Window);
    W32kUpdateLayersBelow(Window);
}

/* The part of the animated rectangle of the top-level window that belongs to one of its children */
static
VOID
W32kPlaceLayerInMotion(
    _In_ const DWM_WIN *Top,
    _Inout_ PDWM_WIN Out)
{
    LONGLONG Left = (LONGLONG)Out->x - Top->x;
    LONGLONG Upper = (LONGLONG)Out->y - Top->y;
    LONGLONG Right = Left + Out->cx;
    LONGLONG Lower = Upper + Out->cy;

    ASSERT(Top->AnimFlags != 0);
    ASSERT(Top->cx > 0);
    ASSERT(Top->cy > 0);

    if (Top->AnimFlags != DWM_ANIM_MAXIMIZE)
    {
        Left = Left * Top->AnimCx / Top->cx;
        Right = Right * Top->AnimCx / Top->cx;
        Upper = Upper * Top->AnimCy / Top->cy;
        Lower = Lower * Top->AnimCy / Top->cy;
    }
    else
    {
        Right = max(Left, min(Right, (LONGLONG)Top->AnimCx));
        Lower = max(Upper, min(Lower, (LONGLONG)Top->AnimCy));
    }
    Out->AnimFlags = Top->AnimFlags;
    Out->AnimX = (LONG)(Top->AnimX + Left);
    Out->AnimY = (LONG)(Top->AnimY + Upper);
    Out->AnimCx = (LONG)(Right - Left);
    Out->AnimCy = (LONG)(Lower - Upper);
}

static
ULONG
W32kBlendedAlpha(
    _In_ ULONG Alpha,
    _In_ ULONG Above)
{
    ASSERT(Alpha <= 255);
    ASSERT(Above <= 255);
    return (Alpha * Above + 127) / 255;
}

/* Turns the entry of a layered child, filled as if it was a top-level window, into a part of its top-level window */
VOID
W32kFinishLayerFrame(
    _In_ PW32K_REDIRECTION Redirection,
    _In_ const DWM_WIN *Top,
    _Inout_ PDWM_WIN Out)
{
    PW32K_WINDOW Window = Redirection->Window;
    PW32K_WINDOW TopLevel = W32kRedirectionTopLevel(Window);
    PW32K_WINDOW Current;
    ULONG Alpha = (Out->LayerFlags & DWM_LWA_ALPHA) ? Out->Alpha : 255;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Redirection->Child);
    ASSERT(Redirection->Surface != NULL);
    ASSERT(TopLevel != NULL);
    ASSERT(TopLevel != Window);

    Out->x = Top->x + (Window->WindowRect.left - TopLevel->WindowRect.left);
    Out->y = Top->y + (Window->WindowRect.top - TopLevel->WindowRect.top);
    for (Current = Window->Parent; Current != TopLevel; Current = Current->Parent)
    {
        if (W32kHasLayer(Current) && (Current->LayeredFlags & LWA_ALPHA))
            Alpha = W32kBlendedAlpha(Alpha, Current->LayeredAlpha);
    }
    if (Top->LayerFlags & DWM_LWA_ALPHA)
        Alpha = W32kBlendedAlpha(Alpha, min(Top->Alpha, 255));
    Out->Alpha = Alpha;
    if (Alpha != 255)
        Out->LayerFlags |= DWM_LWA_ALPHA;
    else
        Out->LayerFlags &= ~DWM_LWA_ALPHA;
    Out->LayerFlags |= Top->LayerFlags & DWM_WINDOW_CAPTURE_EXCLUDED;
    ASSERT(Out->WindowHandle == 0);
    ASSERT(Out->DCompTargetFlags == 0);
    Out->CaptionColor = DWM_COLOR_NONE;
    Out->BorderColor = DWM_COLOR_NONE;
    Out->TextColor = DWM_COLOR_NONE;
    /* FIXME: a layered child in a rounded corner of its top-level window is not rounded with it */
    if (Top->AnimFlags != 0)
        W32kPlaceLayerInMotion(Top, Out);
}

/* Reports the part of a layered child that its parents and the windows above it leave visible; returns whether it changed */
BOOLEAN
W32kFillLayerShape(
    _Inout_ PW32K_REDIRECTION Redirection,
    _Inout_ PDWM_WIN Out,
    _Inout_updates_(DWM_MAX_SHAPE_RECTS) PRECTL ShapeRects,
    _Inout_ PULONG ShapeCount)
{
    PW32K_WINDOW Window = Redirection->Window;
    ULONGLONG Stamp = 14695981039346656037ULL;
    const RECT *Rects;
    BOOLEAN Changed;
    W32K_RGN Region;
    PRECTL Shape;
    ULONG Count;
    ULONG Index;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(*ShapeCount <= DWM_MAX_SHAPE_RECTS);

    Out->LayerFlags |= DWM_WINDOW_SHAPED;
    Out->ShapeRectBase = *ShapeCount;
    Out->ShapeRectCount = 0;
    if (!W32kGetLayerRegion(Window, &Region))
        W32kRgnInitialize(&Region);
    W32kRgnOffset(&Region, -Window->WindowRect.left, -Window->WindowRect.top);
    Count = Region.Count;
    Rects = Count != 0 ? W32kRgnRects(&Region) : NULL;
    if (Count > DWM_MAX_SHAPE_RECTS - *ShapeCount)
    {
        /* FIXME: a visible part with more rectangles than the frame has room for shows its bounding box, or nothing once the frame is full */
        Count = *ShapeCount < DWM_MAX_SHAPE_RECTS ? 1 : 0;
        Rects = &Region.Extents;
    }
    for (Index = 0; Index < Count; Index++)
    {
        Shape = &ShapeRects[*ShapeCount + Index];
        Shape->left = Rects[Index].left;
        Shape->top = Rects[Index].top;
        Shape->right = Rects[Index].right;
        Shape->bottom = Rects[Index].bottom;
        ASSERT(Shape->left < Shape->right);
        ASSERT(Shape->top < Shape->bottom);
        Stamp = (Stamp ^ (ULONG)Shape->left) * 1099511628211ULL;
        Stamp = (Stamp ^ (ULONG)Shape->top) * 1099511628211ULL;
        Stamp = (Stamp ^ (ULONG)Shape->right) * 1099511628211ULL;
        Stamp = (Stamp ^ (ULONG)Shape->bottom) * 1099511628211ULL;
    }
    Out->ShapeRectCount = Count;
    *ShapeCount += Count;
    W32kRgnFree(&Region);
    ASSERT(*ShapeCount <= DWM_MAX_SHAPE_RECTS);
    Changed = Redirection->ShownStamp != Stamp;
    Redirection->ShownStamp = Stamp;
    return Changed;
}
