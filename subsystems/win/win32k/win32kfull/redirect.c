/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     The redirection bitmap each top-level window draws into while a compositor is attached
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "userp.h"
#include "composep.h"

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

BOOLEAN
W32kIsComposedTopLevel(
    _In_ PW32K_WINDOW TopLevel)
{
    PW32K_COMPOSE_SESSION State = W32kComposeState();

    ASSERT(W32kIsUserLocked());
    ASSERT(TopLevel->Parent != NULL);
    ASSERT(TopLevel->Parent->Flags & W32K_WINDOW_DESKTOP);

    if (State->Compositor == NULL || TopLevel->Thread == NULL)
        return FALSE;
    if (TopLevel->Flags & W32K_WINDOW_KERNEL_DESTROYED)
        return FALSE;
    /* FIXME: the compositor's own windows are not redirected, so what it presents through them reaches the primary surface */
    return TopLevel->Thread->Process->Process != State->Compositor;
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

static
PW32K_SURFACE
W32kCreateRedirectionSurface(
    _In_ LONG Width,
    _In_ LONG Height,
    _Out_ PVOID *Section,
    _Out_ PULONG Stride,
    _Out_ HSURF *Handle)
{
    LARGE_INTEGER SectionSize;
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
    if (!W32kRedirectionGeometry(Width, Height, Stride, &Bytes))
        return NULL;

    /* TODO: the device bitmap the display driver creates for a redirection (DrvCreateDeviceBitmapEx with CDBEX_REDIRECTION), shared with the compositor; a pagefile section stands in */
    SectionSize.QuadPart = (LONGLONG)Bytes;
    Status = MmCreateSection(Section, SECTION_ALL_ACCESS, NULL, &SectionSize, PAGE_READWRITE, SEC_COMMIT, NULL, NULL);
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

PW32K_REDIRECTION
W32kGetCompositionEntry(
    _Inout_ PW32K_WINDOW TopLevel)
{
    PW32K_COMPOSE_SESSION State = W32kComposeState();
    PW32K_REDIRECTION Redirection = TopLevel->Redirection;
    ULONG SurfaceId;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(W32kIsComposedTopLevel(TopLevel));

    if (Redirection != NULL)
    {
        ASSERT(Redirection->Window == TopLevel);
        return Redirection;
    }
    if (!W32kAllocateSurfaceId(State, &SurfaceId))
        return NULL;
    Redirection = ExAllocatePoolZero(PagedPool, sizeof(*Redirection), W32K_TAG_COMPOSE);
    if (Redirection == NULL)
        return NULL;
    Redirection->Window = TopLevel;
    Redirection->SurfaceId = SurfaceId;
    InsertTailList(&State->Redirections, &Redirection->Link);
    State->Surfaces[SurfaceId] = Redirection;
    TopLevel->Redirection = Redirection;
    return Redirection;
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

static
BOOLEAN
W32kDropRedirectionBitmap(
    _Inout_ PW32K_COMPOSE_SESSION State,
    _Inout_ PW32K_REDIRECTION Redirection)
{
    PW32K_SURFACE Surface = Redirection->Surface;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());

    if (Surface == NULL)
    {
        ASSERT(Redirection->Section == NULL);
        ASSERT(Redirection->RetiredSection == NULL);
        return FALSE;
    }
    W32kReleaseRedirectedDces(Surface);
    W32kDestroyRedirectionSurface(State, Surface, Redirection->Handle);
    ObDereferenceObject(Redirection->Section);
    if (Redirection->RetiredSection != NULL)
        ObDereferenceObject(Redirection->RetiredSection);
    Redirection->Surface = NULL;
    Redirection->Handle = NULL;
    Redirection->Section = NULL;
    Redirection->RetiredSection = NULL;
    Redirection->RetiredGeneration = 0;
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

PW32K_REDIRECTION
W32kCreateOrGetRedirectionBitmap(
    _Inout_ PW32K_WINDOW TopLevel)
{
    PW32K_COMPOSE_SESSION State = W32kComposeState();
    PW32K_REDIRECTION Redirection = TopLevel->Redirection;
    PW32K_SURFACE OldSurface;
    HSURF OldHandle;
    PW32K_SURFACE Surface;
    PVOID Section;
    HSURF Handle;
    ULONG Stride;
    LONG Width;
    LONG Height;
    RECTL Whole;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Redirection == NULL || Redirection->Window == TopLevel);

    if (!W32kIsComposedTopLevel(TopLevel))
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

    Width = TopLevel->WindowRect.right - TopLevel->WindowRect.left;
    Height = TopLevel->WindowRect.bottom - TopLevel->WindowRect.top;
    if (Redirection->Surface != NULL && Redirection->Width == Width && Redirection->Height == Height)
        return Redirection;
    if (Width <= 0 || Height <= 0)
        return Redirection;

    Surface = W32kCreateRedirectionSurface(Width, Height, &Section, &Stride, &Handle);
    /* FIXME: a window whose new bitmap cannot be allocated keeps drawing into the bitmap of its previous size, or nowhere */
    if (Surface == NULL)
        return Redirection;

    OldSurface = Redirection->Surface;
    OldHandle = Redirection->Handle;
    if (OldSurface != NULL)
    {
        W32kCopyRedirectionBits(OldSurface, Surface);
        if (Redirection->RetiredSection != NULL)
            ObDereferenceObject(Redirection->RetiredSection);
        Redirection->RetiredSection = Redirection->Section;
        Redirection->RetiredGeneration = Redirection->Generation;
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
        W32kChangeRedirectionParentInDces(TopLevel);
        W32kReleaseRedirectedDces(OldSurface);
        W32kDestroyRedirectionSurface(State, OldSurface, OldHandle);
    }
    return Redirection;
}

PW32K_SURFACE
W32kRedirectionSurface(
    _In_ PW32K_REDIRECTION Redirection)
{
    ASSERT(W32kIsUserLocked());
    ASSERT(Redirection->Surface == NULL || Redirection->Surface->Redirection == Redirection);
    return Redirection->Surface;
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
        W32kAddDamageLocked(State, NULL, FALSE);
    }
    else if (Primary && State->Compositor != NULL && State->Compositor != PsGetCurrentProcess())
    {
        W32kAddDamageLocked(State, Drawn, TRUE);
    }
    W32kUnlockDamage(State);
}
