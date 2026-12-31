/*
 * PROJECT:     LiberNT API Tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Symbolic links, hard links and reparse points on a network share
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "precomp.h"
#include <uncshare.h>
#include <winioctl.h>
#include <ndk/iotypes.h>

#define TARGET_TEXT "link target"

static WCHAR Dir[MAX_PATH];

static LPCWSTR
At(_In_ LPCWSTR Name)
{
    static WCHAR Paths[4][MAX_PATH];
    static ULONG Next;
    LPWSTR Path = Paths[Next++ % _countof(Paths)];

    StringCchPrintfW(Path, MAX_PATH, L"%s\\%s", Dir, Name);
    return Path;
}

static DWORD
ReadText(_In_ LPCWSTR Path, _Out_writes_z_(Size) PSTR Text, _In_ DWORD Size)
{
    HANDLE File;
    DWORD Read = 0, Error = ERROR_SUCCESS;

    Text[0] = 0;
    File = CreateFileW(Path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, 0, NULL);
    if (File == INVALID_HANDLE_VALUE)
        return GetLastError();
    if (!ReadFile(File, Text, Size - 1, &Read, NULL))
        Error = GetLastError();
    Text[Read] = 0;
    CloseHandle(File);
    return Error;
}

static BOOL
WriteText(_In_ LPCWSTR Path, _In_ PCSTR Text)
{
    HANDLE File;
    DWORD Written = 0;
    BOOL Ret;

    File = CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    if (File == INVALID_HANDLE_VALUE)
        return FALSE;
    Ret = WriteFile(File, Text, (DWORD)strlen(Text), &Written, NULL) && Written == strlen(Text);
    CloseHandle(File);
    return Ret;
}

/* What the policy says about links on a share; Windows counts the relative ones as links from remote to remote */
static BOOL
IsLinkClassEnabled(_In_ BOOL RemoteToRemote)
{
    DWORD Data = 0, Size = sizeof(Data);

    return RegGetValueW(HKEY_LOCAL_MACHINE, L"SYSTEM\\CurrentControlSet\\Control\\FileSystem",
                        RemoteToRemote ? L"SymlinkRemoteToRemoteEvaluation" : L"SymlinkRemoteToLocalEvaluation",
                        RRF_RT_REG_DWORD, NULL, &Data, &Size) == ERROR_SUCCESS && Data != 0;
}

static DWORD
GetPolicyError(_In_ BOOL RemoteToRemote)
{
    /* Windows follows every link of the computer's own shares */
    if (!wcsncmp(Dir, L"\\\\127.0.0.1\\", 12) || IsLinkClassEnabled(RemoteToRemote))
        return ERROR_SUCCESS;
    return RemoteToRemote && IsLinkClassEnabled(FALSE) ? ERROR_NETWORK_ACCESS_DENIED : ERROR_SYMLINK_CLASS_DISABLED;
}

static HANDLE
OpenLink(_In_ LPCWSTR Path, _In_ DWORD Access)
{
    return CreateFileW(Path, Access, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING,
                       FILE_FLAG_OPEN_REPARSE_POINT | FILE_FLAG_BACKUP_SEMANTICS, NULL);
}

static void
Test_Follow(void)
{
    static const struct { LPCWSTR Link, Target; DWORD Flags, Error; } Links[] =
    {
        { L"rel.lnk", L"target.txt", 0, ERROR_SUCCESS },
        { L"sub\\up.lnk", L"..\\target.txt", 0, ERROR_SUCCESS },
        { L"down.lnk", L"sub\\inside.txt", 0, ERROR_SUCCESS },
        { L"gone.lnk", L"nothing.txt", 0, ERROR_FILE_NOT_FOUND },
        { L"chain.lnk", L"rel.lnk", 0, ERROR_SUCCESS },
        { L"loop.lnk", L"loop.lnk", 0, ERROR_CANT_RESOLVE_FILENAME },
        { L"local.lnk", L"C:\\Windows\\win.ini", 0, ERROR_SUCCESS },
        { L"remote.lnk", NULL, 0, ERROR_SUCCESS },
        { L"dirlink", L"sub", SYMBOLIC_LINK_FLAG_DIRECTORY, ERROR_SUCCESS },
    };
    WCHAR Remote[MAX_PATH], Path[MAX_PATH];
    CHAR Text[64];
    DWORD Error, Attributes, Expected;
    BOOL Local, Written;
    ULONG i;

    StringCchCopyW(Remote, _countof(Remote), At(L"target.txt"));
    trace("Links that are followed: remote to remote %d, remote to local %d\n", IsLinkClassEnabled(TRUE), IsLinkClassEnabled(FALSE));
    for (i = 0; i < _countof(Links); i++)
    {
        StringCchCopyW(Path, _countof(Path), At(Links[i].Link));
        SetLastError(0xdeadbeef);
        if (!CreateSymbolicLinkW(Path, Links[i].Target ? Links[i].Target : Remote, Links[i].Flags))
        {
            ok(FALSE, "%S: cannot create the link, error %lu\n", Links[i].Link, GetLastError());
            continue;
        }
        Attributes = GetFileAttributesW(Path);
        ok(Attributes != INVALID_FILE_ATTRIBUTES && (Attributes & FILE_ATTRIBUTE_REPARSE_POINT), "%S: attributes 0x%lx\n",
           Links[i].Link, Attributes);
        if (Links[i].Flags & SYMBOLIC_LINK_FLAG_DIRECTORY)
        {
            StringCchCatW(Path, _countof(Path), L"\\inside.txt");
            ok(Attributes & FILE_ATTRIBUTE_DIRECTORY, "%S: attributes 0x%lx\n", Links[i].Link, Attributes);
        }
        Error = ReadText(Path, Text, sizeof(Text));
        Local = Links[i].Target != NULL && Links[i].Target[1] == L':';
        Expected = GetPolicyError(!Local);
        if (Expected == ERROR_SUCCESS)
            Expected = Links[i].Error;
        ok(Error == Expected, "%S: error %lu, expected %lu\n", Links[i].Link, Error, Expected);
        if (Expected == ERROR_SUCCESS && !Local)
            ok(!strcmp(Text, TARGET_TEXT), "%S: read '%s'\n", Links[i].Link, Text);
    }

    Expected = GetPolicyError(TRUE);
    SetLastError(ERROR_SUCCESS);
    Written = WriteText(At(L"rel.lnk"), "through");
    Error = Written ? ERROR_SUCCESS : GetLastError();
    ok(Error == Expected, "writing through the link: error %lu, expected %lu\n", Error, Expected);
    Error = ReadText(At(L"target.txt"), Text, sizeof(Text));
    ok(Error == ERROR_SUCCESS && !strcmp(Text, Expected == ERROR_SUCCESS ? "through" : TARGET_TEXT), "error %lu, target holds '%s'\n",
       Error, Text);
    ok(GetFileAttributesW(At(L"rel.lnk")) & FILE_ATTRIBUTE_REPARSE_POINT, "the link was replaced\n");
    ok(WriteText(At(L"target.txt"), TARGET_TEXT), "error %lu\n", GetLastError());
}

static void
Test_Find(void)
{
    WIN32_FIND_DATAW Data;
    DWORD Error, Expected;
    HANDLE Find;

    Find = FindFirstFileW(At(L"rel.lnk"), &Data);
    ok(Find != INVALID_HANDLE_VALUE, "error %lu\n", GetLastError());
    if (Find != INVALID_HANDLE_VALUE)
    {
        ok(Data.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT, "attributes 0x%lx\n", Data.dwFileAttributes);
        ok(Data.dwReserved0 == IO_REPARSE_TAG_SYMLINK, "tag 0x%lx\n", Data.dwReserved0);
        FindClose(Find);
    }
    Expected = GetPolicyError(TRUE);
    Find = FindFirstFileW(At(L"dirlink\\*.txt"), &Data);
    Error = Find != INVALID_HANDLE_VALUE ? ERROR_SUCCESS : GetLastError();
    ok(Error == Expected, "error %lu, expected %lu\n", Error, Expected);
    if (Find != INVALID_HANDLE_VALUE)
    {
        ok(!lstrcmpiW(Data.cFileName, L"inside.txt"), "found %S\n", Data.cFileName);
        FindClose(Find);
    }
}

static void
Test_ReparsePoint(void)
{
    union { REPARSE_DATA_BUFFER Reparse; BYTE Bytes[MAXIMUM_REPARSE_DATA_BUFFER_SIZE]; } Data;
    HANDLE File;
    DWORD Returned, Needed;
    PWCHAR Name;
    BOOL Ret;

    File = OpenLink(At(L"rel.lnk"), FILE_READ_ATTRIBUTES);
    ok(File != INVALID_HANDLE_VALUE, "error %lu\n", GetLastError());
    if (File == INVALID_HANDLE_VALUE)
        return;
    Returned = 0xdeadbeef;
    Ret = DeviceIoControl(File, FSCTL_GET_REPARSE_POINT, NULL, 0, &Data, sizeof(Data), &Returned, NULL);
    ok(Ret, "error %lu\n", GetLastError());
    if (Ret)
    {
        ok(Data.Reparse.ReparseTag == IO_REPARSE_TAG_SYMLINK, "tag 0x%lx\n", Data.Reparse.ReparseTag);
        ok(Data.Reparse.SymbolicLinkReparseBuffer.Flags == 1, "flags 0x%lx\n", Data.Reparse.SymbolicLinkReparseBuffer.Flags);
        ok(Returned == Data.Reparse.ReparseDataLength + 8u, "returned %lu, length %u\n", Returned, Data.Reparse.ReparseDataLength);
        Name = (PWCHAR)((PBYTE)Data.Reparse.SymbolicLinkReparseBuffer.PathBuffer +
                        Data.Reparse.SymbolicLinkReparseBuffer.SubstituteNameOffset);
        ok(Data.Reparse.SymbolicLinkReparseBuffer.SubstituteNameLength == 10 * sizeof(WCHAR) &&
           !wcsncmp(Name, L"target.txt", 10), "name length %u\n", Data.Reparse.SymbolicLinkReparseBuffer.SubstituteNameLength);
        Needed = Returned;
        SetLastError(0xdeadbeef);
        Ret = DeviceIoControl(File, FSCTL_GET_REPARSE_POINT, NULL, 0, &Data, Needed - 2, &Returned, NULL);
        ok(!Ret && GetLastError() == ERROR_MORE_DATA, "ret %d, error %lu\n", Ret, GetLastError());
        SetLastError(0xdeadbeef);
        Ret = DeviceIoControl(File, FSCTL_GET_REPARSE_POINT, NULL, 0, &Data, 4, &Returned, NULL);
        ok(!Ret && GetLastError() == ERROR_INSUFFICIENT_BUFFER, "ret %d, error %lu\n", Ret, GetLastError());
    }
    CloseHandle(File);

    File = OpenLink(At(L"target.txt"), FILE_READ_ATTRIBUTES);
    ok(File != INVALID_HANDLE_VALUE, "error %lu\n", GetLastError());
    SetLastError(0xdeadbeef);
    Ret = DeviceIoControl(File, FSCTL_GET_REPARSE_POINT, NULL, 0, &Data, sizeof(Data), &Returned, NULL);
    ok(!Ret && GetLastError() == ERROR_NOT_A_REPARSE_POINT, "ret %d, error %lu\n", Ret, GetLastError());
    CloseHandle(File);

    ok(CreateSymbolicLinkW(At(L"plain.lnk"), L"target.txt", 0), "error %lu\n", GetLastError());
    File = OpenLink(At(L"plain.lnk"), GENERIC_WRITE);
    ok(File != INVALID_HANDLE_VALUE, "error %lu\n", GetLastError());
    ZeroMemory(&Data, sizeof(Data));
    Data.Reparse.ReparseTag = IO_REPARSE_TAG_SYMLINK;
    Ret = DeviceIoControl(File, FSCTL_DELETE_REPARSE_POINT, &Data, 8, NULL, 0, &Returned, NULL);
    ok(Ret, "error %lu\n", GetLastError());
    CloseHandle(File);
    ok(!(GetFileAttributesW(At(L"plain.lnk")) & FILE_ATTRIBUTE_REPARSE_POINT), "still a link\n");
    ok(DeleteFileW(At(L"plain.lnk")), "error %lu\n", GetLastError());
}

static void
Test_HardLink(void)
{
    BY_HANDLE_FILE_INFORMATION Info;
    HANDLE File;
    CHAR Text[64];
    BOOL Ret;

    ok(CreateHardLinkW(At(L"hard.txt"), At(L"target.txt"), NULL), "error %lu\n", GetLastError());
    ok(ReadText(At(L"hard.txt"), Text, sizeof(Text)) == ERROR_SUCCESS && !strcmp(Text, TARGET_TEXT), "read '%s'\n", Text);
    File = OpenLink(At(L"target.txt"), FILE_READ_ATTRIBUTES);
    Ret = GetFileInformationByHandle(File, &Info);
    /* Windows 11 may answer 1 from what the create told it, without asking the server */
    ok(Ret && (Info.nNumberOfLinks == 1 || Info.nNumberOfLinks == 2), "ret %d, %lu links\n", Ret, Ret ? Info.nNumberOfLinks : 0);
    CloseHandle(File);
    SetLastError(0xdeadbeef);
    Ret = CreateHardLinkW(At(L"hard.txt"), At(L"target.txt"), NULL);
    ok(!Ret && GetLastError() == ERROR_ALREADY_EXISTS, "ret %d, error %lu\n", Ret, GetLastError());
    ok(DeleteFileW(At(L"hard.txt")), "error %lu\n", GetLastError());
    ok(ReadText(At(L"target.txt"), Text, sizeof(Text)) == ERROR_SUCCESS && !strcmp(Text, TARGET_TEXT), "read '%s'\n", Text);
}

static void
Test_Delete(void)
{
    static const LPCWSTR Files[] =
    {
        L"rel.lnk", L"sub\\up.lnk", L"down.lnk", L"gone.lnk", L"chain.lnk", L"loop.lnk", L"local.lnk", L"remote.lnk"
    };
    ULONG i;

    for (i = 0; i < _countof(Files); i++)
        ok(DeleteFileW(At(Files[i])), "%S: error %lu\n", Files[i], GetLastError());
    ok(RemoveDirectoryW(At(L"dirlink")), "error %lu\n", GetLastError());
    ok(GetFileAttributesW(At(L"sub\\inside.txt")) != INVALID_FILE_ATTRIBUTES, "deleting the link emptied its target\n");
    ok(GetFileAttributesW(At(L"target.txt")) != INVALID_FILE_ATTRIBUTES, "deleting the link deleted its target\n");
}

START_TEST(UncLinks)
{
    WCHAR Root[MAX_PATH];
    BOOL Ret;

    if (!UncHaveShare(Root, _countof(Root)))
        return;
    if (!UncShareIsWritable(Root))
    {
        skip("The share is read-only\n");
        return;
    }
    UncScratchPath(Dir, _countof(Dir), L"links");
    Ret = CreateDirectoryW(Dir, NULL) && CreateDirectoryW(At(L"sub"), NULL) &&
          WriteText(At(L"target.txt"), TARGET_TEXT) && WriteText(At(L"sub\\inside.txt"), TARGET_TEXT);
    ok(Ret, "cannot prepare %S: error %lu\n", Dir, GetLastError());
    if (Ret)
    {
        Test_HardLink();
        SetLastError(0xdeadbeef);
        if (!CreateSymbolicLinkW(At(L"probe.lnk"), L"target.txt", 0) && GetLastError() == ERROR_PRIVILEGE_NOT_HELD)
        {
            skip("The server does not let this account create symbolic links\n");
        }
        else
        {
            DeleteFileW(At(L"probe.lnk"));
            Test_Follow();
            Test_Find();
            Test_ReparsePoint();
            Test_Delete();
        }
    }
    DeleteFileW(At(L"sub\\inside.txt"));
    DeleteFileW(At(L"target.txt"));
    RemoveDirectoryW(At(L"sub"));
    ok(RemoveDirectoryW(Dir), "%S stays behind: error %lu\n", Dir, GetLastError());
}
