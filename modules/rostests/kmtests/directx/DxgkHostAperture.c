/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     dxgkrnl tests for remapping the CPU host-aperture runs a segment shows
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include <kmt_test.h>
#include "host_aperture_core.h"

#define HOST_APERTURE_TEST_MAX_CALLS 16

typedef struct _HOST_APERTURE_TEST_CALL
{
    HANDLE hAllocation;
    ULONG FirstPage;
    ULONG PageCount;
    ULONGLONG FirstSegmentPage;
} HOST_APERTURE_TEST_CALL;

typedef struct _HOST_APERTURE_TEST_STATE
{
    ULONG CallCount;
    ULONG FailCall;
    NTSTATUS FailStatus;
    HOST_APERTURE_TEST_CALL Calls[HOST_APERTURE_TEST_MAX_CALLS];
} HOST_APERTURE_TEST_STATE, *PHOST_APERTURE_TEST_STATE;

static NTSTATUS NTAPI HostApertureTestMap(
    _In_ PVOID Context,
    _In_opt_ HANDLE hAllocation,
    _In_ ULONG FirstPage,
    _In_ ULONG PageCount,
    _In_ ULONGLONG FirstSegmentPage)
{
    PHOST_APERTURE_TEST_STATE State = Context;
    ULONG Index = State->CallCount++;

    if (Index < HOST_APERTURE_TEST_MAX_CALLS)
    {
        State->Calls[Index].hAllocation = hAllocation;
        State->Calls[Index].FirstPage = FirstPage;
        State->Calls[Index].PageCount = PageCount;
        State->Calls[Index].FirstSegmentPage = FirstSegmentPage;
    }
    return Index + 1 == State->FailCall ? State->FailStatus : STATUS_SUCCESS;
}

static VOID HostApertureTestRecord(
    _Out_ PDXGK_HOST_APERTURE_RUN_RECORD Record,
    _In_ ULONG FirstPage,
    _In_ ULONG PageCount,
    _In_ ULONGLONG FirstSegmentPage,
    _In_opt_ HANDLE hAllocation)
{
    RtlZeroMemory(Record, sizeof(*Record));
    Record->FirstPage = FirstPage;
    Record->PageCount = PageCount;
    Record->FirstSegmentPage = FirstSegmentPage;
    Record->hAllocation = hAllocation;
}

static VOID HostApertureTestExpectCall(
    _In_ PHOST_APERTURE_TEST_STATE State,
    _In_ ULONG Index,
    _In_opt_ HANDLE hAllocation,
    _In_ ULONG FirstPage,
    _In_ ULONG PageCount,
    _In_ ULONGLONG FirstSegmentPage)
{
    if (Index >= State->CallCount || Index >= HOST_APERTURE_TEST_MAX_CALLS)
    {
        ok(FALSE, "call %lu was not made\n", Index);
        return;
    }
    ok(State->Calls[Index].hAllocation == hAllocation, "call %lu: allocation %p, expected %p\n",
       Index, State->Calls[Index].hAllocation, hAllocation);
    ok_eq_ulong(State->Calls[Index].FirstPage, FirstPage);
    ok_eq_ulong(State->Calls[Index].PageCount, PageCount);
    ok_eq_ulonglong(State->Calls[Index].FirstSegmentPage, FirstSegmentPage);
}

static VOID HostApertureTestRemapsLiveRuns(VOID)
{
    DXGK_HOST_APERTURE_REGISTRY Registry;
    DXGK_HOST_APERTURE_RUN_RECORD PageTable, Freed, Surface;
    HOST_APERTURE_TEST_STATE State;
    HANDLE SurfaceHandle = (HANDLE)(ULONG_PTR)0x1234;
    NTSTATUS Status;

    DxgkHostApertureCoreInitialize(&Registry);
    HostApertureTestRecord(&PageTable, 0, 3, 100, NULL);
    HostApertureTestRecord(&Freed, 3, 7, 7, (HANDLE)(ULONG_PTR)0x99);
    HostApertureTestRecord(&Surface, 20, 130, 5000, SurfaceHandle);
    DxgkHostApertureCoreInsert(&Registry, &PageTable);
    DxgkHostApertureCoreInsert(&Registry, &Freed);
    DxgkHostApertureCoreInsert(&Registry, &Surface);
    ok_eq_ulong(Registry.RunCount, 3UL);

    ok(DxgkHostApertureCoreRemove(&Registry, 3) == &Freed, "the run at window page 3 is taken out\n");
    ok(DxgkHostApertureCoreRemove(&Registry, 3) == NULL, "a run taken out is not found again\n");
    ok(DxgkHostApertureCoreRemove(&Registry, 21) == NULL, "a page inside a run does not name it\n");
    ok_eq_ulong(Registry.RunCount, 2UL);

    RtlZeroMemory(&State, sizeof(State));
    Status = DxgkHostApertureCoreMapAll(&Registry, 64, HostApertureTestMap, &State);
    ok_eq_hex(Status, STATUS_SUCCESS);
    ok_eq_ulong(State.CallCount, 4UL);
    HostApertureTestExpectCall(&State, 0, NULL, 0, 3, 100);
    HostApertureTestExpectCall(&State, 1, SurfaceHandle, 20, 64, 5000);
    HostApertureTestExpectCall(&State, 2, SurfaceHandle, 84, 64, 5064);
    HostApertureTestExpectCall(&State, 3, SurfaceHandle, 148, 2, 5128);
    ok_eq_ulong(Registry.RunCount, 2UL);

    RtlZeroMemory(&State, sizeof(State));
    State.FailCall = 2;
    State.FailStatus = STATUS_IO_DEVICE_ERROR;
    Status = DxgkHostApertureCoreMapAll(&Registry, 64, HostApertureTestMap, &State);
    ok_eq_hex(Status, STATUS_IO_DEVICE_ERROR);
    ok_eq_ulong(State.CallCount, 4UL);
    HostApertureTestExpectCall(&State, 3, SurfaceHandle, 148, 2, 5128);

    ok(DxgkHostApertureCorePop(&Registry) == &PageTable, "the oldest run is popped first\n");
    ok(DxgkHostApertureCorePop(&Registry) == &Surface, "the next run is popped next\n");
    ok(DxgkHostApertureCorePop(&Registry) == NULL, "an empty registry pops nothing\n");
    ok_eq_ulong(Registry.RunCount, 0UL);

    RtlZeroMemory(&State, sizeof(State));
    Status = DxgkHostApertureCoreMapAll(&Registry, 64, HostApertureTestMap, &State);
    ok_eq_hex(Status, STATUS_SUCCESS);
    ok_eq_ulong(State.CallCount, 0UL);
}

static VOID HostApertureTestInvalidParameters(VOID)
{
    DXGK_HOST_APERTURE_REGISTRY Registry;
    HOST_APERTURE_TEST_STATE State;

    DxgkHostApertureCoreInitialize(&Registry);
    RtlZeroMemory(&State, sizeof(State));
    ok_eq_hex(DxgkHostApertureCoreMapAll(NULL, 64, HostApertureTestMap, &State), STATUS_INVALID_PARAMETER);
    ok_eq_hex(DxgkHostApertureCoreMapAll(&Registry, 0, HostApertureTestMap, &State), STATUS_INVALID_PARAMETER);
    ok_eq_hex(DxgkHostApertureCoreMapAll(&Registry, 64, NULL, &State), STATUS_INVALID_PARAMETER);
    ok_eq_ulong(State.CallCount, 0UL);
}

START_TEST(DxgkHostAperture)
{
    HostApertureTestRemapsLiveRuns();
    HostApertureTestInvalidParameters();
}
