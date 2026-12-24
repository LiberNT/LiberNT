/*
 * PROJECT:     LiberNT Direct3D 9 on 12
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Threadpool environment helpers, inline functions in the Windows SDK
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <windows.h>

void InitializeThreadpoolEnvironment(PTP_CALLBACK_ENVIRON pcbe)
{
    *pcbe = {};
    pcbe->Version = 3;
    pcbe->CallbackPriority = TP_CALLBACK_PRIORITY_NORMAL;
    pcbe->Size = sizeof(*pcbe);
}

void SetThreadpoolCallbackPool(PTP_CALLBACK_ENVIRON pcbe, PTP_POOL ptpp)
{
    pcbe->Pool = ptpp;
}

void SetThreadpoolCallbackCleanupGroup(PTP_CALLBACK_ENVIRON pcbe, PTP_CLEANUP_GROUP ptpcg,
                                       PTP_CLEANUP_GROUP_CANCEL_CALLBACK pfng)
{
    pcbe->CleanupGroup = ptpcg;
    pcbe->CleanupGroupCancelCallback = pfng;
}

void DestroyThreadpoolEnvironment(PTP_CALLBACK_ENVIRON pcbe)
{
    UNREFERENCED_PARAMETER(pcbe);
}
