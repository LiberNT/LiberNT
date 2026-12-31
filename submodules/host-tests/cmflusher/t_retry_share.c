/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Schedule both healthy hives and retries under sustained writes
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "flusher.h"

int main(void)
{
    ULONG i, Pass;

    Scenario = "a recovered hive progresses under steady healthy writes";
    ResetWorld();
    for (i = 0; i < 7; i++)
    {
        AddHive(i, 5, FALSE);
        WriteFails[i] = FALSE;
    }
    AddHive(7, 5, TRUE);
    WriteFails[7] = FALSE;
    Hives[7].DiskFileBad = 1;
    for (Pass = 0; Pass < 8; Pass++)
    {
        for (i = 0; i < 7; i++)
            Hives[i].Hive.DirtyCount = 5;
        CmpLazyFlushWorker(NULL);
    }
    CHECK(FlushAttempts[7] + LazyAttempts[7] > 0);
    CHECK(Hives[7].DiskFileBad == 0);

    Scenario = "a recovered second retry advances under continuous healthy writes";
    ResetWorld();
    for (i = 0; i < 7; ++i)
        AddHive(i, 5, FALSE);
    AddHive(7, 5, TRUE);
    AddHive(8, 5, TRUE);
    WriteFails[7] = TRUE;
    WriteFails[8] = FALSE;
    for (Pass = 0; Pass < 12; ++Pass)
    {
        for (i = 0; i < 7; ++i)
            Hives[i].Hive.DirtyCount = 5;
        CmpLazyFlushWorker(NULL);
    }
    CHECK(FlushAttempts[7] + LazyAttempts[7] > 0);
    CHECK(FlushAttempts[8] + LazyAttempts[8] > 0);
    CHECK(!Hives[8].DiskFileBad);
    Scenario = "a recovered hive between two healthy batches progresses";
    ResetWorld();
    for (i = 0; i < 7; i++)
    {
        AddHive(i, 5, FALSE);
        WriteFails[i] = FALSE;
    }
    AddHive(7, 5, TRUE);
    WriteFails[7] = FALSE;
    for (i = 8; i < 15; i++)
    {
        AddHive(i, 5, FALSE);
        WriteFails[i] = FALSE;
    }
    for (Pass = 0; Pass < 16; Pass++)
    {
        for (i = 0; i < 15; i++)
        {
            if (i == 7)
                continue;
            Hives[i].Hive.DirtyCount = 5;
        }
        CmpLazyFlushWorker(NULL);
    }
    CHECK(FlushAttempts[7] + LazyAttempts[7] > 0);
    CHECK(Hives[7].DiskFileBad == 0);

    Scenario = "a persistent retry cannot restart the healthy scan each pass";
    ResetWorld();
    AddHive(0, 1, TRUE);
    WriteFails[0] = TRUE;
    for (i = 1; i <= CMP_LAZY_FLUSH_HIVES; i++)
        AddHive(i, 1, FALSE);
    for (Pass = 0; Pass < 2; Pass++)
    {
        for (i = 1; i < CMP_LAZY_FLUSH_HIVES; i++)
            Hives[i].Hive.DirtyCount = 1;
        CmpLazyFlushWorker(NULL);
    }
    CHECK(LazyAttempts[0] == 2);
    CHECK(Hives[CMP_LAZY_FLUSH_HIVES].Hive.DirtyCount == 0);
    return HOST_CHECK_DONE();
}
