/*
 * PROJECT:     LiberNT API Tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     GetFileInformationByHandle and GetFileInformationByHandleEx on a network share
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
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
#include <winnetwk.h>

typedef struct _NAME_BUFFER
{
    FILE_NAME_INFO Info;
    WCHAR Name[MAX_PATH];
} NAME_BUFFER, *PNAME_BUFFER;

/* the name has its server and share: \\server\share\file without one of the leading backslashes */
static
VOID
CheckNames(
    _In_ HANDLE File,
    _In_z_ LPCWSTR Path)
{
    NAME_BUFFER Name;
    WCHAR Final[MAX_PATH] = L"", Expected[MAX_PATH];
    DECLSPEC_ALIGN(8) FILE_REMOTE_PROTOCOL_INFO Protocol;
    DWORD Length;

    ZeroMemory(&Name, sizeof(Name));
    ok(GetFileInformationByHandleEx(File, FileNameInfo, &Name, sizeof(Name)), "%ls: FileNameInfo failed: %lu\n", Path, GetLastError());
    ok(Name.Info.FileNameLength == wcslen(Path + 1) * sizeof(WCHAR) && _wcsicmp(Name.Info.FileName, Path + 1) == 0,
       "%ls: FileNameInfo \"%ls\", %lu bytes\n", Path, Name.Info.FileName, Name.Info.FileNameLength);

    StringCchPrintfW(Expected, _countof(Expected), L"\\\\?\\UNC%s", Path + 1);
    Length = GetFinalPathNameByHandleW(File, Final, _countof(Final), FILE_NAME_OPENED);
    ok(Length == wcslen(Expected) && _wcsicmp(Final, Expected) == 0, "%ls: opened as \"%ls\", %lu, error %lu\n", Path, Final, Length, GetLastError());
    Final[0] = 0;
    /* Windows 11 keeps the last separator of a name on a server that speaks SMB 2.0.2 */
    if (Expected[wcslen(Expected) - 1] == L'\\' &&
        !(GetFileInformationByHandleEx(File, FileRemoteProtocolInfo, &Protocol, sizeof(Protocol)) &&
          Protocol.ProtocolMajorVersion == 2 && Protocol.ProtocolMinorVersion == 0))
        Expected[wcslen(Expected) - 1] = 0;
    Length = GetFinalPathNameByHandleW(File, Final, _countof(Final), FILE_NAME_NORMALIZED);
    ok(Length == wcslen(Expected) && _wcsicmp(Final, Expected) == 0, "%ls: normalized to \"%ls\", %lu, error %lu\n", Path, Final, Length, GetLastError());
}

/* the connection to the server: its dialect and how it is protected */
static
VOID
CheckProtocol(
    _In_ HANDLE File,
    _In_z_ LPCWSTR Path)
{
    ULONG Info[32], Major, Minor;

    C_ASSERT(sizeof(FILE_REMOTE_PROTOCOL_INFO) == 116);
    SetLastError(0xdeadbeef);
    ok(!GetFileInformationByHandleEx(File, FileRemoteProtocolInfo, Info, 115), "%ls: a short buffer was accepted\n", Path);
    ok(GetLastError() == ERROR_BAD_LENGTH, "%ls: error %lu\n", Path, GetLastError());

    memset(Info, 0xCC, sizeof(Info));
    if (!GetFileInformationByHandleEx(File, FileRemoteProtocolInfo, Info, sizeof(Info)))
    {
        ok(FALSE, "%ls: FileRemoteProtocolInfo failed: %lu\n", Path, GetLastError());
        return;
    }
    ok(Info[0] == MAKELONG(4, 116), "%ls: version and size 0x%lx\n", Path, Info[0]);
    ok(Info[1] == WNNC_NET_LANMAN, "%ls: protocol 0x%lx\n", Path, Info[1]);
    Major = LOWORD(Info[2]);
    Minor = HIWORD(Info[2]);
    ok((Major == 2 && Minor <= 1) || (Major == 3 && Minor <= 1), "%ls: SMB %lu.%lu\n", Path, Major, Minor);
    ok(Info[3] == (Minor == 1 ? (Major == 3 ? 1 : 0) : (Major == 2 ? 2 : Info[3] & 2)), "%ls: revision 0x%lx\n", Path, Info[3]);
    trace("%ls: SMB %lu.%lu.%lu, flags 0x%lx, server 0x%lx, share 0x%lx 0x%lx\n", Path, Major, Minor, Info[3], Info[4],
          Info[13], Info[14], Info[15]);
    /* the messages of every server since SMB 2.1 are signed */
    if (Major == 3 || Minor == 1)
        ok(Info[4] & 0x10, "%ls: flags 0x%lx\n", Path, Info[4]);
    ok(!(Info[15] & RPI_SMB2_SHAREFLAG_ENCRYPT_DATA) || (Info[4] & 8), "%ls: flags 0x%lx, share 0x%lx\n", Path, Info[4], Info[15]);
    ok(Info[29] == 0xCCCCCCCC, "%ls: more than the structure was written\n", Path);
}

static
VOID
TestFile(
    _In_z_ LPCWSTR Root,
    _In_z_ LPCWSTR Relative,
    _In_ DWORD ExpectedSize)
{
    WCHAR Path[MAX_PATH];
    HANDLE File;
    BY_HANDLE_FILE_INFORMATION Information;
    FILE_BASIC_INFO Basic;
    FILE_STANDARD_INFO Standard;
    FILE_ATTRIBUTE_TAG_INFO Tag;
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

    CheckNames(File, Path);
    CheckProtocol(File, Path);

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
    CheckNames(Directory, Path);

    CloseHandle(Directory);
}

/* the 64-bit file index (FileInternalInformation): non-zero, the same for every open of a file and
 * different for another file. The values are traced so that a run after an engine restart can be
 * compared with this one */
static
VOID
TestFileIndex(
    _In_z_ LPCWSTR Root)
{
    static const DWORD share = FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE;
    WCHAR Path[MAX_PATH];
    HANDLE First, Second, Other;
    BY_HANDLE_FILE_INFORMATION A, B, C;
    ULONGLONG IndexA, IndexB, IndexC;

    ok(UncJoin(Path, _countof(Path), L"hello.txt"), "build the path of hello.txt\n");
    First = CreateFileW(Path, FILE_READ_ATTRIBUTES, share, NULL, OPEN_EXISTING, 0, NULL);
    Second = CreateFileW(Path, FILE_READ_ATTRIBUTES, share, NULL, OPEN_EXISTING, 0, NULL);
    ok(First != INVALID_HANDLE_VALUE && Second != INVALID_HANDLE_VALUE,
       "CreateFileW(hello.txt) twice failed: %lu\n", GetLastError());
    if (First == INVALID_HANDLE_VALUE || Second == INVALID_HANDLE_VALUE)
    {
        if (First != INVALID_HANDLE_VALUE)
            CloseHandle(First);
        if (Second != INVALID_HANDLE_VALUE)
            CloseHandle(Second);
        return;
    }
    ZeroMemory(&A, sizeof(A));
    ZeroMemory(&B, sizeof(B));
    ok(GetFileInformationByHandle(First, &A) != FALSE, "GetFileInformationByHandle(hello.txt, first) failed: %lu\n",
       GetLastError());
    ok(GetFileInformationByHandle(Second, &B) != FALSE, "GetFileInformationByHandle(hello.txt, second) failed: %lu\n",
       GetLastError());
    IndexA = ((ULONGLONG)A.nFileIndexHigh << 32) | A.nFileIndexLow;
    IndexB = ((ULONGLONG)B.nFileIndexHigh << 32) | B.nFileIndexLow;
    trace("file index: hello.txt %08lx%08lx, second open %08lx%08lx\n", A.nFileIndexHigh, A.nFileIndexLow,
          B.nFileIndexHigh, B.nFileIndexLow);
    ok(IndexA != 0, "hello.txt: the file index is 0\n");
    ok(IndexA == IndexB, "hello.txt: two opens report %08lx%08lx and %08lx%08lx\n", A.nFileIndexHigh,
       A.nFileIndexLow, B.nFileIndexHigh, B.nFileIndexLow);
    CloseHandle(First);
    CloseHandle(Second);

    ok(UncJoin(Path, _countof(Path), L"with spaces.txt"), "build the path of with spaces.txt\n");
    Other = CreateFileW(Path, FILE_READ_ATTRIBUTES, share, NULL, OPEN_EXISTING, 0, NULL);
    ok(Other != INVALID_HANDLE_VALUE, "CreateFileW(with spaces.txt) failed: %lu\n", GetLastError());
    if (Other == INVALID_HANDLE_VALUE)
        return;
    ZeroMemory(&C, sizeof(C));
    ok(GetFileInformationByHandle(Other, &C) != FALSE, "GetFileInformationByHandle(with spaces.txt) failed: %lu\n",
       GetLastError());
    IndexC = ((ULONGLONG)C.nFileIndexHigh << 32) | C.nFileIndexLow;
    trace("file index: with spaces.txt %08lx%08lx\n", C.nFileIndexHigh, C.nFileIndexLow);
    ok(IndexC != 0 && IndexC != IndexA, "with spaces.txt: the file index %08lx%08lx is 0 or hello.txt's\n",
       C.nFileIndexHigh, C.nFileIndexLow);
    CloseHandle(Other);
}

START_TEST(UncGetFileInformationByHandle)
{
    WCHAR Root[MAX_PATH], Path[MAX_PATH];

    if (!UncHaveShare(Root, _countof(Root)))
        return;

    /* M1a: files */
    TestFile(Root, L"hello.txt", UNC_HELLO_SIZE);
    TestFile(Root, L"with spaces.txt", UNC_SIZE_UNKNOWN);
    TestFile(Root, L"random-1m.bin", UNC_RANDOM_1M_SIZE);
    TestFile(Root, L"sub\\note.txt", UNC_SIZE_UNKNOWN);

    /* the file index: the server's, not the FCB's */
    TestFileIndex(Root);

    /* M1a: directories */
    ok(UncJoin(Path, _countof(Path), L"sub"), "build the path of sub\n");
    TestDirectory(L"sub", Path);
    ok(UncJoin(Path, _countof(Path), L"sub\\empty-dir"), "build the path of sub\\empty-dir\n");
    TestDirectory(L"sub\\empty-dir", Path);
    TestDirectory(L"share root", Root);
    StringCchCatW(Path, _countof(Path), L"\\");
    TestDirectory(L"sub\\empty-dir\\", Path);
    StringCchPrintfW(Path, _countof(Path), L"%s\\", Root);
    TestDirectory(L"share root\\", Path);
}
