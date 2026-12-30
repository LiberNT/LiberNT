/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     A hive is written with hard errors off, as the registry lock is held and nobody may have to answer
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntos/config/cmhivemgr.c"
#include <hostrt.h>

BOOLEAN CmpNoWrite, CmpFlushOnLockRelease;
static CMHIVE Hive;
static BOOLEAN HardErrors, Works;
static ULONG FlusherLocks, Writes;

BOOLEAN NTAPI IoSetThreadHardErrorMode(BOOLEAN EnableHardErrors)
{
    BOOLEAN Previous = HardErrors;

    HardErrors = EnableHardErrors;
    return Previous;
}

static BOOLEAN Write(VOID)
{
    HOST_CHECK(FlusherLocks == 1);
    HOST_CHECK_MSG(!HardErrors, "a failed write would wait for an answer with the registry held");
    Writes++;
    return Works;
}

BOOLEAN NTAPI CmpTestRegistryLock(VOID) { return TRUE; }
BOOLEAN NTAPI CmpTestRegistryLockExclusive(VOID) { return FALSE; }
VOID NTAPI CmpLockRegistry(VOID) {}
VOID NTAPI CmpUnlockRegistry(VOID) {}
VOID NTAPI CmpBeginStarveWriters(VOID) {}
VOID NTAPI CmpEndStarveWriters(VOID) {}
VOID NTAPI CmpLockHiveFlusherExclusive(PCMHIVE CmHive) { HOST_CHECK(CmHive == &Hive && FlusherLocks == 0); FlusherLocks++; }
VOID NTAPI CmpUnlockHiveFlusher(PCMHIVE CmHive) { HOST_CHECK(CmHive == &Hive && FlusherLocks == 1); FlusherLocks--; }
VOID CMAPI HvReturnCapturedDirtyVector(PHHIVE RegistryHive) { (void)RegistryHive; }
BOOLEAN CMAPI HvReconcileHive(PHHIVE RegistryHive) { (void)RegistryHive; return Write(); }
BOOLEAN CMAPI HvSyncHive(PHHIVE RegistryHive) { (void)RegistryHive; return Write(); }
BOOLEAN CMAPI HvWriteLogFlush(PHHIVE RegistryHive, PHV_LOG_FLUSH Flush) { (void)RegistryHive; (void)Flush; return Write(); }
VOID CMAPI HvFinishLogFlush(PHHIVE RegistryHive, PHV_LOG_FLUSH Flush, BOOLEAN Written) { (void)RegistryHive; (void)Flush; (void)Written; }

BOOLEAN CMAPI HvCaptureLogFlush(PHHIVE RegistryHive, PHV_LOG_FLUSH Flush)
{
    (void)RegistryHive;
    Flush->Buffer = (PUCHAR)&Hive;
    return TRUE;
}

static VOID Check(NTSTATUS Status, BOOLEAN Before)
{
    HOST_CHECK(Status == (Works ? STATUS_SUCCESS : STATUS_REGISTRY_IO_FAILED));
    HOST_CHECK(Writes == 1 && FlusherLocks == 0);
    HOST_CHECK_MSG(HardErrors == Before, "the thread does not get its hard error mode back");
    HOST_CHECK(Hive.DiskFileBad == !Works);
    Writes = 0;
}

int main(void)
{
    ULONG i;

    for (i = 0; i < 4; i++)
    {
        BOOLEAN Before = i & 1;

        RtlZeroMemory(&Hive, sizeof(Hive));
        Hive.ReferenceCount = 1;
        Hive.FileHandles[HFILE_TYPE_PRIMARY] = (HANDLE)0x10;
        Hive.Hive.DirtyCount = 1;
        Works = i >> 1;
        HardErrors = Before;

        Check(CmpLazyFlushHive(&Hive), Before);
        Check(CmpLazyFlushHive(&Hive), Before);
        Check(CmpFlushHiveToDisk(&Hive, FALSE), Before);
        Check(CmpFlushHiveToDisk(&Hive, TRUE), Before);
    }
    return HOST_CHECK_DONE();
}
