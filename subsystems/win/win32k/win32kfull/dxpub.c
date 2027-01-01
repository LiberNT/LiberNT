/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     The client surfaces producers publish for their windows and the compositor reads
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "userp.h"
#include "composep.h"
#include "dpivirt.h"

#define W32K_DX_PUBLISH_FLAGS                                                                                  \
    (DWM_DX_PUBLISH_PREMULTIPLIED | DWM_DX_PUBLISH_RETAINED | DWM_DX_PUBLISH_SCANOUT | DWM_DX_PUBLISH_LAYER | \
     DWM_DX_PUBLISH_SOURCE_REGION | DWM_DX_PUBLISH_FLIP | DWM_DX_PUBLISH_UNSCALED)
#define W32K_DX_UPDATE_FLAGS (DWM_DX_PUBLISH_PREMULTIPLIED | DWM_DX_UPDATE_PREMULTIPLIED)

static
ULONGLONG
W32kNextDxUpdateId(
    _Inout_ PW32K_COMPOSE_SESSION State)
{
    State->NextDxUpdateId++;
    ASSERT(State->NextDxUpdateId != 0);
    return State->NextDxUpdateId;
}

static
VOID
W32kForgetDxDirty(
    _Inout_ PW32K_DX_SURFACE Dx)
{
    ASSERT(W32kIsUserLockedExclusive());

    Dx->AcceptedUpdateId = 0;
    Dx->FrameUpdateId = 0;
    Dx->Dirty.Count = 0;
    Dx->FrameDirty.Count = 0;
}

static
BOOLEAN
W32kIsValidDxDirty(
    _In_ const DWM_DX_SURFACE_EXCHANGE *Request)
{
    const RECTL *Rect;
    ULONG Index;

    if (Request->Dirty.Count > ARRAYSIZE(Request->Dirty.Rects))
        return FALSE;
    for (Index = 0; Index < Request->Dirty.Count; Index++)
    {
        Rect = &Request->Dirty.Rects[Index];
        if (Rect->left < 0 || Rect->top < 0 || Rect->left >= Rect->right || Rect->top >= Rect->bottom ||
            (ULONG)Rect->right > Request->Info.Width || (ULONG)Rect->bottom > Request->Info.Height)
        {
            return FALSE;
        }
    }
    return TRUE;
}

/* The rectangles say what differs from the shown frame only when nothing but the pixels changed since that frame */
static
BOOLEAN
W32kIsDxDirtyExact(
    _In_ const W32K_DX_SURFACE *Dx,
    _In_ const DWM_DX_SURFACE_EXCHANGE *Request)
{
    BOOLEAN Region = (Request->Flags & DWM_DX_PUBLISH_SOURCE_REGION) != 0;

    return Request->Dirty.Count != 0 && Request->UpdateId != 0 && Request->UpdateId == Dx->PublishedUpdateId &&
           Request->Window == Dx->Window && !(Request->Flags & DWM_DX_PUBLISH_LAYER) && Request->Flags == Dx->Flags &&
           Request->Rotation == Dx->Rotation && Request->ColorSpace == Dx->ColorSpace &&
           RtlEqualMemory(&Request->Info, &Dx->Info, sizeof(Dx->Info)) &&
           (Region ? Request->SourceX : 0) == Dx->SourceX && (Region ? Request->SourceY : 0) == Dx->SourceY &&
           (Region ? Request->SourceWidth : Request->Info.Width) == Dx->SourceWidth &&
           (Region ? Request->SourceHeight : Request->Info.Height) == Dx->SourceHeight;
}

static
VOID
W32kAddDxDirty(
    _Inout_ PW32K_DX_SURFACE Dx,
    _In_ const DWM_DX_DIRTY *Dirty)
{
    ULONG Index;

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Dirty->Count != 0);
    ASSERT(Dirty->Count <= ARRAYSIZE(Dirty->Rects));

    for (Index = 0; Index < Dirty->Count; Index++)
    {
        if (Dx->AcceptedUpdateId != 0)
            DwmDxDirtyAdd(&Dx->Dirty, &Dirty->Rects[Index]);
        if (Dx->FrameUpdateId != 0)
            DwmDxDirtyAdd(&Dx->FrameDirty, &Dirty->Rects[Index]);
    }
    ASSERT(Dx->Dirty.Count <= ARRAYSIZE(Dx->Dirty.Rects));
    ASSERT(Dx->FrameDirty.Count <= ARRAYSIZE(Dx->FrameDirty.Rects));
}

static
VOID
W32kAcceptDxFrame(
    _Inout_ PW32K_DX_SURFACE Dx,
    _In_ ULONGLONG UpdateId)
{
    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(UpdateId != 0);

    if (Dx->FrameUpdateId != UpdateId)
        return;
    ASSERT(Dx->AcceptedUpdateId <= UpdateId);
    Dx->Dirty = Dx->FrameDirty;
    Dx->AcceptedUpdateId = UpdateId;
}

static
VOID
W32kFillFrameDxDirty(
    _Inout_ PW32K_DX_SURFACE Dx,
    _Inout_ PDWM_WIN Out)
{
    RECTL Layer;
    RECTL Moved;
    ULONG Index;

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Dx->PublishedUpdateId != 0);
    ASSERT(Out->DxUpdateId == Dx->PublishedUpdateId);
    ASSERT(Out->DxDirty.Count == 0);

    if (Dx->FrameUpdateId != Dx->PublishedUpdateId)
    {
        Dx->FrameUpdateId = Dx->PublishedUpdateId;
        Dx->FrameDirty.Count = 0;
    }
    /* TODO: map the rectangles of a rotated or scaled layer; the whole layer is refreshed */
    if (Dx->AcceptedUpdateId == 0 || Dx->Rotation > DWM_DX_ROTATION_IDENTITY ||
        Out->DxDrawWidth != Out->DxSourceWidth || Out->DxDrawHeight != Out->DxSourceHeight)
    {
        return;
    }
    ASSERT(Dx->AcceptedUpdateId <= Dx->PublishedUpdateId);
    ASSERT(Dx->Dirty.Count <= ARRAYSIZE(Dx->Dirty.Rects));
    Layer.left = 0;
    Layer.top = 0;
    Layer.right = (LONG)Out->DxDrawWidth;
    Layer.bottom = (LONG)Out->DxDrawHeight;
    for (Index = 0; Index < Dx->Dirty.Count; Index++)
    {
        Moved = Dx->Dirty.Rects[Index];
        Moved.left -= (LONG)Out->DxSourceX;
        Moved.top -= (LONG)Out->DxSourceY;
        Moved.right -= (LONG)Out->DxSourceX;
        Moved.bottom -= (LONG)Out->DxSourceY;
        if (W32kIntersectRectl(&Out->DxDirty.Rects[Out->DxDirty.Count], &Moved, &Layer))
            Out->DxDirty.Count++;
    }
    Out->DxPreviousUpdateId = Dx->AcceptedUpdateId;
}

static
VOID
W32kWakeDxSurface(
    _Inout_ PW32K_COMPOSE_SESSION State,
    _Inout_ PW32K_REDIRECTION Redirection)
{
    ASSERT(W32kIsUserLockedExclusive());

    Redirection->WholeDamaged = TRUE;
    W32kLockDamage(State);
    W32kAddDamageLocked(State, NULL, FALSE);
    W32kUnlockDamage(State);
}

/* A new frame changes the pixels of the client area, and nothing of the window around them */
static
VOID
W32kWakeDxLayer(
    _Inout_ PW32K_COMPOSE_SESSION State,
    _Inout_ PW32K_REDIRECTION Redirection)
{
    ASSERT(W32kIsUserLockedExclusive());

    Redirection->LayerDamaged = TRUE;
    W32kLockDamage(State);
    W32kAddDamageLocked(State, NULL, FALSE);
    W32kUnlockDamage(State);
}

static
VOID
W32kCompleteDxPublication(
    _Inout_ PW32K_COMPOSE_SESSION State,
    _Inout_ PW32K_DX_PUBLICATION Publication)
{
    PW32K_REDIRECTION Redirection;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Publication->SurfaceId < DWM_MAX_SURFACES);
    ASSERT(Publication->ReadyEvent != NULL);
    ASSERT(State->PublicationCount != 0);

    Redirection = State->Surfaces[Publication->SurfaceId];
    if (Redirection != NULL && Redirection->Dx.Publication == Publication)
    {
        ASSERT(!Publication->Retired);
        ASSERT(Redirection->Dx.Generation == Publication->Generation);
        ASSERT(Redirection->Dx.PublishedUpdateId == Publication->UpdateId);
        Redirection->Dx.Publication = NULL;
        if (Publication->UpdateId > Redirection->Dx.ConsumedUpdateId)
            Redirection->Dx.ConsumedUpdateId = Publication->UpdateId;
    }
    if (Redirection != NULL && Redirection->Motion.Frame.Publication == Publication)
        Redirection->Motion.Frame.Publication = NULL;
    KeSetEvent(Publication->ReadyEvent, IO_NO_INCREMENT, FALSE);
    ObDereferenceObject(Publication->ReadyEvent);
    RemoveEntryList(&Publication->Link);
    State->PublicationCount--;
    ExFreePoolWithTag(Publication, W32K_TAG_COMPOSE);
}

static
PW32K_DX_PUBLICATION
W32kFindDxPublication(
    _In_ PW32K_COMPOSE_SESSION State,
    _In_ const DWM_DX_SURFACE_EXCHANGE *Request)
{
    PW32K_DX_PUBLICATION Publication;
    PLIST_ENTRY Entry;

    ASSERT(W32kIsUserLocked());

    for (Entry = State->Publications.Flink; Entry != &State->Publications; Entry = Entry->Flink)
    {
        Publication = CONTAINING_RECORD(Entry, W32K_DX_PUBLICATION, Link);
        if (Publication->SurfaceId == Request->SurfaceId && Publication->Generation == Request->Generation &&
            Publication->UpdateId == Request->UpdateId)
        {
            return Publication;
        }
    }
    return NULL;
}

static
VOID
W32kReplaceDxSurface(
    _Inout_ PW32K_COMPOSE_SESSION State,
    _Inout_ PW32K_REDIRECTION Redirection,
    _In_ BOOLEAN Wake)
{
    PW32K_DX_SURFACE Dx = &Redirection->Dx;
    PW32K_DX_PUBLICATION Publication = Dx->Publication;
    BOOLEAN Shown = Dx->PublishedUpdateId != 0;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());

    if (Publication != NULL)
    {
        ASSERT(Publication->Retained);
        Dx->Publication = NULL;
        if (Publication != Redirection->Motion.Frame.Publication && (!Publication->Delivered || Publication->Idle))
            W32kCompleteDxPublication(State, Publication);
    }
    if (Dx->ReadyEvent != NULL)
    {
        if (Dx->Info.Version == DWM_DX_SURFACE_INFO_VERSION)
            KeSetEvent(Dx->ReadyEvent, IO_NO_INCREMENT, FALSE);
        ObDereferenceObject(Dx->ReadyEvent);
    }
    RtlZeroMemory(Dx, sizeof(*Dx));
    if (Shown && Wake)
        W32kWakeDxSurface(State, Redirection);
}

/* The animation of a minimized window shows the frame it started with, whatever the program publishes meanwhile */
VOID
W32kKeepMotionFrame(
    _Inout_ PW32K_REDIRECTION Redirection)
{
    PW32K_DX_SURFACE Frame = &Redirection->Motion.Frame;

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(W32kIsMinimizing(Redirection));
    ASSERT(Frame->GlobalShare == 0);
    ASSERT(Frame->Publication == NULL);

    if (!W32kHasDxContent(Redirection) || W32kIsFrameMerged(&Redirection->Dx))
        return;
    *Frame = Redirection->Dx;
    Frame->ReadyEvent = NULL;
    Frame->DirectWriter = NULL;
}

VOID
W32kReleaseMotionFrame(
    _Inout_ PW32K_COMPOSE_SESSION State,
    _Inout_ PW32K_REDIRECTION Redirection)
{
    PW32K_DX_PUBLICATION Publication = Redirection->Motion.Frame.Publication;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());

    RtlZeroMemory(&Redirection->Motion.Frame, sizeof(Redirection->Motion.Frame));
    if (Publication == NULL || Publication == Redirection->Dx.Publication)
        return;
    ASSERT(!Publication->Retired);
    if (!Publication->Delivered || Publication->Idle)
        W32kCompleteDxPublication(State, Publication);
}

VOID
W32kFreeDxSurface(
    _Inout_ PW32K_COMPOSE_SESSION State,
    _Inout_ PW32K_REDIRECTION Redirection)
{
    PW32K_DX_PUBLICATION Publication;
    PLIST_ENTRY Entry;
    PLIST_ENTRY Next;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Redirection->SurfaceId < DWM_MAX_SURFACES);
    ASSERT(State->Surfaces[Redirection->SurfaceId] == Redirection);

    if (Redirection->Dx.Window != 0 && Redirection->Dx.Window == State->Flip.Window)
        W32kFlipEvent(State);
    if (Redirection->Dx.DirectPresents != 0)
        W32kSetDirectPresents(Redirection, 0);
    W32kReleaseMotionFrame(State, Redirection);
    Redirection->Dx.Publication = NULL;
    for (Entry = State->Publications.Flink; Entry != &State->Publications; Entry = Next)
    {
        Next = Entry->Flink;
        Publication = CONTAINING_RECORD(Entry, W32K_DX_PUBLICATION, Link);
        if (Publication->SurfaceId != Redirection->SurfaceId || Publication->Retired)
            continue;
        if (Publication->Delivered)
            Publication->Retired = TRUE;
        else
            W32kCompleteDxPublication(State, Publication);
    }
    W32kReplaceDxSurface(State, Redirection, TRUE);
    ASSERT(Redirection->Dx.GlobalShare == 0);
    ASSERT(Redirection->Dx.ReadyEvent == NULL);
}

/* The compositor reads no frame any more. TRUE when the last frame of a flip chain stays for the next compositor */
BOOLEAN
W32kParkDxSurface(
    _Inout_ PW32K_COMPOSE_SESSION State,
    _Inout_ PW32K_REDIRECTION Redirection)
{
    PW32K_DX_SURFACE Dx = &Redirection->Dx;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());

    if (!(Dx->Flags & DWM_DX_PUBLISH_FLIP) || Dx->Publication == NULL)
    {
        W32kFreeDxSurface(State, Redirection);
        return FALSE;
    }
    ASSERT(Dx->Publication->Retained);
    ASSERT(!Dx->Publication->Retired);
    ASSERT(Dx->DirectPresents == 0);
    Dx->Publication->Delivered = FALSE;
    Dx->Publication->Idle = FALSE;
    Dx->ConsumedUpdateId = 0;
    W32kForgetDxDirty(Dx);
    return TRUE;
}

/* Without RetiredOnly the compositor goes, and only the frames that wait for the next one stay */
VOID
W32kDrainDxPublications(
    _Inout_ PW32K_COMPOSE_SESSION State,
    _In_ BOOLEAN RetiredOnly)
{
    PW32K_DX_PUBLICATION Publication;
    PW32K_REDIRECTION Redirection;
    PLIST_ENTRY Entry;
    PLIST_ENTRY Next;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());

    for (Entry = State->Publications.Flink; Entry != &State->Publications; Entry = Next)
    {
        Next = Entry->Flink;
        Publication = CONTAINING_RECORD(Entry, W32K_DX_PUBLICATION, Link);
        Redirection = State->Surfaces[Publication->SurfaceId];
        if (!RetiredOnly && Redirection != NULL && Redirection->Dx.Publication == Publication)
        {
            ASSERT(!Publication->Delivered);
            continue;
        }
        /* The display can still show a retired scanout surface until the compositor reports it idle */
        if (!RetiredOnly || (Publication->Retired && (!Publication->Scanout || Publication->Idle)))
            W32kCompleteDxPublication(State, Publication);
    }
}

BOOLEAN
W32kHasDxContent(
    _In_ PW32K_REDIRECTION Redirection)
{
    ASSERT(W32kIsUserLocked());
    return Redirection->Dx.GlobalShare != 0 && Redirection->Dx.PublishedUpdateId != 0;
}

BOOLEAN
W32kIsFrameMerged(
    _In_ const W32K_DX_SURFACE *Dx)
{
    ASSERT(Dx->MergedUpdateId <= Dx->PublishedUpdateId);
    return Dx->PublishedUpdateId != 0 && Dx->MergedUpdateId == Dx->PublishedUpdateId;
}

/* The property tells the producer to ask for its next present; NULL reads as none */
VOID
W32kSetDirectPresents(
    _Inout_ PW32K_REDIRECTION Redirection,
    _In_ LONG Presents)
{
    PW32K_WINDOW Window = Redirection->Window;
    HANDLE Mark = Presents != 0 ? (HANDLE)(ULONG_PTR)1 : NULL;

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Presents >= 0);

    if (W32kGetPropertyByName(Window, DWM_PROP_DIRECT_PRESENT) != Mark &&
        !W32kSetPropertyByName(Window, DWM_PROP_DIRECT_PRESENT, Mark))
    {
        Presents = 0;
    }
    InterlockedExchange(&Redirection->Dx.DirectPresents, Presents);
    Redirection->Dx.DirectWriter = NULL;
}

/* The window leaves the bitmap that its frames and those of its children were merged into: they are layers of their own
 * again */
VOID
W32kForgetMergedFrames(
    _Inout_ PW32K_COMPOSE_SESSION State,
    _In_ PW32K_WINDOW Window)
{
    PW32K_REDIRECTION Frame;
    PW32K_WINDOW Current;
    PLIST_ENTRY Entry;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());

    for (Entry = State->Redirections.Flink; Entry != &State->Redirections; Entry = Entry->Flink)
    {
        Frame = CONTAINING_RECORD(Entry, W32K_REDIRECTION, Link);
        if (Frame->Dx.MergedUpdateId == 0)
            continue;
        for (Current = Frame->Window; Current != NULL && Current != Window; Current = Current->Parent)
            ;
        if (Current == NULL)
            continue;
        W32kSetDirectPresents(Frame, 0);
        W32kForgetDxDirty(&Frame->Dx);
        Frame->Dx.DirectLinger = 0;
        Frame->Dx.MergedUpdateId = 0;
        W32kWakeDxSurface(State, Frame);
    }
}

/* An unaware program renders and places its frames in logical pixels */
static
LONG
W32kDxToDisplay(
    _In_ LONG Value,
    _In_ ULONG Dpi)
{
    return Dpi != 0 ? W32kDpiToPhysical(Value, Dpi) : Value;
}

/* Where the frame lies in its top-level window, before anything clips it */
VOID
W32kDxDrawnArea(
    _In_ PW32K_REDIRECTION Redirection,
    _In_ PW32K_WINDOW TopLevel,
    _Out_ PRECTL Area)
{
    const W32K_DX_SURFACE *Dx = &Redirection->Dx;
    PW32K_WINDOW Source = Redirection->Window;
    ULONG Dpi = W32kWindowVirtualDpi(TopLevel);
    BOOLEAN Native = (Dx->Flags & DWM_DX_PUBLISH_LAYER) || Dx->Info.Version == DWM_DX_SURFACE_INFO_VERSION;

    ASSERT(W32kIsUserLocked());
    ASSERT(W32kHasDxContent(Redirection));

    Area->left = Source->ClientRect.left - TopLevel->WindowRect.left;
    Area->top = Source->ClientRect.top - TopLevel->WindowRect.top;
    if (Dx->Flags & DWM_DX_PUBLISH_LAYER)
    {
        Area->left += W32kDxToDisplay(Dx->LayerX, Dpi);
        Area->top += W32kDxToDisplay(Dx->LayerY, Dpi);
    }
    if (Native)
    {
        Area->right = Area->left + W32kDxToDisplay((LONG)Dx->Info.Width, Dpi);
        Area->bottom = Area->top + W32kDxToDisplay((LONG)Dx->Info.Height, Dpi);
    }
    else if (Dx->Flags & DWM_DX_PUBLISH_FLIP)
    {
        /* The frame of a flip chain follows its window until the next one */
        Area->right = Area->left + (Source->ClientRect.right - Source->ClientRect.left);
        Area->bottom = Area->top + (Source->ClientRect.bottom - Source->ClientRect.top);
    }
    else
    {
        Area->right = Area->left + Dx->DrawWidth;
        Area->bottom = Area->top + Dx->DrawHeight;
    }
}

static
VOID
W32kExportDxSurface(
    _Inout_ PW32K_DX_SURFACE Dx,
    _In_ BOOLEAN Merged,
    _Inout_ PDWM_WIN Out)
{
    ASSERT(W32kIsUserLockedExclusive());

    Out->DxGlobalShare = Dx->GlobalShare;
    Out->DxGeneration = Dx->Generation;
    Out->DxAdapterLuid = Dx->AdapterLuid;
    Out->DxUpdateId = Merged ? 0 : Dx->PublishedUpdateId;
    Out->DxWidth = Dx->Info.Width;
    Out->DxHeight = Dx->Info.Height;
    Out->DxPitch = Dx->Info.Pitch;
    Out->DxFormat = Dx->Info.Format;
    Out->DxSourceX = Dx->SourceX;
    Out->DxSourceY = Dx->SourceY;
    Out->DxSourceWidth = Dx->SourceWidth;
    Out->DxSourceHeight = Dx->SourceHeight;
    Out->DxRotation = Dx->Rotation;
    Out->DxColorSpace = Dx->ColorSpace;
    if (Dx->Flags & DWM_DX_PUBLISH_PREMULTIPLIED)
        Out->LayerFlags |= DWM_WINDOW_DX_PREMULTIPLIED_ALPHA;
    if (Dx->Flags & DWM_DX_PUBLISH_RETAINED)
        Out->LayerFlags |= DWM_WINDOW_DX_RETAINED;
    if (Dx->Flags & DWM_DX_PUBLISH_SCANOUT)
        Out->LayerFlags |= DWM_WINDOW_DX_SCANOUT;
    if (Dx->Flags & DWM_DX_PUBLISH_FLIP)
        Out->LayerFlags |= DWM_WINDOW_DX_FLIP;
    if (Dx->Flags & DWM_DX_PUBLISH_UNSCALED)
        Out->LayerFlags |= DWM_WINDOW_DX_UNSCALED;
    if (Dx->Publication != NULL && !Merged)
    {
        ASSERT(Dx->Publication->UpdateId == Dx->PublishedUpdateId);
        Dx->Publication->Delivered = TRUE;
        Dx->Publication->Idle = FALSE;
    }
}

static
VOID
W32kFillMotionFrameDx(
    _Inout_ PW32K_REDIRECTION Redirection,
    _Inout_ PDWM_WIN Out)
{
    PW32K_MOTION Motion = &Redirection->Motion;
    PW32K_DX_SURFACE Dx = &Motion->Frame;
    RECTL Backing;
    RECTL Client;
    RECTL Layer;
    RECTL Clip;
    ULONG Dpi;

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(W32kIsMinimizing(Redirection));

    if (Dx->GlobalShare == 0)
        return;
    Dpi = W32kWindowVirtualDpi(W32kRedirectionTopLevel(Redirection->Window));
    Client.left = Motion->ClientRect.left - Motion->WindowRect.left;
    Client.top = Motion->ClientRect.top - Motion->WindowRect.top;
    Client.right = Motion->ClientRect.right - Motion->WindowRect.left;
    Client.bottom = Motion->ClientRect.bottom - Motion->WindowRect.top;
    Backing.left = 0;
    Backing.top = 0;
    Backing.right = Out->cx;
    Backing.bottom = Out->cy;
    (VOID)W32kIntersectRectl(&Clip, &Client, &Backing);
    Out->DxClip = Clip;
    Out->DxClientX = Client.left;
    Out->DxClientY = Client.top;
    Out->DxDrawWidth = (ULONG)(Client.right - Client.left);
    Out->DxDrawHeight = (ULONG)(Client.bottom - Client.top);
    if (Dx->Flags & DWM_DX_PUBLISH_LAYER)
    {
        Out->DxClientX += W32kDxToDisplay(Dx->LayerX, Dpi);
        Out->DxClientY += W32kDxToDisplay(Dx->LayerY, Dpi);
        Layer = Dx->LayerClip;
        if (Dpi != 0)
            W32kDpiRectToPhysical((PRECT)&Layer, Dpi);
        Layer.left += Client.left;
        Layer.top += Client.top;
        Layer.right += Client.left;
        Layer.bottom += Client.top;
        (VOID)W32kIntersectRectl(&Out->DxClip, &Clip, &Layer);
    }
    if ((Dx->Flags & DWM_DX_PUBLISH_LAYER) || Dx->Info.Version == DWM_DX_SURFACE_INFO_VERSION)
    {
        Out->DxDrawWidth = (ULONG)W32kDxToDisplay((LONG)Dx->Info.Width, Dpi);
        Out->DxDrawHeight = (ULONG)W32kDxToDisplay((LONG)Dx->Info.Height, Dpi);
    }
    else if (!(Dx->Flags & DWM_DX_PUBLISH_FLIP))
    {
        Out->DxDrawWidth = (ULONG)Dx->DrawWidth;
        Out->DxDrawHeight = (ULONG)Dx->DrawHeight;
    }
    W32kExportDxSurface(Dx, FALSE, Out);
}

VOID
W32kFillFrameDx(
    _Inout_ PW32K_COMPOSE_SESSION State,
    _Inout_ PW32K_REDIRECTION Redirection,
    _Inout_ PDWM_WIN Out)
{
    PW32K_WINDOW Source = Redirection->Window;
    PW32K_WINDOW TopLevel = W32kHasLayer(Source) ? Source : W32kRedirectionTopLevel(Source);
    PW32K_DX_SURFACE Dx = &Redirection->Dx;
    BOOLEAN Merged = W32kIsFrameMerged(Dx);
    PW32K_WINDOW Window;
    ULONG Dpi;
    RECTL Backing;
    RECTL Parent;
    RECTL Client;
    RECTL Clip;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());

    if (W32kIsMinimizing(Redirection))
    {
        W32kFillMotionFrameDx(Redirection, Out);
        return;
    }
    if (!W32kHasDxContent(Redirection))
        return;
    ASSERT(TopLevel != NULL);
    Dpi = W32kWindowVirtualDpi(TopLevel);
    ASSERT(Redirection->Child == (Source != TopLevel) || Redirection->Surface != NULL);
    ASSERT((HWND)(ULONG_PTR)Dx->Window == W32kWindowHandle(Source));

    Client.left = Source->ClientRect.left - TopLevel->WindowRect.left;
    Client.top = Source->ClientRect.top - TopLevel->WindowRect.top;
    Client.right = Client.left + (Source->ClientRect.right - Source->ClientRect.left);
    Client.bottom = Client.top + (Source->ClientRect.bottom - Source->ClientRect.top);
    Backing.left = 0;
    Backing.top = 0;
    Backing.right = Out->cx;
    Backing.bottom = Out->cy;
    W32kDxDrawnArea(Redirection, TopLevel, &Clip);
    Out->DxClientX = Clip.left;
    Out->DxClientY = Clip.top;
    Out->DxDrawWidth = (ULONG)(Clip.right - Clip.left);
    Out->DxDrawHeight = (ULONG)(Clip.bottom - Clip.top);
    (VOID)W32kIntersectRectl(&Out->DxClip, &Client, &Backing);
    for (Window = Source; Window != TopLevel; Window = Window->Parent)
    {
        if (!(Window->Style & WS_VISIBLE))
            RtlZeroMemory(&Out->DxClip, sizeof(Out->DxClip));
        Parent.left = Window->Parent->ClientRect.left - TopLevel->WindowRect.left;
        Parent.top = Window->Parent->ClientRect.top - TopLevel->WindowRect.top;
        Parent.right = Window->Parent->ClientRect.right - TopLevel->WindowRect.left;
        Parent.bottom = Window->Parent->ClientRect.bottom - TopLevel->WindowRect.top;
        Backing = Out->DxClip;
        (VOID)W32kIntersectRectl(&Out->DxClip, &Backing, &Parent);
    }
    if (Dx->Flags & DWM_DX_PUBLISH_LAYER)
    {
        Clip = Dx->LayerClip;
        if (Dpi != 0)
            W32kDpiRectToPhysical((PRECT)&Clip, Dpi);
        Clip.left += Client.left;
        Clip.top += Client.top;
        Clip.right += Client.left;
        Clip.bottom += Client.top;
        Backing = Out->DxClip;
        (VOID)W32kIntersectRectl(&Out->DxClip, &Backing, &Clip);
    }

    W32kExportDxSurface(Dx, Merged, Out);
    if (!Merged)
        W32kFillFrameDxDirty(Dx, Out);
    /* TODO: the changed pixels of a frame that the compositor stretches; the whole frame counts as changed */
    if (Dpi != 0)
    {
        Out->DxPreviousUpdateId = 0;
        Out->DxDirty.Count = 0;
    }
}

static
BOOLEAN
W32kIsValidDxLayer(
    _In_ const DWM_DX_SURFACE_EXCHANGE *Request)
{
    const LONG Limit = W32K_DX_LAYER_COORDINATE_LIMIT;

    return Request->Info.Width <= W32K_DX_LAYER_DIMENSION_LIMIT &&
           Request->Info.Height <= W32K_DX_LAYER_DIMENSION_LIMIT && Request->LayerOffsetX >= -Limit &&
           Request->LayerOffsetX <= Limit && Request->LayerOffsetY >= -Limit && Request->LayerOffsetY <= Limit &&
           Request->LayerClip.left >= -Limit && Request->LayerClip.right <= Limit &&
           Request->LayerClip.top >= -Limit && Request->LayerClip.bottom <= Limit &&
           Request->LayerClip.left <= Request->LayerClip.right && Request->LayerClip.top <= Request->LayerClip.bottom;
}

static
BOOLEAN
W32kIsValidDxPublication(
    _In_ const DWM_DX_SURFACE_EXCHANGE *Request)
{
    const DWM_DX_SHARED_SURFACE_INFO *Info = &Request->Info;
    ULONG Flags = Request->Flags;

    if (Info->Version != DWM_DX_SURFACE_INFO_VERSION_GPU || Info->Pitch != 0 || (Flags & ~W32K_DX_PUBLISH_FLAGS))
        return FALSE;
    if ((Flags & DWM_DX_PUBLISH_LAYER) && !W32kIsValidDxLayer(Request))
        return FALSE;
    if ((Flags & DWM_DX_PUBLISH_SCANOUT) && !(Flags & DWM_DX_PUBLISH_RETAINED))
        return FALSE;
    if ((Flags & DWM_DX_PUBLISH_FLIP) && (!(Flags & DWM_DX_PUBLISH_RETAINED) || (Flags & DWM_DX_PUBLISH_LAYER)))
        return FALSE;
    if (Request->Rotation > DWM_DX_ROTATION_270 ||
        (Request->ColorSpace != 0 && !DwmDxColorSpaceSupported(Info->Format, Request->ColorSpace)))
    {
        return FALSE;
    }
    if ((Request->Rotation > DWM_DX_ROTATION_IDENTITY || Request->ColorSpace != 0 || (Flags & DWM_DX_PUBLISH_UNSCALED)) &&
        (Flags & (DWM_DX_PUBLISH_LAYER | DWM_DX_PUBLISH_SCANOUT)))
    {
        return FALSE;
    }
    if (Flags & DWM_DX_PUBLISH_SOURCE_REGION)
    {
        if (Flags & (DWM_DX_PUBLISH_LAYER | DWM_DX_PUBLISH_SCANOUT))
            return FALSE;
        if (Request->SourceWidth == 0 || Request->SourceHeight == 0 || Request->SourceX >= Info->Width ||
            Request->SourceY >= Info->Height || Request->SourceWidth > Info->Width - Request->SourceX ||
            Request->SourceHeight > Info->Height - Request->SourceY)
        {
            return FALSE;
        }
    }
    switch (Info->Format)
    {
        case DWM_DX_FORMAT_B8G8R8A8_UNORM:
        case DWM_DX_FORMAT_R8G8B8A8_UNORM:
        case DWM_DX_FORMAT_R10G10B10A2_UNORM:
        case DWM_DX_FORMAT_R16G16B16A16_FLOAT:
            break;
        default:
            return FALSE;
    }
    return W32kIsValidDxDirty(Request) && Request->UpdateRect.left == 0 && Request->UpdateRect.top == 0 &&
           (ULONG)Request->UpdateRect.right == Info->Width && (ULONG)Request->UpdateRect.bottom == Info->Height;
}

static
BOOLEAN
W32kIsValidDxRegistration(
    _In_ const DWM_DX_SURFACE_EXCHANGE *Request)
{
    const DWM_DX_SHARED_SURFACE_INFO *Info = &Request->Info;

    return Info->Version == DWM_DX_SURFACE_INFO_VERSION && Info->Format == DWM_DX_FORMAT_B8G8R8A8_UNORM &&
           Info->Width <= MAXULONG / sizeof(ULONG) && Info->Pitch >= Info->Width * sizeof(ULONG) &&
           Info->Height <= MAXULONG / Info->Pitch;
}

static
NTSTATUS
W32kCaptureDxSurface(
    _In_ const DWM_DX_SURFACE_EXCHANGE *Request,
    _Out_ PKEVENT *ReadyEvent,
    _Out_ PW32K_DX_PUBLICATION *Publication)
{
    BOOLEAN Publish = Request->Action == DWM_DX_SURFACE_PUBLISH;
    NTSTATUS Status;

    PAGED_CODE();
    ASSERT(!W32kIsUserLocked());

    *ReadyEvent = NULL;
    *Publication = NULL;
    if (Request->GlobalShare == 0 || Request->ReadyEvent == 0 || Request->ReadyEvent > (ULONGLONG)MAXULONG_PTR ||
        Request->Info.Magic != DWM_DX_SURFACE_INFO_MAGIC || Request->Info.Width == 0 || Request->Info.Height == 0 ||
        Request->Info.Width > MAXLONG || Request->Info.Height > MAXLONG)
    {
        return STATUS_INVALID_PARAMETER;
    }
    if (Publish ? !W32kIsValidDxPublication(Request) : !W32kIsValidDxRegistration(Request))
        return STATUS_INVALID_PARAMETER;

    Status = ObReferenceObjectByHandle((HANDLE)(ULONG_PTR)Request->ReadyEvent, EVENT_MODIFY_STATE, *ExEventObjectType,
                                       UserMode, (PVOID *)ReadyEvent, NULL);
    if (!NT_SUCCESS(Status))
    {
        *ReadyEvent = NULL;
        return Status;
    }
    if (!Publish)
        return STATUS_SUCCESS;

    if ((*ReadyEvent)->Header.Type != (UCHAR)NotificationEvent)
        Status = STATUS_INVALID_PARAMETER;
    else
        Status = W32kValidateDxShareOwner(&Request->AdapterLuid, Request->GlobalShare);
    if (NT_SUCCESS(Status))
    {
        *Publication = ExAllocatePoolZero(PagedPool, sizeof(**Publication), W32K_TAG_COMPOSE);
        if (*Publication == NULL)
            Status = STATUS_INSUFFICIENT_RESOURCES;
    }
    if (!NT_SUCCESS(Status))
    {
        ObDereferenceObject(*ReadyEvent);
        *ReadyEvent = NULL;
    }
    return Status;
}

static
NTSTATUS
W32kWriteDxExchange(
    _Out_ PVOID User,
    _In_ const DWM_DX_SURFACE_EXCHANGE *Request,
    _In_ ULONG NtHandle)
{
    DWM_DX_SURFACE_EXCHANGE Output = *Request;
    NTSTATUS Status = STATUS_SUCCESS;

    if (NtHandle != 0)
    {
        Output.GlobalShare = NtHandle;
        Output.Flags |= DWM_DX_PUBLISH_NT_HANDLE;
    }
    _SEH2_TRY
    {
        ProbeForWrite(User, sizeof(*Request), sizeof(ULONG));
        *(volatile DWM_DX_SURFACE_EXCHANGE *)User = Output;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    return Status;
}

static
BOOLEAN
W32kMayPresentToWindow(
    _In_ PW32K_WINDOW Window,
    _In_ ULONG Flags)
{
    PW32K_THREAD Presenter = W32kGetCurrentThread();

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Window->Thread != NULL);

    if (Window->Thread->Process->Process == PsGetCurrentProcess())
        return TRUE;
    if (Presenter == NULL || Window->Thread->Desktop != Presenter->Desktop)
        return FALSE;
    return !(Flags & DWM_DX_PUBLISH_FLIP) || !W32kIsLowerIntegrity(Presenter, Window->Thread);
}

static
NTSTATUS
W32kDxProducerWindow(
    _In_ const DWM_DX_SURFACE_EXCHANGE *Request,
    _Out_ PW32K_WINDOW *Source,
    _Out_ PW32K_WINDOW *TopLevel)
{
    PW32K_WINDOW Window;

    ASSERT(W32kIsUserLockedExclusive());

    *Source = NULL;
    *TopLevel = NULL;
    if (Request->Window == 0 || Request->Window > (ULONGLONG)MAXULONG_PTR)
        return STATUS_INVALID_HANDLE;
    Window = W32kValidateWindow((HWND)(ULONG_PTR)Request->Window);
    if (Window == NULL)
        return Request->Action == DWM_DX_SURFACE_UNREGISTER ? STATUS_NOT_FOUND : STATUS_ACCESS_DENIED;
    if (Window->Flags & W32K_WINDOW_DESKTOP)
        return STATUS_NOT_FOUND;
    if (Window->Thread == NULL)
        return STATUS_ACCESS_DENIED;
    if (Request->Action == DWM_DX_SURFACE_PUBLISH || Request->Action == DWM_DX_SURFACE_RESERVE)
    {
        if (!W32kMayPresentToWindow(Window, Request->Flags))
            return STATUS_ACCESS_DENIED;
    }
    else if (Window->Thread->Process->Process != PsGetCurrentProcess() && Request->Action != DWM_DX_SURFACE_UNREGISTER)
    {
        return STATUS_ACCESS_DENIED;
    }
    *TopLevel = W32kRedirectionTopLevel(Window);
    if (*TopLevel == NULL || !W32kIsComposableTopLevel(*TopLevel))
    {
        *TopLevel = NULL;
        return STATUS_NOT_FOUND;
    }
    *Source = Window;
    return STATUS_SUCCESS;
}

static
VOID
W32kDxClientSize(
    _In_ PW32K_WINDOW Source,
    _Out_ PLONG Width,
    _Out_ PLONG Height)
{
    ULONG Dpi = W32kWindowVirtualDpi(Source);
    RECT Client = Source->ClientRect;

    if (Dpi != 0)
        W32kDpiRectToLogical(&Client, Dpi);
    *Width = Client.right - Client.left;
    *Height = Client.bottom - Client.top;
}

BOOLEAN
W32kIsDxClientPlaced(
    _In_ PW32K_WINDOW Source,
    _In_ const W32K_DX_SURFACE *Dx)
{
    LONG Width;
    LONG Height;

    W32kDxClientSize(Source, &Width, &Height);
    return Width > 0 && Height > 0 && (ULONG)Width == Dx->Info.Width && (ULONG)Height == Dx->Info.Height;
}

static
BOOLEAN
W32kIsSameDxResource(
    _In_ const W32K_DX_SURFACE *Dx,
    _In_ const DWM_DX_SURFACE_EXCHANGE *Request)
{
    return Dx->GlobalShare != 0 && Dx->GlobalShare == Request->GlobalShare && Dx->Window == Request->Window &&
           RtlEqualMemory(&Dx->AdapterLuid, &Request->AdapterLuid, sizeof(LUID));
}

static
NTSTATUS
W32kDxRegister(
    _Inout_ PW32K_COMPOSE_SESSION State,
    _Out_ PVOID User,
    _Inout_ PDWM_DX_SURFACE_EXCHANGE Request,
    _In_ PW32K_WINDOW Source,
    _Inout_ PW32K_REDIRECTION Redirection,
    _Inout_ PKEVENT *ReadyEvent)
{
    PW32K_DX_SURFACE Dx = &Redirection->Dx;
    LONG Width;
    LONG Height;
    NTSTATUS Status;

    PAGED_CODE();
    W32kDxClientSize(Source, &Width, &Height);
    ASSERT(*ReadyEvent != NULL);

    if (Width <= 0 || Height <= 0 || Request->Info.Width != (ULONG)Width || Request->Info.Height != (ULONG)Height)
        return STATUS_INVALID_PARAMETER;
    if (Dx->IssuedUpdateId > Dx->ConsumedUpdateId)
        return STATUS_DEVICE_BUSY;

    Request->SurfaceId = Redirection->SurfaceId;
    Request->Generation = W32kNextRedirectionGeneration(State);
    Request->UpdateId = 0;
    Status = W32kWriteDxExchange(User, Request, 0);
    if (!NT_SUCCESS(Status))
        return Status;

    W32kReplaceDxSurface(State, Redirection, TRUE);
    Dx->Window = Request->Window;
    Dx->Producer = PsGetCurrentProcess();
    Dx->AdapterLuid = Request->AdapterLuid;
    Dx->GlobalShare = Request->GlobalShare;
    Dx->Generation = Request->Generation;
    Dx->Info = Request->Info;
    Dx->SourceWidth = Request->Info.Width;
    Dx->SourceHeight = Request->Info.Height;
    Dx->ReadyEvent = *ReadyEvent;
    *ReadyEvent = NULL;
    return STATUS_SUCCESS;
}

static
NTSTATUS
W32kDxPublish(
    _Inout_ PW32K_COMPOSE_SESSION State,
    _Out_ PVOID User,
    _Inout_ PDWM_DX_SURFACE_EXCHANGE Request,
    _In_ ULONG NtHandle,
    _In_ const RXGK_PRIMARY_FRAME *Primary,
    _In_ PW32K_WINDOW Source,
    _Inout_ PW32K_REDIRECTION Redirection,
    _Inout_ PKEVENT *ReadyEvent,
    _Inout_ PW32K_DX_PUBLICATION *Publication)
{
    PW32K_DX_SURFACE Dx = &Redirection->Dx;
    PW32K_DX_PUBLICATION Record;
    DWM_DX_DIRTY FrameDirty;
    DWM_DX_DIRTY Dirty;
    BOOLEAN ExactDirty;
    BOOLEAN Supersede;
    ULONGLONG MergedUpdateId;
    LONG DirectPresents;
    LONG DirectLinger;
    ULONGLONG AcceptedUpdateId;
    ULONGLONG FrameUpdateId;
    ULONGLONG UpdateId;
    NTSTATUS Status;

    PAGED_CODE();
    ASSERT(*ReadyEvent != NULL);
    ASSERT(*Publication != NULL);

    if (State->PublicationCount >= W32K_DX_MAX_PUBLICATIONS)
        return STATUS_INSUFFICIENT_RESOURCES;
    Supersede = (Request->Flags & DWM_DX_PUBLISH_RETAINED) && (Dx->Flags & DWM_DX_PUBLISH_RETAINED);
    if (!Supersede && Dx->IssuedUpdateId > Dx->ConsumedUpdateId)
        return STATUS_DEVICE_BUSY;
    ExactDirty = !W32kIsFrameMerged(Dx) && W32kIsDxDirtyExact(Dx, Request);

    Request->SurfaceId = Redirection->SurfaceId;
    if (W32kIsSameDxResource(Dx, Request) && RtlEqualMemory(&Dx->Info, &Request->Info, sizeof(Dx->Info)))
        Request->Generation = Dx->Generation;
    else
        Request->Generation = W32kNextRedirectionGeneration(State);
    Request->UpdateId = State->NextDxUpdateId + 1;
    Status = W32kWriteDxExchange(User, Request, NtHandle);
    if (!NT_SUCCESS(Status))
        return Status;
    UpdateId = W32kNextDxUpdateId(State);
    ASSERT(UpdateId == Request->UpdateId);

    AcceptedUpdateId = Dx->AcceptedUpdateId;
    FrameUpdateId = Dx->FrameUpdateId;
    Dirty = Dx->Dirty;
    FrameDirty = Dx->FrameDirty;
    MergedUpdateId = Dx->MergedUpdateId;
    DirectPresents = Dx->DirectPresents;
    DirectLinger = Dx->DirectLinger;
    W32kReplaceDxSurface(State, Redirection, FALSE);
    Dx->MergedUpdateId = MergedUpdateId;
    Dx->DirectPresents = DirectPresents;
    Dx->DirectLinger = DirectLinger;
    if (ExactDirty)
    {
        Dx->AcceptedUpdateId = AcceptedUpdateId;
        Dx->FrameUpdateId = FrameUpdateId;
        Dx->Dirty = Dirty;
        Dx->FrameDirty = FrameDirty;
        W32kAddDxDirty(Dx, &Request->Dirty);
    }
    Dx->Window = Request->Window;
    Dx->Producer = PsGetCurrentProcess();
    Dx->AdapterLuid = Request->AdapterLuid;
    Dx->GlobalShare = Request->GlobalShare;
    Dx->Generation = Request->Generation;
    Dx->Flags = Request->Flags;
    Dx->Info = Request->Info;
    Dx->DrawWidth = Source->ClientRect.right - Source->ClientRect.left;
    Dx->DrawHeight = Source->ClientRect.bottom - Source->ClientRect.top;
    Dx->Rotation = Request->Rotation;
    Dx->ColorSpace = Request->ColorSpace;
    if (Request->Flags & DWM_DX_PUBLISH_SOURCE_REGION)
    {
        Dx->SourceX = Request->SourceX;
        Dx->SourceY = Request->SourceY;
        Dx->SourceWidth = Request->SourceWidth;
        Dx->SourceHeight = Request->SourceHeight;
    }
    else
    {
        Dx->SourceWidth = Request->Info.Width;
        Dx->SourceHeight = Request->Info.Height;
    }
    if (Request->Flags & DWM_DX_PUBLISH_LAYER)
    {
        Dx->LayerX = Request->LayerOffsetX;
        Dx->LayerY = Request->LayerOffsetY;
        Dx->LayerClip = Request->LayerClip;
    }
    ASSERT(Dx->SourceX < Dx->Info.Width && Dx->SourceY < Dx->Info.Height);
    ASSERT(Dx->SourceWidth <= Dx->Info.Width - Dx->SourceX);
    ASSERT(Dx->SourceHeight <= Dx->Info.Height - Dx->SourceY);

    Dx->ReadyEvent = *ReadyEvent;
    *ReadyEvent = NULL;
    KeClearEvent(Dx->ReadyEvent);
    Record = *Publication;
    *Publication = NULL;
    ObReferenceObject(Dx->ReadyEvent);
    Record->ReadyEvent = Dx->ReadyEvent;
    Record->SurfaceId = Redirection->SurfaceId;
    Record->Generation = Dx->Generation;
    Record->UpdateId = UpdateId;
    Record->Published = KeQueryInterruptTime();
    Record->Retained = (Request->Flags & DWM_DX_PUBLISH_RETAINED) != 0;
    Record->Scanout = (Request->Flags & DWM_DX_PUBLISH_SCANOUT) != 0;
    ASSERT(!Record->Scanout || Record->Retained);
    InsertTailList(&State->Publications, &Record->Link);
    State->PublicationCount++;
    Dx->Publication = Record;
    Dx->IssuedUpdateId = UpdateId;
    Dx->PublishedUpdateId = UpdateId;
    ASSERT(!W32kIsFrameMerged(Dx));
    if (!(Request->Flags & DWM_DX_PUBLISH_FLIP))
        InterlockedExchange(&State->FrameSeen, TRUE);
    if (!W32kFlipPublish(State, Source, Redirection, Request, Primary, &Status))
        W32kWakeDxLayer(State, Redirection);
    return Status;
}

static
NTSTATUS
W32kDxIssue(
    _Inout_ PW32K_COMPOSE_SESSION State,
    _Out_ PVOID User,
    _Inout_ PDWM_DX_SURFACE_EXCHANGE Request,
    _In_ ULONG NtHandle,
    _In_ PW32K_WINDOW Source,
    _Inout_ PW32K_REDIRECTION Redirection)
{
    PW32K_DX_SURFACE Dx = &Redirection->Dx;
    ULONGLONG UpdateId;
    NTSTATUS Status;

    PAGED_CODE();

    if (!W32kIsSameDxResource(Dx, Request) || Dx->Info.Version != DWM_DX_SURFACE_INFO_VERSION ||
        !W32kIsDxClientPlaced(Source, Dx))
    {
        return STATUS_INVALID_PARAMETER;
    }
    if (Dx->IssuedUpdateId > Dx->ConsumedUpdateId && Dx->PublishedUpdateId != Dx->IssuedUpdateId)
        return STATUS_DEVICE_BUSY;
    ASSERT(Dx->ReadyEvent != NULL);
    ASSERT(Dx->Publication == NULL);

    Request->SurfaceId = Redirection->SurfaceId;
    Request->Generation = Dx->Generation;
    Request->UpdateId = State->NextDxUpdateId + 1;
    Status = W32kWriteDxExchange(User, Request, NtHandle);
    if (!NT_SUCCESS(Status))
        return Status;
    UpdateId = W32kNextDxUpdateId(State);
    ASSERT(UpdateId == Request->UpdateId);
    Dx->IssuedUpdateId = UpdateId;
    KeClearEvent(Dx->ReadyEvent);
    return STATUS_SUCCESS;
}

static
NTSTATUS
W32kDxUpdate(
    _Inout_ PW32K_COMPOSE_SESSION State,
    _In_ const DWM_DX_SURFACE_EXCHANGE *Request,
    _In_ PW32K_WINDOW Source,
    _Inout_ PW32K_REDIRECTION Redirection)
{
    PW32K_DX_SURFACE Dx = &Redirection->Dx;

    PAGED_CODE();

    if (Dx->GlobalShare == 0)
        return STATUS_NOT_FOUND;
    if (Dx->Window != Request->Window || Dx->Info.Version != DWM_DX_SURFACE_INFO_VERSION || Request->UpdateId == 0 ||
        Request->UpdateId != Dx->IssuedUpdateId)
    {
        return STATUS_INVALID_PARAMETER;
    }
    ASSERT(Dx->ReadyEvent != NULL);
    if (!W32kIsDxClientPlaced(Source, Dx))
    {
        if (Request->UpdateId > Dx->ConsumedUpdateId)
            Dx->ConsumedUpdateId = Request->UpdateId;
        KeSetEvent(Dx->ReadyEvent, IO_NO_INCREMENT, FALSE);
        return STATUS_NOT_FOUND;
    }
    if (Request->Flags & DWM_DX_UPDATE_CANCEL)
    {
        if (Request->Flags != DWM_DX_UPDATE_CANCEL || Request->UpdateId <= Dx->ConsumedUpdateId)
            return STATUS_INVALID_PARAMETER;
        if (Request->UpdateId == Dx->PublishedUpdateId)
            return STATUS_DEVICE_BUSY;
        Dx->ConsumedUpdateId = Request->UpdateId;
        KeSetEvent(Dx->ReadyEvent, IO_NO_INCREMENT, FALSE);
        return STATUS_SUCCESS;
    }
    if (Request->Flags & ~W32K_DX_UPDATE_FLAGS)
        return STATUS_INVALID_PARAMETER;
    if (Request->Flags & DWM_DX_UPDATE_PREMULTIPLIED)
        Dx->Flags |= DWM_DX_PUBLISH_PREMULTIPLIED;
    else
        Dx->Flags &= ~DWM_DX_PUBLISH_PREMULTIPLIED;
    /* TODO: the rectangle an update changed, for a compositor that redraws only what changed; the whole client is redrawn */
    W32kForgetDxDirty(Dx);
    Dx->PublishedUpdateId = Request->UpdateId;
    InterlockedExchange(&State->FrameSeen, TRUE);
    W32kWakeDxLayer(State, Redirection);
    return STATUS_SUCCESS;
}

/* The calling thread draws the next frame of the window with GDI; fails when the frames are layers of their own again */
static
NTSTATUS
W32kDxBeginDirect(
    _Inout_ PW32K_COMPOSE_SESSION State,
    _In_ PW32K_WINDOW TopLevel,
    _Inout_ PW32K_REDIRECTION Redirection)
{
    PW32K_DX_SURFACE Dx = &Redirection->Dx;
    LONG Left = 0;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());

    if (Dx->DirectPresents != 0 && W32kHasDxContent(Redirection) && !(Dx->Flags & DWM_DX_PUBLISH_FLIP) &&
        TopLevel->DisplayAffinity == WDA_NONE)
    {
        Left = InterlockedDecrement(&Dx->DirectPresents);
        ASSERT(Left >= 0);
    }
    if (Left == 0)
    {
        W32kSetDirectPresents(Redirection, 0);
        return STATUS_NOT_SUPPORTED;
    }
    State->Merges++;
    Dx->MergedUpdateId = Dx->PublishedUpdateId;
    Dx->DirectWriter = KeGetCurrentThread();
    return STATUS_SUCCESS;
}

static
NTSTATUS
W32kDxProducerAction(
    _Inout_ PW32K_COMPOSE_SESSION State,
    _Out_ PVOID User,
    _Inout_ PDWM_DX_SURFACE_EXCHANGE Request,
    _In_ ULONG NtHandle,
    _In_ const RXGK_PRIMARY_FRAME *Primary,
    _Inout_ PKEVENT *ReadyEvent,
    _Inout_ PW32K_DX_PUBLICATION *Publication)
{
    PW32K_REDIRECTION Redirection;
    PW32K_WINDOW TopLevel;
    PW32K_WINDOW Source;
    PW32K_DX_SURFACE Dx;
    NTSTATUS Status;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());

    if (State->Compositor == NULL && Request->Action != DWM_DX_SURFACE_UNREGISTER &&
        (Request->Action != DWM_DX_SURFACE_PUBLISH || !(Request->Flags & DWM_DX_PUBLISH_FLIP)))
    {
        return STATUS_DEVICE_NOT_READY;
    }
    Status = W32kDxProducerWindow(Request, &Source, &TopLevel);
    if (!NT_SUCCESS(Status))
        return Status;
    if (Request->Action == DWM_DX_SURFACE_REGISTER || Request->Action == DWM_DX_SURFACE_PUBLISH ||
        Request->Action == DWM_DX_SURFACE_RESERVE)
    {
        Redirection = Source == TopLevel ? W32kGetCompositionEntry(TopLevel) : W32kGetChildFrameEntry(Source, TopLevel);
        if (Redirection == NULL)
            return STATUS_INSUFFICIENT_RESOURCES;
    }
    else
    {
        Redirection = Source->Redirection;
        if (Redirection == NULL)
            return STATUS_NOT_FOUND;
    }
    ASSERT(Redirection->Window == Source);
    Dx = &Redirection->Dx;

    switch (Request->Action)
    {
        case DWM_DX_SURFACE_RESERVE:
            return STATUS_SUCCESS;
        case DWM_DX_SURFACE_REGISTER:
        case DWM_DX_SURFACE_PUBLISH:
            if (Request->Action == DWM_DX_SURFACE_REGISTER)
                Status = W32kDxRegister(State, User, Request, Source, Redirection, ReadyEvent);
            else
                Status = W32kDxPublish(State, User, Request, NtHandle, Primary, Source, Redirection, ReadyEvent, Publication);
            if (!NT_SUCCESS(Status) && Redirection->Child && Dx->GlobalShare == 0)
                W32kReleaseChildFrame(State, Redirection);
            return Status;
        case DWM_DX_SURFACE_UNREGISTER:
            if (Source->Thread->Process->Process != PsGetCurrentProcess() && Dx->Producer != PsGetCurrentProcess())
                return STATUS_ACCESS_DENIED;
            /* A child gives back the surface it reserved for a first frame that never came */
            if (Redirection->Child && Dx->GlobalShare == 0 && Request->GlobalShare == 0)
            {
                W32kReleaseChildFrame(State, Redirection);
                return STATUS_SUCCESS;
            }
            if (!W32kIsSameDxResource(Dx, Request) || Dx->Generation != Request->Generation)
                return STATUS_NOT_FOUND;
            if (!(Dx->Flags & DWM_DX_PUBLISH_RETAINED) && Dx->IssuedUpdateId > Dx->ConsumedUpdateId)
                return STATUS_DEVICE_BUSY;
            if (Redirection->Child)
                W32kReleaseChildFrame(State, Redirection);
            else
                W32kFreeDxSurface(State, Redirection);
            return STATUS_SUCCESS;
        case DWM_DX_SURFACE_PLACE:
            if (!W32kIsSameDxResource(Dx, Request) || !(Dx->Flags & DWM_DX_PUBLISH_LAYER) ||
                Request->Flags != DWM_DX_PUBLISH_LAYER || !W32kIsValidDxLayer(Request))
            {
                return STATUS_INVALID_PARAMETER;
            }
            Dx->LayerX = Request->LayerOffsetX;
            Dx->LayerY = Request->LayerOffsetY;
            Dx->LayerClip = Request->LayerClip;
            W32kWakeDxSurface(State, Redirection);
            return STATUS_SUCCESS;
        case DWM_DX_SURFACE_ISSUE:
            return W32kDxIssue(State, User, Request, NtHandle, Source, Redirection);
        case DWM_DX_SURFACE_UPDATE:
            return W32kDxUpdate(State, Request, Source, Redirection);
        case DWM_DX_SURFACE_DIRECT:
            return W32kDxBeginDirect(State, TopLevel, Redirection);
        default:
            ASSERT(FALSE);
            return STATUS_INVALID_PARAMETER;
    }
}

static
NTSTATUS
W32kDxCompositorAction(
    _Inout_ PW32K_COMPOSE_SESSION State,
    _In_ const DWM_DX_SURFACE_EXCHANGE *Request)
{
    PW32K_DX_PUBLICATION Publication;
    PW32K_REDIRECTION Redirection;
    PW32K_DX_SURFACE Dx;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());

    if (State->Compositor == NULL || State->Compositor != PsGetCurrentProcess())
        return STATUS_ACCESS_DENIED;

    Publication = W32kFindDxPublication(State, Request);
    if (Publication != NULL)
    {
        Redirection = State->Surfaces[Publication->SurfaceId];
        if (Request->Action == DWM_DX_SURFACE_CONSUMED && Redirection != NULL)
            W32kAcceptDxFrame(&Redirection->Dx, Publication->UpdateId);
        if (Request->Action == DWM_DX_SURFACE_IDLE)
        {
            if (!Publication->Retained || !Publication->Delivered)
                return STATUS_INVALID_PARAMETER;
            if (Redirection != NULL && (Redirection->Dx.Publication == Publication ||
                                        Redirection->Motion.Frame.Publication == Publication))
                Publication->Idle = TRUE;
            else
                W32kCompleteDxPublication(State, Publication);
        }
        else if (Request->Action == DWM_DX_SURFACE_RELEASE || !Publication->Retained)
        {
            W32kCompleteDxPublication(State, Publication);
        }
        else if (Redirection != NULL && Redirection->Dx.Publication == Publication &&
                 Publication->UpdateId > Redirection->Dx.ConsumedUpdateId)
        {
            Redirection->Dx.ConsumedUpdateId = Publication->UpdateId;
        }
        return STATUS_SUCCESS;
    }

    if (Request->Action != DWM_DX_SURFACE_CONSUMED)
        return STATUS_NOT_FOUND;
    if (Request->SurfaceId >= DWM_MAX_SURFACES)
        return STATUS_INVALID_PARAMETER;
    Redirection = State->Surfaces[Request->SurfaceId];
    if (Redirection == NULL)
        return STATUS_INVALID_PARAMETER;
    Dx = &Redirection->Dx;
    if (Dx->GlobalShare == 0 || Dx->Info.Version != DWM_DX_SURFACE_INFO_VERSION ||
        Dx->Generation != Request->Generation || Request->UpdateId == 0 || Request->UpdateId != Dx->PublishedUpdateId)
    {
        return STATUS_INVALID_PARAMETER;
    }
    ASSERT(Dx->ReadyEvent != NULL);
    if (Request->UpdateId > Dx->ConsumedUpdateId)
        Dx->ConsumedUpdateId = Request->UpdateId;
    KeSetEvent(Dx->ReadyEvent, IO_NO_INCREMENT, FALSE);
    return STATUS_SUCCESS;
}

NTSTATUS
W32kDwmDxSurfaceRequest(
    _In_ PVOID User)
{
    DWM_DX_SURFACE_EXCHANGE Request;
    PW32K_DX_PUBLICATION Publication = NULL;
    RXGK_PRIMARY_FRAME Primary;
    PKEVENT ReadyEvent = NULL;
    ULONG NtHandle = 0;
    NTSTATUS Status;

    PAGED_CODE();
    ASSERT(!W32kIsUserLocked());

    RtlZeroMemory(&Primary, sizeof(Primary));

    _SEH2_TRY
    {
        ProbeForWrite(User, sizeof(Request), sizeof(ULONG));
        Request = *(volatile DWM_DX_SURFACE_EXCHANGE *)User;
        if (Request.Action == DWM_DX_SURFACE_PRIMARY)
        {
            ProbeForRead(&((DWM_PRIMARY_PUBLICATION *)User)->Frame, sizeof(Primary), sizeof(ULONG));
            Primary = *(volatile RXGK_PRIMARY_FRAME *)&((DWM_PRIMARY_PUBLICATION *)User)->Frame;
            Request.Action = DWM_DX_SURFACE_PUBLISH;
        }
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        _SEH2_YIELD(return _SEH2_GetExceptionCode());
    }
    _SEH2_END;

    if (Request.StructSize != sizeof(Request))
        return STATUS_INFO_LENGTH_MISMATCH;
    if (Request.Action == DWM_DX_SURFACE_FLIP_STATS)
        return W32kFlipQueryStats(User);

    if (Request.Flags & DWM_DX_PUBLISH_NT_HANDLE)
    {
        if ((Request.Action != DWM_DX_SURFACE_PUBLISH && Request.Action != DWM_DX_SURFACE_UNREGISTER &&
             Request.Action != DWM_DX_SURFACE_PLACE && Request.Action != DWM_DX_SURFACE_ISSUE) ||
            Request.GlobalShare == 0)
        {
            return STATUS_INVALID_PARAMETER;
        }
        NtHandle = Request.GlobalShare;
        Status = W32kResolveDxShare(ULongToHandle(NtHandle), &Request.GlobalShare);
        if (!NT_SUCCESS(Status))
            return Status;
        ASSERT(Request.GlobalShare != 0);
        W32kFlipResolveShares(&Primary, NtHandle, Request.GlobalShare);
        Request.Flags &= ~DWM_DX_PUBLISH_NT_HANDLE;
    }

    switch (Request.Action)
    {
        case DWM_DX_SURFACE_NOMINATE:
            W32kEnterUserExclusive();
            Status = W32kFlipNominate(W32kComposeState(), &Request);
            W32kLeaveUser();
            return Status;
        case DWM_DX_SURFACE_CONSUMED:
        case DWM_DX_SURFACE_IDLE:
        case DWM_DX_SURFACE_RELEASE:
            W32kEnterUserExclusive();
            Status = W32kDxCompositorAction(W32kComposeState(), &Request);
            W32kLeaveUser();
            return Status;
        case DWM_DX_SURFACE_REGISTER:
        case DWM_DX_SURFACE_PUBLISH:
            Status = W32kCaptureDxSurface(&Request, &ReadyEvent, &Publication);
            if (!NT_SUCCESS(Status))
                return Status;
            break;
        case DWM_DX_SURFACE_UNREGISTER:
        case DWM_DX_SURFACE_PLACE:
        case DWM_DX_SURFACE_ISSUE:
        case DWM_DX_SURFACE_UPDATE:
        case DWM_DX_SURFACE_RESERVE:
        case DWM_DX_SURFACE_DIRECT:
            break;
        case DWM_DX_SURFACE_ISSUE_GDI:
        case DWM_DX_SURFACE_CANCEL_GDI:
        case DWM_DX_SURFACE_UPDATE_GDI:
            /* TODO: the GPU copy of a redirection bitmap that a producer draws into, which needs the display driver's redirection device bitmap */
            return STATUS_NOT_SUPPORTED;
        default:
            return STATUS_INVALID_PARAMETER;
    }

    W32kEnterUserExclusive();
    Status = W32kDxProducerAction(W32kComposeState(), User, &Request, NtHandle, &Primary, &ReadyEvent, &Publication);
    W32kLeaveUser();

    if (ReadyEvent != NULL)
        ObDereferenceObject(ReadyEvent);
    if (Publication != NULL)
        ExFreePoolWithTag(Publication, W32K_TAG_COMPOSE);
    return Status;
}
