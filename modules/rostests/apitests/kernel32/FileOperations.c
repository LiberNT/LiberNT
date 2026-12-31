/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Results and errors of finding, copying, moving and deleting files and directories
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#define EXPECT(Call, Result, Error) \
    do { ULONGLONG Got; DWORD Last; SetLastError(0xdeadbeef); Got = (ULONG_PTR)(Call); Last = GetLastError(); \
         ok(Got == (ULONGLONG)(ULONG_PTR)(Result), "%s: result %I64x, expected %I64x\n", #Call, Got, (ULONGLONG)(ULONG_PTR)(Result)); \
         ok(Last == (Error), "%s: error %lu, expected %lu\n", #Call, Last, (DWORD)(Error)); } while (0)

#define NONE ((ULONG_PTR)INVALID_HANDLE_VALUE)
#define COPY_FLAGS 0x16E4B88F

static WCHAR Folder[MAX_PATH], One[MAX_PATH], Two[MAX_PATH], Missing[MAX_PATH], Below[MAX_PATH];
static CHAR LongName[700];

static BOOL
Fill(PCWSTR Name, PCSTR Text)
{
    HANDLE File = CreateFileW(Name, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    DWORD Written = 0;

    if (File == INVALID_HANDLE_VALUE)
        return FALSE;
    WriteFile(File, Text, (DWORD)strlen(Text), &Written, NULL);
    CloseHandle(File);
    return Written == strlen(Text);
}

static BOOL
Holds(PCWSTR Name, PCSTR Text)
{
    HANDLE File = CreateFileW(Name, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    CHAR Buffer[32];
    DWORD Read = 0;

    if (File == INVALID_HANDLE_VALUE)
        return FALSE;
    ReadFile(File, Buffer, sizeof(Buffer), &Read, NULL);
    CloseHandle(File);
    return Read == strlen(Text) && !memcmp(Buffer, Text, Read);
}

static void
TestFind(void)
{
    WIN32_FIND_DATAW Data;
    WIN32_FIND_DATAA DataA;
    WIN32_FIND_STREAM_DATA Stream;
    WCHAR Name[MAX_PATH];
    DWORD Length = MAX_PATH;
    HANDLE Find;

    EXPECT(FindFirstFileExW(One, FindExInfoMaxInfoLevel, &Data, FindExSearchNameMatch, NULL, 0), NONE, ERROR_INVALID_PARAMETER);
    EXPECT(FindFirstFileExW(One, FindExInfoStandard, &Data, FindExSearchLimitToDevices, NULL, 0), NONE, ERROR_NOT_SUPPORTED);
    EXPECT(FindFirstFileExW(One, FindExInfoStandard, &Data, FindExSearchMaxSearchOp, NULL, 0), NONE, ERROR_INVALID_PARAMETER);
    EXPECT(FindFirstFileExW(One, FindExInfoStandard, &Data, FindExSearchNameMatch, NULL, 8), NONE, ERROR_INVALID_PARAMETER);
    EXPECT(FindFirstFileW(NULL, &Data), NONE, ERROR_PATH_NOT_FOUND);
    EXPECT(FindFirstFileA(NULL, &DataA), NONE, ERROR_PATH_NOT_FOUND);
    EXPECT(FindFirstFileW(L"", &Data), NONE, ERROR_PATH_NOT_FOUND);
    EXPECT(FindFirstFileA(LongName, &DataA), NONE, ERROR_PATH_NOT_FOUND);
    EXPECT(FindFirstFileW(Missing, &Data), NONE, ERROR_FILE_NOT_FOUND);
    EXPECT(FindFirstFileW(Below, &Data), NONE, ERROR_PATH_NOT_FOUND);

    SetLastError(0xdeadbeef);
    Find = FindFirstFileExW(One, FindExInfoBasic, &Data, FindExSearchLimitToDirectories, &Data, FIND_FIRST_EX_LARGE_FETCH);
    ok(Find != INVALID_HANDLE_VALUE && GetLastError() == 0xdeadbeef, "error %lu\n", GetLastError());
    ok(!lstrcmpiW(Data.cFileName, wcsrchr(One, L'\\') + 1), "found %S\n", Data.cFileName);
    ok(Data.cAlternateFileName[0] == 0, "short name %S\n", Data.cAlternateFileName);
    EXPECT(FindNextFileW(Find, &Data), FALSE, ERROR_NO_MORE_FILES);
    EXPECT(FindClose(Find), TRUE, 0xdeadbeef);

    SetLastError(0xdeadbeef);
    Find = FindFirstFileW(L"nul", &Data);
    ok(Find == (HANDLE)1 && GetLastError() == 0xdeadbeef, "handle %p, error %lu\n", Find, GetLastError());
    ok(!lstrcmpiW(Data.cFileName, L"nul"), "found %S\n", Data.cFileName);
    EXPECT(FindNextFileW(Find, &Data), FALSE, ERROR_NO_MORE_FILES);
    EXPECT(FindClose(Find), TRUE, 0xdeadbeef);

    EXPECT(FindClose(INVALID_HANDLE_VALUE), FALSE, ERROR_INVALID_HANDLE);
    EXPECT(FindClose(NULL), FALSE, ERROR_NOACCESS);

    EXPECT(FindFirstStreamW(One, FindStreamInfoMaxInfoLevel, &Stream, 0), NONE, ERROR_INVALID_PARAMETER);
    EXPECT(FindFirstStreamW(One, FindStreamInfoStandard, &Stream, 1), NONE, ERROR_INVALID_PARAMETER);
    EXPECT(FindFirstStreamW(Missing, FindStreamInfoStandard, &Stream, 0), NONE, ERROR_FILE_NOT_FOUND);
    EXPECT(FindFirstFileNameW(One, 1, &Length, Name), NONE, ERROR_INVALID_PARAMETER);
    EXPECT(FindFirstFileNameW(Missing, 0, &Length, Name), NONE, ERROR_FILE_NOT_FOUND);
}

static DWORD CALLBACK
Answer(LARGE_INTEGER Size, LARGE_INTEGER Copied, LARGE_INTEGER StreamSize, LARGE_INTEGER StreamCopied,
       DWORD Stream, DWORD Reason, HANDLE Source, HANDLE Destination, PVOID Data)
{
    return PtrToUlong(Data);
}

static void
TestCopy(void)
{
    BOOL Cancel = TRUE;
    DWORD Bit, Expected;

    ok(Fill(One, "source"), "error %lu\n", GetLastError());
    for (Bit = 1; Bit != 0; Bit <<= 1)
    {
        winetest_push_context("flag %lx", Bit);
        DeleteFileW(Two);
        Expected = (Bit & COPY_FLAGS) ? ERROR_SUCCESS : ERROR_INVALID_PARAMETER;
        EXPECT(CopyFileExW(One, Two, NULL, NULL, NULL, Bit), Expected == ERROR_SUCCESS, Expected);
        ok(Holds(Two, "source") == (Expected == ERROR_SUCCESS), "wrong copy\n");
        winetest_pop_context();
    }
    DeleteFileW(Two);

    EXPECT(CopyFileW(One, Two, TRUE), TRUE, ERROR_SUCCESS);
    EXPECT(CopyFileW(One, Two, TRUE), FALSE, ERROR_FILE_EXISTS);
    EXPECT(CopyFileW(One, Two, FALSE), TRUE, ERROR_SUCCESS);
    EXPECT(CopyFileW(Missing, Two, FALSE), FALSE, ERROR_FILE_NOT_FOUND);
    EXPECT(CopyFileW(One, Below, FALSE), FALSE, ERROR_PATH_NOT_FOUND);
    EXPECT(CopyFileW(One, One, FALSE), FALSE, ERROR_SHARING_VIOLATION);
    EXPECT(CopyFileW(One, Folder, FALSE), FALSE, ERROR_ACCESS_DENIED);
    EXPECT(CopyFileW(Folder, Two, FALSE), FALSE, ERROR_ACCESS_DENIED);
    EXPECT(CopyFileW(NULL, Two, FALSE), FALSE, ERROR_PATH_NOT_FOUND);
    ok(Holds(One, "source") && Holds(Two, "source"), "a failed copy changed a file\n");

    EXPECT(CopyFileExW(One, Two, NULL, NULL, &Cancel, 0), FALSE, ERROR_REQUEST_ABORTED);
    ok(GetFileAttributesW(Two) == INVALID_FILE_ATTRIBUTES, "the canceled copy is there\n");
    EXPECT(CopyFileExW(One, Two, Answer, UlongToPtr(PROGRESS_CANCEL), NULL, 0), FALSE, ERROR_REQUEST_ABORTED);
    ok(GetFileAttributesW(Two) == INVALID_FILE_ATTRIBUTES, "the canceled copy is there\n");
    EXPECT(CopyFileExW(One, Two, Answer, UlongToPtr(PROGRESS_STOP), NULL, 0), FALSE, ERROR_REQUEST_ABORTED);
    ok(GetFileAttributesW(Two) != INVALID_FILE_ATTRIBUTES, "the stopped copy is gone\n");
    EXPECT(CopyFileExW(One, Two, Answer, UlongToPtr(PROGRESS_QUIET), NULL, 0), TRUE, ERROR_SUCCESS);
    ok(Holds(Two, "source"), "wrong copy\n");
    DeleteFileW(Two);
}

static void
TestStreams(void)
{
    WCHAR Windows[MAX_PATH], From[MAX_PATH], To[MAX_PATH], FromStream[MAX_PATH], ToStream[MAX_PATH];

    GetWindowsDirectoryW(Windows, RTL_NUMBER_OF(Windows));
    swprintf(From, RTL_NUMBER_OF(From), L"%ls\\fo%lu.a", Windows, GetCurrentProcessId());
    swprintf(To, RTL_NUMBER_OF(To), L"%ls\\fo%lu.b", Windows, GetCurrentProcessId());
    swprintf(FromStream, RTL_NUMBER_OF(FromStream), L"%ls:named", From);
    swprintf(ToStream, RTL_NUMBER_OF(ToStream), L"%ls:named", To);

    if (Fill(From, "main") && Fill(FromStream, "stream"))
    {
        EXPECT(CopyFileW(From, To, FALSE), TRUE, ERROR_SUCCESS);
        ok(Holds(To, "main"), "the data is missing\n");
        ok(Holds(ToStream, "stream"), "the named stream is missing\n");
    }
    else
    {
        skip("no named streams in %S, error %lu\n", Windows, GetLastError());
    }
    DeleteFileW(To);
    DeleteFileW(From);
}

static void
TestMoveAndDelete(void)
{
    ok(Fill(One, "one") && Fill(Two, "two"), "error %lu\n", GetLastError());
    EXPECT(MoveFileW(Missing, Two), FALSE, ERROR_FILE_NOT_FOUND);
    EXPECT(MoveFileW(One, Two), FALSE, ERROR_ALREADY_EXISTS);
    EXPECT(MoveFileW(NULL, Two), FALSE, ERROR_PATH_NOT_FOUND);
    EXPECT(MoveFileW(One, NULL), FALSE, ERROR_PATH_NOT_FOUND);
    EXPECT(MoveFileW(One, L""), FALSE, ERROR_PATH_NOT_FOUND);
    EXPECT(MoveFileW(Missing, L""), FALSE, ERROR_FILE_NOT_FOUND);
    EXPECT(MoveFileW(One, Below), FALSE, ERROR_PATH_NOT_FOUND);
    EXPECT(MoveFileExW(One, Two, MOVEFILE_COPY_ALLOWED | MOVEFILE_DELAY_UNTIL_REBOOT), FALSE, ERROR_INVALID_PARAMETER);
    EXPECT(MoveFileA(LongName, "x"), FALSE, ERROR_PATH_NOT_FOUND);
    EXPECT(MoveFileExW(One, Two, MOVEFILE_REPLACE_EXISTING), TRUE, 0xdeadbeef);
    ok(Holds(Two, "one"), "wrong file\n");
    ok(GetFileAttributesW(One) == INVALID_FILE_ATTRIBUTES, "the file is still there\n");

    ok(Fill(One, "new"), "error %lu\n", GetLastError());
    EXPECT(ReplaceFileW(NULL, One, NULL, 0, NULL, NULL), FALSE, ERROR_INVALID_PARAMETER);
    EXPECT(ReplaceFileW(Two, NULL, NULL, 0, NULL, NULL), FALSE, ERROR_INVALID_PARAMETER);
    EXPECT(ReplaceFileW(Two, One, NULL, 8, NULL, NULL), FALSE, ERROR_INVALID_PARAMETER);
    EXPECT(ReplaceFileW(Two, One, NULL, 0, Two, NULL), FALSE, ERROR_INVALID_PARAMETER);
    EXPECT(ReplaceFileW(Missing, One, NULL, 0, NULL, NULL), FALSE, ERROR_FILE_NOT_FOUND);
    EXPECT(ReplaceFileW(Two, Missing, NULL, 0, NULL, NULL), FALSE, ERROR_FILE_NOT_FOUND);
    ok(Holds(Two, "one"), "a failed replacement changed the file\n");
    ok(ReplaceFileW(Two, One, NULL, 0, NULL, NULL), "error %lu\n", GetLastError());
    ok(Holds(Two, "new"), "the file is not replaced\n");
    ok(GetFileAttributesW(One) == INVALID_FILE_ATTRIBUTES, "the replacement is still there\n");

    EXPECT(DeleteFileW(NULL), FALSE, ERROR_PATH_NOT_FOUND);
    EXPECT(DeleteFileW(L""), FALSE, ERROR_PATH_NOT_FOUND);
    EXPECT(DeleteFileA(LongName), FALSE, ERROR_PATH_NOT_FOUND);
    EXPECT(DeleteFileW(Missing), FALSE, ERROR_FILE_NOT_FOUND);
    EXPECT(DeleteFileW(Below), FALSE, ERROR_PATH_NOT_FOUND);
    EXPECT(DeleteFileW(Folder), FALSE, ERROR_ACCESS_DENIED);
    EXPECT(DeleteFileW(Two), TRUE, 0xdeadbeef);
    EXPECT(DeleteFileW(Two), FALSE, ERROR_FILE_NOT_FOUND);
}

static void
TestDirectories(void)
{
    WCHAR Full[MAX_PATH + 8];
    SIZE_T Length;

    EXPECT(CreateDirectoryW(NULL, NULL), FALSE, ERROR_PATH_NOT_FOUND);
    EXPECT(CreateDirectoryW(L"", NULL), FALSE, ERROR_PATH_NOT_FOUND);
    EXPECT(CreateDirectoryA(LongName, NULL), FALSE, ERROR_PATH_NOT_FOUND);
    EXPECT(CreateDirectoryW(Folder, NULL), FALSE, ERROR_ALREADY_EXISTS);
    EXPECT(CreateDirectoryW(Below, NULL), FALSE, ERROR_PATH_NOT_FOUND);
    EXPECT(CreateDirectoryExW(Missing, Two, NULL), FALSE, ERROR_FILE_NOT_FOUND);
    EXPECT(CreateDirectoryExW(Folder, Two, NULL), TRUE, 0xdeadbeef);
    EXPECT(RemoveDirectoryW(Two), TRUE, 0xdeadbeef);

    wcscpy(Full, Folder);
    Length = wcslen(Full);
    Full[Length++] = L'\\';
    while (Length < 249)
        Full[Length++] = L'd';
    Full[249] = 0;
    EXPECT(CreateDirectoryW(Full, NULL), FALSE, ERROR_FILENAME_EXCED_RANGE);
    Full[247] = 0;
    EXPECT(CreateDirectoryW(Full, NULL), TRUE, 0xdeadbeef);
    EXPECT(RemoveDirectoryW(Full), TRUE, 0xdeadbeef);

    ok(Fill(One, "x"), "error %lu\n", GetLastError());
    EXPECT(RemoveDirectoryW(NULL), FALSE, ERROR_PATH_NOT_FOUND);
    EXPECT(RemoveDirectoryW(L""), FALSE, ERROR_PATH_NOT_FOUND);
    EXPECT(RemoveDirectoryW(Missing), FALSE, ERROR_FILE_NOT_FOUND);
    EXPECT(RemoveDirectoryW(One), FALSE, ERROR_DIRECTORY);
    EXPECT(RemoveDirectoryW(Folder), FALSE, ERROR_DIR_NOT_EMPTY);
    DeleteFileW(One);
}

static void
TestNotifyAndControl(void)
{
    DWORD Returned = 0xcccccccc;
    ULONG Changes[64];
    HANDLE File;

    ok(Fill(One, "x"), "error %lu\n", GetLastError());
    EXPECT(FindFirstChangeNotificationW(Missing, FALSE, FILE_NOTIFY_CHANGE_SIZE), NONE, ERROR_FILE_NOT_FOUND);
    EXPECT(FindFirstChangeNotificationW(Folder, FALSE, 0), NONE, ERROR_INVALID_PARAMETER);
    EXPECT(FindFirstChangeNotificationW(One, FALSE, FILE_NOTIFY_CHANGE_SIZE), NONE, ERROR_DIRECTORY);
    EXPECT(FindFirstChangeNotificationA(LongName, FALSE, FILE_NOTIFY_CHANGE_SIZE), NONE, ERROR_PATH_NOT_FOUND);
    EXPECT(FindNextChangeNotification(NULL), FALSE, ERROR_INVALID_HANDLE);
    EXPECT(FindCloseChangeNotification(NULL), FALSE, ERROR_INVALID_HANDLE);

    File = FindFirstChangeNotificationW(Folder, FALSE, FILE_NOTIFY_CHANGE_FILE_NAME);
    ok(File != INVALID_HANDLE_VALUE, "error %lu\n", GetLastError());
    ok(WaitForSingleObject(File, 0) == WAIT_TIMEOUT, "signaled before the change\n");
    DeleteFileW(One);
    ok(WaitForSingleObject(File, INFINITE) == WAIT_OBJECT_0, "not signaled\n");
    EXPECT(FindNextChangeNotification(File), TRUE, 0xdeadbeef);
    EXPECT(FindCloseChangeNotification(File), TRUE, 0xdeadbeef);

    File = CreateFileW(Folder, FILE_LIST_DIRECTORY, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL,
                       OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, NULL);
    ok(File != INVALID_HANDLE_VALUE, "error %lu\n", GetLastError());
    EXPECT(ReadDirectoryChangesW(File, Changes, sizeof(Changes), FALSE, 0, &Returned, NULL, NULL), FALSE, ERROR_INVALID_PARAMETER);
    EXPECT(ReadDirectoryChangesW(NULL, Changes, sizeof(Changes), FALSE, 1, &Returned, NULL, NULL), FALSE, ERROR_INVALID_HANDLE);
    EXPECT(DeviceIoControl(NULL, FSCTL_GET_COMPRESSION, NULL, 0, Changes, 2, &Returned, NULL), FALSE, ERROR_INVALID_HANDLE);
    EXPECT(CancelIo(NULL), FALSE, ERROR_INVALID_HANDLE);
    EXPECT(CancelIoEx(File, NULL), FALSE, ERROR_NOT_FOUND);
    ok(Returned == 0xcccccccc, "%lx bytes returned by calls that failed\n", Returned);
    CloseHandle(File);
}

START_TEST(FileOperations)
{
    WCHAR Temporary[MAX_PATH - 40];

    memset(LongName, 'a', sizeof(LongName) - 1);
    GetTempPathW(RTL_NUMBER_OF(Temporary), Temporary);
    swprintf(Folder, RTL_NUMBER_OF(Folder), L"%lsfo%lu", Temporary, GetCurrentProcessId());
    swprintf(One, RTL_NUMBER_OF(One), L"%ls\\one", Folder);
    swprintf(Two, RTL_NUMBER_OF(Two), L"%ls\\two", Folder);
    swprintf(Missing, RTL_NUMBER_OF(Missing), L"%ls\\missing", Folder);
    swprintf(Below, RTL_NUMBER_OF(Below), L"%ls\\missing\\x", Folder);
    EXPECT(CreateDirectoryW(Folder, NULL), TRUE, 0xdeadbeef);
    ok(Fill(One, "source"), "error %lu\n", GetLastError());

    TestFind();
    TestCopy();
    TestStreams();
    TestMoveAndDelete();
    TestDirectories();
    TestNotifyAndControl();

    DeleteFileW(One);
    DeleteFileW(Two);
    EXPECT(RemoveDirectoryW(Folder), TRUE, 0xdeadbeef);
}
