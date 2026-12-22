/*
 * PROJECT:     LiberNT SMB client engine
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Files that the server keeps open when the connection is lost, and gives back to the next one
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */
#include <assert.h>

#include "engine_core.h"
#include "cache.h"

#define SMBC_KEPT_MS    60000       /* how long a server keeps the files of a client that is gone */
#define SMBC_RETRY_MS   1000

static BOOL
SmbcRestoredWait(PSMBC_SESSION Session, ULONGLONG Until)
{
    ULONGLONG Now = GetTickCount64();

    if (Now >= Until)
        return FALSE;
    SleepConditionVariableCS(&Session->Restored, &Session->Lock, (DWORD)min(Until - Now, SMBC_KEPT_MS));
    return TRUE;
}

static NTSTATUS
SmbcOpenClaim(PSMBC_OPEN Open, DWORD TimeoutMs)
{
    PSMBC_SESSION Session = Open->Session;
    SMB2_CREATE_RESULT Facts = Open->Create;
    SMBC_CLAIM Claim;
    ULONG LeaseState;
    NTSTATUS Status;
    UINT32 TreeId;
    BOOL Refused;

    assert(Open->Restoring && Session->Connected);
    memcpy(Claim.FileId, Open->FileId, sizeof(Claim.FileId));
    memcpy(Claim.CreateGuid, Open->CreateGuid, sizeof(Claim.CreateGuid));
    memcpy(Claim.LeaseKey, Open->LeaseKey, sizeof(Claim.LeaseKey));
    Status = SmbcClaimFile(Session, Open->Share, Open->Path, &Open->Params, &Claim, TimeoutMs, &Facts, &TreeId, &LeaseState,
                           &Refused);
    if (Status != SMBC_STATUS_SUCCESS)
    {
        SmbcLog("smbc: %S: a file of the lost connection did not come back: %08lX\n", Session->Server, (ULONG)Status);
        if (Refused)
        {
            Open->Durable = FALSE;
            Status = SMBC_STATUS_CONNECTION_DISCONNECTED;
        }
        return Status;
    }
    SmbcReadAheadStop(Open);
    SmbcDataDrop(&Open->Data);
    memcpy(Open->FileId, Facts.FileId, sizeof(Open->FileId));
    Open->Create = Facts;
    Open->CreatedAt = GetTickCount64();
    Open->TreeId = TreeId;
    Open->Generation = Session->Generation;
    Open->Durable = (LeaseState & SMB2_LEASE_HANDLE_CACHING) != 0;
    Open->Leased = Open->Durable && (LeaseState & SMB2_LEASE_READ_CACHING) != 0 && SmbcOnlyReads(&Open->Params) &&
                   !SmbcOpensMayChange(Session, Open->Share, Open->Path);
    if (Open->Leased)
        Open->Data = SmbcHeldData(Session, Open->LeaseKey);
    if (!(LeaseState & SMB2_LEASE_WRITE_CACHING))
        return SmbcLocksSend(Open, TimeoutMs);
    return SMBC_STATUS_SUCCESS;
}

/* The open belongs to the present connection when this succeeds. The lock is free while the server is asked. */
NTSTATUS
SmbcOpenRestore(PSMBC_OPEN Open, DWORD TimeoutMs)
{
    ULONGLONG Until = GetTickCount64() + TimeoutMs;
    PSMBC_SESSION Session = Open->Session;
    NTSTATUS Status;

    while (Open->Restoring)
        if (!SmbcRestoredWait(Session, Until))
            return SMBC_STATUS_IO_TIMEOUT;
    if (Open->Closing)
        return SMBC_STATUS_FILE_CLOSED;
    if (Open->Generation == Session->Generation)
        return Session->Connected ? SMBC_STATUS_SUCCESS : SMBC_STATUS_CONNECTION_DISCONNECTED;
    if (!Open->Durable)
        return SMBC_STATUS_CONNECTION_DISCONNECTED;
    Open->Restoring = TRUE;
    Status = SmbcLinkConnect(Session, NULL, TimeoutMs);
    if (Status == SMBC_STATUS_SUCCESS)
        Status = SmbcOpenClaim(Open, TimeoutMs);
    Open->Restoring = FALSE;
    WakeAllConditionVariable(&Session->Restored);
    return Status;
}

/* no other thread asks the server for the file when this returns */
VOID
SmbcOpenSettle(PSMBC_OPEN Open)
{
    while (Open->Restoring)
        SmbcRestoredWait(Open->Session, MAXULONGLONG);
}

/* a command that was on its way when the connection was lost, and that does no harm twice */
BOOL
SmbcOpenAgain(PSMBC_OPEN Open, NTSTATUS Status, PBOOL Retried)
{
    if (Status != (NTSTATUS)SMBC_STATUS_CONNECTION_DISCONNECTED || *Retried || !Open->Durable || Open->Closing)
        return FALSE;
    *Retried = TRUE;
    return TRUE;
}

/* ---- the files that nobody uses here any more: the server is told so on the next connection ---- */

static VOID
SmbcLostPush(PSMBC_SESSION Session, PSMBC_HELD Lost)
{
    assert(Lost->Durable);
    SmbcDataDrop(&Lost->Data);
    Lost->Next = Session->Lost;
    Session->Lost = Lost;
}

/* the connection is lost */
VOID
SmbcLostKeep(PSMBC_SESSION Session)
{
    PSMBC_HELD Held = Session->Held, Next;

    SmbcOpensGiveUp(Session);
    Session->Held = NULL;
    Session->HeldCount = 0;
    for (; Held != NULL; Held = Next)
    {
        Next = Held->Next;
        Held->Until = GetTickCount64() + SMBC_KEPT_MS;
        if (Held->Durable)
            SmbcLostPush(Session, Held);
        else
            SmbcHeldRelease(Held);
    }
}

VOID
SmbcLostForget(PSMBC_SESSION Session)
{
    PSMBC_HELD Lost;

    while ((Lost = Session->Lost) != NULL)
    {
        Session->Lost = Lost->Next;
        SmbcHeldRelease(Lost);
    }
}

static VOID
SmbcLostClose(PSMBC_SESSION Session, PSMBC_HELD Lost, DWORD TimeoutMs)
{
    NTSTATUS Status = SMBC_STATUS_SUCCESS;
    PSMBC_HELD *Link = &Session->Lost;
    SMB2_CREATE_RESULT Facts;
    SMBC_CLAIM Claim;
    ULONG LeaseState;
    UINT32 TreeId;
    BOOL Refused;

    assert(!Session->LostBusy);
    while (*Link != Lost)
    {
        assert(*Link != NULL);
        Link = &(*Link)->Next;
    }
    *Link = Lost->Next;
    if (GetTickCount64() < Lost->Until)
    {
        Session->LostBusy = TRUE;
        memcpy(Claim.FileId, Lost->FileId, sizeof(Claim.FileId));
        memcpy(Claim.CreateGuid, Lost->CreateGuid, sizeof(Claim.CreateGuid));
        memcpy(Claim.LeaseKey, Lost->LeaseKey, sizeof(Claim.LeaseKey));
        Status = SmbcClaimFile(Session, Lost->Share, Lost->Path, &Lost->Params, &Claim, TimeoutMs, &Facts, &TreeId,
                               &LeaseState, &Refused);
        if (Status == SMBC_STATUS_SUCCESS)
            SmbcCloseFile(Session, TreeId, Facts.FileId, TimeoutMs);
        Session->LostBusy = FALSE;
        WakeAllConditionVariable(&Session->Restored);
    }
    if (Status == (NTSTATUS)SMBC_STATUS_CONNECTION_DISCONNECTED)
        SmbcLostPush(Session, Lost);
    else
        SmbcHeldRelease(Lost);
}

/* the caller closes a file that the server still has from the lost connection */
VOID
SmbcLostAdd(PSMBC_OPEN Open, DWORD TimeoutMs)
{
    PSMBC_SESSION Session = Open->Session;
    PSMBC_HELD Lost = calloc(1, sizeof(*Lost));

    assert(Open->Closing && Open->Durable && Open->Generation != Session->Generation);
    if (Lost == NULL)
        return;
    Lost->Path = _strdup(Open->Path);
    Lost->Share = _wcsdup(Open->Share);
    if (Lost->Path == NULL || Lost->Share == NULL)
    {
        SmbcHeldRelease(Lost);
        return;
    }
    memcpy(Lost->FileId, Open->FileId, sizeof(Lost->FileId));
    memcpy(Lost->LeaseKey, Open->LeaseKey, sizeof(Lost->LeaseKey));
    memcpy(Lost->CreateGuid, Open->CreateGuid, sizeof(Lost->CreateGuid));
    Lost->Params = Open->Params;
    Lost->Durable = TRUE;
    Lost->Until = Session->LostAt + SMBC_KEPT_MS;
    SmbcLostPush(Session, Lost);
    if (Session->Connected)
        SmbcLostYield(Session, Open->Share, Open->Path, TimeoutMs);
    else
        SmbcRestoreLater(Session);
}

/* the caller is about to open or change Path: what the server kept of it for nobody must not stand in the way */
VOID
SmbcLostYield(PSMBC_SESSION Session, PCWSTR Share, PCSTR Path, DWORD TimeoutMs)
{
    ULONGLONG Until = GetTickCount64() + TimeoutMs;
    PSMBC_HELD Lost;

    while (Session->Connected)
    {
        if (Session->LostBusy)
        {
            if (!SmbcRestoredWait(Session, Until))
                return;
            continue;
        }
        for (Lost = Session->Lost; Lost != NULL; Lost = Lost->Next)
            if (_wcsicmp(Lost->Share, Share) == 0 && SmbcPathBelow(Lost->Path, Path))
                break;
        if (Lost == NULL)
            return;
        SmbcLostClose(Session, Lost, TimeoutMs);
    }
}

/* ---- the server keeps the files for a minute, and their users may not come before it is over ---- */

static DWORD WINAPI
SmbcRestoreThread(PVOID Context)
{
    PSMBC_SESSION Session = Context;
    BOOL More = TRUE;
    PSMBC_OPEN Open;
    NTSTATUS Status;

    EnterCriticalSection(&Session->Lock);
    while (More && !SmbcLinkStopping())
    {
        Open = SmbcOpensStale(Session);
        if (Open == NULL && Session->Lost == NULL)
            break;
        Status = SmbcLinkConnect(Session, NULL, SMB2_RDR_COMMAND_BUDGET_MS);
        if (Status == SMBC_STATUS_SUCCESS)
        {
            if (Open != NULL)
                Status = SmbcOpenRestore(Open, SMB2_RDR_COMMAND_BUDGET_MS);
            else if (Session->LostBusy)
                SmbcRestoredWait(Session, GetTickCount64() + SMBC_RETRY_MS);
            else
                SmbcLostClose(Session, Session->Lost, SMB2_RDR_COMMAND_BUDGET_MS);
        }
        /* a file that the server refused is not asked for again, and the others are */
        if (Status != SMBC_STATUS_SUCCESS && (Open == NULL || Open->Durable))
        {
            More = SmbcLinkUnreachable(Status) && GetTickCount64() - Session->LostAt < SMBC_KEPT_MS;
            if (More)
                SmbcRestoredWait(Session, GetTickCount64() + SMBC_RETRY_MS);
        }
        if (Open != NULL)
            SmbcOpenRelease(Open);
    }
    Session->Restorer = FALSE;
    LeaveCriticalSection(&Session->Lock);
    SmbcSessionRelease(Session);
    SmbcWorkerLeave();
    return 0;
}

VOID
SmbcRestoreLater(PSMBC_SESSION Session)
{
    PSMBC_OPEN Open;
    HANDLE Thread;

    if (Session->Restorer || SmbcLinkStopping())
        return;
    Open = SmbcOpensStale(Session);
    if (Open == NULL && Session->Lost == NULL)
        return;
    if (Open != NULL)
        SmbcOpenRelease(Open);
    Session->Restorer = TRUE;
    SmbcSessionReference(Session);
    SmbcWorkerEnter();
    Thread = CreateThread(NULL, 0, SmbcRestoreThread, Session, 0, NULL);
    if (Thread != NULL)
    {
        CloseHandle(Thread);
        return;
    }
    Session->Restorer = FALSE;
    SmbcWorkerLeave();
    SmbcSessionRelease(Session);
}
