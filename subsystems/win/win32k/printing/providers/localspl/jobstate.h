/*
 * PROJECT:     LiberNT Local Spooler
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Job state ownership and waits
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

VOID LntInitializeJobState(VOID);
VOID LntEnterJobStateLock(VOID);
VOID LntLeaveJobStateLock(VOID);
PLOCAL_JOB LntAllocateJobWithState(VOID);
VOID LntFreeJobWithState(PLOCAL_JOB pJob);
BOOL LntControlJobState(PLOCAL_JOB pJob, DWORD dwCommand);
BOOL LntWaitWhileJobPaused(PLOCAL_JOB pJob);
BOOL LntJobIsDeleting(PLOCAL_JOB pJob);
VOID LntPublishJobPrintProcessor(PLOCAL_JOB pJob, HANDLE hPrintProcessor);
VOID LntWithdrawJobPrintProcessor(PLOCAL_JOB pJob, DWORD dwJobId);
DWORD LntMarkJobPrinting(PLOCAL_JOB pJob);
VOID LntMarkJobPrintError(PLOCAL_JOB pJob, DWORD dwJobId);
DWORD LntCancelJobBeforePrinting(PLOCAL_JOB pJob, HANDLE hPrintProcessor, PWSTR pwszPrinterPort, DWORD dwJobId);
VOID LntDeleteSpooledJob(PLOCAL_JOB pJob);
VOID LntMarkJobDeleted(PLOCAL_JOB pJob);
