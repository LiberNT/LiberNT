/*
 * PROJECT:     LiberNT netapi32.dll API Tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     NetShareEnum against a server on the network
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

/*
 * Runs unchanged on Windows 11 and on LiberNT. The server comes from
 * APITEST_UNC_SHARE (see uncshare.h). Lane needed for each check group:
 *   - srvsvc over IPC$ (M1e/M1f): every check in this file. NetShareEnum
 *     needs the server service pipe; when the call fails the checks skip
 *     with a logged reason. The checks are levels 0 and 1, the known share's
 *     name and type, the read/total counts, ERROR_INVALID_LEVEL and
 *     NetApiBufferFree.
 *   NetServerEnum (the browse list) is lane E (M1f) and is tested there.
 */

#include <apitest.h>
#include <uncshare.h>

#define WIN32_NO_STATUS
#include <windef.h>
#include <winbase.h>
#include <lmcons.h>
#include <lmshare.h>
#include <lmerr.h>
#include <lmapibuf.h>
#include <winerror.h>
#include <strsafe.h>

START_TEST(NetShareEnum)
{
    WCHAR Root[MAX_PATH], Server[MAX_PATH], Share[MAX_PATH];
    PSHARE_INFO_0 Info0;
    PSHARE_INFO_1 Info1;
    LPWSTR Separator;
    static const DWORD Sizes[] = { 0, 1, 8, 64, 200, 4096 };
    DWORD Error, Read, Total, All, i;
    BOOL Found;

    if (!UncHaveShare(Root, _countof(Root)))
        return;

    ok(UncServer(Server, _countof(Server)), "build the server part\n");
    Separator = wcsrchr(Root + 2, L'\\');
    if (Separator == NULL)
        return;
    StringCchCopyW(Share, _countof(Share), Separator + 1);

    /* srvsvc: level 0 lists the share names */
    Info0 = NULL;
    Read = Total = 0;
    SetLastError(0xdeadbeef);
    Error = NetShareEnum(Server, 0, (LPBYTE *)&Info0, MAX_PREFERRED_LENGTH, &Read, &Total, NULL);
    trace("NetShareEnum(level 0) returned %lu, read %lu, total %lu\n", Error, Read, Total);
    if (Error != NERR_Success)
    {
        skip("NetShareEnum needs srvsvc over IPC$ (M1f): it returned %lu\n", Error);
        return;
    }
    ok(Read == Total, "NetShareEnum(level 0) read %lu of %lu, expected all\n", Read, Total);
    ok(Read >= 1, "NetShareEnum(level 0) listed %lu shares, expected at least 1\n", Read);
    Found = FALSE;
    for (i = 0; i < Read; i++)
    {
        trace("share %lu: %ls\n", i, Info0[i].shi0_netname);
        if (Info0[i].shi0_netname && _wcsicmp(Info0[i].shi0_netname, Share) == 0)
            Found = TRUE;
    }
    ok(Found, "NetShareEnum(level 0) does not list the share %ls\n", Share);
    ok(NetApiBufferFree(Info0) == NERR_Success, "NetApiBufferFree failed: %lu\n", GetLastError());

    /* srvsvc: level 1 adds the type and the comment */
    Info1 = NULL;
    Read = Total = 0;
    Error = NetShareEnum(Server, 1, (LPBYTE *)&Info1, MAX_PREFERRED_LENGTH, &Read, &Total, NULL);
    ok(Error == NERR_Success, "NetShareEnum(level 1) returned %lu, expected NERR_Success\n", Error);
    if (Error == NERR_Success)
    {
        ok(Read == Total, "NetShareEnum(level 1) read %lu of %lu, expected all\n", Read, Total);
        Found = FALSE;
        for (i = 0; i < Read; i++)
        {
            trace("share %lu: %ls type %lx remark %ls\n", i, Info1[i].shi1_netname, Info1[i].shi1_type,
                  Info1[i].shi1_remark ? Info1[i].shi1_remark : L"");
            if (Info1[i].shi1_netname && _wcsicmp(Info1[i].shi1_netname, Share) == 0)
            {
                Found = TRUE;
                ok((Info1[i].shi1_type & STYPE_MASK) == STYPE_DISKTREE, "share %ls has type %lx, expected STYPE_DISKTREE\n", Share, Info1[i].shi1_type);
            }
        }
        ok(Found, "NetShareEnum(level 1) does not list the share %ls\n", Share);
        NetApiBufferFree(Info1);
    }

    All = Total;

    /* srvsvc: a level that does not exist is ERROR_INVALID_LEVEL (124) */
    Info1 = NULL;
    Error = NetShareEnum(Server, 99, (LPBYTE *)&Info1, MAX_PREFERRED_LENGTH, &Read, &Total, NULL);
    ok(Error == ERROR_INVALID_LEVEL, "NetShareEnum(level 99) returned %lu, expected ERROR_INVALID_LEVEL(124)\n", Error);
    if (Error == NERR_Success)
        NetApiBufferFree(Info1);

    /* The size that a caller prefers changes nothing: the whole list comes back */
    for (i = 0; i < _countof(Sizes); i++)
    {
        DWORD Resume = 0;

        Info0 = NULL;
        Read = Total = 0;
        Error = NetShareEnum(Server, i % 2, (LPBYTE *)&Info0, Sizes[i], &Read, &Total, &Resume);
        ok(Error == NERR_Success, "%lu bytes: %lu\n", Sizes[i], Error);
        ok(Read == Total && Total == All, "%lu bytes: %lu of %lu shares, there are %lu\n", Sizes[i], Read, Total, All);
        ok(Resume == 0, "%lu bytes: resume %lu\n", Sizes[i], Resume);
        if (Error == NERR_Success)
            NetApiBufferFree(Info0);
    }
}
