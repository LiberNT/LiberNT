/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     The redirection bitmap each top-level window draws into while a compositor is attached
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "userp.h"
#include "composep.h"
#include "dpivirt.h"

#define W32K_REDIRECTION_BPP 4

PW32K_WINDOW
W32kRedirectionTopLevel(
    _In_ PW32K_WINDOW Window)
{
    PW32K_WINDOW Current;

    ASSERT(W32kIsUserLocked());

    if (Window->Flags & W32K_WINDOW_DESKTOP)
        return NULL;
    for (Current = Window; Current->Parent != NULL; Current = Current->Parent)
    {
        if (Current->Parent->Flags & W32K_WINDOW_DESKTOP)
            return Current;
    }
    return NULL;
}

/* Whether a compositor shows the window, now or once one attaches */
BOOLEAN
W32kIsComposableTopLevel(
    _In_ PW32K_WINDOW TopLevel)
{
    PW32K_COMPOSE_SESSION State = W32kComposeState();

    ASSERT(W32kIsUserLocked());
    ASSERT(TopLevel->Parent != NULL);
    ASSERT(TopLevel->Parent->Flags & W32K_WINDOW_DESKTOP);

    if (TopLevel->Thread == NULL)
        return FALSE;
    if (TopLevel->Flags & W32K_WINDOW_KERNEL_DESTROYED)
        return FALSE;
    /* FIXME: the compositor's own windows are not redirected, so what it presents through them reaches the primary surface */
    return TopLevel->Thread->Process->Process != State->Compositor;
}

BOOLEAN
W32kIsComposedTopLevel(
    _In_ PW32K_WINDOW TopLevel)
{
    return W32kIsCompositorAttached() && W32kIsComposableTopLevel(TopLevel);
}

BOOLEAN
W32kIsRedirectedTopLevel(
    _In_ PW32K_WINDOW TopLevel)
{
    return W32kIsComposedTopLevel(TopLevel) && !(TopLevel->ExStyle & WS_EX_NOREDIRECTIONBITMAP);
}

static
VOID
NTAPI
W32kCleanupRedirectionSurface(
    _Inout_ PW32K_GDI_OBJECT Object)
{
    PW32K_SURFACE Surface = CONTAINING_RECORD(Object, W32K_SURFACE, Header);
    NTSTATUS Status;

    PAGED_CODE();
    ASSERT(Surface->Redirection == NULL);
    ASSERT(Surface->OwnedBits == NULL);
    ASSERT(Surface->SurfObj.pvBits != NULL);

    Status = MmUnmapViewInSessionSpace(Surface->SurfObj.pvBits);
    ASSERT(NT_SUCCESS(Status));
    Surface->SurfObj.pvBits = NULL;
    Surface->SurfObj.pvScan0 = NULL;
}

static
BOOLEAN
W32kRedirectionGeometry(
    _In_ LONG Width,
    _In_ LONG Height,
    _Out_ PULONG Stride,
    _Out_ PSIZE_T Bytes)
{
    ULONGLONG Total;

    *Stride = 0;
    *Bytes = 0;
    if (Width <= 0 || Height <= 0 || (ULONG)Width > MAXLONG / W32K_REDIRECTION_BPP)
        return FALSE;
    Total = (ULONGLONG)(ULONG)Width * W32K_REDIRECTION_BPP * (ULONG)Height;
    if (Total > MAXULONG)
        return FALSE;
    *Stride = (ULONG)Width * W32K_REDIRECTION_BPP;
    *Bytes = (SIZE_T)Total;
    return TRUE;
}

/* The compositor holds the picture of a window in one texture */
BOOLEAN
W32kSurfaceHoldsSize(
    _In_ LONG Width,
    _In_ LONG Height)
{
    return Width <= W32K_DX_LAYER_DIMENSION_LIMIT && Height <= W32K_DX_LAYER_DIMENSION_LIMIT;
}

/* Only a top-level window has an affinity, which covers the pictures of its children */
static
BOOLEAN
W32kIsPictureProtected(
    _In_ PW32K_WINDOW Window)
{
    PW32K_WINDOW TopLevel = W32kRedirectionTopLevel(Window);

    return TopLevel != NULL && TopLevel->DisplayAffinity != WDA_NONE;
}

static
PW32K_SURFACE
W32kCreateRedirectionSurface(
    _In_ PW32K_WINDOW Window,
    _In_ LONG Width,
    _In_ LONG Height,
    _Out_ PVOID *Section,
    _Out_ PULONG Stride,
    _Out_ HSURF *Handle)
{
    OBJECT_ATTRIBUTES Attributes;
    LARGE_INTEGER SectionSize;
    HANDLE SectionHandle;
    PW32K_SURFACE Surface;
    PVOID View = NULL;
    SIZE_T ViewSize;
    SIZE_T Bytes;
    HBITMAP Bitmap;
    SIZEL Size;
    NTSTATUS Status;

    PAGED_CODE();

    *Section = NULL;
    *Handle = NULL;
    if (!W32kSurfaceHoldsSize(Width, Height) || !W32kRedirectionGeometry(Width, Height, Stride, &Bytes))
        return NULL;

    /* TODO: the device bitmap the display driver creates for a redirection (DrvCreateDeviceBitmapEx with CDBEX_REDIRECTION), shared with the compositor; a pagefile section stands in */
    SectionSize.QuadPart = (LONGLONG)Bytes;
    /* The compositor opens the section by pointer, which only an object that was inserted allows */
    InitializeObjectAttributes(&Attributes, NULL, OBJ_KERNEL_HANDLE, NULL, NULL);
    Status = ZwCreateSection(&SectionHandle, SECTION_ALL_ACCESS, &Attributes, &SectionSize, PAGE_READWRITE, SEC_COMMIT, NULL);
    if (!NT_SUCCESS(Status))
        return NULL;
    Status = ObReferenceObjectByHandle(SectionHandle, SECTION_ALL_ACCESS, MmSectionObjectType, KernelMode, Section, NULL);
    ZwClose(SectionHandle);
    if (!NT_SUCCESS(Status))
    {
        *Section = NULL;
        return NULL;
    }
    ViewSize = Bytes;
    Status = MmMapViewInSessionSpace(*Section, &View, &ViewSize);
    if (!NT_SUCCESS(Status))
    {
        ObDereferenceObject(*Section);
        *Section = NULL;
        return NULL;
    }
    ASSERT(ViewSize >= Bytes);

    Size.cx = Width;
    Size.cy = Height;
    Bitmap = EngCreateBitmap(Size, (LONG)*Stride, BMF_32BPP, BMF_TOPDOWN | BMF_NOZEROINIT, View);
    Surface = Bitmap != NULL ? W32kReferenceGdiHandle((HANDLE)Bitmap, W32kGdiTypeSurface) : NULL;
    if (Surface == NULL)
    {
        if (Bitmap != NULL)
            EngDeleteSurface((HSURF)Bitmap);
        Status = MmUnmapViewInSessionSpace(View);
        ASSERT(NT_SUCCESS(Status));
        ObDereferenceObject(*Section);
        *Section = NULL;
        return NULL;
    }
    ASSERT(Surface->SurfObj.pvBits == View);
    ASSERT(Surface->SurfObj.lDelta == (LONG)*Stride);
    ASSERT(Surface->BitmapCleanup == NULL);
    ASSERT(Surface->Redirection == NULL);
    Surface->BitmapCleanup = W32kCleanupRedirectionSurface;
    Surface->Protected = W32kIsPictureProtected(Window);
    WritePointerRelease((PVOID volatile *)&Surface->WindowProcessId, PsGetThreadProcessId(Window->Thread->Thread));
    ASSERT(Surface->WindowProcessId != NULL);
    *Handle = (HSURF)Bitmap;
    return Surface;
}

static
VOID
W32kDestroyRedirectionSurface(
    _Inout_ PW32K_COMPOSE_SESSION State,
    _Inout_ PW32K_SURFACE Surface,
    _In_ HSURF Handle)
{
    BOOLEAN Deleted;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());

    W32kLockDamage(State);
    Surface->Redirection = NULL;
    W32kUnlockDamage(State);
    Deleted = EngDeleteSurface(Handle);
    ASSERT(Deleted);
    W32kDereferenceGdiObject(Surface);
}

static
VOID
W32kCopyRedirectionBits(
    _In_ const W32K_SURFACE *Source,
    _Inout_ PW32K_SURFACE Target)
{
    const UCHAR *From = Source->SurfObj.pvBits;
    PUCHAR To = Target->SurfObj.pvBits;
    LONG Rows = min(Source->SurfObj.sizlBitmap.cy, Target->SurfObj.sizlBitmap.cy);
    SIZE_T Bytes = (SIZE_T)min(Source->SurfObj.sizlBitmap.cx, Target->SurfObj.sizlBitmap.cx) * W32K_REDIRECTION_BPP;
    LONG Row;

    ASSERT(Source->SurfObj.iBitmapFormat == BMF_32BPP);
    ASSERT(Target->SurfObj.iBitmapFormat == BMF_32BPP);
    ASSERT(Source->SurfObj.lDelta > 0);
    ASSERT(Target->SurfObj.lDelta > 0);

    /* FIXME: the kept pixels stay at the top left, also for a window mirrored by WS_EX_LAYOUTRTL */
    for (Row = 0; Row < Rows; Row++)
        RtlCopyMemory(To + (SIZE_T)Row * (ULONG)Target->SurfObj.lDelta, From + (SIZE_T)Row * (ULONG)Source->SurfObj.lDelta,
                      Bytes);
}

ULONG
W32kNextRedirectionGeneration(
    _Inout_ PW32K_COMPOSE_SESSION State)
{
    ULONG Generation = State->NextGeneration;

    ASSERT(Generation != 0);
    State->NextGeneration++;
    if (State->NextGeneration == 0)
        State->NextGeneration = 1;
    return Generation;
}

static
BOOLEAN
W32kAllocateSurfaceId(
    _Inout_ PW32K_COMPOSE_SESSION State,
    _Out_ PULONG SurfaceId)
{
    ULONG Index;

    for (Index = 0; Index < DWM_MAX_SURFACES; Index++)
    {
        if (State->Surfaces[Index] == NULL)
        {
            *SurfaceId = Index;
            return TRUE;
        }
    }
    *SurfaceId = 0;
    return FALSE;
}

static
PW32K_REDIRECTION
W32kCreateCompositionEntry(
    _Inout_ PW32K_COMPOSE_SESSION State,
    _Inout_ PW32K_WINDOW Window,
    _In_ BOOLEAN Child)
{
    PW32K_REDIRECTION Redirection;
    ULONG SurfaceId;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Window->Redirection == NULL);

    if (!W32kAllocateSurfaceId(State, &SurfaceId))
        return NULL;
    Redirection = ExAllocatePoolZero(PagedPool, sizeof(*Redirection), W32K_TAG_COMPOSE);
    if (Redirection == NULL)
        return NULL;
    Redirection->Window = Window;
    Redirection->SurfaceId = SurfaceId;
    Redirection->Child = Child;
    Redirection->Motion.ToAlpha = 255;
    Redirection->Motion.Minimized = (Window->Style & WS_MINIMIZE) != 0;
    Redirection->Motion.Maximized = (Window->Style & WS_MAXIMIZE) != 0;
    InsertTailList(&State->Redirections, &Redirection->Link);
    State->Surfaces[SurfaceId] = Redirection;
    Window->Redirection = Redirection;
    return Redirection;
}

PW32K_REDIRECTION
W32kGetCompositionEntry(
    _Inout_ PW32K_WINDOW TopLevel)
{
    PW32K_COMPOSE_SESSION State = W32kComposeState();
    PW32K_REDIRECTION Redirection = TopLevel->Redirection;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(W32kIsComposableTopLevel(TopLevel));

    if (Redirection == NULL)
        return W32kCreateCompositionEntry(State, TopLevel, FALSE);
    ASSERT(Redirection->Window == TopLevel);
    W32kUpdateRedirectionParent(State, Redirection);
    ASSERT(TopLevel->Redirection == Redirection);
    ASSERT(!Redirection->Child);
    return Redirection;
}

PW32K_REDIRECTION
W32kGetChildFrameEntry(
    _Inout_ PW32K_WINDOW Window,
    _In_ PW32K_WINDOW TopLevel)
{
    PW32K_COMPOSE_SESSION State = W32kComposeState();

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Window != TopLevel);
    ASSERT(W32kRedirectionTopLevel(Window) == TopLevel);
    ASSERT(W32kIsComposableTopLevel(TopLevel));

    if (Window->Redirection != NULL)
        W32kUpdateRedirectionParent(State, Window->Redirection);
    if (Window->Redirection != NULL)
        return Window->Redirection;
    return W32kMayAddChildFrame(State, TopLevel) ? W32kCreateCompositionEntry(State, Window, TRUE) : NULL;
}

static
VOID
W32kAddShownDamage(
    _Inout_ PW32K_COMPOSE_SESSION State,
    _In_ PW32K_REDIRECTION Redirection)
{
    RECTL Shown;

    W32kLockDamage(State);
    if (Redirection->Shown)
    {
        Shown.left = Redirection->ShownRect.left;
        Shown.top = Redirection->ShownRect.top;
        Shown.right = Redirection->ShownRect.right;
        Shown.bottom = Redirection->ShownRect.bottom;
        W32kAddDamageLocked(State, &Shown, FALSE);
    }
    W32kUnlockDamage(State);
}

/* No GDI drawing leaves this pixel, because its alpha is not zero */
#define W32K_PRINT_UNPAINTED 0x01FE01FDUL

static
VOID
W32kDropPrintSurface(
    _Inout_ PW32K_COMPOSE_SESSION State,
    _Inout_ PW32K_REDIRECTION Redirection)
{
    PW32K_SURFACE Surface = Redirection->PrintSurface;
    HSURF Handle = Redirection->PrintHandle;
    PVOID Section = Redirection->PrintSection;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());

    if (Surface == NULL)
    {
        ASSERT(Section == NULL);
        return;
    }
    Redirection->PrintSurface = NULL;
    Redirection->PrintHandle = NULL;
    Redirection->PrintSection = NULL;
    W32kReleaseRedirectedDces(Surface);
    W32kDestroyRedirectionSurface(State, Surface, Handle);
    ObDereferenceObject(Section);
}

/* Until W32kEndWindowPrint the window draws into a surface of its own instead of the picture UpdateLayeredWindow gave it */
BOOLEAN
W32kBeginWindowPrint(
    _Inout_ PW32K_WINDOW TopLevel)
{
    PW32K_REDIRECTION Redirection = TopLevel->Redirection;
    PULONG Pixels;
    ULONG Stride;
    SIZE_T Index;
    SIZE_T Count;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());

    if (!(TopLevel->Flags & W32K_WINDOW_LAYERED_DRAWN) || Redirection == NULL || Redirection->Surface == NULL ||
        Redirection->PrintSurface != NULL)
        return FALSE;
    Redirection->PrintSurface = W32kCreateRedirectionSurface(Redirection->Window, Redirection->Width, Redirection->Height,
                                                             &Redirection->PrintSection, &Stride,
                                                             &Redirection->PrintHandle);
    if (Redirection->PrintSurface == NULL)
        return FALSE;
    Pixels = Redirection->PrintSurface->SurfObj.pvBits;
    Count = (SIZE_T)Stride / sizeof(ULONG) * (ULONG)Redirection->Height;
    for (Index = 0; Index < Count; Index++)
        Pixels[Index] = W32K_PRINT_UNPAINTED;
    W32kChangeRedirectionParentInDces(TopLevel);
    return TRUE;
}

/* What the window painted goes into its picture; the rest prints black */
VOID
W32kFinishWindowPaint(
    _Inout_ PW32K_WINDOW TopLevel)
{
    PW32K_REDIRECTION Redirection = TopLevel->Redirection;
    PW32K_SURFACE Print;
    PW32K_SURFACE Picture;
    RECTL Painted = { 0 };
    RECTL Pixel;
    PULONG From;
    PULONG To;
    LONG Width;
    LONG Height;
    LONG X;
    LONG Y;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());

    if (Redirection == NULL || Redirection->PrintSurface == NULL)
        return;
    Print = Redirection->PrintSurface;
    Picture = Redirection->Surface;
    Width = Picture != NULL ? min(Print->SurfObj.sizlBitmap.cx, Picture->SurfObj.sizlBitmap.cx) : 0;
    Height = Picture != NULL ? min(Print->SurfObj.sizlBitmap.cy, Picture->SurfObj.sizlBitmap.cy) : 0;
    for (Y = 0; Y < Print->SurfObj.sizlBitmap.cy; Y++)
    {
        From = (PULONG)((PUCHAR)Print->SurfObj.pvBits + (SIZE_T)Y * (ULONG)Print->SurfObj.lDelta);
        To = Y < Height ? (PULONG)((PUCHAR)Picture->SurfObj.pvBits + (SIZE_T)Y * (ULONG)Picture->SurfObj.lDelta) : NULL;
        for (X = 0; X < Print->SurfObj.sizlBitmap.cx; X++)
        {
            if (From[X] == W32K_PRINT_UNPAINTED)
            {
                From[X] = 0;
                continue;
            }
            if (To == NULL || X >= Width)
                continue;
            To[X] = From[X];
            Pixel.left = X;
            Pixel.top = Y;
            Pixel.right = X + 1;
            Pixel.bottom = Y + 1;
            W32kUnionRectl(&Painted, &Pixel);
        }
    }
    if (Painted.left < Painted.right)
        W32kCompositionSurfaceDrawn(&Picture->SurfObj, &Painted);
}

BOOLEAN
W32kIsWindowPrinting(
    _In_ PW32K_WINDOW TopLevel)
{
    ASSERT(W32kIsUserLocked());
    return TopLevel->Redirection != NULL && TopLevel->Redirection->PrintSurface != NULL;
}

VOID
W32kEndWindowPrint(
    _Inout_ PW32K_WINDOW TopLevel)
{
    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());

    if (TopLevel->Redirection == NULL || TopLevel->Redirection->PrintSurface == NULL)
        return;
    W32kDropPrintSurface(W32kComposeState(), TopLevel->Redirection);
    W32kChangeRedirectionParentInDces(TopLevel);
}

VOID
W32kReleaseHeldPicture(
    _Inout_ PW32K_REDIRECTION Redirection)
{
    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());

    if (Redirection->Held.Section == NULL)
        return;
    ObDereferenceObject(Redirection->Held.Section);
    RtlZeroMemory(&Redirection->Held, sizeof(Redirection->Held));
    Redirection->WholeDamaged = TRUE;
}

BOOLEAN
W32kAwaitsPaint(
    _In_ const W32K_REDIRECTION *Redirection)
{
    return Redirection->OpenPaints != 0 || W32kTreeAwaitsPaint(Redirection->Window);
}

/* Whether a WM_PAINT for the size of the bitmap ended without drawing the content, which may still come */
static
BOOLEAN
W32kAwaitsLateContent(
    _In_ PW32K_REDIRECTION Redirection,
    _In_ ULONGLONG Now)
{
    PW32K_HELD_PICTURE Held = &Redirection->Held;
    PW32K_COMPOSE_SESSION State = W32kComposeState();
    BOOLEAN Drawn;

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Held->Section != NULL);

    if (!Held->Painted || (LONGLONG)(Now - Held->PaintedAt) >= W32K_LATE_CONTENT_TIME)
        return FALSE;
    W32kLockDamage(State);
    Drawn = Held->ContentDrawn;
    W32kUnlockDamage(State);
    return !Drawn;
}

/* The next size is already invalid here, so a finished WM_PAINT counts and not the update region */
static
BOOLEAN
W32kHasFinishedSize(
    _In_ PW32K_REDIRECTION Redirection,
    _In_ ULONGLONG Now)
{
    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Redirection->Held.Section != NULL);

    if (Redirection->OpenPaints != 0)
        return FALSE;
    if (!Redirection->Held.Painted)
        return !W32kTreeAwaitsPaint(Redirection->Window);
    return !W32kAwaitsLateContent(Redirection, Now);
}

static
VOID
W32kExpectContent(
    _Inout_ PW32K_REDIRECTION Redirection)
{
    PW32K_HELD_PICTURE Held = &Redirection->Held;
    PW32K_COMPOSE_SESSION State = W32kComposeState();
    PW32K_WINDOW Window = Redirection->Window;

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Held->Section != NULL);

    Held->Painted = FALSE;
    Held->NextWindow = Window->WindowRect;
    Held->NextClient = Window->ClientRect;
    W32kLockDamage(State);
    Held->Content.left = Window->ClientRect.left - Window->WindowRect.left;
    Held->Content.top = Window->ClientRect.top - Window->WindowRect.top;
    Held->Content.right = Window->ClientRect.right - Window->WindowRect.left;
    Held->Content.bottom = Window->ClientRect.bottom - Window->WindowRect.top;
    Held->ContentDrawn = FALSE;
    W32kUnlockDamage(State);
}

/* Returns whether the frame still shows the picture from before the window got its size */
BOOLEAN
W32kRefreshHeldPicture(
    _Inout_ PW32K_REDIRECTION Redirection,
    _In_ ULONGLONG Now)
{
    PW32K_HELD_PICTURE Held = &Redirection->Held;

    ASSERT(W32kIsUserLockedExclusive());

    if (Held->Section == NULL)
        return FALSE;
    ASSERT(!Redirection->Child);
    /* A window can get its bitmap after the frame took its time */
    if ((LONGLONG)(Now - Held->Since) < W32K_HELD_PICTURE_TIME && (Redirection->Window->Style & WS_VISIBLE) &&
        !(Redirection->Window->Style & WS_MINIMIZE) && !W32kHasDxContent(Redirection) &&
        (W32kAwaitsPaint(Redirection) || W32kAwaitsLateContent(Redirection, Now)))
    {
        return TRUE;
    }
    W32kReleaseHeldPicture(Redirection);
    return FALSE;
}

/* TRUE when the caller's old bitmap stays as the held picture of the window */
static
BOOLEAN
W32kHoldPicture(
    _Inout_ PW32K_REDIRECTION Redirection)
{
    PW32K_HELD_PICTURE Held = &Redirection->Held;
    PW32K_WINDOW Window = Redirection->Window;
    RECT Place = Redirection->ShownRect;
    RECT Client = Redirection->ShownClient;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Redirection->Section != NULL);

    if (Held->Section != NULL)
    {
        if (!W32kHasFinishedSize(Redirection, KeQueryInterruptTime()))
        {
            W32kExpectContent(Redirection);
            return FALSE;
        }
        /* The window finished this size, although no frame showed it yet: it takes the place of the older picture */
        Place = Held->NextWindow;
        Client = Held->NextClient;
        W32kReleaseHeldPicture(Redirection);
    }
    if (!W32kIsCompositorAttached() || Redirection->Child || !Redirection->Shown || Redirection->UpdateId == 0 ||
        !(Window->Style & WS_VISIBLE) || (Window->Style & WS_MINIMIZE) || (Window->ExStyle & WS_EX_LAYERED) ||
        (Window->Flags & W32K_WINDOW_CLOAKED) || W32kHasDxContent(Redirection) ||
        W32kNextChildFrame(Window, NULL) != NULL || W32kIsMinimizing(Redirection))
    {
        return FALSE;
    }
    if (Place.right - Place.left != Redirection->Width || Place.bottom - Place.top != Redirection->Height)
    {
        return FALSE;
    }
    Held->Section = Redirection->Section;
    Held->Generation = Redirection->Generation;
    Held->Stride = Redirection->Stride;
    Held->Width = Redirection->Width;
    Held->Height = Redirection->Height;
    Held->UpdateId = Redirection->UpdateId;
    Held->PreviousUpdateId = Redirection->PreviousUpdateId;
    Held->PublishedDirty = Redirection->PublishedDirty;
    Held->Dirty = Redirection->Dirty;
    Held->WindowRect = Place;
    Held->ClientRect = Client;
    Held->Since = KeQueryInterruptTime();
    W32kExpectContent(Redirection);
    return TRUE;
}

static
PW32K_REDIRECTION
W32kPaintedRedirection(
    _In_ PW32K_WINDOW Window)
{
    PW32K_WINDOW TopLevel = W32kRedirectionTopLevel(Window);

    ASSERT(W32kIsUserLockedExclusive());
    return TopLevel != NULL ? TopLevel->Redirection : NULL;
}

VOID
W32kCompositionPaintOpened(
    _In_ PW32K_WINDOW Window)
{
    PW32K_REDIRECTION Redirection = W32kPaintedRedirection(Window);

    if (Redirection == NULL || Redirection->OpenPaints == MAXULONG)
        return;
    if (Redirection->OpenPaints++ == 0 && Redirection->PaintSince == 0)
        Redirection->PaintSince = KeQueryInterruptTime();
}

VOID
W32kCompositionPaintClosed(
    _In_ PW32K_WINDOW Window)
{
    PW32K_REDIRECTION Redirection = W32kPaintedRedirection(Window);
    PW32K_COMPOSE_SESSION State = W32kComposeState();

    /* A program can call EndPaint without BeginPaint, or after the window changed its parent */
    if (Redirection == NULL || Redirection->OpenPaints == 0)
        return;
    if (--Redirection->OpenPaints != 0)
        return;
    if (Redirection->Held.Section != NULL)
    {
        Redirection->Held.Painted = TRUE;
        Redirection->Held.PaintedAt = KeQueryInterruptTime();
    }
    W32kLockDamage(State);
    W32kAddDamageLocked(State, NULL, FALSE);
    W32kUnlockDamage(State);
}

static
BOOLEAN
W32kDropRedirectionBitmap(
    _Inout_ PW32K_COMPOSE_SESSION State,
    _Inout_ PW32K_REDIRECTION Redirection)
{
    PW32K_SURFACE Surface = Redirection->Surface;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());

    W32kDropPrintSurface(State, Redirection);
    W32kReleaseHeldPicture(Redirection);
    if (Surface == NULL)
    {
        ASSERT(Redirection->Section == NULL);
        return FALSE;
    }
    W32kForgetMergedFrames(State, Redirection->Window);
    W32kReleaseRedirectedDces(Surface);
    W32kDestroyRedirectionSurface(State, Surface, Redirection->Handle);
    ObDereferenceObject(Redirection->Section);
    Redirection->Surface = NULL;
    Redirection->Handle = NULL;
    Redirection->Section = NULL;
    Redirection->Width = 0;
    Redirection->Height = 0;
    Redirection->Stride = 0;
    Redirection->Generation = 0;
    Redirection->UpdateId = 0;
    Redirection->PreviousUpdateId = 0;
    RtlZeroMemory(&Redirection->Dirty, sizeof(Redirection->Dirty));
    RtlZeroMemory(&Redirection->PublishedDirty, sizeof(Redirection->PublishedDirty));
    return TRUE;
}

/* Gives an entry a bitmap of the size its window has, with what the old one shows of it */
static
VOID
W32kFitBitmap(
    _Inout_ PW32K_COMPOSE_SESSION State,
    _Inout_ PW32K_REDIRECTION Redirection)
{
    PW32K_WINDOW Window = Redirection->Window;
    PW32K_SURFACE OldSurface;
    HSURF OldHandle;
    PW32K_SURFACE Surface;
    PVOID OldSection;
    PVOID Section;
    HSURF Handle;
    ULONG Stride;
    LONG Width;
    LONG Height;
    RECTL Whole;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Window->Redirection == Redirection);
    ASSERT(!(Window->ExStyle & WS_EX_NOREDIRECTIONBITMAP));

    Width = Window->WindowRect.right - Window->WindowRect.left;
    Height = Window->WindowRect.bottom - Window->WindowRect.top;
    if (Redirection->Surface != NULL && Redirection->Width == Width && Redirection->Height == Height)
        return;
    if (Width <= 0 || Height <= 0)
        return;

    Surface = W32kCreateRedirectionSurface(Window, Width, Height, &Section, &Stride, &Handle);
    /* FIXME: a window whose new bitmap cannot be allocated keeps drawing into the bitmap of its previous size, or nowhere */
    if (Surface == NULL)
        return;

    OldSurface = Redirection->Surface;
    OldHandle = Redirection->Handle;
    OldSection = Redirection->Section;
    ASSERT((OldSurface == NULL) == (OldSection == NULL));
    if (OldSurface != NULL)
    {
        W32kCopyRedirectionBits(OldSurface, Surface);
        if (W32kHoldPicture(Redirection))
            OldSection = NULL;
    }
    ASSERT(State->Surfaces[Redirection->SurfaceId] == Redirection);

    Redirection->Surface = Surface;
    Redirection->Handle = Handle;
    Redirection->Section = Section;
    Redirection->Width = Width;
    Redirection->Height = Height;
    Redirection->Stride = Stride;
    Redirection->Generation = W32kNextRedirectionGeneration(State);

    Whole.left = 0;
    Whole.top = 0;
    Whole.right = Width;
    Whole.bottom = Height;
    W32kLockDamage(State);
    Surface->Redirection = Redirection;
    RtlZeroMemory(&Redirection->Dirty, sizeof(Redirection->Dirty));
    if (OldSurface != NULL)
        Redirection->Dirty = Whole;
    W32kAddDamageLocked(State, NULL, FALSE);
    W32kUnlockDamage(State);

    if (OldSurface != NULL)
    {
        W32kChangeRedirectionParentInDces(Window);
        W32kReleaseRedirectedDces(OldSurface);
        W32kDestroyRedirectionSurface(State, OldSurface, OldHandle);
        if (OldSection != NULL)
            ObDereferenceObject(OldSection);
    }
}

PW32K_REDIRECTION
W32kEnsureRedirectionBitmap(
    _Inout_ PW32K_WINDOW TopLevel)
{
    PW32K_COMPOSE_SESSION State = W32kComposeState();
    PW32K_REDIRECTION Redirection = TopLevel->Redirection;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Redirection == NULL || Redirection->Window == TopLevel);

    if (!W32kIsComposableTopLevel(TopLevel))
    {
        if (Redirection != NULL)
            W32kDeleteRedirection(State, Redirection);
        return NULL;
    }
    Redirection = W32kGetCompositionEntry(TopLevel);
    if (Redirection == NULL)
        return NULL;
    if (TopLevel->ExStyle & WS_EX_NOREDIRECTIONBITMAP)
    {
        if (W32kDropRedirectionBitmap(State, Redirection))
            W32kAddShownDamage(State, Redirection);
        return Redirection;
    }
    W32kFitBitmap(State, Redirection);
    return Redirection;
}

VOID
W32kFitLayerBitmap(
    _Inout_ PW32K_COMPOSE_SESSION State,
    _Inout_ PW32K_REDIRECTION Redirection)
{
    ASSERT(Redirection->Child);
    ASSERT(Redirection->Held.Section == NULL);
    W32kFitBitmap(State, Redirection);
}

/* The entry stays only for a Direct3D frame */
VOID
W32kDropLayerBitmap(
    _Inout_ PW32K_COMPOSE_SESSION State,
    _Inout_ PW32K_REDIRECTION Redirection)
{
    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Redirection->Child);

    if (!W32kHasDxContent(Redirection))
    {
        W32kDeleteRedirection(State, Redirection);
        return;
    }
    if (W32kDropRedirectionBitmap(State, Redirection))
        W32kAddShownDamage(State, Redirection);
    Redirection->WholeDamaged = TRUE;
}

/* The Direct3D frame of a child window goes; its entry stays only for the bitmap of a layered window */
VOID
W32kReleaseChildFrame(
    _Inout_ PW32K_COMPOSE_SESSION State,
    _Inout_ PW32K_REDIRECTION Redirection)
{
    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Redirection->Child);

    if (Redirection->Surface == NULL)
    {
        W32kDeleteRedirection(State, Redirection);
        return;
    }
    W32kFreeDxSurface(State, Redirection);
    Redirection->WholeDamaged = TRUE;
}

/* Without a compositor the windows draw on the screen; what an entry holds then waits for the next one */
PW32K_REDIRECTION
W32kCreateOrGetRedirectionBitmap(
    _Inout_ PW32K_WINDOW Holder)
{
    PW32K_REDIRECTION Redirection = Holder->Redirection;

    ASSERT(W32kIsUserLockedExclusive());

    if (!W32kIsCompositorAttached())
        return NULL;
    if (W32kHasLayer(Holder))
    {
        W32kFitLayerBitmap(W32kComposeState(), Redirection);
        return Redirection;
    }
    /* A minimized window keeps the picture it had, for its animation and for its return */
    if ((Holder->Style & WS_MINIMIZE) && Redirection != NULL && !Redirection->Child && Redirection->Surface != NULL &&
        W32kIsComposableTopLevel(Holder))
    {
        return Redirection;
    }
    return W32kEnsureRedirectionBitmap(Holder);
}

PW32K_SURFACE
W32kRedirectionSurface(
    _In_ PW32K_REDIRECTION Redirection)
{
    ASSERT(W32kIsUserLocked());
    ASSERT(Redirection->Surface == NULL || Redirection->Surface->Redirection == Redirection);
    ASSERT(Redirection->PrintSurface == NULL || Redirection->PrintSurface->Redirection == NULL);
    return Redirection->PrintSurface != NULL ? Redirection->PrintSurface : Redirection->Surface;
}

VOID
W32kProtectWindowPicture(
    _In_ PW32K_WINDOW TopLevel)
{
    PW32K_COMPOSE_SESSION State = W32kComposeState();
    PW32K_REDIRECTION Redirection;
    PLIST_ENTRY Entry;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());

    for (Entry = State->Redirections.Flink; Entry != &State->Redirections; Entry = Entry->Flink)
    {
        Redirection = CONTAINING_RECORD(Entry, W32K_REDIRECTION, Link);
        if (W32kRedirectionTopLevel(Redirection->Window) != TopLevel)
            continue;
        if (Redirection->Surface != NULL)
            WriteRelease(&Redirection->Surface->Protected, TopLevel->DisplayAffinity != WDA_NONE);
        if (Redirection->PrintSurface != NULL)
            WriteRelease(&Redirection->PrintSurface->Protected, TopLevel->DisplayAffinity != WDA_NONE);
    }
}

/* The bitmap of a composed window for UpdateLayeredWindow, referenced; NULL if the window has none of its size */
PVOID
W32kReferenceLayerSurface(
    _Inout_ PW32K_WINDOW Window)
{
    PW32K_REDIRECTION Redirection;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());

    if (W32kUpdateLayer(Window))
        return W32kReferenceGdiHandle((HANDLE)Window->Redirection->Handle, W32kGdiTypeSurface);
    /* The picture a layered child keeps for the next compositor */
    Redirection = Window->Redirection;
    if (!W32kIsCompositorAttached() && Redirection != NULL && Redirection->Child && Redirection->Surface != NULL &&
        Redirection->Width == Window->WindowRect.right - Window->WindowRect.left &&
        Redirection->Height == Window->WindowRect.bottom - Window->WindowRect.top)
    {
        return W32kReferenceGdiHandle((HANDLE)Redirection->Handle, W32kGdiTypeSurface);
    }
    if (W32kRedirectionTopLevel(Window) != Window || !W32kIsComposableTopLevel(Window) ||
        (Window->ExStyle & WS_EX_NOREDIRECTIONBITMAP) ||
        (Window->DisplayAffinity != WDA_NONE && !W32kIsCompositorAttached()))
    {
        return NULL;
    }
    Redirection = W32kEnsureRedirectionBitmap(Window);
    if (Redirection == NULL || Redirection->Surface == NULL ||
        Redirection->Width != Window->WindowRect.right - Window->WindowRect.left ||
        Redirection->Height != Window->WindowRect.bottom - Window->WindowRect.top)
    {
        return NULL;
    }
    return W32kReferenceGdiHandle((HANDLE)Redirection->Handle, W32kGdiTypeSurface);
}

/* Input goes through a layered window where it shows nothing */
BOOLEAN
W32kIsLayerTransparentAt(
    _In_ PW32K_WINDOW Window,
    _In_ POINT Point)
{
    PW32K_SURFACE Surface;
    const ULONG *Row;
    ULONG Pixel;
    ULONG Dpi;
    LONG X;
    LONG Y;

    ASSERT(W32kIsUserLocked());

    if (!(Window->ExStyle & WS_EX_LAYERED) || !(Window->Flags & (W32K_WINDOW_LAYERED_INFO | W32K_WINDOW_LAYERED_DRAWN)))
        return FALSE;
    if ((Window->LayeredFlags & LWA_ALPHA) && Window->LayeredAlpha == 0)
        return TRUE;
    /* FIXME: only the pictures of UpdateLayeredWindow are tested, not what a window with a color key painted */
    if (!(Window->Flags & W32K_WINDOW_LAYERED_DRAWN) || Window->Redirection == NULL ||
        (!Window->LayeredPixelAlpha && !(Window->LayeredFlags & LWA_COLORKEY)))
    {
        return FALSE;
    }
    Surface = Window->Redirection->Surface;
    X = Point.x - Window->WindowRect.left;
    Y = Point.y - Window->WindowRect.top;
    Dpi = W32kWindowVirtualDpi(Window);
    if (Dpi != 0 && X >= 0 && Y >= 0)
    {
        X = W32kDpiMulDiv(X, W32K_DEFAULT_DPI, (LONG)Dpi);
        Y = W32kDpiMulDiv(Y, W32K_DEFAULT_DPI, (LONG)Dpi);
    }
    if (Surface == NULL || X < 0 || Y < 0 || X >= Surface->SurfObj.sizlBitmap.cx || Y >= Surface->SurfObj.sizlBitmap.cy)
        return FALSE;
    ASSERT(Surface->SurfObj.iBitmapFormat == BMF_32BPP);
    ASSERT(Surface->SurfObj.lDelta > 0);
    Row = (const ULONG *)((const UCHAR *)Surface->SurfObj.pvScan0 + (SIZE_T)Y * (ULONG)Surface->SurfObj.lDelta);
    Pixel = ReadULongNoFence((const volatile ULONG *)&Row[X]);
    if (Window->LayeredPixelAlpha && (Pixel & 0xFF000000) == 0)
        return TRUE;
    return (Window->LayeredFlags & LWA_COLORKEY) && (Pixel & 0x00FFFFFF) == W32kBgrxColorKey(Window->LayeredKey);
}

VOID
W32kDeleteRedirection(
    _Inout_ PW32K_COMPOSE_SESSION State,
    _Inout_ PW32K_REDIRECTION Redirection)
{
    PW32K_WINDOW Window = Redirection->Window;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Window->Redirection == Redirection);
    ASSERT(Redirection->SurfaceId < DWM_MAX_SURFACES);
    ASSERT(State->Surfaces[Redirection->SurfaceId] == Redirection);

    W32kDropPicture(State, Window);
    W32kEndMotion(State, Redirection);
    W32kFreeDxSurface(State, Redirection);
    W32kFreeDwmAttributes(Redirection);
    (VOID)W32kDropRedirectionBitmap(State, Redirection);
    ASSERT(Redirection->Surface == NULL);
    W32kAddShownDamage(State, Redirection);
    Window->Redirection = NULL;
    RemoveEntryList(&Redirection->Link);
    State->Surfaces[Redirection->SurfaceId] = NULL;
    ExFreePoolWithTag(Redirection, W32K_TAG_COMPOSE);
}

/* The compositor goes: what only the program can draw again waits for the next one, unless it is protected */
VOID
W32kParkRedirection(
    _Inout_ PW32K_COMPOSE_SESSION State,
    _Inout_ PW32K_REDIRECTION Redirection)
{
    PW32K_WINDOW Window = Redirection->Window;
    BOOLEAN Picture = Redirection->Surface != NULL && (Window->Flags & W32K_WINDOW_LAYERED_DRAWN) &&
                      !W32kIsPictureProtected(Window);

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(State->Surfaces[Redirection->SurfaceId] == Redirection);

    W32kEndMotion(State, Redirection);
    Redirection->Motion.Fading = FALSE;
    if (!W32kParkDxSurface(State, Redirection) && !Picture)
    {
        W32kDeleteRedirection(State, Redirection);
        return;
    }
    W32kDropPicture(State, Window);
    W32kFreeDwmAttributes(Redirection);
    if (!Picture)
    {
        (VOID)W32kDropRedirectionBitmap(State, Redirection);
    }
    else
    {
        W32kDropPrintSurface(State, Redirection);
        W32kReleaseHeldPicture(Redirection);
        W32kReleaseRedirectedDces(Redirection->Surface);
        Redirection->Generation = W32kNextRedirectionGeneration(State);
        Redirection->UpdateId = 0;
        Redirection->PreviousUpdateId = 0;
        RtlZeroMemory(&Redirection->PublishedDirty, sizeof(Redirection->PublishedDirty));
        W32kLockDamage(State);
        Redirection->Dirty.left = 0;
        Redirection->Dirty.top = 0;
        Redirection->Dirty.right = Redirection->Width;
        Redirection->Dirty.bottom = Redirection->Height;
        W32kUnlockDamage(State);
    }
    Redirection->Shown = FALSE;
    Redirection->Revealed = FALSE;
    Redirection->UndrawnSince = 0;
    Redirection->ShownStamp = 0;
    Redirection->FrameSequence = 0;
    Redirection->WholeDamaged = TRUE;
}

/* A compositor attached: the windows that kept something get their bitmaps back before they draw */
VOID
W32kAdoptRedirections(
    _Inout_ PW32K_COMPOSE_SESSION State)
{
    PW32K_REDIRECTION Redirection;
    PW32K_WINDOW Window;
    PLIST_ENTRY Entry;
    PLIST_ENTRY Next;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(State->Compositor != NULL);

    for (Entry = State->Redirections.Flink; Entry != &State->Redirections; Entry = Next)
    {
        Next = Entry->Flink;
        Redirection = CONTAINING_RECORD(Entry, W32K_REDIRECTION, Link);
        ASSERT(!Redirection->Shown);
        Window = Redirection->Window;
        if (Redirection->Child)
            W32kUpdateRedirectionParent(State, Redirection);
        else
            (VOID)W32kEnsureRedirectionBitmap(Window);
        if (W32kHasLayer(Window) && !W32kWantsLayer(Window))
            W32kDropLayerBitmap(State, Redirection);
    }
}

/* After SetParent the entry changes its kind in place, because the compositor knows the frames it holds by the entry */
VOID
W32kUpdateRedirectionParent(
    _Inout_ PW32K_COMPOSE_SESSION State,
    _Inout_ PW32K_REDIRECTION Redirection)
{
    PW32K_WINDOW Window = Redirection->Window;
    PW32K_WINDOW TopLevel = W32kRedirectionTopLevel(Window);
    BOOLEAN Layer;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());

    if (TopLevel == NULL || !W32kIsComposableTopLevel(TopLevel))
    {
        W32kDeleteRedirection(State, Redirection);
        return;
    }
    if (Redirection->Child == (TopLevel != Window))
        return;
    W32kEndMotion(State, Redirection);
    Redirection->Motion.Fading = FALSE;
    if (Redirection->Child)
    {
        Redirection->Child = FALSE;
    }
    else
    {
        Layer = Redirection->Surface != NULL && W32kWantsLayer(Window);
        if ((Redirection->Dx.GlobalShare == 0 && !Layer) || !W32kMayAddChildFrame(State, TopLevel))
        {
            W32kDeleteRedirection(State, Redirection);
            return;
        }
        W32kDropPrintSurface(State, Redirection);
        W32kReleaseHeldPicture(Redirection);
        if (!Layer)
            (VOID)W32kDropRedirectionBitmap(State, Redirection);
        W32kFreeDwmAttributes(Redirection);
        Redirection->Child = TRUE;
    }
    W32kAddShownDamage(State, Redirection);
    Redirection->Shown = FALSE;
    Redirection->WholeDamaged = TRUE;
}

VOID
W32kCleanupWindowRedirection(
    _Inout_ PW32K_WINDOW Window)
{
    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());

    if (Window->Redirection != NULL)
        W32kDeleteRedirection(W32kComposeState(), Window->Redirection);
    ASSERT(Window->Redirection == NULL);
}

VOID
W32kCompositionSurfaceDrawn(
    _In_ SURFOBJ *Surface,
    _In_ const RECTL *Drawn)
{
    PW32K_SURFACE Engine = W32K_SURFACE_OF(Surface);
    PW32K_COMPOSE_SESSION State;
    PW32K_REDIRECTION Redirection;
    PW32K_SESSION_STATE Session;
    BOOLEAN Primary;
    RECTL Rect;

    PAGED_CODE();
    ASSERT(Drawn->left < Drawn->right);
    ASSERT(Drawn->top < Drawn->bottom);

    Primary = Engine->Pdev != NULL && Engine->Pdev->PrimarySurface == Engine;
    if (!Primary && ReadPointerAcquire((PVOID volatile *)&Engine->Redirection) == NULL)
        return;
    Session = W32GetSessionState();
    if (Session == NULL || ReadPointerAcquire((PVOID volatile *)&Session->FullState) == NULL)
        return;

    State = W32kComposeState();
    W32kLockDamage(State);
    Redirection = Engine->Redirection;
    if (Redirection != NULL)
    {
        ASSERT(Redirection->Surface == Engine);
        Rect.left = max(Drawn->left, 0);
        Rect.top = max(Drawn->top, 0);
        Rect.right = min(Drawn->right, Redirection->Width);
        Rect.bottom = min(Drawn->bottom, Redirection->Height);
        W32kUnionRectl(&Redirection->Dirty, &Rect);
        if (Redirection->Held.Section != NULL &&
            max(Rect.left, Redirection->Held.Content.left) < min(Rect.right, Redirection->Held.Content.right) &&
            max(Rect.top, Redirection->Held.Content.top) < min(Rect.bottom, Redirection->Held.Content.bottom))
        {
            Redirection->Held.ContentDrawn = TRUE;
        }
        W32kAddDamageLocked(State, NULL, FALSE);
    }
    else if (Primary && State->Compositor != NULL && State->Compositor != PsGetCurrentProcess())
    {
        W32kAddDamageLocked(State, Drawn, TRUE);
    }
    W32kUnlockDamage(State);
}
