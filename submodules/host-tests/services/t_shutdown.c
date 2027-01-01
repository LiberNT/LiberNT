/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The service database lock stays usable after the database was shut down
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <wchar.h>

wchar_t *_ultow(unsigned int Value, wchar_t *Text, int Radix);

#include "base/system/services/database.c"
#include <hostcheck.h>

static SERVICE Kept, Marked;
static unsigned Deletions, Frees;
static BOOL Alive = TRUE;
static int Owners;

BOOLEAN NTAPI RtlAcquireResourceExclusive(PRTL_RESOURCE Resource, BOOLEAN Wait)
{
    HOST_CHECK(Resource == &DatabaseLock && Alive && Wait);
    HOST_CHECK(Owners == 0);
    Owners = -1;
    return TRUE;
}

BOOLEAN NTAPI RtlAcquireResourceShared(PRTL_RESOURCE Resource, BOOLEAN Wait)
{
    HOST_CHECK(Resource == &DatabaseLock && Alive && Wait);
    HOST_CHECK(Owners >= 0);
    Owners++;
    return TRUE;
}

VOID NTAPI RtlReleaseResource(PRTL_RESOURCE Resource)
{
    HOST_CHECK(Resource == &DatabaseLock && Alive);
    HOST_CHECK(Owners != 0);
    Owners += Owners < 0 ? 1 : -1;
}

VOID NTAPI RtlDeleteResource(PRTL_RESOURCE Resource)
{
    HOST_CHECK(Resource == &DatabaseLock);
    Alive = FALSE;
}

LSTATUS WINAPI RegOpenKeyExW(HKEY Parent, LPCWSTR Name, DWORD Options, REGSAM Access, PHKEY Key)
{
    *Key = (HKEY)1;
    return ERROR_SUCCESS;
}

LSTATUS WINAPI RegCloseKey(HKEY Key) { return ERROR_SUCCESS; }

DWORD ScmDeleteRegKey(HKEY Parent, PCWSTR Name)
{
    HOST_CHECK(Alive && Owners == -1);
    HOST_CHECK(Name == Marked.lpServiceName);
    Deletions++;
    return ERROR_SUCCESS;
}

HANDLE WINAPI GetProcessHeap(VOID) { return (HANDLE)1; }

BOOL WINAPI HeapFree(HANDLE Heap, DWORD Flags, LPVOID Memory)
{
    HOST_CHECK(Memory == &Marked);
    Frees++;
    return TRUE;
}

int main(void)
{
    InitializeListHead(&ServiceListHead);
    InsertTailList(&ServiceListHead, &Kept.ServiceListEntry);
    InsertTailList(&ServiceListHead, &Marked.ServiceListEntry);
    Marked.lpServiceName = Marked.szServiceName;
    Marked.bDeleted = TRUE;

    ScmShutdownServiceDatabase();
    HOST_CHECK(Deletions == 1 && Frees == 1);
    HOST_CHECK(ServiceListHead.Flink == &Kept.ServiceListEntry && ServiceListHead.Blink == &Kept.ServiceListEntry);
    HOST_CHECK(Owners == 0);

    HOST_CHECK(ScmLockDatabaseShared());
    HOST_CHECK(ScmLockDatabaseShared());
    ScmUnlockDatabase();
    ScmUnlockDatabase();
    HOST_CHECK(Owners == 0);

    HOST_CHECK(ScmLockDatabaseExclusive());
    ScmUnlockDatabase();
    HOST_CHECK(Owners == 0);
    return HOST_CHECK_DONE();
}
