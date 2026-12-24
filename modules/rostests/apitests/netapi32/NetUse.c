/*
 * PROJECT:     LiberNT netapi32.dll API Tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     NetUseAdd, NetUseEnum, NetUseGetInfo and NetUseDel
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

/*
 * APITEST_UNC_SHARE names a share (see uncshare.h) on a server that nothing is connected to yet;
 * LNT_SMB_USER and LNT_SMB_PASSWORD are an account of that server.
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

#define PARM_UNTOUCHED 777

static WCHAR Share[MAX_PATH], User[256], Password[256], Letter[3], Empty[] = L"";

static DWORD
Add(DWORD Level, PWSTR Local, PWSTR Remote, PWSTR Account, PWSTR Secret, DWORD Type, PDWORD ParmError)
{
    USE_INFO_2 Use;

    ZeroMemory(&Use, sizeof(Use));
    Use.ui2_local = Local;
    Use.ui2_remote = Remote;
    Use.ui2_password = Secret;
    Use.ui2_asg_type = Type;
    Use.ui2_username = Account;
    *ParmError = PARM_UNTOUCHED;
    return NetUseAdd(NULL, Level, (LPBYTE)&Use, ParmError);
}

static void
Test_Refused(void)
{
    static WCHAR NoShare[MAX_PATH], ServerOnly[MAX_PATH], Nonsense[] = L"nonsense", NoColon[] = L"Y", Wrong[] = L"wrong";
    struct
    {
        DWORD Level;
        PWSTR Local, Remote, Account, Secret;
        DWORD Type, Error, ParmError;
    } Cases[] =
    {
        { 1, Letter, NULL, NULL, NULL, USE_DISKDEV, ERROR_INVALID_PARAMETER, USE_REMOTE_PARMNUM },
        { 1, Letter, Nonsense, NULL, NULL, USE_DISKDEV, ERROR_INVALID_PARAMETER, USE_REMOTE_PARMNUM },
        { 1, Letter, ServerOnly, NULL, NULL, USE_DISKDEV, ERROR_INVALID_PARAMETER, USE_REMOTE_PARMNUM },
        { 1, NoColon, Share, NULL, NULL, USE_DISKDEV, ERROR_INVALID_PARAMETER, USE_LOCAL_PARMNUM },
        { 1, Letter, Share, NULL, NULL, 77, NERR_BadAsgType, PARM_UNTOUCHED },
        { 2, Letter, Share, User, Password, USE_WILDCARD, ERROR_INVALID_PARAMETER, USE_LOCAL_PARMNUM },
        { 2, Letter, Share, User, Password, USE_SPOOLDEV, ERROR_INVALID_PARAMETER, USE_LOCAL_PARMNUM },
        { 99, Letter, Share, NULL, NULL, USE_DISKDEV, ERROR_INVALID_PARAMETER, PARM_ERROR_UNKNOWN },
        { 0, Letter, Share, NULL, NULL, USE_DISKDEV, ERROR_INVALID_LEVEL, PARM_UNTOUCHED },
        { 2, Letter, Share, User, Wrong, USE_DISKDEV, ERROR_LOGON_FAILURE, PARM_UNTOUCHED },
        { 2, Letter, NoShare, User, Password, USE_DISKDEV, ERROR_BAD_NET_NAME, PARM_UNTOUCHED },
    };
    DWORD Error, ParmError, i;

    StringCchCopyW(ServerOnly, _countof(ServerOnly), Share);
    *wcschr(ServerOnly + 2, L'\\') = 0;
    StringCchPrintfW(NoShare, _countof(NoShare), L"%s\\apitest-nosuch", ServerOnly);
    for (i = 0; i < _countof(Cases); i++)
    {
        Error = Add(Cases[i].Level, Cases[i].Local, Cases[i].Remote, Cases[i].Account, Cases[i].Secret, Cases[i].Type,
                    &ParmError);
        ok(Error == Cases[i].Error, "case %lu: %lu, expected %lu\n", i, Error, Cases[i].Error);
        ok(ParmError == Cases[i].ParmError, "case %lu: parameter %lu, expected %lu\n", i, ParmError, Cases[i].ParmError);
        Error = NetUseDel(NULL, Letter, USE_NOFORCE);
        ok(Error == NERR_UseNotFound, "case %lu: a use was left, %lu\n", i, Error);
    }
}

static void
CheckUse(const USE_INFO_2 *Use, DWORD Level, PCWSTR Local, PCWSTR Remote, DWORD Type, DWORD Opens)
{
    WCHAR Computer[MAX_COMPUTERNAME_LENGTH + 1];
    DWORD Length = _countof(Computer);

    ok(Use->ui2_local != NULL && _wcsicmp(Use->ui2_local, Local) == 0, "level %lu: local name %ls\n", Level, Use->ui2_local);
    ok(Use->ui2_remote != NULL && _wcsicmp(Use->ui2_remote, Remote) == 0, "level %lu: remote name %ls\n", Level,
       Use->ui2_remote);
    if (Level == 0)
        return;
    ok(Use->ui2_password == NULL, "level %lu: a password is told\n", Level);
    ok(Use->ui2_status == USE_OK, "level %lu: status %lu\n", Level, Use->ui2_status);
    ok(Use->ui2_asg_type == Type, "level %lu: type %lu\n", Level, Use->ui2_asg_type);
    /* without a letter the system's own opens can count as well */
    if (Local[0] != 0 && Type != USE_IPC)
        ok(Use->ui2_refcount == Opens, "level %lu, letter \"%ls\": %lu open files\n", Level, Local, Use->ui2_refcount);
    ok(Use->ui2_usecount == 1, "level %lu: %lu uses\n", Level, Use->ui2_usecount);
    if (Level == 1)
        return;
    ok(GetComputerNameW(Computer, &Length), "no computer name\n");
    ok(Use->ui2_username != NULL && _wcsicmp(Use->ui2_username, User) == 0, "user %ls\n", Use->ui2_username);
    ok(Use->ui2_domainname != NULL && _wcsicmp(Use->ui2_domainname, Computer) == 0, "domain %ls, not %ls\n",
       Use->ui2_domainname, Computer);
}

static void
Test_Information(PWSTR Name, PCWSTR Local, PCWSTR Remote, DWORD Type, DWORD Opens)
{
    static const DWORD Sizes[] = { sizeof(USE_INFO_0), sizeof(USE_INFO_1), sizeof(USE_INFO_2) };
    DWORD Level, Error, Read, Total, i, Found;
    LPBYTE Buffer;

    for (Level = 0; Level <= 2; Level++)
    {
        Buffer = NULL;
        Error = NetUseGetInfo(NULL, Name, Level, &Buffer);
        ok(Error == NERR_Success, "NetUseGetInfo(%ls, %lu): %lu\n", Name, Level, Error);
        if (Error == NERR_Success)
        {
            CheckUse((PUSE_INFO_2)Buffer, Level, Local, Remote, Type, Opens);
            NetApiBufferFree(Buffer);
        }
        Buffer = NULL;
        Read = Total = Found = 0;
        Error = NetUseEnum(NULL, Level, &Buffer, MAX_PREFERRED_LENGTH, &Read, &Total, NULL);
        ok(Error == NERR_Success, "NetUseEnum(%lu): %lu\n", Level, Error);
        ok(Read == Total, "NetUseEnum(%lu): %lu of %lu\n", Level, Read, Total);
        for (i = 0; Error == NERR_Success && i < Read; i++)
        {
            PUSE_INFO_2 Use = (PUSE_INFO_2)(Buffer + i * Sizes[Level]);

            if (Use->ui2_remote == NULL || _wcsicmp(Use->ui2_remote, Remote) != 0)
                continue;
            Found++;
            CheckUse(Use, Level, Local, Remote, Type, Opens);
        }
        ok(Found == 1, "NetUseEnum(%lu) lists the use %lu times\n", Level, Found);
        if (Error == NERR_Success && Buffer != NULL)
            NetApiBufferFree(Buffer);
    }
}

static void
Expect_NoUse(PWSTR Name)
{
    LPBYTE Buffer = NULL;
    DWORD Error, Level;

    for (Level = 0; Level <= 2; Level++)
    {
        Error = NetUseGetInfo(NULL, Name, Level, &Buffer);
        ok(Error == NERR_UseNotFound, "NetUseGetInfo(\"%ls\", %lu): %lu\n", Name, Level, Error);
        if (Error == NERR_Success)
            NetApiBufferFree(Buffer);
    }
    Error = NetUseDel(NULL, Name, USE_NOFORCE);
    ok(Error == NERR_UseNotFound, "NetUseDel(\"%ls\"): %lu\n", Name, Error);
}

START_TEST(NetUse)
{
    static WCHAR Nonsense[] = L"nonsense";
    WCHAR File[MAX_PATH], Lower[3], Pipes[MAX_PATH], Drive;
    WIN32_FILE_ATTRIBUTE_DATA Data;
    DWORD Error, ParmError, Read;
    CHAR Text[4];
    HANDLE Handle;

    if (!UncHaveShare(Share, _countof(Share)))
        return;
    if (!GetEnvironmentVariableW(L"LNT_SMB_USER", User, _countof(User)) ||
        !GetEnvironmentVariableW(L"LNT_SMB_PASSWORD", Password, _countof(Password)))
    {
        skip("LNT_SMB_USER and LNT_SMB_PASSWORD name no account\n");
        return;
    }
    Drive = UncFreeLetter();
    if (Drive == UNICODE_NULL)
    {
        skip("No letter is free\n");
        return;
    }
    StringCchPrintfW(Letter, _countof(Letter), L"%c:", Drive);
    StringCchPrintfW(Lower, _countof(Lower), L"%c:", Drive - L'A' + L'a');
    StringCchPrintfW(File, _countof(File), L"%s\\hello.txt", Letter);
    StringCchCopyW(Pipes, _countof(Pipes), Share);
    StringCchCopyW(wcschr(Pipes + 2, L'\\'), 6, L"\\IPC$");

    Test_Refused();

    /* A drive with an account */
    Error = Add(2, Letter, Share, User, Password, USE_DISKDEV, &ParmError);
    ok(Error == NERR_Success, "NetUseAdd: %lu\n", Error);
    ok(ParmError == PARM_UNTOUCHED, "parameter %lu\n", ParmError);
    if (Error != NERR_Success)
        return;
    Test_Information(Letter, Letter, Share, USE_DISKDEV, 0);
    ok(GetFileAttributesExW(File, GetFileExInfoStandard, &Data) && Data.nFileSizeLow == UNC_HELLO_SIZE,
       "the drive does not show the share: %lu\n", GetLastError());
    Expect_NoUse(Share);
    Error = Add(2, Letter, Share, User, Password, USE_DISKDEV, &ParmError);
    ok(Error == ERROR_ALREADY_ASSIGNED, "a used letter: %lu\n", Error);
    Error = Add(1, Letter, Share, NULL, NULL, USE_DISKDEV, &ParmError);
    ok(Error == ERROR_ALREADY_ASSIGNED, "a used letter, level 1: %lu\n", Error);

    /* Open files keep the drive until USE_LOTS_OF_FORCE */
    Handle = CreateFileW(File, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    ok(Handle != INVALID_HANDLE_VALUE, "no file: %lu\n", GetLastError());
    Test_Information(Letter, Letter, Share, USE_DISKDEV, 1);
    Error = NetUseDel(NULL, Letter, 9);
    ok(Error == ERROR_INVALID_PARAMETER, "NetUseDel with force 9: %lu\n", Error);
    Error = NetUseDel(NULL, Letter, USE_NOFORCE);
    ok(Error == NERR_OpenFiles, "NetUseDel: %lu\n", Error);
    Error = NetUseDel(NULL, Letter, USE_FORCE);
    ok(Error == NERR_OpenFiles, "NetUseDel with USE_FORCE: %lu\n", Error);
    ok(ReadFile(Handle, Text, sizeof(Text), &Read, NULL) && Read == sizeof(Text), "the file is gone: %lu\n", GetLastError());
    Error = NetUseDel(NULL, Lower, USE_LOTS_OF_FORCE);
    ok(Error == NERR_Success, "NetUseDel with USE_LOTS_OF_FORCE: %lu\n", Error);
    CloseHandle(Handle);
    ok(GetFileAttributesW(File) == INVALID_FILE_ATTRIBUTES, "the drive is still there\n");
    ok(GetDriveTypeW(Letter) == DRIVE_NO_ROOT_DIR, "drive type %u\n", GetDriveTypeW(Letter));
    Expect_NoUse(Letter);
    Expect_NoUse(Nonsense);
    Expect_NoUse(Empty);

    /* No letter: NULL and an empty name are the same */
    Error = Add(2, NULL, Share, User, Password, USE_DISKDEV, &ParmError);
    ok(Error == NERR_Success, "NetUseAdd without a letter: %lu\n", Error);
    Test_Information(Share, Empty, Share, USE_DISKDEV, 0);
    Error = NetUseDel(NULL, Share, USE_NOFORCE);
    ok(Error == NERR_Success, "NetUseDel: %lu\n", Error);
    Expect_NoUse(Share);
    Error = Add(2, Empty, Share, User, Password, USE_DISKDEV, &ParmError);
    ok(Error == NERR_Success, "NetUseAdd with an empty letter: %lu\n", Error);
    Error = NetUseDel(NULL, Share, USE_LOTS_OF_FORCE);
    ok(Error == NERR_Success, "NetUseDel: %lu\n", Error);

    Error = Add(2, NULL, Pipes, User, Password, USE_IPC, &ParmError);
    ok(Error == NERR_Success, "NetUseAdd of IPC$: %lu\n", Error);
    Test_Information(Pipes, Empty, Pipes, USE_IPC, 0);
    Error = NetUseDel(NULL, Pipes, USE_NOFORCE);
    ok(Error == NERR_Success, "NetUseDel: %lu\n", Error);
}
