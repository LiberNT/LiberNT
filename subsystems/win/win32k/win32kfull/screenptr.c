/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     The screen pointer: the cursor the display driver or the compositor draws, its moves and its animation
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define _ENGINE_EXPORT_
#include "gdi/gdip.h"
#include "composep.h"

#define W32K_JIFFIES_PER_SECOND 60

typedef struct _W32K_SCREEN_POINTER_SESSION
{
    KTIMER StepTimer;
    ULONGLONG StepDue;
    PW32K_USER_OBJECT Cursor;
    UINT Step;
    UINT Steps;
    PW32K_PDEV Pdev;
    ULONG ModeGeneration;
    BOOLEAN DeviceShape;
    BOOLEAN EngineDraws;
    BOOLEAN Composed;
    BOOLEAN Software;
    BOOLEAN SoftwareAnnounced;
} W32K_SCREEN_POINTER_SESSION, *PW32K_SCREEN_POINTER_SESSION;

static
VOID
NTAPI
W32kInitializeScreenPointerSession(
    _Inout_ PVOID Part)
{
    PW32K_SCREEN_POINTER_SESSION State = Part;

    KeInitializeTimerEx(&State->StepTimer, SynchronizationTimer);
}

W32K_DEFINE_SESSION_PART(W32kScreenPointerSession, W32K_SCREEN_POINTER_SESSION, W32kInitializeScreenPointerSession);

static
PW32K_SCREEN_POINTER_SESSION
W32kScreenPointerState(VOID)
{
    return W32K_FULL_SESSION(W32kScreenPointerSession, W32K_SCREEN_POINTER_SESSION);
}

PKTIMER
W32kScreenPointerTimer(VOID)
{
    return &W32kScreenPointerState()->StepTimer;
}

static
VOID
W32kWakeCompositorForPointer(VOID)
{
    PW32K_COMPOSE_SESSION Compose = W32kComposeState();

    ASSERT(W32kIsUserLocked());

    W32kLockDamage(Compose);
    W32kAddDamageLocked(Compose, NULL, FALSE);
    W32kUnlockDamage(Compose);
}

static
VOID
W32kHideDevicePointer(
    _Inout_ PW32K_SCREEN_POINTER_SESSION State)
{
    PW32K_PDEV Pdev = State->Pdev;
    PFN_DrvMovePointer MovePointer;
    SURFOBJ *Screen;

    ASSERT(W32kIsUserLockedExclusive());

    if (!State->DeviceShape)
        return;
    State->DeviceShape = FALSE;
    ASSERT(Pdev != NULL);
    W32kAcquireDynamicModeChangeLockShared();
    EngAcquireSemaphore(Pdev->Lock);
    /* A mode change hid the pointer of the old mode already */
    if (Pdev->ModeGeneration == State->ModeGeneration && Pdev->PrimarySurface != NULL)
    {
        Screen = &Pdev->PrimarySurface->SurfObj;
        if (State->EngineDraws)
        {
            EngMovePointer(Screen, -1, -1, NULL);
        }
        else
        {
            MovePointer = (PFN_DrvMovePointer)W32K_PDEV_FUNCTION(Pdev, INDEX_DrvMovePointer);
            if (MovePointer != NULL)
                MovePointer(Screen, -1, -1, NULL);
        }
    }
    EngReleaseSemaphore(Pdev->Lock);
    W32kReleaseDynamicModeChangeLockShared();
}

static
FLONG
W32kPointerShapeFlags(
    _In_ const W32K_SCREEN_POINTER_SESSION *State,
    _In_ BOOLEAN Alpha)
{
    FLONG Flags = SPS_CHANGE;

    if (Alpha)
        Flags |= SPS_ALPHA;
    if (State->Steps > 1)
        Flags |= (State->Step == 0) ? SPS_ANIMATESTART : SPS_ANIMATEUPDATE;
    return Flags;
}

static
BOOLEAN
W32kDisplayDrawsPointer(VOID)
{
    PW32K_PDEV Pdev = W32kGetPrimaryPdev();
    LONG Draws = 0;

    ASSERT(W32kIsUserLockedExclusive());

    return Pdev != NULL && W32kCallDriverEscape(Pdev, NULL, CDD_ESCAPE_HW_POINTER, 0, NULL, sizeof(Draws), &Draws) > 0 &&
           Draws != 0;
}

/* The driver draws the shape when it accepts it; a declined shape is drawn by the engine */
static
BOOLEAN
W32kGiveDeviceShape(
    _Inout_ PW32K_SCREEN_POINTER_SESSION State,
    _In_ const W32K_CURSOR_FRAME *Image)
{
    PW32K_PDEV Pdev = W32kGetPrimaryPdev();
    PFN_DrvSetPointerShape SetPointerShape;
    PFN_DrvMovePointer MovePointer;
    PW32K_PALETTE SourcePalette = NULL;
    PW32K_PALETTE TargetPalette = NULL;
    PW32K_BITMAP Mask, Color = NULL;
    SURFOBJ *ColorSurface = NULL;
    SURFOBJ *Screen;
    W32K_XLATE Xlate;
    POINT Position;
    RECTL Exclude;
    PW32K_PDEV Previous = NULL;
    BOOLEAN Alpha;
    BOOLEAN Current;
    ULONG Result = SPS_ERROR;

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(!State->Composed);

    if (Pdev == NULL)
        return FALSE;
    Mask = W32kReferenceBitmap(Image->Mask);
    if (Mask == NULL)
        return FALSE;
    Alpha = Image->Alpha != NULL;
    if (Image->Alpha != NULL || Image->Color != NULL)
    {
        Color = W32kReferenceBitmap(Alpha ? Image->Alpha : Image->Color);
        if (Color == NULL)
        {
            W32kDereferenceGdiObject(Mask);
            return FALSE;
        }
        ColorSurface = &Color->Surface.SurfObj;
    }
    W32kGetCursorPosition(&Position);

    W32kAcquireDynamicModeChangeLockShared();
    EngAcquireSemaphore(Pdev->Lock);
    Current = State->DeviceShape && State->Pdev == Pdev && State->ModeGeneration == Pdev->ModeGeneration;
    State->DeviceShape = FALSE;
    if (Pdev->Enabled && Pdev->PrimarySurface != NULL)
    {
        Screen = &Pdev->PrimarySurface->SurfObj;
        MovePointer = (PFN_DrvMovePointer)W32K_PDEV_FUNCTION(Pdev, INDEX_DrvMovePointer);
        if (Color != NULL && !Alpha)
        {
            SourcePalette = W32kEngReferencePalette(Color->Palette);
            TargetPalette = W32kEngReferencePalette(Pdev->Palette);
        }
        W32kEngInitXlate(&Xlate, SourcePalette, TargetPalette);
        SetPointerShape = (PFN_DrvSetPointerShape)W32K_PDEV_FUNCTION(Pdev, INDEX_DrvSetPointerShape);
        Result = SPS_DECLINE;
        if (SetPointerShape != NULL)
            Result = SetPointerShape(Screen, &Mask->Surface.SurfObj, ColorSurface, &Xlate.XlateObj, Image->Hotspot.x,
                                     Image->Hotspot.y, Position.x, Position.y, &Exclude,
                                     W32kPointerShapeFlags(State, Alpha));
        if (Result == SPS_DECLINE)
        {
            /* The old shape goes from the driver that drew it before the engine draws the new one */
            if (Current && !State->EngineDraws && MovePointer != NULL)
                MovePointer(Screen, -1, -1, NULL);
            State->EngineDraws = TRUE;
            Result = EngSetPointerShape(Screen, &Mask->Surface.SurfObj, ColorSurface, &Xlate.XlateObj,
                                        Image->Hotspot.x, Image->Hotspot.y, Position.x, Position.y, &Exclude,
                                        W32kPointerShapeFlags(State, Alpha));
        }
        else
        {
            if (Current && State->EngineDraws)
                EngMovePointer(Screen, -1, -1, NULL);
            State->EngineDraws = FALSE;
        }
        if (State->Pdev != Pdev)
        {
            W32kReferencePdev(Pdev);
            Previous = State->Pdev;
            State->Pdev = Pdev;
        }
        State->ModeGeneration = Pdev->ModeGeneration;
        State->DeviceShape = (Result != SPS_ERROR);
        if (TargetPalette != NULL)
            W32kDereferenceGdiObject(TargetPalette);
        if (SourcePalette != NULL)
            W32kDereferenceGdiObject(SourcePalette);
    }
    EngReleaseSemaphore(Pdev->Lock);
    W32kReleaseDynamicModeChangeLockShared();

    if (Previous != NULL)
        W32kDereferencePdev(Previous);
    if (Color != NULL)
        W32kDereferenceGdiObject(Color);
    W32kDereferenceGdiObject(Mask);
    return State->DeviceShape;
}

/* Shows the current step of the screen cursor where it is drawn, and times the next step of an animated one */
static
VOID
W32kShowPointerStep(
    _Inout_ PW32K_SCREEN_POINTER_SESSION State)
{
    W32K_CURSOR_FRAME Image;
    LARGE_INTEGER Due;
    ULONGLONG Interval;
    ULONG Delay = 0;
    UINT Steps = 1;
    BOOLEAN Valid;

    ASSERT(W32kIsUserLockedExclusive());

    KeCancelTimer(&State->StepTimer);
    State->StepDue = 0;
    Valid = State->Cursor != NULL && !W32kBootScreenShown() &&
            W32kGetCursorImage(State->Cursor, State->Step, &Image, &Delay, &Steps);
    State->Steps = Valid ? Steps : 0;
    ASSERT(!Valid || State->Step < max(Steps, 1));
    if (State->Composed)
    {
        ASSERT(!State->DeviceShape);
        W32kFlipPointerChanged(W32kComposeState());
        W32kWakeCompositorForPointer();
    }
    else if (!Valid || !W32kGiveDeviceShape(State, &Image))
    {
        W32kHideDevicePointer(State);
    }
    if (!Valid || Steps <= 1)
        return;
    Interval = (ULONGLONG)max(Delay, 1) * 10000000ULL / W32K_JIFFIES_PER_SECOND;
    State->StepDue = KeQueryInterruptTime() + Interval;
    Due.QuadPart = -(LONGLONG)Interval;
    KeSetTimer(&State->StepTimer, Due, NULL);
}

/* The screen follows the cursor and show count of the queue that owns the pointer */
VOID
W32kRefreshScreenPointer(
    _In_ BOOLEAN ShapeChanged)
{
    PW32K_SCREEN_POINTER_SESSION State = W32kScreenPointerState();
    PW32K_USER_OBJECT Previous = State->Cursor;
    PW32K_USER_OBJECT Cursor;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());

    W32kUpdateScreenCursor();
    Cursor = W32kCursorForDpi(W32kGetDrawnCursor(), W32kGetMonitorDpiLocked(NULL));
    if (Cursor == Previous && !ShapeChanged)
        return;
    if (Cursor != Previous)
    {
        if (Cursor != NULL)
            W32kReferenceUserObject(Cursor);
        State->Cursor = Cursor;
        State->Step = 0;
        if (Previous != NULL)
            W32kDereferenceUserObject(Previous);
    }
    else if (State->Step >= State->Steps)
    {
        State->Step = 0;
    }
    W32kShowPointerStep(State);
}

VOID
NTAPI
W32kScreenPointerMoved(
    _In_ BOOLEAN DisplayChanged)
{
    PW32K_SCREEN_POINTER_SESSION State = W32kScreenPointerState();
    PFN_DrvMovePointer MovePointer;
    PW32K_PDEV Pdev = State->Pdev;
    BOOLEAN Lost = FALSE;
    SURFOBJ *Screen;
    POINT Position;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());

    if (DisplayChanged)
    {
        /* The compositor drew the pointer for the display before this one: it says so again if it still has to */
        if (State->Composed && !State->Software && W32kDisplayDrawsPointer())
            State->Composed = FALSE;
        W32kRefreshScreenPointer(TRUE);
        return;
    }
    if (State->Composed)
    {
        if (State->Cursor != NULL)
        {
            W32kFlipPointerChanged(W32kComposeState());
            W32kWakeCompositorForPointer();
        }
        return;
    }
    if (!State->DeviceShape)
        return;
    ASSERT(Pdev != NULL);
    W32kGetCursorPosition(&Position);
    W32kAcquireDynamicModeChangeLockShared();
    EngAcquireSemaphore(Pdev->Lock);
    if (Pdev->ModeGeneration != State->ModeGeneration || Pdev->PrimarySurface == NULL)
    {
        Lost = TRUE;
    }
    else
    {
        Screen = &Pdev->PrimarySurface->SurfObj;
        if (State->EngineDraws)
        {
            EngMovePointer(Screen, Position.x, Position.y, NULL);
        }
        else
        {
            MovePointer = (PFN_DrvMovePointer)W32K_PDEV_FUNCTION(Pdev, INDEX_DrvMovePointer);
            if (MovePointer != NULL)
                MovePointer(Screen, Position.x, Position.y, NULL);
        }
    }
    EngReleaseSemaphore(Pdev->Lock);
    W32kReleaseDynamicModeChangeLockShared();
    if (!Lost)
        return;
    /* The new mode lost the shape: give it again at the new position */
    W32kShowPointerStep(State);
}

VOID
W32kStepScreenPointer(VOID)
{
    PW32K_SCREEN_POINTER_SESSION State = W32kScreenPointerState();

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());

    if (State->Cursor == NULL || State->Steps <= 1)
        return;
    /* A timer cancelled after it fired still wakes the raw input thread once */
    if (State->StepDue == 0 || KeQueryInterruptTime() < State->StepDue)
        return;
    State->Step = (State->Step + 1) % State->Steps;
    W32kShowPointerStep(State);
}

/* While the compositor draws the pointer, the device draws none */
VOID
W32kSetPointerComposed(
    _In_ BOOLEAN Composed)
{
    PW32K_SCREEN_POINTER_SESSION State = W32kScreenPointerState();

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());

    if (State->Composed == Composed)
        return;
    if (Composed)
        W32kHideDevicePointer(State);
    State->Composed = Composed;
    W32kShowPointerStep(State);
}

BOOLEAN
W32kIsPointerComposed(VOID)
{
    ASSERT(W32kIsUserLocked());

    return W32kScreenPointerState()->Composed;
}

VOID
W32kGetComposedPointer(
    _Out_ PHANDLE Cursor,
    _Out_ PULONG Step)
{
    PW32K_SCREEN_POINTER_SESSION State = W32kScreenPointerState();

    ASSERT(W32kIsUserLocked());

    *Cursor = (State->Cursor != NULL && State->Steps != 0) ? State->Cursor->Handle : NULL;
    *Step = (*Cursor != NULL) ? State->Step : 0;
}

/* EnableSoftwareCursorForScreenCapture: the compositor draws the pointer into its frames, which screen captures read */
VOID
W32kSetSoftwarePointer(
    _In_ BOOLEAN Software)
{
    PW32K_SCREEN_POINTER_SESSION State = W32kScreenPointerState();

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());

    if (State->Software == Software)
        return;
    State->Software = Software;
    State->SoftwareAnnounced = FALSE;
    W32kWakeCompositorForPointer();
}

/* The first frame that carries a change pulls one more, which tells the kernel where the compositor now draws the pointer */
BOOLEAN
W32kAnnounceSoftwarePointer(VOID)
{
    PW32K_SCREEN_POINTER_SESSION State = W32kScreenPointerState();

    ASSERT(W32kIsUserLockedExclusive());

    if (!State->SoftwareAnnounced)
    {
        State->SoftwareAnnounced = TRUE;
        W32kWakeCompositorForPointer();
    }
    return State->Software;
}

/* FIXME: the shape is not measured: the compositor gets the cursor it draws, as its frames name it */
HCURSOR
APIENTRY
NtUserGetDwmCursorShape(
    _In_opt_ PVOID Reserved1,
    _In_opt_ PVOID Reserved2,
    _In_opt_ PVOID Reserved3,
    _In_opt_ PVOID Reserved4)
{
    PW32K_SCREEN_POINTER_SESSION State;
    HCURSOR Cursor = NULL;
    BOOLEAN Compositor;

    PAGED_CODE();
    UNREFERENCED_PARAMETER(Reserved1);
    UNREFERENCED_PARAMETER(Reserved2);
    UNREFERENCED_PARAMETER(Reserved3);
    UNREFERENCED_PARAMETER(Reserved4);

    W32kEnterUserShared();
    Compositor = W32kComposeState()->Compositor == PsGetCurrentProcess();
    if (Compositor)
    {
        State = W32kScreenPointerState();
        if (State->Cursor != NULL && State->Steps != 0)
            Cursor = (HCURSOR)State->Cursor->Handle;
    }
    W32kLeaveUser();
    if (!Compositor)
        W32kSetLastError(ERROR_ACCESS_DENIED);
    return Cursor;
}
