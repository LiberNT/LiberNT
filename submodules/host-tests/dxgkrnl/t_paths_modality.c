/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The window manager's path set query takes the set as its second argument and finds no persisted topology
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/directx/dxgkrnl/w32kcallouts.c"
#include <hostrt.h>

static LONG AdapterQueries;

ULONG DxgkReferenceStartedAdapters(PDXGKRNL_ADAPTER *Adapters, ULONG Capacity)
{
    (void)Adapters; (void)Capacity;
    AdapterQueries++;
    return 0;
}

int main(void)
{
    static UCHAR Buffer[DXGKP_PATHS_MODALITY_HEADER_SIZE + 8 * DXGKP_PATH_MODALITY_SIZE];
    PDXGKP_PATHS_MODALITY Paths = (PDXGKP_PATHS_MODALITY)Buffer;
    USHORT Context[4] = { 8, 0, 0, 0 };
    LONG Status;

    Paths->Count = 8;
    Paths->Capacity = 8;
    /* The engine's first query at session start: flags 0x1000040, the set, a context, then a scalar 1 */
    Status = DxgkpHandOverGetPathsModality(0x1000040, Paths, Context, 1, 0);
    HOST_CHECK_MSG(Status == STATUS_UNSUCCESSFUL, "a persisted-topology query with none persisted answers %#x", (unsigned)Status);
    HOST_CHECK_MSG(Paths->Count == 0, "the set reports %u paths", Paths->Count);
    HOST_CHECK_MSG(Paths->Capacity == 8, "the capacity stays %u", Paths->Capacity);
    HOST_CHECK_MSG(AdapterQueries == 0, "the persisted query reads no adapter");

    Paths->Count = 8;
    Status = DxgkpHandOverGetPathsModality(0x10000000, Paths, Context, (ULONG_PTR)Paths, 0);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS, "the current-topology query answers %#x", (unsigned)Status);
    HOST_CHECK_MSG(Paths->Count == 0, "no started adapter gives %u paths", Paths->Count);
    HOST_CHECK(AdapterQueries == 1);

    Status = DxgkpHandOverGetPathsModality(0x10000000, NULL, Context, 1, 0);
    HOST_CHECK_MSG(Status == STATUS_INVALID_PARAMETER, "no set answers %#x", (unsigned)Status);
    HOST_CHECK(KeGetCurrentIrql() == PASSIVE_LEVEL);
    return HOST_CHECK_DONE();
}
