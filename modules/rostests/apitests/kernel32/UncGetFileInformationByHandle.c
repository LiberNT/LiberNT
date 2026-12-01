/*
 * PROJECT:     LiberNT API Tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     GetFileInformationByHandle and GetFileInformationByHandleEx on a network share
 */

/*
 * Runs unchanged on Windows 11 and on LiberNT. Lane needed for each check:
 *   M1a (read path)  - every check in this file: the files are only queried.
 *   The checks are: the BY_HANDLE_FILE_INFORMATION of a file, a subdirectory
 *   and the share root; the Ex classes FileBasicInfo, FileStandardInfo,
 *   FileNameInfo and FileAttributeTagInfo. The volume serial number and the
 *   file index are not compared: a server may report either as zero.
 */

#include "precomp.h"
#include <uncshare.h>

typedef struct _NAME_BUFFER
{
    FILE_NAME_INFO Info;
    WCHAR Name[MAX_PATH];
} NAME_BUFFER, *PNAME_BUFFER;

static
VOID
TestFile(
    _In_z_ LPCWSTR Root,
    _In_z_ LPCWSTR Relative,
    _In_ LPCWSTR LeafName,
    _In_ DWORD ExpectedSize)
{
    WCHAR Path[MAX_PATH];
    HANDLE File;
    BY_HANDLE_FILE_INFORMATION Information;
    FILE_BASIC_INFO Basic;
    FILE_STANDARD_INFO Standard;
    FILE_ATTRIBUTE_TAG_INFO Tag;
    NAME_BUFFER Name;
    DWORD Error;
    BOOL Result;

    ok(UncJoin(Path, _countof(Path), Relative), "build the path of %ls\n", Relative);
    File = CreateFileW(Path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL,
                       OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    ok(File != INVALID_HANDLE_VALUE, "CreateFileW(%ls) failed: %lu\n", Relative, GetLastError());
    if (File == INVALID_HANDLE_VALUE)
        return;

    /* M1a: BY_HANDLE_FILE_INFORMATION */
    ZeroMemory(&Information, sizeof(Information));
    SetLastError(0xdeadbeef);
    Result = GetFileInformationByHandle(File, &Information);
    Error = GetLastError();
    ok(Result != FALSE, "GetFileInformationByHandle(%ls) failed: %lu\n", Relative, Error);
    if (Result)
    {
        ok(Information.dwFileAttributes != 0 && !(Information.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY),
           "%ls: attributes %lx, expected a file\n", Relative, Information.dwFileAttributes);
        if (ExpectedSize != UNC_SIZE_UNKNOWN)
            ok(Information.nFileSizeHigh == 0 && Information.nFileSizeLow == ExpectedSize,
               "%ls: size %lu:%lu, expected %lu\n", Relative, Information.nFileSizeHigh, Information.nFileSizeLow, ExpectedSize);
        else
            ok(Information.nFileSizeLow != 0, "%ls: size is zero\n", Relative);
        ok(Information.nNumberOfLinks >= 1, "%ls: %lu links, expected at least 1\n", Relative, Information.nNumberOfLinks);
        ok(Information.ftLastWriteTime.dwLowDateTime != 0 || Information.ftLastWriteTime.dwHighDateTime != 0,
           "%ls: last write time is zero\n", Relative);
        trace("%ls: attributes %lx, size %lu, links %lu\n", Relative, Information.dwFileAttributes,
              Information.nFileSizeLow, Information.nNumberOfLinks);
    }

    /* M1a: FileBasicInfo repeats the attributes and the times */
    ZeroMemory(&Basic, sizeof(Basic));
    Result = GetFileInformationByHandleEx(File, FileBasicInfo, &Basic, sizeof(Basic));
    ok(Result != FALSE, "GetFileInformationByHandleEx(FileBasicInfo) failed: %lu\n", GetLastError());
    if (Result)
    {
        ok(Basic.FileAttributes == Information.dwFileAttributes, "FileBasicInfo attributes %lx, expected %lx\n", Basic.FileAttributes, Information.dwFileAttributes);
        ok(Basic.LastWriteTime.QuadPart == ((LONGLONG)Information.ftLastWriteTime.dwHighDateTime << 32 | Information.ftLastWriteTime.dwLowDateTime),
           "FileBasicInfo last write time %I64d differs from the BY_HANDLE value\n", Basic.LastWriteTime.QuadPart);
    }

    /* M1a: FileStandardInfo */
    ZeroMemory(&Standard, sizeof(Standard));
    Result = GetFileInformationByHandleEx(File, FileStandardInfo, &Standard, sizeof(Standard));
    ok(Result != FALSE, "GetFileInformationByHandleEx(FileStandardInfo) failed: %lu\n", GetLastError());
    if (Result)
    {
        ok(Standard.EndOfFile.QuadPart == Information.nFileSizeLow, "FileStandardInfo end of file %I64d, BY_HANDLE size %lu\n", Standard.EndOfFile.QuadPart, Information.nFileSizeLow);
        ok(Standard.AllocationSize.QuadPart >= Standard.EndOfFile.QuadPart, "FileStandardInfo allocation size %I64d for a file of %I64d bytes\n", Standard.AllocationSize.QuadPart, Standard.EndOfFile.QuadPart);
        ok(Standard.NumberOfLinks == Information.nNumberOfLinks, "FileStandardInfo links %lu, BY_HANDLE links %lu\n", Standard.NumberOfLinks, Information.nNumberOfLinks);
        ok(Standard.Directory == FALSE, "FileStandardInfo says the file is a directory\n");
        ok(Standard.DeletePending == FALSE, "FileStandardInfo says delete pending\n");
    }

    /* M1a: FileNameInfo is the name of the file, not the path */
    ZeroMemory(&Name, sizeof(Name));
    Result = GetFileInformationByHandleEx(File, FileNameInfo, &Name, sizeof(Name));
    ok(Result != FALSE, "GetFileInformationByHandleEx(FileNameInfo) failed: %lu\n", GetLastError());
    if (Result)
    {
        trace("%ls: FileNameInfo \"%.*ls\"\n", Relative, (int)(Name.Info.FileNameLength / sizeof(WCHAR)), Name.Info.FileName);
        ok(Name.Info.FileNameLength == wcslen(LeafName) * sizeof(WCHAR), "FileNameInfo length %lu, expected %lu\n", Name.Info.FileNameLength, (DWORD)(wcslen(LeafName) * sizeof(WCHAR)));
        ok(Name.Info.FileNameLength <= sizeof(Name.Name) && _wcsnicmp(Name.Info.FileName, LeafName, wcslen(LeafName)) == 0,
           "FileNameInfo \"%ls\", expected \"%ls\"\n", Name.Info.FileName, LeafName);
    }

    /* M1a: FileAttributeTagInfo */
    ZeroMemory(&Tag, sizeof(Tag));
    Result = GetFileInformationByHandleEx(File, FileAttributeTagInfo, &Tag, sizeof(Tag));
    ok(Result != FALSE, "GetFileInformationByHandleEx(FileAttributeTagInfo) failed: %lu\n", GetLastError());
    if (Result)
    {
        ok(Tag.FileAttributes == Information.dwFileAttributes, "FileAttributeTagInfo attributes %lx, expected %lx\n", Tag.FileAttributes, Information.dwFileAttributes);
        ok(Tag.ReparseTag == 0, "FileAttributeTagInfo reparse tag %lx, expected 0\n", Tag.ReparseTag);
    }

    CloseHandle(File);
}

static
VOID
TestDirectory(
    _In_z_ LPCWSTR Display,
    _In_z_ LPCWSTR Path)
{
    HANDLE Directory;
    BY_HANDLE_FILE_INFORMATION Information;
    FILE_STANDARD_INFO Standard;
    BOOL Result;

    Directory = CreateFileW(Path, FILE_LIST_DIRECTORY | FILE_READ_ATTRIBUTES,
                            FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING,
                            FILE_FLAG_BACKUP_SEMANTICS, NULL);
    ok(Directory != INVALID_HANDLE_VALUE, "CreateFileW(%ls) failed: %lu\n", Display, GetLastError());
    if (Directory == INVALID_HANDLE_VALUE)
        return;

    /* M1a: a directory reports FILE_ATTRIBUTE_DIRECTORY and Directory == TRUE */
    ZeroMemory(&Information, sizeof(Information));
    Result = GetFileInformationByHandle(Directory, &Information);
    ok(Result != FALSE, "GetFileInformationByHandle(%ls) failed: %lu\n", Display, GetLastError());
    if (Result)
        ok((Information.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0, "%ls: attributes %lx, expected FILE_ATTRIBUTE_DIRECTORY\n", Display, Information.dwFileAttributes);

    ZeroMemory(&Standard, sizeof(Standard));
    Result = GetFileInformationByHandleEx(Directory, FileStandardInfo, &Standard, sizeof(Standard));
    ok(Result != FALSE, "GetFileInformationByHandleEx(FileStandardInfo) on %ls failed: %lu\n", Display, GetLastError());
    if (Result)
        ok(Standard.Directory != FALSE, "%ls: FileStandardInfo.Directory is FALSE\n", Display);

    CloseHandle(Directory);
}

START_TEST(UncGetFileInformationByHandle)
{
    WCHAR Root[MAX_PATH], Path[MAX_PATH];

    if (!UncHaveShare(Root, _countof(Root)))
        return;

    /* M1a: files */
    TestFile(Root, L"hello.txt", L"hello.txt", UNC_HELLO_SIZE);
    TestFile(Root, L"with spaces.txt", L"with spaces.txt", UNC_SIZE_UNKNOWN);
    TestFile(Root, L"random-1m.bin", L"random-1m.bin", UNC_RANDOM_1M_SIZE);
    TestFile(Root, L"sub\\note.txt", L"note.txt", UNC_SIZE_UNKNOWN);

    /* M1a: directories */
    ok(UncJoin(Path, _countof(Path), L"sub"), "build the path of sub\n");
    TestDirectory(L"sub", Path);
    ok(UncJoin(Path, _countof(Path), L"sub\\empty-dir"), "build the path of sub\\empty-dir\n");
    TestDirectory(L"sub\\empty-dir", Path);
    TestDirectory(L"share root", Root);
}
