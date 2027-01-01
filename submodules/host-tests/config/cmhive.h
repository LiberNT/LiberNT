/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     What the registry library needs from the kernel to work on a hive in memory
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

static ULONG HiveReaders, HiveWriters, HiveSecurityLocks;
BOOLEAN CmpSelfHeal = TRUE;
ULONG CmpBootType;
PCMHIVE CmiVolatileHive;

BOOLEAN CMAPI HvLockHiveReader(PHHIVE Hive) { HOST_CHECK(!HiveWriters); HiveReaders++; return TRUE; }
VOID CMAPI HvUnlockHiveReader(PHHIVE Hive, BOOLEAN Acquired) { HOST_CHECK(Acquired && HiveReaders); HiveReaders--; }
VOID CMAPI HvLockHiveWriter(PHHIVE Hive) { HOST_CHECK(!HiveWriters && !HiveReaders); HiveWriters++; }
VOID CMAPI HvUnlockHiveWriter(PHHIVE Hive) { HOST_CHECK(HiveWriters == 1); HiveWriters--; }
VOID NTAPI CmpLockHiveSecurity(PHHIVE Hive) { HOST_CHECK(!HiveSecurityLocks); HiveSecurityLocks++; }
VOID NTAPI CmpUnlockHiveSecurity(PHHIVE Hive) { HOST_CHECK(HiveSecurityLocks == 1); HiveSecurityLocks--; }
VOID NTAPI CmpRemoveFromSecurityCache(PHHIVE Hive, HCELL_INDEX SecurityCell) { }
VOID NTAPI CmpLazyFlush(VOID) { }
BOOLEAN NTAPI CmpFileSetSize(PHHIVE Hive, ULONG FileType, ULONG FileSize, ULONG OldFileSize) { return TRUE; }
