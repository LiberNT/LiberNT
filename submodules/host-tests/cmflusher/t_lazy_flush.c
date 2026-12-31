/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Retry a recovered hive behind persistent failures
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "flusher.h"

int main(void)
{
    ULONG i, Pass;

    Scenario = "a write error of one hive does not block the recovered second";
    ResetWorld();
    AddHive(0, 5, TRUE);
    AddHive(1, 5, TRUE);
    AddHive(2, 5, FALSE);
    WriteFails[0] = TRUE;
    WriteFails[1] = FALSE;
    CmpLazyFlushWorker(NULL);
    CHECK(FlushAttempts[2] + LazyAttempts[2] > 0);
    CHECK(Hives[2].Hive.DirtyCount == 0);
    CHECK(FlushAttempts[1] + LazyAttempts[1] > 0);
    CHECK(Hives[1].DiskFileBad == 0);

    CHECK(LazyAttempts[0] == 1 && LazyAttempts[1] == 1 && LazyAttempts[2] == 1);
    CHECK(Hives[0].DiskFileBad && Hives[0].Hive.DirtyCount == 5);
    CHECK(!Hives[0].ReferenceCount && !Hives[1].ReferenceCount && !Hives[2].ReferenceCount);

    Scenario = "a recovered hive behind more failing hives than the pass limit is retried";
    ResetWorld();
    for (i = 0; i < 8; i++)
    {
        AddHive(i, 5, TRUE);
        WriteFails[i] = TRUE;
    }
    AddHive(8, 5, TRUE);
    WriteFails[8] = FALSE;
    for (Pass = 0; Pass < 4; Pass++)
        CmpLazyFlushWorker(NULL);
    CHECK(FlushAttempts[8] + LazyAttempts[8] > 0);
    CHECK(Hives[8].DiskFileBad == 0);

    Scenario = "ineligible hives never consume a retry";
    ResetWorld();
    AddHive(0, 1, TRUE);
    Hives[0].Hive.HiveFlags = HIVE_VOLATILE;
    AddHive(1, 1, TRUE);
    Hives[1].Hive.HiveFlags = HIVE_NOLAZYFLUSH;
    AddHive(2, 0, TRUE);
    AddHive(3, 1, TRUE);
    CmpLazyFlushWorker(NULL);
    CHECK(!LazyAttempts[0] && !LazyAttempts[1] && !LazyAttempts[2]);
    CHECK(LazyAttempts[3] == 1 && !Hives[3].DiskFileBad);

    Scenario = "every failed hive gets a turn across full batches";
    ResetWorld();
    for (i = 0; i < 17; i++)
    {
        AddHive(i, 1, TRUE);
        WriteFails[i] = TRUE;
    }
    for (Pass = 0; Pass < 3; Pass++)
        CmpLazyFlushWorker(NULL);
    for (i = 0; i < 17; i++)
    {
        CHECK(LazyAttempts[i] >= 1 && LazyAttempts[i] <= 2);
        CHECK(!Hives[i].ReferenceCount);
    }
    return HOST_CHECK_DONE();
}
