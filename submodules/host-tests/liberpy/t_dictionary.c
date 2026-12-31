/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Exercise the LiberPy shared dictionary loader, refcounting, and candidate search
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define WIN32_LEAN_AND_MEAN
#include "base/ctf/liberpy/dict.c"

static UINT Checks, Failures;
#define CHECK(e) do { \
    ++Checks; \
    if (!(e)) { \
        ++Failures; \
        fprintf(stderr, "%d: check failed: %s\n", __LINE__, #e); \
    } \
} while (0)

static struct
{
    LIBERPY_DICT_HEADER Header;
    LIBERPY_DICT_ENTRY Entry;
    CHAR Key[4];
    WCHAR Value[6];
} Sample =
{
    { LIBERPY_DICT_MAGIC, 1, 1, 32, 44, 4, 48, 12 },
    { 0, 0, 2, 5 },
    "ni", L"你\t你\t泥"
};

static PVOID Data;
static SIZE_T Length;
static DWORD Error;
static BOOL MockWow64;
static BOOL MockSysnativeOnly;
static DWORD SysnativeError;
static UINT MockWinDirOverflow;
static UINT CreateFileCalls;
static UINT Locks, Handles, Views;
static LIBERPY_CANDIDATE Candidates[LIBERPY_MAX_CANDIDATES];
static WCHAR Display[LIBERPY_MAX_DISPLAY + 1];

VOID WINAPI InitializeCriticalSection(LPCRITICAL_SECTION Lock) { CHECK(Lock == &g_Dict.Lock); }
VOID WINAPI DeleteCriticalSection(LPCRITICAL_SECTION Lock) { CHECK(Locks == 0); }
VOID WINAPI EnterCriticalSection(LPCRITICAL_SECTION Lock) { CHECK(!Locks); ++Locks; }
VOID WINAPI LeaveCriticalSection(LPCRITICAL_SECTION Lock) { CHECK(Locks == 1); --Locks; }
DWORD WINAPI GetLastError(VOID) { return Error; }
HANDLE WINAPI GetCurrentProcess(VOID) { return (HANDLE)(ULONG_PTR)-1; }

BOOL WINAPI IsWow64Process(HANDLE Process, PBOOL Wow64)
{
    CHECK(Process == (HANDLE)(ULONG_PTR)-1 && Wow64 != NULL);
    *Wow64 = MockWow64;
    return TRUE;
}

UINT WINAPI GetSystemDirectoryW(LPWSTR Path, UINT Size)
{
    CHECK(Size >= 4);
    wcscpy(Path, L"sys");
    return 3;
}

UINT WINAPI GetSystemWindowsDirectoryW(LPWSTR Path, UINT Size)
{
    CHECK(Size >= 4);
    if (MockWinDirOverflow)
        return MockWinDirOverflow;
    wcscpy(Path, L"win");
    return 3;
}

HANDLE WINAPI CreateFileW(LPCWSTR Name, DWORD Access, DWORD Share, LPSECURITY_ATTRIBUTES Attr,
                          DWORD Mode, DWORD Flags, HANDLE Template)
{
    CHECK(Locks == 1);
    CHECK(Mode == OPEN_EXISTING && Access == GENERIC_READ && Share == FILE_SHARE_READ);
    ++CreateFileCalls;
    if (!wcscmp(Name, L"sys\\liberpy.dat"))
    {
        if (!Data || MockSysnativeOnly)
            return INVALID_HANDLE_VALUE;
        ++Handles;
        return &Length;
    }
    CHECK(MockWow64 && !wcscmp(Name, L"win\\Sysnative\\liberpy.dat"));
    if (!Data)
    {
        Error = SysnativeError;
        return INVALID_HANDLE_VALUE;
    }
    ++Handles;
    return &Length;
}

BOOL WINAPI GetFileSizeEx(HANDLE File, PLARGE_INTEGER Size)
{
    CHECK(File == &Length);
    Size->QuadPart = (LONGLONG)Length;
    return TRUE;
}

HANDLE WINAPI CreateFileMappingW(HANDLE File, LPSECURITY_ATTRIBUTES Attr, DWORD Protect,
                                 DWORD High, DWORD Low, LPCWSTR Name)
{
    CHECK(File == &Length && Protect == PAGE_READONLY);
    ++Handles;
    return &Views;
}

LPVOID WINAPI MapViewOfFile(HANDLE Mapping, DWORD Access, DWORD High, DWORD Low, SIZE_T Size)
{
    CHECK(Mapping == &Views && Access == FILE_MAP_READ);
    ++Views;
    return Data;
}

BOOL WINAPI UnmapViewOfFile(LPCVOID View)
{
    CHECK(View == Data && Views == 1);
    --Views;
    return TRUE;
}

BOOL WINAPI CloseHandle(HANDLE Handle)
{
    CHECK(Handles && !Views);
    --Handles;
    return TRUE;
}

static UINT Query(PCSTR Key, PCWSTR First, UINT Consumed)
{
    UINT Count = 123;
    LiberPyDictQuery(Key, Display, _countof(Display), Candidates, _countof(Candidates), &Count);
    CHECK(Count <= _countof(Candidates));
    if (First)
    {
        CHECK(Count && !wcscmp(Candidates[0].szText, First));
        CHECK(Count && Candidates[0].uConsumed == Consumed);
    }
    else
    {
        CHECK(Count == 0);
    }
    return Count;
}

static VOID CheckBuiltin(VOID)
{
    UINT Count, i;
    WCHAR Guard[3] = { L'!', L'!', L'!' };

    Data = NULL;
    Length = 0;
    LiberPyDictInit();
    CHECK(LiberPyDictGetLastStatus() == LIBERPY_DICT_STATUS_UNLOADED);

    Error = ERROR_ACCESS_DENIED;
    CHECK(!LiberPyDictEnsureLoaded());
    CHECK(LiberPyDictGetLastStatus() == LIBERPY_DICT_STATUS_ACCESS_DENIED);
    Query("nihao", NULL, 0);
    CHECK(!wcscmp(Display, L"ni'hao"));

    Error = ERROR_FILE_NOT_FOUND;
    CHECK(LiberPyDictEnsureLoaded());
    CHECK(LiberPyDictGetLastStatus() == LIBERPY_DICT_STATUS_BUILTIN);

    for (i = 1; i < _countof(BuiltinWords); ++i)
        CHECK(strcmp(BuiltinWords[i - 1].Key, BuiltinWords[i].Key) < 0);

    Query("", NULL, 0);
    Query("'''", NULL, 0);
    Query("NiHaO", L"你好", 5);
    CHECK(!wcscmp(Display, L"ni'hao"));
    Query("ni'hao", L"你好", 5);
    CHECK(!wcscmp(Display, L"ni'hao"));
    Query("xian", L"先", 4);
    Query("xi'an", L"西", 2);
    CHECK(!wcscmp(Display, L"xi'an"));
    Query("nh", L"你好", 2);
    Query("srf", L"输入法", 3);
    Query("zhongwen", L"中文", 8);
    Query("zw", L"中文", 2);
    Query("zhongg", L"中国", 6);
    Query("nihaoshijie", L"你好世界", 11);
    CHECK(Query("ni", L"你", 2) > LIBERPY_PAGE_SIZE);
    Query("niqqq", L"你", 2);

    Candidates[1].uConsumed = 87;
    LiberPyDictQuery("nihao", Guard, 2, Candidates, 1, &Count);
    CHECK(Count == 1 && Candidates[1].uConsumed == 87);
    CHECK(Guard[0] == L'n' && !Guard[1] && Guard[2] == L'!');

    LiberPyDictShutdown();
    CHECK(!Handles && !Views && !Locks);
}

static VOID CheckMappedAndRefcount(VOID)
{
    Data = &Sample;
    Length = sizeof(Sample);
    LiberPyDictInit();

    Sample.Header.Magic = 0x12345678u;
    CHECK(!LiberPyDictEnsureLoaded());
    CHECK(LiberPyDictGetLastStatus() == LIBERPY_DICT_STATUS_CORRUPT);
    CHECK(!Handles && !Views && !Locks);
    Sample.Header.Magic = LIBERPY_DICT_MAGIC;

    Sample.Header.Version = 2;
    CHECK(!LiberPyDictEnsureLoaded());
    CHECK(LiberPyDictGetLastStatus() == LIBERPY_DICT_STATUS_CORRUPT);
    Sample.Header.Version = 1;

    Sample.Header.EntryCount = 0xffffffff;
    CHECK(!LiberPyDictEnsureLoaded());
    CHECK(LiberPyDictGetLastStatus() == LIBERPY_DICT_STATUS_CORRUPT);
    CHECK(!Handles && !Views && !Locks);
    Sample.Header.EntryCount = 1;

    Sample.Header.KeyPoolOffset = 32;
    CHECK(!LiberPyDictEnsureLoaded());
    CHECK(LiberPyDictGetLastStatus() == LIBERPY_DICT_STATUS_CORRUPT);
    Sample.Header.KeyPoolOffset = 44;

    Sample.Header.ValPoolOffset = 46;
    CHECK(!LiberPyDictEnsureLoaded());
    CHECK(LiberPyDictGetLastStatus() == LIBERPY_DICT_STATUS_CORRUPT);
    Sample.Header.ValPoolOffset = 48;

    --Length;
    CHECK(!LiberPyDictEnsureLoaded());
    CHECK(LiberPyDictGetLastStatus() == LIBERPY_DICT_STATUS_CORRUPT);
    ++Length;

    CHECK(LiberPyDictAcquire());
    CHECK(LiberPyDictAcquire());
    CHECK(Query("ni", L"你", 2) == 2);
    CHECK(!wcscmp(Candidates[1].szText, L"泥"));
    CHECK(LiberPyDictGetLastStatus() == LIBERPY_DICT_STATUS_FILE);
    CHECK(Handles == 2 && Views == 1 && !Locks);

    /* Releasing one of two active users must keep the shared mapping alive. */
    LiberPyDictRelease();
    CHECK(Handles == 2 && Views == 1 && !Locks);
    CHECK(Query("ni", L"你", 2) == 2);

    /* Releasing the last active user unmaps and closes the shared dictionary. */
    LiberPyDictRelease();
    CHECK(!Handles && !Views && !Locks);
    CHECK(LiberPyDictGetLastStatus() == LIBERPY_DICT_STATUS_UNLOADED);

    /* A subsequent user can acquire and reload cleanly. */
    CHECK(LiberPyDictAcquire());
    CHECK(Query("ni", L"你", 2) == 2);
    CHECK(Handles == 2 && Views == 1);

    Sample.Entry.KeyOffset = 0xffffffff;
    Query("ni", NULL, 0);
    Sample.Entry.KeyOffset = 0;
    Sample.Entry.ValOffset = 1;
    Query("ni", NULL, 0);
    Sample.Entry.ValOffset = 0;
    Sample.Entry.ValWchars = 6;
    Query("ni", NULL, 0);
    Sample.Entry.ValWchars = 5;
    Sample.Value[1] = 0;
    Query("ni", NULL, 0);
    Sample.Value[1] = L'\t';

    LiberPyDictRelease();
    CHECK(!Handles && !Views && !Locks);
    LiberPyDictShutdown();
    CHECK(!Handles && !Views && !Locks);
}

static VOID CheckWow64SysnativeFallback(VOID)
{
    Data = &Sample;
    Length = sizeof(Sample);
    MockWow64 = TRUE;
    MockSysnativeOnly = TRUE;
    MockWinDirOverflow = 0;
    Error = ERROR_FILE_NOT_FOUND;
    SysnativeError = ERROR_FILE_NOT_FOUND;
    CreateFileCalls = 0;

    LiberPyDictInit();
    CHECK(LiberPyDictAcquire());
    CHECK(Query("ni", L"你", 2) == 2);
    CHECK(!wcscmp(Candidates[1].szText, L"泥"));
    CHECK(LiberPyDictGetLastStatus() == LIBERPY_DICT_STATUS_FILE);
    CHECK(CreateFileCalls == 2);
    CHECK(Handles == 2 && Views == 1 && !Locks);
    LiberPyDictRelease();
    CHECK(!Handles && !Views && !Locks);
    LiberPyDictShutdown();
    CHECK(!Handles && !Views && !Locks);

    Data = NULL;
    Length = 0;
    MockSysnativeOnly = FALSE;
    Error = ERROR_FILE_NOT_FOUND;
    SysnativeError = ERROR_FILE_NOT_FOUND;
    CreateFileCalls = 0;

    LiberPyDictInit();
    CHECK(LiberPyDictEnsureLoaded());
    CHECK(LiberPyDictGetLastStatus() == LIBERPY_DICT_STATUS_BUILTIN);
    CHECK(CreateFileCalls == 2);
    Query("nihao", L"你好", 5);
    LiberPyDictShutdown();
    CHECK(!Handles && !Views && !Locks);

    Error = ERROR_FILE_NOT_FOUND;
    SysnativeError = ERROR_ACCESS_DENIED;
    CreateFileCalls = 0;

    LiberPyDictInit();
    CHECK(!LiberPyDictEnsureLoaded());
    CHECK(LiberPyDictGetLastStatus() == LIBERPY_DICT_STATUS_ACCESS_DENIED);
    CHECK(CreateFileCalls == 2);
    LiberPyDictShutdown();
    CHECK(!Handles && !Views && !Locks);

    Data = &Sample;
    Length = sizeof(Sample);
    MockSysnativeOnly = TRUE;
    Error = ERROR_FILE_NOT_FOUND;
    MockWinDirOverflow = MAX_PATH - 22;
    CreateFileCalls = 0;

    LiberPyDictInit();
    CHECK(!LiberPyDictEnsureLoaded());
    CHECK(LiberPyDictGetLastStatus() == LIBERPY_DICT_STATUS_IO_ERROR);
    CHECK(CreateFileCalls == 1);
    LiberPyDictShutdown();
    CHECK(!Handles && !Views && !Locks);

    MockWow64 = FALSE;
    MockSysnativeOnly = FALSE;
    MockWinDirOverflow = 0;
    SysnativeError = 0;
}

int main(int argc, char **argv)
{
    CheckBuiltin();
    CheckMappedAndRefcount();
    CheckWow64SysnativeFallback();
    if (argc == 2)
    {
        long Size;
        FILE *File = fopen(argv[1], "rb");
        if (!File)
            return 1;
        Size = fseek(File, 0, SEEK_END) ? -1 : ftell(File);
        if (Size <= 0 || Size > 64L * 1024 * 1024 || fseek(File, 0, SEEK_SET))
        {
            fclose(File);
            return 1;
        }
        Length = (SIZE_T)Size;
        Data = malloc(Length);
        if (!Data || fread(Data, 1, Length, File) != Length)
        {
            free(Data);
            fclose(File);
            return 1;
        }
        fclose(File);

        LiberPyDictInit();
        CHECK(LiberPyDictAcquire());
        CHECK(LiberPyDictAcquire());
        Query("nihao", L"你好", 5);
        Query("zhongwen", L"中文", 8);
        Query("caozuoxitong", L"操作系统", 12);
        Query("zhelishi", L"这里是", 8);
        CHECK(!wcscmp(Display, L"zhe'li'shi"));
        Query("nh", L"你好", 2);
        Query("xi'an", L"系", 2);
        CHECK(Candidates[1].uConsumed == 2 && !wcscmp(Candidates[1].szText, L"西"));
        CHECK(Handles == 2 && Views == 1);
        LiberPyDictRelease();
        CHECK(Handles == 2 && Views == 1);
        Query("caozuoxitong", L"操作系统", 12);
        LiberPyDictRelease();
        CHECK(!Handles && !Views && !Locks);
        LiberPyDictShutdown();
        CHECK(!Handles && !Views && !Locks);

        MockWow64 = TRUE;
        MockSysnativeOnly = TRUE;
        Error = ERROR_FILE_NOT_FOUND;
        CreateFileCalls = 0;
        LiberPyDictInit();
        CHECK(LiberPyDictAcquire());
        Query("zhelishi", L"这里是", 8);
        CHECK(LiberPyDictGetLastStatus() == LIBERPY_DICT_STATUS_FILE);
        CHECK(CreateFileCalls == 2);
        LiberPyDictRelease();
        CHECK(!Handles && !Views && !Locks);
        LiberPyDictShutdown();
        CHECK(!Handles && !Views && !Locks);
        MockWow64 = FALSE;
        MockSysnativeOnly = FALSE;
        free(Data);
    }
    printf("%u checks, %u failures\n", Checks, Failures);
    return Failures != 0;
}
