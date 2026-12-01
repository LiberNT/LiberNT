/*
 * PROJECT:     LiberNT Display Driver Model Kernel
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Session ownership claims of display adapters
 * COPYRIGHT:   Copyright 2026 Emrul Islam <emrul@emrul.com>
 */

#include "dxgkrnl_private.h"
#include "displayclaim.h"

static
VOID
DxgkpClaimCheckLocked(
    _In_ PDXGKP_DISPLAY_CLAIM Claim)
{
    switch (Claim->State)
    {
        case DxgkpClaimNone:
            ASSERT(Claim->Attempt == NULL && Claim->Owner == NULL && Claim->SessionId == MAXULONG);
            break;
        case DxgkpClaimProvisional:
            ASSERT(Claim->Linked && Claim->Attempt != NULL && Claim->Owner != NULL);
            ASSERT(Claim->SessionId != 0 && Claim->SessionId != MAXULONG);
            break;
        case DxgkpClaimCommitted:
            ASSERT(Claim->Linked && Claim->Attempt == NULL && Claim->Owner == NULL);
            ASSERT(Claim->SessionId != 0 && Claim->SessionId != MAXULONG);
            break;
        default:
            ASSERT(FALSE);
            break;
    }
    ASSERT(!Claim->Linked || (Claim->Link.Flink->Blink == &Claim->Link && Claim->Link.Blink->Flink == &Claim->Link));
}

static
BOOLEAN
DxgkpClaimLiveLocked(
    _In_ PDXGKP_CLAIM_TABLE Table,
    _In_ PDXGKP_DISPLAY_CLAIM Claim)
{
    DxgkpClaimCheckLocked(Claim);
    if (Claim->State == DxgkpClaimProvisional)
        return Table->Ops->OwnerLive(Table->Context, Claim->Owner);
    if (Claim->State == DxgkpClaimCommitted)
        return Table->Ops->SessionLive(Table->Context, Claim->SessionId);
    return FALSE;
}

static
PVOID
DxgkpClaimClearLocked(
    _Inout_ PDXGKP_DISPLAY_CLAIM Claim)
{
    PVOID Attempt = Claim->Attempt;

    DxgkpClaimCheckLocked(Claim);
    Claim->Attempt = NULL;
    Claim->Owner = NULL;
    Claim->SessionId = MAXULONG;
    Claim->State = DxgkpClaimNone;
    return Attempt;
}

static
VOID
DxgkpClaimDereference(
    _In_ PDXGKP_CLAIM_TABLE Table,
    _In_opt_ PVOID Attempt)
{
    if (Attempt != NULL)
        Table->Ops->DereferenceAttempt(Table->Context, Attempt);
}

VOID
DxgkpClaimTableInitialize(
    _Out_ PDXGKP_CLAIM_TABLE Table,
    _In_ const DXGKP_CLAIM_OPS *Ops,
    _In_opt_ PVOID Context)
{
    InitializeListHead(&Table->Claims);
    Table->Ops = Ops;
    Table->Context = Context;
}

VOID
DxgkpClaimLink(
    _Inout_ PDXGKP_CLAIM_TABLE Table,
    _Out_ PDXGKP_DISPLAY_CLAIM Claim,
    _In_opt_ PVOID Pool)
{
    ULONG_PTR Token;

    ASSERT(!Claim->Linked && Claim->State == DxgkpClaimNone && Claim->Attempt == NULL);
    Claim->Removing = FALSE;
    Claim->Automatic = FALSE;
    Claim->State = DxgkpClaimNone;
    Claim->Pool = Pool;
    Claim->SessionId = MAXULONG;
    Claim->Attempt = NULL;
    Claim->Owner = NULL;
    Token = Table->Ops->Lock(Table->Context);
    InsertTailList(&Table->Claims, &Claim->Link);
    Claim->Linked = TRUE;
    DxgkpClaimCheckLocked(Claim);
    Table->Ops->Unlock(Table->Context, Token);
}

BOOLEAN
DxgkpClaimUnlink(
    _Inout_ PDXGKP_CLAIM_TABLE Table,
    _Inout_ PDXGKP_DISPLAY_CLAIM Claim)
{
    PVOID Released = NULL;
    BOOLEAN Unlinked = FALSE;
    ULONG_PTR Token;

    Token = Table->Ops->Lock(Table->Context);
    if (Claim->Linked)
    {
        Released = DxgkpClaimClearLocked(Claim);
        RemoveEntryList(&Claim->Link);
        InitializeListHead(&Claim->Link);
        Claim->Linked = FALSE;
        Unlinked = TRUE;
    }
    ASSERT(Claim->State == DxgkpClaimNone);
    Table->Ops->Unlock(Table->Context, Token);
    DxgkpClaimDereference(Table, Released);
    return Unlinked;
}

VOID
DxgkpClaimSetRemoving(
    _Inout_ PDXGKP_CLAIM_TABLE Table,
    _Inout_ PDXGKP_DISPLAY_CLAIM Claim,
    _In_ BOOLEAN Removing)
{
    ULONG_PTR Token;

    Token = Table->Ops->Lock(Table->Context);
    Claim->Removing = Removing;
    Table->Ops->Unlock(Table->Context, Token);
}

DXGKP_CLAIM_RESULT
DxgkpClaimAcquire(
    _Inout_ PDXGKP_CLAIM_TABLE Table,
    _Inout_ PDXGKP_DISPLAY_CLAIM Claim,
    _In_ ULONG SessionId,
    _In_ PVOID Attempt,
    _In_ PVOID Owner,
    _In_ BOOLEAN Automatic)
{
    DXGKP_CLAIM_RESULT Result = DxgkpClaimRefused;
    PVOID Released = NULL;
    PLIST_ENTRY Entry;
    ULONG_PTR Token;

    ASSERT(SessionId != 0 && SessionId != MAXULONG && Attempt != NULL && Owner != NULL);
    Token = Table->Ops->Lock(Table->Context);
    if (!Claim->Linked || Claim->Removing)
        goto Done;
    if (DxgkpClaimLiveLocked(Table, Claim))
    {
        if (Claim->SessionId == SessionId &&
            (Claim->State == DxgkpClaimCommitted || Claim->Attempt == Attempt))
        {
            Result = DxgkpClaimRepeat;
        }
        goto Done;
    }
    if (Automatic)
    {
        for (Entry = Table->Claims.Flink; Entry != &Table->Claims; Entry = Entry->Flink)
        {
            PDXGKP_DISPLAY_CLAIM Other = CONTAINING_RECORD(Entry, DXGKP_DISPLAY_CLAIM, Link);

            if (Other != Claim && Other->Pool == Claim->Pool && !Other->Removing &&
                Other->SessionId == SessionId && DxgkpClaimLiveLocked(Table, Other))
            {
                goto Done;
            }
        }
    }

    Released = DxgkpClaimClearLocked(Claim);
    Table->Ops->ReferenceAttempt(Table->Context, Attempt);
    Claim->Attempt = Attempt;
    Claim->Owner = Owner;
    Claim->SessionId = SessionId;
    Claim->Automatic = Automatic;
    Claim->State = DxgkpClaimProvisional;
    Result = DxgkpClaimGranted;

Done:
    DxgkpClaimCheckLocked(Claim);
    Table->Ops->Unlock(Table->Context, Token);
    DxgkpClaimDereference(Table, Released);
    return Result;
}

BOOLEAN
DxgkpClaimCommitLocked(
    _Inout_ PDXGKP_DISPLAY_CLAIM Claim,
    _In_ ULONG SessionId,
    _In_ PVOID Attempt,
    _Out_ PVOID *Released)
{
    ASSERT(Attempt != NULL && SessionId != 0 && SessionId != MAXULONG);
    *Released = NULL;
    DxgkpClaimCheckLocked(Claim);
    if (!Claim->Linked || Claim->Removing || Claim->SessionId != SessionId)
        return FALSE;
    if (Claim->State == DxgkpClaimCommitted)
        return TRUE;
    if (Claim->State != DxgkpClaimProvisional || Claim->Attempt != Attempt)
        return FALSE;
    *Released = Claim->Attempt;
    Claim->Attempt = NULL;
    Claim->Owner = NULL;
    Claim->State = DxgkpClaimCommitted;
    DxgkpClaimCheckLocked(Claim);
    return TRUE;
}

BOOLEAN
DxgkpClaimCommit(
    _Inout_ PDXGKP_CLAIM_TABLE Table,
    _Inout_ PDXGKP_DISPLAY_CLAIM Claim,
    _In_ ULONG SessionId,
    _In_ PVOID Attempt)
{
    PVOID Released;
    BOOLEAN Committed;
    ULONG_PTR Token;

    Token = Table->Ops->Lock(Table->Context);
    Committed = DxgkpClaimCommitLocked(Claim, SessionId, Attempt, &Released);
    Table->Ops->Unlock(Table->Context, Token);
    DxgkpClaimDereference(Table, Released);
    return Committed;
}

BOOLEAN
DxgkpClaimDisable(
    _Inout_ PDXGKP_CLAIM_TABLE Table,
    _Inout_ PDXGKP_DISPLAY_CLAIM Claim,
    _In_ ULONG SessionId)
{
    PVOID Released = NULL;
    BOOLEAN Disabled = FALSE;
    ULONG_PTR Token;

    ASSERT(SessionId != MAXULONG);
    Token = Table->Ops->Lock(Table->Context);
    DxgkpClaimCheckLocked(Claim);
    if (Claim->State != DxgkpClaimNone && Claim->SessionId == SessionId)
    {
        Released = DxgkpClaimClearLocked(Claim);
        Disabled = TRUE;
    }
    Table->Ops->Unlock(Table->Context, Token);
    DxgkpClaimDereference(Table, Released);
    return Disabled;
}

BOOLEAN
DxgkpClaimRollback(
    _Inout_ PDXGKP_CLAIM_TABLE Table,
    _Inout_ PDXGKP_DISPLAY_CLAIM Claim,
    _In_ PVOID Attempt)
{
    PVOID Released = NULL;
    BOOLEAN RolledBack = FALSE;
    ULONG_PTR Token;

    ASSERT(Attempt != NULL);
    Token = Table->Ops->Lock(Table->Context);
    DxgkpClaimCheckLocked(Claim);
    if (Claim->State == DxgkpClaimProvisional && Claim->Attempt == Attempt)
    {
        Released = DxgkpClaimClearLocked(Claim);
        RolledBack = TRUE;
    }
    Table->Ops->Unlock(Table->Context, Token);
    DxgkpClaimDereference(Table, Released);
    return RolledBack;
}

ULONG
DxgkpClaimOwnerExit(
    _Inout_ PDXGKP_CLAIM_TABLE Table,
    _In_ PVOID Owner)
{
    PLIST_ENTRY Entry;
    PVOID Released;
    ULONG Count = 0;
    ULONG_PTR Token;

    ASSERT(Owner != NULL);
    do
    {
        Released = NULL;
        Token = Table->Ops->Lock(Table->Context);
        for (Entry = Table->Claims.Flink; Entry != &Table->Claims; Entry = Entry->Flink)
        {
            PDXGKP_DISPLAY_CLAIM Claim = CONTAINING_RECORD(Entry, DXGKP_DISPLAY_CLAIM, Link);

            DxgkpClaimCheckLocked(Claim);
            if (Claim->State == DxgkpClaimProvisional && Claim->Owner == Owner)
            {
                Released = DxgkpClaimClearLocked(Claim);
                break;
            }
        }
        Table->Ops->Unlock(Table->Context, Token);
        if (Released != NULL)
        {
            DxgkpClaimDereference(Table, Released);
            Count++;
        }
    } while (Released != NULL);
    return Count;
}

DXGKP_CLAIM_STATE
DxgkpClaimQuery(
    _Inout_ PDXGKP_CLAIM_TABLE Table,
    _In_ PDXGKP_DISPLAY_CLAIM Claim,
    _Out_opt_ PULONG SessionId)
{
    DXGKP_CLAIM_STATE State;
    ULONG_PTR Token;

    Token = Table->Ops->Lock(Table->Context);
    DxgkpClaimCheckLocked(Claim);
    State = Claim->State;
    if (SessionId != NULL)
        *SessionId = Claim->SessionId;
    Table->Ops->Unlock(Table->Context, Token);
    return State;
}
