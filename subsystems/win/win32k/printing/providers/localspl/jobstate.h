/*
 * PROJECT:     LiberNT Local Spooler
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Job state ownership and waits
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

PLOCAL_JOB LntAllocateJobWithState(VOID);
VOID LntFreeJobWithState(PLOCAL_JOB pJob);
VOID LntSignalJobState(PLOCAL_JOB pJob);
BOOL LntControlJobState(PLOCAL_JOB pJob, DWORD Command);
BOOL LntStartJobPrinting(PLOCAL_JOB pJob);
VOID LntWakePrinterJobs(PLOCAL_PRINTER Printer);
