/*
 * PROJECT:     LiberNT SMB client engine
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The tables of the sessions and the opens
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */
#include <winsock2.h>
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <assert.h>

#undef FILE_DEVICE_CD_ROM
#undef FILE_DEVICE_DISK

#include <stdint.h>
#include <smb2/smb2.h>

#include "smbc.h"
#include "pipeline.h"
#include "cache.h"
#include "mrxsmb_write.h"

#define SMBC_OPEN_BUCKETS 256

static CRITICAL_SECTION g_TablesLock;
static LIST_ENTRY g_Sessions;
static LIST_ENTRY g_Opens[SMBC_OPEN_BUCKETS];
static ULONG g_SessionCount;
static ULONGLONG g_NextId = 1;

static VOID
SmbcListInsert(PLIST_ENTRY Head, PLIST_ENTRY Entry)
{
    Entry->Flink = Head;
    Entry->Blink = Head->Blink;
    Head->Blink->Flink = Entry;
    Head->Blink = Entry;
}

static VOID
SmbcListRemove(PLIST_ENTRY Entry)
{
    assert(Entry->Flink->Blink == Entry && Entry->Blink->Flink == Entry);
    Entry->Flink->Blink = Entry->Blink;
    Entry->Blink->Flink = Entry->Flink;
    Entry->Flink = Entry->Blink = NULL;
}

VOID
SmbcTablesStart(VOID)
{
    ULONG i;

    InitializeCriticalSection(&g_TablesLock);
    g_Sessions.Flink = g_Sessions.Blink = &g_Sessions;
    for (i = 0; i < SMBC_OPEN_BUCKETS; i++)
        g_Opens[i].Flink = g_Opens[i].Blink = &g_Opens[i];
    g_SessionCount = 0;
}

VOID
SmbcSessionReference(PSMBC_SESSION Session)
{
    LONG References = InterlockedIncrement(&Session->References);

    assert(References > 1);
    UNREFERENCED_PARAMETER(References);
}

VOID
SmbcSessionRelease(PSMBC_SESSION Session)
{
    LONG References = InterlockedDecrement(&Session->References);
    PSMBC_USED Used;

    assert(References >= 0);
    if (References != 0)
        return;
    assert(Session->ReadAheads.Flink == &Session->ReadAheads);
    assert(!Session->Listed);
    assert(Session->Ctx == NULL);
    assert(Session->Held == NULL && Session->HeldCount == 0 && Session->Closing == NULL && Session->Names == NULL);
    assert(Session->Leasings == NULL && Session->Endings == NULL);
    assert(!Session->Restorer && !Session->LostBusy);
    SmbcLostForget(Session);
    SmbcConnectionForget(Session);
    assert(Session->DataBytes == 0 && Session->DataRecent.Flink == &Session->DataRecent);
    assert(Session->OpenCount == 0);
    DeleteCriticalSection(&Session->Lock);
    free(Session->Trees);
    while ((Used = Session->UsedShares) != NULL)
    {
        Session->UsedShares = Used->Next;
        free(Used);
    }
    SecureZeroMemory(&Session->Cred, sizeof(Session->Cred));
    SecureZeroMemory(&Session->Refused, sizeof(Session->Refused));
    SecureZeroMemory(&Session->Lent, sizeof(Session->Lent));
    free(Session);
}

/* a session that no request finds; the caller releases it */
PSMBC_SESSION
SmbcSessionCreate(PCWSTR Server, const LUID *LogonId)
{
    PSMBC_SESSION Session;

    if (wcslen(Server) > SMBC_MAX_NAME || (Session = calloc(1, sizeof(*Session))) == NULL)
        return NULL;
    InitializeCriticalSection(&Session->Lock);
    InitializeConditionVariable(&Session->Restored);
    wcscpy(Session->Server, Server);
    Session->LogonId = *LogonId;
    Session->Wake = INVALID_SOCKET;
    Session->Old = INVALID_SOCKET;
    Session->ReadAheads.Flink = Session->ReadAheads.Blink = &Session->ReadAheads;
    Session->DataRecent.Flink = Session->DataRecent.Blink = &Session->DataRecent;
    Session->References = 1;
    return Session;
}

PSMBC_SESSION
SmbcSessionAcquire(PCWSTR Server, const LUID *LogonId)
{
    PSMBC_SESSION Session = NULL;
    PLIST_ENTRY Entry;

    EnterCriticalSection(&g_TablesLock);
    for (Entry = g_Sessions.Flink; Entry != &g_Sessions; Entry = Entry->Flink)
    {
        PSMBC_SESSION Found = CONTAINING_RECORD(Entry, SMBC_SESSION, Link);

        if (Found->LogonId.LowPart == LogonId->LowPart && Found->LogonId.HighPart == LogonId->HighPart &&
            _wcsicmp(Found->Server, Server) == 0)
        {
            Session = Found;
            SmbcSessionReference(Session);
            break;
        }
    }
    if (Session == NULL && (Session = SmbcSessionCreate(Server, LogonId)) != NULL)
    {
        Session->Id = g_NextId++;
        Session->References = 2;
        Session->Listed = TRUE;
        SmbcListInsert(&g_Sessions, &Session->Link);
        g_SessionCount++;
    }
    LeaveCriticalSection(&g_TablesLock);
    return Session;
}

/* the caller has a reference: the session is not found any more, unless somebody else has one too */
VOID
SmbcSessionUnlist(PSMBC_SESSION Session)
{
    BOOL Unlisted = FALSE;

    EnterCriticalSection(&g_TablesLock);
    if (Session->Listed && Session->References == 2)
    {
        SmbcListRemove(&Session->Link);
        Session->Listed = FALSE;
        assert(g_SessionCount != 0);
        g_SessionCount--;
        Unlisted = TRUE;
    }
    LeaveCriticalSection(&g_TablesLock);
    if (Unlisted)
        SmbcSessionRelease(Session);
}

/* whether the logon has a connection to the server of \\server\share now */
BOOL
SmbcSessionIsConnected(PCWSTR Remote, const LUID *LogonId)
{
    PLIST_ENTRY Entry;
    BOOL Connected = FALSE;

    EnterCriticalSection(&g_TablesLock);
    for (Entry = g_Sessions.Flink; Entry != &g_Sessions; Entry = Entry->Flink)
    {
        PSMBC_SESSION Session = CONTAINING_RECORD(Entry, SMBC_SESSION, Link);
        size_t Server = wcslen(Session->Server);

        if (Session->LogonId.LowPart == LogonId->LowPart && Session->LogonId.HighPart == LogonId->HighPart &&
            _wcsnicmp(Remote + 2, Session->Server, Server) == 0 && Remote[2 + Server] == L'\\')
        {
            Connected = Session->Connected;
            break;
        }
    }
    LeaveCriticalSection(&g_TablesLock);
    return Connected;
}

/* the account the server knows the user as, while it does */
BOOL
SmbcSessionAccount(PCWSTR Server, const LUID *LogonId, PWSTR Account, ULONG Chars)
{
    char Text[SMBC_CRED_MAX_DOMAIN + SMBC_CRED_MAX_USER + 2] = "";
    PSMBC_SESSION Session = NULL;
    PLIST_ENTRY Entry;

    EnterCriticalSection(&g_TablesLock);
    for (Entry = g_Sessions.Flink; Entry != &g_Sessions && Session == NULL; Entry = Entry->Flink)
    {
        Session = CONTAINING_RECORD(Entry, SMBC_SESSION, Link);
        if (Session->LogonId.LowPart != LogonId->LowPart || Session->LogonId.HighPart != LogonId->HighPart ||
            _wcsicmp(Server, Session->Server) != 0)
            Session = NULL;
        else
            SmbcSessionReference(Session);
    }
    LeaveCriticalSection(&g_TablesLock);
    if (Session == NULL)
        return FALSE;
    EnterCriticalSection(&Session->Lock);
    if (Session->Connected && Session->Guest)
        strcpy(Text, "Guest");
    else if (Session->Connected && Session->HaveCred && Session->Cred.User[0] != 0)
        sprintf(Text, "%s%s%s", Session->Cred.Domain, Session->Cred.Domain[0] != 0 ? "\\" : "", Session->Cred.User);
    LeaveCriticalSection(&Session->Lock);
    SmbcSessionRelease(Session);
    return Text[0] != 0 && MultiByteToWideChar(CP_UTF8, 0, Text, -1, Account, Chars) != 0;
}

BOOL
SmbcSessionTraffic(PCWSTR Server, const LUID *LogonId, ULONGLONG *Received, ULONGLONG *Sent)
{
    PLIST_ENTRY Entry;
    BOOL Found = FALSE;

    EnterCriticalSection(&g_TablesLock);
    for (Entry = g_Sessions.Flink; Entry != &g_Sessions && !Found; Entry = Entry->Flink)
    {
        PSMBC_SESSION Session = CONTAINING_RECORD(Entry, SMBC_SESSION, Link);

        if (Session->LogonId.LowPart != LogonId->LowPart || Session->LogonId.HighPart != LogonId->HighPart ||
            _wcsicmp(Server, Session->Server) != 0)
            continue;
        *Received = (ULONGLONG)InterlockedCompareExchange64(&Session->Received, 0, 0);
        *Sent = (ULONGLONG)InterlockedCompareExchange64(&Session->Sent, 0, 0);
        Found = TRUE;
    }
    LeaveCriticalSection(&g_TablesLock);
    return Found;
}

/* every session, each with a reference the caller releases; the array is the caller's to free */
ULONG
SmbcSessionsSnapshot(PSMBC_SESSION **Sessions)
{
    PLIST_ENTRY Entry;
    ULONG Count = 0;

    EnterCriticalSection(&g_TablesLock);
    *Sessions = g_SessionCount != 0 ? malloc(g_SessionCount * sizeof(**Sessions)) : NULL;
    if (*Sessions != NULL)
        for (Entry = g_Sessions.Flink; Entry != &g_Sessions; Entry = Entry->Flink)
        {
            (*Sessions)[Count] = CONTAINING_RECORD(Entry, SMBC_SESSION, Link);
            SmbcSessionReference((*Sessions)[Count++]);
        }
    LeaveCriticalSection(&g_TablesLock);
    return Count;
}

static BOOL
SmbcShareIsListed(PSMBC_SESSION Session, PCWSTR Share)
{
    PSMBC_USED Used;

    for (Used = Session->UsedShares; Used != NULL && _wcsicmp(Used->Share, Share) != 0; Used = Used->Next)
        ;
    return Used != NULL;
}

VOID
SmbcShareUse(PSMBC_SESSION Session, PCWSTR Share)
{
    PSMBC_USED Used;

    assert(Share[0] != 0);
    EnterCriticalSection(&g_TablesLock);
    if (!SmbcShareIsListed(Session, Share) &&
        (Used = malloc(FIELD_OFFSET(SMBC_USED, Share) + (wcslen(Share) + 1) * sizeof(WCHAR))) != NULL)
    {
        wcscpy(Used->Share, Share);
        Used->Next = Session->UsedShares;
        Session->UsedShares = Used;
    }
    LeaveCriticalSection(&g_TablesLock);
}

BOOL
SmbcShareWasUsed(PSMBC_SESSION Session, PCWSTR Share)
{
    BOOL Used;

    EnterCriticalSection(&g_TablesLock);
    Used = SmbcShareIsListed(Session, Share);
    LeaveCriticalSection(&g_TablesLock);
    return Used;
}

PSMBC_OPEN
SmbcOpenInsert(PSMBC_SESSION Session, const UCHAR *FileId, UINT32 TreeId, const SMB2_CREATE_RESULT *Create,
               BOOL IsDirectory, PCSTR Path, PCWSTR Share, WCHAR Drive)
{
    PSMBC_OPEN Open = calloc(1, sizeof(*Open));

    if (Open == NULL)
        return NULL;
    Open->Path = _strdup(Path);
    Open->Share = _wcsdup(Share);
    if (Open->Path == NULL || Open->Share == NULL)
    {
        free(Open->Path);
        free(Open->Share);
        free(Open);
        return NULL;
    }
    Open->Drive = Drive;
    InitializeConditionVariable(&Open->Landed);
    SmbcSessionReference(Session);
    InterlockedIncrement(&Session->OpenCount);
    Open->Session = Session;
    Open->Generation = Session->Generation;
    Open->TreeId = TreeId;
    memcpy(Open->FileId, FileId, sizeof(Open->FileId));
    Open->Create = *Create;
    Open->CreatedAt = GetTickCount64();
    Open->IsDirectory = IsDirectory;
    Open->References = 2;
    Open->Listed = TRUE;
    EnterCriticalSection(&g_TablesLock);
    Open->Id = g_NextId++;
    SmbcListInsert(&g_Opens[Open->Id % SMBC_OPEN_BUCKETS], &Open->Link);
    LeaveCriticalSection(&g_TablesLock);
    return Open;
}

PSMBC_OPEN
SmbcOpenAcquire(ULONGLONG Id)
{
    PLIST_ENTRY Head = &g_Opens[Id % SMBC_OPEN_BUCKETS], Entry;
    PSMBC_OPEN Open = NULL;

    EnterCriticalSection(&g_TablesLock);
    for (Entry = Head->Flink; Entry != Head; Entry = Entry->Flink)
        if (CONTAINING_RECORD(Entry, SMBC_OPEN, Link)->Id == Id)
        {
            Open = CONTAINING_RECORD(Entry, SMBC_OPEN, Link);
            InterlockedIncrement(&Open->References);
            break;
        }
    LeaveCriticalSection(&g_TablesLock);
    return Open;
}

/* ---- byte-range locks: a server that gave a read lease does not hold the reads of its holder against the holder's own
 * locks (checking them is then the client's work), and all opens of a file on a session have one lease ---- */

VOID
SmbcOpenLocksFree(PSMBC_LOCK Locks)
{
    while (Locks != NULL)
    {
        PSMBC_LOCK Next = Locks->Next;

        free(Locks);
        Locks = Next;
    }
}

/* the server did what the elements say, or it need not know */
VOID
SmbcOpenLocksDone(PSMBC_OPEN Open, const SMB2_LOCK_ELEMENT *Elements, ULONG Count, PSMBC_LOCK *Spare)
{
    PSMBC_LOCK Lock, *Link;
    ULONG i;

    EnterCriticalSection(&g_TablesLock);
    for (i = 0; i < Count; i++)
    {
        if (Elements[i].Flags & SMB2_LOCK_FLAG_UNLOCK)
        {
            for (Link = &Open->Locks; *Link != NULL; Link = &(*Link)->Next)
                if ((*Link)->Offset == Elements[i].Offset && (*Link)->Length == Elements[i].Length)
                {
                    Lock = *Link;
                    *Link = Lock->Next;
                    free(Lock);
                    break;
                }
            continue;
        }
        Lock = *Spare;
        if (Lock == NULL)
            break;
        *Spare = Lock->Next;
        Lock->Offset = Elements[i].Offset;
        Lock->Length = Elements[i].Length;
        Lock->Exclusive = (Elements[i].Flags & SMB2_LOCK_FLAG_EXCLUSIVE) != 0;
        Lock->There = !Open->Alone;
        Lock->Next = Open->Locks;
        Open->Locks = Lock;
    }
    LeaveCriticalSection(&g_TablesLock);
}

static BOOL
SmbcRangesMeet(const SMBC_LOCK *Lock, ULONGLONG Offset, ULONGLONG Length)
{
    return Offset < Lock->Offset ? Lock->Offset - Offset < Length : Offset - Lock->Offset < Lock->Length;
}

/* the caller holds Session->Lock: whether the elements were dealt with here. What is not plain is the server's to answer. */
BOOL
SmbcOpenLocksHere(PSMBC_OPEN Open, const SMB2_LOCK_ELEMENT *Elements, ULONG Count, PSMBC_LOCK *Spare)
{
    ULONG i, j, Locks = 0;
    PSMBC_LOCK Lock;
    BOOL Here;

    EnterCriticalSection(&g_TablesLock);
    for (Lock = Open->Locks; Lock != NULL; Lock = Lock->Next)
    {
        assert(!Open->Alone || !Lock->There);
        Locks++;
    }
    Here = Open->Alone && Count != 0;
    if (Here && !(Elements[0].Flags & SMB2_LOCK_FLAG_UNLOCK))
    {
        Here = Count == 1 && Locks < SMBC_LOCKS_HERE && Elements[0].Length != 0 &&
               Elements[0].Offset + Elements[0].Length > Elements[0].Offset;
        for (Lock = Open->Locks; Lock != NULL && Here; Lock = Lock->Next)
            Here = !SmbcRangesMeet(Lock, Elements[0].Offset, Elements[0].Length);
    }
    else if (Here)
    {
        for (i = 0; i < Count && Here; i++)
        {
            for (Lock = Open->Locks; Lock != NULL; Lock = Lock->Next)
                if (Lock->Offset == Elements[i].Offset && Lock->Length == Elements[i].Length)
                    break;
            Here = Lock != NULL && Count <= Locks && (Elements[i].Flags & SMB2_LOCK_FLAG_UNLOCK);
            for (j = 0; j < i && Here; j++)
                Here = Elements[j].Offset != Elements[i].Offset;
        }
    }
    if (Here)
        SmbcOpenLocksDone(Open, Elements, Count, Spare);
    LeaveCriticalSection(&g_TablesLock);
    return Here;
}

/* the caller closes this open: up to SMBC_LOCKS_HERE of its locks that the server has, which are no longer listed */
ULONG
SmbcOpenLocksGive(PSMBC_OPEN Open, SMB2_LOCK_ELEMENT *Elements)
{
    PSMBC_LOCK Lock, *Link = &Open->Locks;
    ULONG Count = 0;

    EnterCriticalSection(&g_TablesLock);
    while (*Link != NULL && Count < SMBC_LOCKS_HERE)
    {
        Lock = *Link;
        if (!Lock->There)
        {
            Link = &Lock->Next;
            continue;
        }
        Elements[Count].Offset = Lock->Offset;
        Elements[Count].Length = Lock->Length;
        Elements[Count].Flags = SMB2_LOCK_FLAG_UNLOCK;
        Elements[Count++].Reserved = 0;
        *Link = Lock->Next;
        free(Lock);
    }
    LeaveCriticalSection(&g_TablesLock);
    return Count;
}

/* the caller holds Session->Lock and tells the server the locks of this open, which are up to SMBC_LOCKS_HERE */
ULONG
SmbcOpenLocksTake(PSMBC_OPEN Open, SMB2_LOCK_ELEMENT *Elements)
{
    PSMBC_LOCK Lock;
    ULONG Count = 0;

    EnterCriticalSection(&g_TablesLock);
    for (Lock = Open->Locks; Lock != NULL; Lock = Lock->Next)
    {
        if (Lock->There)
            continue;
        assert(Open->Alone && Count < SMBC_LOCKS_HERE);
        Elements[Count].Offset = Lock->Offset;
        Elements[Count].Length = Lock->Length;
        /* a request with several locks must not wait for one (MS-SMB2 3.3.5.14.2) */
        Elements[Count].Flags = SMB2_LOCK_FLAG_FAIL_IMMEDIATELY |
                                (Lock->Exclusive ? SMB2_LOCK_FLAG_EXCLUSIVE : SMB2_LOCK_FLAG_SHARED);
        Elements[Count++].Reserved = 0;
        Lock->There = TRUE;
    }
    Open->Alone = FALSE;
    LeaveCriticalSection(&g_TablesLock);
    return Count;
}

/* the caller holds Session->Lock: the open of the file that keeps its locks here, with a reference */
PSMBC_OPEN
SmbcOpensAlone(PSMBC_SESSION Session, const UCHAR *LeaseKey, PCWSTR Share, PCSTR Path)
{
    PSMBC_OPEN Alone = NULL;
    PLIST_ENTRY Entry;
    ULONG i;

    EnterCriticalSection(&g_TablesLock);
    for (i = 0; i < SMBC_OPEN_BUCKETS; i++)
        for (Entry = g_Opens[i].Flink; Entry != &g_Opens[i]; Entry = Entry->Flink)
        {
            PSMBC_OPEN Open = CONTAINING_RECORD(Entry, SMBC_OPEN, Link);

            if (!Open->Alone || Open->Session != Session ||
                (LeaseKey != NULL ? memcmp(Open->LeaseKey, LeaseKey, sizeof(Open->LeaseKey)) != 0 :
                                    !SmbcSameFile(Open->Share, Open->Path, Share, Path)))
                continue;
            assert(Alone == NULL || LeaseKey == NULL);
            if (Alone != NULL)
                continue;
            InterlockedIncrement(&Open->References);
            Alone = Open;
        }
    LeaveCriticalSection(&g_TablesLock);
    return Alone;
}

/* the caller holds Session->Lock: the key of an open that the server still has under it, or will have again */
BOOL
SmbcOpensLeaseKey(PSMBC_SESSION Session, PCWSTR Share, PCSTR Path, PUCHAR LeaseKey)
{
    BOOL Found = FALSE;
    PLIST_ENTRY Entry;
    ULONG i;

    EnterCriticalSection(&g_TablesLock);
    for (i = 0; i < SMBC_OPEN_BUCKETS && !Found; i++)
        for (Entry = g_Opens[i].Flink; Entry != &g_Opens[i] && !Found; Entry = Entry->Flink)
        {
            PSMBC_OPEN Open = CONTAINING_RECORD(Entry, SMBC_OPEN, Link);

            Found = Open->Session == Session && Open->LeaseAsked && !Open->Closing &&
                    (Open->Durable || Open->Generation == Session->Generation) &&
                    SmbcSameFile(Open->Share, Open->Path, Share, Path);
            if (Found)
                memcpy(LeaseKey, Open->LeaseKey, sizeof(Open->LeaseKey));
        }
    LeaveCriticalSection(&g_TablesLock);
    return Found;
}

/* the caller holds Session->Lock: the file is open here once more, or is being opened */
BOOL
SmbcOpensOthers(PSMBC_OPEN Open)
{
    PSMBC_LEASING Leasing;
    BOOL Others = FALSE;
    PLIST_ENTRY Entry;
    ULONG i;

    for (Leasing = Open->Session->Leasings; Leasing != NULL && !Others; Leasing = Leasing->Next)
        Others = Leasing->Path != NULL && SmbcSameFile(Leasing->Share, Leasing->Path, Open->Share, Open->Path);
    EnterCriticalSection(&g_TablesLock);
    for (i = 0; i < SMBC_OPEN_BUCKETS && !Others; i++)
        for (Entry = g_Opens[i].Flink; Entry != &g_Opens[i] && !Others; Entry = Entry->Flink)
        {
            PSMBC_OPEN Other = CONTAINING_RECORD(Entry, SMBC_OPEN, Link);

            Others = Other != Open && Other->Session == Open->Session &&
                     SmbcSameFile(Other->Share, Other->Path, Open->Share, Open->Path);
        }
    LeaveCriticalSection(&g_TablesLock);
    return Others;
}

/* The connection is lost. A file with locks that the server holds is not asked for again: Samba ends the whole
 * connection of a client that does so. */
VOID
SmbcOpensGiveUp(PSMBC_SESSION Session)
{
    PLIST_ENTRY Entry;
    PSMBC_LOCK Lock;
    ULONG i;

    EnterCriticalSection(&g_TablesLock);
    for (i = 0; i < SMBC_OPEN_BUCKETS; i++)
        for (Entry = g_Opens[i].Flink; Entry != &g_Opens[i]; Entry = Entry->Flink)
        {
            PSMBC_OPEN Open = CONTAINING_RECORD(Entry, SMBC_OPEN, Link);

            if (Open->Session != Session)
                continue;
            if (Open->Locking != 0)
                Open->Durable = FALSE;
            for (Lock = Open->Locks; Lock != NULL; Lock = Lock->Next)
                if (Lock->There)
                    Open->Durable = FALSE;
        }
    LeaveCriticalSection(&g_TablesLock);
}

/* the caller holds Session->Lock: some of the range is locked against this open. A shared lock lets nobody write, and the
 * server does not look when this client may write alone. */
BOOL
SmbcOpenRangeLocked(PSMBC_OPEN Open, ULONGLONG Offset, ULONG Length, BOOL Write)
{
    PLIST_ENTRY Entry;
    PSMBC_LOCK Lock;
    BOOL Locked = FALSE;
    ULONG i;

    if (Length == 0)
        return FALSE;
    EnterCriticalSection(&g_TablesLock);
    for (i = 0; i < SMBC_OPEN_BUCKETS && !Locked; i++)
        for (Entry = g_Opens[i].Flink; Entry != &g_Opens[i] && !Locked; Entry = Entry->Flink)
        {
            PSMBC_OPEN Other = CONTAINING_RECORD(Entry, SMBC_OPEN, Link);

            if ((Other == Open && !Write) || Other->Locks == NULL || Other->Session != Open->Session ||
                (Other->Generation != Open->Generation && !Other->Durable) || _wcsicmp(Other->Share, Open->Share) != 0 ||
                strlen(Other->Path) != strlen(Open->Path) || !SmbcPathBelow(Other->Path, Open->Path))
                continue;
            for (Lock = Other->Locks; Lock != NULL && !Locked; Lock = Lock->Next)
                Locked = (Lock->Exclusive ? Other != Open : Write) && SmbcRangesMeet(Lock, Offset, Length);
        }
    LeaveCriticalSection(&g_TablesLock);
    return Locked;
}

VOID
SmbcOpenRelease(PSMBC_OPEN Open)
{
    LONG References = InterlockedDecrement(&Open->References);

    assert(References >= 0);
    if (References != 0)
        return;
    assert(!Open->Listed);
    SmbcReadAheadFree(Open);
    if (Open->Data != NULL)
    {
        EnterCriticalSection(&Open->Session->Lock);
        SmbcDataDrop(&Open->Data);
        LeaveCriticalSection(&Open->Session->Lock);
    }
    InterlockedDecrement(&Open->Session->OpenCount);
    SmbcSessionRelease(Open->Session);
    free(Open->Path);
    free(Open->Share);
    free(Open->DirQueue);
    SmbcOpenLocksFree(Open->Locks);
    free(Open);
}

/* The path of an open changes under Session->Lock and g_TablesLock: who has one of them can read it. Returns the old path. */
PSTR
SmbcOpenRename(PSMBC_OPEN Open, PSTR Path)
{
    PSTR Old;

    EnterCriticalSection(&g_TablesLock);
    Old = Open->Path;
    Open->Path = Path;
    LeaveCriticalSection(&g_TablesLock);
    return Old;
}

/* Session->Held changes under Session->Lock and g_TablesLock: who only counts needs no session's lock */
VOID
SmbcHeldInsert(PSMBC_SESSION Session, PSMBC_HELD Held)
{
    EnterCriticalSection(&g_TablesLock);
    Held->Next = Session->Held;
    Session->Held = Held;
    Session->HeldCount++;
    LeaveCriticalSection(&g_TablesLock);
}

VOID
SmbcHeldUnlink(PSMBC_SESSION Session, PSMBC_HELD Held)
{
    PSMBC_HELD *Link = &Session->Held;

    EnterCriticalSection(&g_TablesLock);
    while (*Link != Held)
    {
        assert(*Link != NULL);
        Link = &(*Link)->Next;
    }
    *Link = Held->Next;
    assert(Session->HeldCount != 0);
    Session->HeldCount--;
    LeaveCriticalSection(&g_TablesLock);
}

PSMBC_HELD
SmbcHeldUnlinkAll(PSMBC_SESSION Session)
{
    PSMBC_HELD Held;

    EnterCriticalSection(&g_TablesLock);
    Held = Session->Held;
    Session->Held = NULL;
    Session->HeldCount = 0;
    LeaveCriticalSection(&g_TablesLock);
    return Held;
}

static int __cdecl
SmbcComparePaths(const void *First, const void *Second)
{
    return _stricmp(*(const PCSTR *)First, *(const PCSTR *)Second);
}

/* the files of a session that are open on a share, each once, with the closed ones that are kept for the next open */
static ULONG
SmbcFilesCountOf(PSMBC_SESSION Session, PCWSTR Share)
{
    ULONG Room = Session->OpenCount + Session->HeldCount, Paths = 0, Count = 0, i;
    PCSTR *Path = Room != 0 ? malloc(Room * sizeof(*Path)) : NULL;
    PLIST_ENTRY Entry;
    PSMBC_HELD Held;

    if (Path == NULL)
        return 0;
    for (i = 0; i < SMBC_OPEN_BUCKETS; i++)
        for (Entry = g_Opens[i].Flink; Entry != &g_Opens[i]; Entry = Entry->Flink)
        {
            PSMBC_OPEN Open = CONTAINING_RECORD(Entry, SMBC_OPEN, Link);

            if (Open->Session == Session && !Open->Revoked && _wcsicmp(Open->Share, Share) == 0 && Paths < Room)
                Path[Paths++] = Open->Path;
        }
    for (Held = Session->Held; Held != NULL && Paths < Room; Held = Held->Next)
        if (_wcsicmp(Held->Share, Share) == 0)
            Path[Paths++] = Held->Path;
    qsort(Path, Paths, sizeof(*Path), SmbcComparePaths);
    for (i = 0; i < Paths; i++)
        Count += i == 0 || _stricmp(Path[i - 1], Path[i]) != 0;
    free(Path);
    return Count;
}

/* the open files of a logon on \\server\share, as "net use" shows them */
ULONG
SmbcFilesCount(const LUID *LogonId, PCWSTR Remote)
{
    PLIST_ENTRY Entry;
    ULONG Count = 0;

    EnterCriticalSection(&g_TablesLock);
    for (Entry = g_Sessions.Flink; Entry != &g_Sessions; Entry = Entry->Flink)
    {
        PSMBC_SESSION Session = CONTAINING_RECORD(Entry, SMBC_SESSION, Link);
        size_t Server = wcslen(Session->Server);

        if (Session->LogonId.LowPart == LogonId->LowPart && Session->LogonId.HighPart == LogonId->HighPart &&
            _wcsnicmp(Remote + 2, Session->Server, Server) == 0 && Remote[2 + Server] == L'\\')
        {
            Count = SmbcFilesCountOf(Session, Remote + 3 + Server);
            break;
        }
    }
    LeaveCriticalSection(&g_TablesLock);
    return Count;
}

/* the opens of a logon through a drive letter: how many there are, and up to Max of them with a reference each that the
 * caller releases */
ULONG
SmbcOpensSnapshot(const LUID *LogonId, WCHAR Drive, PSMBC_OPEN *Opens, ULONG Max)
{
    PLIST_ENTRY Entry;
    ULONG Count = 0, i;

    assert(Drive != 0);
    EnterCriticalSection(&g_TablesLock);
    for (i = 0; i < SMBC_OPEN_BUCKETS; i++)
        for (Entry = g_Opens[i].Flink; Entry != &g_Opens[i]; Entry = Entry->Flink)
        {
            PSMBC_OPEN Open = CONTAINING_RECORD(Entry, SMBC_OPEN, Link);
            PSMBC_SESSION Session = Open->Session;

            if (Open->Revoked || Open->Drive != Drive || Session->LogonId.LowPart != LogonId->LowPart ||
                Session->LogonId.HighPart != LogonId->HighPart)
                continue;
            if (Count < Max)
            {
                InterlockedIncrement(&Open->References);
                Opens[Count] = Open;
            }
            Count++;
        }
    LeaveCriticalSection(&g_TablesLock);
    return Count;
}

/* the caller holds Session->Lock: what is known of the data of a file that has the lease, with a reference */
PSMBC_DATA
SmbcOpensData(PSMBC_SESSION Session, const UCHAR *LeaseKey)
{
    PSMBC_DATA Data = NULL;
    PLIST_ENTRY Entry;
    ULONG i;

    EnterCriticalSection(&g_TablesLock);
    for (i = 0; i < SMBC_OPEN_BUCKETS && Data == NULL; i++)
        for (Entry = g_Opens[i].Flink; Entry != &g_Opens[i] && Data == NULL; Entry = Entry->Flink)
        {
            PSMBC_OPEN Open = CONTAINING_RECORD(Entry, SMBC_OPEN, Link);

            if (Open->Session == Session && Open->Generation == Session->Generation && Open->Data != NULL &&
                memcmp(Open->LeaseKey, LeaseKey, sizeof(Open->LeaseKey)) == 0)
                Data = SmbcDataReference(Open->Data);
        }
    LeaveCriticalSection(&g_TablesLock);
    return Data;
}

/* the caller holds Session->Lock: a file that the server may still have from the lost connection, with a reference */
PSMBC_OPEN
SmbcOpensStale(PSMBC_SESSION Session)
{
    PSMBC_OPEN Stale = NULL;
    PLIST_ENTRY Entry;
    ULONG i;

    EnterCriticalSection(&g_TablesLock);
    for (i = 0; i < SMBC_OPEN_BUCKETS && Stale == NULL; i++)
        for (Entry = g_Opens[i].Flink; Entry != &g_Opens[i] && Stale == NULL; Entry = Entry->Flink)
        {
            PSMBC_OPEN Open = CONTAINING_RECORD(Entry, SMBC_OPEN, Link);

            if (Open->Session == Session && Open->Durable && !Open->Closing && Open->Generation != Session->Generation)
            {
                InterlockedIncrement(&Open->References);
                Stale = Open;
            }
        }
    LeaveCriticalSection(&g_TablesLock);
    return Stale;
}

/* the caller holds Session->Lock: the server took back the lease of a file; TreeId is a share it is open on */
VOID
SmbcOpensUnlease(PSMBC_SESSION Session, const UCHAR *LeaseKey, ULONG State, PUINT32 TreeId)
{
    PLIST_ENTRY Entry;
    ULONG i;

    EnterCriticalSection(&g_TablesLock);
    for (i = 0; i < SMBC_OPEN_BUCKETS; i++)
        for (Entry = g_Opens[i].Flink; Entry != &g_Opens[i]; Entry = Entry->Flink)
        {
            PSMBC_OPEN Open = CONTAINING_RECORD(Entry, SMBC_OPEN, Link);

            if (Open->Session != Session || memcmp(Open->LeaseKey, LeaseKey, sizeof(Open->LeaseKey)) != 0)
                continue;
            *TreeId = Open->TreeId;
            if (!(State & SMB2_LEASE_HANDLE_CACHING))
                Open->Durable = FALSE;
            if (!(State & SMB2_LEASE_READ_CACHING))
            {
                Open->ReadCaching = FALSE;
                SmbcReadAheadStop(Open);
            }
            if ((State & (SMB2_LEASE_READ_CACHING | SMB2_LEASE_HANDLE_CACHING)) ==
                (SMB2_LEASE_READ_CACHING | SMB2_LEASE_HANDLE_CACHING))
                continue;
            Open->Leased = FALSE;
            SmbcDataDrop(&Open->Data);
        }
    LeaveCriticalSection(&g_TablesLock);
}

/* the caller holds Session->Lock: what these opens know of their files is about to be out of date */
VOID
SmbcOpensChange(PSMBC_SESSION Session, PCWSTR Share, PCSTR Path)
{
    PLIST_ENTRY Entry;
    ULONG i;

    EnterCriticalSection(&g_TablesLock);
    for (i = 0; i < SMBC_OPEN_BUCKETS; i++)
        for (Entry = g_Opens[i].Flink; Entry != &g_Opens[i]; Entry = Entry->Flink)
        {
            PSMBC_OPEN Open = CONTAINING_RECORD(Entry, SMBC_OPEN, Link);

            if (Open->Session == Session && _wcsicmp(Open->Share, Share) == 0 && SmbcPathBelow(Open->Path, Path))
            {
                Open->Leased = FALSE;
                SmbcDataDrop(&Open->Data);
                SmbcReadAheadStop(Open);
            }
        }
    LeaveCriticalSection(&g_TablesLock);
}

/* an open of the file, or of a folder above it, that can write, delete or move it */
BOOL
SmbcOpensMayChange(PSMBC_SESSION Session, PCWSTR Share, PCSTR Path)
{
    PLIST_ENTRY Entry;
    BOOL Change = FALSE;
    ULONG i;

    EnterCriticalSection(&g_TablesLock);
    for (i = 0; i < SMBC_OPEN_BUCKETS && !Change; i++)
        for (Entry = g_Opens[i].Flink; Entry != &g_Opens[i] && !Change; Entry = Entry->Flink)
        {
            PSMBC_OPEN Open = CONTAINING_RECORD(Entry, SMBC_OPEN, Link);

            /* a rename changes the path of an open under its session's lock */
            Change = Open->Session == Session && SmbcMayChange(&Open->Params) && _wcsicmp(Open->Share, Share) == 0 &&
                     SmbcPathBelow(Path, Open->Path);
        }
    LeaveCriticalSection(&g_TablesLock);
    return Change;
}

/* TRUE for the one caller that took the open out of the table */
BOOL
SmbcOpenRemove(PSMBC_OPEN Open)
{
    BOOL Removed;

    EnterCriticalSection(&g_TablesLock);
    Removed = Open->Listed;
    if (Removed)
    {
        SmbcListRemove(&Open->Link);
        Open->Listed = FALSE;
    }
    LeaveCriticalSection(&g_TablesLock);
    if (Removed)
        SmbcOpenRelease(Open);
    return Removed;
}

/* the sessions' connections were dropped and no upcall runs any more */
VOID
SmbcTablesStop(VOID)
{
    ULONG i;

    for (i = 0; i < SMBC_OPEN_BUCKETS; i++)
        while (g_Opens[i].Flink != &g_Opens[i])
            SmbcOpenRemove(CONTAINING_RECORD(g_Opens[i].Flink, SMBC_OPEN, Link));
    for (;;)
    {
        PSMBC_SESSION Session = NULL;

        EnterCriticalSection(&g_TablesLock);
        if (g_Sessions.Flink != &g_Sessions)
        {
            Session = CONTAINING_RECORD(g_Sessions.Flink, SMBC_SESSION, Link);
            SmbcListRemove(&Session->Link);
            Session->Listed = FALSE;
            g_SessionCount--;
        }
        LeaveCriticalSection(&g_TablesLock);
        if (Session == NULL)
            break;
        SmbcSessionRelease(Session);
    }
}
