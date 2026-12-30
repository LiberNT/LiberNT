/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Path walk of the Linux subsystem when an allocation fails
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "lxfiles.h"

static const TEST_FILE Table[] =
{
    { "/", NULL, LX_S_IFDIR | 0755 }, { "/dir", NULL, LX_S_IFDIR | 0755 }, { "/dir/file", NULL, LX_S_IFREG | 0644 },
    { "/absolute", "/dir", LX_S_IFLNK | 0777 }, { "/relative", "dir", LX_S_IFLNK | 0777 },
    { "/deep", NULL, LX_S_IFDIR | 0755, TRUE }
};

static ULONG Allocations;
static LONG Before;

static LONG
Walk(PCSTR Path, ULONG Fail, PLX_NODE Node, PBOOLEAN Faulted)
{
    ULONG First = HostPoolAllocations;
    volatile LONG Error = 0;
    BOOLEAN Synthetic;

    Before = Allocated();
    OpenHandles = 0;
    *Faulted = FALSE;
    HostPoolFailAfter = (LONG)Fail - 1;
    _SEH2_TRY
    {
        Error = LxLookupWalk(&Process, LX_AT_FDCWD, Path, LX_LOOKUP_FOLLOW, Node, &Synthetic);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        *Faulted = TRUE;
    }
    _SEH2_END;
    HostPoolFailAfter = -1;
    Allocations = HostPoolAllocations - First;
    HOST_CHECK(OpenHandles == 0);
    return Error;
}

static LONG
Left(void)
{
    return Allocated() - Before;
}

static void
TooLong(void)
{
    static CHAR Path[LX_PATH_MAX];
    LX_NODE Node = {0};
    BOOLEAN Faulted;
    LONG Error;
    ULONG Index;

    memset(Path, 'd', sizeof(Path) - 3);
    for (Index = 200; Index < sizeof(Path) - 3; Index += 200)
        Path[Index] = '/';
    Process.Cwd = "/deep";
    Error = Walk(Path, 0, &Node, &Faulted);
    HOST_CHECK_MSG(!Faulted && Error == -LX_ENAMETOOLONG, "a path that is too long gives %d", (int)Error);
    HOST_CHECK(Left() == 0);
    Path[sizeof(Path) - 3 - sizeof("/deep")] = '\0';
    Error = Walk(Path, 0, &Node, &Faulted);
    HOST_CHECK_MSG(!Faulted && Error == 0, "a path that just fits gives %d", (int)Error);
    LxNodeFree(&Node);
    HOST_CHECK(Left() == 0);
}

int
main(void)
{
    static const PCSTR Paths[] =
    {
        "/dir/file", "/dir/../dir/file", "/../dir/file", "/./dir/../absolute/file", "/absolute/file", "/relative/file",
        "file", "../dir/file", "../absolute/file"
    };
    ULONG Index, Fail, Count;

    Boot(Table, RTL_NUMBER_OF(Table));
    Process.Cwd = "/dir";
    for (Index = 0; Index < RTL_NUMBER_OF(Paths); Index++)
    {
        Count = 1;
        for (Fail = 0; Fail <= Count; Fail++)
        {
            LX_NODE Node = {0};
            BOOLEAN Faulted;
            LONG Error = Walk(Paths[Index], Fail, &Node, &Faulted);

            HOST_CHECK_MSG(!Faulted, "'%s' with allocation %u missing", Paths[Index], (unsigned)Fail);
            if (Faulted)
                continue;
            if (Fail == 0)
                Count = Allocations;
            HOST_CHECK_MSG(Error == 0 || (Fail != 0 && Error == -LX_ENOMEM), "'%s' with allocation %u missing gives %d",
                           Paths[Index], (unsigned)Fail, (int)Error);
            if (Error == 0)
            {
                HOST_CHECK(Node.Exists && Node.Type == LX_S_IFREG && !strcmp(Node.Path, "/dir/file"));
                HOST_CHECK(Node.Mount == &Mount && Node.NtPath.Buffer != NULL);
                LxNodeFree(&Node);
            }
            HOST_CHECK_MSG(Left() == 0, "'%s' with allocation %u missing leaves %d allocations", Paths[Index],
                           (unsigned)Fail, (int)Left());
        }
    }
    TooLong();
    return HOST_CHECK_DONE();
}
