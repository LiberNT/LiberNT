/*
 * PROJECT:     LiberNT SMB client engine
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Files that their owner closed and the server keeps open under a lease, for the next open of them
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */
#include <winsock2.h>
#include <windows.h>
#include <winternl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <assert.h>

#undef FILE_DEVICE_CD_ROM
#undef FILE_DEVICE_DISK

#include <smb2/smb2.h>
#include <smb2/libsmb2.h>
#include <smb2/libsmb2-raw.h>
#include <smb2/smb2-errors.h>

#include "smbc.h"
#include "pipeline.h"
#include "cache.h"

/* MS-SMB2 2.2.23.2 */
#define SMB2_NOTIFY_BREAK_LEASE_FLAG_ACK_REQUIRED 0x01

#define SMBC_READ_ACCESS (FILE_READ_DATA | FILE_READ_EA | FILE_READ_ATTRIBUTES | FILE_EXECUTE | READ_CONTROL | SYNCHRONIZE)

/* what an option changes for a file that exists and is read: nothing */
#define SMBC_PLAIN_OPTIONS (FILE_SEQUENTIAL_ONLY | FILE_NO_INTERMEDIATE_BUFFERING | FILE_SYNCHRONOUS_IO_ALERT | \
                            FILE_SYNCHRONOUS_IO_NONALERT | FILE_NON_DIRECTORY_FILE | FILE_COMPLETE_IF_OPLOCKED | \
                            FILE_RANDOM_ACCESS | FILE_OPEN_REPARSE_POINT | FILE_WRITE_THROUGH)

static BOOL
SmbcSamePath(PCSTR First, PCSTR Second, size_t Length)
{
    return _strnicmp(First, Second, Length) == 0;
}

static ACCESS_MASK
SmbcSpecificAccess(ACCESS_MASK Access)
{
    if (Access & GENERIC_READ)
        Access |= FILE_GENERIC_READ;
    if (Access & GENERIC_EXECUTE)
        Access |= FILE_GENERIC_EXECUTE;
    return Access & ~(GENERIC_READ | GENERIC_EXECUTE);
}

BOOL
SmbcOnlyReads(const SMB2_CREATE_PARAMS *Params)
{
    return (SmbcSpecificAccess(Params->DesiredAccess) & ~SMBC_READ_ACCESS) == 0 &&
           (Params->CreateDisposition == FILE_OPEN || Params->CreateDisposition == FILE_OPEN_IF) &&
           (Params->CreateOptions & ~(SMBC_PLAIN_OPTIONS | FILE_OPEN_FOR_BACKUP_INTENT)) == 0;
}

/* an open that can change the file, or for a folder what is below it */
BOOL
SmbcMayChange(const SMB2_CREATE_PARAMS *Params)
{
    return (SmbcSpecificAccess(Params->DesiredAccess) & ~SMBC_READ_ACCESS) != 0 ||
           (Params->CreateDisposition != FILE_OPEN && Params->CreateDisposition != FILE_OPEN_IF) ||
           (Params->CreateOptions & FILE_DELETE_ON_CLOSE) != 0;
}

/* Path is Above, or below it */
BOOL
SmbcPathBelow(PCSTR Path, PCSTR Above)
{
    size_t Length = strlen(Above);

    return Length == 0 || (_strnicmp(Path, Above, Length) == 0 && (Path[Length] == 0 || Path[Length] == '\\'));
}

static uint64_t
SmbcHash(uint64_t Hash, const void *Data, size_t Length)
{
    const UCHAR *Bytes = Data;
    size_t i;

    for (i = 0; i < Length; i++)
        Hash = (Hash ^ (Bytes[i] >= 'A' && Bytes[i] <= 'Z' ? Bytes[i] | 0x20 : Bytes[i])) * 0x100000001B3ull;
    return Hash;
}

BOOL
SmbcSameFile(PCWSTR FirstShare, PCSTR FirstPath, PCWSTR SecondShare, PCSTR SecondPath)
{
    size_t Length = strlen(FirstPath);

    return Length == strlen(SecondPath) && SmbcSamePath(FirstPath, SecondPath, Length) &&
           _wcsicmp(FirstShare, SecondShare) == 0;
}

/* Every open of a file on this connection names the same key, or its leases would break each other. FALSE: the file is not
 * open here with a lease. */
BOOL
SmbcLeaseKey(PSMBC_SESSION Session, PCWSTR Share, PCSTR Path, PUCHAR Key)
{
    PSMBC_LEASING Leasing;
    PSMBC_HELD Held;

    for (Leasing = Session->Leasings; Leasing != NULL; Leasing = Leasing->Next)
        if (Leasing->Asked && SmbcSameFile(Leasing->Share, Leasing->Path, Share, Path))
        {
            memcpy(Key, Leasing->Key, sizeof(Leasing->Key));
            return TRUE;
        }
    for (Held = Session->Held; Held != NULL; Held = Held->Next)
        if (SmbcSameFile(Held->Share, Held->Path, Share, Path))
        {
            memcpy(Key, Held->LeaseKey, sizeof(Held->LeaseKey));
            return TRUE;
        }
    return SmbcOpensLeaseKey(Session, Share, Path, Key);
}

/* A file that is not open here gets a key that was never used (MS-SMB2 3.2.4.3): a Windows server that is not done with the
 * last lease of a key can answer that the file does not exist. */
VOID
SmbcLeaseNew(PSMBC_SESSION Session, PCWSTR Share, PCSTR Path, PUCHAR Key)
{
    uint64_t Halves[2] = { 0xCBF29CE484222325ull, 0x84222325CBF29CE4ull };
    ULONG i;

    for (i = 0; i < ARRAYSIZE(Halves); i++)
    {
        Halves[i] = SmbcHash(Halves[i], &Session->Id, sizeof(Session->Id));
        Halves[i] = SmbcHash(Halves[i], Share, (wcslen(Share) + 1) * sizeof(WCHAR));
        Halves[i] = SmbcHash(Halves[i], Path, strlen(Path));
    }
    Halves[1] += Session->LeaseNumber++;
    memcpy(Key, Halves, sizeof(Halves));
}

/* the server has not answered the CLOSE of the file yet: a new key would break the lease that ends */
BOOL
SmbcLeaseEnds(PSMBC_SESSION Session, PCWSTR Share, PCSTR Path)
{
    PSMBC_ENDING Ending;
    PSMBC_HELD Held;

    for (Held = Session->Closing; Held != NULL; Held = Held->Next)
        if (SmbcSameFile(Held->Share, Held->Path, Share, Path))
            return TRUE;
    for (Ending = Session->Endings; Ending != NULL; Ending = Ending->Next)
        if (SmbcSameFile(Ending->Open->Share, Ending->Open->Path, Share, Path))
            return TRUE;
    return FALSE;
}

/* the data of a file is used through it */
static BOOL
SmbcUsesData(const SMB2_CREATE_PARAMS *Params)
{
    return (SmbcSpecificAccess(Params->DesiredAccess) &
            (FILE_READ_DATA | FILE_WRITE_DATA | FILE_APPEND_DATA | FILE_EXECUTE | GENERIC_WRITE | GENERIC_ALL)) != 0 &&
           (Params->CreateOptions & (FILE_DIRECTORY_FILE | FILE_DELETE_ON_CLOSE)) == 0;
}

/* without a lease on its handle a server keeps no file for a client that lost its connection (MS-SMB2 3.3.5.9.6) */
BOOL
SmbcLeaseWanted(PSMBC_SESSION Session, const SMB2_CREATE_PARAMS *Params, PCSTR Path)
{
    return Path[0] != 0 && (SmbcOnlyReads(Params) || SmbcUsesData(Params)) &&
           smb2_get_dialect(Session->Ctx) >= SMB2_VERSION_0210;
}

/* the data of a context of the reply (MS-SMB2 2.2.14.2), or NULL */
static const UCHAR *
SmbcReplyContext(const struct smb2_create_reply *Reply, const char *Tag, ULONG Length)
{
    const UCHAR *Context = Reply->create_context;
    ULONG Left = Reply->create_context_length, Next;

    while (Context != NULL && Left >= 16)
    {
        USHORT Name = *(const USHORT UNALIGNED *)(Context + 4), NameLength = *(const USHORT UNALIGNED *)(Context + 6);
        USHORT Data = *(const USHORT UNALIGNED *)(Context + 10);
        ULONG DataLength = *(const ULONG UNALIGNED *)(Context + 12);

        if (NameLength == 4 && Name <= Left - 4 && memcmp(Context + Name, Tag, 4) == 0 && Data <= Left &&
            DataLength >= Length && DataLength <= Left - Data)
            return Context + Data;
        Next = *(const ULONG UNALIGNED *)Context;
        if (Next < 16 || Next > Left)
            break;
        Context += Next;
        Left -= Next;
    }
    return NULL;
}

/* the state of the lease in the contexts of the reply (MS-SMB2 2.2.14.2.10), or none */
ULONG
SmbcLeaseGranted(const struct smb2_create_reply *Reply, const UCHAR *Key)
{
    const UCHAR *Lease = Reply->oplock_level == SMB2_OPLOCK_LEVEL_LEASE ? SmbcReplyContext(Reply, "RqLs", 32) : NULL;

    return Lease != NULL && memcmp(Lease, Key, SMB2_LEASE_KEY_SIZE) == 0 ? *(const ULONG UNALIGNED *)(Lease + 16) :
                                                                          SMB2_LEASE_NONE;
}

BOOL
SmbcDurableGranted(const struct smb2_create_reply *Reply)
{
    return SmbcReplyContext(Reply, "DH2Q", 8) != NULL || SmbcReplyContext(Reply, "DHnQ", 8) != NULL;
}

/* The answer to a lease break. A server may work on it before it has worked on a CLOSE that was sent earlier, and then
 * the file is still open for whoever waits for it: the answer is sent when the last CLOSE was answered. */
typedef struct _SMBC_YIELD {
    ULONG Closes;
    BOOL Send;
    UINT32 TreeId;
    struct smb2_lease_break_acknowledgement Answer;
} SMBC_YIELD, *PSMBC_YIELD;

static VOID
SmbcYieldClosed(PSMBC_SESSION Session, PSMBC_YIELD Yield)
{
    assert(Yield->Closes != 0);
    if (--Yield->Closes != 0)
        return;
    if (Yield->Send && Session->Connected)
        SmbcLeaseAnswer(Session, Yield->TreeId, &Yield->Answer);
    free(Yield);
}

VOID
SmbcHeldRelease(PSMBC_HELD Held)
{
    assert(Held->Yield == NULL);
    SmbcDataDrop(&Held->Data);
    free(Held->Path);
    free(Held->Share);
    free(Held);
}

/* without an answer the server may still have the file */
static VOID
SmbcHeldAnswered(struct smb2_context *Ctx, int Status, void *Data, void *Context)
{
    PSMBC_HELD Held = Context, *Link = &Held->Session->Closing;
    PSMBC_YIELD Yield = Held->Yield;

    UNREFERENCED_PARAMETER(Ctx);
    UNREFERENCED_PARAMETER(Data);
    while (*Link != Held)
    {
        assert(*Link != NULL);
        Link = &(*Link)->Next;
    }
    *Link = Held->Next;
    WakeAllConditionVariable(&Held->Session->Restored);
    Held->Yield = NULL;
    if (Yield != NULL)
        SmbcYieldClosed(Held->Session, Yield);
    if (Status == (int)SMB2_STATUS_SHUTDOWN && Held->Durable)
        SmbcLostPush(Held->Session, Held);
    else
        SmbcHeldRelease(Held);
}

static VOID
SmbcHeldUnlink(PSMBC_SESSION Session, PSMBC_HELD Held)
{
    PSMBC_HELD *Link = &Session->Held;

    while (*Link != Held)
    {
        assert(*Link != NULL);
        Link = &(*Link)->Next;
    }
    *Link = Held->Next;
    assert(Session->HeldCount != 0);
    Session->HeldCount--;
}

static VOID
SmbcHeldFree(PSMBC_SESSION Session, PSMBC_HELD Held)
{
    SmbcHeldUnlink(Session, Held);
    SmbcHeldRelease(Held);
}

/* A server may work on what comes next before it has worked on this: who needs the file closed waits (SmbcHeldWait) */
static VOID
SmbcHeldClose(PSMBC_SESSION Session, PSMBC_HELD Held)
{
    struct smb2_close_request Request;
    struct smb2_pdu *Pdu;

    SmbcHeldUnlink(Session, Held);
    SmbcDataDrop(&Held->Data);
    if (Session->Connected && smb2_select_tree_id(Session->Ctx, Held->TreeId) == 0)
    {
        RtlZeroMemory(&Request, sizeof(Request));
        memcpy(Request.file_id, Held->FileId, sizeof(Request.file_id));
        Held->Session = Session;
        Pdu = smb2_cmd_close_async(Session->Ctx, &Request, SmbcHeldAnswered, Held);
        if (Pdu != NULL)
        {
            Held->Next = Session->Closing;
            Session->Closing = Held;
            smb2_queue_pdu(Session->Ctx, Pdu);
            return;
        }
    }
    if (Held->Yield != NULL)
    {
        SmbcYieldClosed(Session, Held->Yield);
        Held->Yield = NULL;
    }
    SmbcHeldRelease(Held);
}

BOOL
SmbcHeldKeep(PSMBC_OPEN Open)
{
    PSMBC_SESSION Session = Open->Session;
    PSMBC_HELD Held, Oldest;

    if (!Open->Leased || Open->Changed || Open->Locked || Open->IsDirectory || !SmbcOnlyReads(&Open->Params) ||
        Open->Generation != Session->Generation || !Session->Connected ||
        (Open->Create.FileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)) ||
        SmbcOpensMayChange(Session, Open->Share, Open->Path))
        return FALSE;
    Held = calloc(1, sizeof(*Held));
    if (Held == NULL)
        return FALSE;
    Held->Path = _strdup(Open->Path);
    Held->Share = _wcsdup(Open->Share);
    if (Held->Path == NULL || Held->Share == NULL)
    {
        free(Held->Path);
        free(Held->Share);
        free(Held);
        return FALSE;
    }
    Held->TreeId = Open->TreeId;
    memcpy(Held->FileId, Open->FileId, sizeof(Held->FileId));
    memcpy(Held->LeaseKey, Open->LeaseKey, sizeof(Held->LeaseKey));
    Held->Params = Open->Params;
    Held->Durable = Open->Durable;
    Held->Alone = Open->Alone;
    memcpy(Held->CreateGuid, Open->CreateGuid, sizeof(Held->CreateGuid));
    Held->Create = Open->Create;
    Held->Data = Open->Data;
    Open->Data = NULL;
    Held->CreatedAt = Open->CreatedAt;
    Held->Until = GetTickCount64() + SMBC_HELD_MS;
    Held->Next = Session->Held;
    Session->Held = Held;
    if (++Session->HeldCount > SMBC_HELD_MAX)
    {
        for (Oldest = Held; Oldest->Next != NULL; Oldest = Oldest->Next)
            ;
        SmbcHeldClose(Session, Oldest);
        SmbcConnectionFlush(Session);
    }
    return TRUE;
}

/* a file the server still holds open the way the caller wants it opened */
BOOL
SmbcHeldTake(PSMBC_SESSION Session, PCWSTR Share, PCSTR Path, const SMB2_CREATE_PARAMS *Params, PSMBC_HELD Taken)
{
    ACCESS_MASK Wanted = SmbcSpecificAccess(Params->DesiredAccess);
    PSMBC_HELD Held;

    if (!SmbcOnlyReads(Params) || !SmbcServerHeard(Session))
        return FALSE;
    for (Held = Session->Held; Held != NULL; Held = Held->Next)
        if (GetTickCount64() < Held->Until && (Wanted & ~SmbcSpecificAccess(Held->Params.DesiredAccess)) == 0 &&
            Held->Params.ShareAccess == Params->ShareAccess &&
            (Held->Params.CreateOptions & ~Params->CreateOptions & FILE_OPEN_FOR_BACKUP_INTENT) == 0 &&
            strlen(Held->Path) == strlen(Path) && SmbcSamePath(Held->Path, Path, strlen(Path)) &&
            _wcsicmp(Held->Share, Share) == 0)
        {
            *Taken = *Held;
            Taken->Next = NULL;
            Taken->Path = NULL;
            Taken->Share = NULL;
            Held->Data = NULL;
            SmbcHeldFree(Session, Held);
            return TRUE;
        }
    return FALSE;
}

static BOOL
SmbcSharingAllows(ACCESS_MASK Access, ULONG Share)
{
    return !((Access & (FILE_READ_DATA | FILE_EXECUTE)) && !(Share & FILE_SHARE_READ)) &&
           !((Access & (FILE_WRITE_DATA | FILE_APPEND_DATA)) && !(Share & FILE_SHARE_WRITE)) &&
           !((Access & DELETE) && !(Share & FILE_SHARE_DELETE));
}

static BOOL
SmbcHeldHinders(const SMBC_HELD *Held, PCWSTR Share, PCSTR Path, const SMB2_CREATE_PARAMS *Params)
{
    return _wcsicmp(Held->Share, Share) == 0 && SmbcPathBelow(Held->Path, Path) &&
           (SmbcMayChange(Params) ||
            (strlen(Held->Path) == strlen(Path) &&
             (!SmbcSharingAllows(SmbcSpecificAccess(Params->DesiredAccess), Held->Params.ShareAccess) ||
              !SmbcSharingAllows(SmbcSpecificAccess(Held->Params.DesiredAccess), Params->ShareAccess))));
}

/* The caller is about to open Path on the server: a file that nobody has open here must not stand in its way. An open
 * that can change a folder may move or delete everything below it. */
VOID
SmbcHeldYield(PSMBC_SESSION Session, PCWSTR Share, PCSTR Path, const SMB2_CREATE_PARAMS *Params)
{
    PSMBC_HELD Held, Next;

    if (SmbcMayChange(Params))
        SmbcOpensChange(Session, Share, Path);
    for (Held = Session->Held; Held != NULL; Held = Next)
    {
        Next = Held->Next;
        if (SmbcHeldHinders(Held, Share, Path, Params))
            SmbcHeldClose(Session, Held);
    }
}

/* the server still has a file open that nobody has open here */
BOOL
SmbcHeldInTheWay(PSMBC_SESSION Session, PCWSTR Share, PCSTR Path, const SMB2_CREATE_PARAMS *Params)
{
    PSMBC_HELD Held;

    for (Held = Session->Closing; Held != NULL; Held = Held->Next)
        if (SmbcHeldHinders(Held, Share, Path, Params))
            return TRUE;
    return FALSE;
}

/* Waits for an answer with the lock free: the caller looks at everything anew. FALSE: the time is over. */
BOOL
SmbcHeldWait(PSMBC_SESSION Session, ULONGLONG Until)
{
    SmbcConnectionFlush(Session);
    return (Session->Closing == NULL && Session->Endings == NULL) || SmbcRestoredWait(Session, Until);
}

BOOL
SmbcServerHeard(PSMBC_SESSION Session)
{
    return GetTickCount64() - Session->HeardAt < SMBC_TRUST_MS;
}

/* the data of a file that is about to be used under the lease of LeaseKey, with a reference; it may be empty */
PSMBC_DATA
SmbcHeldData(PSMBC_SESSION Session, const UCHAR *LeaseKey)
{
    PSMBC_DATA Data = SmbcOpensData(Session, LeaseKey);
    PSMBC_HELD Held;

    for (Held = Session->Held; Held != NULL && Data == NULL; Held = Held->Next)
        if (Held->Data != NULL && memcmp(Held->LeaseKey, LeaseKey, sizeof(Held->LeaseKey)) == 0)
            Data = SmbcDataReference(Held->Data);
    return Data != NULL ? Data : SmbcDataCreate(Session);
}

VOID
SmbcHeldExpire(PSMBC_SESSION Session)
{
    PSMBC_HELD Held, Next;
    BOOL Closed = FALSE;

    for (Held = Session->Held; Held != NULL; Held = Next)
    {
        Next = Held->Next;
        if (GetTickCount64() >= Held->Until)
        {
            SmbcHeldClose(Session, Held);
            Closed = TRUE;
        }
    }
    if (Closed)
        SmbcConnectionFlush(Session);
}

VOID
SmbcHeldCloseAll(PSMBC_SESSION Session)
{
    while (Session->Held != NULL)
        SmbcHeldClose(Session, Session->Held);
}

/* the server closed them itself: with the connection (no TreeId), or with the share */
VOID
SmbcHeldForget(PSMBC_SESSION Session, const UINT32 *TreeId)
{
    PSMBC_HELD Held, Next;

    for (Held = Session->Held; Held != NULL; Held = Next)
    {
        Next = Held->Next;
        if (TreeId == NULL || Held->TreeId == *TreeId)
            SmbcHeldFree(Session, Held);
    }
    assert(TreeId != NULL || Session->HeldCount == 0);
}

/* Somebody else wants the file: what nobody uses here is closed, and only then the server gets its answer. The reader
 * thread calls this with the session's lock held. */
VOID
SmbcLeaseBroken(struct smb2_context *Ctx, int Status, struct smb2_oplock_or_lease_break_reply *Break,
                uint8_t *Level, uint32_t *State)
{
    PSMBC_SESSION Session = smb2_get_opaque(Ctx);
    struct smb2_lease_break_acknowledgement Answer;
    PSMBC_HELD Held, Next;
    PSMBC_LEASING Leasing;
    PSMBC_YIELD Yield;
    PSMBC_OPEN Alone;
    UINT32 TreeId = 0;
    BOOL Wait, Reads;
    ULONG New;

    *Level = SMB2_OPLOCK_LEVEL_NONE;
    *State = SMB2_LEASE_STATE_NO_AUTO_ACK;
    if (Status != SMBC_STATUS_SUCCESS || Break == NULL || Break->break_type != SMB2_BREAK_TYPE_LEASE_NOTIFICATION ||
        Session == NULL)
        return;
    New = Break->lock.lease.new_lease_state;
    /* the other one reads: what is known here stays true, and what is open may stay open */
    Reads = (New & (SMB2_LEASE_READ_CACHING | SMB2_LEASE_HANDLE_CACHING)) ==
            (SMB2_LEASE_READ_CACHING | SMB2_LEASE_HANDLE_CACHING);
    /* the reference of this function keeps it until all is known; without memory the answer is just sent */
    Yield = Reads ? NULL : calloc(1, sizeof(*Yield));
    if (Yield != NULL)
        Yield->Closes = 1;
    for (Held = Session->Held; Held != NULL; Held = Next)
    {
        Next = Held->Next;
        if (memcmp(Held->LeaseKey, Break->lock.lease.lease_key, sizeof(Held->LeaseKey)) == 0)
        {
            TreeId = Held->TreeId;
            Held->Alone = FALSE;
            if (!Reads)
            {
                if (Yield != NULL)
                {
                    Held->Yield = Yield;
                    Yield->Closes++;
                }
                SmbcHeldClose(Session, Held);
            }
        }
    }
    for (Leasing = Session->Leasings; Leasing != NULL; Leasing = Leasing->Next)
        if (memcmp(Leasing->Key, Break->lock.lease.lease_key, sizeof(Leasing->Key)) == 0)
            Leasing->State = Reads ? Leasing->State & New : SMB2_LEASE_NONE;
    SmbcOpensUnlease(Session, Break->lock.lease.lease_key, New, &TreeId);
    Wait = (Break->lock.lease.flags & SMB2_NOTIFY_BREAK_LEASE_FLAG_ACK_REQUIRED) != 0;
    RtlZeroMemory(&Answer, sizeof(Answer));
    memcpy(Answer.lease_key, Break->lock.lease.lease_key, sizeof(Answer.lease_key));
    Answer.lease_state = New;
    Alone = SmbcOpensAlone(Session, Break->lock.lease.lease_key, NULL, NULL);
    if (Alone != NULL)
    {
        /* the server hears of the locks first */
        if (SmbcLocksBreak(Alone, Wait ? &Answer : NULL))
            Wait = FALSE;
        SmbcOpenRelease(Alone);
    }
    if (Yield != NULL)
    {
        Yield->TreeId = TreeId;
        Yield->Answer = Answer;
        Yield->Send = Wait;
        SmbcYieldClosed(Session, Yield);
    }
    else if (Wait)
        SmbcLeaseAnswer(Session, TreeId, &Answer);
}
