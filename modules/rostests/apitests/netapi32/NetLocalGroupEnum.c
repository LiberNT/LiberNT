/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     NetLocalGroupEnum returns every local group, with and without groups of the computer itself
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include <apitest.h>

#define WIN32_NO_STATUS
#include <windef.h>
#include <winbase.h>
#include <lmcons.h>
#include <lmaccess.h>
#include <lmapibuf.h>
#include <lmerr.h>

#define OWN_GROUP L"LntEnumGroup"
#define OWN_COMMENT L"A group of the computer"
#define MOST_CALLS 1000

static DWORD CountName(const LOCALGROUP_INFO_1 *Groups, DWORD Count, PCWSTR Name)
{
    DWORD Index, Found = 0;

    for (Index = 0; Index < Count; Index++)
        Found += !lstrcmpiW(Groups[Index].lgrpi1_name, Name);
    return Found;
}

static VOID TestAtOnce(PCSTR Case, DWORD Own)
{
    LOCALGROUP_INFO_1 *Groups = NULL, *Single;
    LOCALGROUP_INFO_0 *Names = NULL;
    DWORD Read = 0xDEADBEEF, Total = 0xDEADBEEF, NameRead = 0xDEADBEEF, NameTotal = 0xDEADBEEF, Index;
    NET_API_STATUS Status;

    Status = NetLocalGroupEnum(NULL, 1, (LPBYTE *)&Groups, MAX_PREFERRED_LENGTH, &Read, &Total, NULL);
    ok(Status == NERR_Success, "%s: NetLocalGroupEnum returned %lu\n", Case, Status);
    ok(Read > 1 && Read == Total, "%s: Read %lu of %lu groups\n", Case, Read, Total);
    Status = NetLocalGroupEnum(NULL, 0, (LPBYTE *)&Names, MAX_PREFERRED_LENGTH, &NameRead, &NameTotal, NULL);
    ok(Status == NERR_Success, "%s: NetLocalGroupEnum for names returned %lu\n", Case, Status);
    ok(Names != NULL && NameRead > 1 && NameRead == NameTotal, "%s: Read %lu of %lu names\n", Case, NameRead, NameTotal);
    if (Groups != NULL)
        ok(NameRead == Read && NameTotal == Read, "%s: Read %lu of %lu names, not %lu\n", Case, NameRead, NameTotal, Read);
    for (Index = 0; Names != NULL && Groups != NULL && Index < min(NameRead, Read); Index++)
        ok(!lstrcmpW(Names[Index].lgrpi0_name, Groups[Index].lgrpi1_name), "%s: Name %lu is %ls and not %ls\n", Case, Index,
           Names[Index].lgrpi0_name, Groups[Index].lgrpi1_name);
    if (Names != NULL)
        NetApiBufferFree(Names);

    if (Groups == NULL)
        return;
    ok(CountName(Groups, Read, OWN_GROUP) == Own, "%s: Found the own group %lu times\n", Case,
       CountName(Groups, Read, OWN_GROUP));
    for (Index = 0; Index < Read; Index++)
    {
        ok(CountName(Groups, Read, Groups[Index].lgrpi1_name) == 1, "%s: %ls is not there once\n", Case,
           Groups[Index].lgrpi1_name);
        Single = NULL;
        Status = NetLocalGroupGetInfo(NULL, Groups[Index].lgrpi1_name, 1, (LPBYTE *)&Single);
        ok(Status == NERR_Success, "%s: NetLocalGroupGetInfo(%ls) returned %lu\n", Case, Groups[Index].lgrpi1_name, Status);
        if (Single == NULL)
            continue;
        ok(!lstrcmpW(Single->lgrpi1_comment, Groups[Index].lgrpi1_comment), "%s: %ls has the comment %ls and not %ls\n", Case,
           Groups[Index].lgrpi1_name, Groups[Index].lgrpi1_comment, Single->lgrpi1_comment);
        NetApiBufferFree(Single);
    }
    NetApiBufferFree(Groups);
}

static VOID TestTooSmall(VOID)
{
    LOCALGROUP_INFO_1 *Groups = NULL;
    DWORD Read = 0xDEADBEEF, Total = 0;
    DWORD_PTR Resume = 0;
    NET_API_STATUS Status;

    Status = NetLocalGroupEnum(NULL, 1, (LPBYTE *)&Groups, 1, &Read, &Total, &Resume);
    ok(Status == NERR_BufTooSmall, "NetLocalGroupEnum with room for 1 byte returned %lu\n", Status);
    ok(Read == 0, "Read %lu groups into 1 byte\n", Read);
    if (Groups != NULL)
        NetApiBufferFree(Groups);
}

static VOID TestInParts(PCSTR Case, DWORD Length)
{
    LOCALGROUP_INFO_1 *Groups = NULL, *Part;
    DWORD All = 0, Total = 0, Read, Left, Index, Seen = 0, Calls = 0;
    DWORD_PTR Resume = 0;
    NET_API_STATUS Status;

    Status = NetLocalGroupEnum(NULL, 1, (LPBYTE *)&Groups, MAX_PREFERRED_LENGTH, &All, &Total, NULL);
    ok(Status == NERR_Success && Groups != NULL, "%s: NetLocalGroupEnum returned %lu\n", Case, Status);
    if (Groups == NULL)
        return;
    do
    {
        Part = NULL;
        Read = Left = 0xDEADBEEF;
        Status = NetLocalGroupEnum(NULL, 1, (LPBYTE *)&Part, Length, &Read, &Left, &Resume);
        ok(Status == NERR_Success || Status == ERROR_MORE_DATA, "%s: Call %lu returned %lu\n", Case, Calls, Status);
        if (Status != NERR_Success && Status != ERROR_MORE_DATA)
            break;
        ok(Read != 0, "%s: Call %lu read nothing\n", Case, Calls);
        ok(Left >= Read, "%s: Call %lu read %lu of %lu groups\n", Case, Calls, Read, Left);
        for (Index = 0; Part != NULL && Index < Read && Seen < All; Index++, Seen++)
            ok(!lstrcmpW(Part[Index].lgrpi1_name, Groups[Seen].lgrpi1_name), "%s: Group %lu is %ls and not %ls\n", Case, Seen,
               Part[Index].lgrpi1_name, Groups[Seen].lgrpi1_name);
        if (Part != NULL)
            NetApiBufferFree(Part);
    } while (Status == ERROR_MORE_DATA && ++Calls < MOST_CALLS);
    ok(Seen == All, "%s: The parts have %lu of %lu groups\n", Case, Seen, All);
    ok(Calls > 0, "%s: Everything came in one part\n", Case);
    NetApiBufferFree(Groups);
}

/* the first page and the start of the second one */
static VOID CheckPages(PCSTR Case, const LOCALGROUP_INFO_1 *Groups, DWORD All, DWORD Length, DWORD Wanted, DWORD Bytes)
{
    LOCALGROUP_INFO_1 *Part = NULL;
    DWORD Read = 0xDEADBEEF, Left = 0xDEADBEEF, Size = 0, Index;
    DWORD_PTR Resume = 0;
    NET_API_STATUS Status;

    winetest_push_context("%s, %lu bytes", Case, Length);
    Status = NetLocalGroupEnum(NULL, 1, (LPBYTE *)&Part, Length, &Read, &Left, &Resume);
    if (Wanted == 0)
        ok(Status == NERR_BufTooSmall, "The first page returned %lu\n", Status);
    else
        ok(Status == (Wanted == All ? NERR_Success : ERROR_MORE_DATA), "The first page returned %lu\n", Status);
    ok(Read == Wanted, "The first page has %lu groups and not %lu\n", Read, Wanted);
    for (Index = 0; Part != NULL && Index < min(Read, Wanted); Index++)
        ok(!lstrcmpW(Part[Index].lgrpi1_name, Groups[Index].lgrpi1_name) &&
           !lstrcmpW(Part[Index].lgrpi1_comment, Groups[Index].lgrpi1_comment), "Group %lu is %ls and not %ls\n", Index,
           Part[Index].lgrpi1_name, Groups[Index].lgrpi1_name);
    if (Wanted != 0)
    {
        ok(Part != NULL && NetApiBufferSize(Part, &Size) == NERR_Success && Size >= Bytes && Size <= (Length + 7) / 8 * 8,
           "The first page has %lu bytes for %lu bytes of groups\n", Size, Bytes);
    }
    if (Part != NULL)
        NetApiBufferFree(Part);
    if (Status == ERROR_MORE_DATA)
    {
        Part = NULL;
        Status = NetLocalGroupEnum(NULL, 1, (LPBYTE *)&Part, MAX_PREFERRED_LENGTH, &Read, &Left, &Resume);
        ok(Status == NERR_Success && Read == All - Wanted, "The rest returned %lu with %lu groups\n", Status, Read);
        ok(Part != NULL && Read != 0 && !lstrcmpW(Part[0].lgrpi1_name, Groups[Wanted].lgrpi1_name),
           "The rest starts with %ls and not %ls\n", Part != NULL && Read != 0 ? Part[0].lgrpi1_name : L"nothing",
            Groups[Wanted].lgrpi1_name);
        if (Part != NULL)
            NetApiBufferFree(Part);
    }
    winetest_pop_context();
}

/* the smallest size that lets each number of groups in, and one byte less */
static VOID TestSizes(PCSTR Case)
{
    LOCALGROUP_INFO_1 *Groups = NULL;
    DWORD All = 0, Total = 0, Count, Bytes = 0, Before, Least;
    NET_API_STATUS Status;

    Status = NetLocalGroupEnum(NULL, 1, (LPBYTE *)&Groups, MAX_PREFERRED_LENGTH, &All, &Total, NULL);
    ok(Status == NERR_Success && Groups != NULL && All > 2, "%s: NetLocalGroupEnum returned %lu with %lu groups\n", Case,
       Status, All);
    for (Count = 1; Groups != NULL && Count <= All; Count++)
    {
        Before = Bytes;
        Bytes += sizeof(*Groups) + (lstrlenW(Groups[Count - 1].lgrpi1_name) + 1) * sizeof(WCHAR) +
                 (lstrlenW(Groups[Count - 1].lgrpi1_comment) + 1) * sizeof(WCHAR);
        /* the first group needs all of its bytes, a page with more is rounded up to 8 bytes and may be 7 too large */
        Least = Count == 1 ? Bytes : (Bytes + 7) / 8 * 8 - 7;
        CheckPages(Case, Groups, All, Least, Count, Bytes);
        CheckPages(Case, Groups, All, Least - 1, Count - 1, Before);
    }
    if (Groups != NULL)
        NetApiBufferFree(Groups);
}

START_TEST(NetLocalGroupEnum)
{
    LOCALGROUP_INFO_1 Own = { (LPWSTR)OWN_GROUP, (LPWSTR)OWN_COMMENT };
    DWORD Read = 0xDEADBEEF, Total = 0xDEADBEEF;
    LPBYTE Buffer = NULL;
    NET_API_STATUS Status;

    Status = NetLocalGroupEnum(NULL, 2, &Buffer, MAX_PREFERRED_LENGTH, &Read, &Total, NULL);
    ok(Status == ERROR_INVALID_LEVEL, "NetLocalGroupEnum of level 2 returned %lu\n", Status);
    ok(Buffer == NULL, "NetLocalGroupEnum of level 2 returned a buffer\n");

    TestAtOnce("built-in groups", 0);
    TestTooSmall();
    TestInParts("built-in groups, 512 bytes", 512);
    TestSizes("built-in groups");

    Status = NetLocalGroupAdd(NULL, 1, (LPBYTE)&Own, NULL);
    if (Status == ERROR_ACCESS_DENIED)
    {
        skip("Only an administrator can add a group\n");
        return;
    }
    ok(Status == NERR_Success, "NetLocalGroupAdd returned %lu\n", Status);
    if (Status != NERR_Success)
        return;
    TestAtOnce("with an own group", 1);
    TestInParts("with an own group, 512 bytes", 512);
    TestSizes("with an own group");
    Status = NetLocalGroupDel(NULL, OWN_GROUP);
    ok(Status == NERR_Success, "NetLocalGroupDel returned %lu\n", Status);
    TestAtOnce("own group deleted", 0);
}
