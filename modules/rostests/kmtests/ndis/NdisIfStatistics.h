/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Interface statistics miniport test protocol
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#define IF_STATS_MODE L"InterfaceStatistics"
#define IF_STATS_MAC { 0x02, 0x00, 0x4E, 0x44, 0x49, 0x53 }
#define IF_STATS_RX 0x100000011ULL
#define IF_STATS_TX 0x200000017ULL
#define IF_STATS_SAMPLE CTL_CODE(FILE_DEVICE_UNKNOWN, 0x800, METHOD_BUFFERED, FILE_READ_ACCESS)

typedef struct _IF_STATS_COUNTS
{
    ULONG Statistics;
    ULONG XmitError;
    ULONG RcvError;
    ULONG XmitOk;
    ULONG RcvOk;
    ULONG Other;
    ULONG WorkerStatistics;
    ULONG WorkerOther;
} IF_STATS_COUNTS;
