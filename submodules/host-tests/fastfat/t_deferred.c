/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check that deferred clean retries failed or outstanding writes
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */

#include "volume.h"

static VOID CheckWorker(NTSTATUS Expected, ULONG Flushes, BOOLEAN Cleaned, BOOLEAN Retried)
{
    ULONG State;
    NTSTATUS Status;

    Status = RunCleanWorker();
    State = Volume.VcbState & VCB_STATE_FLAG_VOLUME_DIRTY;
    HOST_CHECK_MSG(Status == Expected, "status %#x, expected %#x", Status, Expected);
    HOST_CHECK_MSG(DeviceFlushes == Flushes, "%u device flushes, expected %u", DeviceFlushes, Flushes);
    HOST_CHECK_MSG(CleanMarks == Cleaned && Ejects == Cleaned && (State == 0) == Cleaned,
                   "%u clean marks, %u ejects, state %#x", CleanMarks, Ejects, Volume.VcbState);
    HOST_CHECK_MSG(HostTimerSet(&Volume.CleanVolumeTimer) == Retried, "retry timer %u, expected %u",
                   HostTimerSet(&Volume.CleanVolumeTimer), Retried);
    HOST_CHECK(DirtyMarks == 0);
}

int main(void)
{
    ResetVolume();
    DirtyData = TRUE;
    CheckWorker(STATUS_SUCCESS, 0, FALSE, TRUE);

    ResetVolume();
    FlushStatus = STATUS_IO_DEVICE_ERROR;
    CheckWorker(STATUS_SUCCESS, 1, FALSE, TRUE);

    ResetVolume();
    CheckWorker(STATUS_SUCCESS, 1, TRUE, FALSE);

    ResetVolume();
    Pending = TRUE;
    CheckWorker(STATUS_SUCCESS, 1, TRUE, FALSE);

    ResetVolume();
    FatData.ShutdownStarted = TRUE;
    CheckWorker(STATUS_SUCCESS, 0, FALSE, FALSE);

    ResetVolume();
    ShutdownDuringFlush = TRUE;
    FlushStatus = STATUS_IO_DEVICE_ERROR;
    CheckWorker(STATUS_SUCCESS, 1, FALSE, FALSE);

    ResetVolume();
    ShutdownDuringFlush = TRUE;
    CheckWorker(STATUS_SUCCESS, 1, FALSE, FALSE);

    ResetVolume();
    Volume.VcbState |= VCB_STATE_FLAG_SHUTDOWN;
    CheckWorker(STATUS_SUCCESS, 0, FALSE, FALSE);

    ResetVolume();
    RemoveEntryList(&Volume.VcbLinks);
    CheckWorker(STATUS_SUCCESS, 0, FALSE, FALSE);

    ResetVolume();
    FlushRaises = STATUS_IO_DEVICE_ERROR;
    CheckWorker(STATUS_SUCCESS, 1, FALSE, TRUE);

    ResetVolume();
    FlushRaises = STATUS_ACCESS_VIOLATION;
    CheckWorker(STATUS_ACCESS_VIOLATION, 1, FALSE, FALSE);

    ResetVolume();
    WriteStatus = STATUS_IO_DEVICE_ERROR;
    CheckWorker(STATUS_SUCCESS, 1, FALSE, TRUE);

    ResetVolume();
    UnpinRaises = STATUS_IO_DEVICE_ERROR;
    CheckWorker(STATUS_SUCCESS, 1, TRUE, FALSE);

    ResetVolume();
    UnpinRaises = STATUS_ACCESS_VIOLATION;
    CheckWorker(STATUS_ACCESS_VIOLATION, 1, TRUE, FALSE);
    return HOST_CHECK_DONE();
}
