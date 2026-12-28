/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Graphics requests of programs wait while an adapter saves its memory for a sleep
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#define __MINGW_ATTRIB_UNUSED __attribute__((unused))
#include "drivers/directx/dxgkrnl/d3dkmt.c"
#include <hostrt.h>

static DXGKRNL_ADAPTER First, Second;
static ULONG Waits;
static BOOLEAN HoldWhileEntering;

/* A request reads its process after it took its slot and before it looks whether it has to wait */
HANDLE NTAPI PsGetCurrentProcessId(VOID)
{
    if (HoldWhileEntering)
    {
        HoldWhileEntering = FALSE;
        DxgkKmtHoldRequests(&First, TRUE);
        HOST_CHECK_MSG(DxgkKmtIoctlsInFlight(), "the sleep does not see a request that has already entered");
    }
    return (HANDLE)4;
}

NTSTATUS KeWaitForSingleObject(PVOID Object, KWAIT_REASON Reason, KPROCESSOR_MODE Mode, BOOLEAN Alertable, PLARGE_INTEGER Timeout)
{
    HOST_CHECK(Object == &DxgkpKmtRequestsOpen && Timeout == NULL);
    HOST_CHECK_MSG(!DxgkKmtIoctlsInFlight(), "a waiting request counts as running");
    HOST_CHECK(!KeReadStateEvent(&DxgkpKmtRequestsOpen));
    Waits++;
    if (Second.KmtRequestsHeld)
    {
        DxgkKmtHoldRequests(&Second, FALSE);
        HOST_CHECK_MSG(!KeReadStateEvent(&DxgkpKmtRequestsOpen), "one adapter is back and the other still sleeps");
    }
    DxgkKmtHoldRequests(&First, FALSE);
    HOST_CHECK_MSG(KeReadStateEvent(&DxgkpKmtRequestsOpen), "every adapter is back and requests still wait");
    return STATUS_SUCCESS;
}

static VOID Request(const char *Name, ULONG ExpectedWaits)
{
    DXGKP_KMT_REQUEST Call = {0};

    Waits = 0;
    Call.RequestorMode = UserMode;
    HOST_CHECK(DxgkpDispatchKmtRequest(&Call) == STATUS_NOT_SUPPORTED);
    HOST_CHECK_MSG(Waits == ExpectedWaits, "%s: waited %u times", Name, (unsigned)Waits);
    HOST_CHECK_MSG(!DxgkKmtIoctlsInFlight() && DxgkpKmtHolders == 0, "%s: something is left behind", Name);
}

int main(void)
{
    DxgkKmtInitializeHold();
    Request("no sleep", 0);

    DxgkKmtHoldRequests(&First, TRUE);
    Request("one adapter sleeps", 1);

    DxgkKmtHoldRequests(&First, TRUE);
    DxgkKmtHoldRequests(&First, TRUE);
    DxgkKmtHoldRequests(&Second, TRUE);
    Request("two adapters sleep", 1);

    DxgkKmtHoldRequests(&First, FALSE);
    Request("released without a hold", 0);

    HoldWhileEntering = TRUE;
    Request("the sleep starts while a request enters", 1);
    return HOST_CHECK_DONE();
}
