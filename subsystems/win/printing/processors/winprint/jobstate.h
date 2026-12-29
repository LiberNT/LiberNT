/*
 * PROJECT:     LiberNT Standard Print Processor
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Print-processor job state ownership and waits
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

PWINPRINT_HANDLE LntWinprintAllocateJob(VOID);
VOID LntWinprintFreeJob(PWINPRINT_HANDLE pHandle);
BOOL LntWinprintControlJob(PWINPRINT_HANDLE pHandle, DWORD dwCommand);
BOOL LntWinprintJobCancelledAfterPause(PWINPRINT_HANDLE pHandle);
DWORD LntWinprintJobResult(PWINPRINT_HANDLE pHandle);
