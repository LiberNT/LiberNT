/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Filter manager stability test declarations
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */

#ifndef _KMTEST_FLTSTAB_H_
#define _KMTEST_FLTSTAB_H_

#define IOCTL_FLTSTAB_REGISTER      1
#define IOCTL_FLTSTAB_ARM           2
#define IOCTL_FLTSTAB_CHECK         3
#define IOCTL_FLTSTAB_UNREGISTER    4

#define FLTSTAB_FILE_NAME           L"fltstab_test.dat"

typedef struct _FLTSTAB_STATS
{
    ULONG PostCreateHits;
    ULONG RefDerefPairs;
    ULONG RefDerefImbalance;
    ULONG GenerateCalls;
    ULONG GenerateTestHits;
    ULONG GenerateCompleted;
    ULONG NestedQueries;
    ULONG MaxDepth;
    ULONG DepthAtLimit;
} FLTSTAB_STATS, *PFLTSTAB_STATS;

#endif
