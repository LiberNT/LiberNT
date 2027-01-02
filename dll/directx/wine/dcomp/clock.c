/*
 * PROJECT:     LiberNT DirectComposition
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     The compositor clock functions: frame ids, frame and target statistics, boosts, clock waits and MMCSS
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdarg.h>

#define COBJMACROS
#include <ntstatus.h>
#define WIN32_NO_STATUS
#include "windef.h"
#include "winbase.h"
#include "winternl.h"
#include "dcomp.h"
#include "libernt/ntdcomp.h"

C_ASSERT(sizeof(COMPOSITION_FRAME_STATS) == sizeof(NTDCOMP_FRAME_STATS));
C_ASSERT(FIELD_OFFSET(COMPOSITION_FRAME_STATS, framePeriod) == FIELD_OFFSET(NTDCOMP_FRAME_STATS, FramePeriod));
C_ASSERT(sizeof(COMPOSITION_TARGET_ID) == sizeof(NTDCOMP_TARGET_ID));
C_ASSERT(FIELD_OFFSET(COMPOSITION_TARGET_ID, uniqueId) == FIELD_OFFSET(NTDCOMP_TARGET_ID, UniqueId));
C_ASSERT(sizeof(COMPOSITION_TARGET_STATS) == sizeof(NTDCOMP_TARGET_STATS));
C_ASSERT(FIELD_OFFSET(COMPOSITION_TARGET_STATS, presentTime) == FIELD_OFFSET(NTDCOMP_TARGET_STATS, PresentTime));
C_ASSERT(FIELD_OFFSET(COMPOSITION_TARGET_STATS, completedStats) == FIELD_OFFSET(NTDCOMP_TARGET_STATS, CompletedStats));
C_ASSERT(DCOMPOSITION_MAX_WAITFORCOMPOSITORCLOCK_OBJECTS == NTDCOMP_MAX_CLOCK_WAIT_OBJECTS);
C_ASSERT(COMPOSITION_FRAME_ID_COMPLETED == NTDCOMP_FRAME_ID_COMPLETED);

/* FIXME: the HRESULT each kernel status becomes is not measured */
static HRESULT clock_result(NTSTATUS status)
{
    return NT_SUCCESS(status) ? S_OK : HRESULT_FROM_NT(status);
}

HRESULT WINAPI DCompositionBoostCompositorClock(BOOL enable)
{
    return clock_result(NtDCompositionBoostCompositorClock(enable));
}

HRESULT WINAPI DCompositionGetFrameId(COMPOSITION_FRAME_ID_TYPE type, COMPOSITION_FRAME_ID *frame_id)
{
    return clock_result(NtDCompositionGetFrameId(type, frame_id));
}

HRESULT WINAPI DCompositionGetStatistics(COMPOSITION_FRAME_ID frame_id, COMPOSITION_FRAME_STATS *stats, UINT count,
                                         COMPOSITION_TARGET_ID *targets, UINT *actual)
{
    return clock_result(NtDCompositionGetStatistics((ULONG_PTR)frame_id, (NTDCOMP_FRAME_STATS *)stats, count,
                                                    (NTDCOMP_TARGET_ID *)targets, actual));
}

HRESULT WINAPI DCompositionGetTargetStatistics(COMPOSITION_FRAME_ID frame_id, const COMPOSITION_TARGET_ID *target,
                                               COMPOSITION_TARGET_STATS *stats)
{
    return clock_result(NtDCompositionGetTargetStatistics((ULONG_PTR)frame_id, (const NTDCOMP_TARGET_ID *)target,
                                                          (NTDCOMP_TARGET_STATS *)stats));
}

HRESULT WINAPI DwmEnableMMCSS(BOOL enable)
{
    return clock_result(NtDCompositionEnableMMCSS(enable));
}

/* The kernel's wait status is the result: the handle index, count for a clock tick, or WAIT_TIMEOUT */
DWORD WINAPI DCompositionWaitForCompositorClock(UINT count, const HANDLE *handles, DWORD timeout)
{
    NTSTATUS status = NtDCompositionWaitForCompositorClock(count, handles, timeout);

    if (NT_SUCCESS(status))
        return status;
    SetLastError(RtlNtStatusToDosError(status));
    return WAIT_FAILED;
}
