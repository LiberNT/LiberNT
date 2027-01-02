/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A registry change made while the recovered system hive is written back stays marked for the next flush
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntos/config/cmstartup.c"
#include <hostrt.h>

#define BLOCKS 64
#define CHANGED_BLOCK 3
#define PRIMARY_FILE ((HANDLE)0x10)
#define LOG_FILE ((HANDLE)0x20)

static CMHIVE SystemHive;
static HBASE_BLOCK BaseBlock;
static ULONG Dirty[BLOCKS / 32];
static ULONG RegistryLocks, FlusherLocks, Starving, Syncs, Changes;
static BOOLEAN SyncResult, WriterWaits;

static VOID ChangeRegistry(VOID)
{
    Changes++;
    WriterWaits = FALSE;
    RtlSetBits(&SystemHive.Hive.DirtyVector, CHANGED_BLOCK, 1);
    SystemHive.Hive.DirtyCount++;
}

VOID NTAPI CmpLockRegistry(VOID)
{
    HOST_CHECK_MSG(FlusherLocks == 0, "the registry lock is taken after the flusher lock");
    RegistryLocks++;
}

VOID NTAPI CmpUnlockRegistry(VOID)
{
    HOST_CHECK(RegistryLocks != 0);
    if (--RegistryLocks == 0 && WriterWaits)
        ChangeRegistry();
}

VOID NTAPI CmpLockHiveFlusherExclusive(PCMHIVE Hive) { HOST_CHECK(Hive == &SystemHive && FlusherLocks == 0); FlusherLocks++; }
VOID NTAPI CmpUnlockHiveFlusher(PCMHIVE Hive) { HOST_CHECK(Hive == &SystemHive && FlusherLocks == 1); FlusherLocks--; }
BOOLEAN NTAPI CmpTestRegistryLock(VOID) { return RegistryLocks != 0; }
VOID NTAPI CmpBeginStarveWriters(VOID) { Starving++; }
VOID NTAPI CmpEndStarveWriters(VOID) { HOST_CHECK(Starving != 0); Starving--; }

NTSTATUS NTAPI CmpOpenHiveFiles(PCUNICODE_STRING BaseName, PCWSTR Extension, PHANDLE Primary, PHANDLE Log, PULONG PrimaryDisposition,
                                PULONG LogDisposition, BOOLEAN CreateAllowed, BOOLEAN MarkAsSystemHive, BOOLEAN NoBuffering,
                                BOOLEAN OpenIf, PULONG ClusterSize)
{
    *Primary = PRIMARY_FILE;
    *Log = LOG_FILE;
    return STATUS_SUCCESS;
}

/* The block a writer wants to change is already on its way to the disk when the writer comes */
BOOLEAN CMAPI HvSyncHiveFromRecover(PHHIVE Hive)
{
    HOST_CHECK(Hive == &SystemHive.Hive);
    HOST_CHECK(RtlNumberOfSetBits(&Hive->DirtyVector) == BLOCKS);
    HOST_CHECK_MSG(FlusherLocks == 1, "a lazy flush may run beside the write of the recovered hive");
    Syncs++;
    if (RegistryLocks != 0)
        WriterWaits = TRUE;
    else
        ChangeRegistry();
    return SyncResult;
}

static VOID Attach(ULONG BootRecover, BOOLEAN Result)
{
    static const UNICODE_STRING FileName = RTL_CONSTANT_STRING(L"SYSTEM");

    RtlZeroMemory(&SystemHive, sizeof(SystemHive));
    RtlZeroMemory(Dirty, sizeof(Dirty));
    BaseBlock.BootRecover = BootRecover;
    SystemHive.Hive.BaseBlock = &BaseBlock;
    RtlInitializeBitMap(&SystemHive.Hive.DirtyVector, Dirty, BLOCKS);
    Syncs = Changes = 0;
    WriterWaits = FALSE;
    SyncResult = Result;

    HOST_CHECK(CmpAttachHiveFile(&SystemHive, &FileName) == STATUS_SUCCESS);
    HOST_CHECK(RegistryLocks == 0 && FlusherLocks == 0 && Starving == 0);
    HOST_CHECK(SystemHive.FileHandles[HFILE_TYPE_PRIMARY] == PRIMARY_FILE);
    HOST_CHECK(SystemHive.FileHandles[HFILE_TYPE_LOG] == LOG_FILE);
}

int main(void)
{
    Attach(HBOOT_BOOT_RECOVERED_BY_HIVE_LOG, TRUE);
    HOST_CHECK(Syncs == 1 && Changes == 1);
    HOST_CHECK_MSG(RtlCheckBit(&SystemHive.Hive.DirtyVector, CHANGED_BLOCK), "the change is not marked, no log will hold it");
    HOST_CHECK(RtlNumberOfSetBits(&SystemHive.Hive.DirtyVector) == 1);
    HOST_CHECK(SystemHive.Hive.DirtyCount == 1);
    HOST_CHECK(BaseBlock.BootRecover == HBOOT_NO_BOOT_RECOVER);

    Attach(HBOOT_BOOT_RECOVERED_BY_HIVE_LOG, FALSE);
    HOST_CHECK(Syncs == 1 && Changes == 1);
    HOST_CHECK(RtlNumberOfSetBits(&SystemHive.Hive.DirtyVector) == BLOCKS);
    HOST_CHECK(BaseBlock.BootRecover == HBOOT_BOOT_RECOVERED_BY_HIVE_LOG);

    Attach(HBOOT_NO_BOOT_RECOVER, TRUE);
    HOST_CHECK(Syncs == 0 && RtlNumberOfSetBits(&SystemHive.Hive.DirtyVector) == 0);
    return HOST_CHECK_DONE();
}
