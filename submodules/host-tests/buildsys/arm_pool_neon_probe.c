/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     ProcessIoCounters shaped copy out of an over-aligned EPROCESS, compiled for ARM32
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

typedef union { struct { unsigned long Low; long High; } u; long long QuadPart; } LARGE_INTEGER;
typedef struct { void *Pointers[8]; __attribute__((aligned(64))) volatile long WorkingSetCoreLock; void *ShadowMapping; } SHARED;
typedef struct { char Head[0x190]; LARGE_INTEGER Counts[6]; SHARED Vm; } PROCESS;
typedef struct { unsigned long long Counts[6]; } IO_COUNTERS;
int ReturnInformation(void *Buffer, unsigned long Length);
int QueryIoCounters(PROCESS *Process)
{
    IO_COUNTERS Io;
    Io.Counts[0] = (unsigned long long)Process->Counts[0].QuadPart;
    Io.Counts[1] = (unsigned long long)Process->Counts[1].QuadPart;
    Io.Counts[2] = (unsigned long long)Process->Counts[2].QuadPart;
    Io.Counts[3] = (unsigned long long)Process->Counts[3].QuadPart;
    Io.Counts[4] = (unsigned long long)Process->Counts[4].QuadPart;
    Io.Counts[5] = (unsigned long long)Process->Counts[5].QuadPart;
    return ReturnInformation(&Io, sizeof(Io));
}
