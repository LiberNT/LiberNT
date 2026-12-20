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

static LIST_ENTRY W32kGhosts = { &W32kGhosts, &W32kGhosts };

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
