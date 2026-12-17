/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that written data reaching the disk keeps the last write time that was set
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <stdio.h>
#include <string.h>

static const ULONG Sizes[] = { 4, 600, 5000, 70000 };
static CHAR Data[70000];
static WCHAR Path[MAX_PATH];
static FILETIME Old;

static HANDLE
OpenTestFile(DWORD Access, DWORD Disposition)
{
    HANDLE File = CreateFileW(Path, Access, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, Disposition, 0, NULL);

    ok(File != INVALID_HANDLE_VALUE, "got %lu\n", GetLastError());
    return File;
}

static VOID
SetOldTime(VOID)
{
    HANDLE File = OpenTestFile(FILE_WRITE_ATTRIBUTES, OPEN_EXISTING);

    ok(SetFileTime(File, NULL, NULL, &Old), "got %lu\n", GetLastError());
    CloseHandle(File);
}

static VOID
Flush(VOID)
{
    HANDLE File = OpenTestFile(GENERIC_WRITE, OPEN_EXISTING);

    ok(FlushFileBuffers(File), "got %lu\n", GetLastError());
    CloseHandle(File);
}

static ULONGLONG
QueryChangeTime(VOID)
{
    HANDLE File = OpenTestFile(FILE_READ_ATTRIBUTES, OPEN_EXISTING);
    FILE_BASIC_INFO Basic = { 0 };

    ok(GetFileInformationByHandleEx(File, FileBasicInfo, &Basic, sizeof(Basic)), "got %lu\n", GetLastError());
    CloseHandle(File);
    return Basic.ChangeTime.QuadPart;
}

static BOOL
HasOldTime(VOID)
{
    WIN32_FILE_ATTRIBUTE_DATA Information = { 0 };

    ok(GetFileAttributesExW(Path, GetFileExInfoStandard, &Information), "got %lu\n", GetLastError());
    return !CompareFileTime(&Information.ftLastWriteTime, &Old);
}

static VOID
WriteData(HANDLE File, ULONG Size)
{
    DWORD Written;

    SetFilePointer(File, 0, NULL, FILE_BEGIN);
    ok(WriteFile(File, Data, Size, &Written, NULL) && Written == Size, "got %lu\n", GetLastError());
}

static PCHAR
MapFile(HANDLE File)
{
    HANDLE Section = CreateFileMappingW(File, NULL, PAGE_READWRITE, 0, 0, NULL);
    PCHAR View;

    ok(Section != NULL, "got %lu\n", GetLastError());
    if (!Section)
        return NULL;
    View = MapViewOfFile(Section, FILE_MAP_WRITE, 0, 0, 0);
    ok(View != NULL, "got %lu\n", GetLastError());
    CloseHandle(Section);
    return View;
}

/* Read past the cache, so that only data that reached the disk counts */
static VOID
CheckByteOnDisk(ULONG Size, ULONG Offset, CHAR Expected)
{
    HANDLE File = CreateFileW(Path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING,
                              FILE_FLAG_NO_BUFFERING, NULL);
    PCHAR Buffer = VirtualAlloc(NULL, 0x1000, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    ULONG Base = Offset & ~0xfffUL;
    DWORD Read = 0;
    BOOL Done;

    ok(File != INVALID_HANDLE_VALUE && Buffer, "got %lu\n", GetLastError());
    if (File != INVALID_HANDLE_VALUE && Buffer)
    {
        Done = SetFilePointer(File, Base, NULL, FILE_BEGIN) == Base && ReadFile(File, Buffer, 0x1000, &Read, NULL);
        ok(Done && Read > Offset - Base, "%lu bytes: read %lu, got %lu\n", Size, Read, GetLastError());
        if (Done && Read > Offset - Base)
            ok(Buffer[Offset - Base] == Expected, "%lu bytes: byte %lu is 0x%x on the disk\n", Size, Offset, Buffer[Offset - Base]);
    }
    if (Buffer)
        VirtualFree(Buffer, 0, MEM_RELEASE);
    if (File != INVALID_HANDLE_VALUE)
        CloseHandle(File);
}

static VOID
TestSize(ULONG Size)
{
    ULONGLONG ChangeTime;
    HANDLE File;
    PCHAR View;

    File = OpenTestFile(GENERIC_WRITE, CREATE_ALWAYS);
    WriteData(File, Size);
    CloseHandle(File);
    SetOldTime();
    ChangeTime = QueryChangeTime();
    ok(HasOldTime(), "%lu bytes: the time was not set\n", Size);
    Flush();
    ok(HasOldTime(), "%lu bytes: the data of a closed handle changed the write time\n", Size);
    ok(QueryChangeTime() == ChangeTime, "%lu bytes: the data of a closed handle changed the change time\n", Size);

    SetOldTime();
    File = OpenTestFile(GENERIC_READ | GENERIC_WRITE, OPEN_EXISTING);
    WriteData(File, Size);
    ok(!HasOldTime(), "%lu bytes: a write kept the write time\n", Size);
    SetOldTime();
    ok(FlushFileBuffers(File), "got %lu\n", GetLastError());
    ok(HasOldTime(), "%lu bytes: a flush changed the write time\n", Size);
    CloseHandle(File);
    ok(HasOldTime(), "%lu bytes: the close after a flush changed the write time\n", Size);

    File = OpenTestFile(GENERIC_READ | GENERIC_WRITE, OPEN_EXISTING);
    View = MapFile(File);
    if (View)
    {
        View[Size - 1] = 'm';
        SetOldTime();
        ok(FlushViewOfFile(View, 0), "got %lu\n", GetLastError());
        ok(HasOldTime(), "%lu bytes: the flush of a view changed the write time\n", Size);
        ok(FlushFileBuffers(File), "got %lu\n", GetLastError());
        ok(HasOldTime(), "%lu bytes: a flush of mapped data changed the write time\n", Size);
        UnmapViewOfFile(View);
    }
    CloseHandle(File);
    ok(HasOldTime(), "%lu bytes: the close after mapped data changed the write time\n", Size);
    if (View)
        CheckByteOnDisk(Size, Size - 1, 'm');
}

START_TEST(WriteTime)
{
    SYSTEMTIME Time = { 2020, 5, 0, 17, 12, 30, 0, 0 };
    WCHAR Temp[MAX_PATH];
    DWORD Length;
    ULONG Index;
    BOOL Created;

    Length = GetTempPathW(ARRAYSIZE(Temp), Temp);
    Created = Length != 0 && Length < ARRAYSIZE(Temp) && GetTempFileNameW(Temp, L"wtm", 0, Path) != 0;
    ok(Created, "no test file, length %lu, error %lu\n", Length, GetLastError());
    if (!Created)
        return;
    SystemTimeToFileTime(&Time, &Old);
    for (Index = 0; Index < ARRAYSIZE(Sizes); ++Index)
        TestSize(Sizes[Index]);
    DeleteFileW(Path);
}
