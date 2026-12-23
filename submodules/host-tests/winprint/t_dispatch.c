/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Drive job dispatch across the unlock-to-wait boundary
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "../hostwdk/include/hostcheck.h"

#define _PRECOMP_H
typedef int BOOL, LONG, *PLONG;
typedef unsigned int DWORD;
typedef void VOID, *HANDLE;
enum { FALSE, TRUE, JOB_STATUS_PAUSED = 2, JOB_STATUS_DELETING = 4, JOB_STATUS_PRINTED = 8,
       JOB_STATUS_PRINTING = 16, JOB_STATUS_SPOOLING = 32, JOB_CONTROL_PAUSE, JOB_CONTROL_RESUME,
       JOB_CONTROL_CANCEL, JOB_CONTROL_DELETE, ERROR_NOT_ENOUGH_MEMORY, WAIT_OBJECT_0 = 0, INFINITE = -1 };

typedef struct { void (*pfnControlPrintProcessor)(HANDLE, DWORD); } PROCESSOR;
enum { PRINTER_STATUS_PAUSED = 1, ResumeQueue = 100 };
typedef struct _NODE { struct _NODE *Next[1]; void *Element; } NODE, *PSKIPLIST_NODE;
typedef struct
{
    DWORD dwStatus;
    BOOL bDeletePending;
    struct { NODE Head; } JobList;
} LOCAL_PRINTER, *PLOCAL_PRINTER;
typedef struct
{
    LONG dwStatus, dwDeleteRequested, dwJobHandleCount;
    PLOCAL_PRINTER pPrinter;
    PROCESSOR *pPrintProcessor;
    HANDLE hPrintProcessor;
} LOCAL_JOB, *PLOCAL_JOB;

unsigned int HostChecks, HostCheckFailures;
static int Locked, Signalled, Waits, Removed;
static DWORD Action;
static PLOCAL_JOB Job;
#define EnterCriticalSection(lock) do { HOST_CHECK(!Locked); Locked = 1; } while (0)
#define LeaveCriticalSection(lock) do { HOST_CHECK(Locked); Locked = 0; } while (0)
#define NotifyChange(...) ((void)0)
#define DllAllocSplMem(size) calloc(1, size)
#define DllFreeSplMem free
#define SetLastError(value) ((void)(value))
#define GetLastError() ERROR_NOT_ENOUGH_MEMORY
#define CreateEventW(a,b,c,d) (&Signalled)
#define CloseHandle(event) HOST_CHECK((event) == &Signalled)
#define SetEvent(event) (*(int *)(event) = 1)
#define InterlockedOr(slot, mask) __atomic_fetch_or(slot, mask, __ATOMIC_SEQ_CST)
#define InterlockedAnd(slot, mask) __atomic_fetch_and(slot, mask, __ATOMIC_SEQ_CST)
#define InterlockedCompareExchange(slot, value, expected) __atomic_load_n(slot, __ATOMIC_SEQ_CST)
#define RemoveJob(job) do { HOST_CHECK(Locked && (job) == Job); ++Removed; } while (0)
#define JobDeleteRequested(job) ((job)->dwDeleteRequested && \
    !((job)->pPrinter->bDeletePending && (job)->dwJobHandleCount))
static int WaitForSingleObject(HANDLE Event, int Timeout);
#include "jobstate.c"

static int WaitForSingleObject(HANDLE Event, int Timeout)
{
    HOST_CHECK(!Locked && Timeout == INFINITE && Event == &Signalled);
    if (++Waits > 2)
        abort();
    if (!Signalled)
    {
        EnterCriticalSection(&PrinterListLock);
        if (Action == ResumeQueue)
        {
            Job->pPrinter->dwStatus &= ~PRINTER_STATUS_PAUSED;
            LntWakePrinterJobs(Job->pPrinter);
        }
        else
            HOST_CHECK(LntControlJobState(Job, Action));
        LeaveCriticalSection(&PrinterListLock);
    }
    HOST_CHECK(Signalled);
    Signalled = 0;
    return WAIT_OBJECT_0;
}

static void Run(DWORD Command)
{
    LOCAL_PRINTER Printer = {0};
    NODE Node = {0};
    BOOL Dispatch = Command == JOB_CONTROL_RESUME || Command == ResumeQueue;
    Job = LntAllocateJobWithState();
    if (!Job)
        abort();
    Job->pPrinter = &Printer;
    Node.Element = Job;
    Printer.JobList.Head.Next[0] = &Node;
    if (Command == ResumeQueue)
        Printer.dwStatus = PRINTER_STATUS_PAUSED;
    else
        Job->dwStatus = JOB_STATUS_PAUSED;
    Removed = Waits = 0;
    Signalled = 1; /* A stale wake must not release the pause. */
    Action = Command;
    HOST_CHECK(LntStartJobPrinting(Job) == Dispatch);
    HOST_CHECK(!!(Job->dwStatus & JOB_STATUS_PRINTING) == Dispatch);
    HOST_CHECK(!Locked && Waits == 2);
    HOST_CHECK(Removed == !Dispatch);
    LntFreeJobWithState(Job);
}

static void TestPinnedCancellation(DWORD Command)
{
    LOCAL_PRINTER Printer = {0};
    Job = LntAllocateJobWithState();
    if (!Job)
        abort();
    Job->pPrinter = &Printer;
    Printer.bDeletePending = TRUE;
    Job->dwStatus = JOB_STATUS_PAUSED | JOB_STATUS_DELETING;
    Job->dwJobHandleCount = 2;
    Removed = 0;
    EnterCriticalSection(&PrinterListLock);
    HOST_CHECK(LntControlJobState(Job, Command));
    HOST_CHECK(Job->dwDeleteRequested && !Removed);
    if (Command == JOB_CONTROL_CANCEL)
        HOST_CHECK(Job->dwStatus & JOB_STATUS_PRINTED);
    --Job->dwJobHandleCount;
    HOST_CHECK(LntControlJobState(Job, Command));
    HOST_CHECK(!Removed);
    --Job->dwJobHandleCount;
    HOST_CHECK(LntControlJobState(Job, Command));
    HOST_CHECK(Removed == 1);
    LeaveCriticalSection(&PrinterListLock);
    LntFreeJobWithState(Job);
}

int main(void)
{
    Run(JOB_CONTROL_RESUME);
    Run(JOB_CONTROL_CANCEL);
    Run(JOB_CONTROL_DELETE);
    Run(ResumeQueue);
    TestPinnedCancellation(JOB_CONTROL_CANCEL);
    TestPinnedCancellation(JOB_CONTROL_DELETE);
    return HOST_CHECK_DONE();
}
