/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     The compositor of the session: its attach, the frames it pulls and the surfaces it reads
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "userp.h"
#include "composep.h"
#include "dpivirt.h"
#include <ndk/lpctypes.h>

static
VOID
NTAPI
W32kInitializeComposeSession(
    _Inout_ PVOID Part)
{
    PW32K_COMPOSE_SESSION State = Part;

    InitializeListHead(&State->Redirections);
    InitializeListHead(&State->Publications);
    InitializeListHead(&State->Reads);
    InitializeListHead(&State->ScreenReads);
    ExInitializePushLock(&State->DamageLock);
    State->NextGeneration = 1;
    State->CaptureStamp = 1;
}

W32K_DEFINE_SESSION_PART(W32kComposeSession, W32K_COMPOSE_SESSION, W32kInitializeComposeSession);

PW32K_COMPOSE_SESSION
W32kComposeState(VOID)
{
    return W32K_FULL_SESSION(W32kComposeSession, W32K_COMPOSE_SESSION);
}

VOID
W32kLockDamage(
    _Inout_ PW32K_COMPOSE_SESSION State)
{
    KeEnterCriticalRegion();
    ExAcquirePushLockExclusiveEx(&State->DamageLock, 0);
}

VOID
W32kUnlockDamage(
    _Inout_ PW32K_COMPOSE_SESSION State)
{
    ExReleasePushLockExclusiveEx(&State->DamageLock, 0);
    KeLeaveCriticalRegion();
}

VOID
W32kAddDamageLocked(
    _Inout_ PW32K_COMPOSE_SESSION State,
    _In_opt_ const RECTL *Rect,
    _In_ BOOLEAN Full)
{
    ASSERT(KeAreApcsDisabled());

    if (State->Compositor == NULL)
        return;
    if (Rect != NULL)
        W32kUnionRectl(&State->Damage, Rect);
    if (Full)
        State->FullDamage = TRUE;
    ASSERT(State->Wake != NULL);
    /* The compositor takes all damage with its next frame: one wake for it is enough */
    if (!State->Damaged)
        KeSetEvent(State->Wake, IO_NO_INCREMENT, FALSE);
    State->Damaged = TRUE;
}

static
VOID
W32kReleaseFrameSections(
    _Inout_ PW32K_COMPOSE_SESSION State)
{
    ULONG Slot;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(State->FrameCount <= DWM_MAX_WINDOWS);

    for (Slot = 0; Slot < ARRAYSIZE(State->FrameSections); Slot++)
    {
        if (State->FrameSections[Slot] != NULL)
            ObDereferenceObject(State->FrameSections[Slot]);
        State->FrameSections[Slot] = NULL;
    }
}

BOOLEAN
W32kIsCompositorCaller(VOID)
{
    ASSERT(W32kIsUserLocked());
    return W32kComposeState()->Compositor != NULL && W32kComposeState()->Compositor == PsGetCurrentProcess();
}

/* The windows of the compositor carry its output: they show nothing of their own and take no input */
BOOLEAN
W32kIsCompositorOwned(
    _In_ PW32K_WINDOW Window)
{
    ASSERT(W32kIsUserLocked());
    return W32kComposeState()->Compositor != NULL && Window->Thread != NULL &&
           Window->Thread->Process->Process == W32kComposeState()->Compositor;
}

BOOLEAN
W32kIsCompositorAttached(VOID)
{
    ASSERT(W32kIsUserLocked());
    return W32kComposeState()->Compositor != NULL;
}

static
PW32K_PRESENT_GATE
W32kReferencePresentGateLocked(
    _Inout_ PW32K_PRESENT_GATE *Slot)
{
    PW32K_PRESENT_GATE Gate = *Slot;
    LONG References;

    ASSERT(W32kIsUserLocked());

    if (Gate == NULL)
    {
        Gate = ExAllocatePoolZero(NonPagedPoolNx, sizeof(*Gate), W32K_TAG_COMPOSE);
        if (Gate == NULL)
            return NULL;
        Gate->References = 1;
        KeInitializeEvent(&Gate->Event, NotificationEvent, FALSE);
        *Slot = Gate;
    }
    References = InterlockedIncrement(&Gate->References);
    ASSERT(References > 1);
    return Gate;
}

static
VOID
W32kDereferencePresentGate(
    _Inout_ PW32K_PRESENT_GATE Gate)
{
    LONG References = InterlockedDecrement(&Gate->References);

    ASSERT(References >= 0);
    if (References == 0)
        ExFreePoolWithTag(Gate, W32K_TAG_COMPOSE);
}

static
VOID
W32kOpenPresentGate(
    _In_opt_ PW32K_PRESENT_GATE Gate)
{
    PW32K_PRESENT_GATE Next;

    for (; Gate != NULL; Gate = Next)
    {
        Next = Gate->Next;
        KeSetEvent(&Gate->Event, IO_NO_INCREMENT, FALSE);
        W32kDereferencePresentGate(Gate);
    }
}

/* The compositor takes the next frame. One it took before and never presented is lost: this one shows what that had, and
 * who waits for the lost one waits for this. TRUE when a frame was lost */
static
BOOLEAN
W32kPullPresentGateLocked(
    _Inout_ PW32K_COMPOSE_SESSION State)
{
    BOOLEAN Lost = State->FramePulled || State->ContentTaken;
    PW32K_PRESENT_GATE *Slot = &State->PulledGate;

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(State->PulledGate == NULL || State->FramePulled);

    while (*Slot != NULL)
        Slot = &(*Slot)->Next;
    *Slot = State->Gate;
    State->Gate = NULL;
    State->FramePulled = TRUE;
    State->ContentTaken = FALSE;
    return Lost;
}

/* The screen shows the frame the compositor took last */
static
VOID
W32kFrameDone(
    _Inout_ PW32K_COMPOSE_SESSION State)
{
    PW32K_PRESENT_GATE Gate;

    ASSERT(W32kIsUserLockedExclusive());

    W32kLockDamage(State);
    Gate = State->PulledGate;
    State->PulledGate = NULL;
    State->FramePulled = FALSE;
    State->ContentTaken = FALSE;
    W32kUnlockDamage(State);
    W32kOpenPresentGate(Gate);
}

static
BOOLEAN
W32kIsDwmImage(VOID)
{
    static const UNICODE_STRING Suffix = RTL_CONSTANT_STRING(L"\\System32\\dwm.exe");
    UNICODE_STRING SystemRoot;
    UNICODE_STRING Head;
    UNICODE_STRING Tail;
    PUNICODE_STRING Image;
    ULONG Length = 0;
    BOOLEAN Match = FALSE;
    NTSTATUS Status;

    PAGED_CODE();

    Status = ZwQueryInformationProcess(NtCurrentProcess(), ProcessImageFileNameWin32, NULL, 0, &Length);
    if (Status != STATUS_INFO_LENGTH_MISMATCH || Length < sizeof(UNICODE_STRING) || Length > 0x10000)
        return FALSE;
    Image = ExAllocatePoolWithTag(PagedPool, Length, W32K_TAG_COMPOSE);
    if (Image == NULL)
        return FALSE;
    Status = ZwQueryInformationProcess(NtCurrentProcess(), ProcessImageFileNameWin32, Image, Length, &Length);
    RtlInitUnicodeString(&SystemRoot, SharedUserData->NtSystemRoot);
    if (NT_SUCCESS(Status) && Image->Buffer != NULL && Image->Length <= Image->MaximumLength &&
        Image->Length == SystemRoot.Length + Suffix.Length)
    {
        ASSERT((Image->Length & 1) == 0);
        Head.Length = Head.MaximumLength = SystemRoot.Length;
        Head.Buffer = Image->Buffer;
        Tail.Length = Tail.MaximumLength = Suffix.Length;
        Tail.Buffer = (PWCH)((PUCHAR)Image->Buffer + SystemRoot.Length);
        Match = RtlEqualUnicodeString(&Head, &SystemRoot, TRUE) && RtlEqualUnicodeString(&Tail, &Suffix, TRUE);
    }
    ExFreePoolWithTag(Image, W32K_TAG_COMPOSE);
    return Match;
}

static
VOID
W32kRedrawComposedDesktop(VOID)
{
    PW32K_DESKTOP Desktop;
    PW32K_WINDOW DesktopWindow;

    ASSERT(W32kIsUserLockedExclusive());

    W32kInvalidateDces();
    Desktop = W32kGetInputDesktop();
    DesktopWindow = Desktop != NULL ? W32kGetDesktopWindow(Desktop) : NULL;
    if (DesktopWindow != NULL)
        W32kRedrawWindow(DesktopWindow, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_FRAME | RDW_ALLCHILDREN);
}

static
VOID
W32kPostCompositionChanged(VOID)
{
    PW32K_DESKTOP Desktop = W32kGetInputDesktop();
    W32K_POOL_LOCK HandlesLock;
    PW32K_WINDOW Window;
    PW32K_QUEUE Queue;
    HWND *Handles;
    ULONG Count;
    ULONG Index;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());

    Count = Desktop != NULL ? W32kSnapshotTopLevel(Desktop, &Handles, &HandlesLock) : 0;
    if (Count == 0)
        return;
    for (Index = 0; Index < Count; Index++)
    {
        Window = W32kValidateWindow(Handles[Index]);
        Queue = Window != NULL ? W32kWindowQueue(Window) : NULL;
        if (Queue != NULL)
            W32kPostMessage(Queue, Handles[Index], WM_DWMCOMPOSITIONCHANGED, 0, 0);
    }
    W32kFreeSnapshot(Handles, &HandlesLock);
}

static
VOID
W32kDetachCompositor(
    _Inout_ PW32K_COMPOSE_SESSION State)
{
    PW32K_PRESENT_GATE Gate;
    PW32K_PRESENT_GATE PulledGate;
    PEPROCESS Process;
    PLIST_ENTRY Entry;
    PLIST_ENTRY Next;
    PKEVENT Wake;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(State->Compositor != NULL);

    W32kFlipEvent(State);
    for (Entry = State->Redirections.Flink; Entry != &State->Redirections; Entry = Next)
    {
        Next = Entry->Flink;
        W32kParkRedirection(State, CONTAINING_RECORD(Entry, W32K_REDIRECTION, Link));
    }
    W32kDrainDxPublications(State, FALSE);
    W32kFailWindowReads(State);
    W32kFailScreenReads(State);
    W32kSetPointerComposed(FALSE);
    State->ClosedCount = 0;

    W32kLockDamage(State);
    Process = State->Compositor;
    Wake = State->Wake;
    Gate = State->Gate;
    PulledGate = State->PulledGate;
    State->Compositor = NULL;
    State->Wake = NULL;
    State->Gate = NULL;
    State->PulledGate = NULL;
    State->FramePulled = FALSE;
    State->ContentTaken = FALSE;
    State->Damaged = FALSE;
    State->FullDamage = FALSE;
    State->Occluded = FALSE;
    RtlZeroMemory(&State->Damage, sizeof(State->Damage));
    W32kUnlockDamage(State);

    W32kReleaseFrameSections(State);
    State->FrameCount = 0;
    RtlZeroMemory(&State->FrameScreen, sizeof(State->FrameScreen));
    if (State->RedirectionStarted != NULL)
        KeClearEvent(State->RedirectionStarted);
    W32kOpenPresentGate(Gate);
    W32kOpenPresentGate(PulledGate);
    W32kSetCompositor(NULL);
    W32kSetDpiVirtualization(FALSE);
    W32kDropScreenCopy();
    W32kRedrawComposedDesktop();
    ObDereferenceObject(Wake);
    ObDereferenceObject(Process);
}

static
NTSTATUS
W32kCreateWakeEvent(
    _Out_ PHANDLE Handle,
    _Out_ PKEVENT *Event)
{
    OBJECT_ATTRIBUTES Attributes;
    NTSTATUS Status;

    PAGED_CODE();

    *Handle = NULL;
    *Event = NULL;
    InitializeObjectAttributes(&Attributes, NULL, 0, NULL, NULL);
    Status = ZwCreateEvent(Handle, EVENT_ALL_ACCESS, &Attributes, SynchronizationEvent, FALSE);
    if (!NT_SUCCESS(Status))
    {
        *Handle = NULL;
        return Status;
    }
    Status = ObReferenceObjectByHandle(*Handle, EVENT_MODIFY_STATE, *ExEventObjectType, KernelMode, (PVOID *)Event,
                                       NULL);
    if (!NT_SUCCESS(Status))
    {
        ZwClose(*Handle);
        *Handle = NULL;
        *Event = NULL;
    }
    return Status;
}

static
NTSTATUS
W32kDwmAttachRequest(
    _In_ PVOID User)
{
    PW32K_COMPOSE_SESSION State;
    PW32K_DESKTOP Desktop;
    PEPROCESS Process = PsGetCurrentProcess();
    DWM_ATTACH Request;
    HANDLE Handle = NULL;
    PKEVENT Event = NULL;
    BOOLEAN Attached;
    NTSTATUS Status = STATUS_SUCCESS;

    PAGED_CODE();

    _SEH2_TRY
    {
        ProbeForWrite(User, sizeof(Request), sizeof(ULONG));
        Request = *(volatile DWM_ATTACH *)User;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        _SEH2_YIELD(return _SEH2_GetExceptionCode());
    }
    _SEH2_END;

    if (Request.Attach > 1)
        return STATUS_INVALID_PARAMETER;
    W32kReleaseGpuOutputs(W32kComposeState());
    if (Request.Attach != 0)
    {
        /* FIXME: Windows names its compositor by the security identifier of its token, this takes the image */
        if (PsGetProcessWow64Process(Process) != NULL || !W32kIsDwmImage())
            return STATUS_ACCESS_DENIED;
        Status = W32kCreateWakeEvent(&Handle, &Event);
        if (!NT_SUCCESS(Status))
            return Status;
    }

    W32kEnterUserExclusive();
    State = W32kComposeState();
    if (State->Compositor != NULL && State->Compositor != Process)
    {
        Status = STATUS_ACCESS_DENIED;
    }
    else
    {
        Attached = State->Compositor != NULL;
        if (Attached)
            W32kDetachCompositor(State);
        ASSERT(State->Compositor == NULL);
        if (Request.Attach != 0)
        {
            ASSERT(Event != NULL);
            ObReferenceObject(Process);
            W32kLockDamage(State);
            State->Compositor = Process;
            State->Wake = Event;
            Event = NULL;
            W32kAddDamageLocked(State, NULL, TRUE);
            W32kUnlockDamage(State);
            W32kSetCompositor(Process);
            W32kSetDpiVirtualization(TRUE);
            W32kAdoptRedirections(State);
            Desktop = W32kGetInputDesktop();
            if (Desktop != NULL && W32kGetDesktopWindow(Desktop) != NULL)
                W32kUpdateLayersBelow(W32kGetDesktopWindow(Desktop));
            W32kRedrawComposedDesktop();
            if (State->RedirectionStarted != NULL)
                KeSetEvent(State->RedirectionStarted, IO_NO_INCREMENT, FALSE);
        }
        if (Attached != (State->Compositor != NULL))
            W32kPostCompositionChanged();
    }
    W32kLeaveUser();

    if (Event != NULL)
        ObDereferenceObject(Event);
    if (!NT_SUCCESS(Status))
    {
        if (Handle != NULL)
            ZwClose(Handle);
        return Status;
    }

    _SEH2_TRY
    {
        ((volatile DWM_ATTACH *)User)->hWake = Handle;
        ((volatile DWM_ATTACH *)User)->hVblank = NULL;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;

    if (!NT_SUCCESS(Status) && Handle != NULL)
    {
        W32kEnterUserExclusive();
        State = W32kComposeState();
        if (State->Compositor == Process)
        {
            W32kDetachCompositor(State);
            W32kPostCompositionChanged();
        }
        W32kLeaveUser();
        ZwClose(Handle);
    }
    return Status;
}

BOOLEAN
W32kIsFrameWindow(
    _In_ PW32K_COMPOSE_SESSION State,
    _In_ PW32K_WINDOW Window)
{
    ASSERT(W32kIsUserLockedExclusive());

    if (!(Window->Style & WS_VISIBLE))
        return FALSE;
    if ((Window->Style & WS_MINIMIZE) && (Window->Redirection == NULL || !W32kIsMinimizing(Window->Redirection)))
        return FALSE;
    if (Window->Flags & W32K_WINDOW_KERNEL_DESTROYED)
        return FALSE;
    if (Window->Thread != NULL && Window->Thread->Process->Process == State->Compositor)
        return FALSE;
    /* A layered window has no picture until its attributes are set or UpdateLayeredWindow draws it */
    if ((Window->ExStyle & WS_EX_LAYERED) && !Window->LayeredKeepsPicture &&
        !(Window->Flags & (W32K_WINDOW_LAYERED_INFO | W32K_WINDOW_LAYERED_DRAWN)))
        return FALSE;
    return Window->WindowRect.right > Window->WindowRect.left && Window->WindowRect.bottom > Window->WindowRect.top;
}

#define W32K_CLOAKED_OFFSET (-0x10000)

static
ULONG
W32kShownGeneration(
    _In_ const W32K_REDIRECTION *Redirection)
{
    return Redirection->Held.Section != NULL ? Redirection->Held.Generation : Redirection->Generation;
}

static
VOID
W32kFillFrameWindow(
    _In_ PW32K_REDIRECTION Redirection,
    _In_ BOOLEAN Damaged,
    _Out_ PDWM_WIN Out)
{
    const W32K_HELD_PICTURE *Held = &Redirection->Held;
    PW32K_WINDOW Window = Redirection->Window;
    RECT WindowRect;
    RECT ClientRect;
    RECT Area;
    SIZE Content;

    ASSERT(W32kIsUserLockedExclusive());

    W32kMotionPlace(Redirection, &WindowRect, &ClientRect);
    RtlZeroMemory(Out, sizeof(*Out));
    Out->x = WindowRect.left;
    Out->y = WindowRect.top;
    Out->cx = WindowRect.right - WindowRect.left;
    Out->cy = WindowRect.bottom - WindowRect.top;
    /* The compositor still takes the frames of a cloaked window, but shows it nowhere */
    if (Window->Flags & W32K_WINDOW_CLOAKED)
    {
        Out->x += W32K_CLOAKED_OFFSET;
        Out->y += W32K_CLOAKED_OFFSET;
    }
    Out->SurfaceId = Redirection->SurfaceId;
    Out->Generation = W32kShownGeneration(Redirection);
    Out->Stride = Held->Section != NULL ? Held->Stride : Redirection->Stride;
    Out->Damaged = Damaged;
    Out->Alpha = 255;
    if (Window->ExStyle & WS_EX_LAYERED)
    {
        if (Window->LayeredFlags & LWA_ALPHA)
        {
            Out->Alpha = Window->LayeredAlpha;
            Out->LayerFlags |= DWM_LWA_ALPHA;
        }
        if (Window->LayeredFlags & LWA_COLORKEY)
        {
            Out->ColorKey = W32kBgrxColorKey(Window->LayeredKey);
            Out->LayerFlags |= DWM_LWA_COLORKEY;
        }
        if (Window->LayeredPixelAlpha)
            Out->LayerFlags |= DWM_WINDOW_PREMULTIPLIED_ALPHA;
    }
    if (Held->Section != NULL)
    {
        Out->BaseUpdateId = Held->UpdateId;
        Out->BasePreviousUpdateId = Held->PreviousUpdateId;
        Out->BaseDirtyRect = Held->PublishedDirty;
        Out->BaseWidth = (ULONG)Held->Width;
        Out->BaseHeight = (ULONG)Held->Height;
    }
    else
    {
        Out->BaseUpdateId = Redirection->UpdateId;
        Out->BasePreviousUpdateId = Redirection->PreviousUpdateId;
        Out->BaseDirtyRect = Redirection->PublishedDirty;
        Out->BaseWidth = (ULONG)Redirection->Width;
        Out->BaseHeight = (ULONG)Redirection->Height;
    }
    Out->BasePitch = Out->Stride;
    /* Without the memory for a larger bitmap the window shows the part that has one */
    if (Out->BaseWidth != 0 && (ULONG)Out->cx > Out->BaseWidth)
        Out->cx = (LONG)Out->BaseWidth;
    if (Out->BaseHeight != 0 && (ULONG)Out->cy > Out->BaseHeight)
        Out->cy = (LONG)Out->BaseHeight;
    Out->BaseFormat = DWM_DX_FORMAT_B8G8R8A8_UNORM;
    Out->ClientX = ClientRect.left - WindowRect.left;
    Out->ClientY = ClientRect.top - WindowRect.top;
    Out->ClientWidth = ClientRect.right - ClientRect.left;
    Out->ClientHeight = ClientRect.bottom - ClientRect.top;
    if (W32kDpiContentArea(Window, &WindowRect, &ClientRect, &Area, &Content) != 0 && Content.cx > 0 && Content.cy > 0)
    {
        Out->ClientX = Area.left - WindowRect.left;
        Out->ClientY = Area.top - WindowRect.top;
        Out->ClientWidth = Area.right - Area.left;
        Out->ClientHeight = Area.bottom - Area.top;
        Out->BaseClientWidth = (ULONG)Content.cx;
        Out->BaseClientHeight = (ULONG)Content.cy;
    }
    /* The compositor draws the composition targets of the children with the top-level window */
    if (Redirection->Child)
        return;
    Out->WindowHandle = (ULONGLONG)(ULONG_PTR)W32kWindowHandle(Window);
    Out->DCompTargetFlags = W32kDCompositionQueryWindowTargets(W32kWindowHandle(Window));
}

static
VOID
W32kScreenRectl(
    _In_ const RECT *Rect,
    _Out_ PRECTL Out)
{
    Out->left = Rect->left;
    Out->top = Rect->top;
    Out->right = Rect->right;
    Out->bottom = Rect->bottom;
}

BOOLEAN
W32kHasFrameContent(
    _In_ PW32K_REDIRECTION Redirection)
{
    PW32K_REDIRECTION Child;

    if (Redirection->Generation != 0 ? Redirection->UpdateId != 0 :
        (Redirection->Window->ExStyle & WS_EX_NOREDIRECTIONBITMAP) != 0)
    {
        return TRUE;
    }
    for (Child = W32kNextChildFrame(Redirection->Window, NULL); Child != NULL;
         Child = W32kNextChildFrame(Redirection->Window, Child))
    {
        if (W32kHasDxContent(Child))
            return TRUE;
    }
    return W32kHasDxContent(Redirection) ||
           W32kDCompositionQueryWindowTargets(W32kWindowHandle(Redirection->Window)) != 0;
}

/* Puts an entry in the next slot of the frame; returns whether the previous frame had another one there */
static
BOOLEAN
W32kTakeFrameSlot(
    _Inout_ PW32K_COMPOSE_SESSION State,
    _Inout_ PW32K_REDIRECTION Redirection,
    _In_ ULONG Slot)
{
    PVOID Section = Redirection->Held.Section != NULL ? Redirection->Held.Section : Redirection->Section;
    ULONG Generation = W32kShownGeneration(Redirection);
    BOOLEAN Reordered;

    ASSERT(Slot < DWM_MAX_WINDOWS);
    Reordered = Slot >= State->FrameCount || State->FrameSurfaces[Slot] != Redirection->SurfaceId ||
                State->FrameGenerations[Slot] != Generation;
    State->FrameSurfaces[Slot] = Redirection->SurfaceId;
    State->FrameGenerations[Slot] = Generation;
    ASSERT(State->FrameSections[Slot] == NULL);
    if (Section != NULL)
        ObReferenceObject(Section);
    State->FrameSections[Slot] = Section;
    Redirection->FrameSequence = State->FrameSequence;
    return Reordered;
}

/* Adds what changed of the frame of a child window to the damage; returns whether anything did */
/* Adds the pixels a new frame changed; returns FALSE when the layer is not where the last frame had it */
static
BOOLEAN
W32kDamageLayer(
    _Inout_ PW32K_REDIRECTION Redirection,
    _In_ const DWM_WIN *Out,
    _Inout_ PRECTL Content)
{
    BOOLEAN Exact = Out->DxPreviousUpdateId != 0;
    BOOLEAN Same;
    ULONG Count;
    ULONG Index;
    RECTL Layer;
    RECTL Rect;
    RECTL Clip;

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Out->DxDirty.Count <= DWM_MAX_DX_DIRTY_RECTS);

    RtlZeroMemory(&Layer, sizeof(Layer));
    if (Out->DxGlobalShare != 0 && Out->DxUpdateId != 0)
    {
        Layer.left = Out->DxClientX;
        Layer.top = Out->DxClientY;
        Layer.right = Out->DxClientX + (LONG)Out->DxDrawWidth;
        Layer.bottom = Out->DxClientY + (LONG)Out->DxDrawHeight;
    }
    Same = RtlEqualMemory(&Redirection->ShownLayer, &Layer, sizeof(Layer)) &&
           RtlEqualMemory(&Redirection->ShownClip, &Out->DxClip, sizeof(Out->DxClip));
    Redirection->ShownLayer = Layer;
    Redirection->ShownClip = Out->DxClip;
    if (!Same || !Redirection->LayerDamaged)
        return Same;
    if (W32kRedirectionTopLevel(Redirection->Window)->Flags & W32K_WINDOW_CLOAKED)
        return TRUE;
    Count = Exact ? Out->DxDirty.Count : 1;
    for (Index = 0; Index < Count; Index++)
    {
        Rect = Layer;
        if (Exact)
        {
            Rect.left = Layer.left + Out->DxDirty.Rects[Index].left;
            Rect.top = Layer.top + Out->DxDirty.Rects[Index].top;
            Rect.right = Layer.left + Out->DxDirty.Rects[Index].right;
            Rect.bottom = Layer.top + Out->DxDirty.Rects[Index].bottom;
        }
        if (!W32kIntersectRectl(&Clip, &Rect, &Out->DxClip))
            continue;
        Clip.left += Out->x;
        Clip.top += Out->y;
        Clip.right += Out->x;
        Clip.bottom += Out->y;
        W32kUnionRectl(Content, &Clip);
    }
    return TRUE;
}

static
BOOLEAN
W32kDamageChildFrame(
    _Inout_ PW32K_REDIRECTION Redirection,
    _In_ const DWM_WIN *Out,
    _In_ BOOLEAN Changed,
    _Inout_ PRECTL Damage,
    _Inout_ PRECTL Content)
{
    BOOLEAN Published = Redirection->LayerDamaged;
    BOOLEAN Same = W32kDamageLayer(Redirection, Out, Content);
    RECTL Rect;
    RECT Shown;

    ASSERT(W32kIsUserLockedExclusive());

    Shown.left = Out->x + Out->DxClip.left;
    Shown.top = Out->y + Out->DxClip.top;
    Shown.right = Out->x + Out->DxClip.right;
    Shown.bottom = Out->y + Out->DxClip.bottom;
    Redirection->LayerDamaged = FALSE;
    if (Redirection->Shown && !Redirection->WholeDamaged && !Changed && Same &&
        RtlEqualMemory(&Redirection->ShownRect, &Shown, sizeof(Shown)))
    {
        return Published;
    }
    if (Redirection->Shown)
    {
        W32kScreenRectl(&Redirection->ShownRect, &Rect);
        W32kUnionRectl(Damage, &Rect);
    }
    W32kScreenRectl(&Shown, &Rect);
    W32kUnionRectl(Damage, &Rect);
    Redirection->WholeDamaged = FALSE;
    Redirection->Shown = TRUE;
    Redirection->ShownRect = Shown;
    return TRUE;
}

/* The same for a layered child with a bitmap; Drawn says whether that got new pixels */
static
BOOLEAN
W32kDamageLayeredChild(
    _Inout_ PW32K_REDIRECTION Redirection,
    _In_ const DWM_WIN *Out,
    _In_ BOOLEAN Drawn,
    _In_ BOOLEAN Changed,
    _Inout_ PRECTL Damage,
    _Inout_ PRECTL Content)
{
    BOOLEAN Published = Redirection->LayerDamaged;
    BOOLEAN Same = W32kDamageLayer(Redirection, Out, Content);
    RECTL Rect;
    RECT Place;

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Redirection->Child);

    Place.left = Out->x;
    Place.top = Out->y;
    Place.right = Out->x + Out->cx;
    Place.bottom = Out->y + Out->cy;
    Redirection->LayerDamaged = FALSE;
    if (Redirection->Shown && !Redirection->WholeDamaged && !Changed && Same &&
        RtlEqualMemory(&Redirection->ShownRect, &Place, sizeof(Place)))
    {
        if (Drawn)
        {
            Rect.left = Redirection->PublishedDirty.left + Place.left;
            Rect.top = Redirection->PublishedDirty.top + Place.top;
            Rect.right = Redirection->PublishedDirty.right + Place.left;
            Rect.bottom = Redirection->PublishedDirty.bottom + Place.top;
            W32kUnionRectl(Content, &Rect);
        }
        return Drawn || Published;
    }
    if (Redirection->Shown)
    {
        W32kScreenRectl(&Redirection->ShownRect, &Rect);
        W32kUnionRectl(Damage, &Rect);
    }
    W32kScreenRectl(&Place, &Rect);
    W32kUnionRectl(Damage, &Rect);
    Redirection->WholeDamaged = FALSE;
    Redirection->Shown = TRUE;
    Redirection->ShownRect = Place;
    return TRUE;
}

static
VOID
W32kFrameShadowLayer(
    _Out_ PDWM_SHADOW_LAYER Out,
    _In_ const LNTSHADOWLAYER *Layer)
{
    ASSERT(Layer->iOffsetY >= -LNT_SHADOW_OFFSET_MAX && Layer->iOffsetY <= LNT_SHADOW_OFFSET_MAX);
    ASSERT(Layer->uBlur <= LNT_SHADOW_BLUR_MAX);
    ASSERT(Layer->uAlpha <= 255);

    Out->OffsetY = Layer->iOffsetY;
    Out->Blur = Layer->uBlur;
    Out->Alpha = Layer->uAlpha;
}

static
PW32K_WINDOW
W32kComposedDesktopWindow(VOID)
{
    PW32K_DESKTOP Desktop = W32kGetInputDesktop();

    return Desktop != NULL ? W32kGetDesktopWindow(Desktop) : NULL;
}

static
BOOLEAN
W32kHoldRuns(
    _In_ PW32K_WINDOW Desktop,
    _In_ PCWSTR Name)
{
    ULONG Start = (ULONG)(ULONG_PTR)W32kGetPropertyByName(Desktop, Name);

    /* The owner's clock can run a tick ahead of this one: a start up to one hold length ahead counts as held */
    return Start != 0 && W32kGetTickCount() - Start + DWM_COMPOSITION_HOLD_MS < 2 * DWM_COMPOSITION_HOLD_MS;
}

/* The theme and the shell hold the composition while they lay out again: nothing is presented meanwhile */
BOOLEAN
W32kCompositionHeld(
    _In_ PW32K_WINDOW Desktop)
{
    ASSERT(W32kIsUserLocked());
    ASSERT(Desktop->Flags & W32K_WINDOW_DESKTOP);

    if (W32kComposeState()->UpdatesLocker != NULL)
        return TRUE;
    return W32kHoldRuns(Desktop, DWM_PROP_COMPOSITION_HOLD) || W32kHoldRuns(Desktop, DWM_PROP_SHELL_HOLD);
}

VOID
W32kCompositionDesktopChanged(VOID)
{
    PW32K_COMPOSE_SESSION State = W32kComposeState();

    ASSERT(W32kIsUserLockedExclusive());

    W32kLockDamage(State);
    W32kAddDamageLocked(State, NULL, TRUE);
    W32kUnlockDamage(State);
}

VOID
NTAPI
W32kRefreshCompositionFrame(VOID)
{
    ASSERT(W32kIsUserLockedExclusive());
    if (W32kIsCompositorAttached())
        W32kCompositionDesktopChanged();
}

/* The frame of a window tells whether it is the active one */
VOID
W32kCompositionForegroundChanged(VOID)
{
    PW32K_COMPOSE_SESSION State = W32kComposeState();
    PW32K_WINDOW Window = W32kGetForegroundWindow();
    HWND Handle = W32kWindowHandle(Window);
    PW32K_WINDOW Previous;

    ASSERT(W32kIsUserLockedExclusive());

    if (State->Foreground == Handle)
        return;
    Previous = W32kValidateWindow(State->Foreground);
    State->Foreground = Handle;
    if (Previous != NULL)
        W32kCompositionWindowChanged(Previous);
    if (Window != NULL)
        W32kCompositionWindowChanged(Window);
}

/* A window without a picture of its own covers or uncovers the children that the compositor draws in the same top-level
 * window, and only the next frame tells it */
VOID
W32kWakeForChildFrames(
    _Inout_ PW32K_COMPOSE_SESSION State,
    _In_ PW32K_WINDOW Window)
{
    PW32K_WINDOW TopLevel = W32kRedirectionTopLevel(Window);
    PW32K_REDIRECTION Redirection;
    PLIST_ENTRY Entry;

    ASSERT(W32kIsUserLockedExclusive());

    if (TopLevel == NULL || State->Compositor == NULL)
        return;
    for (Entry = State->Redirections.Flink; Entry != &State->Redirections; Entry = Entry->Flink)
    {
        Redirection = CONTAINING_RECORD(Entry, W32K_REDIRECTION, Link);
        if (!Redirection->Child || W32kRedirectionTopLevel(Redirection->Window) != TopLevel)
            continue;
        W32kLockDamage(State);
        W32kAddDamageLocked(State, NULL, FALSE);
        W32kUnlockDamage(State);
        return;
    }
}

/* OldWindow and OldClient are where the window was, WasShown whether it was visible there */
VOID
W32kCompositionPlacementChanged(
    _In_ PW32K_WINDOW Window,
    _In_ const RECT *OldWindow,
    _In_ const RECT *OldClient,
    _In_ BOOLEAN WasShown)
{
    PW32K_COMPOSE_SESSION State = W32kComposeState();

    ASSERT(W32kIsUserLockedExclusive());

    if (Window->Redirection == NULL)
    {
        W32kWakeForChildFrames(State, Window);
        return;
    }
    ASSERT(Window->Redirection->Window == Window);
    if (!Window->Redirection->Child)
        W32kMotionPlacementChanged(State, Window->Redirection, OldWindow, OldClient, WasShown);
    if (Window->Redirection->Held.Section != NULL &&
        OldWindow->right - OldWindow->left == Window->WindowRect.right - Window->WindowRect.left &&
        OldWindow->bottom - OldWindow->top == Window->WindowRect.bottom - Window->WindowRect.top)
    {
        W32kOffsetRect(&Window->Redirection->Held.WindowRect, Window->WindowRect.left - OldWindow->left,
                       Window->WindowRect.top - OldWindow->top);
        W32kOffsetRect(&Window->Redirection->Held.ClientRect, Window->WindowRect.left - OldWindow->left,
                       Window->WindowRect.top - OldWindow->top);
        W32kOffsetRect(&Window->Redirection->Held.NextWindow, Window->WindowRect.left - OldWindow->left,
                       Window->WindowRect.top - OldWindow->top);
        W32kOffsetRect(&Window->Redirection->Held.NextClient, Window->WindowRect.left - OldWindow->left,
                       Window->WindowRect.top - OldWindow->top);
    }
    W32kLockDamage(State);
    W32kAddDamageLocked(State, NULL, FALSE);
    W32kUnlockDamage(State);
}

/* A composition target came to a top-level window, or one went and only the whole screen covers where it was */
VOID
NTAPI
W32kCompositionTargetChanged(
    _In_opt_ HWND TopLevel)
{
    PW32K_WINDOW Window = TopLevel != NULL ? W32kValidateWindow(TopLevel) : NULL;
    PW32K_COMPOSE_SESSION State = W32kComposeState();

    ASSERT(W32kIsUserLockedExclusive());

    if (Window != NULL)
    {
        W32kCompositionWindowChanged(Window);
        return;
    }
    W32kLockDamage(State);
    W32kAddDamageLocked(State, NULL, TRUE);
    W32kUnlockDamage(State);
}

/* The next frame draws the whole new screen from the pictures the windows have */
VOID
W32kCompositionDisplayChanged(VOID)
{
    PW32K_COMPOSE_SESSION State = W32kComposeState();

    ASSERT(W32kIsUserLockedExclusive());

    W32kDiscardScreenCopy(State);
    W32kLockDamage(State);
    State->Occluded = FALSE;
    W32kAddDamageLocked(State, NULL, TRUE);
    W32kUnlockDamage(State);
}

/* A captioned top-level window that hides leaves its last frame to the compositor for the theme's close transition */
VOID
W32kCompositionWindowHiding(
    _In_ PW32K_WINDOW Window)
{
    PW32K_COMPOSE_SESSION State = W32kComposeState();
    PW32K_REDIRECTION Redirection = Window->Redirection;
    PDWM_CLOSED_WINDOW Closed;
    PW32K_WINDOW Desktop = Window->Parent;
    ULONG_PTR Close;
    ULONG Units;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(State->ClosedCount <= DWM_MAX_CLOSED_WINDOWS);

    if (Redirection != NULL)
        Redirection->Motion.Opened = FALSE;
    if (State->Compositor == NULL || Redirection == NULL || State->ClosedCount == DWM_MAX_CLOSED_WINDOWS)
        return;
    ASSERT(Redirection->Window == Window);
    if (!(Window->Style & WS_VISIBLE) || (Window->Style & (WS_CHILD | WS_MINIMIZE)) ||
        (Window->Style & WS_CAPTION) != WS_CAPTION || (Window->ExStyle & WS_EX_TOOLWINDOW))
    {
        return;
    }
    if (Desktop == NULL || !(Desktop->Flags & W32K_WINDOW_DESKTOP) || !W32kIsRedirectedTopLevel(Window) ||
        !W32kHasFrameContent(Redirection) || W32kGetPropertyByName(Window, DWM_PROP_TRANSITIONS_DISABLED) != NULL)
    {
        return;
    }
    /* FIXME: only the documented switch of all animations turns the close transition off, not the minimize animation one */
    if (W32kGetSystemParameterLocked(SPI_GETCLIENTAREAANIMATION) == 0)
        return;
    Close = (ULONG_PTR)W32kGetPropertyByName(Desktop, DWM_PROP_CLOSE_TRANSITION);
    Units = (ULONG)(Close >> 10) & 0xFFu;
    if ((Close & 0x3FFu) == 0 || (Close & 0x3FFu) > 1000 || Units == 0)
        return;

    Closed = &State->Closed[State->ClosedCount++];
    Closed->SurfaceId = Redirection->SurfaceId;
    Closed->Generation = W32kShownGeneration(Redirection);
    Closed->Transition = ((ULONG)Close & ~(0xFFu << 10)) |
                         (DwmScaleTransitionUnits(Units, (ULONG_PTR)W32kGetPropertyByName(Desktop, DWM_PROP_ANIMATION_SCALE)) << 10);
    Closed->Curve = (ULONG)(ULONG_PTR)W32kGetPropertyByName(Desktop, DWM_PROP_CLOSE_TRANSITION_CURVE);
    W32kLockDamage(State);
    W32kAddDamageLocked(State, NULL, FALSE);
    W32kUnlockDamage(State);
}

static
BOOLEAN
W32kTakeRedirectionDirty(
    _Inout_ PW32K_COMPOSE_SESSION State,
    _Inout_ PW32K_REDIRECTION Redirection)
{
    PW32K_HELD_PICTURE Held = &Redirection->Held;
    RECTL Dirty;

    ASSERT(W32kIsUserLockedExclusive());

    if (Held->Section != NULL)
    {
        /* The last drawing before the new size may not have been in a frame yet */
        if (Held->Dirty.left >= Held->Dirty.right || Held->Dirty.top >= Held->Dirty.bottom)
            return FALSE;
        State->NextUpdateId++;
        Held->PreviousUpdateId = Held->UpdateId;
        Held->UpdateId = State->NextUpdateId;
        Held->PublishedDirty = Held->Dirty;
        RtlZeroMemory(&Held->Dirty, sizeof(Held->Dirty));
        Redirection->WholeDamaged = TRUE;
        return TRUE;
    }
    W32kLockDamage(State);
    Dirty = Redirection->Dirty;
    RtlZeroMemory(&Redirection->Dirty, sizeof(Redirection->Dirty));
    W32kUnlockDamage(State);

    if (Dirty.left >= Dirty.right || Dirty.top >= Dirty.bottom)
        return FALSE;
    ASSERT(Dirty.left >= 0 && Dirty.top >= 0);
    ASSERT(Dirty.right <= Redirection->Width && Dirty.bottom <= Redirection->Height);
    State->NextUpdateId++;
    ASSERT(State->NextUpdateId != 0);
    Redirection->PreviousUpdateId = Redirection->UpdateId;
    Redirection->UpdateId = State->NextUpdateId;
    Redirection->PublishedDirty = Dirty;
    return TRUE;
}

/*
 * Windows shows a window with a caption or borders before its program has drawn anything. A short wait keeps the
 * empty client area off the screen when the program is about to draw it.
 */
static
BOOLEAN
W32kRevealUndrawnWindow(
    _Inout_ PW32K_COMPOSE_SESSION State,
    _Inout_ PW32K_REDIRECTION Redirection)
{
    ULONGLONG Now;

    ASSERT(W32kIsUserLockedExclusive());

    if (Redirection->Surface == NULL || Redirection->UpdateId != 0 || !W32kHasComposedFrame(Redirection->Window) ||
        (Redirection->Window->ExStyle & WS_EX_LAYERED))
    {
        return TRUE;
    }
    Now = KeQueryInterruptTime();
    if (Redirection->UndrawnSince == 0)
        Redirection->UndrawnSince = Now;
    ASSERT(Now >= Redirection->UndrawnSince);
    W32kLockDamage(State);
    if (Redirection->Dirty.left >= Redirection->Dirty.right || Redirection->Dirty.top >= Redirection->Dirty.bottom)
    {
        if (!Redirection->Revealed && Now - Redirection->UndrawnSince < W32K_FIRST_DRAW_MS * 10000ULL)
        {
            W32kUnlockDamage(State);
            return FALSE;
        }
        Redirection->Dirty.left = 0;
        Redirection->Dirty.top = 0;
        Redirection->Dirty.right = Redirection->Width;
        Redirection->Dirty.bottom = Redirection->Height;
    }
    W32kUnlockDamage(State);
    return TRUE;
}

/*
 * A new window comes to the screen when its whole tree has painted, and between BeginPaint and EndPaint the screen
 * keeps the picture from before.
 */
static
BOOLEAN
W32kDefersPicture(
    _Inout_ PW32K_COMPOSE_SESSION State,
    _Inout_ PW32K_REDIRECTION Redirection,
    _In_ ULONGLONG Now)
{
    BOOLEAN Drawn;

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(!Redirection->Child);

    if (Redirection->Surface == NULL || (Redirection->Window->Flags & W32K_WINDOW_LAYERED_DRAWN))
        return FALSE;
    if (Redirection->UpdateId != 0)
        return Redirection->OpenPaints != 0 && (LONGLONG)(Now - Redirection->PaintSince) < W32K_HELD_PICTURE_TIME;
    if (Redirection->Revealed)
        return FALSE;
    W32kLockDamage(State);
    Drawn = Redirection->Dirty.left < Redirection->Dirty.right && Redirection->Dirty.top < Redirection->Dirty.bottom;
    W32kUnlockDamage(State);
    if (!Drawn)
        return FALSE;
    if (Redirection->UndrawnSince == 0)
        Redirection->UndrawnSince = Now;
    return (LONGLONG)(Now - Redirection->UndrawnSince) < W32K_HELD_PICTURE_TIME &&
           W32kAwaitsPaint(Redirection);
}

/* A window gets its bitmap when it draws, which can be after a frame that already has its new size */
static
VOID
W32kFitRedirectionBitmap(
    _Inout_ PW32K_REDIRECTION Redirection)
{
    PW32K_WINDOW Window = Redirection->Window;

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(!Redirection->Child);

    if (Redirection->Surface == NULL || (Window->Style & WS_MINIMIZE) || !W32kIsComposableTopLevel(Window))
        return;
    if (Redirection->Width == Window->WindowRect.right - Window->WindowRect.left &&
        Redirection->Height == Window->WindowRect.bottom - Window->WindowRect.top)
    {
        return;
    }
    (VOID)W32kEnsureRedirectionBitmap(Window);
    ASSERT(Window->Redirection == Redirection);
}

static
NTSTATUS
W32kBuildFrame(
    _Inout_ PW32K_COMPOSE_SESSION State,
    _Out_ PDWM_FRAME_HEADER Frame,
    _Out_writes_(DWM_MAX_WINDOWS) PDWM_WIN Windows,
    _Out_writes_(DWM_MAX_BLUR_RECTS) PRECTL BlurRects,
    _Out_writes_(DWM_MAX_SHAPE_RECTS) PRECTL ShapeRects)
{
    PW32K_WINDOW Stack[DWM_MAX_TOP_LEVEL_WINDOWS];
    PW32K_REDIRECTION Redirection;
    PW32K_WINDOW DesktopWindow;
    PW32K_WINDOW Direct;
    PW32K_REDIRECTION Child;
    PW32K_DESKTOP Desktop;
    PW32K_WINDOW Window;
    PLIST_ENTRY Entry;
    PLIST_ENTRY Next;
    PW32K_PDEV Pdev;
    PDWM_WIN Top;
    BOOLEAN Reordered;
    BOOLEAN Shown;
    BOOLEAN Drawn;
    BOOLEAN Damaged;
    BOOLEAN Excluded = FALSE;
    BOOLEAN Moving = FALSE;
    BOOLEAN Full;
    BOOLEAN Published = FALSE;
    BOOLEAN Whole;
    BOOLEAN Same;
    ULONGLONG Now;
    RECTL Content;
    RECTL Damage;
    RECTL Rect;
    RECT Place;
    RECT Client;
    SIZEL Screen;
    ULONG ShapeCount = 0;
    ULONG BlurCount = 0;
    const LNTWINDOWSHADOW *Shadow;
    ULONG Minimizing = 0;
    ULONG Stacked = 0;
    ULONG Count = 0;
    ULONG Retry;
    ULONG Index;
    POINT Cursor;
    HANDLE PointerHandle;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(State->Compositor == PsGetCurrentProcess());

    Desktop = W32kGetInputDesktop();
    DesktopWindow = Desktop != NULL ? W32kGetDesktopWindow(Desktop) : NULL;
    Pdev = W32kGetPrimaryPdev();
    if (DesktopWindow == NULL || Pdev == NULL)
        return STATUS_DEVICE_NOT_READY;
    Screen.cx = 0;
    Screen.cy = 0;
    W32kAcquireDynamicModeChangeLockShared();
    if (Pdev->PrimarySurface != NULL)
        Screen = Pdev->PrimarySurface->SurfObj.sizlBitmap;
    W32kReleaseDynamicModeChangeLockShared();
    if (Screen.cx <= 0 || Screen.cy <= 0)
        return STATUS_DEVICE_NOT_READY;

    RtlZeroMemory(Frame, sizeof(*Frame));
    RtlZeroMemory(&Damage, sizeof(Damage));
    RtlZeroMemory(&Content, sizeof(Content));
    Frame->Magic = DWM_FRAME_MAGIC;
    Frame->BufBytes = DWM_FRAME_BYTES;
    Frame->ScreenW = (ULONG)Screen.cx;
    Frame->ScreenH = (ULONG)Screen.cy;
    Frame->WinArrayBase = DWM_WINARRAY_BASE;
    Frame->BlurRectArrayBase = DWM_BLURRECTARRAY_BASE;
    Frame->ShapeRectArrayBase = DWM_SHAPERECTARRAY_BASE;
    W32kFlipRecheck(State);
    for (Entry = State->Redirections.Flink; Entry != &State->Redirections; Entry = Entry->Flink)
    {
        Redirection = CONTAINING_RECORD(Entry, W32K_REDIRECTION, Link);
        if (Redirection->OpenPaints == 0)
            Redirection->PaintSince = 0;
    }
    if (W32kCompositionHeld(DesktopWindow))
    {
        Frame->Held = 1;
        Frame->IdleRetryMs = W32K_HOLD_RETRY_MS;
        W32kFailWindowReads(State);
        W32kFillFrameScreenRead(State, Frame);
        return STATUS_SUCCESS;
    }
    Frame->Displays = W32kGetDisplayTurnsLocked(&Frame->Turns);
    Frame->DCompPending = W32kDCompositionHasPending();
    W32kFillFrameRead(State, Frame);
    W32kGetCursorPosition(&Cursor);
    Frame->PointerX = Cursor.x;
    Frame->PointerY = Cursor.y;
    W32kGetComposedPointer(&PointerHandle, &Frame->PointerStep);
    Frame->PointerHandle = (ULONGLONG)(ULONG_PTR)PointerHandle;
    Frame->GlassClip = W32kGetPropertyByName(DesktopWindow, DWM_PROP_GLASS_CLIP) != NULL;
    Frame->CloseProgress = (ULONG)(ULONG_PTR)W32kGetPropertyByName(DesktopWindow, DWM_PROP_CLOSE_TRANSITION_PROGRESS);
    ASSERT(State->ClosedCount <= DWM_MAX_CLOSED_WINDOWS);
    Frame->ClosedCount = State->ClosedCount;
    RtlCopyMemory(Frame->Closed, State->Closed, State->ClosedCount * sizeof(DWM_CLOSED_WINDOW));
    State->ClosedCount = 0;
    Shadow = W32kLntWindowShadow();
    C_ASSERT(ARRAYSIZE(Frame->Shadow) == 2 * LNT_SHADOW_LAYERS);
    for (Index = 0; Index < LNT_SHADOW_LAYERS; Index++)
    {
        W32kFrameShadowLayer(&Frame->Shadow[Index], &Shadow->Active[Index]);
        W32kFrameShadowLayer(&Frame->Shadow[LNT_SHADOW_LAYERS + Index], &Shadow->Inactive[Index]);
    }
    /* TODO: a desktop on several displays */

    Now = KeQueryInterruptTime();
    W32kDrainDxPublications(State, TRUE);
    for (Entry = State->Redirections.Flink; Entry != &State->Redirections; Entry = Next)
    {
        Next = Entry->Flink;
        Redirection = CONTAINING_RECORD(Entry, W32K_REDIRECTION, Link);
        W32kEndPassedMinimize(State, Redirection, Now);
        W32kUpdateRedirectionParent(State, Redirection);
    }

    W32kLockDamage(State);
    Full = State->FullDamage;
    Damage = State->Damage;
    State->FullDamage = FALSE;
    State->Damaged = FALSE;
    RtlZeroMemory(&State->Damage, sizeof(State->Damage));
    if (W32kPullPresentGateLocked(State))
        Full = TRUE;
    W32kUnlockDamage(State);

    if (State->FrameScreen.cx != Screen.cx || State->FrameScreen.cy != Screen.cy)
    {
        Full = TRUE;
        State->FrameScreen = Screen;
    }

    for (Entry = DesktopWindow->Children.Flink;
         Entry != &DesktopWindow->Children && Stacked < DWM_MAX_TOP_LEVEL_WINDOWS;
         Entry = Entry->Flink)
    {
        Window = CONTAINING_RECORD(Entry, W32K_WINDOW, SiblingLink);
        if (Window->Redirection == NULL || !W32kIsFrameWindow(State, Window))
            continue;
        Index = Stacked++;
        if (W32kIsMinimizing(Window->Redirection))
        {
            /* Minimizing windows go down above the others, whatever comes to the top meanwhile */
            RtlMoveMemory(&Stack[Minimizing + 1], &Stack[Minimizing], (Index - Minimizing) * sizeof(Stack[0]));
            Index = Minimizing++;
        }
        Stack[Index] = Window;
    }

    Direct = W32kFlipStays(State, Frame, Stack, Stacked);
    if (++State->FrameSequence == 0)
        State->FrameSequence = 1;
    W32kClockFrameStarted(State, Pdev);
    W32kReleaseFrameSections(State);
    Reordered = FALSE;
    for (Index = Stacked; Index-- != 0;)
    {
        Redirection = Stack[Index]->Redirection;
        ASSERT(Redirection != NULL);
        ASSERT(Redirection->Window == Stack[Index]);
        if (!W32kRevealUndrawnWindow(State, Redirection))
            Frame->IdleRetryMs = W32K_HOLD_RETRY_MS;
        W32kFitRedirectionBitmap(Redirection);
        if (W32kRefreshHeldPicture(Redirection, Now))
            Frame->IdleRetryMs = W32K_HOLD_RETRY_MS;
        if (W32kDefersPicture(State, Redirection, Now))
        {
            Frame->IdleRetryMs = W32K_HOLD_RETRY_MS;
            Damaged = FALSE;
        }
        else
        {
            Damaged = W32kTakeRedirectionDirty(State, Redirection);
        }
        if (Stack[Index] == Direct || !W32kHasFrameContent(Redirection))
            continue;
        ASSERT(Count < DWM_MAX_WINDOWS);
        Window = Redirection->Window;
        W32kMotionPlace(Redirection, &Place, &Client);
        if (Redirection->WholeDamaged)
        {
            Redirection->WholeDamaged = FALSE;
            W32kScreenRectl(&Place, &Rect);
            W32kUnionRectl(&Damage, &Rect);
            Damaged = TRUE;
        }
        else if (Damaged)
        {
            Rect = Redirection->PublishedDirty;
            W32kDpiExpandDirty(Window, &Place, &Client, &Rect);
            Rect.left += Place.left;
            Rect.top += Place.top;
            Rect.right += Place.left;
            Rect.bottom += Place.top;
            /* A change of the whole window changes its shadow too, a change inside of it does not */
            Whole = Redirection->PublishedDirty.left <= 0 && Redirection->PublishedDirty.top <= 0 &&
                    Redirection->PublishedDirty.right >= Redirection->Width &&
                    Redirection->PublishedDirty.bottom >= Redirection->Height;
            W32kUnionRectl(Whole ? &Damage : &Content, &Rect);
        }
        if (!Redirection->Shown || !RtlEqualMemory(&Redirection->ShownRect, &Place, sizeof(RECT)))
        {
            if (Redirection->Shown)
            {
                W32kScreenRectl(&Redirection->ShownRect, &Rect);
                W32kUnionRectl(&Damage, &Rect);
            }
            W32kScreenRectl(&Place, &Rect);
            W32kUnionRectl(&Damage, &Rect);
            Damaged = TRUE;
        }
        if (W32kTakeFrameSlot(State, Redirection, Count))
            Reordered = TRUE;
        Redirection->Shown = TRUE;
        Redirection->ShownRect = Place;
        Redirection->ShownClient = Client;
        W32kFillFrameWindow(Redirection, Damaged, &Windows[Count]);
        W32kFillFrameDx(State, Redirection, &Windows[Count]);
        if (W32kIsMinimizing(Redirection))
        {
            /* TODO: the blur, the shape and the child frames of a window that is being minimized, when the compositor has no picture of it yet */
            W32kFillFrameAttributes(Redirection, &Windows[Count]);
            if (W32kFillFrameMotion(State, Redirection, Now, &Windows[Count], &Damage))
                Moving = TRUE;
            if (Windows[Count].LayerFlags & DWM_WINDOW_CAPTURE_EXCLUDED)
                Excluded = TRUE;
            Count++;
            continue;
        }
        Same = W32kDamageLayer(Redirection, &Windows[Count], &Content);
        if (!Same)
        {
            W32kScreenRectl(&Place, &Rect);
            W32kUnionRectl(&Damage, &Rect);
        }
        if (Redirection->LayerDamaged)
        {
            Redirection->LayerDamaged = FALSE;
            Windows[Count].Damaged = TRUE;
            Published = TRUE;
        }
        W32kFillFrameBlur(Redirection, &Windows[Count], BlurRects, &BlurCount);
        W32kFillFrameShape(Redirection, &Windows[Count], ShapeRects, &ShapeCount);
        W32kFillFrameAttributes(Redirection, &Windows[Count]);
        if (W32kFillFrameMotion(State, Redirection, Now, &Windows[Count], &Damage))
            Moving = TRUE;
        if (Windows[Count].LayerFlags & DWM_WINDOW_CAPTURE_EXCLUDED)
            Excluded = TRUE;
        Top = &Windows[Count++];
        if (Redirection->Held.Section == NULL && W32kFillFrameShown(Redirection, Top, ShapeRects, &ShapeCount))
        {
            W32kScreenRectl(&Window->WindowRect, &Rect);
            W32kUnionRectl(&Damage, &Rect);
            Top->Damaged = TRUE;
        }
        for (Child = W32kNextChildFrame(Window, NULL); Child != NULL; Child = W32kNextChildFrame(Window, Child))
        {
            ASSERT(Count < DWM_MAX_WINDOWS);
            if (Child->Surface != NULL)
            {
                W32kFitLayerBitmap(State, Child);
                Drawn = W32kTakeRedirectionDirty(State, Child);
                if (Child->UpdateId == 0 && !W32kHasDxContent(Child))
                    continue;
                W32kFillFrameWindow(Child, Drawn, &Windows[Count]);
                W32kFillFrameDx(State, Child, &Windows[Count]);
                W32kFinishLayerFrame(Child, Top, &Windows[Count]);
                Shown = W32kFillLayerShape(Child, &Windows[Count], ShapeRects, &ShapeCount);
                if (Windows[Count].ShapeRectCount == 0)
                    continue;
                if (W32kTakeFrameSlot(State, Child, Count))
                    Reordered = TRUE;
                Windows[Count].Damaged = W32kDamageLayeredChild(Child, &Windows[Count], Drawn, Shown, &Damage, &Content);
                if (Windows[Count].Damaged)
                    Published = TRUE;
                Count++;
                continue;
            }
            if (W32kTakeFrameSlot(State, Child, Count))
                Reordered = TRUE;
            W32kFillChildFrame(State, Child, Top, &Windows[Count]);
            Shown = W32kFillFrameShown(Child, &Windows[Count], ShapeRects, &ShapeCount);
            Windows[Count].Damaged = W32kDamageChildFrame(Child, &Windows[Count], Shown, &Damage, &Content);
            if (Windows[Count].Damaged)
                Published = TRUE;
            Count++;
        }
        if (Top != &Windows[Count - 1])
        {
            Top->LayerFlags |= DWM_WINDOW_HAS_CHILD_LAYERS;
            Windows[Count - 1].LayerFlags |= DWM_WINDOW_LAST_CHILD_LAYER;
            Windows[Count - 1].WindowHandle = Top->WindowHandle;
            Windows[Count - 1].DCompTargetFlags = Top->DCompTargetFlags & DWM_DCOMP_TARGET_TOPMOST;
        }
    }
    if (Count != State->FrameCount)
        Reordered = TRUE;
    State->FrameCount = Count;

    for (Entry = State->Redirections.Flink; Entry != &State->Redirections; Entry = Entry->Flink)
    {
        Redirection = CONTAINING_RECORD(Entry, W32K_REDIRECTION, Link);
        if (Redirection->FrameSequence == State->FrameSequence || !Redirection->Shown)
            continue;
        W32kScreenRectl(&Redirection->ShownRect, &Rect);
        W32kUnionRectl(&Damage, &Rect);
        Redirection->Shown = FALSE;
    }
    if (Reordered)
    {
        for (Index = 0; Index < Count; Index++)
        {
            Rect.left = Windows[Index].x;
            Rect.top = Windows[Index].y;
            Rect.right = Windows[Index].x + Windows[Index].cx;
            Rect.bottom = Windows[Index].y + Windows[Index].cy;
            W32kUnionRectl(&Damage, &Rect);
        }
    }

    if (Moving)
    {
        W32kLockDamage(State);
        W32kAddDamageLocked(State, NULL, FALSE);
        W32kUnlockDamage(State);
    }
    if (Full)
    {
        Damage.left = 0;
        Damage.top = 0;
        Damage.right = Screen.cx;
        Damage.bottom = Screen.cy;
    }
    ASSERT(BlurCount <= DWM_MAX_BLUR_RECTS);
    ASSERT(ShapeCount <= DWM_MAX_SHAPE_RECTS);
    Frame->Count = Count;
    Frame->BlurRectCount = BlurCount;
    Frame->ShapeRectCount = ShapeCount;
    Frame->FullDamage = Full;
    Frame->Dirty = Full || Published || (Damage.left < Damage.right && Damage.top < Damage.bottom) ||
                   (Content.left < Content.right && Content.top < Content.bottom) || Frame->ClosedCount != 0 ||
                   Frame->DCompPending;
    W32kSetCopyLeavesOut(State, Excluded);
    Frame->CaptureStamp = State->LeavesOut ? State->CaptureStamp : 0;
    W32kFillFrameScreenRead(State, Frame);
    W32kPictureFrameBuilt(State, Frame->Dirty != 0);
    Frame->DmgL = Damage.left;
    Frame->DmgT = Damage.top;
    Frame->DmgR = Damage.right;
    Frame->DmgB = Damage.bottom;
    Frame->ContentL = Content.left;
    Frame->ContentT = Content.top;
    Frame->ContentR = Content.right;
    Frame->ContentB = Content.bottom;
    Retry = W32kFlipRetry(State);
    if (Retry != 0 && (Frame->IdleRetryMs == 0 || Retry < Frame->IdleRetryMs))
        Frame->IdleRetryMs = Retry;
    if (Direct == NULL)
        W32kFlipChoose(State, Frame, Windows, Stack, Stacked);
    W32kFlipSnapshot(State, Frame, Windows);
    /* A frame with nothing to draw is what the screen already shows */
    if (Frame->Dirty == 0)
        W32kFrameDone(State);
    return STATUS_SUCCESS;
}

static
NTSTATUS
W32kDwmGetFrameRequest(
    _In_ PVOID User)
{
    PW32K_COMPOSE_SESSION State;
    DWM_FRAME_HEADER Input;
    DWM_FRAME_HEADER Frame;
    PRECTL ShapeRects;
    PRECTL BlurRects;
    PDWM_WIN Windows;
    NTSTATUS Status;
    SIZE_T Bytes;

    PAGED_CODE();

    _SEH2_TRY
    {
        ProbeForRead(User, sizeof(Input), sizeof(ULONG));
        Input = *(volatile DWM_FRAME_HEADER *)User;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        _SEH2_YIELD(return _SEH2_GetExceptionCode());
    }
    _SEH2_END;

    if (Input.Magic != DWM_FRAME_MAGIC)
        return STATUS_INVALID_PARAMETER;
    if (Input.BufBytes < DWM_FRAME_BYTES)
        return STATUS_BUFFER_TOO_SMALL;

    C_ASSERT(DWM_BLURRECTARRAY_BASE == DWM_WINARRAY_BASE + DWM_MAX_WINDOWS * sizeof(DWM_WIN));
    C_ASSERT(DWM_SHAPERECTARRAY_BASE == DWM_BLURRECTARRAY_BASE + DWM_MAX_BLUR_RECTS * sizeof(RECTL));
    Windows = ExAllocatePoolZero(PagedPool, DWM_FRAME_BYTES - DWM_WINARRAY_BASE, W32K_TAG_COMPOSE);
    if (Windows == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    BlurRects = (PRECTL)((PUCHAR)Windows + DWM_BLURRECTARRAY_BASE - DWM_WINARRAY_BASE);
    ShapeRects = (PRECTL)((PUCHAR)Windows + DWM_SHAPERECTARRAY_BASE - DWM_WINARRAY_BASE);

    W32kEnterUserExclusive();
    State = W32kComposeState();
    if (State->Compositor != PsGetCurrentProcess())
    {
        Status = STATUS_ACCESS_DENIED;
    }
    else
    {
        W32kTakeScreenReadInput(State, Input.ScreenMirror, Input.ScreenReadServed);
        W32kSetPointerComposed(Input.PointerComposed != 0);
        Status = W32kBuildFrame(State, &Frame, Windows, BlurRects, ShapeRects);
        if (NT_SUCCESS(Status))
            Frame.PointerSoftware = W32kAnnounceSoftwarePointer();
    }
    W32kLeaveUser();

    if (NT_SUCCESS(Status))
    {
        ASSERT(Frame.Count <= DWM_MAX_WINDOWS);
        ASSERT(Frame.BlurRectCount <= DWM_MAX_BLUR_RECTS);
        ASSERT(Frame.ShapeRectCount <= DWM_MAX_SHAPE_RECTS);
        Frame.BufBytes = Input.BufBytes;
        Bytes = DWM_WINARRAY_BASE + Frame.Count * sizeof(DWM_WIN);
        if (Frame.BlurRectCount != 0)
            Bytes = DWM_BLURRECTARRAY_BASE + Frame.BlurRectCount * sizeof(RECTL);
        if (Frame.ShapeRectCount != 0)
            Bytes = DWM_SHAPERECTARRAY_BASE + Frame.ShapeRectCount * sizeof(RECTL);
        _SEH2_TRY
        {
            ProbeForWrite(User, Bytes, sizeof(ULONG));
            RtlCopyMemory((PUCHAR)User + DWM_WINARRAY_BASE, Windows, Frame.Count * sizeof(DWM_WIN));
            RtlCopyMemory((PUCHAR)User + DWM_BLURRECTARRAY_BASE, BlurRects, Frame.BlurRectCount * sizeof(RECTL));
            RtlCopyMemory((PUCHAR)User + DWM_SHAPERECTARRAY_BASE, ShapeRects, Frame.ShapeRectCount * sizeof(RECTL));
            RtlCopyMemory(User, &Frame, sizeof(Frame));
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            Status = _SEH2_GetExceptionCode();
        }
        _SEH2_END;
    }
    ExFreePoolWithTag(Windows, W32K_TAG_COMPOSE);
    return Status;
}

static
NTSTATUS
W32kDwmOpenSurfaceRequest(
    _In_ PVOID User)
{
    PW32K_COMPOSE_SESSION State;
    PW32K_REDIRECTION Redirection;
    DWM_OPEN_SURFACE Request;
    PVOID Section = NULL;
    HANDLE Handle = NULL;
    NTSTATUS Status;
    ULONG Slot;

    PAGED_CODE();

    _SEH2_TRY
    {
        ProbeForWrite(User, sizeof(Request), sizeof(ULONG));
        Request = *(volatile DWM_OPEN_SURFACE *)User;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        _SEH2_YIELD(return _SEH2_GetExceptionCode());
    }
    _SEH2_END;

    if (Request.SurfaceId >= DWM_MAX_SURFACES || Request.Generation == 0)
        return STATUS_INVALID_PARAMETER;

    W32kEnterUserShared();
    State = W32kComposeState();
    if (State->Compositor != PsGetCurrentProcess())
    {
        W32kLeaveUser();
        return STATUS_ACCESS_DENIED;
    }
    Redirection = State->Surfaces[Request.SurfaceId];
    if (Redirection != NULL && Redirection->Generation == Request.Generation)
        Section = Redirection->Section;
    for (Slot = 0; Section == NULL && Slot < State->FrameCount; Slot++)
    {
        if (State->FrameSurfaces[Slot] == Request.SurfaceId && State->FrameGenerations[Slot] == Request.Generation)
            Section = State->FrameSections[Slot];
    }
    if (Section != NULL)
        ObReferenceObject(Section);
    W32kLeaveUser();
    if (Section == NULL)
        return STATUS_INVALID_PARAMETER;

    Status = ObOpenObjectByPointer(Section, 0, NULL, SECTION_MAP_READ, MmSectionObjectType, UserMode, &Handle);
    ObDereferenceObject(Section);
    if (!NT_SUCCESS(Status))
        return Status;

    _SEH2_TRY
    {
        ((volatile DWM_OPEN_SURFACE *)User)->hSection = Handle;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;

    if (!NT_SUCCESS(Status))
        ObCloseHandle(Handle, UserMode);
    return Status;
}

static
NTSTATUS
W32kDwmPresentedRequest(
    _In_ ULONG_PTR Presented)
{
    PW32K_COMPOSE_SESSION State;

    PAGED_CODE();

    if (Presented != DWM_PRESENTED_FRAME && Presented != DWM_PRESENTED_OCCLUDED)
        return STATUS_INVALID_PARAMETER;

    W32kEnterUserExclusive();
    State = W32kComposeState();
    if (State->Compositor != PsGetCurrentProcess())
    {
        W32kLeaveUser();
        return STATUS_ACCESS_DENIED;
    }
    if (Presented == DWM_PRESENTED_FRAME)
        W32kFlipPresented(State);
    else
        W32kFlipEvent(State);
    W32kLockDamage(State);
    State->Occluded = Presented == DWM_PRESENTED_OCCLUDED;
    if (Presented == DWM_PRESENTED_FRAME)
        W32kClockFramePresented(State);
    W32kUnlockDamage(State);
    W32kFrameDone(State);
    W32kLeaveUser();
    return STATUS_SUCCESS;
}

/* A shown window has drawing the compositor has not taken */
static
BOOLEAN
W32kHasUntakenDrawing(
    _In_ PW32K_COMPOSE_SESSION State)
{
    PW32K_REDIRECTION Redirection;
    PW32K_WINDOW Desktop = W32kComposedDesktopWindow();
    PLIST_ENTRY Entry;

    ASSERT(W32kIsUserLockedExclusive());

    for (Entry = State->Redirections.Flink; Entry != &State->Redirections; Entry = Entry->Flink)
    {
        Redirection = CONTAINING_RECORD(Entry, W32K_REDIRECTION, Link);
        ASSERT(Redirection->Window != NULL);
        if (Redirection->Dirty.left < Redirection->Dirty.right && Redirection->Dirty.top < Redirection->Dirty.bottom &&
            Redirection->Window->Parent == Desktop && W32kIsFrameWindow(State, Redirection->Window))
        {
            return TRUE;
        }
    }
    return FALSE;
}

/*
 * Waits until the screen shows everything drawn so far, by any process. STATUS_NOT_FOUND: it already does, or it cannot
 * while the output is occluded or held. STATUS_DEVICE_NOT_READY: nothing composes the screen.
 */
static
NTSTATUS
W32kWaitForPresent(
    _In_opt_ PLARGE_INTEGER Timeout)
{
    PW32K_COMPOSE_SESSION State;
    PW32K_PRESENT_GATE Gate = NULL;
    PW32K_WINDOW Desktop;
    NTSTATUS Status = STATUS_INSUFFICIENT_RESOURCES;
    BOOLEAN Committed;

    PAGED_CODE();
    ASSERT(!W32kIsUserLocked());

    W32kEnterUserExclusive();
    State = W32kComposeState();
    if (State->Compositor == NULL)
    {
        W32kLeaveUser();
        return STATUS_DEVICE_NOT_READY;
    }
    Desktop = W32kComposedDesktopWindow();
    if (State->Compositor == PsGetCurrentProcess() || (Desktop != NULL && W32kCompositionHeld(Desktop)))
    {
        W32kLeaveUser();
        return STATUS_SUCCESS;
    }
    Committed = W32kDCompositionHasPending() || (State->ContentTaken && !State->FramePulled);
    W32kLockDamage(State);
    if (State->Occluded)
    {
        Status = STATUS_NOT_FOUND;
    }
    else if (State->Damaged || Committed || W32kHasUntakenDrawing(State))
    {
        Gate = W32kReferencePresentGateLocked(&State->Gate);
        W32kAddDamageLocked(State, NULL, FALSE);
    }
    else if (State->FramePulled)
    {
        Gate = W32kReferencePresentGateLocked(&State->PulledGate);
    }
    else
    {
        Status = STATUS_NOT_FOUND;
    }
    W32kUnlockDamage(State);
    W32kLeaveUser();

    if (Gate == NULL)
        return Status;
    /* TODO: whether DwmFlush gives up on a compositor that stays attached but stops presenting */
    Status = KeWaitForSingleObject(&Gate->Event, WrUserRequest, UserMode, FALSE, Timeout);
    W32kDereferencePresentGate(Gate);
    return Status;
}

/* A program that waits for the screen has drawn what it wants to see there: its windows do not wait for a WM_PAINT */
static
VOID
W32kRevealThreadWindows(VOID)
{
    PW32K_COMPOSE_SESSION State = W32kComposeState();
    PW32K_THREAD Thread = W32kGetCurrentThread();
    PW32K_REDIRECTION Redirection;
    PLIST_ENTRY Entry;

    PAGED_CODE();
    ASSERT(!W32kIsUserLocked());

    if (Thread == NULL)
        return;
    W32kEnterUserExclusive();
    for (Entry = State->Redirections.Flink; Entry != &State->Redirections; Entry = Entry->Flink)
    {
        Redirection = CONTAINING_RECORD(Entry, W32K_REDIRECTION, Link);
        if (Redirection->Window->Thread != Thread || Redirection->UpdateId != 0 || Redirection->Revealed)
            continue;
        W32kLockDamage(State);
        if (Redirection->Dirty.left < Redirection->Dirty.right && Redirection->Dirty.top < Redirection->Dirty.bottom)
        {
            Redirection->Revealed = TRUE;
            W32kAddDamageLocked(State, NULL, FALSE);
        }
        W32kUnlockDamage(State);
    }
    W32kLeaveUser();
}

static
NTSTATUS
W32kDwmFlushRequest(VOID)
{
    W32kRevealThreadWindows();
    return W32kWaitForPresent(NULL);
}

NTSTATUS
W32kWaitForComposedScreen(
    _In_opt_ PLARGE_INTEGER Timeout)
{
    NTSTATUS Status = W32kWaitForPresent(Timeout);

    return Status == STATUS_NOT_FOUND || Status == STATUS_DEVICE_NOT_READY ? STATUS_SUCCESS : Status;
}

/* The requests an application makes have one layout in a 32-bit and a 64-bit process */
C_ASSERT(sizeof(DWM_BLUR_REQUEST) == 32);
C_ASSERT(FIELD_OFFSET(DWM_BLUR_REQUEST, Window) == 8);
C_ASSERT(FIELD_OFFSET(DWM_BLUR_REQUEST, Region) == 16);
C_ASSERT(FIELD_OFFSET(DWM_BLUR_REQUEST, TransitionOnMaximized) == 28);
C_ASSERT(sizeof(DWM_DX_SURFACE_EXCHANGE) == 276);
C_ASSERT(FIELD_OFFSET(DWM_DX_SURFACE_EXCHANGE, Window) == 8);
C_ASSERT(FIELD_OFFSET(DWM_DX_SURFACE_EXCHANGE, Info) == 40);
C_ASSERT(FIELD_OFFSET(DWM_DX_SURFACE_EXCHANGE, ReadyEvent) == 64);
C_ASSERT(FIELD_OFFSET(DWM_DX_SURFACE_EXCHANGE, UpdateId) == 72);
C_ASSERT(FIELD_OFFSET(DWM_DX_SURFACE_EXCHANGE, SourceHeight) == 132);
C_ASSERT(FIELD_OFFSET(DWM_DX_SURFACE_EXCHANGE, Rotation) == 136);
C_ASSERT(FIELD_OFFSET(DWM_DX_SURFACE_EXCHANGE, Dirty) == 144);
C_ASSERT(sizeof(DWM_DCOMP_EXCHANGE) == 136);
C_ASSERT(FIELD_OFFSET(DWM_DCOMP_EXCHANGE, Window) == 24);
C_ASSERT(FIELD_OFFSET(DWM_DCOMP_EXCHANGE, AdapterLuid) == 40);
C_ASSERT(FIELD_OFFSET(DWM_DCOMP_EXCHANGE, UpdateId) == 56);
C_ASSERT(FIELD_OFFSET(DWM_DCOMP_EXCHANGE, Info) == 72);
C_ASSERT(FIELD_OFFSET(DWM_DCOMP_EXCHANGE, Buffer) == 96);
C_ASSERT(FIELD_OFFSET(DWM_DCOMP_EXCHANGE, BatchSeq) == 112);
C_ASSERT(FIELD_OFFSET(DWM_DCOMP_EXCHANGE, SourceHeight) == 132);

INT
W32kDwmEscape(
    _In_ INT InputSize,
    _In_reads_bytes_opt_(InputSize) const char *Input)
{
    W32K_DWM_CALL Call;
    PVOID Param;

    PAGED_CODE();
    ASSERT(!W32kIsUserLocked());

    if (Input == NULL || InputSize != (INT)sizeof(Call))
        return STATUS_INVALID_PARAMETER;
    _SEH2_TRY
    {
        ProbeForRead(Input, sizeof(Call), sizeof(ULONG));
        Call = *(volatile W32K_DWM_CALL *)Input;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        _SEH2_YIELD(return _SEH2_GetExceptionCode());
    }
    _SEH2_END;

    if (Call.Reserved != 0 || Call.Param > (ULONGLONG)MAXULONG_PTR)
        return STATUS_INVALID_PARAMETER;
    Param = (PVOID)(ULONG_PTR)Call.Param;

    switch (Call.Routine)
    {
        case W32kDwmAttach:
            return W32kDwmAttachRequest(Param);
        case W32kDwmGetFrame:
            return W32kDwmGetFrameRequest(Param);
        case W32kDwmIsEnabled:
        {
            BOOLEAN Attached;

            W32kEnterUserShared();
            Attached = W32kIsCompositorAttached();
            W32kLeaveUser();
            return Attached ? 1 : 0;
        }
        case W32kDwmOpenSurface:
            return W32kDwmOpenSurfaceRequest(Param);
        case W32kDwmPresented:
            return W32kDwmPresentedRequest((ULONG_PTR)Param);
        case W32kDwmFlush:
            return W32kDwmFlushRequest();
        case W32kDwmDComposition:
            return W32kDCompositionCall(Param);
        case W32kDwmDxSurface:
            return W32kDwmDxSurfaceRequest(Param);
        case W32kDwmSetBlur:
            return W32kDwmSetBlurRequest(Param);
        case W32kDwmSetGpuOutput:
            return W32kDwmSetGpuOutputRequest(Param);
        case W32kDwmChrome:
            return W32kDwmChromeRequest(Param);
        case W32kDwmCloak:
        case W32kDwmUncloak:
            return W32kDwmCloakRequest((HWND)Param, Call.Routine == W32kDwmCloak);
        case W32kDwmIsCloaked:
            return W32kDwmIsCloakedRequest((HWND)Param);
        default:
            return STATUS_INVALID_PARAMETER;
    }
}

VOID
W32kComposeProcessExit(
    _In_ PEPROCESS Process)
{
    PW32K_COMPOSE_SESSION State = W32kComposeState();

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());

    if (State->Compositor == Process)
    {
        W32kDetachCompositor(State);
        W32kPostCompositionChanged();
    }
    ASSERT(State->Compositor != Process);
    if (State->Flip.Surface < DWM_MAX_SURFACES && State->Surfaces[State->Flip.Surface] != NULL &&
        State->Surfaces[State->Flip.Surface]->Dx.Producer == Process)
    {
        W32kFlipEvent(State);
    }
    if (State->UpdatesLocker == Process)
    {
        State->UpdatesLocker = NULL;
        ObDereferenceObject(Process);
        W32kCompositionDesktopChanged();
    }
    if (State->SessionPortOwner == Process)
    {
        ASSERT(State->SessionPort != NULL);
        ObDereferenceObject(State->SessionPort);
        State->SessionPort = NULL;
        State->SessionPortOwner = NULL;
    }
}

/* TODO: the messages the window manager sends to the compositor's session port; nothing is sent yet */
BOOL
APIENTRY
NtUserRegisterSessionPort(
    _In_ HANDLE Port)
{
    PW32K_COMPOSE_SESSION State;
    PVOID Previous;
    PVOID Object;
    NTSTATUS Status;

    PAGED_CODE();

    if (!W32kIsDwmImage())
    {
        W32kSetLastError(ERROR_ACCESS_DENIED);
        return FALSE;
    }
    Status = ObReferenceObjectByHandle(Port, 0, LpcPortObjectType, UserMode, &Object, NULL);
    if (!NT_SUCCESS(Status))
    {
        W32kSetLastError(ERROR_INVALID_HANDLE);
        return FALSE;
    }
    W32kEnterUserExclusive();
    State = W32kComposeState();
    Previous = State->SessionPort;
    State->SessionPort = Object;
    State->SessionPortOwner = PsGetCurrentProcess();
    W32kLeaveUser();
    if (Previous != NULL)
        ObDereferenceObject(Previous);
    return TRUE;
}

BOOL
APIENTRY
NtUserUnregisterSessionPort(VOID)
{
    PW32K_COMPOSE_SESSION State;
    PVOID Previous;

    PAGED_CODE();

    if (!W32kIsDwmImage())
    {
        W32kSetLastError(ERROR_ACCESS_DENIED);
        return FALSE;
    }
    W32kEnterUserExclusive();
    State = W32kComposeState();
    Previous = State->SessionPort;
    State->SessionPort = NULL;
    State->SessionPortOwner = NULL;
    W32kLeaveUser();
    if (Previous != NULL)
        ObDereferenceObject(Previous);
    return TRUE;
}

/* A session event object the window manager keeps for its lifetime */
PKEVENT
W32kComposeEventLocked(
    _Inout_ PKEVENT *Slot,
    _In_ BOOLEAN Signalled)
{
    OBJECT_ATTRIBUTES Attributes;
    PKEVENT Event;
    HANDLE Handle;
    NTSTATUS Status;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());

    if (*Slot != NULL)
        return *Slot;
    /* TODO: the session events are not released when the session ends */
    InitializeObjectAttributes(&Attributes, NULL, OBJ_KERNEL_HANDLE, NULL, NULL);
    Status = ZwCreateEvent(&Handle, EVENT_ALL_ACCESS, &Attributes, NotificationEvent, Signalled);
    if (!NT_SUCCESS(Status))
        return NULL;
    Status = ObReferenceObjectByHandle(Handle, EVENT_ALL_ACCESS, *ExEventObjectType, KernelMode, (PVOID *)&Event, NULL);
    ZwClose(Handle);
    if (!NT_SUCCESS(Status))
        return NULL;
    *Slot = Event;
    return Event;
}

/* FIXME: Windows names its compositor by the security identifier of its token; the image stands in, as for the attach */
BOOL
APIENTRY
NtUserDwmKernelStartup(VOID)
{
    PAGED_CODE();

    if (!W32kIsDwmImage())
    {
        W32kSetLastError(ERROR_ACCESS_DENIED);
        return FALSE;
    }
    W32kEnterUserExclusive();
    /* FIXME: starting the kernel side does not attach the compositor; it attaches through its frame escape */
    W32kComposeState()->KernelStarted = TRUE;
    W32kLeaveUser();
    return TRUE;
}

BOOL
APIENTRY
NtUserDwmKernelShutdown(VOID)
{
    PW32K_COMPOSE_SESSION State;

    PAGED_CODE();

    if (!W32kIsDwmImage())
    {
        W32kSetLastError(ERROR_ACCESS_DENIED);
        return FALSE;
    }
    W32kEnterUserExclusive();
    State = W32kComposeState();
    State->KernelStarted = FALSE;
    if (State->Compositor == PsGetCurrentProcess())
        W32kDetachCompositor(State);
    W32kLeaveUser();
    return TRUE;
}

/* FIXME: whether the lock counts, and who may take it, are not measured: one process holds it at a time */
BOOL
APIENTRY
NtUserDwmLockScreenUpdates(
    _In_ BOOL Lock)
{
    PW32K_COMPOSE_SESSION State;
    PEPROCESS Process = PsGetCurrentProcess();
    PEPROCESS Previous = NULL;
    BOOL Result = TRUE;

    PAGED_CODE();

    W32kEnterUserExclusive();
    State = W32kComposeState();
    if (Lock)
    {
        if (State->UpdatesLocker == NULL)
        {
            ObReferenceObject(Process);
            State->UpdatesLocker = Process;
        }
        else if (State->UpdatesLocker != Process)
        {
            Result = FALSE;
        }
    }
    else if (State->UpdatesLocker == Process)
    {
        Previous = Process;
        State->UpdatesLocker = NULL;
        W32kCompositionDesktopChanged();
    }
    else
    {
        Result = FALSE;
    }
    W32kLeaveUser();
    if (Previous != NULL)
        ObDereferenceObject(Previous);
    if (!Result)
        W32kSetLastError(ERROR_ACCESS_DENIED);
    return Result;
}

BOOL
APIENTRY
NtUserSignalRedirectionStartComplete(VOID)
{
    PKEVENT Event;

    PAGED_CODE();

    if (!W32kIsDwmImage())
    {
        W32kSetLastError(ERROR_ACCESS_DENIED);
        return FALSE;
    }
    W32kEnterUserExclusive();
    Event = W32kComposeEventLocked(&W32kComposeState()->RedirectionStarted, FALSE);
    if (Event != NULL)
        KeSetEvent(Event, IO_NO_INCREMENT, FALSE);
    W32kLeaveUser();
    if (Event == NULL)
    {
        W32kSetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return FALSE;
    }
    return TRUE;
}

/* The caller waits, alertable, until the compositor redirects the windows; it is redirecting already when attached */
BOOL
APIENTRY
NtUserWaitForRedirectionStartComplete(VOID)
{
    PW32K_COMPOSE_SESSION State;
    PKEVENT Event;
    NTSTATUS Status;

    PAGED_CODE();

    W32kEnterUserExclusive();
    State = W32kComposeState();
    Event = W32kComposeEventLocked(&State->RedirectionStarted, State->Compositor != NULL);
    if (Event != NULL)
        ObReferenceObject(Event);
    W32kLeaveUser();
    if (Event == NULL)
    {
        W32kSetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return FALSE;
    }
    /* FIXME: whether the wait is alertable and what an alert returns are not measured */
    Status = KeWaitForSingleObject(Event, UserRequest, UserMode, TRUE, NULL);
    ObDereferenceObject(Event);
    if (Status != STATUS_SUCCESS)
    {
        W32kSetLastError(RtlNtStatusToDosError(Status));
        return FALSE;
    }
    return TRUE;
}

/* The event the compositor of a remote session waits on for its client's occlusion */
HANDLE
APIENTRY
NtUserDwmGetRemoteSessionOcclusionEvent(VOID)
{
    PKEVENT Event;
    HANDLE Handle = NULL;
    NTSTATUS Status;

    PAGED_CODE();

    W32kEnterUserExclusive();
    Event = W32kComposeEventLocked(&W32kComposeState()->RemoteOcclusion, FALSE);
    if (Event != NULL)
        ObReferenceObject(Event);
    W32kLeaveUser();
    if (Event == NULL)
    {
        W32kSetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return NULL;
    }
    /* FIXME: the access the handle grants is not measured: the caller may only wait on it */
    Status = ObOpenObjectByPointer(Event, 0, NULL, SYNCHRONIZE, *ExEventObjectType, UserMode, &Handle);
    ObDereferenceObject(Event);
    if (!NT_SUCCESS(Status))
    {
        W32kSetLastError(RtlNtStatusToDosError(Status));
        return NULL;
    }
    return Handle;
}

BOOL
APIENTRY
NtUserDwmGetRemoteSessionOcclusionState(VOID)
{
    PAGED_CODE();

    /* TODO: a remote session's client reporting that it is minimized or covered; no session is occluded until then */
    return FALSE;
}

/* TODO: the compositor's threads are not scheduled through the multimedia class scheduler; the request is kept */
BOOL
APIENTRY
NtUserEnableSessionForMMCSS(
    _In_ BOOL Enable)
{
    PAGED_CODE();

    /* FIXME: the callers allowed besides the compositor and the last error are not measured */
    if (!W32kIsDwmImage())
    {
        W32kSetLastError(ERROR_ACCESS_DENIED);
        return FALSE;
    }
    W32kEnterUserExclusive();
    W32kComposeState()->MmcssSession = Enable != FALSE;
    W32kLeaveUser();
    return TRUE;
}

/* TODO: the opt-in of a process does not reach the compositor's scheduling; it is kept for the process */
NTSTATUS
APIENTRY
NtDCompositionEnableMMCSS(
    _In_ BOOL Enable)
{
    PW32K_PROCESS W32Process;

    PAGED_CODE();

    W32kEnterUserExclusive();
    W32Process = W32kGetCurrentProcess();
    if (W32Process == NULL || W32kFullProcess(W32Process) == NULL)
    {
        W32kLeaveUser();
        return STATUS_ACCESS_DENIED;
    }
    W32kFullProcess(W32Process)->MmcssEnabled = Enable != FALSE;
    W32kLeaveUser();
    return STATUS_SUCCESS;
}
