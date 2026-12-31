/*
 * PROJECT:     LiberNT SMB client engine
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The threads that carry out the requests of the redirector
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */
#include <windows.h>
#include <assert.h>

#include "workers.h"

VOID SmbcWorkerEnter(VOID);
VOID SmbcWorkerLeave(VOID);

static SRWLOCK g_WorkersLock = SRWLOCK_INIT;
static CONDITION_VARIABLE g_WorkersWake = CONDITION_VARIABLE_INIT;
static PSMBC_WORK_ITEM g_WorkersFirst, *g_WorkersLast = &g_WorkersFirst;
static ULONG g_WorkersIdle;                 /* the threads that wait and have no item coming */
static BOOL g_WorkersStop;

static PSMBC_WORK_ITEM
SmbcWorkerNext(VOID)
{
    PSMBC_WORK_ITEM Item = NULL;
    BOOL Woken = TRUE;

    AcquireSRWLockExclusive(&g_WorkersLock);
    if (g_WorkersIdle < SMBC_WORKERS_IDLE && !g_WorkersStop)
    {
        g_WorkersIdle++;
        while (g_WorkersFirst == NULL && Woken && !g_WorkersStop)
            Woken = SleepConditionVariableSRW(&g_WorkersWake, &g_WorkersLock, SMBC_WORKERS_IDLE_MS, 0);
        Item = g_WorkersFirst;
        if (Item != NULL)
        {
            g_WorkersFirst = Item->Next;
            if (g_WorkersFirst == NULL)
                g_WorkersLast = &g_WorkersFirst;
        }
        else
        {
            assert(g_WorkersIdle > 0);
            g_WorkersIdle--;
        }
    }
    ReleaseSRWLockExclusive(&g_WorkersLock);
    return Item;
}

static DWORD WINAPI
SmbcWorkerThread(PVOID Context)
{
    PSMBC_WORK_ITEM Item = Context;

    do
    {
        Item->Routine(Item);
        Item = SmbcWorkerNext();
    } while (Item != NULL);
    SmbcWorkerLeave();
    return 0;
}

/* An item goes to a thread that waits, or to a new one: a request may take forever and none waits for another */
BOOL
SmbcWorkersRun(PSMBC_WORK_ITEM Item)
{
    HANDLE Thread;
    BOOL Taken;

    assert(Item->Routine != NULL);
    Item->Next = NULL;
    AcquireSRWLockExclusive(&g_WorkersLock);
    Taken = g_WorkersIdle != 0;
    if (Taken)
    {
        g_WorkersIdle--;
        *g_WorkersLast = Item;
        g_WorkersLast = &Item->Next;
        WakeConditionVariable(&g_WorkersWake);
    }
    ReleaseSRWLockExclusive(&g_WorkersLock);
    if (Taken)
        return TRUE;

    SmbcWorkerEnter();
    Thread = CreateThread(NULL, 0, SmbcWorkerThread, Item, 0, NULL);
    if (Thread == NULL)
    {
        SmbcWorkerLeave();
        return FALSE;
    }
    CloseHandle(Thread);
    return TRUE;
}

VOID
SmbcWorkersStop(VOID)
{
    AcquireSRWLockExclusive(&g_WorkersLock);
    g_WorkersStop = TRUE;
    WakeAllConditionVariable(&g_WorkersWake);
    ReleaseSRWLockExclusive(&g_WorkersLock);
}
