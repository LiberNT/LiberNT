/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that data written through a mapping of a grown file is never lost
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#define OLD_SIZE 0x1000
#define NEW_SIZE 0x9000

static WCHAR TestFile[MAX_PATH];

static HANDLE OpenGrownFile(BOOL CachedFirst, PBYTE *View)
{
    BYTE Old[OLD_SIZE], Byte;
    HANDLE File, Mapping;
    DWORD Bytes;

    *View = NULL;
    memset(Old, 0x11, sizeof(Old));
    File = CreateFileW(TestFile, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL,
                       CREATE_ALWAYS, 0, NULL);
    ok(File != INVALID_HANDLE_VALUE, "CreateFileW failed, error %lu\n", GetLastError());
    if (File == INVALID_HANDLE_VALUE)
        return File;
    ok(WriteFile(File, Old, sizeof(Old), &Bytes, NULL) && Bytes == sizeof(Old), "error %lu\n", GetLastError());
    CloseHandle(File);

    File = CreateFileW(TestFile, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL,
                       OPEN_EXISTING, 0, NULL);
    ok(File != INVALID_HANDLE_VALUE, "CreateFileW failed, error %lu\n", GetLastError());
    if (File == INVALID_HANDLE_VALUE)
        return File;
    if (CachedFirst)
        ok(ReadFile(File, &Byte, 1, &Bytes, NULL) && Byte == 0x11, "error %lu\n", GetLastError());
    ok(SetFilePointer(File, NEW_SIZE, NULL, FILE_BEGIN) == NEW_SIZE, "error %lu\n", GetLastError());
    ok(SetEndOfFile(File), "error %lu\n", GetLastError());

    Mapping = CreateFileMappingW(File, NULL, PAGE_READWRITE, 0, 0, NULL);
    ok(Mapping != NULL, "CreateFileMappingW failed, error %lu\n", GetLastError());
    *View = MapViewOfFile(Mapping, FILE_MAP_WRITE, 0, 0, NEW_SIZE);
    ok(*View != NULL, "MapViewOfFile failed, error %lu\n", GetLastError());
    CloseHandle(Mapping);
    if (*View == NULL)
    {
        CloseHandle(File);
        return INVALID_HANDLE_VALUE;
    }
    ok((*View)[OLD_SIZE - 1] == 0x11 && (*View)[OLD_SIZE] == 0, "got %02x %02x\n", (*View)[OLD_SIZE - 1],
       (*View)[OLD_SIZE]);
    return File;
}

static void CheckBytes_(int Line, HANDLE File, const DWORD (*Expected)[2], ULONG Count)
{
    ULONG i;

    for (i = 0; i < Count; i++)
    {
        BYTE Byte = 0xEE;
        DWORD Bytes = 0;

        SetFilePointer(File, Expected[i][0], NULL, FILE_BEGIN);
        ok_(__FILE__, Line)(ReadFile(File, &Byte, 1, &Bytes, NULL) && Bytes == 1, "read at %lx, error %lu\n",
                            Expected[i][0], GetLastError());
        ok_(__FILE__, Line)(Byte == Expected[i][1], "byte at %lx is %02x, expected %02lx\n", Expected[i][0], Byte,
                            Expected[i][1]);
    }
}
#define CheckBytes(File, Expected) CheckBytes_(__LINE__, File, Expected, RTL_NUMBER_OF(Expected))

static void CheckReopened_(int Line, const DWORD (*Expected)[2], ULONG Count)
{
    WCHAR Copy[MAX_PATH];
    HANDLE File;

    File = CreateFileW(TestFile, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    ok_(__FILE__, Line)(File != INVALID_HANDLE_VALUE, "CreateFileW failed, error %lu\n", GetLastError());
    ok_(__FILE__, Line)(GetFileSize(File, NULL) == NEW_SIZE, "size %lx\n", GetFileSize(File, NULL));
    CheckBytes_(Line, File, Expected, Count);
    CloseHandle(File);

    wcscpy(Copy, TestFile);
    wcscat(Copy, L"2");
    ok_(__FILE__, Line)(CopyFileW(TestFile, Copy, FALSE), "CopyFileW failed, error %lu\n", GetLastError());
    File = CreateFileW(Copy, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    ok_(__FILE__, Line)(File != INVALID_HANDLE_VALUE, "CreateFileW failed, error %lu\n", GetLastError());
    CheckBytes_(Line, File, Expected, Count);
    CloseHandle(File);
    DeleteFileW(Copy);
}
#define CheckReopened(Expected) CheckReopened_(__LINE__, Expected, RTL_NUMBER_OF(Expected))

static void PurgeFile(void)
{
    HANDLE File = CreateFileW(TestFile, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING,
                              FILE_FLAG_NO_BUFFERING, NULL);
    PVOID Buffer = VirtualAlloc(NULL, 0x1000, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    DWORD Bytes = 0;

    ok(File != INVALID_HANDLE_VALUE, "CreateFileW failed, error %lu\n", GetLastError());
    ok(Buffer != NULL, "VirtualAlloc failed, error %lu\n", GetLastError());
    ok(ReadFile(File, Buffer, 0x1000, &Bytes, NULL) && Bytes == 0x1000, "error %lu\n", GetLastError());
    VirtualFree(Buffer, 0, MEM_RELEASE);
    CloseHandle(File);
}

static void Test_UnmapAndClose(BOOL CachedFirst)
{
    static const DWORD Expected[][2] = { { 0xFFF, 0x11 }, { 0x1000, 0x5A }, { 0x1001, 0 }, { 0x4FFF, 0 },
                                         { 0x5000, 0x5B }, { 0x5FFF, 0x5B }, { 0x6000, 0 }, { 0x8FFF, 0x5C } };
    PBYTE View;
    HANDLE File = OpenGrownFile(CachedFirst, &View);

    if (File == INVALID_HANDLE_VALUE)
        return;
    View[0x1000] = 0x5A;
    memset(View + 0x5000, 0x5B, 0x1000);
    View[0x8FFF] = 0x5C;
    UnmapViewOfFile(View);
    CheckBytes(File, Expected);
    CloseHandle(File);
    CheckReopened(Expected);
    PurgeFile();
    CheckReopened(Expected);
}

static void Test_PartialFlush(BOOL CachedFirst)
{
    static const DWORD Expected[][2] = { { 0x2000, 0x5A }, { 0x3800, 0x5B }, { 0x4000, 0 }, { 0x8000, 0x5C } };
    PBYTE View;
    HANDLE File = OpenGrownFile(CachedFirst, &View);

    if (File == INVALID_HANDLE_VALUE)
        return;
    View[0x2000] = 0x5A;
    View[0x3800] = 0x5B;
    View[0x8000] = 0x5C;
    ok(FlushViewOfFile(View + 0x8000, 1), "error %lu\n", GetLastError());
    ok(View[0x2000] == 0x5A && View[0x3800] == 0x5B && View[0x8000] == 0x5C && View[0x4000] == 0,
       "got %02x %02x %02x %02x\n", View[0x2000], View[0x3800], View[0x8000], View[0x4000]);
    CheckBytes(File, Expected);
    UnmapViewOfFile(View);
    CloseHandle(File);
    CheckReopened(Expected);
}

static void Test_CloseWithView(BOOL CachedFirst)
{
    static const DWORD Expected[][2] = { { 0x5000, 0x5A }, { 0x6000, 0x5B }, { 0x7000, 0 } };
    PBYTE View;
    HANDLE File = OpenGrownFile(CachedFirst, &View);

    if (File == INVALID_HANDLE_VALUE)
        return;
    View[0x5000] = 0x5A;
    CloseHandle(File);
    ok(View[0x5000] == 0x5A, "got %02x\n", View[0x5000]);
    View[0x6000] = 0x5B;
    UnmapViewOfFile(View);
    CheckReopened(Expected);
}

static void Test_WriteBehindView(BOOL CachedFirst)
{
    static const DWORD Expected[][2] = { { 0x1800, 0x5A }, { 0x2000, 0x5B }, { 0x3000, 0 }, { 0x5FFF, 0x5F },
                                         { 0x6000, 0x5C }, { 0x600F, 0x5C }, { 0x6010, 0 }, { 0x6800, 0x5E },
                                         { 0x7000, 0x5D } };
    BYTE Data[16];
    DWORD Bytes;
    PBYTE View;
    HANDLE File = OpenGrownFile(CachedFirst, &View);

    if (File == INVALID_HANDLE_VALUE)
        return;
    View[0x1800] = 0x5A;
    View[0x2000] = 0x5B;
    View[0x5FFF] = 0x5F;
    View[0x6800] = 0x5E;
    View[0x7000] = 0x5D;
    memset(Data, 0x5C, sizeof(Data));
    SetFilePointer(File, 0x6000, NULL, FILE_BEGIN);
    ok(WriteFile(File, Data, sizeof(Data), &Bytes, NULL) && Bytes == sizeof(Data), "error %lu\n", GetLastError());
    ok(View[0x1800] == 0x5A && View[0x2000] == 0x5B && View[0x5FFF] == 0x5F && View[0x6000] == 0x5C &&
       View[0x6800] == 0x5E && View[0x7000] == 0x5D && View[0x3000] == 0, "got %02x %02x %02x %02x %02x %02x %02x\n",
       View[0x1800], View[0x2000], View[0x5FFF], View[0x6000], View[0x6800], View[0x7000], View[0x3000]);
    UnmapViewOfFile(View);
    CloseHandle(File);
    CheckReopened(Expected);
}

static void Test_WriteOverFlushedData(BOOL CachedFirst)
{
    static const DWORD Expected[][2] = { { 0x2000, 0x5A }, { 0x5FFF, 0 }, { 0x6000, 0x5C }, { 0x6010, 0 },
                                         { 0x6800, 0x5B }, { 0x8000, 0x5D } };
    BYTE Data[16];
    DWORD Bytes;
    PBYTE View;
    HANDLE File = OpenGrownFile(CachedFirst, &View);

    if (File == INVALID_HANDLE_VALUE)
        return;
    View[0x2000] = 0x5A;
    View[0x6800] = 0x5B;
    View[0x8000] = 0x5D;
    ok(FlushViewOfFile(View, 0), "error %lu\n", GetLastError());
    UnmapViewOfFile(View);
    PurgeFile();
    memset(Data, 0x5C, sizeof(Data));
    SetFilePointer(File, 0x6000, NULL, FILE_BEGIN);
    ok(WriteFile(File, Data, sizeof(Data), &Bytes, NULL) && Bytes == sizeof(Data), "error %lu\n", GetLastError());
    CheckBytes(File, Expected);
    CloseHandle(File);
    CheckReopened(Expected);
}

enum { SHRINK_CACHED, SHRINK_MAPPED, SHRINK_BOTH, SHRINK_LIMIT };

static void Test_ShrinkAndGrow(DWORD Size, ULONG How, BOOL Overwrite)
{
    BYTE Data[0x1000];
    HANDLE File, Mapping;
    DWORD Bytes, i;
    PBYTE View;

    winetest_push_context("shrink to %lx way %lu overwrite %d", Size, How, Overwrite);
    memset(Data, 0x77, sizeof(Data));
    DeleteFileW(TestFile);
    File = CreateFileW(TestFile, GENERIC_READ | GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    ok(File != INVALID_HANDLE_VALUE, "CreateFileW failed, error %lu\n", GetLastError());
    if (How == SHRINK_MAPPED)
    {
        SetFilePointer(File, NEW_SIZE, NULL, FILE_BEGIN);
        ok(SetEndOfFile(File), "error %lu\n", GetLastError());
    }
    else
    {
        for (i = 0; i < NEW_SIZE; i += sizeof(Data))
            ok(WriteFile(File, Data, sizeof(Data), &Bytes, NULL), "error %lu\n", GetLastError());
    }
    if (How != SHRINK_CACHED)
    {
        Mapping = CreateFileMappingW(File, NULL, PAGE_READWRITE, 0, 0, NULL);
        View = MapViewOfFile(Mapping, FILE_MAP_WRITE, 0, 0, NEW_SIZE);
        ok(View != NULL, "MapViewOfFile failed, error %lu\n", GetLastError());
        memset(View, 0x77, NEW_SIZE);
        UnmapViewOfFile(View);
        CloseHandle(Mapping);
    }
    if (Overwrite)
    {
        CloseHandle(File);
        File = CreateFileW(TestFile, GENERIC_READ | GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
        ok(File != INVALID_HANDLE_VALUE, "CreateFileW failed, error %lu\n", GetLastError());
        Size = 0;
    }
    SetFilePointer(File, Size, NULL, FILE_BEGIN);
    ok(SetEndOfFile(File), "error %lu\n", GetLastError());
    ok(GetFileSize(File, NULL) == Size, "size %lx\n", GetFileSize(File, NULL));
    SetFilePointer(File, NEW_SIZE, NULL, FILE_BEGIN);
    ok(SetEndOfFile(File), "error %lu\n", GetLastError());

    Mapping = CreateFileMappingW(File, NULL, PAGE_READWRITE, 0, 0, NULL);
    View = MapViewOfFile(Mapping, FILE_MAP_WRITE, 0, 0, NEW_SIZE);
    ok(View != NULL, "MapViewOfFile failed, error %lu\n", GetLastError());
    for (i = 0; i < Size && View[i] == 0x77; i++);
    ok(i == Size, "old data differs at %lx\n", i);
    for (i = Size; i < NEW_SIZE && View[i] == 0; i++);
    ok(i == NEW_SIZE, "stale byte %02x at %lx\n", i < NEW_SIZE ? View[i] : 0, i);
    UnmapViewOfFile(View);
    CloseHandle(Mapping);
    CloseHandle(File);
    winetest_pop_context();
}

static void TestVolume(const WCHAR *Directory)
{
    static const DWORD Sizes[] = { 0, 0x200, 0x1000, 0x1200, 0x1801, 0x8FFF };
    BOOL CachedFirst;
    ULONG How, i;

    ok(GetTempFileNameW(Directory, L"mgf", 0, TestFile) != 0, "GetTempFileNameW failed, error %lu\n", GetLastError());
    for (CachedFirst = FALSE; CachedFirst <= TRUE; CachedFirst++)
    {
        winetest_push_context("%s %d", wine_dbgstr_w(Directory), CachedFirst);
        Test_UnmapAndClose(CachedFirst);
        Test_PartialFlush(CachedFirst);
        Test_CloseWithView(CachedFirst);
        Test_WriteBehindView(CachedFirst);
        Test_WriteOverFlushedData(CachedFirst);
        winetest_pop_context();
    }
    winetest_push_context("%s", wine_dbgstr_w(Directory));
    for (How = 0; How < SHRINK_LIMIT; How++)
    {
        for (i = 0; i < RTL_NUMBER_OF(Sizes); i++)
            Test_ShrinkAndGrow(Sizes[i], How, FALSE);
        Test_ShrinkAndGrow(0, How, TRUE);
    }
    winetest_pop_context();
    ok(DeleteFileW(TestFile), "DeleteFileW failed, error %lu\n", GetLastError());
}

START_TEST(MapGrownFile)
{
    WCHAR Temp[MAX_PATH], Root[] = L"?:\\", Name[MAX_PATH], FileSystem[MAX_PATH];
    DWORD Drives = GetLogicalDrives(), i;

    ok(GetTempPathW(RTL_NUMBER_OF(Temp), Temp) != 0, "error %lu\n", GetLastError());
    TestVolume(Temp);

    for (i = 0; i < 26; i++)
    {
        Root[0] = L'A' + i;
        if (!(Drives & (1 << i)) || GetDriveTypeW(Root) != DRIVE_FIXED || Root[0] == towupper(Temp[0]))
            continue;
        if (!GetVolumeInformationW(Root, NULL, 0, NULL, NULL, NULL, FileSystem, RTL_NUMBER_OF(FileSystem)) ||
            !GetTempFileNameW(Root, L"mgf", 0, Name))
        {
            continue;
        }
        DeleteFileW(Name);
        trace("%s %s\n", wine_dbgstr_w(Root), wine_dbgstr_w(FileSystem));
        TestVolume(Root);
    }
}
