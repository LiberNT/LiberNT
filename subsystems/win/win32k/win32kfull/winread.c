/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The pictures of a window the compositor draws on request, for PrintWindow and for reads of a window DC
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "gdi/draw.h"
#include "composep.h"
#include "dpivirt.h"

/* A program that goes on reading an opaque frame gets it from the kept picture while other things change */
#define W32K_PICTURE_KEEP_TIME (1000 * 10000ULL)

typedef struct _W32K_PICTURE_NEED
{
    PW32K_WINDOW TopLevel;
    ULONG Content;
    ULONGLONG ChildStamp;
    /* The pixel lies inside an opaque frame, which nothing but a new frame changes */
    BOOLEAN Inside;
} W32K_PICTURE_NEED, *PW32K_PICTURE_NEED;

static
VOID
W32kReleasePicture(
    _In_opt_ PW32K_WINDOW_PICTURE Picture)
{
    LONG References;

    if (Picture == NULL)
        return;
    References = InterlockedDecrement(&Picture->References);
    ASSERT(References >= 0);
    if (References == 0)
        ExFreePoolWithTag(Picture, W32K_TAG_COMPOSE);
}

static
PW32K_WINDOW_PICTURE
W32kReferencePicture(
    _In_ PW32K_WINDOW_PICTURE Picture)
{
    LONG References = InterlockedIncrement(&Picture->References);

    ASSERT(References > 1);
    DBG_UNREFERENCED_LOCAL_VARIABLE(References);
    return Picture;
}

static
VOID
W32kKeepPicture(
    _Inout_ PW32K_COMPOSE_SESSION State,
    _In_opt_ PW32K_WINDOW_PICTURE Picture)
{
    PW32K_WINDOW_PICTURE Previous = State->KeptPicture;

    ASSERT(W32kIsUserLockedExclusive());

    State->KeptPicture = Picture != NULL ? W32kReferencePicture(Picture) : NULL;
    State->PictureCurrent = Picture != NULL;
    W32kReleasePicture(Previous);
}

VOID
W32kDropPicture(
    _Inout_ PW32K_COMPOSE_SESSION State,
    _In_ PW32K_WINDOW Window)
{
    ASSERT(W32kIsUserLockedExclusive());

    if (State->KeptPicture != NULL && State->KeptPicture->Window == W32kWindowHandle(Window))
        W32kKeepPicture(State, NULL);
}

static
BOOLEAN
W32kIsReadListed(
    _In_ const W32K_WINDOW_READ *Read)
{
    return Read->Link.Flink != &Read->Link;
}

VOID
W32kWakeForRead(
    _Inout_ PW32K_COMPOSE_SESSION State)
{
    W32kLockDamage(State);
    W32kAddDamageLocked(State, NULL, FALSE);
    W32kUnlockDamage(State);
}

static
VOID
W32kCompleteWindowRead(
    _Inout_ PW32K_COMPOSE_SESSION State,
    _Inout_ PW32K_WINDOW_READ Read,
    _In_ BOOLEAN Ready,
    _In_ BOOLEAN WakeNext)
{
    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(W32kIsReadListed(Read));
    ASSERT(!Read->Ready);

    RemoveEntryList(&Read->Link);
    InitializeListHead(&Read->Link);
    Read->Ready = Ready;
    KeSetEvent(&Read->Done, IO_NO_INCREMENT, FALSE);
    if (WakeNext && !IsListEmpty(&State->Reads))
        W32kWakeForRead(State);
}

VOID
W32kFillFrameRead(
    _In_ PW32K_COMPOSE_SESSION State,
    _Inout_ PDWM_FRAME_HEADER Frame)
{
    PW32K_WINDOW_READ Read;

    ASSERT(W32kIsUserLockedExclusive());

    if (IsListEmpty(&State->Reads))
        return;
    Read = CONTAINING_RECORD(State->Reads.Flink, W32K_WINDOW_READ, Link);
    ASSERT(Read->Request != 0);
    Frame->ChromeRequest = Read->Request;
    Frame->ChromeWindow = (ULONGLONG)(ULONG_PTR)Read->Picture->Window;
    Frame->ChromeContent = Read->Picture->Content;
}

VOID
W32kFailWindowReads(
    _Inout_ PW32K_COMPOSE_SESSION State)
{
    ASSERT(W32kIsUserLockedExclusive());

    while (!IsListEmpty(&State->Reads))
        W32kCompleteWindowRead(State, CONTAINING_RECORD(State->Reads.Flink, W32K_WINDOW_READ, Link), FALSE, FALSE);
    W32kKeepPicture(State, NULL);
}

/* A frame that GDI reads from a picture: a flip model frame belongs to the display and a read leaves it out, a merged
 * one is in the bitmap */
static
BOOLEAN
W32kIsFrameReadable(
    _In_ PW32K_REDIRECTION Redirection)
{
    return W32kHasDxContent(Redirection) && !(Redirection->Dx.Flags & DWM_DX_PUBLISH_FLIP) &&
           !W32kIsFrameMerged(&Redirection->Dx);
}

static
BOOLEAN
W32kIsPixelInArea(
    _In_ PW32K_REDIRECTION Redirection,
    _In_ PW32K_WINDOW TopLevel,
    _In_opt_ const POINT *Pixel)
{
    RECTL Area;

    if (Pixel == NULL)
        return TRUE;
    W32kDxDrawnArea(Redirection, TopLevel, &Area);
    return Pixel->x >= Area.left && Pixel->x < Area.right && Pixel->y >= Area.top && Pixel->y < Area.bottom;
}

static
ULONGLONG
W32kStampBytes(
    _In_ ULONGLONG Stamp,
    _In_reads_bytes_(Size) const VOID *Data,
    _In_ SIZE_T Size)
{
    const UCHAR *Bytes = Data;
    SIZE_T Index;

    for (Index = 0; Index < Size; Index++)
        Stamp = (Stamp ^ Bytes[Index]) * 1099511628211ULL;
    return Stamp;
}

/* Not 0 when child windows show frames that GDI reads, and another value when one of them shows something else */
static
ULONGLONG
W32kStampChildFrames(
    _In_ PW32K_WINDOW TopLevel,
    _In_opt_ const POINT *Pixel,
    _Out_ PBOOLEAN Hit,
    _Out_ PBOOLEAN Inside)
{
    ULONGLONG Stamp = 14695981039346656037ULL;
    PW32K_REDIRECTION Child;
    BOOLEAN Found = FALSE;
    W32K_RGN Region;

    ASSERT(W32kIsUserLocked());

    *Hit = FALSE;
    *Inside = FALSE;
    for (Child = W32kNextChildFrame(TopLevel, NULL); Child != NULL; Child = W32kNextChildFrame(TopLevel, Child))
    {
        if (!W32kIsFrameReadable(Child) || W32kRedirectionHolder(Child->Window) != TopLevel ||
            !W32kGetWindowFrameRegion(Child->Window, &Region))
            continue;
        Found = TRUE;
        Stamp = W32kStampBytes(Stamp, &Child->Dx.PublishedUpdateId, sizeof(Child->Dx.PublishedUpdateId));
        Stamp = W32kStampBytes(Stamp, &Child->Dx.IssuedUpdateId, sizeof(Child->Dx.IssuedUpdateId));
        Stamp = W32kStampBytes(Stamp, &Child->Dx.Generation, sizeof(Child->Dx.Generation));
        Stamp = W32kStampBytes(Stamp, W32kRgnRects(&Region), Region.Count * sizeof(RECT));
        Stamp = W32kStampBytes(Stamp, &TopLevel->WindowRect, sizeof(TopLevel->WindowRect));
        W32kRgnFree(&Region);
        if (!W32kIsPixelInArea(Child, TopLevel, Pixel))
            continue;
        *Hit = TRUE;
        if (Pixel != NULL && !(Child->Dx.Flags & DWM_DX_PUBLISH_PREMULTIPLIED))
            *Inside = TRUE;
    }
    if (!Found)
        return 0;
    return Stamp != 0 ? Stamp : 1;
}

static
BOOLEAN
W32kIsPictureReadable(
    _In_ PW32K_COMPOSE_SESSION State,
    _In_ PW32K_WINDOW TopLevel)
{
    ASSERT(W32kIsUserLocked());

    if (State->Compositor == NULL || State->Compositor == PsGetCurrentProcess())
        return FALSE;
    if (TopLevel->Parent == NULL || !(TopLevel->Parent->Flags & W32K_WINDOW_DESKTOP))
        return FALSE;
    if (TopLevel->Redirection == NULL || (TopLevel->Style & (WS_CHILD | WS_MINIMIZE)))
        return FALSE;
    if (!W32kIsComposedTopLevel(TopLevel) || !W32kIsWindowShown(TopLevel) || W32kCompositionHeld(TopLevel->Parent))
        return FALSE;
    /* TODO: what a program renders with the GPU into a window that the compositor stretches */
    if (W32kWindowVirtualDpi(TopLevel) != 0)
        return FALSE;
    /* FIXME: a window excluded from capture is copied from its own bitmap */
    return TopLevel->DisplayAffinity == WDA_NONE;
}

/* What a read of a window DC misses in the bitmap of the window; FALSE when the bitmap holds all of it */
static
BOOLEAN
W32kFindPictureNeed(
    _In_ PW32K_COMPOSE_SESSION State,
    _In_ HDC Source,
    _In_opt_ const POINT *Pixel,
    _Out_ PW32K_PICTURE_NEED Need)
{
    PW32K_WINDOW Window;
    BOOLEAN Whole;
    BOOLEAN Hit;
    BOOLEAN InsideChild;
    BOOLEAN Frame;
    BOOLEAN Own;

    ASSERT(W32kIsUserLocked());

    RtlZeroMemory(Need, sizeof(*Need));
    if (State->Compositor == NULL)
        return FALSE;
    Window = W32kWindowOfDc(Source, &Whole);
    Need->TopLevel = Window != NULL ? W32kRedirectionTopLevel(Window) : NULL;
    /* TODO: what a Direct3D program shows in a layered child window, for a DC of that window */
    if (Need->TopLevel != NULL && W32kRedirectionHolder(Window) != Need->TopLevel)
        return FALSE;
    if (Need->TopLevel == NULL || !W32kIsPictureReadable(State, Need->TopLevel) ||
        Need->TopLevel->Redirection->Surface == NULL)
    {
        return FALSE;
    }

    Need->ChildStamp = W32kStampChildFrames(Need->TopLevel, Pixel, &Hit, &InsideChild);
    Own = W32kIsFrameReadable(Need->TopLevel->Redirection);
    if (Hit || (Own && W32kIsPixelInArea(Need->TopLevel->Redirection, Need->TopLevel, Pixel)))
        Need->Content = (Own ? DWM_READ_CLIENT : 0) | (Need->ChildStamp != 0 ? DWM_READ_CHILDREN : 0);
    else
        Need->ChildStamp = 0;
    Frame = Whole && Window == Need->TopLevel && W32kHasComposedFrame(Window) &&
            (Pixel == NULL || W32kIsPixelInFrame(Window, Pixel));
    Need->Inside = InsideChild ||
                   (Pixel != NULL && (Need->Content & DWM_READ_CLIENT) && !Frame && !Hit &&
                    !(Need->TopLevel->Redirection->Dx.Flags & DWM_DX_PUBLISH_PREMULTIPLIED));
    return Frame || Need->Content != 0;
}

static
VOID
W32kPlaceFrame(
    _In_ PW32K_WINDOW TopLevel,
    _Out_ PW32K_FRAME_PLACE Place)
{
    PW32K_REDIRECTION Redirection = TopLevel->Redirection;

    RtlZeroMemory(Place, sizeof(*Place));
    if (!W32kHasDxContent(Redirection))
        return;
    Place->UpdateId = Redirection->Dx.PublishedUpdateId;
    Place->Generation = Redirection->Dx.Generation;
    W32kDxDrawnArea(Redirection, TopLevel, &Place->Area);
}

static
BOOLEAN
W32kPictureHasFrame(
    _In_ PW32K_WINDOW TopLevel,
    _In_ const W32K_WINDOW_PICTURE *Picture)
{
    const W32K_DX_SURFACE *Dx = &TopLevel->Redirection->Dx;
    W32K_FRAME_PLACE Place;

    if (Picture->Width != (ULONG)(TopLevel->WindowRect.right - TopLevel->WindowRect.left) ||
        Picture->Height != (ULONG)(TopLevel->WindowRect.bottom - TopLevel->WindowRect.top) ||
        Dx->IssuedUpdateId != Dx->PublishedUpdateId)
    {
        return FALSE;
    }
    W32kPlaceFrame(TopLevel, &Place);
    return Place.UpdateId == Picture->Frame.UpdateId && Place.Generation == Picture->Frame.Generation &&
           RtlEqualMemory(&Place.Area, &Picture->Frame.Area, sizeof(Place.Area));
}

/* The kept picture shows the window as long as the compositor took no newer frame and no change waits for one */
static
BOOLEAN
W32kIsPictureCurrent(
    _In_ PW32K_COMPOSE_SESSION State,
    _In_ const W32K_PICTURE_NEED *Need)
{
    const W32K_WINDOW_PICTURE *Picture = State->KeptPicture;
    BOOLEAN Damaged;

    ASSERT(W32kIsUserLockedExclusive());

    if (Picture == NULL || Picture->Window != W32kWindowHandle(Need->TopLevel) || Picture->Merges != State->Merges ||
        (Need->Content & ~Picture->Content) != 0 || !W32kPictureHasFrame(Need->TopLevel, Picture) ||
        ((Need->Content & DWM_READ_CHILDREN) && Picture->ChildStamp != Need->ChildStamp))
    {
        return FALSE;
    }
    ASSERT(!(Picture->Content & DWM_READ_VISUALS));
    if (Need->Inside)
        return TRUE;
    W32kLockDamage(State);
    Damaged = State->Damaged;
    W32kUnlockDamage(State);
    return State->PictureCurrent && !Damaged;
}

VOID
W32kPictureFrameBuilt(
    _Inout_ PW32K_COMPOSE_SESSION State,
    _In_ BOOLEAN Dirty)
{
    PW32K_WINDOW_PICTURE Picture = State->KeptPicture;
    PW32K_WINDOW Window;

    ASSERT(W32kIsUserLockedExclusive());

    if (Picture == NULL || !Dirty)
        return;
    State->PictureCurrent = FALSE;
    Window = W32kValidateWindow(Picture->Window);
    if (Window == NULL || Picture->Content == 0 || !W32kIsPictureReadable(State, Window) ||
        !W32kPictureHasFrame(Window, Picture) || KeQueryInterruptTime() - Picture->LastRead > W32K_PICTURE_KEEP_TIME)
    {
        W32kKeepPicture(State, NULL);
    }
}

NTSTATUS
W32kDwmChromeRequest(
    _In_ PVOID User)
{
    PW32K_COMPOSE_SESSION State;
    PW32K_WINDOW_PICTURE Picture;
    PW32K_WINDOW_READ Read;
    DWM_CHROME_COPY Copy;
    PW32K_WINDOW Window;
    const UCHAR *Source;
    NTSTATUS Status = STATUS_SUCCESS;
    ULONG Pitch;
    ULONG Row;

    PAGED_CODE();
    ASSERT(!W32kIsUserLocked());

    _SEH2_TRY
    {
        ProbeForRead(User, sizeof(Copy), sizeof(ULONG));
        Copy = *(volatile DWM_CHROME_COPY *)User;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        _SEH2_YIELD(return _SEH2_GetExceptionCode());
    }
    _SEH2_END;

    W32kEnterUserExclusive();
    State = W32kComposeState();
    if (State->Compositor == NULL || State->Compositor != PsGetCurrentProcess())
    {
        W32kLeaveUser();
        return STATUS_ACCESS_DENIED;
    }
    if (IsListEmpty(&State->Reads))
    {
        W32kLeaveUser();
        return STATUS_NOT_FOUND;
    }
    Read = CONTAINING_RECORD(State->Reads.Flink, W32K_WINDOW_READ, Link);
    if (Copy.Request != Read->Request)
    {
        W32kLeaveUser();
        return STATUS_NOT_FOUND;
    }

    Picture = Read->Picture;
    ASSERT(Picture->Width != 0);
    ASSERT(Picture->Height != 0);
    Pitch = Picture->Width * sizeof(ULONG);
    if (Copy.Pixels == 0 || Copy.Pixels > (ULONGLONG)MAXULONG_PTR || Copy.Width != Picture->Width ||
        Copy.Height != Picture->Height || Copy.Pitch < Pitch || Copy.Pitch > MAXULONG / Copy.Height)
    {
        Status = STATUS_INVALID_PARAMETER;
    }
    else
    {
        Source = (const UCHAR *)(ULONG_PTR)Copy.Pixels;
        _SEH2_TRY
        {
            ProbeForRead((PVOID)Source, (SIZE_T)Copy.Pitch * Copy.Height, sizeof(ULONG));
            for (Row = 0; Row < Copy.Height; Row++)
                RtlCopyMemory(Picture->Pixels + (SIZE_T)Row * Picture->Width, Source + (SIZE_T)Row * Copy.Pitch, Pitch);
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            Status = _SEH2_GetExceptionCode();
        }
        _SEH2_END;
    }
    /* A picture with DirectComposition visuals is never kept: a commit is not known here until the compositor takes it */
    if (NT_SUCCESS(Status) && !(Picture->Content & DWM_READ_VISUALS))
    {
        Window = W32kValidateWindow(Picture->Window);
        if (Window != NULL && Window->DisplayAffinity == WDA_NONE)
            W32kKeepPicture(State, Picture);
    }
    W32kCompleteWindowRead(State, Read, NT_SUCCESS(Status), TRUE);
    W32kLeaveUser();
    return Status;
}

/* Leaves the user lock while the compositor draws the window; the caller releases the picture */
static
PW32K_WINDOW_PICTURE
W32kRequestPicture(
    _Inout_ PW32K_COMPOSE_SESSION State,
    _In_ const W32K_PICTURE_NEED *Need)
{
    LONG Width = Need->TopLevel->WindowRect.right - Need->TopLevel->WindowRect.left;
    LONG Height = Need->TopLevel->WindowRect.bottom - Need->TopLevel->WindowRect.top;
    PW32K_WINDOW_PICTURE Picture;
    PW32K_WINDOW_READ Read;
    NTSTATUS Status;
    BOOLEAN Ready;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());

    if (Width <= 0 || Height <= 0 || (ULONG)Width > MAXLONG / sizeof(ULONG) / (ULONG)Height ||
        State->NextReadRequest == MAXULONGLONG)
    {
        return NULL;
    }
    Read = ExAllocatePool2(POOL_FLAG_NON_PAGED, sizeof(*Read), W32K_TAG_COMPOSE);
    if (Read == NULL)
        return NULL;
    Picture = ExAllocatePool2(POOL_FLAG_PAGED | POOL_FLAG_UNINITIALIZED,
                              FIELD_OFFSET(W32K_WINDOW_PICTURE, Pixels) + (SIZE_T)Width * (SIZE_T)Height * sizeof(ULONG),
                              W32K_TAG_COMPOSE);
    if (Picture == NULL)
    {
        ExFreePoolWithTag(Read, W32K_TAG_COMPOSE);
        return NULL;
    }
    RtlZeroMemory(Picture, FIELD_OFFSET(W32K_WINDOW_PICTURE, Pixels));
    Picture->References = 1;
    Picture->Window = W32kWindowHandle(Need->TopLevel);
    Picture->Width = (ULONG)Width;
    Picture->Height = (ULONG)Height;
    Picture->Content = Need->Content;
    Picture->ChildStamp = Need->ChildStamp;
    Picture->LastRead = KeQueryInterruptTime();
    Picture->Merges = State->Merges;
    W32kPlaceFrame(Need->TopLevel, &Picture->Frame);
    Read->Picture = Picture;
    Read->Request = ++State->NextReadRequest;
    Read->Ready = FALSE;
    KeInitializeEvent(&Read->Done, NotificationEvent, FALSE);
    InsertTailList(&State->Reads, &Read->Link);
    W32kWakeForRead(State);

    W32kLeaveUser();
    Status = KeWaitForSingleObject(&Read->Done, WrUserRequest, UserMode, FALSE, NULL);
    W32kEnterUserExclusive();

    if (W32kIsReadListed(Read))
    {
        ASSERT(Status != STATUS_WAIT_0);
        W32kCompleteWindowRead(State, Read, FALSE, TRUE);
    }
    Ready = Status == STATUS_WAIT_0 && Read->Ready;
    ExFreePoolWithTag(Read, W32K_TAG_COMPOSE);
    if (Ready)
        return Picture;
    W32kReleasePicture(Picture);
    return NULL;
}

/* The child windows drawn with GDI above the frame of the top-level window: the bitmap shows them, not the picture */
static
BOOLEAN
W32kCoveredByChildren(
    _In_ PW32K_WINDOW TopLevel,
    _Inout_ PW32K_RGN Covered)
{
    PW32K_WINDOW Window;
    PLIST_ENTRY Entry;
    W32K_RGN Region;
    BOOLEAN Added;

    ASSERT(W32kIsUserLocked());

    /* FIXME: without WS_CLIPCHILDREN the next frame covers a child until the child paints again; the child is kept here */
    for (Entry = TopLevel->Children.Flink; Entry != &TopLevel->Children; Entry = Entry->Flink)
    {
        Window = CONTAINING_RECORD(Entry, W32K_WINDOW, SiblingLink);
        if (!(Window->Style & WS_VISIBLE) || (Window->ExStyle & WS_EX_TRANSPARENT) ||
            W32kIsLayeredWithoutPicture(Window) || W32kHasLayer(Window))
        {
            continue;
        }
        if (!W32kGetWindowScreenRegion(Window, &Region))
            return FALSE;
        Added = W32kRgnCombine(Covered, Covered, &Region, RGN_OR);
        W32kRgnFree(&Region);
        if (!Added)
            return FALSE;
    }
    W32kRgnOffset(Covered, -TopLevel->WindowRect.left, -TopLevel->WindowRect.top);
    return TRUE;
}

/* Gives a read of a window DC what the bitmap of the window lacks: its frame and the frames that GDI can read */
VOID
W32kReadWindowPicture(
    _In_ HDC Source,
    _In_opt_ const POINT *Pixel,
    _Inout_ PW32K_CAPTURE Capture)
{
    PW32K_WINDOW_PICTURE Picture;
    PW32K_COMPOSE_SESSION State;
    W32K_PICTURE_NEED Need;
    PW32K_WINDOW TopLevel;
    BOOLEAN Needed;

    PAGED_CODE();
    ASSERT(!W32kIsUserLocked());
    ASSERT(Capture->Picture == NULL);

    W32kEnterUserShared();
    Needed = W32kFindPictureNeed(W32kComposeState(), Source, Pixel, &Need);
    W32kLeaveUser();
    if (!Needed)
        return;

    W32kEnterUserExclusive();
    State = W32kComposeState();
    if (!W32kFindPictureNeed(State, Source, Pixel, &Need))
    {
        W32kLeaveUser();
        return;
    }
    TopLevel = Need.TopLevel;
    TopLevel->Redirection->Revealed = TRUE;
    if (W32kIsPictureCurrent(State, &Need))
        Picture = W32kReferencePicture(State->KeptPicture);
    else
        Picture = W32kRequestPicture(State, &Need);
    /* A frame merged since the request is in the bitmap now, with drawing above it that this picture would cover */
    if (Picture != NULL && Picture->Merges != State->Merges && W32kFindPictureNeed(State, Source, Pixel, &Need))
    {
        W32kReleasePicture(Picture);
        TopLevel = Need.TopLevel;
        Picture = W32kRequestPicture(State, &Need);
    }
    /* The lock was released: the DC, the window or its protection can be other ones now */
    if (Picture != NULL && W32kFindPictureNeed(State, Source, Pixel, &Need) && Need.TopLevel == TopLevel &&
        Picture->Window == W32kWindowHandle(TopLevel) &&
        (!(Picture->Content & DWM_READ_CLIENT) || (Picture->Content & DWM_READ_CHILDREN) ||
         W32kCoveredByChildren(TopLevel, &Capture->Covered)))
    {
        Picture->LastRead = KeQueryInterruptTime();
        Capture->Backing = &TopLevel->Redirection->Surface->SurfObj;
        Capture->Picture = Picture;
        Picture = NULL;
    }
    W32kReleasePicture(Picture);
    W32kLeaveUser();
}

VOID
W32kEndPictureRead(
    _Inout_ PW32K_CAPTURE Capture)
{
    W32kReleasePicture(Capture->Picture);
    Capture->Picture = NULL;
    Capture->Backing = NULL;
    W32kRgnFree(&Capture->Covered);
}

static
ULONG
W32kPixelOver(
    _In_ ULONG Below,
    _In_ ULONG Above)
{
    ULONG Alpha = Above >> 24;
    ULONG Result = 0;
    ULONG Channel;
    ULONG Shift;

    if (Alpha == 0)
        return Below;
    if (Alpha == 255)
        return Above;
    for (Shift = 0; Shift < 32; Shift += 8)
    {
        Channel = ((Above >> Shift) & 255) + (((Below >> Shift) & 255) * (255 - Alpha) + 127) / 255;
        Result |= min(255UL, Channel) << Shift;
    }
    return Result;
}

/* Where a frame lies over the bitmap of its top-level window and what of it is not covered */
static
BOOLEAN
W32kGetFrameOnBitmap(
    _In_ PW32K_WINDOW TopLevel,
    _In_ PW32K_REDIRECTION Frame,
    _Out_ PW32K_RGN Region)
{
    RECTL Area;
    RECT Rect;

    if (!W32kGetWindowFrameRegion(Frame->Window, Region))
        return FALSE;
    W32kRgnOffset(Region, -TopLevel->WindowRect.left, -TopLevel->WindowRect.top);
    W32kDxDrawnArea(Frame, TopLevel, &Area);
    Rect.left = max(Area.left, 0);
    Rect.top = max(Area.top, 0);
    Rect.right = min(Area.right, TopLevel->Redirection->Width);
    Rect.bottom = min(Area.bottom, TopLevel->Redirection->Height);
    if (Rect.left < Rect.right && Rect.top < Rect.bottom && W32kRgnCombineRect(Region, Region, &Rect, RGN_AND) &&
        Region->Count != 0)
    {
        return TRUE;
    }
    W32kRgnFree(Region);
    return FALSE;
}

/* Bounds is what the drawing covers at most, in logical coordinates */
static
BOOLEAN
W32kDrawsOver(
    _In_ HDC Target,
    _In_opt_ const RECT *Bounds,
    _In_ const W32K_RGN *Frame,
    _Out_ PBOOLEAN Covers)
{
    const W32K_RGN *Clip;
    W32K_DC_ATTR Attr;
    W32K_RGN Drawn;
    POINT Points[4];
    PW32K_DC Dc;
    RECT Area;
    ULONG Index;
    BOOLEAN Over;

    *Covers = FALSE;
    Dc = W32kLockDcQuiet(Target);
    if (Dc == NULL)
        return FALSE;
    Clip = W32kDcClipRegion(Dc);
    W32kRgnInitialize(&Drawn);
    if (Bounds == NULL)
    {
        Over = W32kRgnCombine(&Drawn, Clip, Frame, RGN_AND) && Drawn.Count != 0;
    }
    else if (!W32kDcReadAttr(Dc, &Attr))
    {
        Over = FALSE;
    }
    else
    {
        Points[0].x = Points[3].x = Bounds->left;
        Points[0].y = Points[1].y = Bounds->top;
        Points[1].x = Points[2].x = Bounds->right;
        Points[2].y = Points[3].y = Bounds->bottom;
        W32kDcLogicalToDevice(&Attr, &Dc->World, Points, ARRAYSIZE(Points));
        Area.left = Area.right = Points[0].x;
        Area.top = Area.bottom = Points[0].y;
        for (Index = 1; Index < ARRAYSIZE(Points); Index++)
        {
            Area.left = min(Area.left, Points[Index].x);
            Area.top = min(Area.top, Points[Index].y);
            Area.right = max(Area.right, Points[Index].x);
            Area.bottom = max(Area.bottom, Points[Index].y);
        }
        W32kOffsetRect(&Area, Dc->Origin.x, Dc->Origin.y);
        *Covers = Area.left <= Frame->Extents.left && Area.top <= Frame->Extents.top &&
                  Area.right >= Frame->Extents.right && Area.bottom >= Frame->Extents.bottom;
        if (Attr.MapMode != MM_TEXT || Attr.GraphicsMode != GM_COMPATIBLE || Attr.Layout != 0)
        {
            Area.left--;
            Area.top--;
            Area.right++;
            Area.bottom++;
        }
        Over = Area.left < Area.right && Area.top < Area.bottom && W32kRgnCombineRect(&Drawn, Clip, &Area, RGN_AND) &&
               W32kRgnCombine(&Drawn, &Drawn, Frame, RGN_AND) && Drawn.Count != 0;
    }
    W32kRgnFree(&Drawn);
    W32kUnlockDc(Dc);
    return Over;
}

/* A program that goes on drawing over its frames keeps its next presents in the bitmap */
static
VOID
W32kCountDirectDrawing(
    _Inout_ PW32K_DX_SURFACE Dx,
    _In_ BOOLEAN Covers)
{
    LONG Left = Dx->DirectPresents;
    LONG Wanted = Covers ? DWM_DX_DIRECT_PRESENTS : Dx->DirectLinger;

    ASSERT(W32kIsUserLocked());
    ASSERT(Left >= 0);

    if (Left == 0)
        return;
    if (Dx->DirectWriter == KeGetCurrentThread())
        Dx->DirectWriter = NULL;
    else if (Wanted > Left)
        InterlockedCompareExchange(&Dx->DirectPresents, Wanted, Left);
}

static
BOOLEAN
W32kPictureShows(
    _In_ PW32K_WINDOW TopLevel,
    _In_ PW32K_REDIRECTION Frame,
    _In_ const W32K_WINDOW_PICTURE *Picture,
    _In_ ULONGLONG ChildStamp)
{
    if (Frame->Child)
        return (Picture->Content & DWM_READ_CHILDREN) && Picture->ChildStamp != 0 && Picture->ChildStamp == ChildStamp;
    ASSERT(Frame == TopLevel->Redirection);
    return (Picture->Content & DWM_READ_CLIENT) && Picture->Frame.UpdateId == Frame->Dx.PublishedUpdateId;
}

static
VOID
W32kMergeFrame(
    _In_ PW32K_WINDOW TopLevel,
    _Inout_ PW32K_REDIRECTION Frame,
    _In_ const W32K_RGN *Region,
    _In_ const W32K_WINDOW_PICTURE *Picture,
    _In_ BOOLEAN Covers)
{
    SURFOBJ *Backing = &TopLevel->Redirection->Surface->SurfObj;
    const RECT *Rects = W32kRgnRects(Region);
    PW32K_DX_SURFACE Dx = &Frame->Dx;
    const ULONG *Above;
    PULONG Line;
    RECTL Merged;
    ULONG Index;
    LONG X;
    LONG Y;

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Backing->iBitmapFormat == BMF_32BPP);
    ASSERT(Dx->MergedUpdateId < Dx->PublishedUpdateId);

    for (Index = 0; Index < Region->Count; Index++)
    {
        ASSERT(Rects[Index].left >= 0 && Rects[Index].top >= 0);
        ASSERT((ULONG)Rects[Index].right <= Picture->Width && (ULONG)Rects[Index].bottom <= Picture->Height);
        for (Y = Rects[Index].top; Y < Rects[Index].bottom; Y++)
        {
            Line = (PULONG)((PUCHAR)Backing->pvScan0 + (LONG_PTR)Y * Backing->lDelta);
            Above = Picture->Pixels + (SIZE_T)Y * Picture->Width;
            for (X = Rects[Index].left; X < Rects[Index].right; X++)
                Line[X] = W32kPixelOver(Line[X], Above[X]);
        }
    }
    Merged.left = Region->Extents.left;
    Merged.top = Region->Extents.top;
    Merged.right = Region->Extents.right;
    Merged.bottom = Region->Extents.bottom;
    W32kCompositionSurfaceDrawn(Backing, &Merged);

    if (!Covers && Dx->MergedUpdateId != 0 && Dx->PublishedUpdateId - Dx->MergedUpdateId <= DWM_DX_DIRECT_REPEAT)
        Dx->DirectLinger = DWM_DX_DIRECT_REPEAT;
    else
        Dx->DirectLinger = DWM_DX_DIRECT_PRESENTS;
    Dx->MergedUpdateId = Dx->PublishedUpdateId;
    W32kSetDirectPresents(Frame, Dx->DirectLinger);
}

/* Without a picture, tells whether the drawing meets a frame that has to be merged; with one, merges those */
static
BOOLEAN
W32kVisitFramesUnder(
    _In_ PW32K_WINDOW TopLevel,
    _In_ HDC Target,
    _In_opt_ const RECT *Bounds,
    _In_opt_ const W32K_WINDOW_PICTURE *Picture,
    _In_ ULONGLONG ChildStamp)
{
    PW32K_REDIRECTION Frame;
    BOOLEAN Found = FALSE;
    BOOLEAN Covers;
    BOOLEAN Usable;
    W32K_RGN Covered;
    W32K_RGN Region;

    ASSERT(Picture == NULL || W32kIsUserLockedExclusive());

    W32kRgnInitialize(&Covered);
    Usable = Picture == NULL || !(Picture->Content & DWM_READ_CLIENT) || W32kCoveredByChildren(TopLevel, &Covered);
    for (Frame = TopLevel->Redirection; Usable && Frame != NULL;
         Frame = W32kNextChildFrame(TopLevel, Frame->Child ? Frame : NULL))
    {
        if ((!W32kIsFrameReadable(Frame) && Frame->Dx.DirectPresents == 0) || !W32kHasDxContent(Frame) ||
            W32kRedirectionHolder(Frame->Window) != TopLevel || !W32kGetFrameOnBitmap(TopLevel, Frame, &Region))
        {
            continue;
        }
        if (W32kDrawsOver(Target, Bounds, &Region, &Covers))
        {
            if (Picture == NULL)
                W32kCountDirectDrawing(&Frame->Dx, Covers);
            if (!W32kIsFrameReadable(Frame))
            {
                W32kRgnFree(&Region);
                continue;
            }
            if (Picture == NULL)
            {
                Found = TRUE;
            }
            else if (W32kPictureShows(TopLevel, Frame, Picture, ChildStamp) &&
                     (Frame->Child || W32kRgnCombine(&Region, &Region, &Covered, RGN_DIFF)))
            {
                W32kMergeFrame(TopLevel, Frame, &Region, Picture, Covers);
                Found = TRUE;
            }
        }
        W32kRgnFree(&Region);
    }
    W32kRgnFree(&Covered);
    return Found;
}

static
VOID
W32kMergeFramesOnce(
    _Inout_ PW32K_COMPOSE_SESSION State,
    _In_ HDC Target,
    _In_opt_ const RECT *Bounds)
{
    PW32K_WINDOW_PICTURE Picture;
    W32K_PICTURE_NEED Need;
    PW32K_WINDOW TopLevel;

    PAGED_CODE();
    ASSERT(!W32kIsUserLocked());

    W32kEnterUserExclusive();
    if (!W32kFindPictureNeed(State, Target, NULL, &Need) || Need.Content == 0)
    {
        W32kLeaveUser();
        return;
    }
    TopLevel = Need.TopLevel;
    TopLevel->Redirection->Revealed = TRUE;
    if (W32kIsPictureCurrent(State, &Need))
        Picture = W32kReferencePicture(State->KeptPicture);
    else
        Picture = W32kRequestPicture(State, &Need);
    /* The lock was released: the window can be another one or have another size now */
    if (Picture != NULL && W32kFindPictureNeed(State, Target, NULL, &Need) && Need.TopLevel == TopLevel &&
        Picture->Window == W32kWindowHandle(TopLevel) && Picture->Width == (ULONG)TopLevel->Redirection->Width &&
        Picture->Height == (ULONG)TopLevel->Redirection->Height &&
        W32kVisitFramesUnder(TopLevel, Target, Bounds, Picture, Need.ChildStamp))
    {
        State->Merges++;
        W32kDropPicture(State, TopLevel);
    }
    W32kReleasePicture(Picture);
    W32kLeaveUser();
}

static
BOOLEAN
W32kDrawsIntoBitmapOfWindow(
    _In_ HDC Target)
{
    PW32K_DC Dc = W32kReferenceDc(Target);
    BOOLEAN Redirected;

    if (Dc == NULL)
        return FALSE;
    Redirected = ReadPointerAcquire((PVOID volatile *)&Dc->Redirection) != NULL;
    W32kDereferenceGdiObject(Dc);
    return Redirected;
}

/* GDI is about to draw into a window: a frame below the drawing becomes part of the bitmap, so that the drawing shows
 * until the next present. Bounds is what the drawing covers at most, in logical coordinates */
VOID
W32kMergeFramesUnder(
    _In_ HDC Target,
    _In_opt_ const RECT *Bounds)
{
    PW32K_COMPOSE_SESSION State = W32kComposeState();
    PW32K_WINDOW Window;
    PW32K_WINDOW TopLevel;
    BOOLEAN Whole;
    BOOLEAN Over;
    ULONG Try;

    if (ReadAcquire(&State->FrameSeen) == FALSE || W32kIsUserLocked() || !W32kDrawsIntoBitmapOfWindow(Target))
        return;
    /* A frame presented during the first try is merged by the second one */
    for (Try = 0; Try < 2; Try++)
    {
        W32kEnterUserShared();
        Window = State->Compositor != NULL ? W32kWindowOfDc(Target, &Whole) : NULL;
        TopLevel = Window != NULL ? W32kRedirectionTopLevel(Window) : NULL;
        Over = TopLevel != NULL && W32kIsPictureReadable(State, TopLevel) && TopLevel->Redirection->Surface != NULL &&
               W32kRedirectionHolder(Window) == TopLevel && W32kVisitFramesUnder(TopLevel, Target, Bounds, NULL, 0);
        W32kLeaveUser();
        if (!Over)
            return;
        W32kMergeFramesOnce(State, Target, Bounds);
    }
}

/* The same for a call that moves pixels of a window without a DC of the caller */
VOID
W32kMergeFramesInWindow(
    _In_ HWND Handle)
{
    PW32K_COMPOSE_SESSION State = W32kComposeState();
    PW32K_WINDOW Window;
    HDC Dc = NULL;

    if (ReadAcquire(&State->FrameSeen) == FALSE)
        return;
    W32kEnterUserExclusive();
    Window = W32kValidateWindow(Handle);
    if (Window != NULL && State->Compositor != NULL)
        Dc = W32kGetDcEx(Window, NULL, DCX_CACHE | W32K_DCX_USESTYLE);
    W32kLeaveUser();
    if (Dc == NULL)
        return;
    W32kMergeFramesUnder(Dc, NULL);
    W32kEnterUserExclusive();
    W32kReleaseDc(Dc, FALSE);
    W32kLeaveUser();
}

VOID
W32kMergeFramesUnderRect(
    _In_ HDC Target,
    _In_ INT X,
    _In_ INT Y,
    _In_ INT Width,
    _In_ INT Height)
{
    RECT Bounds;

    Bounds.left = X;
    Bounds.top = Y;
    Bounds.right = (LONG)((ULONG)X + (ULONG)Width);
    Bounds.bottom = (LONG)((ULONG)Y + (ULONG)Height);
    W32kMergeFramesUnder(Target, &Bounds);
}

BOOLEAN
W32kIsPictureOf(
    _In_ const W32K_CAPTURE *Capture,
    _In_ const SURFOBJ *Surface)
{
    if (Capture->Picture == NULL || Surface != Capture->Backing)
        return FALSE;
    return Surface->iBitmapFormat == BMF_32BPP && Surface->pvScan0 != NULL &&
           (ULONG)Surface->sizlBitmap.cx == Capture->Picture->Width &&
           (ULONG)Surface->sizlBitmap.cy == Capture->Picture->Height;
}

/* Draws the picture over rows that hold the bitmap of the window */
static
VOID
W32kDrawPicture(
    _In_ const W32K_WINDOW_PICTURE *Picture,
    _Inout_ PVOID Bits,
    _In_ LONG Delta)
{
    const ULONG *Above = Picture->Pixels;
    PULONG Line;
    ULONG Row;
    ULONG Column;

    ASSERT(Bits != NULL);
    ASSERT(Delta > 0);
    ASSERT((ULONG)Delta >= Picture->Width * sizeof(ULONG));

    for (Row = 0; Row < Picture->Height; Row++, Above += Picture->Width)
    {
        Line = (PULONG)((PUCHAR)Bits + (LONG_PTR)Row * Delta);
        for (Column = 0; Column < Picture->Width; Column++)
            Line[Column] = W32kPixelOver(Line[Column], Above[Column]);
    }
}

VOID
W32kDrawCapturedPicture(
    _In_ const W32K_CAPTURE *Capture,
    _Inout_ SURFOBJ *Copy)
{
    ASSERT(Capture->Picture != NULL);
    ASSERT(Copy->iBitmapFormat == BMF_32BPP);
    ASSERT((ULONG)Copy->sizlBitmap.cx == Capture->Picture->Width);
    ASSERT((ULONG)Copy->sizlBitmap.cy == Capture->Picture->Height);

    W32kDrawPicture(Capture->Picture, Copy->pvScan0, Copy->lDelta);
}

COLORREF
W32kCapturedPixel(
    _In_ const W32K_CAPTURE *Capture,
    _In_ const SURFOBJ *Surface,
    _In_ const POINT *Pixel)
{
    const W32K_WINDOW_PICTURE *Picture = Capture->Picture;
    ULONG Color;

    ASSERT(W32kIsPictureOf(Capture, Surface));
    ASSERT(Pixel->x >= 0 && (ULONG)Pixel->x < Picture->Width);
    ASSERT(Pixel->y >= 0 && (ULONG)Pixel->y < Picture->Height);

    Color = *((const ULONG *)((const UCHAR *)Surface->pvScan0 + (LONG_PTR)Pixel->y * Surface->lDelta) + Pixel->x);
    if (!W32kRgnPtIn(&Capture->Covered, Pixel->x, Pixel->y))
        Color = W32kPixelOver(Color, Picture->Pixels[(SIZE_T)Pixel->y * Picture->Width + Pixel->x]);
    return RGB((Color >> 16) & 255, (Color >> 8) & 255, Color & 255);
}

/* Copies Area, relative to the top-level window, of the window's bitmap with the picture over it. The area of a
 * mirrored window is copied in the order of its own coordinates */
static
BOOLEAN
W32kBlitPicture(
    _In_ PW32K_WINDOW TopLevel,
    _In_ const W32K_WINDOW_PICTURE *Picture,
    _In_ HDC Target,
    _In_ const RECT *Area,
    _In_ BOOLEAN Mirrored)
{
    const SURFOBJ *Backing = NULL;
    PW32K_BITMAP Bitmap;
    SURFOBJ *Copy;
    HBITMAP Handle;
    HGDIOBJ Previous;
    HDC Memory;
    SIZE_T Pitch = Picture->Width * sizeof(ULONG);
    ULONG Row;
    BOOL Copied = FALSE;
    BOOL Deleted;

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Area->left <= Area->right);
    ASSERT(Area->top <= Area->bottom);

    Bitmap = W32kCreateBitmapObject((LONG)Picture->Width, (LONG)Picture->Height, 32, 0, &Handle);
    if (Bitmap == NULL)
        return FALSE;
    Copy = &Bitmap->Surface.SurfObj;
    ASSERT(Copy->lDelta > 0);
    ASSERT((SIZE_T)Copy->lDelta >= Pitch);
    if (TopLevel->Redirection != NULL && TopLevel->Redirection->Surface != NULL &&
        TopLevel->Redirection->Width == (LONG)Picture->Width && TopLevel->Redirection->Height == (LONG)Picture->Height)
    {
        Backing = &TopLevel->Redirection->Surface->SurfObj;
        ASSERT(Backing->iBitmapFormat == BMF_32BPP);
    }
    for (Row = 0; Row < Picture->Height; Row++)
    {
        if (Backing != NULL)
        {
            RtlCopyMemory((PUCHAR)Copy->pvScan0 + (LONG_PTR)Row * Copy->lDelta,
                          (const UCHAR *)Backing->pvScan0 + (LONG_PTR)Row * Backing->lDelta, Pitch);
        }
        else
        {
            RtlZeroMemory((PUCHAR)Copy->pvScan0 + (LONG_PTR)Row * Copy->lDelta, Pitch);
        }
    }
    W32kDrawPicture(Picture, Copy->pvScan0, Copy->lDelta);
    W32kDereferenceGdiObject(Bitmap);

    Memory = NtGdiCreateCompatibleDC(Target);
    Previous = Memory != NULL ? NtGdiSelectBitmap(Memory, Handle) : NULL;
    if (Previous != NULL)
    {
        if (Mirrored)
            NtGdiSetLayout(Memory, -1, LAYOUT_RTL);
        Copied = NtGdiBitBlt(Target, 0, 0, Area->right - Area->left, Area->bottom - Area->top, Memory,
                             Mirrored ? (LONG)Picture->Width - Area->right : Area->left, Area->top, SRCCOPY, CLR_INVALID, 0);
        NtGdiSelectBitmap(Memory, (HBITMAP)Previous);
    }
    if (Memory != NULL)
    {
        Deleted = NtGdiDeleteObjectApp(Memory);
        ASSERT(Deleted);
    }
    Deleted = NtGdiDeleteObjectApp(Handle);
    ASSERT(Deleted);
    return Copied != FALSE;
}

/* Prints a window as it is on screen, with its frame, the frames of any kind in it and its DirectComposition visuals;
 * a child window is cut out of its top-level window. Leaves the user lock while the compositor draws */
BOOLEAN
W32kPrintComposedWindow(
    _In_ PW32K_WINDOW Window,
    _In_ HDC Target,
    _In_ BOOLEAN ClientOnly)
{
    PW32K_COMPOSE_SESSION State = W32kComposeState();
    PW32K_WINDOW TopLevel = W32kRedirectionTopLevel(Window);
    PW32K_WINDOW_PICTURE Picture = NULL;
    W32K_PICTURE_NEED Need;
    BOOLEAN Printed = FALSE;
    RECT Area;
    ULONG Try;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());

    /* A frame merged during the first try is in the bitmap now, below drawing that its picture would cover */
    for (Try = 0; Try < 2 && (Picture == NULL || Picture->Merges != State->Merges); Try++)
    {
        W32kReleasePicture(Picture);
        if (TopLevel == NULL || !W32kIsPictureReadable(State, TopLevel))
            return FALSE;
        RtlZeroMemory(&Need, sizeof(Need));
        Need.TopLevel = TopLevel;
        Need.Content = DWM_READ_VISUALS;
        if (W32kHasDxContent(TopLevel->Redirection) && !W32kIsFrameMerged(&TopLevel->Redirection->Dx))
            Need.Content |= DWM_READ_CLIENT;
        Picture = W32kRequestPicture(State, &Need);
        if (Picture == NULL)
            return FALSE;
        TopLevel = W32kWindowAlive(Window) ? W32kRedirectionTopLevel(Window) : NULL;
    }
    if (TopLevel != NULL && W32kWindowHandle(TopLevel) == Picture->Window && TopLevel->DisplayAffinity == WDA_NONE &&
        (ULONG)(TopLevel->WindowRect.right - TopLevel->WindowRect.left) == Picture->Width &&
        (ULONG)(TopLevel->WindowRect.bottom - TopLevel->WindowRect.top) == Picture->Height)
    {
        Area = ClientOnly ? Window->ClientRect : Window->WindowRect;
        W32kOffsetRect(&Area, -TopLevel->WindowRect.left, -TopLevel->WindowRect.top);
        Printed = W32kBlitPicture(TopLevel, Picture, Target, &Area, (Window->ExStyle & WS_EX_LAYOUTRTL) != 0);
    }
    W32kReleasePicture(Picture);
    return Printed;
}
