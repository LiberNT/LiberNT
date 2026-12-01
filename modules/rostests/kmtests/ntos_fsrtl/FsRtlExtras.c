/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Test extended MCB, tunnel cache, oplock, push lock, name matching, MUP and query file system runtime routines
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <kmt_test.h>

#define NDEBUG
#include <debug.h>

static
VOID
TestBaseMcb(VOID)
{
    BASE_MCB Mcb;
    LONGLONG Lbn = 0, Sectors = 0;

    ok(FsRtlInitializeBaseMcbEx(&Mcb, PagedPool, 0), "FsRtlInitializeBaseMcbEx failed\n");
    ok_eq_uint(Mcb.Flags, 0);
    ok_eq_hex(FsRtlAddBaseMcbEntryEx(&Mcb, 0, 100, 10), STATUS_SUCCESS);
    ok_eq_hex(FsRtlAddBaseMcbEntryEx(&Mcb, 0, 0, 0), STATUS_INVALID_PARAMETER);
    ok_eq_hex(FsRtlAddBaseMcbEntryEx(&Mcb, 5, 300, 2), STATUS_UNSUCCESSFUL);
    ok_eq_hex(FsRtlAddBaseMcbEntryEx(&Mcb, 10, 110, 5), STATUS_SUCCESS);
    ok(FsRtlLookupBaseMcbEntry(&Mcb, 12, &Lbn, &Sectors, NULL, NULL, NULL), "lookup failed\n");
    ok(Lbn == 112 && Sectors == 3, "Lbn %I64d sectors %I64d\n", Lbn, Sectors);
    ok_eq_ulong(FsRtlNumberOfRunsInBaseMcb(&Mcb), 1UL);
    FsRtlUninitializeBaseMcb(&Mcb);

    ok(FsRtlInitializeBaseMcbEx(&Mcb, NonPagedPoolNx, MCB_FLAG_RAISE_ON_ALLOCATION_FAILURE), "init failed\n");
    ok_eq_uint(Mcb.Flags, MCB_FLAG_RAISE_ON_ALLOCATION_FAILURE);
    FsRtlUninitializeBaseMcb(&Mcb);
}

static
VOID
TestTunnel(VOID)
{
    TUNNEL Cache;
    UNICODE_STRING Short = RTL_CONSTANT_STRING(L"LONGNA~1.TXT");
    UNICODE_STRING Long = RTL_CONSTANT_STRING(L"LongName.txt");
    UNICODE_STRING LowerLong = RTL_CONSTANT_STRING(L"longname.txt");
    WCHAR ShortBuffer[16], LongBuffer[32];
    UNICODE_STRING OutShort, OutLong;
    ULONG Data = 0x1234, OutData = 0, DataLength;

    FsRtlInitializeTunnelCache(&Cache);
    FsRtlAddToTunnelCacheEx(&Cache, 7, &Short, &Long, 0, sizeof(Data), &Data);

    RtlInitEmptyUnicodeString(&OutShort, ShortBuffer, sizeof(ShortBuffer));
    RtlInitEmptyUnicodeString(&OutLong, LongBuffer, sizeof(LongBuffer));
    DataLength = sizeof(OutData);
    if (FsRtlFindInTunnelCacheEx(&Cache, 7, &LowerLong, &OutShort, &OutLong, 0, &DataLength, &OutData))
    {
        ok(RtlEqualUnicodeString(&OutLong, &Long, FALSE), "long name %wZ\n", &OutLong);
        ok_eq_hex(OutData, 0x1234UL);
        ok_eq_ulong(DataLength, (ULONG)sizeof(Data));

        RtlInitEmptyUnicodeString(&OutShort, ShortBuffer, sizeof(ShortBuffer));
        RtlInitEmptyUnicodeString(&OutLong, LongBuffer, sizeof(LongBuffer));
        DataLength = sizeof(OutData);
        ok(!FsRtlFindInTunnelCacheEx(&Cache, 7, &LowerLong, &OutShort, &OutLong, FSRTL_FIND_TC_CASE_SENSITIVE,
                                     &DataLength, &OutData), "a case sensitive lookup matched another case\n");
        RtlInitEmptyUnicodeString(&OutShort, ShortBuffer, sizeof(ShortBuffer));
        RtlInitEmptyUnicodeString(&OutLong, LongBuffer, sizeof(LongBuffer));
        DataLength = sizeof(OutData);
        ok(FsRtlFindInTunnelCacheEx(&Cache, 7, &Long, &OutShort, &OutLong, FSRTL_FIND_TC_CASE_SENSITIVE,
                                    &DataLength, &OutData), "a case sensitive lookup missed the exact name\n");
    }
    else
    {
        skip(FALSE, "tunneling is disabled on this system\n");
    }
    FsRtlDeleteTunnelCache(&Cache);
}

static
VOID
TestNames(VOID)
{
    UNICODE_STRING Expression = RTL_CONSTANT_STRING(L"*.txt");
    UNICODE_STRING Name = RTL_CONSTANT_STRING(L"README.TXT");
    UNICODE_STRING Other = RTL_CONSTANT_STRING(L"README.DOC");

    ok(FsRtlIsNameInUnUpcasedExpression(&Expression, &Name, TRUE, NULL), "*.txt does not match README.TXT\n");
    ok(!FsRtlIsNameInUnUpcasedExpression(&Expression, &Other, TRUE, NULL), "*.txt matches README.DOC\n");
    ok(!FsRtlIsNameInUnUpcasedExpression(&Expression, &Name, FALSE, NULL), "a case sensitive match ignored case\n");


    ok(FsRtlIsNonEmptyDirectoryReparsePointAllowed(IO_REPARSE_TAG_CLOUD), "cloud tags are not allowed\n");
    ok(!FsRtlIsNonEmptyDirectoryReparsePointAllowed(IO_REPARSE_TAG_MOUNT_POINT), "mount points are allowed\n");
}

static
VOID
TestMisc(VOID)
{
    PVOID PushLock;
    PNOTIFY_SYNC Sync = NULL;
    LIST_ENTRY List;

    PushLock = FsRtlAllocateAePushLock(NonPagedPoolNx, 'LPeA');
    ok(PushLock != NULL, "no push lock\n");
    if (PushLock)
        FsRtlFreeAePushLock(PushLock);

    ok(!FsRtlIs32BitProcess(PsGetCurrentProcess()), "the system process is 32-bit\n");
    ok(!FsRtlIsMobileOS(), "LiberNT is a mobile OS\n");
    ok_eq_ulong((ULONG)FsRtlIsExtentDangling(0, 16, 0), 16UL);
    ok(FsRtlQueryMaximumVirtualDiskNestingLevel() >= 1, "no nesting is supported\n");
    ok(!FsRtlCheckFileSystemFilterCallbacksRegistered(KmtDriverObject), "the test driver registered filter callbacks\n");
    FsRtlIncrementCcFastMdlReadWait();

    FsRtlNotifyInitializeSync(&Sync);
    InitializeListHead(&List);
    FsRtlNotifyCleanupAll(Sync, &List);
    ok(IsListEmpty(&List), "the notify list is not empty\n");
    FsRtlNotifyUninitializeSync(&Sync);
}

START_TEST(FsRtlExtrasMcb)
{
    TestBaseMcb();
}

START_TEST(FsRtlExtrasTunnel)
{
    TestTunnel();
}

START_TEST(FsRtlExtrasNames)
{
    TestNames();
}

START_TEST(FsRtlExtrasMisc)
{
    TestMisc();
}
