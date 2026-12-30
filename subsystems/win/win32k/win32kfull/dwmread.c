/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     The window images the compositor renders on request: the full content PrintWindow copies
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "gdi/gdip.h"
#include "composep.h"

#define W32K_READ_BPP 4u

/* PrintScreen runs on the thread that delivers the input, so each of its two waits is bounded */
#define W32K_PICTURE_WAIT (250 * 10000LL)

static
BOOLEAN
W32kIsReadListed(
    _In_ const W32K_WINDOW_READ *Read)
{
    return Read->Link.Flink != &Read->Link;
}

static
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
    Frame->ChromeWindow = (ULONGLONG)(ULONG_PTR)Read->Window;
}

VOID
W32kFailWindowReads(
    _Inout_ PW32K_COMPOSE_SESSION State)
{
    ASSERT(W32kIsUserLockedExclusive());

    while (!IsListEmpty(&State->Reads))
        W32kCompleteWindowRead(State, CONTAINING_RECORD(State->Reads.Flink, W32K_WINDOW_READ, Link), FALSE, FALSE);
}

static
BOOLEAN
W32kIsScreenReadListed(
    _In_ const W32K_SCREEN_READ *Read)
{
    return Read->Link.Flink != &Read->Link;
}

static
VOID
W32kServeScreenReads(
    _Inout_ PW32K_COMPOSE_SESSION State,
    _In_ ULONG Served)
{
    PW32K_SCREEN_READ Read;

    ASSERT(W32kIsUserLockedExclusive());

    while (!IsListEmpty(&State->ScreenReads))
    {
        Read = CONTAINING_RECORD(State->ScreenReads.Flink, W32K_SCREEN_READ, Link);
        ASSERT(Read->Request != 0);
        if ((LONG)(Served - Read->Request) < 0)
            return;
        RemoveEntryList(&Read->Link);
        InitializeListHead(&Read->Link);
        KeSetEvent(&Read->Done, IO_NO_INCREMENT, FALSE);
    }
}

static
VOID
W32kUpdateScreenMirror(
    _Inout_ PW32K_COMPOSE_SESSION State)
{
    State->ScreenMirror = (State->MirrorFlags & DWM_MIRROR_NEEDED) != 0 || State->LeavesOut;
}

/* The compositor copies the screen for a display that can capture itself only to leave protected windows out */
VOID
W32kSetCopyLeavesOut(
    _Inout_ PW32K_COMPOSE_SESSION State,
    _In_ BOOLEAN Excluded)
{
    BOOLEAN LeavesOut = Excluded && (State->MirrorFlags & DWM_MIRROR_POSSIBLE);

    ASSERT(W32kIsUserLockedExclusive());

    if (State->LeavesOut != LeavesOut)
    {
        State->LeavesOut = LeavesOut;
        State->MirrorCurrent = FALSE;
        InterlockedExchange(&State->CopyStamp, 0);
        if (!LeavesOut)
            W32kDropScreenCopy();
    }
    W32kUpdateScreenMirror(State);
}

VOID
W32kScreenCopyStored(
    _In_ ULONG CaptureStamp)
{
    InterlockedExchange(&W32kComposeState()->CopyStamp, (LONG)CaptureStamp);
}

VOID
W32kCaptureChanged(
    _In_ PW32K_WINDOW Window)
{
    PW32K_COMPOSE_SESSION State = W32kComposeState();
    RECTL Rect;

    ASSERT(W32kIsUserLockedExclusive());

    if (++State->CaptureStamp == 0)
        State->CaptureStamp = 1;
    State->MirrorCurrent = FALSE;
    if (State->Compositor == NULL || Window->Redirection == NULL)
        return;
    Rect.left = Window->WindowRect.left;
    Rect.top = Window->WindowRect.top;
    Rect.right = Window->WindowRect.right;
    Rect.bottom = Window->WindowRect.bottom;
    W32kLockDamage(State);
    W32kAddDamageLocked(State, &Rect, FALSE);
    W32kUnlockDamage(State);
}

VOID
W32kTakeScreenReadInput(
    _Inout_ PW32K_COMPOSE_SESSION State,
    _In_ ULONG MirrorFlags,
    _In_ ULONG Served)
{
    ASSERT(W32kIsUserLockedExclusive());

    State->MirrorFlags = MirrorFlags;
    W32kUpdateScreenMirror(State);
    if (!State->ScreenMirror)
    {
        State->MirrorCurrent = FALSE;
        W32kServeScreenReads(State, State->NextScreenRead);
        return;
    }
    if (Served == 0 || State->NextScreenRead == 0 || (LONG)(Served - State->NextScreenRead) > 0)
        return;
    State->MirrorCurrent = TRUE;
    W32kServeScreenReads(State, Served);
}

VOID
W32kFillFrameScreenRead(
    _Inout_ PW32K_COMPOSE_SESSION State,
    _Inout_ PDWM_FRAME_HEADER Frame)
{
    PW32K_SCREEN_READ Last;

    ASSERT(W32kIsUserLockedExclusive());

    if (Frame->Dirty != 0)
        State->MirrorCurrent = FALSE;
    if (IsListEmpty(&State->ScreenReads))
        return;
    if (Frame->Dirty == 0 && State->MirrorCurrent)
    {
        W32kServeScreenReads(State, State->NextScreenRead);
        return;
    }
    Last = CONTAINING_RECORD(State->ScreenReads.Blink, W32K_SCREEN_READ, Link);
    ASSERT((LONG)(State->NextScreenRead - Last->Request) >= 0);
    Frame->ScreenReadRequest = Last->Request;
}

VOID
W32kFailScreenReads(
    _Inout_ PW32K_COMPOSE_SESSION State)
{
    ASSERT(W32kIsUserLockedExclusive());

    State->MirrorFlags = 0;
    W32kSetCopyLeavesOut(State, FALSE);
    State->MirrorCurrent = FALSE;
    W32kServeScreenReads(State, State->NextScreenRead);
    ASSERT(IsListEmpty(&State->ScreenReads));
}

static
VOID
W32kWaitForScreenRead(
    _In_opt_ PLARGE_INTEGER Timeout)
{
    PW32K_COMPOSE_SESSION State;
    PW32K_SCREEN_READ Read;
    NTSTATUS Status;
    BOOLEAN Current;

    PAGED_CODE();

    W32kEnterUserExclusive();
    State = W32kComposeState();
    if (State->Compositor != NULL && State->Compositor != PsGetCurrentProcess() && !State->ScreenMirror)
    {
        W32kLeaveUser();
        (VOID)W32kWaitForComposedScreen(Timeout);
        W32kEnterUserExclusive();
    }
    /* The frame waited for may be the first one that leaves protected windows out of a copy */
    if (State->Compositor == NULL || State->Compositor == PsGetCurrentProcess() || !State->ScreenMirror)
    {
        W32kLeaveUser();
        return;
    }
    W32kLockDamage(State);
    Current = State->MirrorCurrent && !State->Damaged;
    W32kUnlockDamage(State);
    if (Current)
    {
        W32kLeaveUser();
        return;
    }
    Read = ExAllocatePool2(POOL_FLAG_NON_PAGED, sizeof(*Read), W32K_TAG_COMPOSE);
    if (Read == NULL)
    {
        W32kLeaveUser();
        return;
    }
    if (++State->NextScreenRead == 0)
        State->NextScreenRead = 1;
    Read->Request = State->NextScreenRead;
    KeInitializeEvent(&Read->Done, NotificationEvent, FALSE);
    InsertTailList(&State->ScreenReads, &Read->Link);
    W32kWakeForRead(State);

    W32kLeaveUser();
    Status = KeWaitForSingleObject(&Read->Done, WrUserRequest, UserMode, FALSE, Timeout);
    W32kEnterUserExclusive();

    if (W32kIsScreenReadListed(Read))
    {
        ASSERT(Status != STATUS_WAIT_0);
        RemoveEntryList(&Read->Link);
    }
    W32kLeaveUser();
    ExFreePoolWithTag(Read, W32K_TAG_COMPOSE);
}

/* FIXME: an excluded window reads black, not as what lies under it, until the compositor's copy leaves it out */
static
BOOLEAN
W32kHideProtectedWindows(
    _In_ PW32K_COMPOSE_SESSION State,
    _In_ PW32K_WINDOW DesktopWindow,
    _Inout_ PW32K_RGN Hidden)
{
    BOOLEAN LeftOut = State->LeavesOut && (ULONG)ReadAcquire(&State->CopyStamp) == State->CaptureStamp;
    PW32K_WINDOW Window;
    PLIST_ENTRY Entry;
    W32K_RGN Region;
    BOOLEAN Added;

    ASSERT(W32kIsUserLocked());

    for (Entry = DesktopWindow->Children.Flink; Entry != &DesktopWindow->Children; Entry = Entry->Flink)
    {
        Window = CONTAINING_RECORD(Entry, W32K_WINDOW, SiblingLink);
        if (Window->DisplayAffinity == WDA_NONE || (LeftOut && Window->DisplayAffinity == WDA_EXCLUDEFROMCAPTURE))
            continue;
        if (!W32kGetWindowScreenRegion(Window, &Region))
            return FALSE;
        Added = W32kRgnCombine(Hidden, Hidden, &Region, RGN_OR);
        W32kRgnFree(&Region);
        if (!Added)
            return FALSE;
    }
    return TRUE;
}

/* Waits for a current screen and returns, in the pixels of the source, what the caller must not read */
VOID
W32kPrepareScreenRead(
    _In_opt_ HDC Source,
    _Out_ PW32K_RGN Hidden)
{
    PW32K_COMPOSE_SESSION State;
    PW32K_WINDOW Window = NULL;
    PW32K_DESKTOP Desktop;
    HWND Handle = NULL;
    BOOLEAN Complete = TRUE;
    BOOLEAN Screen;

    PAGED_CODE();

    W32kRgnInitialize(Hidden);
    if (Source == NULL || ExGetPreviousMode() != UserMode || W32kIsUserLocked() || !W32kIsDisplayDc(Source, &Screen))
        return;
    if (Screen)
    {
        W32kEnterUserExclusive();
        W32kFlipCapture(W32kComposeState());
        W32kLeaveUser();
        W32kWaitForScreenRead(NULL);
    }
    else
        Handle = NtUserWindowFromDC(Source);

    W32kEnterUserShared();
    State = W32kComposeState();
    if (State->Compositor == NULL || State->Compositor != PsGetCurrentProcess())
    {
        if (Screen)
        {
            Desktop = W32kGetInputDesktop();
            Window = Desktop != NULL ? W32kGetDesktopWindow(Desktop) : NULL;
            if (Window != NULL)
                Complete = W32kHideProtectedWindows(State, Window, Hidden);
        }
        else if (Handle != NULL)
        {
            Window = W32kValidateWindow(Handle);
            Window = Window != NULL ? W32kRedirectionTopLevel(Window) : NULL;
            Complete = Window == NULL || Window->DisplayAffinity == WDA_NONE || Window->Thread == NULL ||
                       Window->Thread->Process == W32kGetCurrentProcess();
        }
    }
    W32kLeaveUser();
    if (!Complete)
    {
        W32kRgnFree(Hidden);
        W32kRgnInitialize(Hidden);
        W32kRgnSetRect(Hidden, 0, 0, MAXLONG, MAXLONG);
    }
}

VOID
W32kPrepareScreenPicture(
    _Out_ PW32K_RGN Hidden)
{
    LARGE_INTEGER Timeout;
    PW32K_DESKTOP Desktop;
    PW32K_WINDOW Window;
    BOOLEAN Complete;

    PAGED_CODE();
    ASSERT(!W32kIsUserLocked());

    W32kRgnInitialize(Hidden);
    Timeout.QuadPart = -W32K_PICTURE_WAIT;
    W32kWaitForScreenRead(&Timeout);

    W32kEnterUserShared();
    Desktop = W32kGetInputDesktop();
    Window = Desktop != NULL ? W32kGetDesktopWindow(Desktop) : NULL;
    Complete = Window != NULL && W32kHideProtectedWindows(W32kComposeState(), Window, Hidden);
    W32kLeaveUser();
    if (!Complete)
    {
        W32kRgnFree(Hidden);
        W32kRgnInitialize(Hidden);
        W32kRgnSetRect(Hidden, 0, 0, MAXLONG, MAXLONG);
    }
}

NTSTATUS
W32kDwmChromeRequest(
    _In_ PVOID User)
{
    PW32K_COMPOSE_SESSION State;
    PW32K_WINDOW_READ Read;
    DWM_CHROME_COPY Copy;
    const UCHAR *Source;
    NTSTATUS Status = STATUS_SUCCESS;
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

    ASSERT(Read->Width != 0);
    ASSERT(Read->Height != 0);
    ASSERT(Read->Pitch == Read->Width * W32K_READ_BPP);
    if (Copy.Pixels == 0 || Copy.Pixels > (ULONGLONG)MAXULONG_PTR || Copy.Width != Read->Width ||
        Copy.Height != Read->Height || Copy.Pitch < Read->Pitch || Copy.Pitch > MAXULONG / Copy.Height)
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
                RtlCopyMemory((PUCHAR)Read->Bits + (SIZE_T)Row * Read->Pitch, Source + (SIZE_T)Row * Copy.Pitch, Read->Pitch);
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            Status = _SEH2_GetExceptionCode();
        }
        _SEH2_END;
    }
    W32kCompleteWindowRead(State, Read, NT_SUCCESS(Status), TRUE);
    W32kLeaveUser();
    return Status;
}

static
BOOLEAN
W32kWantsComposedRead(
    _In_ PW32K_COMPOSE_SESSION State,
    _In_ PW32K_WINDOW Window)
{
    ASSERT(W32kIsUserLockedExclusive());

    if (State->Compositor == NULL || State->Compositor == PsGetCurrentProcess())
        return FALSE;
    if ((Window->Style & (WS_CHILD | WS_MINIMIZE)) || (Window->Style & WS_CAPTION) != WS_CAPTION)
        return FALSE;
    if (Window->Parent == NULL || !(Window->Parent->Flags & W32K_WINDOW_DESKTOP))
        return FALSE;
    if (!W32kIsComposedTopLevel(Window) || !W32kIsWindowShown(Window))
        return FALSE;
    if (W32kGetPropertyByName(Window, DWM_PROP_NC_RENDERING_POLICY) == (HANDLE)(ULONG_PTR)DWM_NC_RENDERING_DISABLED)
        return FALSE;
    /* FIXME: a window excluded from capture is copied from its own bitmap */
    return Window->DisplayAffinity == WDA_NONE;
}

static
BOOLEAN
W32kBlitWindowRead(
    _In_ PW32K_WINDOW Window,
    _In_ const W32K_WINDOW_READ *Read,
    _In_ HDC Target,
    _In_ BOOLEAN ClientOnly)
{
    PW32K_BITMAP Bitmap;
    HBITMAP Handle;
    HGDIOBJ Previous;
    HDC Memory;
    LONG X = 0;
    LONG Y = 0;
    LONG Width = (LONG)Read->Width;
    LONG Height = (LONG)Read->Height;
    ULONG Row;
    BOOL Copied = FALSE;
    BOOL Deleted;

    ASSERT(W32kIsUserLockedExclusive());

    if (ClientOnly)
    {
        X = Window->ClientRect.left - Window->WindowRect.left;
        Y = Window->ClientRect.top - Window->WindowRect.top;
        Width = Window->ClientRect.right - Window->ClientRect.left;
        Height = Window->ClientRect.bottom - Window->ClientRect.top;
    }

    Bitmap = W32kCreateBitmapObject((LONG)Read->Width, (LONG)Read->Height, 32, 0, &Handle);
    if (Bitmap == NULL)
        return FALSE;
    ASSERT(Bitmap->Surface.SurfObj.lDelta >= (LONG)Read->Pitch);
    for (Row = 0; Row < Read->Height; Row++)
    {
        RtlCopyMemory((PUCHAR)Bitmap->Surface.SurfObj.pvScan0 + (SIZE_T)Row * (ULONG)Bitmap->Surface.SurfObj.lDelta,
                      (const UCHAR *)Read->Bits + (SIZE_T)Row * Read->Pitch, Read->Pitch);
    }
    W32kDereferenceGdiObject(Bitmap);

    Memory = NtGdiCreateCompatibleDC(Target);
    Previous = Memory != NULL ? NtGdiSelectBitmap(Memory, Handle) : NULL;
    if (Previous != NULL)
    {
        Copied = NtGdiBitBlt(Target, 0, 0, Width, Height, Memory, X, Y, SRCCOPY, CLR_INVALID, 0);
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

/* Leaves the user lock while the compositor renders the window */
BOOLEAN
W32kPrintComposedWindow(
    _In_ PW32K_WINDOW Window,
    _In_ HDC Target,
    _In_ BOOLEAN ClientOnly)
{
    PW32K_COMPOSE_SESSION State = W32kComposeState();
    PW32K_WINDOW_READ Read;
    LONG Width = Window->WindowRect.right - Window->WindowRect.left;
    LONG Height = Window->WindowRect.bottom - Window->WindowRect.top;
    NTSTATUS Status;
    BOOLEAN Printed;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());

    if (!W32kWantsComposedRead(State, Window))
        return FALSE;
    if (Width <= 0 || Height <= 0 || (ULONG)Width > MAXULONG / W32K_READ_BPP / (ULONG)Height)
        return FALSE;
    if (State->NextReadRequest == MAXULONGLONG)
        return FALSE;

    Read = ExAllocatePool2(POOL_FLAG_NON_PAGED, sizeof(*Read), W32K_TAG_COMPOSE);
    if (Read == NULL)
        return FALSE;
    Read->Width = (ULONG)Width;
    Read->Height = (ULONG)Height;
    Read->Pitch = Read->Width * W32K_READ_BPP;
    Read->Bits = ExAllocatePool2(POOL_FLAG_PAGED, (SIZE_T)Read->Pitch * Read->Height, W32K_TAG_COMPOSE);
    if (Read->Bits == NULL)
    {
        ExFreePoolWithTag(Read, W32K_TAG_COMPOSE);
        return FALSE;
    }
    Read->Window = W32kWindowHandle(Window);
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
    Printed = Status == STATUS_WAIT_0 && Read->Ready && W32kWindowAlive(Window) &&
              Window->WindowRect.right - Window->WindowRect.left == Width &&
              Window->WindowRect.bottom - Window->WindowRect.top == Height &&
              Window->DisplayAffinity == WDA_NONE &&
              W32kBlitWindowRead(Window, Read, Target, ClientOnly);
    ExFreePoolWithTag(Read->Bits, W32K_TAG_COMPOSE);
    ExFreePoolWithTag(Read, W32K_TAG_COMPOSE);
    return Printed;
}
