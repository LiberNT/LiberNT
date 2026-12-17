/*
 * PROJECT:         ReactOS api tests
 * LICENSE:         GPLv2+ - See COPYING in the top level directory
 * PURPOSE:         Tests for Tunnel Cache
 * PROGRAMMER:      Pierre Schweitzer <pierre.schweitzer@reactos.org>
 */

#include "precomp.h"

#define MAXIMUM_DIRECTORY_PATH (MAX_PATH - 12)
#define DEEP_NAME_LENGTH 130

static
void
Test_VeryLongTests(void)
{
    UCHAR i = 0;
    HANDLE hFile;
    CHAR TestDir[] = "XTestDirTunnelCache";
    CHAR OldDir[MAX_PATH];
    FILETIME FileTime, File1Time;

    win_skip("Too long, see: ROSTESTS-177\n");
    return;

    /* Create a blank test directory */
    if (GetCurrentDirectory(MAX_PATH, OldDir) == 0)
    {
        win_skip("No test directory available\n");
        return;
    }

    /* Create a blank test directory */
    for (; i < 10; ++i)
    {
        TestDir[0] = '0' + i;
        if (CreateDirectory(TestDir, NULL))
        {
            if (SetCurrentDirectory(TestDir) == 0)
            {
                RemoveDirectory(TestDir);
                win_skip("No test directory available\n");
                return;
            }

            break;
        }
    }

    if (i == 10)
    {
        win_skip("No test directory available\n");
        return;
    }

    hFile = CreateFile("file1",
                       GENERIC_READ | GENERIC_WRITE,
                       0, NULL,
                       CREATE_NEW,
                       FILE_ATTRIBUTE_NORMAL,
                       NULL);
    ok(hFile != INVALID_HANDLE_VALUE, "CreateFile() failed\n");
    ok(GetFileTime(hFile, &FileTime, NULL, NULL) != FALSE, "GetFileTime() failed\n");
    CloseHandle(hFile);

    /* Wait a least 10ms (resolution of FAT) */
    /* XXX: Increased to 1s for ReactOS... */
    Sleep(1000);

    hFile = CreateFile("file2",
                       GENERIC_READ | GENERIC_WRITE,
                       0, NULL,
                       CREATE_NEW,
                       FILE_ATTRIBUTE_NORMAL,
                       NULL);
    ok(hFile != INVALID_HANDLE_VALUE, "CreateFile() failed\n");
    CloseHandle(hFile);

    ok(MoveFile("file1", "file") != FALSE, "MoveFile() failed\n");
    /* Sleep over cache expiry */
    /* FIXME: Query correct value from registry if it exists:
     * \HKLM\System\CurrentControlSet\Control\FileSystem\MaximumTunnelEntryAgeInSeconds */
    Sleep(16000);
    ok(MoveFile("file2", "file1") != FALSE, "MoveFile() failed\n");

    hFile = CreateFile("file1",
                       GENERIC_READ,
                       0, NULL,
                       OPEN_EXISTING,
                       FILE_ATTRIBUTE_NORMAL,
                       NULL);
    ok(hFile != INVALID_HANDLE_VALUE, "CreateFile() failed\n");
    ok(GetFileTime(hFile, &File1Time, NULL, NULL) != FALSE, "GetFileTime() failed\n");
    CloseHandle(hFile);

    ok(RtlCompareMemory(&FileTime, &File1Time, sizeof(FILETIME)) != sizeof(FILETIME), "Tunnel cache still in action?\n");

    DeleteFile("file2");
    DeleteFile("file1");
    DeleteFile("file");

    SetCurrentDirectory(OldDir);
    RemoveDirectory(TestDir);
}

static
void
Test_LongTests(void)
{
    UCHAR i = 0;
    HANDLE hFile;
    CHAR TestDir[] = "XTestDirTunnelCache";
    CHAR OldDir[MAX_PATH];
    FILETIME FileTime, File1Time;
    ULARGE_INTEGER Past;

    /* Create a blank test directory */
    if (GetCurrentDirectory(MAX_PATH, OldDir) == 0)
    {
        win_skip("No test directory available\n");
        return;
    }

    /* Create a blank test directory */
    for (; i < 10; ++i)
    {
        TestDir[0] = '0' + i;
        if (CreateDirectory(TestDir, NULL))
        {
            if (SetCurrentDirectory(TestDir) == 0)
            {
                RemoveDirectory(TestDir);
                win_skip("No test directory available\n");
                return;
            }

            break;
        }
    }

    if (i == 10)
    {
        win_skip("No test directory available\n");
        return;
    }

    hFile = CreateFile("file1",
                       GENERIC_READ | GENERIC_WRITE,
                       0, NULL,
                       CREATE_NEW,
                       FILE_ATTRIBUTE_NORMAL,
                       NULL);
    ok(hFile != INVALID_HANDLE_VALUE, "CreateFile() failed\n");
    ok(GetFileTime(hFile, &FileTime, NULL, NULL) != FALSE, "GetFileTime() failed\n");
    /* An hour back, so the creation time of file2 cannot match it */
    Past.LowPart = FileTime.dwLowDateTime;
    Past.HighPart = FileTime.dwHighDateTime;
    Past.QuadPart -= 36000000000ULL;
    FileTime.dwLowDateTime = Past.LowPart;
    FileTime.dwHighDateTime = Past.HighPart;
    ok(SetFileTime(hFile, &FileTime, NULL, NULL) != FALSE, "SetFileTime() failed\n");
    CloseHandle(hFile);

    hFile = CreateFile("file2",
                       GENERIC_READ | GENERIC_WRITE,
                       0, NULL,
                       CREATE_NEW,
                       FILE_ATTRIBUTE_NORMAL,
                       NULL);
    ok(hFile != INVALID_HANDLE_VALUE, "CreateFile() failed\n");
    CloseHandle(hFile);

    ok(MoveFile("file1", "file") != FALSE, "MoveFile() failed\n");
    ok(MoveFile("file2", "file1") != FALSE, "MoveFile() failed\n");

    hFile = CreateFile("file1",
                       GENERIC_READ,
                       0, NULL,
                       OPEN_EXISTING,
                       FILE_ATTRIBUTE_NORMAL,
                       NULL);
    ok(hFile != INVALID_HANDLE_VALUE, "CreateFile() failed\n");
    ok(GetFileTime(hFile, &File1Time, NULL, NULL) != FALSE, "GetFileTime() failed\n");
    CloseHandle(hFile);

    ros_skip_flaky
    ok(RtlCompareMemory(&FileTime, &File1Time, sizeof(FILETIME)) == sizeof(FILETIME), "Tunnel cache failed\n");

    DeleteFile("file2");
    DeleteFile("file1");
    DeleteFile("file");

    SetCurrentDirectory(OldDir);
    RemoveDirectory(TestDir);
}

static
void
Test_ShortTests(void)
{
    UCHAR i = 0;
    CHAR ShortName[14];
    HANDLE hFile, hFind;
    WIN32_FIND_DATA FileInfo;
    CHAR TestDir[] = "XTestDirTunnelCache";
    CHAR OldDir[MAX_PATH];

    /* Create a blank test directory */
    if (GetCurrentDirectory(MAX_PATH, OldDir) == 0)
    {
        win_skip("No test directory available\n");
        return;
    }

    /* Create a blank test directory */
    for (; i < 10; ++i)
    {
        TestDir[0] = '0' + i;
        if (CreateDirectory(TestDir, NULL))
        {
            if (SetCurrentDirectory(TestDir) == 0)
            {
                RemoveDirectory(TestDir);
                win_skip("No test directory available\n");
                return;
            }

            break;
        }
    }

    if (i == 10)
    {
        win_skip("No test directory available\n");
        return;
    }

    hFile = CreateFile("verylongfilename",
                       GENERIC_READ | GENERIC_WRITE,
                       0, NULL,
                       CREATE_NEW,
                       FILE_ATTRIBUTE_NORMAL,
                       NULL);
    ok(hFile != INVALID_HANDLE_VALUE, "CreateFile() failed\n");
    CloseHandle(hFile);

    hFind = FindFirstFile("verylongfilename", &FileInfo);
    ok(hFind != INVALID_HANDLE_VALUE, "FindFirstFile() failed\n");
    FindClose(hFind);
    RtlCopyMemory(ShortName, FileInfo.cAlternateFileName, sizeof(ShortName));

    ok(MoveFile("verylongfilename", "verylongfilename2") != FALSE, "MoveFile() failed\n");
    hFind = FindFirstFile("verylongfilename2", &FileInfo);
    ok(hFind != INVALID_HANDLE_VALUE, "FindFirstFile() failed\n");
    FindClose(hFind);
    ok(strcmp(FileInfo.cAlternateFileName, ShortName) == 0, "strcmp() failed\n");

    hFile = CreateFile("randomfilename",
                       GENERIC_READ | GENERIC_WRITE,
                       0, NULL,
                       CREATE_NEW,
                       FILE_ATTRIBUTE_NORMAL,
                       NULL);
    ok(hFile != INVALID_HANDLE_VALUE, "CreateFile() failed\n");
    CloseHandle(hFile);

    ok(MoveFileEx("randomfilename", "verylongfilename2", MOVEFILE_REPLACE_EXISTING) != FALSE, "MoveFile() failed\n");
    hFind = FindFirstFile("verylongfilename2", &FileInfo);
    ok(hFind != INVALID_HANDLE_VALUE, "FindFirstFile() failed\n");
    FindClose(hFind);
    ok(strcmp(FileInfo.cAlternateFileName, ShortName) == 0, "strcmp() failed\n");

    DeleteFile("randomfilename");
    DeleteFile("verylongfilename");
    DeleteFile("verylongfilename2");

    SetCurrentDirectory(OldDir);
    RemoveDirectory(TestDir);
}

static
BOOL
CreateEntry(PCWSTR Path, BOOL Directory)
{
    HANDLE File;

    if (Directory)
        return CreateDirectoryW(Path, NULL);
    File = CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_NEW, 0, NULL);
    if (File == INVALID_HANDLE_VALUE)
        return FALSE;
    CloseHandle(File);
    return TRUE;
}

static
BOOL
DeleteEntry(PCWSTR Path, BOOL Directory)
{
    BOOL Done = Directory ? RemoveDirectoryW(Path) : DeleteFileW(Path);

    ok(Done, "got %lu\n", GetLastError());
    return Done;
}

static
BOOL
SetCreationTime(PCWSTR Path, const FILETIME *Time)
{
    HANDLE File = CreateFileW(Path, FILE_WRITE_ATTRIBUTES, 0, NULL, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, NULL);
    BOOL Done;

    ok(File != INVALID_HANDLE_VALUE, "got %lu\n", GetLastError());
    if (File == INVALID_HANDLE_VALUE)
        return FALSE;
    Done = SetFileTime(File, Time, NULL, NULL);
    ok(Done, "got %lu\n", GetLastError());
    CloseHandle(File);
    return Done;
}

static
BOOL
MoveEntry(PCWSTR From, PCWSTR To)
{
    BOOL Done = MoveFileW(From, To);

    ok(Done, "got %lu\n", GetLastError());
    return Done;
}

static
void
CheckTunnel(PCWSTR Root, BOOL OldDirectory, BOOL NewDirectory, BOOL MoveOld, BOOL MoveNew)
{
    SYSTEMTIME Time = { 2020, 5, 0, 17, 12, 30, 0, 0 };
    WIN32_FILE_ATTRIBUTE_DATA Information = { 0 };
    WCHAR Path[MAX_PATH], Moved[MAX_PATH], Source[MAX_PATH];
    FILETIME Old;
    BOOL Created, Done, Restored;

    Done = SUCCEEDED(StringCchPrintfW(Path, ARRAYSIZE(Path), L"%s\\entry with a long name %d%d%d%d", Root,
                                      OldDirectory, NewDirectory, MoveOld, MoveNew)) &&
           SUCCEEDED(StringCchPrintfW(Moved, ARRAYSIZE(Moved), L"%s\\moved", Root)) &&
           SUCCEEDED(StringCchPrintfW(Source, ARRAYSIZE(Source), L"%s\\source", Root));
    ok(Done, "the paths below %S are too long\n", Root);
    if (!Done)
        return;
    SystemTimeToFileTime(&Time, &Old);
    Created = CreateEntry(Path, OldDirectory);
    ok(Created, "got %lu\n", GetLastError());
    if (!Created)
        return;
    if (!SetCreationTime(Path, &Old) || !(MoveOld ? MoveEntry(Path, Moved) : DeleteEntry(Path, OldDirectory)))
    {
        DeleteEntry(Path, OldDirectory);
        return;
    }

    Created = CreateEntry(MoveNew ? Source : Path, NewDirectory);
    ok(Created, "got %lu\n", GetLastError());
    if (Created && MoveNew && !MoveEntry(Source, Path))
    {
        DeleteEntry(Source, NewDirectory);
        Created = FALSE;
    }
    if (Created)
    {
        Done = GetFileAttributesExW(Path, GetFileExInfoStandard, &Information);
        ok(Done, "got %lu\n", GetLastError());
        Restored = !CompareFileTime(&Information.ftCreationTime, &Old);
        if (Done)
            ok(Restored == (!OldDirectory && !NewDirectory), "%s %s, %s %s: the old creation time was %s\n",
               OldDirectory ? "folder" : "file", MoveOld ? "renamed" : "deleted",
               NewDirectory ? "folder" : "file", MoveNew ? "renamed" : "created",
               Restored ? "restored" : "not restored");
        DeleteEntry(Path, NewDirectory);
    }
    if (MoveOld)
        DeleteEntry(Moved, OldDirectory);
}

static
BOOL
GetShortName(PCWSTR Path, PWSTR ShortName)
{
    WIN32_FIND_DATAW Information;
    HANDLE Find = FindFirstFileW(Path, &Information);

    ok(Find != INVALID_HANDLE_VALUE, "got %lu\n", GetLastError());
    if (Find == INVALID_HANDLE_VALUE)
        return FALSE;
    FindClose(Find);
    StringCchCopyW(ShortName, ARRAYSIZE(Information.cAlternateFileName), Information.cAlternateFileName);
    return TRUE;
}

static
void
CheckShortName(PCWSTR Root)
{
    WCHAR First[MAX_PATH], Second[MAX_PATH], Old[14], New[14];
    BOOL Done, HasFirst, HasSecond;

    Done = SUCCEEDED(StringCchPrintfW(First, ARRAYSIZE(First), L"%s\\short name first", Root)) &&
           SUCCEEDED(StringCchPrintfW(Second, ARRAYSIZE(Second), L"%s\\short name second", Root));
    ok(Done, "the paths below %S are too long\n", Root);
    if (!Done)
        return;
    HasFirst = CreateEntry(First, FALSE);
    ok(HasFirst, "got %lu\n", GetLastError());
    HasSecond = CreateEntry(Second, FALSE);
    ok(HasSecond, "got %lu\n", GetLastError());
    Done = HasFirst && HasSecond && GetShortName(Second, Old);
    if (HasFirst)
        DeleteEntry(First, FALSE);
    if (HasSecond)
        DeleteEntry(Second, FALSE);
    if (!Done)
        return;
    HasSecond = CreateEntry(Second, FALSE);
    ok(HasSecond, "got %lu\n", GetLastError());
    if (!HasSecond)
        return;
    if (GetShortName(Second, New))
        ok(!wcscmp(New, Old), "got short name '%S', it was '%S'\n", New, Old);
    DeleteEntry(Second, FALSE);
}

static
void
CheckFolder(PCWSTR Root)
{
    ULONG Index;

    for (Index = 0; Index < 16; ++Index)
        CheckTunnel(Root, !!(Index & 1), !!(Index & 2), !!(Index & 4), !!(Index & 8));
    CheckShortName(Root);
}

static
void
Test_Folders(void)
{
    WCHAR Temp[MAX_PATH], Root[MAX_PATH], Deep[MAX_PATH], Name[DEEP_NAME_LENGTH + 1];
    DWORD Length;
    ULONG Index;
    BOOL Done;

    Length = GetTempPathW(ARRAYSIZE(Temp), Temp);
    ok(Length != 0 && Length < ARRAYSIZE(Temp), "got length %lu, error %lu\n", Length, GetLastError());
    if (Length == 0 || Length >= ARRAYSIZE(Temp))
        return;
    if (Length + ARRAYSIZE(L"tunFFFF.tmp\\entry with a long name 1111") > MAXIMUM_DIRECTORY_PATH)
    {
        skip("the temporary folder leaves no room for the test folders\n");
        return;
    }
    Done = GetTempFileNameW(Temp, L"tun", 0, Root) != 0;
    ok(Done, "got %lu\n", GetLastError());
    if (!Done)
        return;
    DeleteFileW(Root);
    Done = CreateDirectoryW(Root, NULL);
    ok(Done, "got %lu\n", GetLastError());
    if (!Done)
        return;
    CheckFolder(Root);
    for (Index = 0; Index < DEEP_NAME_LENGTH; ++Index)
        Name[Index] = L'd';
    Name[Index] = UNICODE_NULL;
    if (Length + DEEP_NAME_LENGTH + ARRAYSIZE(L"tunFFFF.tmp\\\\entry with a long name 1111") > MAXIMUM_DIRECTORY_PATH)
    {
        skip("the temporary folder leaves no room for a long folder name\n");
    }
    else
    {
        Done = SUCCEEDED(StringCchPrintfW(Deep, ARRAYSIZE(Deep), L"%s\\%s", Root, Name)) && CreateDirectoryW(Deep, NULL);
        ok(Done, "got %lu\n", GetLastError());
        if (Done)
        {
            CheckFolder(Deep);
            ok(RemoveDirectoryW(Deep), "got %lu\n", GetLastError());
        }
    }
    ok(RemoveDirectoryW(Root), "got %lu\n", GetLastError());
}

START_TEST(TunnelCache)
{
    Test_Folders();
    Test_ShortTests();
    Test_LongTests();
    Test_VeryLongTests();
}
