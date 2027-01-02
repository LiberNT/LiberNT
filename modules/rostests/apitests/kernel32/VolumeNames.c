/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for volume information, labels, names and path roots
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#define KEPT 0xdead
#define FILL 0x5555
#define NAME 50
#define MISSING L"\\\\?\\Volume{00000000-1111-2222-3333-444444444444}\\"

static WCHAR RootW[4] = L"?:\\", Directory[20], Absent[4];
static CHAR RootA[4] = "?:\\";
static WCHAR Volume[MAX_PATH];

#define EXPECT(Call, Result, LastError) do { \
    BOOL Value_; \
    DWORD Error_; \
    SetLastError(KEPT); \
    Value_ = (Call); \
    Error_ = GetLastError(); \
    ok(Value_ == (BOOL)(Result), #Call ": %d\n", Value_); \
    ok(Error_ == (DWORD)(LastError), #Call ": error %lu, expected %lu\n", Error_, (DWORD)(LastError)); \
} while (0)

static void
CheckInfo(int Line, PCWSTR Path, DWORD Error)
{
    WCHAR Label[MAX_PATH], FileSystem[MAX_PATH];
    DWORD Serial = 0x12345678, Component = 1, Flags = 0x87654321, Last;
    BOOL Result;

    memset(Label, 0x55, sizeof(Label));
    memset(FileSystem, 0x55, sizeof(FileSystem));
    SetLastError(KEPT);
    Result = GetVolumeInformationW(Path, Label, ARRAYSIZE(Label), &Serial, &Component, &Flags, FileSystem, ARRAYSIZE(FileSystem));
    Last = GetLastError();
    ok_(__FILE__, Line)(Result == (Error == KEPT), "'%S': %d\n", Path, Result);
    ok_(__FILE__, Line)(Last == Error, "'%S': error %lu, expected %lu\n", Path, Last, Error);
    ok_(__FILE__, Line)((Label[0] != FILL) == Result, "'%S': label %x\n", Path, Label[0]);
    ok_(__FILE__, Line)((FileSystem[0] != FILL) == Result, "'%S': file system %x\n", Path, FileSystem[0]);
    ok_(__FILE__, Line)((Serial != 0x12345678) == Result, "'%S': serial %lx\n", Path, Serial);
    ok_(__FILE__, Line)((Component != 1) == Result, "'%S': component %lu\n", Path, Component);
    ok_(__FILE__, Line)((Flags != 0x87654321) == Result, "'%S': flags %lx\n", Path, Flags);
}

static void
TestInformation(void)
{
    WCHAR Path[60], Bare[3] = { RootW[0], L':', 0 }, Label[300], FileSystem[300];
    CHAR LabelA[300], FileSystemA[300];
    DWORD LabelLength, FileSystemLength, Serial, Component, Error, i;
    BOOL Result;

    CheckInfo(__LINE__, RootW, KEPT);
    CheckInfo(__LINE__, NULL, KEPT);
    CheckInfo(__LINE__, L"\\", KEPT);
    CheckInfo(__LINE__, Bare, KEPT);
    CheckInfo(__LINE__, Volume, KEPT);
    CheckInfo(__LINE__, L"", ERROR_PATH_NOT_FOUND);
    CheckInfo(__LINE__, Absent, ERROR_PATH_NOT_FOUND);
    CheckInfo(__LINE__, L"a", ERROR_INVALID_NAME);
    CheckInfo(__LINE__, L"nosuch\\", ERROR_FILE_NOT_FOUND);
    CheckInfo(__LINE__, L"NUL", ERROR_INVALID_NAME);
    CheckInfo(__LINE__, L"NUL\\", ERROR_FILE_NOT_FOUND);
    CheckInfo(__LINE__, L"\\\\?\\GLOBALROOT\\", ERROR_INVALID_NAME);
    CheckInfo(__LINE__, Directory, ERROR_DIR_NOT_ROOT);
    wcscpy(Path, Directory);
    Path[wcslen(Path) - 1] = 0;
    CheckInfo(__LINE__, Path, ERROR_INVALID_NAME);
    wcscpy(Path, Volume);
    Path[wcslen(Path) - 1] = 0;
    CheckInfo(__LINE__, Path, ERROR_INVALID_NAME);

    wcscpy(Path, Directory);
    Path[wcslen(Path) - 1] = 0;
    ok(DefineDosDeviceW(0, Bare[0] == L'X' ? L"Y:" : L"X:", Path), "no drive for the directory\n");
    CheckInfo(__LINE__, Bare[0] == L'X' ? L"Y:\\" : L"X:\\", KEPT);
    EXPECT(SetVolumeLabelW(Bare[0] == L'X' ? L"Y:\\" : L"X:\\", L"A"), FALSE, ERROR_DIR_NOT_ROOT);
    ok(DefineDosDeviceW(DDD_REMOVE_DEFINITION, Bare[0] == L'X' ? L"Y:" : L"X:", NULL), "the drive stays\n");

    EXPECT(GetVolumeInformationW(RootW, NULL, 0, NULL, NULL, NULL, NULL, 0), TRUE, KEPT);
    EXPECT(GetVolumeInformationA(RootA, NULL, 0, NULL, NULL, NULL, NULL, 0), TRUE, KEPT);
    EXPECT(GetVolumeInformationW(RootW, NULL, 5, NULL, NULL, NULL, NULL, 5), TRUE, KEPT);

    GetVolumeInformationW(RootW, Label, ARRAYSIZE(Label), NULL, NULL, NULL, FileSystem, ARRAYSIZE(FileSystem));
    LabelLength = (DWORD)wcslen(Label);
    FileSystemLength = (DWORD)wcslen(FileSystem);
    for (i = 0; i < 14; i++)
    {
        Error = 24 + 2 * i < 18 + 2 * LabelLength ? ERROR_MORE_DATA : i <= LabelLength ? ERROR_BAD_LENGTH : KEPT;
        Serial = 0x12345678;
        memset(Label, 0x55, sizeof(Label));
        SetLastError(KEPT);
        Result = GetVolumeInformationW(RootW, Label, i, &Serial, NULL, NULL, NULL, 0);
        ok(Result == (Error == KEPT) && GetLastError() == Error, "%lu: %d/%lu, expected %lu\n", i, Result, GetLastError(), Error);
        ok((Label[0] != FILL) == Result && (Serial != 0x12345678) == Result, "%lu: label %x, serial %lx\n", i, Label[0], Serial);
        ok(Label[i] == FILL, "%lu: wrote %x past the end\n", i, Label[i]);
        Serial = 0x12345678;
        memset(LabelA, 0x55, sizeof(LabelA));
        SetLastError(KEPT);
        Result = GetVolumeInformationA(RootA, LabelA, i, &Serial, NULL, NULL, NULL, 0);
        ok(Result == (Error == KEPT) && GetLastError() == Error, "A %lu: %d/%lu, expected %lu\n", i, Result, GetLastError(), Error);
        ok((LabelA[0] != 0x55) == Result && (Serial != 0x12345678) == Result, "A %lu: label %x, serial %lx\n", i, LabelA[0], Serial);
        ok(LabelA[i] == 0x55, "A %lu: wrote %x past the end\n", i, LabelA[i]);

        /* The label and the serial number are out before the size of the other name matters */
        Error = 16 + 2 * i < 12 + 2 * FileSystemLength ? ERROR_MORE_DATA : i <= FileSystemLength ? ERROR_BAD_LENGTH : KEPT;
        Serial = 0x12345678;
        Component = 1;
        memset(Label, 0x55, sizeof(Label));
        memset(FileSystem, 0x55, sizeof(FileSystem));
        SetLastError(KEPT);
        Result = GetVolumeInformationW(RootW, Label, 300, &Serial, &Component, NULL, FileSystem, i);
        ok(Result == (Error == KEPT) && GetLastError() == Error, "%lu: %d/%lu, expected %lu\n", i, Result, GetLastError(), Error);
        ok((Label[0] != FILL) == (Error != ERROR_MORE_DATA), "%lu: label %x\n", i, Label[0]);
        ok((Serial != 0x12345678) == (Error != ERROR_MORE_DATA), "%lu: serial %lx\n", i, Serial);
        ok((FileSystem[0] != FILL) == Result && (Component != 1) == Result, "%lu: name %x, component %lu\n", i, FileSystem[0], Component);
        Serial = 0x12345678;
        Component = 1;
        memset(LabelA, 0x55, sizeof(LabelA));
        memset(FileSystemA, 0x55, sizeof(FileSystemA));
        SetLastError(KEPT);
        Result = GetVolumeInformationA(RootA, LabelA, 300, &Serial, &Component, NULL, FileSystemA, i);
        ok(Result == (Error == KEPT) && GetLastError() == Error, "A %lu: %d/%lu, expected %lu\n", i, Result, GetLastError(), Error);
        ok((LabelA[0] != 0x55) == Result, "A %lu: label %x\n", i, LabelA[0]);
        ok((Serial != 0x12345678) == (Error != ERROR_MORE_DATA), "A %lu: serial %lx\n", i, Serial);
        ok((FileSystemA[0] != 0x55) == Result && (Component != 1) == Result, "A %lu: name %x, component %lu\n", i, FileSystemA[0], Component);
    }

    /* The size in bytes keeps 32 bits, the one of the ANSI text 16 */
    EXPECT(GetVolumeInformationW(RootW, Label, 0xffffffff, NULL, NULL, NULL, NULL, 0), FALSE, ERROR_BAD_LENGTH);
    EXPECT(GetVolumeInformationW(RootW, Label, 0x80000100, NULL, NULL, NULL, NULL, 0), TRUE, KEPT);
    EXPECT(GetVolumeInformationA(RootA, LabelA, 0xffff, NULL, NULL, NULL, NULL, 0), FALSE, ERROR_MORE_DATA);
    EXPECT(GetVolumeInformationA(RootA, LabelA, 0x10100, NULL, NULL, NULL, NULL, 0), TRUE, KEPT);
    EXPECT(GetVolumeInformationA("", LabelA, 100, NULL, NULL, NULL, NULL, 0), FALSE, ERROR_PATH_NOT_FOUND);
}

static void
TestLabels(void)
{
    WCHAR Old[MAX_PATH] = L"", Label[MAX_PATH], FileSystem[MAX_PATH] = L"", Bare[3] = { RootW[0], L':', 0 };

    GetVolumeInformationW(RootW, Old, ARRAYSIZE(Old), NULL, NULL, NULL, FileSystem, ARRAYSIZE(FileSystem));
    EXPECT(SetVolumeLabelW(L"", L"A"), FALSE, ERROR_PATH_NOT_FOUND);
    EXPECT(SetVolumeLabelW(Absent, L"A"), FALSE, ERROR_PATH_NOT_FOUND);
    EXPECT(SetVolumeLabelW(L"NUL\\", L"A"), FALSE, ERROR_FILE_NOT_FOUND);
    EXPECT(SetVolumeLabelW(L"\\\\?\\GLOBALROOT\\", L"A"), FALSE, ERROR_INVALID_NAME);
    EXPECT(SetVolumeLabelW(Directory, L"A"), FALSE, ERROR_DIR_NOT_ROOT);
    if (wcsncmp(FileSystem, L"FAT", 3))
    {
        skip("the volume is %S\n", FileSystem);
        return;
    }
    EXPECT(SetVolumeLabelW(RootW, L"LNTLABEL"), TRUE, ERROR_MORE_DATA);
    EXPECT(GetVolumeInformationW(RootW, Label, ARRAYSIZE(Label), NULL, NULL, NULL, NULL, 0), TRUE, KEPT);
    ok(!wcscmp(Label, L"LNTLABEL"), "label '%S'\n", Label);
    TestInformation();
    EXPECT(SetVolumeLabelW(Bare, L"mixed"), TRUE, ERROR_INVALID_NAME);
    GetVolumeInformationW(RootW, Label, ARRAYSIZE(Label), NULL, NULL, NULL, NULL, 0);
    ok(!wcscmp(Label, L"MIXED"), "label '%S'\n", Label);
    EXPECT(SetVolumeLabelW(NULL, L"CWD"), TRUE, KEPT);
    GetVolumeInformationW(RootW, Label, ARRAYSIZE(Label), NULL, NULL, NULL, NULL, 0);
    ok(!wcscmp(Label, L"CWD"), "label '%S'\n", Label);
    EXPECT(SetVolumeLabelA(RootA, "ANSI"), TRUE, ERROR_MORE_DATA);
    EXPECT(SetVolumeLabelW(RootW, L"abcdefghijkl"), FALSE, ERROR_LABEL_TOO_LONG);
    EXPECT(SetVolumeLabelW(RootW, L"a/b"), FALSE, ERROR_LABEL_TOO_LONG);
    EXPECT(SetVolumeLabelW(RootW, L"abcdefghijklmnopqrstuvwxyzabcdefghijklmnopqrstuvwxyz"), FALSE, ERROR_LABEL_TOO_LONG);
    GetVolumeInformationW(RootW, Label, ARRAYSIZE(Label), NULL, NULL, NULL, NULL, 0);
    ok(!wcscmp(Label, L"ANSI"), "label '%S'\n", Label);
    EXPECT(SetVolumeLabelW(RootW, NULL), TRUE, ERROR_MORE_DATA);
    GetVolumeInformationW(RootW, Label, ARRAYSIZE(Label), NULL, NULL, NULL, NULL, 0);
    ok(!Label[0], "label '%S'\n", Label);
    TestInformation();
    ok(SetVolumeLabelW(RootW, Old[0] ? Old : NULL), "the old label is lost: %lu\n", GetLastError());
}

static void
CheckName(int Line, PCWSTR Path, DWORD Size, DWORD Error, WCHAR First)
{
    WCHAR Buffer[100];
    DWORD Last;
    BOOL Result;

    memset(Buffer, 0x55, sizeof(Buffer));
    SetLastError(KEPT);
    Result = GetVolumeNameForVolumeMountPointW(Path, Buffer, Size);
    Last = GetLastError();
    ok_(__FILE__, Line)(Result == (Error == ERROR_MORE_DATA), "'%S' %lu: %d\n", Path, Size, Result);
    ok_(__FILE__, Line)(Last == Error, "'%S' %lu: error %lu, expected %lu\n", Path, Size, Last, Error);
    ok_(__FILE__, Line)(Buffer[0] == First, "'%S' %lu: buffer %x\n", Path, Size, Buffer[0]);
    if (Result)
        ok_(__FILE__, Line)(wcslen(Buffer) == NAME - 1 && Buffer[NAME] == FILL, "'%S': name '%S'\n", Path, Buffer);
}

static void
CheckNameA(int Line, PCSTR Path, DWORD Size, DWORD Error)
{
    CHAR Buffer[100];
    DWORD Last;
    BOOL Result;

    memset(Buffer, 0x55, sizeof(Buffer));
    SetLastError(KEPT);
    Result = GetVolumeNameForVolumeMountPointA(Path, Buffer, Size);
    Last = GetLastError();
    ok_(__FILE__, Line)(Result == (Error == ERROR_MORE_DATA), "'%s' %lu: %d\n", Path, Size, Result);
    ok_(__FILE__, Line)(Last == Error, "'%s' %lu: error %lu, expected %lu\n", Path, Size, Last, Error);
    ok_(__FILE__, Line)(Buffer[0] == (Result ? '\\' : 0x55), "'%s' %lu: buffer %x\n", Path, Size, Buffer[0]);
}

static void
TestNames(void)
{
    WCHAR Path[60], Bare[3] = { RootW[0], L':', 0 };

    CheckName(__LINE__, RootW, 100, ERROR_MORE_DATA, L'\\');
    CheckName(__LINE__, RootW, NAME, ERROR_MORE_DATA, L'\\');
    CheckName(__LINE__, RootW, NAME - 1, ERROR_FILENAME_EXCED_RANGE, 0);
    CheckName(__LINE__, L"\\", 100, ERROR_MORE_DATA, L'\\');
    CheckName(__LINE__, L".\\", 100, ERROR_MORE_DATA, L'\\');
    CheckName(__LINE__, Volume, 100, ERROR_MORE_DATA, L'\\');
    wcscpy(Path, L"\\\\?\\");
    wcscat(Path, RootW);
    CheckName(__LINE__, Path, 100, ERROR_MORE_DATA, L'\\');
    Path[2] = L'.';
    CheckName(__LINE__, Path, 100, ERROR_MORE_DATA, L'\\');
    CheckName(__LINE__, L"", 100, ERROR_INVALID_NAME, 0);
    CheckName(__LINE__, Bare, 100, ERROR_INVALID_NAME, 0);
    CheckName(__LINE__, Bare, 10, ERROR_INVALID_NAME, 0);
    CheckName(__LINE__, L"C:/", 100, ERROR_INVALID_NAME, 0);
    CheckName(__LINE__, Absent, 100, ERROR_FILE_NOT_FOUND, 0);
    CheckName(__LINE__, Absent, 10, ERROR_FILE_NOT_FOUND, 0);
    CheckName(__LINE__, MISSING, 100, ERROR_PATH_NOT_FOUND, 0);
    CheckName(__LINE__, L"NUL\\", 100, ERROR_FILE_NOT_FOUND, 0);
    CheckName(__LINE__, L"\\\\?\\GLOBALROOT\\", 100, ERROR_INVALID_NAME, 0);
    CheckName(__LINE__, L"nosuch\\", 100, ERROR_FILE_NOT_FOUND, 0);

    CheckNameA(__LINE__, RootA, NAME, ERROR_MORE_DATA);
    CheckNameA(__LINE__, RootA, NAME - 1, ERROR_FILENAME_EXCED_RANGE);
    CheckNameA(__LINE__, RootA, 0, ERROR_INVALID_PARAMETER);
    CheckNameA(__LINE__, "", 100, ERROR_INVALID_NAME);
    CheckNameA(__LINE__, "nosuch\\", 0, ERROR_INVALID_PARAMETER);
    CheckNameA(__LINE__, "nosuch\\", 10, ERROR_FILE_NOT_FOUND);
}

static void
TestEnumeration(void)
{
    WCHAR Name[100], First[100], Second[100];
    CHAR NameA[100];
    HANDLE Find;
    DWORD Size;
    BOOL Seen = FALSE;

    for (Size = 0; Size <= NAME + 1; Size += Size ? 1 : NAME - 2)
    {
        memset(Name, 0x55, sizeof(Name));
        SetLastError(KEPT);
        Find = FindFirstVolumeW(Name, Size);
        ok((Find != INVALID_HANDLE_VALUE) == (Size >= NAME), "%lu: %p\n", Size, Find);
        ok(GetLastError() == (Size >= NAME ? ERROR_MORE_DATA : ERROR_FILENAME_EXCED_RANGE), "%lu: error %lu\n", Size, GetLastError());
        ok(Name[0] == (Size >= NAME ? L'\\' : FILL), "%lu: buffer %x\n", Size, Name[0]);
        if (Find != INVALID_HANDLE_VALUE)
            EXPECT(FindVolumeClose(Find), TRUE, KEPT);
        memset(NameA, 0x55, sizeof(NameA));
        SetLastError(KEPT);
        Find = FindFirstVolumeA(NameA, Size);
        ok((Find != INVALID_HANDLE_VALUE) == (Size >= NAME), "A %lu: %p\n", Size, Find);
        ok(GetLastError() == (Size >= NAME ? ERROR_MORE_DATA : ERROR_FILENAME_EXCED_RANGE), "A %lu: error %lu\n", Size, GetLastError());
        ok(NameA[0] == (Size >= NAME ? '\\' : 0x55), "A %lu: buffer %x\n", Size, NameA[0]);
        if (Find != INVALID_HANDLE_VALUE)
            EXPECT(FindVolumeClose(Find), TRUE, KEPT);
    }

    Find = FindFirstVolumeW(First, ARRAYSIZE(First));
    ok(Find != INVALID_HANDLE_VALUE, "no volume: %lu\n", GetLastError());
    if (Find == INVALID_HANDLE_VALUE)
        return;
    Seen = !wcscmp(First, Volume);
    while (FindNextVolumeW(Find, Second, ARRAYSIZE(Second)))
    {
        ok(wcslen(Second) == NAME - 1 && wcscmp(First, Second), "'%S' after '%S'\n", Second, First);
        Seen |= !wcscmp(Second, Volume);
    }
    ok(Seen, "'%S' is missing\n", Volume);
    memset(Name, 0x55, sizeof(Name));
    EXPECT(FindNextVolumeW(Find, Name, ARRAYSIZE(Name)), FALSE, ERROR_NO_MORE_FILES);
    EXPECT(FindNextVolumeW(Find, Name, 1), FALSE, ERROR_NO_MORE_FILES);
    ok(Name[0] == FILL, "buffer %x\n", Name[0]);
    EXPECT(FindVolumeClose(Find), TRUE, KEPT);

    /* A name that does not fit is not lost */
    Find = FindFirstVolumeW(First, ARRAYSIZE(First));
    if (FindNextVolumeW(Find, Second, ARRAYSIZE(Second)))
    {
        FindVolumeClose(Find);
        Find = FindFirstVolumeW(First, ARRAYSIZE(First));
        EXPECT(FindNextVolumeW(Find, Name, NAME - 1), FALSE, ERROR_FILENAME_EXCED_RANGE);
        EXPECT(FindNextVolumeA(Find, NameA, NAME - 1), FALSE, ERROR_FILENAME_EXCED_RANGE);
        EXPECT(FindNextVolumeW(Find, Name, NAME), TRUE, KEPT);
        ok(!wcscmp(Name, Second), "'%S', expected '%S'\n", Name, Second);
    }
    FindVolumeClose(Find);
}

static void
CheckPath(int Line, PCWSTR Path, DWORD Size, DWORD Error, PCWSTR Expected)
{
    WCHAR Buffer[MAX_PATH];
    CHAR PathA[MAX_PATH], BufferA[MAX_PATH], ExpectedA[MAX_PATH] = "";
    DWORD Last;
    BOOL Result;

    memset(Buffer, 0x55, sizeof(Buffer));
    SetLastError(KEPT);
    Result = GetVolumePathNameW(Path, Buffer, Size);
    Last = GetLastError();
    ok_(__FILE__, Line)(Result == (Expected != NULL), "'%S' %lu: %d\n", Path, Size, Result);
    ok_(__FILE__, Line)(Last == Error, "'%S' %lu: error %lu, expected %lu\n", Path, Size, Last, Error);
    if (Expected)
        ok_(__FILE__, Line)(!wcscmp(Buffer, Expected), "'%S' %lu: '%S'\n", Path, Size, Buffer);
    else
        ok_(__FILE__, Line)(Buffer[0] == (Path && Size ? 0 : FILL), "'%S' %lu: buffer %x\n", Path, Size, Buffer[0]);
    ok_(__FILE__, Line)(Buffer[Size] == FILL, "'%S' %lu: wrote past the end\n", Path, Size);
    if (!Path)
        return;

    WideCharToMultiByte(CP_ACP, 0, Path, -1, PathA, sizeof(PathA), NULL, NULL);
    if (Expected)
        WideCharToMultiByte(CP_ACP, 0, Expected, -1, ExpectedA, sizeof(ExpectedA), NULL, NULL);
    memset(BufferA, 0x55, sizeof(BufferA));
    SetLastError(KEPT);
    Result = GetVolumePathNameA(PathA, BufferA, Size);
    Last = GetLastError();
    ok_(__FILE__, Line)(Result == (Expected != NULL), "A '%s' %lu: %d\n", PathA, Size, Result);
    ok_(__FILE__, Line)(Last == Error, "A '%s' %lu: error %lu, expected %lu\n", PathA, Size, Last, Error);
    if (Expected)
        ok_(__FILE__, Line)(!strcmp(BufferA, ExpectedA), "A '%s' %lu: '%s'\n", PathA, Size, BufferA);
    else
        ok_(__FILE__, Line)(BufferA[0] == 0x55, "A '%s' %lu: buffer %x\n", PathA, Size, BufferA[0]);
}

static void
TestPaths(void)
{
    WCHAR Bare[3] = { RootW[0], L':', 0 }, Path[MAX_PATH], Short[MAX_PATH], Long[20];
    CHAR BufferA[10];
    PCWSTR Subst;

#define GOOD(Path, Expected) CheckPath(__LINE__, Path, 200, ERROR_MORE_DATA, Expected)
#define BAD(Path, Error) CheckPath(__LINE__, Path, 200, Error, NULL)
    GOOD(L"file", RootW);
    GOOD(L".", RootW);
    GOOD(L"..\\x", RootW);
    GOOD(L"\\a", RootW);
    GOOD(L"\\??\\C:\\a", RootW);
    GOOD(L"  C:\\a", RootW);
    GOOD(RootW, RootW);
    GOOD(Bare, RootW);
    GOOD(Directory, RootW);
    GOOD(Volume, Volume);
    wcscpy(Path, RootW);
    wcscat(Path, L"nosuch\\a\\b");
    GOOD(Path, RootW);
    CheckPath(__LINE__, Path, 4, ERROR_MORE_DATA, RootW);
    CheckPath(__LINE__, Path, 3, ERROR_MORE_DATA, Bare);
    CheckPath(__LINE__, Path, 2, ERROR_FILENAME_EXCED_RANGE, NULL);
    CheckPath(__LINE__, Path, 1, ERROR_FILENAME_EXCED_RANGE, NULL);
    CheckPath(__LINE__, Path, 0, ERROR_INVALID_PARAMETER, NULL);
    Path[2] = L'/';
    GOOD(Path, RootW);
    wcscpy(Path, RootW);
    wcscat(Path, L"a<b");
    GOOD(Path, RootW);
    Path[4] = L':';
    GOOD(Path, RootW);
    wcscpy(Path, RootW);
    wcscat(Path, L"a\\..\\..");
    GOOD(Path, RootW);
    Path[0] = Path[0] + L'a' - L'A';
    Path[3] = 0;
    GOOD(Path, Path);

    wcscpy(Long, L"\\\\?\\");
    wcscat(Long, RootW);
    wcscpy(Path, Long);
    GOOD(Path, Long);
    wcscat(Path, L"a\\b");
    GOOD(Path, Long);
    CheckPath(__LINE__, Path, 6, ERROR_FILENAME_EXCED_RANGE, NULL);
    Long[2] = L'.';
    Path[2] = L'.';
    GOOD(Path, Long);
    Path[6] = 0;
    GOOD(Path, Long);
    wcscpy(Path, Volume);
    wcscat(Path, L"a\\b");
    GOOD(Path, Volume);
    CheckPath(__LINE__, Path, NAME, ERROR_MORE_DATA, Volume);
    CheckPath(__LINE__, Path, NAME - 2, ERROR_FILENAME_EXCED_RANGE, NULL);
    wcscpy(Short, Volume);
    Short[NAME - 2] = 0;
    GOOD(Short, Volume);
    CheckPath(__LINE__, Path, NAME - 1, ERROR_MORE_DATA, Short);

    BAD(NULL, ERROR_INVALID_PARAMETER);
    BAD(L"", ERROR_INVALID_NAME);
    BAD(Absent, ERROR_FILE_NOT_FOUND);
    wcscpy(Path, Absent);
    wcscat(Path, L"a");
    BAD(Path, ERROR_FILE_NOT_FOUND);
    CheckPath(__LINE__, Path, 3, ERROR_FILE_NOT_FOUND, NULL);
    BAD(L"1:\\a", ERROR_FILE_NOT_FOUND);
    BAD(L"::", ERROR_FILE_NOT_FOUND);
    wcscpy(Path, L"\\\\?\\");
    wcscat(Path, Absent);
    BAD(Path, ERROR_INVALID_NAME);
    BAD(MISSING, ERROR_INVALID_NAME);
    BAD(MISSING L"a", ERROR_INVALID_NAME);
    BAD(L"CON", ERROR_INVALID_NAME);
    BAD(L"\\\\.\\PhysicalDrive0", ERROR_INVALID_NAME);
    BAD(L"\\\\?\\", ERROR_INVALID_NAME);
    BAD(L"\\\\", ERROR_INVALID_NAME);
    BAD(L"\\\\?\\GLOBALROOT\\a", ERROR_INVALID_NAME);
    CheckPath(__LINE__, L"NUL", 200, ERROR_INVALID_NAME, L"\\\\.\\NUL\\");
    CheckPath(__LINE__, L"NUL", 3, ERROR_FILENAME_EXCED_RANGE, NULL);
#undef GOOD
#undef BAD

    Subst = RootW[0] == L'X' ? L"Y:" : L"X:";
    wcscpy(Path, Directory);
    Path[wcslen(Path) - 1] = 0;
    ok(DefineDosDeviceW(0, Subst, Path), "no drive for the directory\n");
    CheckPath(__LINE__, Subst, 200, ERROR_INVALID_PARAMETER, NULL);
    ok(DefineDosDeviceW(DDD_REMOVE_DEFINITION, Subst, NULL), "the drive stays\n");
    EXPECT(GetVolumePathNameA(NULL, BufferA, sizeof(BufferA)), FALSE, ERROR_INVALID_NAME);
}

static void
TestPathNames(void)
{
    static const struct { DWORD Size, Needed, NeededA; } Short[] = { { 0, 5, 10 }, { 1, 5, 10 }, { 2, 5, 10 }, { 3, 6, 12 }, { 4, 5, 10 } };
    WCHAR Buffer[60], Path[NAME];
    CHAR BufferA[60], Wanted[6] = { RootA[0], ':', '\\' }, VolumeA[60];
    DWORD Needed, i, j;
    BOOL Result;

    for (i = 0; i <= NAME; i++)
        VolumeA[i] = (CHAR)Volume[i];
    Result = GetVolumePathNamesForVolumeNameW(Volume, Buffer, ARRAYSIZE(Buffer), &Needed);
    ok(Result, "error %lu\n", GetLastError());
    if (!Result || Needed != 5)
    {
        skip("the volume has %lu characters of paths\n", Needed);
        return;
    }

    for (i = 0; i < ARRAYSIZE(Short); i++)
    {
        memset(Buffer, 0x55, sizeof(Buffer));
        Needed = 0x777;
        EXPECT(GetVolumePathNamesForVolumeNameW(Volume, Buffer, Short[i].Size, &Needed), FALSE, ERROR_MORE_DATA);
        ok(Needed == Short[i].Needed, "%lu: needs %lu\n", Short[i].Size, Needed);
        for (j = 0; j < 6; j++)
            ok(Buffer[j] == (j < Short[i].Size ? (WCHAR)Wanted[j] : FILL), "%lu: character %lu is %x\n", Short[i].Size, j, Buffer[j]);
        memset(BufferA, 0x55, sizeof(BufferA));
        Needed = 0x777;
        EXPECT(GetVolumePathNamesForVolumeNameA(VolumeA, BufferA, Short[i].Size, &Needed), FALSE, ERROR_MORE_DATA);
        ok(Needed == Short[i].NeededA, "A %lu: needs %lu\n", Short[i].Size, Needed);
        for (j = 0; j < 6; j++)
            ok(BufferA[j] == (j + 1 < Short[i].Size ? Wanted[j] : j < Short[i].Size ? 0 : 0x55), "A %lu: character %lu is %x\n", Short[i].Size, j, BufferA[j]);
    }
    for (i = 5; i < 9; i++)
    {
        memset(Buffer, 0x55, sizeof(Buffer));
        Needed = 0x777;
        EXPECT(GetVolumePathNamesForVolumeNameW(Volume, Buffer, i, &Needed), TRUE, ERROR_MORE_DATA);
        ok(Needed == 5 && !Buffer[3] && !Buffer[4] && Buffer[5] == FILL, "%lu: needs %lu\n", i, Needed);
        ok(!wcscmp(Buffer, RootW), "%lu: '%S'\n", i, Buffer);
        memset(BufferA, 0x55, sizeof(BufferA));
        Needed = 0x777;
        EXPECT(GetVolumePathNamesForVolumeNameA(VolumeA, BufferA, i, &Needed), TRUE, ERROR_MORE_DATA);
        ok(Needed == min(i - 1, 5), "A %lu: needs %lu\n", i, Needed);
        ok(!strcmp(BufferA, RootA) && !BufferA[4] && BufferA[5] == (i > 5 ? 0 : 0x55) && BufferA[6] == 0x55, "A %lu: '%s'\n", i, BufferA);
    }

    EXPECT(GetVolumePathNamesForVolumeNameW(Volume, Buffer, 60, NULL), TRUE, ERROR_MORE_DATA);
    Needed = 0x777;
    EXPECT(GetVolumePathNamesForVolumeNameW(L"", Buffer, 60, &Needed), FALSE, ERROR_INVALID_NAME);
    EXPECT(GetVolumePathNamesForVolumeNameA("", BufferA, 60, &Needed), FALSE, ERROR_INVALID_NAME);
    memcpy(Path, Volume, sizeof(Path));
    Path[NAME - 2] = 0;
    EXPECT(GetVolumePathNamesForVolumeNameW(Path, Buffer, 60, &Needed), FALSE, ERROR_INVALID_NAME);
    EXPECT(GetVolumePathNamesForVolumeNameW(RootW, Buffer, 60, &Needed), FALSE, ERROR_INVALID_PARAMETER);
    EXPECT(GetVolumePathNamesForVolumeNameA(RootA, BufferA, 60, &Needed), FALSE, ERROR_INVALID_PARAMETER);
    memcpy(Path, Volume, sizeof(Path));
    Path[1] = L'?';
    EXPECT(GetVolumePathNamesForVolumeNameW(Path, Buffer, 60, &Needed), FALSE, ERROR_INVALID_PARAMETER);
    EXPECT(GetVolumePathNamesForVolumeNameW(MISSING, Buffer, 60, &Needed), FALSE, ERROR_FILE_NOT_FOUND);
    ok(Needed == 0x777, "needs %lx\n", Needed);
}

static void
TestMountPoints(void)
{
    WCHAR Bare[20], File[40], Drive[] = { Absent[0], L':', 0 }, Name[NAME];
    HANDLE Handle;

    wcscpy(Bare, Directory);
    Bare[wcslen(Bare) - 1] = 0;
    EXPECT(SetVolumeMountPointW(NULL, Volume), FALSE, ERROR_INVALID_PARAMETER);
    EXPECT(SetVolumeMountPointW(Directory, NULL), FALSE, ERROR_INVALID_PARAMETER);
    EXPECT(SetVolumeMountPointW(Bare, Volume), FALSE, ERROR_INVALID_NAME);
    EXPECT(SetVolumeMountPointW(L"nosuch\\", Volume), FALSE, ERROR_FILE_NOT_FOUND);
    EXPECT(SetVolumeMountPointW(Absent, L"x"), FALSE, ERROR_INVALID_NAME);
    EXPECT(SetVolumeMountPointW(Absent, MISSING), FALSE, ERROR_INVALID_PARAMETER);
    EXPECT(SetVolumeMountPointW(Absent, Volume), FALSE, ERROR_INVALID_PARAMETER);
    EXPECT(SetVolumeMountPointW(Directory, L"x"), FALSE, ERROR_INVALID_NAME);

    wcscpy(File, Directory);
    wcscat(File, L"file");
    Handle = CreateFileW(File, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_FLAG_DELETE_ON_CLOSE, NULL);
    ok(Handle != INVALID_HANDLE_VALUE, "no file: %lu\n", GetLastError());
    EXPECT(SetVolumeMountPointW(Directory, L"x"), FALSE, ERROR_INVALID_NAME);
    EXPECT(SetVolumeMountPointW(Directory, MISSING), FALSE, ERROR_INVALID_PARAMETER);
    EXPECT(SetVolumeMountPointW(RootW, L"x"), FALSE, ERROR_DIR_NOT_EMPTY);
    EXPECT(SetVolumeMountPointW(RootW, MISSING), FALSE, ERROR_DIR_NOT_EMPTY);
    EXPECT(SetVolumeMountPointW(RootW, Volume), FALSE, ERROR_DIR_NOT_EMPTY);
    EXPECT(DefineDosDeviceW(0, Drive, Bare), TRUE, KEPT);
    EXPECT(GetVolumeNameForVolumeMountPointW(Absent, Name, ARRAYSIZE(Name)), FALSE, ERROR_INVALID_PARAMETER);
    EXPECT(SetVolumeMountPointW(Absent, Volume), FALSE, ERROR_INVALID_PARAMETER);
    EXPECT(SetVolumeMountPointW(Absent, L"x"), FALSE, ERROR_INVALID_NAME);
    EXPECT(SetVolumeMountPointW(Absent, MISSING), FALSE, ERROR_INVALID_PARAMETER);
    EXPECT(DeleteVolumeMountPointW(Absent), FALSE, ERROR_FILE_NOT_FOUND);
    EXPECT(DefineDosDeviceW(DDD_REMOVE_DEFINITION, Drive, NULL), TRUE, KEPT);
    CloseHandle(Handle);

    EXPECT(DeleteVolumeMountPointW(NULL), FALSE, ERROR_INVALID_PARAMETER);
    EXPECT(DeleteVolumeMountPointW(L""), FALSE, ERROR_INVALID_NAME);
    EXPECT(DeleteVolumeMountPointW(Bare), FALSE, ERROR_INVALID_NAME);
    EXPECT(DeleteVolumeMountPointW(Absent), FALSE, ERROR_FILE_NOT_FOUND);
    EXPECT(DeleteVolumeMountPointW(L"nosuch\\"), FALSE, ERROR_FILE_NOT_FOUND);
}

START_TEST(VolumeNullNames)
{
    WCHAR Buffer[100] = L"";

    wcscpy(RootW, L"C:\\");
    CheckName(__LINE__, NULL, 100, ERROR_INVALID_PARAMETER, FILL);
    CheckNameA(__LINE__, NULL, 100, ERROR_INVALID_NAME);
    EXPECT(GetVolumeNameForVolumeMountPointW(RootW, NULL, 100), FALSE, ERROR_INVALID_PARAMETER);
    EXPECT(GetVolumePathNameW(RootW, NULL, 100), FALSE, ERROR_INVALID_PARAMETER);
    EXPECT(GetVolumePathNameW(NULL, Buffer, 100), FALSE, ERROR_INVALID_PARAMETER);
}

START_TEST(VolumeNames)
{
    WCHAR Old[MAX_PATH], Temp[MAX_PATH], Letter;
    UINT Mode = SetErrorMode(SEM_FAILCRITICALERRORS);
    DWORD Drives = GetLogicalDrives();

    GetCurrentDirectoryW(ARRAYSIZE(Old), Old);
    GetTempPathW(ARRAYSIZE(Temp), Temp);
    RootW[0] = Temp[0];
    RootA[0] = (CHAR)Temp[0];
    for (Letter = L'Q'; Drives & (1UL << (Letter - L'A')); Letter++);
    wcscpy(Absent, L"?:\\");
    Absent[0] = Letter;
    wcscpy(Directory, RootW);
    wcscat(Directory, L"lntvol");
    RemoveDirectoryW(Directory);
    ok(CreateDirectoryW(Directory, NULL), "no directory: %lu\n", GetLastError());
    wcscat(Directory, L"\\");
    ok(SetCurrentDirectoryW(RootW), "error %lu\n", GetLastError());
    ok(GetVolumeNameForVolumeMountPointW(RootW, Volume, ARRAYSIZE(Volume)), "no volume name: %lu\n", GetLastError());

    TestInformation();
    TestLabels();
    TestNames();
    TestEnumeration();
    TestPaths();
    TestPathNames();
    TestMountPoints();

    RemoveDirectoryW(Directory);
    SetCurrentDirectoryW(Old);
    SetErrorMode(Mode);
}
