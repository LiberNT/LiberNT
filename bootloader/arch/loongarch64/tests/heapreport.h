/*
 * PROJECT:     LiberNT Native API tests
 * LICENSE:     GPL-3.0 (https://spdx.org/licenses/GPL-3.0)
 * PURPOSE:     Compare the native heap walk with the NVS allocation records
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

typedef struct _KI_HEAP_REPORT
{
    ULONG64 Heap;
    ULONG64 FrontEnd;
    ULONG64 Reserve;
    ULONG64 Commit;
    ULONG64 Bytes;
} KI_HEAP_REPORT;

C_ASSERT(sizeof(KI_HEAP_REPORT) == 5 * sizeof(ULONG64));
