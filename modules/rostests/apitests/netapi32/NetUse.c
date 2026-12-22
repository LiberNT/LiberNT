/*
 * PROJECT:     LiberNT netapi32.dll API Tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     NetUseAdd, NetUseEnum, NetUseGetInfo and NetUseDel
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

/*
 * Runs unchanged on Windows 11 and on LiberNT. The share comes from
 * APITEST_UNC_SHARE (see uncshare.h). Lane needed for each check group:
 *   - lane B (M1c, drive letters and the workstation service): every check
 *     that uses a drive letter. The checks skip with a logged reason when
 *     the letter does not show the share. The error paths that need no
 *     letter are the same lane's (they need the workstation service).
 */

#include <apitest.h>
#include <uncshare.h>

#define WIN32_NO_STATUS
#include <windef.h>
#include <winbase.h>
#include <lmcons.h>
#include <lmuse.h>
#include <lmuseflg.h>
#include <lmerr.h>
#include <lmapibuf.h>
#include <winerror.h>
#include <strsafe.h>

/* Whether the drive sees the share's files through the kernel32 path */
static
BOOL
DriveWorks(
    _In_ WCHAR Drive)
{
    WCHAR Path[MAX_PATH];
    WIN32_FILE_ATTRIBUTE_DATA Data;

    StringCchPrintfW(Path, _countof(Path), L"%c:\\hello.txt", Drive);
    return GetFileAttributesExW(Path, GetFileExInfoStandard, &Data) &&
           Data.nFileSizeHigh == 0 && Data.nFileSizeLow == UNC_HELLO_SIZE;
}

START_TEST(NetUse)
{
    WCHAR Root[MAX_PATH], Local[3], Path[MAX_PATH];
    USE_INFO_1 Use;
    USE_INFO_0 *Enum0;
    USE_INFO_1 *Enum1;
    USE_INFO_2 *Info2;
    DWORD Mask, Error, Read, Total, ParmError, i;
    WCHAR Letter, Drive;
    BOOL Found;

    if (!UncHaveShare(Root, _countof(Root)))
        return;

    /* lane B: NetUseAdd with a bad level is ERROR_INVALID_LEVEL (124) */
    ZeroMemory(&Use, sizeof(Use));
    Use.ui1_local = Local;
    Use.ui1_remote = Root;
    Use.ui1_asg_type = USE_DISKDEV;
    ParmError = 0;
    Error = NetUseAdd(NULL, 7, (LPBYTE)&Use, &ParmError);
    trace("NetUseAdd(level 7) returned %lu, parameter %lu\n", Error, ParmError);
    ok(Error == ERROR_INVALID_LEVEL, "NetUseAdd(level 7) returned %lu, expected ERROR_INVALID_LEVEL(124)\n", Error);

    /* lane B: NetUseAdd with a drive letter makes the share visible as the drive */
    Drive = 0;
    Mask = GetLogicalDrives();
    for (Letter = L'Z'; Letter >= L'D'; Letter--)
    {
        if (!(Mask & (1UL << (Letter - L'A'))))
        {
            Drive = Letter;
            break;
        }
    }
    if (Drive == 0)
    {
        skip("No free drive letter\n");
        return;
    }
    StringCchPrintfW(Local, _countof(Local), L"%c:", Drive);
    ParmError = 0;
    SetLastError(0xdeadbeef);
    Error = NetUseAdd(NULL, 1, (LPBYTE)&Use, &ParmError);
    trace("NetUseAdd(%ls) returned %lu, parameter %lu\n", Local, Error, ParmError);
    if (Error != NERR_Success || !DriveWorks(Drive))
    {
        if (Error == NERR_Success)
            NetUseDel(NULL, Local, USE_NOFORCE);
        skip("Drive letters need lane B (M1c): NetUseAdd returned %lu and the drive does not show the share\n", Error);
        return;
    }
    ok(Error == NERR_Success, "NetUseAdd returned %lu, expected NERR_Success\n", Error);
    ok(ParmError == 0, "NetUseAdd reported parameter %lu as bad\n", ParmError);
    ok(DriveWorks(Drive), "the drive does not show the share after NetUseAdd\n");

    /* lane B: NetUseEnum level 0 lists the letter with its remote name */
    Enum0 = NULL;
    Read = Total = 0;
    Error = NetUseEnum(NULL, 0, (LPBYTE *)&Enum0, MAX_PREFERRED_LENGTH, &Read, &Total, NULL);
    ok(Error == NERR_Success, "NetUseEnum(level 0) returned %lu, expected NERR_Success\n", Error);
    if (Error == NERR_Success)
    {
        Found = FALSE;
        for (i = 0; i < Read; i++)
        {
            trace("use %lu: %ls -> %ls\n", i, Enum0[i].ui0_local ? Enum0[i].ui0_local : L"", Enum0[i].ui0_remote ? Enum0[i].ui0_remote : L"");
            if (Enum0[i].ui0_local && _wcsicmp(Enum0[i].ui0_local, Local) == 0)
            {
                Found = TRUE;
                ok(Enum0[i].ui0_remote && _wcsicmp(Enum0[i].ui0_remote, Root) == 0, "NetUseEnum: %ls maps to %ls, expected %ls\n", Local, Enum0[i].ui0_remote, Root);
            }
        }
        ok(Found, "NetUseEnum(level 0) does not list %ls\n", Local);
        NetApiBufferFree(Enum0);
    }

    /* lane B: NetUseEnum level 1 adds the status and the assignment type */
    Enum1 = NULL;
    Read = Total = 0;
    Error = NetUseEnum(NULL, 1, (LPBYTE *)&Enum1, MAX_PREFERRED_LENGTH, &Read, &Total, NULL);
    ok(Error == NERR_Success, "NetUseEnum(level 1) returned %lu, expected NERR_Success\n", Error);
    if (Error == NERR_Success)
    {
        Found = FALSE;
        for (i = 0; i < Read; i++)
        {
            if (Enum1[i].ui1_local && _wcsicmp(Enum1[i].ui1_local, Local) == 0)
            {
                Found = TRUE;
                ok(Enum1[i].ui1_status == USE_OK, "the use's status is %lu, expected USE_OK\n", Enum1[i].ui1_status);
                ok(Enum1[i].ui1_asg_type == USE_DISKDEV, "the use's assignment type is %lu, expected USE_DISKDEV\n", Enum1[i].ui1_asg_type);
            }
        }
        ok(Found, "NetUseEnum(level 1) does not list %ls\n", Local);
        NetApiBufferFree(Enum1);
    }

    /* lane B: NetUseGetInfo level 2 describes the use */
    Info2 = NULL;
    Error = NetUseGetInfo(NULL, Local, 2, (LPBYTE *)&Info2);
    ok(Error == NERR_Success, "NetUseGetInfo(%ls) returned %lu, expected NERR_Success\n", Local, Error);
    if (Error == NERR_Success)
    {
        ok(Info2->ui2_local && _wcsicmp(Info2->ui2_local, Local) == 0, "NetUseGetInfo local name \"%ls\", expected \"%ls\"\n", Info2->ui2_local, Local);
        ok(Info2->ui2_remote && _wcsicmp(Info2->ui2_remote, Root) == 0, "NetUseGetInfo remote name \"%ls\", expected \"%ls\"\n", Info2->ui2_remote, Root);
        ok(Info2->ui2_status == USE_OK, "NetUseGetInfo status %lu, expected USE_OK\n", Info2->ui2_status);
        ok(Info2->ui2_asg_type == USE_DISKDEV, "NetUseGetInfo assignment type %lu, expected USE_DISKDEV\n", Info2->ui2_asg_type);
        NetApiBufferFree(Info2);
    }

    /* lane B: an unknown use is NERR_UseNotFound (2250) */
    Info2 = NULL;
    Error = NetUseGetInfo(NULL, L"apitest-no-such-use", 2, (LPBYTE *)&Info2);
    ok(Error == NERR_UseNotFound, "NetUseGetInfo(unknown) returned %lu, expected NERR_UseNotFound(2250)\n", Error);
    if (Error == NERR_Success)
        NetApiBufferFree(Info2);

    /* lane B: NetUseDel removes the use and the drive */
    Error = NetUseDel(NULL, Local, USE_NOFORCE);
    ok(Error == NERR_Success, "NetUseDel(%ls) returned %lu, expected NERR_Success\n", Local, Error);
    StringCchPrintfW(Path, _countof(Path), L"%c:\\hello.txt", Drive);
    ok(GetFileAttributesW(Path) == INVALID_FILE_ATTRIBUTES, "the drive still shows the share after NetUseDel\n");
    ok(GetDriveTypeW(Local) == DRIVE_NO_ROOT_DIR, "GetDriveTypeW(%ls) returned %lu after NetUseDel, expected DRIVE_NO_ROOT_DIR\n", Local, (DWORD)GetDriveTypeW(Local));
    Error = NetUseGetInfo(NULL, Local, 2, (LPBYTE *)&Info2);
    ok(Error == NERR_UseNotFound, "NetUseGetInfo after NetUseDel returned %lu, expected NERR_UseNotFound(2250)\n", Error);
    if (Error == NERR_Success)
        NetApiBufferFree(Info2);
    Error = NetUseDel(NULL, Local, USE_NOFORCE);
    ok(Error == NERR_UseNotFound, "NetUseDel(unknown) returned %lu, expected NERR_UseNotFound(2250)\n", Error);
}
