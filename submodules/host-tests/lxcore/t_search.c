/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Search permission of the Linux subsystem's path lookup when an allocation fails
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "lxfiles.h"

static const TEST_FILE Table[] =
{
    { "/", NULL, LX_S_IFDIR | 0755 }, { "/open", NULL, LX_S_IFDIR | 0755 }, { "/closed", NULL, LX_S_IFDIR | 0700 },
    { "/open/file", NULL, LX_S_IFREG | 0644 }, { "/closed/file", NULL, LX_S_IFREG | 0644 },
    { "/open/link", "/closed/file", LX_S_IFLNK | 0777 }, { "/open/relative", "../closed/file", LX_S_IFLNK | 0777 },
    { "/open/dir", "/closed", LX_S_IFLNK | 0777 }, { "/open/good", "file", LX_S_IFLNK | 0777 }
};

static LX_FILE Opened[2];
static LONG DirFd = LX_AT_FDCWD;
static ULONG Allocations;

static LONG
Search(PCSTR Path, ULONG Flags, ULONG Fail)
{
    ULONG First = HostPoolAllocations;
    LONG Error;

    HostPoolFailAfter = (LONG)Fail - 1;
    Error = LxLookupMaySearch(&Process, DirFd, Path, Flags);
    HostPoolFailAfter = -1;
    Allocations = HostPoolAllocations - First;
    return Error;
}

/* One failed allocation may cost the lookup, but it lets nobody through, now or from the cache */
static VOID
Check(PCSTR Path, ULONG Flags, LONG Expected)
{
    ULONG Fail, Count;
    LONG Error;

    LxVcacheInvalidate();
    Error = Search(Path, Flags, 0);
    Count = Allocations;
    HOST_CHECK_MSG(Error == Expected, "'%s' gives %d, not %d", Path, (int)Error, (int)Expected);
    for (Fail = 1; Fail <= Count; Fail++)
    {
        LxVcacheInvalidate();
        Error = Search(Path, Flags, Fail);
        HOST_CHECK_MSG(Error == Expected || Error == -LX_ENOMEM, "'%s' with allocation %u missing gives %d", Path,
                       (unsigned)Fail, (int)Error);
        Error = Search(Path, Flags, 0);
        HOST_CHECK_MSG(Error == Expected, "'%s' after allocation %u was missing gives %d, not %d", Path, (unsigned)Fail,
                       (int)Error, (int)Expected);
    }
    while (!IsListEmpty(&LxVcacheLru))
        LxVcacheFreeEntry(CONTAINING_RECORD(LxVcacheLru.Flink, LX_VCACHE_ENTRY, Lru));
    HOST_CHECK_MSG(Allocated() == 0, "'%s' leaves %d allocations", Path, (int)Allocated());
    HOST_CHECK(Opened[0].RefCount == 1 && Opened[1].RefCount == 1 && OpenHandles == 0);
}

/* What the cache keeps is used: the second lookup looks at no node */
static VOID
CheckCached(PCSTR Path)
{
    ULONG First;

    LxVcacheInvalidate();
    HOST_CHECK(Search(Path, LX_LOOKUP_FOLLOW, 0) == 0);
    First = Allocations;
    HOST_CHECK(Search(Path, LX_LOOKUP_FOLLOW, 0) == 0);
    HOST_CHECK_MSG(Allocations < First && Allocations <= 3, "'%s' is walked again", Path);
}

int
main(void)
{
    HostSetInterruptTime(600000000);
    Boot(Table, RTL_NUMBER_OF(Table));
    Process.Cwd = "/open";
    Opened[0].RefCount = Opened[1].RefCount = 1;
    Opened[0].Type = LX_S_IFDIR;
    Opened[0].Path = "/open";
    Opened[1].Type = LX_S_IFREG;
    Opened[1].Path = "/open/file";
    Process.Fds[0] = &Opened[0];
    Process.Fds[1] = &Opened[1];

    Check("/open/file", LX_LOOKUP_FOLLOW, 0);
    Check("file", LX_LOOKUP_FOLLOW, 0);
    Check("/open/none", LX_LOOKUP_FOLLOW, 0);
    Check("/open/good", LX_LOOKUP_FOLLOW, 0);
    Check("/open/link", 0, 0);
    Check("/closed/file", LX_LOOKUP_FOLLOW, -LX_EACCES);
    Check("../closed/file", 0, -LX_EACCES);
    Check("/open/link", LX_LOOKUP_FOLLOW, -LX_EACCES);
    Check("link", LX_LOOKUP_FOLLOW, -LX_EACCES);
    Check("/open/relative", LX_LOOKUP_FOLLOW, -LX_EACCES);
    Check("/open/dir/file", 0, -LX_EACCES);
    Check("/open/dir/", 0, 0);
    Check("/open/dir/.", 0, -LX_EACCES);
    CheckCached("/open/file");
    CheckCached("/open/good");

    DirFd = 0;
    Check("file", LX_LOOKUP_FOLLOW, 0);
    Check("link", LX_LOOKUP_FOLLOW, -LX_EACCES);
    Check("../closed/file", 0, -LX_EACCES);
    DirFd = 1;
    HOST_CHECK(Search("file", 0, 0) == 0);
    DirFd = 2;
    HOST_CHECK(Search("file", 0, 0) == 0);
    HOST_CHECK(Allocated() == 0);
    return HOST_CHECK_DONE();
}
