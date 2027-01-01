/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Read and replace the cached security of a key only under the security lock of its hive
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntos/config/cmkeysecurity.c"
#include <hostrt.h>

BOOLEAN CmpRegistryLockCreated = TRUE;

static ULONG Shared, Exclusive, SharedTaken, ExclusiveTaken, Lookups, Notified;
static CMHIVE TestHive;
static CM_KEY_CONTROL_BLOCK Kcb;
static CM_KEY_NODE Node;
static CM_KEY_SECURITY SecurityCell;
static CM_KEY_SECURITY_CACHE Entry;

BOOLEAN NTAPI CmpTestRegistryLock(VOID) { return TRUE; }
BOOLEAN NTAPI CmpTestRegistryLockExclusive(VOID) { return FALSE; }
VOID NTAPI CmpLockHiveSecurityShared(PHHIVE Hive) { HOST_CHECK(!Shared && !Exclusive); Shared++; SharedTaken++; }
VOID NTAPI CmpUnlockHiveSecurityShared(PHHIVE Hive) { HOST_CHECK(Shared == 1); Shared--; }
VOID NTAPI CmpLockHiveSecurity(PHHIVE Hive) { HOST_CHECK(!Shared && !Exclusive); Exclusive++; ExclusiveTaken++; }
VOID NTAPI CmpUnlockHiveSecurity(PHHIVE Hive) { HOST_CHECK(Exclusive == 1); Exclusive--; }

static PCELL_DATA CMAPI
GetCell(PHHIVE Hive, HCELL_INDEX Cell)
{
    HOST_CHECK(Hive == &TestHive.Hive && (Cell == 7 || Cell == 42));
    return Cell == 7 ? (PCELL_DATA)&Node : (PCELL_DATA)&SecurityCell;
}

BOOLEAN CMAPI HvMarkCellDirty(PHHIVE Hive, HCELL_INDEX Cell, BOOLEAN HoldingLock) { return TRUE; }
HCELL_INDEX NTAPI CmpHiveSecurityAnchor(PHHIVE Hive) { return 42; }
VOID NTAPI CmpTouchKey(PHHIVE Hive, HCELL_INDEX Cell) { HOST_CHECK(Cell == 7); }

/* Looking an entry up may add it to the cache */
PCM_KEY_SECURITY_CACHE NTAPI
CmpGetSecurityCacheEntry(PCMHIVE Hive, HCELL_INDEX Cell)
{
    HOST_CHECK(Hive == &TestHive && Cell == 42);
    HOST_CHECK_MSG(Exclusive == 1, "the cache is changed without the exclusive security lock");
    Lookups++;
    return &Entry;
}

/* The cell of the key is replaced here, and the cached entry follows under the same lock */
HCELL_INDEX NTAPI
CmpFindSecurityCellByDescriptor(PCMHIVE Hive, HSTORAGE_TYPE StorageType, PSECURITY_DESCRIPTOR Descriptor, ULONG Length)
{
    HOST_CHECK_MSG(Exclusive == 1, "the security cell is looked up without the exclusive security lock");
    return 42;
}

NTSTATUS NTAPI CmpTransPrepareWrite(PCM_KEY_BODY Body) { return STATUS_SUCCESS; }

VOID NTAPI
CmpReportNotify(PCM_KEY_CONTROL_BLOCK Key, PHHIVE Hive, HCELL_INDEX Cell, ULONG Filter)
{
    HOST_CHECK(Key == &Kcb && Filter == REG_NOTIFY_CHANGE_SECURITY && !Shared && !Exclusive);
    Notified++;
}

ULONG NTAPI RtlLengthSecurityDescriptor(PSECURITY_DESCRIPTOR Descriptor) { return sizeof(SECURITY_DESCRIPTOR_RELATIVE); }

NTSTATUS NTAPI
SeSetSecurityDescriptorInfoEx(PVOID Object, PSECURITY_INFORMATION Information, PSECURITY_DESCRIPTOR Modification,
                              PSECURITY_DESCRIPTOR *Descriptor, ULONG AutoInherit, POOL_TYPE Type, PGENERIC_MAPPING Mapping)
{
    HOST_CHECK(!Shared && !Exclusive);
    return STATUS_SUCCESS;
}

static VOID
Reset(PCM_KEY_SECURITY_CACHE Cached)
{
    RtlZeroMemory(&Kcb, sizeof(Kcb));
    RtlZeroMemory(&SecurityCell, sizeof(SecurityCell));
    TestHive.Hive.GetCellRoutine = GetCell;
    Node.Security = 42;
    Kcb.KeyHive = &TestHive.Hive;
    Kcb.KeyCell = 7;
    Kcb.CachedSecurity = Cached;
    Shared = Exclusive = SharedTaken = ExclusiveTaken = Lookups = Notified = 0;
}

int
main(void)
{
    PSECURITY_DESCRIPTOR Descriptor = NULL;
    SECURITY_INFORMATION Information = 0;
    CM_KEY_BODY Body = {0};

    Reset(NULL);
    HOST_CHECK(CmpGetKeySecurityDescriptor(&Kcb, &Descriptor) == STATUS_SUCCESS);
    HOST_CHECK(Descriptor == &Entry.Descriptor && Kcb.CachedSecurity == &Entry && Lookups == 1);
    HOST_CHECK(SharedTaken == 1 && ExclusiveTaken == 1 && !Shared && !Exclusive);

    Reset(&Entry);
    HOST_CHECK(CmpGetKeySecurityDescriptor(&Kcb, &Descriptor) == STATUS_SUCCESS);
    HOST_CHECK(Descriptor == &Entry.Descriptor && Lookups == 0);
    HOST_CHECK(SharedTaken == 1 && ExclusiveTaken == 0 && !Shared);

    /* A caller that holds the lock already keeps it */
    Reset(NULL);
    Exclusive = 1;
    HOST_CHECK(CmpGetKeySecurityDescriptorInternal(&Kcb, &Descriptor, TRUE) == STATUS_SUCCESS);
    HOST_CHECK(Lookups == 1 && SharedTaken == 0 && ExclusiveTaken == 0 && Exclusive == 1);

    Reset(&Entry);
    Body.KeyControlBlock = &Kcb;
    HOST_CHECK(CmpSetSecurityDescriptor(&Body, &Information, &Entry.Descriptor, PagedPool, NULL) == STATUS_SUCCESS);
    HOST_CHECK(Lookups == 1 && Kcb.CachedSecurity == &Entry && SecurityCell.ReferenceCount == 1);
    HOST_CHECK(ExclusiveTaken == 1 && !Exclusive && !Shared && Notified == 1);
    return HOST_CHECK_DONE();
}
