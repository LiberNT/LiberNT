/*
 * PROJECT:     LiberNT SMB client engine
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Sleep and resume: every pending command ends, every context is dropped, the
 *              tables stay; the next request reconnects (plan B3, A5.6)
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 *
 * What the tree delivers to a service (survey of this tree, 2026-12):
 *   - the SCM accepts SERVICE_ACCEPT_POWEREVENT and sends SERVICE_CONTROL_POWEREVENT to a handler
 *     registered with RegisterServiceCtrlHandlerExW (rpcserver.c: the control is accepted);
 *   - the only producer is umpnpmgr's ProcessPowerEvent (base/services/umpnpmgr/event.c:626), which
 *     forwards a power event to every service that accepted POWEREVENT through I_ScSendPnPMessage;
 *     it is driven by the kernel's IoPnPDeliverServicePowerNotification (ntos/io/pnpmgr/pnpevent.c:705),
 *     which nothing in ntos/po calls today, so PBT_APMSUSPEND and PBT_APMRESUMEAUTOMATIC do not reach
 *     any service on this tree. CallNtPowerInformation(SystemPowerInformation) is real (powrprof ->
 *     ntos/po/posystem.c) but reports idleness, not a suspend.
 * So the handler is wired (the day the kernel broadcasts, it works) and the fallback is what runs:
 * a thread that notices a gap in its own schedule (GetTickCount64 counts the time spent asleep,
 * QueryUnbiasedInterruptTime does not: the difference is the sleep) and drops every session as a
 * resume does: their sockets are dead anyway, and the next request reconnects at once (link.c).
 * Neither path is proven here: the test machine has no sleep state.
 */
#include <windows.h>
#include <stdio.h>

#include "smbc.h"

#define SMBC_POWER_POLL_MS      2000
#define SMBC_POWER_GAP_MS       8000     /* longer than a sleep: the machine was away */

static HANDLE g_Thread = NULL;
static volatile LONG g_Stop = 0;

/* both ends of a sleep look the same to the engine: every context is dead, drop them all */
VOID
SmbcPowerEventHandler(DWORD EventType, PVOID EventData)
{
    UNREFERENCED_PARAMETER(EventData);

    switch (EventType)
    {
    case PBT_APMSUSPEND:
        SmbcLog("smbc: power: suspending: dropping every session\n");
        SmbcLinkDropAll("suspend");
        break;
    case PBT_APMRESUMEAUTOMATIC:
    case PBT_APMRESUMESUSPEND:
        SmbcLog("smbc: power: resumed: dropping every session, the next request reconnects\n");
        SmbcLinkDropAll("resume");
        break;
    default:
        SmbcLog("smbc: power: event %08lX ignored\n", EventType);
        break;
    }
}

static DWORD WINAPI
SmbcPowerThread(PVOID Unused)
{
    ULONGLONG Last = GetTickCount64();
    ULONGLONG LastUnbiased = 0, Now, Unbiased, SleptMs;
    DWORD Slept = 0;

    UNREFERENCED_PARAMETER(Unused);
    QueryUnbiasedInterruptTime(&LastUnbiased);
    while (!g_Stop)
    {
        Sleep(SMBC_POWER_POLL_MS);
        if (g_Stop)
            break;
        Now = GetTickCount64();
        QueryUnbiasedInterruptTime(&Unbiased);
        if (Now - Last > SMBC_POWER_GAP_MS)
        {
            SleptMs = (Now - Last) - (Unbiased - LastUnbiased) / 10000;
            if (SleptMs > SMBC_POWER_GAP_MS)
            {
                Slept++;
                SmbcLog("smbc: power: the machine was away for %lu ms (sleep number %lu): dropping every session\n",
                        (ULONG)SleptMs, Slept);
                SmbcLinkDropAll("resume from sleep");
            }
        }
        Last = Now;
        LastUnbiased = Unbiased;
    }
    return 0;
}

VOID
SmbcPowerStart(VOID)
{
    HANDLE Thread;

    g_Stop = 0;
    Thread = CreateThread(NULL, 0, SmbcPowerThread, NULL, 0, NULL);
    if (Thread == NULL)
    {
        SmbcLog("smbc: power: cannot start the sleep watcher, error %lu\n", GetLastError());
        return;
    }
    g_Thread = Thread;
    SmbcLog("smbc: power: SERVICE_ACCEPT_POWEREVENT taken; the sleep watcher polls every %d ms\n", SMBC_POWER_POLL_MS);
}

VOID
SmbcPowerStop(VOID)
{
    HANDLE Thread = g_Thread;

    g_Thread = NULL;
    if (Thread == NULL)
        return;
    InterlockedExchange(&g_Stop, 1);
    if (WaitForSingleObject(Thread, SMBC_POWER_POLL_MS * 4) != WAIT_OBJECT_0)
        SmbcLog("smbc: power: the sleep watcher did not stop\n");
    CloseHandle(Thread);
}
