/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Ghost windows that stand in for hung windows
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "userp.h"

typedef struct _W32K_GHOST
{
    LIST_ENTRY Link;
    PW32K_WINDOW Hung;
    PW32K_WINDOW Ghost;
} W32K_GHOST, *PW32K_GHOST;

typedef struct _W32K_GHOST_SESSION
{
    LIST_ENTRY W32kGhosts;
} W32K_GHOST_SESSION;

static
VOID
NTAPI
W32kInitializeGhostSession(
    _Inout_ PVOID Part)
{
    W32K_GHOST_SESSION *Session = Part;

    InitializeListHead(&Session->W32kGhosts);
}

W32K_DEFINE_SESSION_PART(W32kGhostSession, W32K_GHOST_SESSION, W32kInitializeGhostSession);

#define W32kGhostSessionOf() W32K_FULL_SESSION(W32kGhostSession, W32K_GHOST_SESSION)
#define W32kGhosts (W32kGhostSessionOf()->W32kGhosts)

static
PW32K_GHOST
W32kFindGhost(
    _In_opt_ PW32K_WINDOW Hung,
    _In_opt_ PW32K_WINDOW Ghost)
{
    PW32K_GHOST Entry;
    PLIST_ENTRY Link;

    ASSERT(W32kIsUserLocked());
    ASSERT((Hung == NULL) != (Ghost == NULL));

    for (Link = W32kGhosts.Flink; Link != &W32kGhosts; Link = Link->Flink)
    {
        Entry = CONTAINING_RECORD(Link, W32K_GHOST, Link);
        ASSERT(Entry->Hung != NULL);
        ASSERT(Entry->Ghost != NULL);
        if ((Hung != NULL && Entry->Hung == Hung) || (Ghost != NULL && Entry->Ghost == Ghost))
            return Entry;
    }
    return NULL;
}

VOID
W32kGhostWindowGone(
    _In_ PW32K_WINDOW Window)
{
    PW32K_GHOST Entry;
    PLIST_ENTRY Link;

    ASSERT(W32kIsUserLockedExclusive());

    Link = W32kGhosts.Flink;
    while (Link != &W32kGhosts)
    {
        Entry = CONTAINING_RECORD(Link, W32K_GHOST, Link);
        Link = Link->Flink;
        if (Entry->Hung == Window || Entry->Ghost == Window)
        {
            RemoveEntryList(&Entry->Link);
            ExFreePoolWithTag(Entry, W32K_TAG_GHOST);
        }
    }
}

static
BOOLEAN
W32kIsGhostCandidate(
    _In_ PW32K_WINDOW Window)
{
    return !(Window->Flags & (W32K_WINDOW_DESKTOP | W32K_WINDOW_MESSAGE)) && Window->Parent != NULL &&
           (Window->Parent->Flags & W32K_WINDOW_DESKTOP) && Window->Thread != NULL;
}

/* FIXME: the callers allowed to register a ghost and the last errors of refused calls stand in until measured */
BOOL
NTAPI
NtUserRegisterGhostWindow(
    _In_ HWND GhostHandle,
    _In_ HWND HungHandle)
{
    PW32K_WINDOW Ghost, Hung;
    PW32K_FULL_PROCESS HungProcess;
    PW32K_GHOST Entry;

    PAGED_CODE();

    W32kEnterUserExclusive();
    Ghost = W32kValidateWindow(GhostHandle);
    Hung = W32kValidateWindow(HungHandle);
    if (Ghost == NULL || Hung == NULL)
    {
        W32kLeaveUser();
        W32kSetLastError(ERROR_INVALID_WINDOW_HANDLE);
        return FALSE;
    }
    if (Ghost == Hung || !W32kIsGhostCandidate(Ghost) || !W32kIsGhostCandidate(Hung) ||
        Ghost->Thread != W32kGetCurrentThread())
    {
        W32kLeaveUser();
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    HungProcess = W32kFullProcess(Hung->Thread->Process);
    if (HungProcess != NULL && HungProcess->GhostingDisabled)
    {
        W32kLeaveUser();
        W32kSetLastError(ERROR_ACCESS_DENIED);
        return FALSE;
    }
    if (W32kFindGhost(Hung, NULL) != NULL || W32kFindGhost(NULL, Ghost) != NULL ||
        W32kFindGhost(NULL, Hung) != NULL || W32kFindGhost(Ghost, NULL) != NULL)
    {
        W32kLeaveUser();
        W32kSetLastError(ERROR_ALREADY_EXISTS);
        return FALSE;
    }
    Entry = ExAllocatePoolZero(PagedPool, sizeof(*Entry), W32K_TAG_GHOST);
    if (Entry == NULL)
    {
        W32kLeaveUser();
        W32kSetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return FALSE;
    }
    Entry->Hung = Hung;
    Entry->Ghost = Ghost;
    InsertTailList(&W32kGhosts, &Entry->Link);
    /* TODO: route the hung window's input and activation to its ghost while the pair stands */
    W32kLeaveUser();
    return TRUE;
}

static
HWND
W32kGhostPartner(
    _In_ HWND Handle,
    _In_ BOOLEAN FromHung)
{
    PW32K_WINDOW Window;
    PW32K_GHOST Entry;
    HWND Partner = NULL;

    W32kEnterUserShared();
    Window = W32kValidateWindow(Handle);
    if (Window == NULL)
    {
        W32kLeaveUser();
        W32kSetLastError(ERROR_INVALID_WINDOW_HANDLE);
        return NULL;
    }
    Entry = FromHung ? W32kFindGhost(Window, NULL) : W32kFindGhost(NULL, Window);
    if (Entry != NULL)
        Partner = W32kWindowHandle(FromHung ? Entry->Ghost : Entry->Hung);
    W32kLeaveUser();
    return Partner;
}

HWND
NTAPI
NtUserGhostWindowFromHungWindow(
    _In_ HWND HungHandle)
{
    PAGED_CODE();

    return W32kGhostPartner(HungHandle, TRUE);
}

HWND
NTAPI
NtUserHungWindowFromGhostWindow(
    _In_ HWND GhostHandle)
{
    PAGED_CODE();

    return W32kGhostPartner(GhostHandle, FALSE);
}

/* A crashed window is frosted by a window of the calling thread, or keeps the frost it already has */
static
PW32K_WINDOW
W32kFrostWindowLocked(
    _In_ HWND CrashedHandle,
    _In_ HWND FrostHandle,
    _Out_ PW32K_WINDOW *Frost)
{
    PW32K_WINDOW Crashed;
    PW32K_GHOST Entry;

    ASSERT(W32kIsUserLockedExclusive());

    Crashed = W32kValidateWindow(CrashedHandle);
    *Frost = W32kValidateWindow(FrostHandle);
    if (Crashed == NULL || *Frost == NULL)
    {
        W32kSetLastError(ERROR_INVALID_WINDOW_HANDLE);
        return NULL;
    }
    if (Crashed == *Frost || !W32kIsGhostCandidate(Crashed) || !W32kIsGhostCandidate(*Frost) ||
        (*Frost)->Thread != W32kGetCurrentThread())
    {
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return NULL;
    }
    Entry = W32kFindGhost(Crashed, NULL);
    if (Entry != NULL)
        return Entry->Ghost;
    if (W32kFindGhost(NULL, *Frost) != NULL || W32kFindGhost(NULL, Crashed) != NULL ||
        W32kFindGhost(*Frost, NULL) != NULL)
    {
        W32kSetLastError(ERROR_ALREADY_EXISTS);
        return NULL;
    }
    Entry = ExAllocatePoolZero(PagedPool, sizeof(*Entry), W32K_TAG_GHOST);
    if (Entry == NULL)
    {
        W32kSetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return NULL;
    }
    Entry->Hung = Crashed;
    Entry->Ghost = *Frost;
    InsertTailList(&W32kGhosts, &Entry->Link);
    return *Frost;
}

/* FIXME: what the frosted window takes over and what the call returns are not measured: it stands in as a ghost does */
HWND
APIENTRY
NtUserFrostCrashedWindow(
    _In_ HWND CrashedHandle,
    _In_ HWND FrostHandle)
{
    PW32K_WINDOW Frost, Paired;
    HWND Result = NULL;

    PAGED_CODE();

    W32kEnterUserExclusive();
    Paired = W32kFrostWindowLocked(CrashedHandle, FrostHandle, &Frost);
    if (Paired != NULL)
        Result = W32kWindowHandle(Paired);
    W32kLeaveUser();
    return Result;
}

/* FIXME: which argument names the sibling and which its frost window is not measured: the first stands for the crashed sibling */
BOOL
APIENTRY
NtUserRegisterSiblingFrostWindow(
    _In_ HWND SiblingHandle,
    _In_ HWND FrostHandle)
{
    PW32K_WINDOW Frost, Paired;

    PAGED_CODE();

    W32kEnterUserExclusive();
    Paired = W32kFrostWindowLocked(SiblingHandle, FrostHandle, &Frost);
    if (Paired != NULL && Paired != Frost)
    {
        W32kSetLastError(ERROR_ALREADY_EXISTS);
        Paired = NULL;
    }
    W32kLeaveUser();
    return Paired != NULL;
}
