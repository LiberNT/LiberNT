/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Windows that cover a monitor alone and show their frames on it without the compositor
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "userp.h"
#include "composep.h"

/* A producer that stops right after its grant shows its last frame through the compositor again */
#define W32K_FLIP_BEHIND_MS 100
/* The compositor draws a pointer up to this far from its position */
#define W32K_FLIP_POINTER_REACH 256

static
BOOLEAN
W32kFlipOverlaps(
    _In_ const RECT *First,
    _In_ const RECT *Second)
{
    return First->left < Second->right && Second->left < First->right && First->top < Second->bottom &&
           Second->top < First->bottom;
}

static
BOOLEAN
W32kFlipMonitor(
    _In_ const W32K_FLIP_STATE *Flip,
    _In_ ULONG Output,
    _Out_ PRECT Monitor)
{
    const W32K_GPU_OUTPUT *Slot = &Flip->Outputs[Output];
    SIZEL Size = { (LONG)Slot->Width, (LONG)Slot->Height };
    PW32K_WINDOW Window;

    ASSERT(W32kIsUserLocked());
    ASSERT(Output < DWM_MAX_GPU_OUTPUTS);

    if (Slot->Window == 0 || Slot->Owner.Generation == 0)
        return FALSE;
    Window = W32kValidateWindow((HWND)Slot->Window);
    if (Window == NULL)
        return FALSE;
    DisplayTurnSize(Slot->Turn, &Size, &Size);
    Monitor->left = Window->WindowRect.left;
    Monitor->top = Window->WindowRect.top;
    Monitor->right = Monitor->left + Size.cx;
    Monitor->bottom = Monitor->top + Size.cy;
    return TRUE;
}

static
BOOLEAN
W32kFlipPointerOver(
    _In_ const RECT *Monitor)
{
    HANDLE Cursor;
    ULONG Step;
    POINT Position;
    RECT Pointer;

    ASSERT(W32kIsUserLocked());

    if (!W32kIsPointerComposed())
        return FALSE;
    W32kGetComposedPointer(&Cursor, &Step);
    if (Cursor == NULL)
        return FALSE;
    W32kGetCursorPosition(&Position);
    Pointer.left = Position.x - W32K_FLIP_POINTER_REACH;
    Pointer.top = Position.y - W32K_FLIP_POINTER_REACH;
    Pointer.right = Position.x + W32K_FLIP_POINTER_REACH;
    Pointer.bottom = Position.y + W32K_FLIP_POINTER_REACH;
    return W32kFlipOverlaps(&Pointer, Monitor);
}

static
BOOLEAN
W32kFlipIsShown(
    _In_ PW32K_WINDOW Window)
{
    return (Window->Style & WS_VISIBLE) && !(Window->Flags & W32K_WINDOW_CLOAKED) &&
           Window->WindowRect.right > Window->WindowRect.left && Window->WindowRect.bottom > Window->WindowRect.top &&
           Window->Redirection != NULL && W32kHasFrameContent(Window->Redirection);
}

static
PW32K_WINDOW
W32kFlipTop(
    _In_reads_(Count) PW32K_WINDOW const *Stack,
    _In_ ULONG Count,
    _In_ const RECT *Monitor)
{
    ULONG Index;

    for (Index = 0; Index < Count; Index++)
    {
        if (W32kFlipOverlaps(&Stack[Index]->WindowRect, Monitor) && W32kFlipIsShown(Stack[Index]))
            return Stack[Index];
    }
    return NULL;
}

static
VOID
W32kFlipCheck(
    _In_ const W32K_FLIP_STATE *Flip)
{
    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Flip->Phase <= W32kFlipLeaving);
    ASSERT(!Flip->Stats.Scanout || Flip->Phase == W32kFlipIndependent);
    ASSERT(Flip->BehindSince == 0 || Flip->Stats.Scanout);
    ASSERT((Flip->Phase == W32kFlipIndependent) == (Flip->Stats.Window != 0));
    ASSERT(Flip->Phase != W32kFlipCandidate || Flip->Nominated);
    ASSERT(!Flip->Nominated || Flip->Snapshot != 0);
    ASSERT(!Flip->Beside || !Flip->Nominated);
    ASSERT(Flip->Stats.EventRevocations <= Flip->Stats.Revocations);
    ASSERT(Flip->Stats.Revocations <= Flip->Stats.Grants);
    ASSERT(Flip->Stats.Grants <= Flip->Stats.Nominations);
}

static
NTSTATUS
W32kFlipControl(
    _Inout_ RXGK_FLIP_REQUEST *Request,
    _In_ ULONG Action)
{
    Request->Action = Action;
    return W32kSendFlipRequest(Request);
}

static
VOID
W32kFlipRevoke(
    _Inout_ PW32K_COMPOSE_SESSION State)
{
    PW32K_FLIP_STATE Flip = &State->Flip;
    PW32K_REDIRECTION Redirection;
    RECTL Monitor;

    W32kFlipCheck(Flip);
    if (Flip->Stats.Scanout)
    {
        Flip->Stats.Scanout = FALSE;
        Flip->BehindSince = 0;
        (VOID)W32kFlipControl(&Flip->Grant, RXGK_FLIP_WITHDRAW);
        ASSERT(Flip->Surface < DWM_MAX_SURFACES);
        Redirection = State->Surfaces[Flip->Surface];
        if (Redirection != NULL)
            Redirection->WholeDamaged = TRUE;
        Monitor.left = Flip->Monitor.left;
        Monitor.top = Flip->Monitor.top;
        Monitor.right = Flip->Monitor.right;
        Monitor.bottom = Flip->Monitor.bottom;
        W32kLockDamage(State);
        W32kAddDamageLocked(State, &Monitor, FALSE);
        W32kUnlockDamage(State);
    }
    if (Flip->Phase == W32kFlipIndependent)
    {
        Flip->Stats.Revocations++;
        Flip->Stats.RevokedAt = Flip->Stats.Presented;
        Flip->Stats.Window = 0;
    }
    if (Flip->Phase != W32kFlipComposed)
        Flip->Phase = W32kFlipLeaving;
    Flip->Snapshot = 0;
    Flip->Nominated = FALSE;
    W32kFlipCheck(Flip);
}

/* Something the display cannot show by itself ends the direct display */
VOID
W32kFlipEvent(
    _Inout_ PW32K_COMPOSE_SESSION State)
{
    BOOLEAN Granted = State->Flip.Phase == W32kFlipIndependent;

    ASSERT(W32kIsUserLockedExclusive());

    W32kFlipRevoke(State);
    if (Granted)
        State->Flip.Stats.EventRevocations++;
    W32kFlipCheck(&State->Flip);
}

static
BOOLEAN
W32kFlipHasVisibleChild(
    _In_ PW32K_WINDOW Window)
{
    PLIST_ENTRY Entry;

    for (Entry = Window->Children.Flink; Entry != &Window->Children; Entry = Entry->Flink)
    {
        if (CONTAINING_RECORD(Entry, W32K_WINDOW, SiblingLink)->Style & WS_VISIBLE)
            return TRUE;
    }
    return FALSE;
}

/* The window covers its monitor alone, as nothing but the frames of one flip swap chain */
static
BOOLEAN
W32kFlipWindowFits(
    _In_ PW32K_COMPOSE_SESSION State,
    _In_opt_ PW32K_WINDOW Window)
{
    const W32K_DX_SURFACE *Dx;
    PW32K_WINDOW Desktop;

    ASSERT(W32kIsUserLockedExclusive());

    if (Window == NULL || Window->Thread == NULL || Window->Redirection == NULL ||
        (ULONG_PTR)W32kWindowHandle(Window) != State->Flip.Window || !W32kWindowAlive(Window) ||
        W32kIsMoving(Window->Redirection) ||
        Window != W32kGetForegroundWindow())
    {
        return FALSE;
    }
    Desktop = W32kGetInputDesktop() != NULL ? W32kGetDesktopWindow(W32kGetInputDesktop()) : NULL;
    if (Window->Parent != Desktop || !(Window->Style & WS_VISIBLE) ||
        (Window->Style & (WS_CHILD | WS_MINIMIZE | WS_CAPTION | WS_THICKFRAME)) || (Window->ExStyle & WS_EX_LAYERED) ||
        Window->WindowRegion != NULL || (Window->Flags & W32K_WINDOW_CLOAKED) || W32kFlipHasVisibleChild(Window) ||
        !RtlEqualMemory(&Window->WindowRect, &State->Flip.Monitor, sizeof(RECT)) ||
        !RtlEqualMemory(&Window->ClientRect, &State->Flip.Monitor, sizeof(RECT)))
    {
        return FALSE;
    }
    Dx = &Window->Redirection->Dx;
    return Window->Redirection->SurfaceId == State->Flip.Surface && Dx->Window == State->Flip.Window &&
           Dx->Producer == Window->Thread->Process->Process &&
           Dx->Flags == (DWM_DX_PUBLISH_RETAINED | DWM_DX_PUBLISH_FLIP) && Dx->Publication != NULL &&
           Dx->Publication->Retained;
}

/* The producer delivered a newer frame than the one the compositor drew */
static
BOOLEAN
W32kFlipIsBehind(
    _In_ PW32K_COMPOSE_SESSION State)
{
    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(State->Flip.Surface < DWM_MAX_SURFACES);
    ASSERT(State->Surfaces[State->Flip.Surface] != NULL);

    return State->Surfaces[State->Flip.Surface]->Dx.PublishedUpdateId > State->Flip.Update;
}

/* What the compositor read for its last frame is still what the window shows */
static
BOOLEAN
W32kFlipIsCurrent(
    _In_ PW32K_COMPOSE_SESSION State)
{
    PW32K_FLIP_STATE Flip = &State->Flip;
    PW32K_WINDOW Window;
    const W32K_DX_SURFACE *Dx;

    ASSERT(W32kIsUserLockedExclusive());

    if (Flip->Snapshot == 0)
        return FALSE;
    Window = W32kValidateWindow((HWND)(ULONG_PTR)Flip->Window);
    if (!W32kFlipWindowFits(State, Window))
        return FALSE;
    Dx = &Window->Redirection->Dx;
    if (Dx->PublishedUpdateId < Flip->Update)
        return FALSE;
    return W32kFlipIsBehind(State) || (Dx->Generation == Flip->Generation && Dx->Publication->Delivered);
}

VOID
W32kFlipWindowChanged(
    _In_ PW32K_WINDOW Window)
{
    PW32K_COMPOSE_SESSION State = W32kComposeState();
    PW32K_FLIP_STATE Flip = &State->Flip;
    PW32K_WINDOW Shown;
    PW32K_WINDOW Desktop;
    PLIST_ENTRY Entry;

    ASSERT(W32kIsUserLocked());

    if (Flip->Snapshot == 0 && Flip->Stats.Window == 0)
        return;
    ASSERT(W32kIsUserLockedExclusive());
    Shown = W32kValidateWindow((HWND)(ULONG_PTR)Flip->Window);
    if (Shown == NULL || Window == Shown || Window->Parent == Shown)
    {
        if (!W32kFlipWindowFits(State, Shown))
            W32kFlipEvent(State);
        return;
    }
    /* Between two places in the Z order, which its new neighbours tell about */
    if (IsListEmpty(&Shown->SiblingLink) || IsListEmpty(&Window->SiblingLink))
        return;
    Desktop = Shown->Parent;
    /* A window that has just appeared gets its picture later */
    if (Window->Parent != Desktop || (Window->Flags & W32K_WINDOW_CLOAKED) || !W32kIsFrameWindow(State, Window) ||
        !W32kFlipOverlaps(&Window->WindowRect, &Flip->Monitor))
    {
        return;
    }
    for (Entry = Window->SiblingLink.Blink; Entry != &Desktop->Children; Entry = Entry->Blink)
    {
        if (CONTAINING_RECORD(Entry, W32K_WINDOW, SiblingLink) == Shown)
            return;
    }
    W32kFlipEvent(State);
}

/* A material, an opacity or a shape is for the compositor to judge again */
VOID
W32kFlipLookChanged(
    _Inout_ PW32K_COMPOSE_SESSION State,
    _In_ PW32K_WINDOW Window)
{
    ASSERT(W32kIsUserLockedExclusive());

    if ((State->Flip.Snapshot != 0 || State->Flip.Stats.Window != 0) &&
        State->Flip.Window == (ULONG_PTR)W32kWindowHandle(Window))
    {
        W32kFlipEvent(State);
    }
}

VOID
W32kFlipDisplayChanged(VOID)
{
    PW32K_COMPOSE_SESSION State = W32kComposeState();

    ASSERT(W32kIsUserLockedExclusive());

    W32kFlipEvent(State);
    RtlZeroMemory(&State->Flip.Refused, sizeof(State->Flip.Refused));
}

VOID
W32kFlipCapture(
    _Inout_ PW32K_COMPOSE_SESSION State)
{
    ASSERT(W32kIsUserLockedExclusive());

    State->Flip.Stats.Captures++;
    W32kFlipEvent(State);
}

VOID
W32kFlipPointerChanged(
    _Inout_ PW32K_COMPOSE_SESSION State)
{
    PW32K_FLIP_STATE Flip = &State->Flip;

    ASSERT(W32kIsUserLockedExclusive());

    Flip->Stats.Pointers++;
    if ((Flip->Snapshot != 0 || Flip->Stats.Window != 0) && W32kFlipPointerOver(&Flip->Monitor))
        W32kFlipEvent(State);
}

/* The outputs of the compositor as the user lock protects them */
VOID
W32kFlipSetOutput(
    _Inout_ PW32K_COMPOSE_SESSION State,
    _In_ ULONG Output,
    _In_opt_ const W32K_GPU_OUTPUT *Slot)
{
    ASSERT(!W32kIsUserLocked());
    ASSERT(Output < DWM_MAX_GPU_OUTPUTS);

    W32kEnterUserExclusive();
    W32kFlipEvent(State);
    if (Slot != NULL)
        State->Flip.Outputs[Output] = *Slot;
    else
        RtlZeroMemory(&State->Flip.Outputs[Output], sizeof(State->Flip.Outputs[Output]));
    W32kLeaveUser();
}

/* The compositor asks for a frame: a reader of the screen, or a grant the graphics kernel took back, ends the direct display */
VOID
W32kFlipRecheck(
    _Inout_ PW32K_COMPOSE_SESSION State)
{
    PW32K_FLIP_STATE Flip = &State->Flip;

    ASSERT(W32kIsUserLockedExclusive());

    if (!Flip->Stats.Scanout)
        return;
    if ((Flip->BehindSince != 0 && KeQueryInterruptTime() - Flip->BehindSince >= W32K_FLIP_BEHIND_MS * 10000ULL) ||
        !IsListEmpty(&State->ScreenReads) || !IsListEmpty(&State->Reads) ||
        !W32kFlipWindowFits(State, W32kValidateWindow((HWND)(ULONG_PTR)Flip->Window)) ||
        W32kFlipControl(&Flip->Grant, RXGK_FLIP_CHECK) != STATUS_SUCCESS)
    {
        W32kFlipEvent(State);
    }
}

static
VOID
W32kFlipFillMonitor(
    _Out_ PDWM_FRAME_HEADER Frame,
    _In_ const RECT *Monitor)
{
    Frame->FlipL = Monitor->left;
    Frame->FlipT = Monitor->top;
    Frame->FlipR = Monitor->right;
    Frame->FlipB = Monitor->bottom;
}

/* Something else changed while a window is shown directly: returns the window the frame leaves out */
PW32K_WINDOW
W32kFlipStays(
    _Inout_ PW32K_COMPOSE_SESSION State,
    _Inout_ PDWM_FRAME_HEADER Frame,
    _In_reads_(Count) PW32K_WINDOW const *Stack,
    _In_ ULONG Count)
{
    PW32K_FLIP_STATE Flip = &State->Flip;
    PW32K_WINDOW Top;

    ASSERT(W32kIsUserLockedExclusive());

    if (!Flip->Stats.Scanout)
        return NULL;
    Top = W32kFlipTop(Stack, Count, &Flip->Monitor);
    if (Top == NULL || W32kIsMinimizing(Stack[0]->Redirection) || !W32kFlipWindowFits(State, Top) || W32kDCompositionQueryWindowTargets(W32kWindowHandle(Top)) != 0 ||
        Frame->ClosedCount != 0 || (Frame->PointerHandle != 0 && W32kFlipPointerOver(&Flip->Monitor)))
    {
        W32kFlipEvent(State);
        return NULL;
    }
    Frame->FlipDirect = 1;
    W32kFlipFillMonitor(Frame, &Flip->Monitor);
    return Top;
}

/* The window the compositor may nominate: the topmost one on a monitor that no other display shares */
VOID
W32kFlipChoose(
    _Inout_ PW32K_COMPOSE_SESSION State,
    _Inout_ PDWM_FRAME_HEADER Frame,
    _In_ const DWM_WIN *Windows,
    _In_reads_(Count) PW32K_WINDOW const *Stack,
    _In_ ULONG Count)
{
    PW32K_WINDOW Top;
    RECT Monitor;
    RECT Other;
    ULONG Output;
    ULONG Index;

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Frame->FlipDirect == 0);
    ASSERT(Frame->FlipWindow == 0);

    if (Count == 0 || W32kIsMinimizing(Stack[0]->Redirection))
        return;
    for (Output = 0; Output < DWM_MAX_GPU_OUTPUTS; Output++)
    {
        /* The compositor turns the picture of a turned display, which no window can do itself */
        if (!W32kFlipMonitor(&State->Flip, Output, &Monitor) || State->Flip.Outputs[Output].Turn != DMDO_DEFAULT)
            continue;
        for (Index = 0; Index < DWM_MAX_GPU_OUTPUTS; Index++)
        {
            if (Index != Output && W32kFlipMonitor(&State->Flip, Index, &Other) && W32kFlipOverlaps(&Monitor, &Other))
                break;
        }
        if (Index != DWM_MAX_GPU_OUTPUTS)
            continue;
        Top = W32kFlipTop(Stack, Count, &Monitor);
        if (Top == NULL || Top != W32kGetForegroundWindow())
            continue;
        for (Index = Frame->Count; Index != 0; Index--)
        {
            if (Windows[Index - 1].WindowHandle == (ULONG_PTR)W32kWindowHandle(Top))
                break;
        }
        if (Index == 0 || Windows[Index - 1].DxUpdateId == 0 || !(Windows[Index - 1].LayerFlags & DWM_WINDOW_DX_RETAINED))
            continue;
        Frame->FlipWindow = Index;
        W32kFlipFillMonitor(Frame, &Monitor);
        State->Flip.Output = Output;
        return;
    }
}

VOID
W32kFlipSnapshot(
    _Inout_ PW32K_COMPOSE_SESSION State,
    _In_ const DWM_FRAME_HEADER *Frame,
    _In_ const DWM_WIN *Windows)
{
    PW32K_FLIP_STATE Flip = &State->Flip;
    const DWM_WIN *Top;

    W32kFlipCheck(Flip);
    Flip->Stats.SoftwarePointer = W32kIsPointerComposed();
    if (Flip->Phase == W32kFlipCandidate)
        W32kFlipRevoke(State);
    Flip->Nominated = FALSE;
    Flip->Beside = Frame->FlipDirect != 0;
    if (Flip->Beside)
    {
        ASSERT(Flip->Stats.Scanout);
        return;
    }
    ASSERT(!Flip->Stats.Scanout);
    if (Frame->FlipWindow == 0 || Frame->ScreenReadRequest != 0)
    {
        W32kFlipRevoke(State);
        return;
    }
    ASSERT(Frame->FlipWindow <= Frame->Count);
    Flip->Monitor.left = Frame->FlipL;
    Flip->Monitor.top = Frame->FlipT;
    Flip->Monitor.right = Frame->FlipR;
    Flip->Monitor.bottom = Frame->FlipB;
    if (Frame->PointerHandle != 0 && W32kFlipPointerOver(&Flip->Monitor))
    {
        W32kFlipRevoke(State);
        return;
    }
    Top = &Windows[Frame->FlipWindow - 1];
    if (Flip->Stats.Window != 0 && (Top->WindowHandle != Flip->Window || Top->SurfaceId != Flip->Surface))
        W32kFlipRevoke(State);
    ASSERT(State->FrameSequence != 0);
    Flip->Snapshot = State->FrameSequence;
    Flip->Window = Top->WindowHandle;
    Flip->Surface = Top->SurfaceId;
    Flip->Generation = Top->DxGeneration;
    Flip->Update = Top->DxUpdateId;
    W32kFlipCheck(Flip);
}

/* The time in ms after which the compositor asks again whether a direct frame followed the waiting one, 0 when none waits */
ULONG
W32kFlipRetry(
    _In_ PW32K_COMPOSE_SESSION State)
{
    ULONGLONG Passed;

    ASSERT(W32kIsUserLockedExclusive());

    if (State->Flip.BehindSince == 0)
        return 0;
    Passed = (KeQueryInterruptTime() - State->Flip.BehindSince) / 10000;
    return Passed < W32K_FLIP_BEHIND_MS ? W32K_FLIP_BEHIND_MS - (ULONG)Passed : 1;
}

NTSTATUS
W32kFlipNominate(
    _Inout_ PW32K_COMPOSE_SESSION State,
    _In_ const DWM_DX_SURFACE_EXCHANGE *Request)
{
    PW32K_FLIP_STATE Flip = &State->Flip;

    W32kFlipCheck(Flip);
    if (State->Compositor == NULL || State->Compositor != PsGetCurrentProcess())
        return STATUS_ACCESS_DENIED;
    if (Flip->Nominated || Flip->Snapshot != State->FrameSequence || Request->Window != Flip->Window ||
        Request->SurfaceId != Flip->Surface || Request->Generation != Flip->Generation ||
        Request->UpdateId != Flip->Update || !W32kFlipIsCurrent(State))
    {
        return STATUS_INVALID_PARAMETER;
    }
    Flip->Nominated = TRUE;
    if (Flip->Phase != W32kFlipIndependent)
    {
        Flip->Stats.Nominations++;
        Flip->Phase = W32kFlipCandidate;
    }
    W32kFlipCheck(Flip);
    return STATUS_SUCCESS;
}

static
VOID
W32kFlipGrant(
    _Inout_ PW32K_COMPOSE_SESSION State)
{
    PW32K_FLIP_STATE Flip = &State->Flip;
    const W32K_GPU_OUTPUT *Slot = &Flip->Outputs[Flip->Output];
    const W32K_DX_SURFACE *Dx = &State->Surfaces[Flip->Surface]->Dx;
    RXGK_FLIP_REQUEST Request;
    BOOLEAN Behind;

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Flip->Phase == W32kFlipIndependent);
    ASSERT(!Flip->Stats.Scanout);
    ASSERT(Dx->Publication != NULL);

    if (Dx->Publication->Primaries.Count == 0 || Slot->Owner.Generation == 0 || State->Wake == NULL ||
        !RtlEqualMemory(&Slot->Owner.AdapterLuid, &Dx->AdapterLuid, sizeof(LUID)) ||
        RtlEqualMemory(&Flip->Refused, &Dx->Publication->Primaries, sizeof(Flip->Refused)))
    {
        return;
    }
    Behind = W32kFlipIsBehind(State);
    if (Behind ? KeQueryInterruptTime() - Dx->Publication->Published >= W32K_FLIP_BEHIND_MS * 10000ULL : !Dx->Publication->Idle)
        return;

    RtlZeroMemory(&Request, sizeof(Request));
    Request.Adapter = Slot->Owner.AdapterLuid;
    Request.Source = Slot->Owner.VidPnSourceId;
    Request.Generation = Slot->Owner.Generation;
    Request.Revision = Flip->Snapshot;
    Request.Update = Flip->Update;
    Request.Window = Flip->Window;
    Request.Process = (ULONG_PTR)Dx->Producer;
    Request.Wake = (ULONG_PTR)State->Wake;
    Request.Frame.Set = Dx->Publication->Primaries;
    if (W32kFlipControl(&Request, RXGK_FLIP_GRANT) != STATUS_SUCCESS)
        return;
    Request.Process = 0;
    Request.Wake = 0;
    Flip->Grant = Request;
    Flip->Stats.Scanout = TRUE;
    ASSERT(!Behind || Dx->Publication->Published != 0);
    Flip->BehindSince = Behind ? Dx->Publication->Published : 0;
}

VOID
W32kFlipPresented(
    _Inout_ PW32K_COMPOSE_SESSION State)
{
    PW32K_FLIP_STATE Flip = &State->Flip;

    W32kFlipCheck(Flip);
    if (Flip->Beside)
    {
        Flip->Beside = FALSE;
        return;
    }
    if (Flip->Nominated && Flip->Snapshot == State->FrameSequence && W32kFlipIsCurrent(State))
    {
        ASSERT(Flip->Phase == W32kFlipCandidate || Flip->Phase == W32kFlipIndependent);
        if (Flip->Phase == W32kFlipCandidate)
        {
            Flip->Stats.Grants++;
            Flip->Stats.Window = Flip->Window;
            Flip->Phase = W32kFlipIndependent;
        }
        if (!Flip->Stats.Scanout)
            W32kFlipGrant(State);
    }
    else
    {
        W32kFlipRevoke(State);
        Flip->Phase = W32kFlipComposed;
    }
    Flip->Stats.Presented++;
    Flip->Snapshot = 0;
    Flip->Nominated = FALSE;
    W32kFlipCheck(Flip);
}

VOID
W32kFlipResolveShares(
    _Inout_ RXGK_PRIMARY_FRAME *Frame,
    _In_ ULONG Handle,
    _In_ ULONG Share)
{
    PULONG Value;
    ULONG Index;

    PAGED_CODE();
    ASSERT(!W32kIsUserLocked());

    if (Frame->Set.Count > ARRAYSIZE(Frame->Set.Shares) || Frame->Slot >= Frame->Set.Count ||
        Frame->Set.Shares[Frame->Slot] != Handle)
    {
        Frame->Set.Count = 0;
        return;
    }
    for (Index = 0; Index < Frame->Set.Count; Index++)
    {
        Value = &Frame->Set.Shares[Index];
        if (Index == Frame->Slot)
        {
            *Value = Share;
        }
        else if (!NT_SUCCESS(W32kResolveDxShare(ULongToHandle(*Value), Value)))
        {
            Frame->Set.Count = 0;
            return;
        }
    }
}

/* The frame is one of a set of distinct buffers the display can show as they are */
static
BOOLEAN
W32kFlipIsValidPrimary(
    _In_ const RXGK_PRIMARY_FRAME *Primary,
    _In_ const DWM_DX_SURFACE_EXCHANGE *Request)
{
    const RXGK_PRIMARY_SET *Set = &Primary->Set;
    ULONG Index;
    ULONG Other;

    if (Set->Count < 2 || Set->Count > ARRAYSIZE(Set->Shares) || Primary->Slot >= Set->Count || Set->Device == 0 ||
        Primary->Released == 0 || Primary->Released == Request->ReadyEvent ||
        Set->Shares[Primary->Slot] != Request->GlobalShare ||
        Request->Flags != (DWM_DX_PUBLISH_RETAINED | DWM_DX_PUBLISH_FLIP) ||
        Request->Rotation > DWM_DX_ROTATION_IDENTITY || Request->ColorSpace != 0)
    {
        return FALSE;
    }
    for (Index = 0; Index < Set->Count; Index++)
    {
        if (Set->Allocations[Index] == 0 || Set->Shares[Index] == 0)
            return FALSE;
        for (Other = 0; Other < Index; Other++)
        {
            if (Set->Allocations[Other] == Set->Allocations[Index] || Set->Shares[Other] == Set->Shares[Index])
                return FALSE;
        }
    }
    return TRUE;
}

/* Shows a published frame directly; returns FALSE when the compositor has to draw it. Leaves and enters the user lock */
BOOLEAN
W32kFlipPublish(
    _Inout_ PW32K_COMPOSE_SESSION State,
    _In_ PW32K_WINDOW Source,
    _Inout_ PW32K_REDIRECTION Redirection,
    _In_ const DWM_DX_SURFACE_EXCHANGE *Request,
    _In_ const RXGK_PRIMARY_FRAME *Primary,
    _Inout_ PNTSTATUS Result)
{
    PW32K_FLIP_STATE Flip = &State->Flip;
    PW32K_DX_SURFACE Dx = &Redirection->Dx;
    RXGK_FLIP_REQUEST Submit;
    NTSTATUS Status;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Redirection->Window == Source);
    ASSERT(Dx->Publication != NULL);
    ASSERT(Dx->Publication->UpdateId == Request->UpdateId);

    if (W32kIsDxClientPlaced(Source, Dx) && W32kFlipIsValidPrimary(Primary, Request))
        Dx->Publication->Primaries = Primary->Set;

    if (!Flip->Stats.Scanout || (Flip->Surface != Request->SurfaceId && Flip->Window != Request->Window))
        return FALSE;
    if (Flip->Surface != Request->SurfaceId || Flip->Window != Request->Window || !W32kFlipWindowFits(State, Source) ||
        !RtlEqualMemory(&Flip->Grant.Adapter, &Request->AdapterLuid, sizeof(LUID)) ||
        !RtlEqualMemory(&Flip->Grant.Frame.Set, &Dx->Publication->Primaries, sizeof(Primary->Set)))
    {
        W32kFlipEvent(State);
        return FALSE;
    }
    Submit = Flip->Grant;
    Submit.Frame = *Primary;
    Submit.Update = Request->UpdateId;
    Flip->Update = Request->UpdateId;
    Flip->Generation = Request->Generation;
    W32kLeaveUser();
    Status = W32kFlipControl(&Submit, RXGK_FLIP_SUBMIT);
    W32kEnterUserExclusive();
    if (Status == STATUS_SUCCESS)
    {
        Flip->Stats.Latches++;
        Flip->BehindSince = 0;
    }
    else
    {
        Flip->Stats.Fallbacks++;
    }
    if (Status == STATUS_NOT_SUPPORTED)
        Flip->Refused = Submit.Frame.Set;
    if (!Flip->Stats.Scanout || Flip->Grant.Generation != Submit.Generation || Flip->Grant.Revision != Submit.Revision ||
        Flip->Update != Submit.Update)
    {
        return TRUE;
    }
    Redirection = State->Surfaces[Flip->Surface];
    if (Status == STATUS_SUCCESS && Redirection != NULL && Redirection->Dx.PublishedUpdateId == Submit.Update &&
        Redirection->Dx.Generation == Flip->Generation)
    {
        Redirection->Dx.ConsumedUpdateId = Submit.Update;
        *Result = DWM_PRIMARY_LATCHED;
        return TRUE;
    }
    W32kFlipEvent(State);
    return TRUE;
}

NTSTATUS
W32kFlipQueryStats(
    _Out_ PVOID User)
{
    DWM_FLIP_STATS Stats;
    NTSTATUS Status = STATUS_SUCCESS;

    PAGED_CODE();
    C_ASSERT(sizeof(DWM_FLIP_STATS) <= sizeof(DWM_DX_SURFACE_EXCHANGE));

    W32kEnterUserExclusive();
    W32kFlipCheck(&W32kComposeState()->Flip);
    Stats = W32kComposeState()->Flip.Stats;
    W32kLeaveUser();
    _SEH2_TRY
    {
        ProbeForWrite(User, sizeof(Stats), sizeof(ULONG));
        RtlCopyMemory(User, &Stats, sizeof(Stats));
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    return Status;
}
