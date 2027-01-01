/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Reads of the screen: they wait for the compositor and leave protected windows out
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "gdi/gdip.h"
#include "composep.h"

/* PrintScreen runs on the thread that delivers the input, so each of its two waits is bounded */
#define W32K_PICTURE_WAIT (250 * 10000LL)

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

    State->ServedScreenRead = Served;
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

/* The number comes from the compositor, so from user mode: only a request that was sent and is still open counts */
static
BOOLEAN
W32kIsScreenReadOpen(
    _In_ const W32K_COMPOSE_SESSION *State,
    _In_ ULONG Request)
{
    return Request != 0 && (LONG)(Request - State->ServedScreenRead) > 0 && (LONG)(State->NextScreenRead - Request) >= 0;
}

/* Zero stands for no request */
static
ULONG
W32kNextScreenRead(
    _Inout_ PW32K_COMPOSE_SESSION State)
{
    if (++State->NextScreenRead == 0)
        State->NextScreenRead = 1;
    return State->NextScreenRead;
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
    _In_ ULONG ReadRequest,
    _In_ ULONG CaptureStamp)
{
    PW32K_COMPOSE_SESSION State = W32kComposeState();

    InterlockedExchange(&State->CopyStamp, (LONG)CaptureStamp);
    if (ReadRequest != 0)
        InterlockedExchange(&State->StoredScreenRead, (LONG)ReadRequest);
}

/* A display change frees the copy: an answer to a request from before it is none, and who waits for one asks again */
VOID
W32kDiscardScreenCopy(
    _Inout_ PW32K_COMPOSE_SESSION State)
{
    PLIST_ENTRY Entry;

    ASSERT(W32kIsUserLockedExclusive());

    State->MirrorCurrent = FALSE;
    InterlockedExchange(&State->CopyStamp, 0);
    State->ServedScreenRead = State->NextScreenRead;
    for (Entry = State->ScreenReads.Flink; Entry != &State->ScreenReads; Entry = Entry->Flink)
        CONTAINING_RECORD(Entry, W32K_SCREEN_READ, Link)->Request = W32kNextScreenRead(State);
}

/* The compositor draws this content into the frame it has already fetched, which did not count as changed */
VOID
NTAPI
W32kCompositionContentTaken(VOID)
{
    PW32K_COMPOSE_SESSION State = W32kComposeState();

    ASSERT(W32kIsUserLockedExclusive());

    State->MirrorCurrent = FALSE;
    State->ContentTaken = TRUE;
}

VOID
W32kCaptureChanged(
    _In_ PW32K_WINDOW Window)
{
    PW32K_COMPOSE_SESSION State = W32kComposeState();
    RECTL Rect;

    ASSERT(W32kIsUserLockedExclusive());

    W32kDropPicture(State, Window);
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
    if (!W32kIsScreenReadOpen(State, Served))
        return;
    /* The compositor also answers a request it could store no copy for */
    if ((ULONG)ReadAcquire(&State->StoredScreenRead) == Served)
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
    Read->Request = W32kNextScreenRead(State);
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

/* Waits for a current screen and returns, in the pixels of the source, what the caller must not read; TRUE when a program
 * reads a DC that is not the screen's own */
BOOLEAN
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
        return FALSE;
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
        return FALSE;
    }
    return !Screen;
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
