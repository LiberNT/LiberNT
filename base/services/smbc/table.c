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

#include "smbc.h"
#include "pipeline.h"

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

    assert(References >= 0);
    if (References != 0)
        return;
    assert(Session->ReadAheads.Flink == &Session->ReadAheads);
    assert(!Session->Listed);
    assert(Session->Ctx == NULL);
    assert(Session->OpenCount == 0);
    DeleteCriticalSection(&Session->Lock);
    free(Session->Trees);
    SecureZeroMemory(&Session->Cred, sizeof(Session->Cred));
    SecureZeroMemory(&Session->Refused, sizeof(Session->Refused));
    free(Session);
}

PSMBC_SESSION
SmbcSessionAcquire(PCWSTR Server, const LUID *LogonId)
{
    PSMBC_SESSION Session = NULL;
    PLIST_ENTRY Entry;

    if (wcslen(Server) > SMBC_MAX_NAME)
        return NULL;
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
    if (Session == NULL && (Session = calloc(1, sizeof(*Session))) != NULL)
    {
        InitializeCriticalSection(&Session->Lock);
        wcscpy(Session->Server, Server);
        Session->LogonId = *LogonId;
        Session->Id = g_NextId++;
        Session->Wake = INVALID_SOCKET;
        Session->ReadAheads.Flink = Session->ReadAheads.Blink = &Session->ReadAheads;
        Session->References = 2;
        Session->Listed = TRUE;
        SmbcListInsert(&g_Sessions, &Session->Link);
        g_SessionCount++;
    }
    LeaveCriticalSection(&g_TablesLock);
    return Session;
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

PSMBC_OPEN
SmbcOpenInsert(PSMBC_SESSION Session, const UCHAR *FileId, UINT32 TreeId, const SMB2_CREATE_RESULT *Create,
               BOOL IsDirectory, PCSTR Path)
{
    PSMBC_OPEN Open = calloc(1, sizeof(*Open));

    if (Open == NULL || (Open->Path = _strdup(Path)) == NULL)
    {
        free(Open);
        return NULL;
    }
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

VOID
SmbcOpenRelease(PSMBC_OPEN Open)
{
    LONG References = InterlockedDecrement(&Open->References);

    assert(References >= 0);
    if (References != 0)
        return;
    assert(!Open->Listed);
    SmbcReadAheadFree(Open);
    InterlockedDecrement(&Open->Session->OpenCount);
    SmbcSessionRelease(Open->Session);
    free(Open->Path);
    free(Open->DirQueue);
    free(Open);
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
