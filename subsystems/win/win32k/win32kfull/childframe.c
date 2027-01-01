/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     The frames of child windows and the visible part of a frame
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "userp.h"
#include "composep.h"

/* The child window with a Direct3D frame or a bitmap that is drawn after Previous, a parent before its children and the lowest sibling first */
PW32K_REDIRECTION
W32kNextChildFrame(
    _In_ PW32K_WINDOW TopLevel,
    _In_opt_ PW32K_REDIRECTION Previous)
{
    PW32K_WINDOW Window = Previous != NULL ? Previous->Window : TopLevel;

    PAGED_CODE();
    ASSERT(W32kIsUserLocked());
    ASSERT(W32kRedirectionTopLevel(Window) == TopLevel);

    for (;;)
    {
        if (!IsListEmpty(&Window->Children))
        {
            Window = CONTAINING_RECORD(Window->Children.Blink, W32K_WINDOW, SiblingLink);
        }
        else
        {
            while (Window != TopLevel && Window->SiblingLink.Blink == &Window->Parent->Children)
                Window = Window->Parent;
            if (Window == TopLevel)
                return NULL;
            Window = CONTAINING_RECORD(Window->SiblingLink.Blink, W32K_WINDOW, SiblingLink);
        }
        /* A window that was a top-level window until now becomes a child frame with the next composed frame */
        if (Window->Redirection != NULL && Window->Redirection->Child &&
            (Window->Redirection->Surface != NULL || W32kHasDxContent(Window->Redirection)))
            return Window->Redirection;
    }
}

/* A top-level window never takes the last free surfaces, so the children of another one still get theirs */
BOOLEAN
W32kMayAddChildFrame(
    _In_ PW32K_COMPOSE_SESSION State,
    _In_ PW32K_WINDOW TopLevel)
{
    PW32K_REDIRECTION Redirection;
    PLIST_ENTRY Entry;
    ULONG Count = 0;
    ULONG Own = 0;

    PAGED_CODE();
    ASSERT(W32kIsUserLocked());

    for (Entry = State->Redirections.Flink; Entry != &State->Redirections; Entry = Entry->Flink)
    {
        Redirection = CONTAINING_RECORD(Entry, W32K_REDIRECTION, Link);
        if (!Redirection->Child)
            continue;
        Count++;
        if (W32kRedirectionTopLevel(Redirection->Window) == TopLevel)
            Own++;
    }
    ASSERT(Own <= Count);
    ASSERT(Count <= W32K_MAX_CHILD_FRAMES);
    return Own < W32K_MAX_CHILD_FRAMES - Count;
}

VOID
W32kFillChildFrame(
    _Inout_ PW32K_COMPOSE_SESSION State,
    _Inout_ PW32K_REDIRECTION Redirection,
    _In_ const DWM_WIN *Top,
    _Out_ PDWM_WIN Out)
{
    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Redirection->Child);

    RtlZeroMemory(Out, sizeof(*Out));
    Out->x = Top->x;
    Out->y = Top->y;
    Out->cx = Top->cx;
    Out->cy = Top->cy;
    Out->SurfaceId = Redirection->SurfaceId;
    Out->Alpha = Top->Alpha;
    Out->ColorKey = Top->ColorKey;
    Out->LayerFlags = Top->LayerFlags & (DWM_LWA_COLORKEY | DWM_LWA_ALPHA | DWM_WINDOW_SHAPED |
                                         DWM_WINDOW_PREMULTIPLIED_ALPHA | DWM_WINDOW_CAPTURE_EXCLUDED);
    Out->ClientX = Top->ClientX;
    Out->ClientY = Top->ClientY;
    Out->ClientWidth = Top->ClientWidth;
    Out->ClientHeight = Top->ClientHeight;
    Out->AnimFlags = Top->AnimFlags;
    Out->AnimX = Top->AnimX;
    Out->AnimY = Top->AnimY;
    Out->AnimCx = Top->AnimCx;
    Out->AnimCy = Top->AnimCy;
    Out->CornerRadius = Top->CornerRadius;
    Out->ResizeBorderLeft = Top->ResizeBorderLeft;
    Out->ResizeBorderRight = Top->ResizeBorderRight;
    Out->ResizeBorderBottom = Top->ResizeBorderBottom;
    Out->ResizeBorderTop = Top->ResizeBorderTop;
    Out->ShapeRectBase = Top->ShapeRectBase;
    Out->ShapeRectCount = Top->ShapeRectCount;
    Out->CaptionColor = DWM_COLOR_NONE;
    Out->BorderColor = DWM_COLOR_NONE;
    Out->TextColor = DWM_COLOR_NONE;
    Out->ChromeFlags = DWM_CHROME_NO_REDIRECTION | (Top->ChromeFlags & DWM_CHROME_KEEP_RESIZE_BORDERS);
    W32kFillFrameDx(State, Redirection, Out);
}

static
BOOLEAN
W32kIsFrameOverlapped(
    _In_ PW32K_WINDOW TopLevel,
    _In_ PW32K_WINDOW Source)
{
    PW32K_WINDOW Window;

    if ((Source->Style & WS_CLIPCHILDREN) && !IsListEmpty(&Source->Children))
        return TRUE;
    for (Window = Source; Window != TopLevel; Window = Window->Parent)
    {
        if ((Window->Style & WS_CLIPSIBLINGS) && Window->Parent->Children.Flink != &Window->SiblingLink)
            return TRUE;
    }
    return FALSE;
}

/* What the windows above the composition targets of a window leave visible of them; FALSE when that is all of it */
static
BOOLEAN
W32kTargetFrameRegion(
    _In_ PW32K_WINDOW TopLevel,
    _Inout_ PW32K_RGN Region)
{
    BOOLEAN Overlapped = FALSE;
    ULONG BindingId = 0;
    PW32K_WINDOW Window;
    W32K_RGN Part;
    HWND Handle;

    PAGED_CODE();

    /* FIXME: with several targets, a parent target also shows through the transparent parts of a child target */
    while ((Handle = W32kDCompositionNextTargetWindow(W32kWindowHandle(TopLevel), &BindingId)) != NULL)
    {
        Window = W32kValidateWindow(Handle);
        if (Window == NULL || W32kRedirectionTopLevel(Window) != TopLevel)
            continue;
        if (!W32kGetWindowFrameRegion(Window, &Part))
            return FALSE;
        if (W32kIsFrameOverlapped(TopLevel, Window))
            Overlapped = TRUE;
        if (!W32kRgnCombine(Region, Region, &Part, RGN_OR))
            Overlapped = FALSE;
        W32kRgnFree(&Part);
    }
    return Overlapped;
}

/* Reports the part of a frame that the windows above it leave visible; returns whether it changed */
BOOLEAN
W32kFillFrameShown(
    _Inout_ PW32K_REDIRECTION Redirection,
    _Inout_ PDWM_WIN Out,
    _Inout_updates_(DWM_MAX_SHAPE_RECTS) PRECTL ShapeRects,
    _Inout_ PULONG ShapeCount)
{
    PW32K_WINDOW Source = Redirection->Window;
    PW32K_WINDOW TopLevel = W32kRedirectionTopLevel(Source);
    BOOLEAN Clipped = FALSE;
    ULONGLONG Stamp = 0;
    BOOLEAN Changed;
    const RECT *Rects;
    W32K_RGN Region;
    PRECTL Shown;
    RECT Client;
    ULONG Count;
    ULONG Index;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(TopLevel != NULL);
    ASSERT(*ShapeCount <= DWM_MAX_SHAPE_RECTS);

    Out->LayerFlags &= ~DWM_WINDOW_DX_CLIPPED;
    Out->DxShownBase = *ShapeCount;
    Out->DxShownCount = 0;
    W32kRgnInitialize(&Region);
    if (Out->DxGlobalShare != 0)
    {
        if (!(Redirection->Dx.Flags & DWM_DX_PUBLISH_LAYER) && W32kIsFrameOverlapped(TopLevel, Source))
            Clipped = W32kGetWindowFrameRegion(Source, &Region);
    }
    else if (Out->DCompTargetFlags != 0)
    {
        Clipped = W32kTargetFrameRegion(TopLevel, &Region);
    }

    Count = Clipped ? Region.Count : 0;
    Rects = Count != 0 ? W32kRgnRects(&Region) : NULL;
    Client = Source->ClientRect;
    if (Clipped && !(Count == 1 && RtlEqualMemory(Rects, &Client, sizeof(Client))))
    {
        if (Count <= DWM_MAX_SHAPE_RECTS - *ShapeCount)
        {
            Stamp = 14695981039346656037ULL;
            for (Index = 0; Index < Count; Index++)
            {
                Shown = &ShapeRects[*ShapeCount + Index];
                Shown->left = Rects[Index].left - TopLevel->WindowRect.left;
                Shown->top = Rects[Index].top - TopLevel->WindowRect.top;
                Shown->right = Rects[Index].right - TopLevel->WindowRect.left;
                Shown->bottom = Rects[Index].bottom - TopLevel->WindowRect.top;
                ASSERT(Shown->left < Shown->right && Shown->top < Shown->bottom);
                Stamp = (Stamp ^ (ULONG)Shown->left) * 1099511628211ULL;
                Stamp = (Stamp ^ (ULONG)Shown->top) * 1099511628211ULL;
                Stamp = (Stamp ^ (ULONG)Shown->right) * 1099511628211ULL;
                Stamp = (Stamp ^ (ULONG)Shown->bottom) * 1099511628211ULL;
            }
            if (Stamp == 0)
                Stamp = 1;
            Out->LayerFlags |= DWM_WINDOW_DX_CLIPPED;
            Out->DxShownCount = Count;
            *ShapeCount += Count;
        }
        /* FIXME: a frame with more visible rectangles than the list has room for covers the windows above it */
    }
    W32kRgnFree(&Region);
    ASSERT(Out->DxShownBase + Out->DxShownCount == *ShapeCount);
    Changed = Redirection->ShownStamp != Stamp;
    Redirection->ShownStamp = Stamp;
    return Changed;
}
