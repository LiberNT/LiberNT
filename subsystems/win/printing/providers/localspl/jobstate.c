/*
 * PROJECT:     LiberNT Local Spooler
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Job state ownership and waits
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include "jobstate.h"

typedef struct _LNT_JOB_WITH_STATE
{
    LOCAL_JOB Job;
    HANDLE StateChange;
}
LNT_JOB_WITH_STATE, *PLNT_JOB_WITH_STATE;

PLOCAL_JOB
LntAllocateJobWithState(VOID)
{
    PLNT_JOB_WITH_STATE pJobWithState = DllAllocSplMem(sizeof(LNT_JOB_WITH_STATE));
    DWORD dwErrorCode;

    if (!pJobWithState)
    {
        SetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return NULL;
    }

    pJobWithState->StateChange = CreateEventW(NULL, FALSE, FALSE, NULL);
    if (!pJobWithState->StateChange)
    {
        dwErrorCode = GetLastError();
        DllFreeSplMem(pJobWithState);
        SetLastError(dwErrorCode);
        return NULL;
    }

    return &pJobWithState->Job;
}

VOID
LntFreeJobWithState(PLOCAL_JOB pJob)
{
    PLNT_JOB_WITH_STATE pJobWithState = (PLNT_JOB_WITH_STATE)pJob;

    if (pJobWithState->StateChange)
        CloseHandle(pJobWithState->StateChange);

    DllFreeSplMem(pJobWithState);
}

VOID
LntSignalJobState(PLOCAL_JOB pJob)
{
    PLNT_JOB_WITH_STATE pJobWithState = (PLNT_JOB_WITH_STATE)pJob;

    SetEvent(pJobWithState->StateChange);
}

/* LocalSetJob holds PrinterListLock through processor control and withdrawal. */
BOOL
LntControlJobState(PLOCAL_JOB pJob, DWORD Command)
{
    if (Command == JOB_CONTROL_CANCEL || Command == JOB_CONTROL_DELETE)
    {
        HANDLE hPrintProcessor;
        LONG lDeleteRequested;
        LONG lPreviousStatus;

        /* JOB_CONTROL_CANCEL is the legacy completion-like cancellation
         * command and is reported with JOB_STATUS_PRINTED by Windows.
         * JOB_CONTROL_DELETE is the deleting form.  In either case, signal
         * an active print processor so the copy loop unwinds. */
        if (Command == JOB_CONTROL_CANCEL)
            lPreviousStatus = InterlockedOr((PLONG)&pJob->dwStatus, JOB_STATUS_PRINTED);
        else
            lPreviousStatus = InterlockedOr((PLONG)&pJob->dwStatus, JOB_STATUS_DELETING);
        lDeleteRequested = InterlockedOr(&pJob->dwDeleteRequested, 1);

        if (!lDeleteRequested ||
            (Command == JOB_CONTROL_CANCEL && !(lPreviousStatus & JOB_STATUS_PRINTED)) ||
            (Command == JOB_CONTROL_DELETE && !(lPreviousStatus & JOB_STATUS_DELETING)))
        {
            NotifyChange(PRINTER_CHANGE_SET_JOB, pJob->pPrinter, 0, pJob, NOTIFY_JOB_STATUS);
        }

        LntSignalJobState(pJob);
        hPrintProcessor = pJob->hPrintProcessor;
        if (hPrintProcessor)
            pJob->pPrintProcessor->pfnControlPrintProcessor(hPrintProcessor, JOB_CONTROL_CANCEL);

        /* Windows removes a job that is not printing inside the SetJob
         * call itself; only a job that has reached the print processor
         * unwinds asynchronously through the cancellation signalled above.
         * The active state of the printing thread must not gate this: its
         * pre-printing wait only observes the deletion request at its
         * checkpoints and its JOB_STATUS_PRINTING publication is serialized
         * with this routine through PrinterListLock, so a job without the
         * printing flag can never proceed to print after being reclaimed
         * here.  A job that is still spooling keeps deferring to the
         * reclaim in ScheduleSpooledJob, because its client continues to
         * write the spool file. JobDeleteRequested also keeps a deleting
         * printer's pinned jobs visible until the last job handle closes. */
        if (JobDeleteRequested(pJob) &&
            !(InterlockedCompareExchange((PLONG)&pJob->dwStatus, 0, 0) &
              (JOB_STATUS_SPOOLING | JOB_STATUS_PRINTING)))
        {
            RemoveJob(pJob);
        }
    }
    else if (Command == JOB_CONTROL_PAUSE || Command == JOB_CONTROL_RESUME)
    {
        HANDLE hPrintProcessor;
        LONG lPreviousStatus;

        if (Command == JOB_CONTROL_PAUSE)
            lPreviousStatus = InterlockedOr((PLONG)&pJob->dwStatus, JOB_STATUS_PAUSED);
        else
            lPreviousStatus = InterlockedAnd((PLONG)&pJob->dwStatus, ~JOB_STATUS_PAUSED);

        if ((Command == JOB_CONTROL_PAUSE && !(lPreviousStatus & JOB_STATUS_PAUSED)) ||
            (Command == JOB_CONTROL_RESUME && (lPreviousStatus & JOB_STATUS_PAUSED)))
        {
            NotifyChange(PRINTER_CHANGE_SET_JOB, pJob->pPrinter, 0, pJob, NOTIFY_JOB_STATUS);
        }

        LntSignalJobState(pJob);
        hPrintProcessor = pJob->hPrintProcessor;
        if (hPrintProcessor)
            pJob->pPrintProcessor->pfnControlPrintProcessor(hPrintProcessor, Command);
    }
    else
        return FALSE;

    return TRUE;
}

/* The caller holds PrinterListLock, which pins the queue and its members. */
VOID
LntWakePrinterJobs(PLOCAL_PRINTER Printer)
{
    PSKIPLIST_NODE Node;
    for (Node = Printer->JobList.Head.Next[0]; Node; Node = Node->Next[0])
        LntSignalJobState(Node->Element);
}

BOOL
LntStartJobPrinting(PLOCAL_JOB pJob)
{
    PLNT_JOB_WITH_STATE State = (PLNT_JOB_WITH_STATE)pJob;

    EnterCriticalSection(&PrinterListLock);
    while (!JobDeleteRequested(pJob))
    {
        if (!(pJob->pPrinter->dwStatus & PRINTER_STATUS_PAUSED) &&
            !(InterlockedCompareExchange((PLONG)&pJob->dwStatus, 0, 0) & JOB_STATUS_PAUSED))
        {
            InterlockedOr((PLONG)&pJob->dwStatus, JOB_STATUS_PRINTING);
            LeaveCriticalSection(&PrinterListLock);
            return TRUE;
        }

        /* The worker holds a job reference. A signal before the wait stays set. */
        LeaveCriticalSection(&PrinterListLock);
        if (WaitForSingleObject(State->StateChange, INFINITE) != WAIT_OBJECT_0)
            return FALSE;
        EnterCriticalSection(&PrinterListLock);
    }
    LeaveCriticalSection(&PrinterListLock);
    return FALSE;
}
