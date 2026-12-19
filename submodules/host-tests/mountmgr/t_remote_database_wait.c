/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A contended remote database wait is ready to wait seven minutes instead of ending at once
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/storage/mountmgr/database.c"
#include <hostrt.h>

#define MINUTE (60 * 1000 * 1000 * 10LL)

static const LONGLONG Now = 133000000000000000LL; /* A system time in 2022 */
static DEVICE_EXTENSION DeviceExtension;
static PVOID WaitedObject, ReleasedObject;
static LONGLONG End, Released;
static NTSTATUS WaitAnswer;

NTSTATUS NTAPI KeWaitForSingleObject(PVOID Object, KWAIT_REASON WaitReason, KPROCESSOR_MODE WaitMode, BOOLEAN Alertable,
                                     PLARGE_INTEGER Timeout)
{
    LONGLONG Interval = Timeout->QuadPart;

    UNREFERENCED_PARAMETER(WaitReason);
    UNREFERENCED_PARAMETER(WaitMode);
    UNREFERENCED_PARAMETER(Alertable);

    WaitedObject = Object;
    /* The semaphore stays taken, so the wait ends when the timeout does: a negative one is an interval from now, a positive one a system time */
    if (Interval >= 0)
        Interval -= Now;
    else
        Interval = -Interval;
    End = Interval > 0 ? Now + Interval : 0;
    return End ? WaitAnswer : STATUS_TIMEOUT;
}

LONG NTAPI KeReleaseSemaphore(PRKSEMAPHORE Semaphore, KPRIORITY Increment, LONG Adjustment, BOOLEAN Wait)
{
    UNREFERENCED_PARAMETER(Increment);
    UNREFERENCED_PARAMETER(Wait);

    ReleasedObject = Semaphore;
    Released = Adjustment;
    return 0;
}

int main(void)
{
    /* Released while the caller waits */
    WaitAnswer = STATUS_SUCCESS;
    HOST_CHECK(WaitForRemoteDatabaseSemaphore(&DeviceExtension) == STATUS_SUCCESS);
    HOST_CHECK(WaitedObject == &DeviceExtension.RemoteDatabaseLock);
    HOST_CHECK_MSG(End - Now == 7 * MINUTE, "a contended wait %s", End ? "is shorter than seven minutes" : "ends at once");

    /* Nothing releases it before the timeout */
    WaitAnswer = STATUS_TIMEOUT;
    HOST_CHECK(WaitForRemoteDatabaseSemaphore(&DeviceExtension) == STATUS_IO_TIMEOUT);
    HOST_CHECK_MSG(End - Now == 7 * MINUTE, "a contended wait %s", End ? "is shorter than seven minutes" : "ends at once");

    /* What the wait took is what a holder releases */
    ReleasedObject = NULL;
    Released = 0;
    ReleaseRemoteDatabaseSemaphore(&DeviceExtension);
    HOST_CHECK(ReleasedObject == &DeviceExtension.RemoteDatabaseLock && Released == 1);

    return HOST_CHECK_DONE();
}
