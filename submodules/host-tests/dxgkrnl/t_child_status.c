/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Initial child connection is queried for polled and interruptible outputs even when the miniport reports connection changes
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "drivers/directx/dxgkrnl/child_core.c"
#include <hostrt.h>

int main(void)
{
    HOST_CHECK_MSG(!DxgkChildConnectionFromStatusQuery(HpdAwarenessUninitialized), "an uninitialized child needs no status query");
    HOST_CHECK_MSG(!DxgkChildConnectionFromStatusQuery(HpdAwarenessAlwaysConnected), "an always-connected child needs no status query");
    HOST_CHECK_MSG(!DxgkChildConnectionFromStatusQuery(HpdAwarenessNone), "a child without HPD needs no status query");
    HOST_CHECK_MSG(DxgkChildConnectionFromStatusQuery(HpdAwarenessPolled), "a polled output needs its initial status queried");
    HOST_CHECK_MSG(DxgkChildConnectionFromStatusQuery(HpdAwarenessInterruptible), "an interruptible output needs its initial status queried");
    return HOST_CHECK_DONE();
}
