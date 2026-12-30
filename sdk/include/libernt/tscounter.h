/*
 * PROJECT:     LiberNT
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Terminal server counters of winsta.dll (MS-TSTS 2.2.2.17)
 * COPYRIGHT:   Copyright 2026 mikuta0407 <mikuta0407@mikuta0407.net>
 */

#pragma once

#define TERMSRV_TOTAL_SESSIONS               0x01
#define TERMSRV_DISC_SESSIONS                0x02
#define TERMSRV_RECON_SESSIONS               0x03
#define TERMSRV_CURRENT_ACTIVE_SESSIONS      0x04
#define TERMSRV_CURRENT_DISC_SESSIONS        0x05
#define TERMSRV_PENDING_SESSIONS             0x06
#define TERMSRV_SUCC_TOTAL_LOGONS            0x07
#define TERMSRV_SUCC_LOCAL_LOGONS            0x08
#define TERMSRV_SUCC_REMOTE_LOGONS           0x09
#define TERMSRV_SUCC_SESSION0_LOGONS         0x0A
#define TERMSRV_CURRENT_TERMINATING_SESSIONS 0x0B
#define TERMSRV_CURRENT_LOGGEDON_SESSIONS    0x0C

typedef struct _TS_COUNTER_HEADER
{
    DWORD dwCounterID;
    BOOLEAN bResult;
} TS_COUNTER_HEADER, *PTS_COUNTER_HEADER;

typedef struct _TS_COUNTER
{
    TS_COUNTER_HEADER counterHead;
    DWORD dwValue;
    LARGE_INTEGER startTime;
} TS_COUNTER, *PTS_COUNTER;

BOOLEAN WINAPI WinStationGetTermSrvCountersValue(HANDLE hServer, ULONG dwEntries, PTS_COUNTER pCounter);
